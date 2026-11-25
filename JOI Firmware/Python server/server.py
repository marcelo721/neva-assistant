#python server.py --stt-model small --stt-dump-dir ./falas
import argparse
import http.client
import json
import logging
import queue
import re
import socket
import struct
import threading
import time
import unicodedata
import wave

from collections import deque
from pathlib import Path
from urllib.parse import urlparse

import numpy as np
import paho.mqtt.client as mqtt

from openwakeword.model import Model


# =====================================================
# CONFIGURACOES
# =====================================================

LOG = logging.getLogger("joi-wake")

SAMPLE_RATE = 16000

# openWakeWord: blocos de 80 ms.
FRAME_SAMPLES = 1280
FRAME_BYTES = FRAME_SAMPLES * 2

# Protocolo UDP ESP32:
# 4 bytes sequence + 1 byte flags + 640 bytes PCM16.
UDP_HEADER_BYTES = 5
HEADER_FMT = ">IB"

ESP_FRAME_SAMPLES = 320
ESP_FRAME_MS = 20
EXPECTED_PACKET_BYTES = UDP_HEADER_BYTES + ESP_FRAME_SAMPLES * 2

FLAG_UTTERANCE = 0x01
FLAG_MANUAL = 0x02
FLAG_FOLLOWUP = 0x04   # continuacao da conversa (sem wake word)

UDP_BUFFER_SIZE = 1024 * 1024

STREAM_GAP_SECONDS = 0.5
UTTERANCE_STALL_SECONDS = 2.0

SPEECH_START_FRAMES = 8

# Calibracao do ruido: mediana dos primeiros frames da escuta (120 ms).
# A mediana tolera ate 2 frames de fala no inicio sem contaminar o piso.
CALIBRATION_FRAMES = 6

# Audio mantido antes da deteccao da fala (cobre calibracao + confirmacao).
PRE_BUFFER_FRAMES = 20  # 400 ms

# Sobra de audio depois da ultima fala. Antes era 0.15 s, o que cortava o fim
# de palavras (ex.: "...fazendo" -> "...fazen"). 0.3 s preserva o final.
TRAIL_SECONDS = 0.30
MIN_UTTERANCE_SECONDS = 0.3

# Whisper: segmentos com alta chance de "nao-fala" e baixa confianca sao descartados.
NO_SPEECH_PROB_MAX = 0.6
AVG_LOGPROB_MIN = -1.0

# Pre-processamento do audio antes do Whisper.
HPF_CUTOFF_HZ = 80.0          # remove DC e ronco grave do microfone I2S
NORMALIZE_TARGET_PEAK = 0.6   # pico alvo (0..1) depois da normalizacao
NORMALIZE_MAX_GAIN = 10.0     # ganho maximo, para nao estourar ruido de fundo
PAD_SECONDS = 0.25            # silencio colocado antes/depois da fala

# Temperaturas de fallback: se a decodificacao falha (repeticao / baixa
# confianca), o Whisper tenta de novo com mais aleatoriedade.
STT_TEMPERATURES = (0.0, 0.2, 0.4)

# Frases que o Whisper "alucina" em ruido/silencio (legendas de video).
# Comparadas sem acento e em minusculas.
HALLUCINATION_PHRASES = (
    "amara.org",
    "legendas pela comunidade",
    "legendado por",
    "legenda por",
    "obrigado por assistir",
    "obrigada por assistir",
    "obrigado a todos por assistir",
    "inscreva-se",
    "se inscreva",
    "deixe seu like",
    "ate o proximo video",
    "ate a proxima",
    "tchau tchau tchau",
    "musica de fundo",
    "[musica]",
    "(musica)",
)

DEFAULT_STT_PROMPT = (
    "Transcricao em portugues do Brasil de um comando de voz "
    "falado para a assistente Joi."
)


# =====================================================
# ARGUMENTOS
# =====================================================

def parse_args():

    parser = argparse.ArgumentParser(
        description="Servidor JOI: ESP32 -> UDP -> Wake Word -> STT -> Backend"
    )

    # UDP / Wake Word
    parser.add_argument("--host", default="0.0.0.0")
    parser.add_argument("--port", type=int, default=7000)

    parser.add_argument("--model", default="hey_jarvis")
    parser.add_argument("--threshold", type=float, default=0.55)
    parser.add_argument(
        "--wake-hits",
        type=int,
        default=2,
        help="frames (80 ms) consecutivos acima do threshold para ativar. "
             "Mais alto = menos falso positivo em ambiente barulhento."
    )
    parser.add_argument(
        "--wake-vad",
        type=float,
        default=0.0,
        help="se > 0, ativa o VAD interno do openWakeWord (ex.: 0.5) para "
             "ignorar ruido que nao e fala"
    )
    parser.add_argument("--cooldown", type=float, default=3.0)
    parser.add_argument("--log-every", type=float, default=2.0)

    # MQTT
    parser.add_argument("--mqtt-host", default="127.0.0.1")
    parser.add_argument("--mqtt-port", type=int, default=1883)

    parser.add_argument("--mqtt-topic", default="joi/1/wake/detected")
    parser.add_argument("--listen-end-topic", default="joi/1/listen/end")
    parser.add_argument(
        "--dropped-topic",
        default="joi/1/listen/dropped",
        help="avisa o ESP32 que a fala foi descartada (ruido / STT vazio / backend falhou)"
    )

    parser.add_argument("--device-id", default="joi-1")

    # VAD
    parser.add_argument("--vad-rms", type=float, default=500.0)
    parser.add_argument("--vad-noise-mult", type=float, default=2.5)
    parser.add_argument("--vad-rel", type=float, default=0.10)
    parser.add_argument(
        "--end-silence",
        type=float,
        default=0.7,
        help="silencio (s) para considerar que a frase terminou. "
             "Valores baixos cortam a frase em pausas naturais e pioram a transcricao"
    )
    parser.add_argument("--no-speech-timeout", type=float, default=4.0)
    parser.add_argument(
        "--followup-timeout",
        type=float,
        default=8.0,
        help="segundos de silencio, depois da resposta, ate voltar a exigir a wake word"
    )
    parser.add_argument(
        "--min-speech",
        type=float,
        default=0.25,
        help="duracao minima de fala (s). Sons mais curtos (batida, tosse) sao "
             "tratados como ruido e a escuta continua"
    )
    parser.add_argument("--max-utterance", type=float, default=15.0)
    parser.add_argument("--start-timeout", type=float, default=4.0)
    parser.add_argument("--vad-debug", action="store_true")

    # Faster-Whisper
    parser.add_argument(
        "--stt-model",
        default="small",
        help="tiny | base | small | medium | large-v3 | large-v3-turbo. "
             "O 'base' erra muito em portugues; 'small' e o minimo recomendado, "
             "'medium' ou 'large-v3-turbo' se a CPU aguentar"
    )
    parser.add_argument("--stt-language", default="pt")
    parser.add_argument("--stt-device", default="cpu")
    parser.add_argument("--stt-compute", default="int8")
    parser.add_argument(
        "--stt-beam",
        type=int,
        default=5,
        help="beam search. 1 = rapido porem impreciso; 5 = padrao do Whisper"
    )
    parser.add_argument("--stt-threads", type=int, default=4)
    parser.add_argument(
        "--stt-prompt",
        default=DEFAULT_STT_PROMPT,
        help="texto de contexto para o Whisper (vocabulario e variante do idioma). "
             "Use '' para desativar"
    )
    parser.add_argument(
        "--stt-vad",
        action=argparse.BooleanOptionalAction,
        default=True,
        help="VAD (Silero) embutido no faster-whisper: remove trechos sem fala antes de transcrever"
    )
    parser.add_argument(
        "--stt-normalize",
        action=argparse.BooleanOptionalAction,
        default=True,
        help="filtro passa-alta + normalizacao de volume antes do Whisper "
             "(ajuda muito com microfone I2S de volume baixo)"
    )
    parser.add_argument(
        "--stt-dump-dir",
        default="",
        help="se informado, salva cada fala em .wav (bruta e processada) nessa "
             "pasta, para ouvir o que o Whisper esta recebendo"
    )

    # Backend Spring Boot
    parser.add_argument("--backend-url", default="http://localhost:8080/api/v1/chat")
    parser.add_argument("--joi-id", type=int, default=1)
    parser.add_argument("--backend-timeout", type=float, default=60.0)

    return parser.parse_args()


# =====================================================
# OPENWAKEWORD
# =====================================================

def create_wake_model(model_arg, vad_threshold=0.0):

    kwargs = {"inference_framework": "onnx"}

    if vad_threshold > 0:
        kwargs["vad_threshold"] = vad_threshold
        LOG.info("VAD do openWakeWord ativo (%.2f)", vad_threshold)

    model_path = Path(model_arg)

    if model_path.suffix.lower() == ".onnx":

        if not model_path.is_file():
            raise FileNotFoundError(f"Modelo ONNX nao encontrado: {model_path}")

        LOG.info("Carregando modelo personalizado: %s", model_path)
        return Model(wakeword_models=[str(model_path)], **kwargs)

    LOG.info("Carregando openWakeWord: %s", model_arg)
    return Model(wakeword_models=[model_arg], **kwargs)


def reset_model(model):

    try:
        if hasattr(model, "reset"):
            model.reset()

    except Exception:
        LOG.exception("Erro ao resetar modelo.")


# =====================================================
# MQTT
# =====================================================

def connect_mqtt(args):

    client = mqtt.Client(
        mqtt.CallbackAPIVersion.VERSION2,
        client_id="joi-wake-python",
        protocol=mqtt.MQTTv311
    )

    def on_connect(client, userdata, flags, reason_code, properties):

        if reason_code == 0:
            LOG.info("MQTT conectado: %s:%d", args.mqtt_host, args.mqtt_port)
        else:
            LOG.error("Falha MQTT: %s", reason_code)

    def on_disconnect(client, userdata, disconnect_flags, reason_code, properties):

        if reason_code != 0:
            LOG.warning("MQTT desconectado: %s", reason_code)

    client.on_connect = on_connect
    client.on_disconnect = on_disconnect

    client.connect(args.mqtt_host, args.mqtt_port, keepalive=30)
    client.loop_start()

    return client


def publish_detection(client, args, score, model_name):

    payload = {
        "event": "wake_detected",
        "deviceId": args.device_id,
        "wakeWord": "joi",
        "model": model_name,
        "score": round(float(score), 4),
        "timestamp": int(time.time() * 1000)
    }

    try:
        client.publish(args.mqtt_topic, json.dumps(payload), qos=0, retain=False)
        LOG.warning("ATIVACAO! score=%.3f | MQTT=%s", score, args.mqtt_topic)
        return True

    except Exception:
        LOG.exception("Erro ao publicar deteccao.")

    return False


def publish_listen_end(client, args, status):

    try:
        client.publish(args.listen_end_topic, status, qos=0, retain=False)
        LOG.info("Escuta encerrada (%s) -> %s", status, args.listen_end_topic)

    except Exception:
        LOG.exception("Erro ao publicar fim da escuta.")


def publish_dropped(client, args, why):

    try:
        client.publish(args.dropped_topic, why, qos=0, retain=False)
        LOG.info("Fala descartada (%s) -> %s", why, args.dropped_topic)

    except Exception:
        LOG.exception("Erro ao publicar fala descartada.")


# =====================================================
# UDP
# =====================================================

def create_udp_socket(args):

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, UDP_BUFFER_SIZE)
    sock.bind((args.host, args.port))
    sock.settimeout(1.0)

    LOG.info("UDP iniciado em %s:%d", args.host, args.port)
    LOG.info("Buffer UDP: %d bytes", sock.getsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF))

    return sock


# =====================================================
# HTTP BACKEND
# =====================================================

_backend_conn = None


def _close_backend_conn():

    global _backend_conn

    if _backend_conn is not None:
        try:
            _backend_conn.close()
        except Exception:
            pass
        _backend_conn = None


def send_to_backend(args, text):

    global _backend_conn

    url = urlparse(args.backend_url)

    path = url.path or "/"

    if url.query:
        path += "?" + url.query

    body = json.dumps({"JOIId": args.joi_id, "message": text}).encode("utf-8")

    headers = {
        "Content-Type": "application/json; charset=utf-8",
        "Connection": "keep-alive"
    }

    for attempt in (1, 2):

        try:

            if _backend_conn is None:

                conn_cls = (
                    http.client.HTTPSConnection
                    if url.scheme == "https"
                    else http.client.HTTPConnection
                )

                _backend_conn = conn_cls(
                    url.hostname,
                    url.port,
                    timeout=args.backend_timeout
                )

            _backend_conn.request("POST", path, body=body, headers=headers)

            response = _backend_conn.getresponse()
            reply = response.read(300).decode("utf-8", errors="replace")

            if response.status < 400:
                LOG.info("Backend HTTP %d: %s", response.status, reply)
                return True

            LOG.error("Backend HTTP %d: %s", response.status, reply)

            if response.status < 500:
                return False

        except (OSError, http.client.HTTPException) as error:
            LOG.warning("Backend tentativa %d: %s", attempt, error)

        _close_backend_conn()

        if attempt == 1:
            time.sleep(0.2)

    return False


# =====================================================
# FILTRO DE TEXTO (ruido -> alucinacao do Whisper)
# =====================================================

def normalize_text(text):
    """Minusculas, sem acentos e com espacos colapsados (so para comparacao)."""

    t = unicodedata.normalize("NFD", text.lower())
    t = "".join(c for c in t if unicodedata.category(c) != "Mn")

    return re.sub(r"\s+", " ", t).strip()


_HALLUCINATIONS_NORM = tuple(normalize_text(p) for p in HALLUCINATION_PHRASES)


def is_noise_text(text, prompt=""):

    t = normalize_text(text)

    if any(p in t for p in _HALLUCINATIONS_NORM):
        return True

    # O Whisper as vezes "cospe" o initial_prompt quando so ha ruido.
    if prompt:

        p = normalize_text(prompt)

        if len(p) >= 10 and p in t:
            return True

    # "a a a a a" / "hm hm hm hm": loop de repeticao tipico de ruido
    words = re.findall(r"\w+", t)

    if len(words) >= 4 and len(set(words)) == 1:
        return True

    return False


def clean_text(text):
    """Limpeza leve da transcricao antes de enviar ao backend."""

    text = re.sub(r"\s+", " ", text).strip()

    # Remove pontuacao/espacos soltos no inicio ("... ola" -> "ola").
    text = re.sub(r"^[\s\.\,\-\u2026]+", "", text)

    return text


# =====================================================
# PRE-PROCESSAMENTO DE AUDIO
# =====================================================

def preprocess_audio(audio):
    """
    Prepara o audio do microfone I2S para o Whisper:
      1. remove offset DC;
      2. passa-alta ~80 Hz (ronco, vibracao, DC residual);
      3. normaliza o volume (INMP441 costuma chegar baixo);
      4. adiciona um pouco de silencio no inicio e no fim.
    """

    if audio.size == 0:
        return audio

    audio = audio - float(np.mean(audio))

    # Passa-alta via FFT (a fala tem no maximo 15 s, entao e barato).
    n = audio.size
    spectrum = np.fft.rfft(audio)
    freqs = np.fft.rfftfreq(n, d=1.0 / SAMPLE_RATE)

    ramp = HPF_CUTOFF_HZ * 0.5
    response = np.clip((freqs - ramp) / ramp, 0.0, 1.0)

    audio = np.fft.irfft(spectrum * response, n).astype(np.float32)

    # Normalizacao por percentil (robusta a cliques isolados).
    peak = float(np.percentile(np.abs(audio), 99.5))

    if peak > 1e-4:
        gain = min(NORMALIZE_MAX_GAIN, NORMALIZE_TARGET_PEAK / peak)
        audio = audio * gain

    audio = np.clip(audio, -1.0, 1.0).astype(np.float32)

    pad = np.zeros(int(SAMPLE_RATE * PAD_SECONDS), dtype=np.float32)

    return np.ascontiguousarray(np.concatenate([pad, audio, pad]))


def save_wav(path, audio_float):

    pcm = (np.clip(audio_float, -1.0, 1.0) * 32767.0).astype("<i2")

    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(SAMPLE_RATE)
        wav.writeframes(pcm.tobytes())


# =====================================================
# FASTER-WHISPER
# =====================================================

class SttService:

    def __init__(self, args, mqtt_client):

        from faster_whisper import WhisperModel

        self.args = args
        self.mqtt_client = mqtt_client

        self.dump_dir = None

        if args.stt_dump_dir:
            self.dump_dir = Path(args.stt_dump_dir)
            self.dump_dir.mkdir(parents=True, exist_ok=True)
            LOG.info("Salvando falas em %s", self.dump_dir)

        LOG.info("Carregando Faster-Whisper...")
        LOG.info(
            "Modelo=%s | Device=%s | Compute=%s | Threads=%d | Beam=%d | VAD=%s | Normalizar=%s",
            args.stt_model,
            args.stt_device,
            args.stt_compute,
            args.stt_threads,
            args.stt_beam,
            args.stt_vad,
            args.stt_normalize
        )

        self.model = WhisperModel(
            args.stt_model,
            device=args.stt_device,
            compute_type=args.stt_compute,
            cpu_threads=args.stt_threads,
            num_workers=1
        )

        LOG.info("Aquecendo modelo Whisper...")

        # Forca a primeira inferencia antes de receber requisicoes.
        self.transcribe(np.zeros(SAMPLE_RATE, dtype=np.float32))

        LOG.info("Faster-Whisper pronto.")

        self.jobs = queue.Queue(maxsize=3)

        self.worker = threading.Thread(
            target=self._worker,
            name="stt-worker",
            daemon=True
        )

        self.worker.start()

    def transcribe(self, audio):

        segments, _info = self.model.transcribe(
            audio,
            language=self.args.stt_language,
            task="transcribe",
            beam_size=self.args.stt_beam,
            best_of=3,
            patience=1.0,
            vad_filter=self.args.stt_vad,
            vad_parameters=(
                dict(
                    threshold=0.35,
                    min_silence_duration_ms=500,
                    speech_pad_ms=300
                )
                if self.args.stt_vad else None
            ),
            initial_prompt=self.args.stt_prompt or None,
            without_timestamps=True,
            condition_on_previous_text=False,
            temperature=list(STT_TEMPERATURES),
            no_speech_threshold=NO_SPEECH_PROB_MAX,
            log_prob_threshold=AVG_LOGPROB_MIN,
            compression_ratio_threshold=2.4
        )

        parts = []

        for segment in segments:

            if (
                segment.no_speech_prob > NO_SPEECH_PROB_MAX
                and segment.avg_logprob < AVG_LOGPROB_MIN
            ):
                LOG.info(
                    "Segmento descartado (no_speech=%.2f, logprob=%.2f): %r",
                    segment.no_speech_prob,
                    segment.avg_logprob,
                    segment.text.strip()
                )
                continue

            LOG.debug(
                "Segmento (no_speech=%.2f, logprob=%.2f): %r",
                segment.no_speech_prob,
                segment.avg_logprob,
                segment.text.strip()
            )

            parts.append(segment.text.strip())

        return clean_text(" ".join(parts))

    def submit(self, pcm_bytes):

        try:

            self.jobs.put_nowait(pcm_bytes)
            LOG.info("Audio enviado para fila STT. Fila=%d", self.jobs.qsize())
            return True

        except queue.Full:

            LOG.warning("Fila STT cheia. Audio descartado.")
            return False

    def _dump(self, raw_audio, processed_audio):

        if self.dump_dir is None:
            return

        try:
            stamp = time.strftime("%Y%m%d_%H%M%S")
            save_wav(self.dump_dir / f"{stamp}_raw.wav", raw_audio)
            save_wav(self.dump_dir / f"{stamp}_proc.wav", processed_audio)

        except Exception:
            LOG.exception("Erro ao salvar wav de depuracao.")

    def _worker(self):

        while True:

            pcm_bytes = self.jobs.get()

            try:

                # PCM16 -> float32 normalizado.
                raw_audio = (
                    np.frombuffer(pcm_bytes, dtype="<i2").astype(np.float32) / 32768.0
                )

                audio_duration = len(raw_audio) / SAMPLE_RATE

                if self.args.stt_normalize:
                    audio = preprocess_audio(raw_audio)
                else:
                    audio = np.ascontiguousarray(raw_audio)

                self._dump(raw_audio, audio)

                started = time.monotonic()
                text = self.transcribe(audio)
                stt_time = time.monotonic() - started

                rtf = stt_time / audio_duration if audio_duration > 0 else 0

                LOG.info(
                    "STT | Tempo=%.2fs | Audio=%.2fs | RTF=%.3f | Texto=%r",
                    stt_time,
                    audio_duration,
                    rtf,
                    text
                )

                if len(text) < 2 or is_noise_text(text, self.args.stt_prompt):

                    LOG.warning("STT vazio/ruido. Nada enviado ao backend.")
                    publish_dropped(self.mqtt_client, self.args, "stt_empty")
                    continue

                started = time.monotonic()
                success = send_to_backend(self.args, text)

                LOG.info(
                    "Backend | Tempo=%.2fs | Sucesso=%s",
                    time.monotonic() - started,
                    success
                )

                if not success:
                    publish_dropped(self.mqtt_client, self.args, "backend_failed")

            except Exception:

                LOG.exception("Erro no STT/backend.")
                publish_dropped(self.mqtt_client, self.args, "error")

            finally:
                self.jobs.task_done()


# =====================================================
# VAD
# =====================================================

def frame_rms(pcm):

    samples = np.frombuffer(pcm, dtype="<i2").astype(np.float32)

    if samples.size == 0:
        return 0.0

    return float(np.sqrt(np.mean(samples * samples)))


class Utterance:

    def __init__(self, args, no_speech_timeout):

        self.args = args
        self.no_speech_timeout = no_speech_timeout

        self.audio = bytearray()

        # Ultimos 400 ms de audio.
        self.pre_buffer = deque(maxlen=PRE_BUFFER_FRAMES)

        self.got_audio = False
        self.speech_started = False

        self.speech_frames = 0
        self.speech_ms = 0
        self.silence_ms = 0
        self.total_ms = 0

        self.last_speech_bytes = 0

        self.peak = 0.0

        # Piso de ruido: calibrado com a mediana dos primeiros frames.
        self.calib = []
        self.noise_floor = None

    def _reset_speech(self):
        """Falso inicio (ruido curto): descarta e volta a esperar fala."""

        self.speech_started = False
        self.speech_frames = 0
        self.speech_ms = 0
        self.silence_ms = 0
        self.last_speech_bytes = 0
        self.audio = bytearray()
        self.pre_buffer.clear()

    def feed(self, pcm):

        self.got_audio = True

        rms = frame_rms(pcm)

        self.total_ms += ESP_FRAME_MS
        self.peak = max(rms, self.peak * 0.99)

        # ---------------------------------------------
        # CALIBRACAO DO RUIDO AMBIENTE
        # ---------------------------------------------

        if self.noise_floor is None:

            self.pre_buffer.append(pcm)
            self.calib.append(rms)

            if len(self.calib) >= CALIBRATION_FRAMES:

                self.noise_floor = max(1.0, float(np.median(self.calib)))

                LOG.info(
                    "Ruido ambiente calibrado: RMS=%.0f | limiar de fala=%.0f",
                    self.noise_floor,
                    max(
                        self.args.vad_rms,
                        self.args.vad_noise_mult * self.noise_floor
                    )
                )

            return None

        threshold = max(
            self.args.vad_rms,
            self.args.vad_noise_mult * self.noise_floor,
            self.args.vad_rel * self.peak
        )

        is_speech = rms >= threshold

        # ---------------------------------------------
        # ANTES DA DETECCAO DA FALA
        # ---------------------------------------------

        if not self.speech_started:

            self.pre_buffer.append(pcm)

            if is_speech:

                self.speech_frames += 1

            else:

                rate = 0.2 if rms < self.noise_floor else 0.02
                self.noise_floor += (rms - self.noise_floor) * rate

                if self.speech_frames > 0:
                    self.speech_frames -= 1

            # Confirmacao do inicio da fala.
            if self.speech_frames >= SPEECH_START_FRAMES:

                self.speech_started = True
                self.speech_ms = self.speech_frames * ESP_FRAME_MS

                # Recupera o audio anterior.
                self.audio.extend(b"".join(self.pre_buffer))
                self.last_speech_bytes = len(self.audio)

                LOG.info("Fala detectada.")

            elif self.total_ms >= self.no_speech_timeout * 1000:

                return "no_speech"

        # ---------------------------------------------
        # DEPOIS DA DETECCAO DA FALA
        # ---------------------------------------------

        else:

            self.audio.extend(pcm)

            if is_speech:

                self.silence_ms = 0
                self.speech_ms += ESP_FRAME_MS
                self.last_speech_bytes = len(self.audio)

            else:

                self.silence_ms += ESP_FRAME_MS

                # Piso acompanha o ruido tambem durante a fala (so frames abaixo do limiar).
                rate = 0.2 if rms < self.noise_floor else 0.01
                self.noise_floor += (rms - self.noise_floor) * rate

            if self.args.vad_debug and self.total_ms % 500 == 0:

                LOG.info(
                    "[VAD] RMS=%.0f | Limiar=%.0f | Ruido=%.0f | "
                    "Pico=%.0f | Fala=%dms | Silencio=%dms",
                    rms,
                    threshold,
                    self.noise_floor,
                    self.peak,
                    self.speech_ms,
                    self.silence_ms
                )

            if self.silence_ms >= self.args.end_silence * 1000:

                if self.speech_ms < self.args.min_speech * 1000:

                    LOG.info(
                        "Som curto (%dms) tratado como ruido; continuo ouvindo.",
                        self.speech_ms
                    )
                    self._reset_speech()

                else:
                    return "ok"

        # ---------------------------------------------
        # TEMPO MAXIMO
        # ---------------------------------------------

        if self.total_ms >= self.args.max_utterance * 1000:

            return "ok" if self.speech_started else "no_speech"

        return None

    def stalled_result(self):

        return "ok" if self.speech_started else "no_speech"

    def trimmed_audio(self):

        trail = int(SAMPLE_RATE * 2 * TRAIL_SECONDS) & ~1

        end = min(len(self.audio), self.last_speech_bytes + trail)

        return bytes(self.audio[:end])


# =====================================================
# SERVIDOR JOI
# =====================================================

class JoiServer:

    def __init__(self, sock, model, args, mqtt_client, stt):

        self.sock = sock
        self.model = model
        self.args = args
        self.mqtt_client = mqtt_client
        self.stt = stt

        # Wake word.
        self.audio_buffer = bytearray()
        self.wake_hits = {}

        self.expected_sequence = None
        self.last_packet_time = None

        # Escuta.
        self.session = None
        self.listen_deadline = 0.0

        self.state = {
            "total_packets": 0,
            "lost_packets": 0,
            "out_of_order": 0,
            "last_detection": 0.0,
            "last_log": 0.0
        }

    def reset_wake_state(self):

        self.audio_buffer.clear()
        self.expected_sequence = None
        self.wake_hits.clear()
        reset_model(self.model)

    # ---------------------------------------------
    # LOOP PRINCIPAL
    # ---------------------------------------------

    def run(self):

        LOG.info("Escutando UDP em %s:%d", self.args.host, self.args.port)
        LOG.info("Pacote esperado: %d bytes", EXPECTED_PACKET_BYTES)
        LOG.info(
            "Wake threshold=%.2f | Hits=%d | Cooldown=%.1fs",
            self.args.threshold,
            self.args.wake_hits,
            self.args.cooldown
        )
        LOG.info(
            "Conversa continua: silencio de %.1fs volta para a wake word",
            self.args.followup_timeout
        )
        LOG.info(
            "Whisper=%s | Threads=%d | Device=%s",
            self.args.stt_model,
            self.args.stt_threads,
            self.args.stt_device
        )
        LOG.info("Backend=%s | JOIId=%d", self.args.backend_url, self.args.joi_id)

        while True:

            try:
                packet, address = self.sock.recvfrom(2048)

            except socket.timeout:
                self.check_timeouts()
                continue

            except OSError:
                LOG.exception("Erro UDP.")
                break

            self.handle_packet(packet, address)
            self.check_timeouts()

    # ---------------------------------------------
    # RECEBIMENTO DE PACOTES
    # ---------------------------------------------

    def handle_packet(self, packet, address):

        size = len(packet)

        # Pacote de controle: botao (manual) ou continuacao da conversa.
        if size == UDP_HEADER_BYTES:

            _seq, flags = struct.unpack(HEADER_FMT, packet)

            if self.session is None:

                if flags & FLAG_FOLLOWUP:

                    LOG.info("Continuacao da conversa (%s)", address[0])
                    self.start_listening(followup=True)

                elif flags & FLAG_MANUAL:

                    LOG.info("Ativacao manual recebida de %s", address[0])
                    self.start_listening()

            return

        if size != EXPECTED_PACKET_BYTES:
            LOG.debug("Pacote invalido: %d bytes", size)
            return

        sequence, flags = struct.unpack(HEADER_FMT, packet[:UDP_HEADER_BYTES])

        pcm = packet[UDP_HEADER_BYTES:]

        now = time.monotonic()

        # ---------------------------------------------
        # DETECCAO DE PAUSA NO STREAM
        # ---------------------------------------------

        if (
            self.last_packet_time is not None
            and now - self.last_packet_time > STREAM_GAP_SECONDS
        ):

            LOG.info("Stream retomado apos %.2fs.", now - self.last_packet_time)
            self.reset_wake_state()

        self.last_packet_time = now

        # ---------------------------------------------
        # SEQUENCIA UDP
        # ---------------------------------------------

        if self.expected_sequence is not None:

            delta = (sequence - self.expected_sequence) & 0xFFFFFFFF

            if delta != 0:

                if delta < 0x80000000:

                    self.state["lost_packets"] += delta

                    LOG.warning(
                        "Perda UDP: esperava=%d recebeu=%d perdidos=%d",
                        self.expected_sequence,
                        sequence,
                        delta
                    )

                    self.audio_buffer.clear()
                    self.wake_hits.clear()

                else:

                    self.state["out_of_order"] += 1
                    return

        self.expected_sequence = (sequence + 1) & 0xFFFFFFFF

        self.state["total_packets"] += 1

        # ---------------------------------------------
        # AUDIO DA FALA
        # ---------------------------------------------

        if flags & FLAG_UTTERANCE:

            if self.session is not None:
                self.feed_utterance(pcm)

            return

        # ---------------------------------------------
        # AUDIO DA WAKE WORD
        # ---------------------------------------------

        if self.session is not None:
            return

        self.process_wake_audio(pcm)

    # ---------------------------------------------
    # WAKE WORD
    # ---------------------------------------------

    def process_wake_audio(self, pcm):

        self.audio_buffer.extend(pcm)

        while len(self.audio_buffer) >= FRAME_BYTES:

            frame_bytes = bytes(self.audio_buffer[:FRAME_BYTES])

            del self.audio_buffer[:FRAME_BYTES]

            frame = np.frombuffer(frame_bytes, dtype="<i2").copy()

            try:
                detected = self.process_audio_frame(frame)

            except Exception:
                LOG.exception("Erro no modelo wake word.")
                continue

            if detected:

                self.reset_wake_state()
                self.start_listening()

                break

    def process_audio_frame(self, frame):

        prediction = self.model.predict(frame)

        now = time.monotonic()

        detected = False

        for name, score in prediction.items():

            score = float(score)

            if now - self.state["last_log"] >= self.args.log_every:

                LOG.info(
                    "Modelo=%s | Confianca=%.3f | Pacotes=%d | Perdidos=%d",
                    name,
                    score,
                    self.state["total_packets"],
                    self.state["lost_packets"]
                )

                self.state["last_log"] = now

            # Exige N frames consecutivos acima do limiar (ignora picos isolados de ruido).
            if score >= self.args.threshold:
                hits = self.wake_hits.get(name, 0) + 1
            else:
                hits = 0

            self.wake_hits[name] = hits

            if (
                hits >= self.args.wake_hits
                and now - self.state["last_detection"] >= self.args.cooldown
            ):

                publish_detection(self.mqtt_client, self.args, score, name)

                self.state["last_detection"] = now
                self.wake_hits[name] = 0

                detected = True

        return detected

    # ---------------------------------------------
    # ESCUTA
    # ---------------------------------------------

    def start_listening(self, followup=False):

        timeout = (
            self.args.followup_timeout
            if followup
            else self.args.no_speech_timeout
        )

        self.session = Utterance(self.args, timeout)

        self.listen_deadline = time.monotonic() + self.args.start_timeout

        LOG.info(
            "Escutando fala%s. Aguardando audio do ESP32...",
            " (continuacao, silencio max %.1fs)" % timeout if followup else ""
        )

    def feed_utterance(self, pcm):

        reason = self.session.feed(pcm)

        if reason is not None:
            self.finish_listening(reason)

    def finish_listening(self, reason):

        session = self.session

        self.session = None

        # Reseta estado da wake word.
        self.reset_wake_state()

        publish_listen_end(self.mqtt_client, self.args, reason)

        if reason != "ok":
            return

        pcm = session.trimmed_audio()

        if len(pcm) < int(SAMPLE_RATE * 2 * MIN_UTTERANCE_SECONDS):

            LOG.warning("Fala curta demais. Descartada.")
            publish_dropped(self.mqtt_client, self.args, "too_short")
            return

        LOG.info("Fala capturada: %.2fs. Enviando para STT.", len(pcm) / (SAMPLE_RATE * 2))

        if not self.stt.submit(pcm):
            publish_dropped(self.mqtt_client, self.args, "queue_full")

    # ---------------------------------------------
    # TIMEOUTS
    # ---------------------------------------------

    def check_timeouts(self):

        if self.session is None:
            return

        now = time.monotonic()

        if not self.session.got_audio:

            if now > self.listen_deadline:

                LOG.warning("ESP32 nao enviou audio a tempo.")
                self.finish_listening("timeout")

            return

        if (
            self.last_packet_time is not None
            and now - self.last_packet_time > UTTERANCE_STALL_SECONDS
        ):

            LOG.warning("Stream interrompido durante a fala.")
            self.finish_listening(self.session.stalled_result())


# =====================================================
# MAIN
# =====================================================

def main():

    args = parse_args()

    logging.basicConfig(
        level=logging.INFO,
        format="%(asctime)s %(levelname)s %(name)s: %(message)s"
    )

    mqtt_client = None
    sock = None

    try:

        LOG.info("=" * 55)
        LOG.info("INICIANDO SERVIDOR JOI")
        LOG.info("=" * 55)

        LOG.info(
            "STT: %s | %s | %s | %d threads",
            args.stt_model,
            args.stt_device,
            args.stt_compute,
            args.stt_threads
        )

        # 1. Wake word.
        model = create_wake_model(args.model, args.wake_vad)

        LOG.info("Wake word carregada: %s", args.model)

        # 2. MQTT (antes do STT: o worker publica "fala descartada").
        mqtt_client = connect_mqtt(args)

        # 3. Faster-Whisper.
        stt = SttService(args, mqtt_client)

        # 4. UDP.
        sock = create_udp_socket(args)

        LOG.info("=" * 55)
        LOG.info("SERVIDOR JOI PRONTO")
        LOG.info("=" * 55)

        server = JoiServer(sock, model, args, mqtt_client, stt)

        server.run()

    except KeyboardInterrupt:

        LOG.info("Encerrando servidor...")

    except Exception:

        LOG.exception("Erro fatal no servidor.")

    finally:

        if sock is not None:
            sock.close()

        if mqtt_client is not None:
            mqtt_client.loop_stop()
            mqtt_client.disconnect()

        _close_backend_conn()

        LOG.info("Servidor encerrado.")


if __name__ == "__main__":
    main()

import argparse
import http.client
import json
import logging
import queue
import socket
import struct
import threading
import time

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

UDP_BUFFER_SIZE = 1024 * 1024

STREAM_GAP_SECONDS = 0.5
UTTERANCE_STALL_SECONDS = 2.0

SPEECH_START_FRAMES = 8

# Audio mantido antes da deteccao da fala.
PRE_BUFFER_FRAMES = 10  # 200 ms

TRAIL_SECONDS = 0.15
MIN_UTTERANCE_SECONDS = 0.3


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
    parser.add_argument("--cooldown", type=float, default=3.0)
    parser.add_argument("--log-every", type=float, default=2.0)

    # MQTT
    parser.add_argument("--mqtt-host", default="127.0.0.1")
    parser.add_argument("--mqtt-port", type=int, default=1883)

    parser.add_argument(
        "--mqtt-topic",
        default="joi/1/wake/detected"
    )

    parser.add_argument(
        "--listen-end-topic",
        default="joi/1/listen/end"
    )

    parser.add_argument("--device-id", default="joi-1")

    # VAD
    parser.add_argument("--vad-rms", type=float, default=500.0)

    parser.add_argument(
        "--vad-noise-mult",
        type=float,
        default=3.0
    )

    parser.add_argument(
        "--vad-rel",
        type=float,
        default=0.10
    )

    parser.add_argument(
        "--end-silence",
        type=float,
        default=0.5
    )

    parser.add_argument(
        "--no-speech-timeout",
        type=float,
        default=4.0
    )

    parser.add_argument(
        "--max-utterance",
        type=float,
        default=15.0
    )

    parser.add_argument(
        "--start-timeout",
        type=float,
        default=4.0
    )

    parser.add_argument("--vad-debug", action="store_true")

    # Faster-Whisper
    parser.add_argument(
        "--stt-model",
        default="base",
        help="tiny | base | small | medium | large-v3"
    )

    parser.add_argument("--stt-language", default="pt")

    parser.add_argument(
        "--stt-device",
        default="cpu"
    )

    parser.add_argument(
        "--stt-compute",
        default="int8"
    )

    parser.add_argument(
        "--stt-beam",
        type=int,
        default=1
    )

    parser.add_argument(
        "--stt-threads",
        type=int,
        default=4
    )

    # Backend Spring Boot
    parser.add_argument(
        "--backend-url",
        default="http://localhost:8080/api/v1/chat"
    )

    parser.add_argument("--joi-id", type=int, default=1)

    parser.add_argument(
        "--backend-timeout",
        type=float,
        default=60.0
    )

    return parser.parse_args()


# =====================================================
# OPENWAKEWORD
# =====================================================

def create_wake_model(model_arg):

    model_path = Path(model_arg)

    if model_path.suffix.lower() == ".onnx":

        if not model_path.is_file():
            raise FileNotFoundError(
                f"Modelo ONNX nao encontrado: {model_path}"
            )

        LOG.info("Carregando modelo personalizado: %s", model_path)

        return Model(
            wakeword_models=[str(model_path)],
            inference_framework="onnx"
        )

    LOG.info("Carregando openWakeWord: %s", model_arg)

    return Model(
        wakeword_models=[model_arg],
        inference_framework="onnx"
    )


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

    def on_connect(
        client,
        userdata,
        flags,
        reason_code,
        properties
    ):

        if reason_code == 0:
            LOG.info(
                "MQTT conectado: %s:%d",
                args.mqtt_host,
                args.mqtt_port
            )
        else:
            LOG.error("Falha MQTT: %s", reason_code)

    def on_disconnect(
        client,
        userdata,
        disconnect_flags,
        reason_code,
        properties
    ):

        if reason_code != 0:
            LOG.warning("MQTT desconectado: %s", reason_code)

    client.on_connect = on_connect
    client.on_disconnect = on_disconnect

    client.connect(
        args.mqtt_host,
        args.mqtt_port,
        keepalive=30
    )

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

        client.publish(
            args.mqtt_topic,
            json.dumps(payload),
            qos=0,
            retain=False
        )

        LOG.warning(
            "ATIVACAO! score=%.3f | MQTT=%s",
            score,
            args.mqtt_topic
        )

        return True

    except Exception:
        LOG.exception("Erro ao publicar deteccao.")

    return False


def publish_listen_end(client, args, status):

    try:

        client.publish(
            args.listen_end_topic,
            status,
            qos=0,
            retain=False
        )

        LOG.info(
            "Escuta encerrada (%s) -> %s",
            status,
            args.listen_end_topic
        )

    except Exception:
        LOG.exception("Erro ao publicar fim da escuta.")


# =====================================================
# UDP
# =====================================================

def create_udp_socket(args):

    sock = socket.socket(
        socket.AF_INET,
        socket.SOCK_DGRAM
    )

    sock.setsockopt(
        socket.SOL_SOCKET,
        socket.SO_RCVBUF,
        UDP_BUFFER_SIZE
    )

    sock.bind((args.host, args.port))
    sock.settimeout(1.0)

    LOG.info(
        "UDP iniciado em %s:%d",
        args.host,
        args.port
    )

    LOG.info(
        "Buffer UDP: %d bytes",
        sock.getsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF)
    )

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

    body = json.dumps({
        "JOIId": args.joi_id,
        "message": text
    }).encode("utf-8")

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

            _backend_conn.request(
                "POST",
                path,
                body=body,
                headers=headers
            )

            response = _backend_conn.getresponse()

            reply = response.read(300).decode(
                "utf-8",
                errors="replace"
            )

            if response.status < 400:

                LOG.info(
                    "Backend HTTP %d: %s",
                    response.status,
                    reply
                )

                return True

            LOG.error(
                "Backend HTTP %d: %s",
                response.status,
                reply
            )

            if response.status < 500:
                return False

        except (OSError, http.client.HTTPException) as error:

            LOG.warning(
                "Backend tentativa %d: %s",
                attempt,
                error
            )

        _close_backend_conn()

        if attempt == 1:
            time.sleep(0.2)

    return False


# =====================================================
# FASTER-WHISPER
# =====================================================

class SttService:

    def __init__(self, args):

        from faster_whisper import WhisperModel

        self.args = args

        LOG.info(
            "Carregando Faster-Whisper..."
        )

        LOG.info(
            "Modelo=%s | Device=%s | Compute=%s | Threads=%d",
            args.stt_model,
            args.stt_device,
            args.stt_compute,
            args.stt_threads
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
        self.transcribe(
            np.zeros(SAMPLE_RATE, dtype=np.float32)
        )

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
            beam_size=self.args.stt_beam,
            best_of=1,
            vad_filter=False,
            without_timestamps=True,
            condition_on_previous_text=False,
            temperature=0.0
        )

        return " ".join(
            segment.text.strip()
            for segment in segments
        ).strip()

    def submit(self, pcm_bytes):

        try:

            self.jobs.put_nowait(pcm_bytes)

            LOG.info(
                "Audio enviado para fila STT. Fila=%d",
                self.jobs.qsize()
            )

        except queue.Full:

            LOG.warning(
                "Fila STT cheia. Audio descartado."
            )

    def _worker(self):

        while True:

            pcm_bytes = self.jobs.get()

            try:

                # PCM16 -> float32 normalizado.
                audio = (
                    np.frombuffer(
                        pcm_bytes,
                        dtype="<i2"
                    ).astype(np.float32) / 32768.0
                )

                audio_duration = len(audio) / SAMPLE_RATE

                started = time.monotonic()

                text = self.transcribe(audio)

                stt_time = time.monotonic() - started

                rtf = (
                    stt_time / audio_duration
                    if audio_duration > 0
                    else 0
                )

                LOG.info(
                    "STT | Tempo=%.2fs | Audio=%.2fs | "
                    "RTF=%.3f | Texto=%r",
                    stt_time,
                    audio_duration,
                    rtf,
                    text
                )

                if len(text) < 2:

                    LOG.warning(
                        "STT vazio. Nada enviado ao backend."
                    )

                    continue

                started = time.monotonic()

                success = send_to_backend(
                    self.args,
                    text
                )

                LOG.info(
                    "Backend | Tempo=%.2fs | Sucesso=%s",
                    time.monotonic() - started,
                    success
                )

            except Exception:

                LOG.exception("Erro no STT/backend.")

            finally:
                self.jobs.task_done()


# =====================================================
# VAD
# =====================================================

def frame_rms(pcm):

    samples = np.frombuffer(
        pcm,
        dtype="<i2"
    ).astype(np.float32)

    if samples.size == 0:
        return 0.0

    return float(
        np.sqrt(np.mean(samples * samples))
    )


class Utterance:

    def __init__(self, args):

        self.args = args

        self.audio = bytearray()

        # Ultimos 200 ms de audio.
        self.pre_buffer = deque(
            maxlen=PRE_BUFFER_FRAMES
        )

        self.got_audio = False
        self.speech_started = False

        self.speech_frames = 0
        self.silence_ms = 0
        self.total_ms = 0

        self.last_speech_bytes = 0

        self.peak = 0.0
        self.noise_floor = None

    def feed(self, pcm):

        self.got_audio = True

        rms = frame_rms(pcm)

        self.total_ms += ESP_FRAME_MS

        if self.noise_floor is None:
            self.noise_floor = rms

        self.peak = max(
            rms,
            self.peak * 0.99
        )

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

                rate = (
                    0.2
                    if rms < self.noise_floor
                    else 0.02
                )

                self.noise_floor += (
                    (rms - self.noise_floor) * rate
                )

                if self.speech_frames > 0:
                    self.speech_frames -= 1

            # Confirmacao do inicio da fala.
            if self.speech_frames >= SPEECH_START_FRAMES:

                self.speech_started = True

                # Recupera os 200 ms anteriores.
                self.audio.extend(
                    b"".join(self.pre_buffer)
                )

                self.last_speech_bytes = len(self.audio)

                LOG.info("Fala detectada.")

            elif (
                self.total_ms
                >= self.args.no_speech_timeout * 1000
            ):

                return "no_speech"

        # ---------------------------------------------
        # DEPOIS DA DETECCAO DA FALA
        # ---------------------------------------------

        else:

            self.audio.extend(pcm)

            if is_speech:

                self.silence_ms = 0

                self.last_speech_bytes = len(
                    self.audio
                )

            else:

                self.silence_ms += ESP_FRAME_MS

            if (
                self.args.vad_debug
                and self.total_ms % 500 == 0
            ):

                LOG.info(
                    "[VAD] RMS=%.0f | Limiar=%.0f | "
                    "Ruido=%.0f | Pico=%.0f | "
                    "Silencio=%dms",
                    rms,
                    threshold,
                    self.noise_floor,
                    self.peak,
                    self.silence_ms
                )

            if (
                self.silence_ms
                >= self.args.end_silence * 1000
            ):

                return "ok"

        # ---------------------------------------------
        # TEMPO MAXIMO
        # ---------------------------------------------

        if (
            self.total_ms
            >= self.args.max_utterance * 1000
        ):

            return (
                "ok"
                if self.speech_started
                else "no_speech"
            )

        return None

    def stalled_result(self):

        return (
            "ok"
            if self.speech_started
            else "no_speech"
        )

    def trimmed_audio(self):

        trail = int(
            SAMPLE_RATE * 2 * TRAIL_SECONDS
        ) & ~1

        end = min(
            len(self.audio),
            self.last_speech_bytes + trail
        )

        return bytes(
            self.audio[:end]
        )


# =====================================================
# SERVIDOR JOI
# =====================================================

class JoiServer:

    def __init__(
        self,
        sock,
        model,
        args,
        mqtt_client,
        stt
    ):

        self.sock = sock
        self.model = model
        self.args = args
        self.mqtt_client = mqtt_client
        self.stt = stt

        # Wake word.
        self.audio_buffer = bytearray()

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

    # ---------------------------------------------
    # LOOP PRINCIPAL
    # ---------------------------------------------

    def run(self):

        LOG.info(
            "Escutando UDP em %s:%d",
            self.args.host,
            self.args.port
        )

        LOG.info(
            "Pacote esperado: %d bytes",
            EXPECTED_PACKET_BYTES
        )

        LOG.info(
            "Wake threshold=%.2f | Cooldown=%.1fs",
            self.args.threshold,
            self.args.cooldown
        )

        LOG.info(
            "Whisper=%s | Threads=%d | Device=%s",
            self.args.stt_model,
            self.args.stt_threads,
            self.args.stt_device
        )

        LOG.info(
            "Backend=%s | JOIId=%d",
            self.args.backend_url,
            self.args.joi_id
        )

        while True:

            try:

                packet, address = self.sock.recvfrom(2048)

            except socket.timeout:

                self.check_timeouts()
                continue

            except OSError:

                LOG.exception("Erro UDP.")
                break

            self.handle_packet(
                packet,
                address
            )

            self.check_timeouts()

    # ---------------------------------------------
    # RECEBIMENTO DE PACOTES
    # ---------------------------------------------

    def handle_packet(self, packet, address):

        size = len(packet)

        # Ativacao manual pelo botao.
        if size == UDP_HEADER_BYTES:

            _seq, flags = struct.unpack(
                HEADER_FMT,
                packet
            )

            if (
                flags & FLAG_MANUAL
                and self.session is None
            ):

                LOG.info(
                    "Ativacao manual recebida de %s",
                    address[0]
                )

                self.start_listening()

            return

        if size != EXPECTED_PACKET_BYTES:

            LOG.debug(
                "Pacote invalido: %d bytes",
                size
            )

            return

        sequence, flags = struct.unpack(
            HEADER_FMT,
            packet[:UDP_HEADER_BYTES]
        )

        pcm = packet[UDP_HEADER_BYTES:]

        now = time.monotonic()

        # ---------------------------------------------
        # DETECCAO DE PAUSA NO STREAM
        # ---------------------------------------------

        if (
            self.last_packet_time is not None
            and now - self.last_packet_time > STREAM_GAP_SECONDS
        ):

            LOG.info(
                "Stream retomado apos %.2fs.",
                now - self.last_packet_time
            )

            self.audio_buffer.clear()
            self.expected_sequence = None

            reset_model(self.model)

        self.last_packet_time = now

        # ---------------------------------------------
        # SEQUENCIA UDP
        # ---------------------------------------------

        if self.expected_sequence is not None:

            delta = (
                sequence - self.expected_sequence
            ) & 0xFFFFFFFF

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

                else:

                    self.state["out_of_order"] += 1
                    return

        self.expected_sequence = (
            sequence + 1
        ) & 0xFFFFFFFF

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

            frame_bytes = bytes(
                self.audio_buffer[:FRAME_BYTES]
            )

            del self.audio_buffer[:FRAME_BYTES]

            frame = np.frombuffer(
                frame_bytes,
                dtype="<i2"
            ).copy()

            try:

                detected = self.process_audio_frame(
                    frame
                )

            except Exception:

                LOG.exception("Erro no modelo wake word.")
                continue

            if detected:

                self.audio_buffer.clear()

                reset_model(self.model)

                self.start_listening()

                break

    def process_audio_frame(self, frame):

        prediction = self.model.predict(frame)

        now = time.monotonic()

        detected = False

        for name, score in prediction.items():

            score = float(score)

            if (
                now - self.state["last_log"]
                >= self.args.log_every
            ):

                LOG.info(
                    "Modelo=%s | Confianca=%.3f | "
                    "Pacotes=%d | Perdidos=%d",
                    name,
                    score,
                    self.state["total_packets"],
                    self.state["lost_packets"]
                )

                self.state["last_log"] = now

            if (
                score >= self.args.threshold
                and now - self.state["last_detection"]
                >= self.args.cooldown
            ):

                publish_detection(
                    self.mqtt_client,
                    self.args,
                    score,
                    name
                )

                self.state["last_detection"] = now

                detected = True

        return detected

    # ---------------------------------------------
    # ESCUTA
    # ---------------------------------------------

    def start_listening(self):

        self.session = Utterance(
            self.args
        )

        self.listen_deadline = (
            time.monotonic()
            + self.args.start_timeout
        )

        LOG.info(
            "Escutando fala. Aguardando audio do ESP32..."
        )

    def feed_utterance(self, pcm):

        reason = self.session.feed(pcm)

        if reason is not None:

            self.finish_listening(reason)

    def finish_listening(self, reason):

        session = self.session

        self.session = None

        # Reseta estado da wake word.
        self.audio_buffer.clear()
        self.expected_sequence = None

        reset_model(self.model)

        publish_listen_end(
            self.mqtt_client,
            self.args,
            reason
        )

        if reason != "ok":
            return

        pcm = session.trimmed_audio()

        if (
            len(pcm)
            < int(
                SAMPLE_RATE
                * 2
                * MIN_UTTERANCE_SECONDS
            )
        ):

            LOG.warning(
                "Fala curta demais. Descartada."
            )

            return

        LOG.info(
            "Fala capturada: %.2fs. Enviando para STT.",
            len(pcm) / (SAMPLE_RATE * 2)
        )

        self.stt.submit(pcm)

    # ---------------------------------------------
    # TIMEOUTS
    # ---------------------------------------------

    def check_timeouts(self):

        if self.session is None:
            return

        now = time.monotonic()

        if not self.session.got_audio:

            if now > self.listen_deadline:

                LOG.warning(
                    "ESP32 nao enviou audio a tempo."
                )

                self.finish_listening("timeout")

            return

        if (
            self.last_packet_time is not None
            and now - self.last_packet_time
            > UTTERANCE_STALL_SECONDS
        ):

            LOG.warning(
                "Stream interrompido durante a fala."
            )

            self.finish_listening(
                self.session.stalled_result()
            )


# =====================================================
# MAIN
# =====================================================

def main():

    args = parse_args()

    logging.basicConfig(
        level=logging.INFO,
        format=(
            "%(asctime)s %(levelname)s "
            "%(name)s: %(message)s"
        )
    )

    mqtt_client = None
    sock = None

    try:

        LOG.info("=" * 55)
        LOG.info("INICIANDO SERVIDOR JOI")
        LOG.info("=" * 55)

        LOG.info(
            "STT: %s | CPU | %s | %d threads",
            args.stt_model,
            args.stt_compute,
            args.stt_threads
        )

        # 1. Wake word.
        model = create_wake_model(
            args.model
        )

        LOG.info(
            "Wake word carregada: %s",
            args.model
        )

        # 2. Faster-Whisper.
        stt = SttService(args)

        # 3. MQTT.
        mqtt_client = connect_mqtt(args)

        # 4. UDP.
        sock = create_udp_socket(args)

        LOG.info("=" * 55)
        LOG.info("SERVIDOR JOI PRONTO")
        LOG.info("=" * 55)

        server = JoiServer(
            sock,
            model,
            args,
            mqtt_client,
            stt
        )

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

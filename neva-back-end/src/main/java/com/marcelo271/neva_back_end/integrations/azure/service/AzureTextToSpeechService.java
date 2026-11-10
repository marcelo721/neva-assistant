package com.marcelo271.neva_back_end.integrations.azure.service;

import com.marcelo271.neva_back_end.integrations.azure.config.AzureSpeechConfig;
import com.marcelo271.neva_back_end.integrations.azure.interfaces.TextToSpeechService;
import com.marcelo271.neva_back_end.mqtt.TtsMqttService;
import com.microsoft.cognitiveservices.speech.*;
import jakarta.annotation.PreDestroy;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;
import org.springframework.boot.context.event.ApplicationReadyEvent;
import org.springframework.context.event.EventListener;
import org.springframework.stereotype.Service;

import java.util.Arrays;
import java.util.List;

@Service
public class AzureTextToSpeechService implements TextToSpeechService {

    private static final Logger log = LoggerFactory.getLogger(AzureTextToSpeechService.class);

    private static final String LANGUAGE = "pt-BR";
    private static final String VOICE = "pt-BR-Harper:MAI-Voice-2";

    private static final int MQTT_SLICE_BYTES = 1024;        // buffer MQTT do ESP32 = 2 KB
    private static final int BYTES_PER_SECOND = 16000 * 2;   // PCM16 mono 16 kHz
    private static final long MAX_LEAD_MS = 1500;            // buffer do ESP32 guarda ~2 s

    private final SpeechConfig speechConfig;
    private final SpeechSynthesizer synthesizer;
    private final TtsMqttService ttsMqttService;

    // Controle de ritmo (usado só dentro de speakStream, que é synchronized)
    private long paceStartNs;
    private long paceBytes;

    public AzureTextToSpeechService(TtsMqttService ttsMqttService, AzureSpeechConfig config) {
        this.ttsMqttService = ttsMqttService;

        speechConfig = SpeechConfig.fromSubscription(config.getKey(), config.getRegion());
        speechConfig.setSpeechSynthesisLanguage(LANGUAGE);
        speechConfig.setSpeechSynthesisVoiceName(VOICE);
        speechConfig.setSpeechSynthesisOutputFormat(
                SpeechSynthesisOutputFormat.Raw16Khz16BitMonoPcm);

        // Sem listeners de evento: o áudio é lido por AudioDataStream, em ordem.
        synthesizer = new SpeechSynthesizer(speechConfig, null);
    }

    @EventListener(ApplicationReadyEvent.class)
    public void warmUp() {
        try {
            synthesize("Olá.");
            log.info("Azure TTS aquecido.");
        } catch (Exception e) {
            log.warn("Falha no aquecimento do TTS: {}", e.getMessage());
        }
    }

    @Override
    public void synthesizeAndStream(Long deviceId, String text) {
        speakStream(deviceId, List.of(text));
    }

    @Override
    public synchronized void speakStream(Long deviceId, Iterable<String> sentences) {
        long t0 = System.nanoTime();
        boolean started = false;
        boolean[] firstChunk = {true};

        paceStartNs = 0;
        paceBytes = 0;

        try {
            for (String sentence : sentences) {
                if (sentence == null || sentence.isBlank()) continue;

                if (!started) {
                    ttsMqttService.startAudio(deviceId);
                    started = true;
                }
                streamSentence(deviceId, sentence, t0, firstChunk);
            }
        } catch (Exception e) {
            log.error("Erro no streaming TTS: {}", e.getMessage(), e);
            throw new RuntimeException("Erro no streaming TTS", e);
        } finally {
            // O END só sai depois de TODOS os chunks terem sido enviados.
            if (started) {
                try {
                    ttsMqttService.endAudio(deviceId);
                } catch (Exception e) {
                    log.error("Erro ao finalizar MQTT: {}", e.getMessage());
                }
            }
            log.info("[T] TTS total: {} ms, {} bytes enviados",
                    (System.nanoTime() - t0) / 1_000_000, paceBytes);
        }
    }

    private void streamSentence(Long deviceId, String sentence, long t0, boolean[] firstChunk)
            throws Exception {

        SpeechSynthesisResult result = synthesizer.StartSpeakingTextAsync(sentence).get();
        AudioDataStream stream = null;

        try {
            if (result.getReason() == ResultReason.Canceled) {
                String details = SpeechSynthesisCancellationDetails
                        .fromResult(result).getErrorDetails();
                throw new IllegalStateException("TTS cancelado: " + details);
            }

            stream = AudioDataStream.fromResult(result);
            byte[] buffer = new byte[MQTT_SLICE_BYTES];
            long n;

            // readData bloqueia até haver áudio e devolve 0 quando a síntese termina.
            while ((n = stream.readData(buffer)) > 0) {
                if (firstChunk[0]) {
                    firstChunk[0] = false;
                    log.info("[T] TTS primeiro chunk: {} ms",
                            (System.nanoTime() - t0) / 1_000_000);
                }
                ttsMqttService.sendChunk(deviceId, Arrays.copyOf(buffer, (int) n));
                pace((int) n);
            }
        } finally {
            if (stream != null) stream.close();
            result.close();
        }
    }

    /** Evita mandar áudio muito à frente do que o ESP32 já tocou (buffer dele: ~2 s). */
    private void pace(int bytesJustSent) {
        long now = System.nanoTime();
        if (paceStartNs == 0) paceStartNs = now;

        paceBytes += bytesJustSent;
        long audioMs = paceBytes * 1000L / BYTES_PER_SECOND;
        long elapsedMs = (now - paceStartNs) / 1_000_000;
        long ahead = audioMs - elapsedMs;

        if (ahead < 0) {
            // ficamos atrás do tempo real (ex.: esperando a próxima frase): reinicia a conta
            paceStartNs = now;
            paceBytes = bytesJustSent;
        } else if (ahead > MAX_LEAD_MS) {
            try {
                Thread.sleep(ahead - MAX_LEAD_MS);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        }
    }

    @Override
    public synchronized byte[] synthesize(String text) {
        try (SpeechSynthesisResult result = synthesizer.SpeakText(text)) {
            if (result.getReason() == ResultReason.SynthesizingAudioCompleted) {
                return result.getAudioData();
            }
            throw new RuntimeException("Falha ao sintetizar áudio: " + result.getReason());
        }
    }

    @PreDestroy
    public void shutdown() {
        synthesizer.close();
        speechConfig.close();
    }
}
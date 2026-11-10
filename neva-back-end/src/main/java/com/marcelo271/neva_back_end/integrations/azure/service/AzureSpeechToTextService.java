package com.marcelo271.neva_back_end.integrations.azure.service;

import com.marcelo271.neva_back_end.integrations.azure.config.AzureSpeechConfig;
import com.marcelo271.neva_back_end.integrations.azure.interfaces.SpeechToTextService;
import com.microsoft.cognitiveservices.speech.*;
import com.microsoft.cognitiveservices.speech.audio.AudioConfig;
import com.microsoft.cognitiveservices.speech.audio.AudioInputStream;
import com.microsoft.cognitiveservices.speech.audio.AudioStreamFormat;
import com.microsoft.cognitiveservices.speech.audio.PushAudioInputStream;
import jakarta.annotation.PreDestroy;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;
import org.springframework.boot.context.event.ApplicationReadyEvent;
import org.springframework.context.event.EventListener;
import org.springframework.stereotype.Service;

import java.util.Arrays;
import java.util.concurrent.TimeUnit;

@Service
public class AzureSpeechToTextService implements SpeechToTextService {

    private static final Logger log = LoggerFactory.getLogger(AzureSpeechToTextService.class);

    private static final int WAV_HEADER_SIZE = 44;
    private static final AudioStreamFormat PCM_16K_MONO =
            AudioStreamFormat.getWaveFormatPCM(16000, (short) 16, (short) 1);

    private final SpeechConfig speechConfig;   // criado uma vez e reutilizado

    public AzureSpeechToTextService(AzureSpeechConfig config) {
        this.speechConfig = SpeechConfig.fromSubscription(config.getKey(), config.getRegion());
        speechConfig.setSpeechRecognitionLanguage("pt-BR");

        // Usa o nome da propriedade em String para não quebrar a compilação
        // se a sua versão do SDK não tiver o PropertyId correspondente.
        // Fecha o trecho de fala mais rápido depois do silêncio final:
        speechConfig.setProperty("Speech_SegmentationSilenceTimeoutMs", "500");
        // Se não houver fala no começo, desiste mais cedo:
        speechConfig.setProperty("SpeechServiceConnection_InitialSilenceTimeoutMs", "4000");
    }

    /** Aquece JVM, bibliotecas nativas e TLS antes da primeira requisição real. */
    @EventListener(ApplicationReadyEvent.class)
    public void warmUp() {
        try {
            transcribePcm(new byte[16000 * 2]);   // 1 s de silêncio
        } catch (Exception ignored) {
            // esperado (NoMatch); o objetivo é só aquecer
        }
        log.info("Azure STT aquecido.");
    }

    @Override
    public String transcribe(byte[] wav) {
        // O push stream espera PCM cru: remove o cabeçalho WAV de 44 bytes.
        byte[] pcm = (wav.length > WAV_HEADER_SIZE)
                ? Arrays.copyOfRange(wav, WAV_HEADER_SIZE, wav.length)
                : wav;
        return transcribePcm(pcm);
    }

    private String transcribePcm(byte[] pcm) {
        long t0 = System.nanoTime();

        try (PushAudioInputStream push = AudioInputStream.createPushStream(PCM_16K_MONO);
             AudioConfig audioConfig = AudioConfig.fromStreamInput(push);
             SpeechRecognizer recognizer = new SpeechRecognizer(speechConfig, audioConfig)) {

            push.write(pcm);
            push.close();   // sinaliza fim do áudio

            SpeechRecognitionResult result =
                    recognizer.recognizeOnceAsync().get(15, TimeUnit.SECONDS);

            log.info("Azure STT: {} ms ({})",
                    (System.nanoTime() - t0) / 1_000_000, result.getReason());

            return switch (result.getReason()) {
                case RecognizedSpeech -> result.getText();
                case NoMatch -> "";   // sem fala não é erro
                case Canceled -> throw new IllegalStateException(
                        "Azure STT cancelado: "
                                + CancellationDetails.fromResult(result).getErrorDetails());
                default -> throw new IllegalStateException(
                        "Resultado inesperado do Azure STT: " + result.getReason());
            };

        } catch (Exception e) {
            throw new RuntimeException("Erro ao transcrever com Azure Speech: " + e.getMessage(), e);
        }
    }

    @PreDestroy
    public void shutdown() {
        speechConfig.close();
    }
}
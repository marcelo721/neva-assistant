package com.marcelo271.neva_back_end.chat.controller;

import com.marcelo271.neva_back_end.chat.dto.ChatRequest;
import com.marcelo271.neva_back_end.chat.service.ChatService;
import jakarta.annotation.PreDestroy;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;
import org.springframework.http.MediaType;
import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.annotation.*;
import org.springframework.web.multipart.MultipartFile;

import java.io.IOException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

@RestController
@RequestMapping("/api/v1/chat")
public class ChatController {

    private static final Logger log = LoggerFactory.getLogger(ChatController.class);
    private static final long DEVICE_ID = 1L;

    private final ChatService chatService;
    private final ExecutorService chatExecutor = Executors.newFixedThreadPool(2);

    public ChatController(ChatService chatService) {
        this.chatService = chatService;
    }

    @PostMapping
    public ResponseEntity<?> chat(@RequestBody ChatRequest request) {
        try {
            Object result = chatService.process(request);
            return ResponseEntity.ok(result);
        } catch (Exception e) {
            log.error("Erro ao processar mensagem", e);
            return ResponseEntity.internalServerError()
                    .body("Erro ao processar mensagem: " + e.getMessage());
        }
    }

    @PostMapping(
            value = "/speech/stt",
            consumes = MediaType.MULTIPART_FORM_DATA_VALUE,
            produces = MediaType.TEXT_PLAIN_VALUE
    )
    public ResponseEntity<String> speechToText(@RequestParam("audio") MultipartFile audio) {
        long t0 = System.nanoTime();

        try {
            String text = chatService.processSpeechToText(audio.getBytes());
            log.info("[T] STT total: {} ms -> \"{}\"", (System.nanoTime() - t0) / 1_000_000, text);

            if (text == null || text.isBlank()) {
                // 422: o ESP32 só reenvia em timeout ou 5xx, então não repete o áudio
                return ResponseEntity.unprocessableEntity().body("Nenhuma fala detectada");
            }

            // Responde ao ESP32 agora; o chat (LLM + TTS) roda em segundo plano e
            // devolve o áudio por MQTT.
            chatExecutor.execute(() -> {
                try {
                    chatService.process(new ChatRequest(DEVICE_ID, text));
                } catch (Exception e) {
                    log.error("Falha ao processar o chat", e);
                }
            });

            return ResponseEntity.ok(text);

        } catch (IOException e) {
            return ResponseEntity.badRequest()
                    .body("Erro ao ler o arquivo de áudio: " + e.getMessage());
        } catch (Exception e) {
            log.error("Erro no STT", e);
            return ResponseEntity.internalServerError().body("Erro no STT: " + e.getMessage());
        }
    }

    @PreDestroy
    public void shutdown() {
        chatExecutor.shutdown();
    }
}
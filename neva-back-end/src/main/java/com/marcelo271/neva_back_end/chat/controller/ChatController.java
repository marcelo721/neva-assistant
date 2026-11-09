package com.marcelo271.neva_back_end.chat.controller;


import com.marcelo271.neva_back_end.chat.dto.ChatRequest;
import com.marcelo271.neva_back_end.chat.service.ChatService;
import org.springframework.http.MediaType;
import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.annotation.*;
import org.springframework.web.multipart.MultipartFile;

import java.io.IOException;

@RestController
@RequestMapping("/api/v1/chat")
public class ChatController {
    private final ChatService chatService;

    public ChatController(ChatService chatService) {
        this.chatService = chatService;
    }

    @PostMapping()
    public ResponseEntity<?> chat(@RequestBody ChatRequest request){
        try {
            Object result = chatService.process(request);
            return ResponseEntity.ok(result);
        }catch (Exception e){
            return ResponseEntity.internalServerError().body("Erro ao processar mensagem" + e.getMessage());
        }
    }
    @PostMapping(
            value = "/speech/stt",
            consumes = MediaType.MULTIPART_FORM_DATA_VALUE,
            produces = MediaType.TEXT_PLAIN_VALUE
    )
    public ResponseEntity<String> speechToText(@RequestParam("audio") MultipartFile audio) {

        try {
            byte[] audioBytes = audio.getBytes();
            String response = chatService.processSpeechToText(audioBytes);
            System.out.println(response);
            ChatRequest request = new ChatRequest(1l, response);
            Object result = chatService.process(request);

            return ResponseEntity.ok(response);

        } catch (IOException e) {
            return ResponseEntity
                    .badRequest()
                    .body("Erro ao ler o arquivo de áudio: " + e.getMessage());
        }
    }
}

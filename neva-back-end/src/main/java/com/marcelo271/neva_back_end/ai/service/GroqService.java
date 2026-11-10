package com.marcelo271.neva_back_end.ai.service;

import com.fasterxml.jackson.databind.JsonNode;
import com.fasterxml.jackson.databind.ObjectMapper;
import com.marcelo271.neva_back_end.ai.Dto.GroqChatResponse;
import com.marcelo271.neva_back_end.ai.Dto.GroqMessage;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;
import org.springframework.beans.factory.annotation.Value;
import org.springframework.http.MediaType;
import org.springframework.stereotype.Service;
import org.springframework.web.reactive.function.client.WebClient;
import reactor.core.publisher.Flux;

import java.util.List;
import java.util.Map;

@Service
public class GroqService {

    private static final Logger log = LoggerFactory.getLogger(GroqService.class);
    private static final ObjectMapper MAPPER = new ObjectMapper();

    private static final String MODEL = "openai/gpt-oss-20b";
    private static final String REASONING_EFFORT = "low";
    // Tokens de raciocínio contam neste limite; não baixe demais.
    private static final int MAX_COMPLETION_TOKENS = 512;

    private final WebClient webClient;

    @Value("${groq.api.key}")
    private String apiKey;

    public GroqService(WebClient groqWebClient) {
        this.webClient = groqWebClient;
    }

    private Map<String, Object> body(List<GroqMessage> messages, boolean stream) {
        return Map.of(
                "model", MODEL,
                "messages", messages,
                "stream", stream,
                "reasoning_effort", REASONING_EFFORT,
                "max_completion_tokens", MAX_COMPLETION_TOKENS
        );
    }

    /** Resposta completa (sem streaming). */
    public String chat(List<GroqMessage> messages) {
        long t0 = System.nanoTime();

        GroqChatResponse response = webClient.post()
                .uri("/chat/completions")
                .header("Authorization", "Bearer " + apiKey)
                .bodyValue(body(messages, false))
                .retrieve()
                .bodyToMono(GroqChatResponse.class)
                .block();

        log.info("[T] Groq completo: {} ms", (System.nanoTime() - t0) / 1_000_000);

        return response.choices().get(0).message().content();
    }

    /** Emite os pedaços de texto conforme o modelo vai gerando. */
    public Flux<String> chatStream(List<GroqMessage> messages) {
        long t0 = System.nanoTime();
        boolean[] first = {true};

        return webClient.post()
                .uri("/chat/completions")
                .header("Authorization", "Bearer " + apiKey)
                .accept(MediaType.TEXT_EVENT_STREAM)
                .bodyValue(body(messages, true))
                .retrieve()
                .bodyToFlux(String.class)               // cada item = payload "data:" do SSE
                .filter(data -> !data.isBlank() && !"[DONE]".equals(data.trim()))
                .map(data -> {
                    try {
                        JsonNode node = MAPPER.readTree(data);
                        return node.path("choices").path(0).path("delta")
                                .path("content").asText("");
                    } catch (Exception e) {
                        return "";
                    }
                })
                .filter(piece -> !piece.isEmpty())
                .doOnNext(piece -> {
                    if (first[0]) {
                        first[0] = false;
                        log.info("[T] Groq primeiro token: {} ms",
                                (System.nanoTime() - t0) / 1_000_000);
                    }
                });
    }
}
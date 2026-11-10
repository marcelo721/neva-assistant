package com.marcelo271.neva_back_end.chat.service;

import com.marcelo271.neva_back_end.JOI.entities.JOI;
import com.marcelo271.neva_back_end.JOI.personality.PersonalityCatalog;
import com.marcelo271.neva_back_end.JOI.personality.PersonalityDefinition;
import com.marcelo271.neva_back_end.JOI.personality.PersonalityType;
import com.marcelo271.neva_back_end.JOI.repository.JOIRepository;
import com.marcelo271.neva_back_end.ai.Dto.GroqMessage;
import com.marcelo271.neva_back_end.ai.service.GroqService;
import com.marcelo271.neva_back_end.chat.conversation.entity.Conversation;
import com.marcelo271.neva_back_end.chat.conversation.entity.Message;
import com.marcelo271.neva_back_end.chat.conversation.repository.ConversationRepository;
import com.marcelo271.neva_back_end.chat.conversation.repository.MessageRepository;
import com.marcelo271.neva_back_end.chat.dto.ChatRequest;
import com.marcelo271.neva_back_end.chat.dto.ChatResponse;
import com.marcelo271.neva_back_end.chat.utils.ChatUtils;
import com.marcelo271.neva_back_end.user.enums.Role;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;
import org.springframework.stereotype.Service;
import reactor.core.publisher.Flux;
import reactor.core.scheduler.Schedulers;

import java.time.LocalDateTime;
import java.util.ArrayList;
import java.util.List;

@Service
public class UserChatService {

    private static final Logger log = LoggerFactory.getLogger(UserChatService.class);

    private static final String GOODBYE_TRIGGER = "obrigado joi";
    private static final String GOODBYE_REPLY = "Até mais!";

    // Quantas mensagens do histórico vão para o LLM (menos tokens = resposta mais rápida)
    private static final int MAX_HISTORY_MESSAGES = 12;

    // Acrescentado ao prompt de sistema: respostas curtas e próprias para serem faladas.
    // Ajuste o texto à vontade ou remova se o seu prompt já cobrir isso.
    private static final String VOICE_RULES = """

            Regras de voz: suas respostas serão faladas em voz alta. \
            Responda em português, em no máximo 2 frases curtas, começando direto pela resposta. \
            Não use markdown, listas, emojis nem símbolos.""";

    private final ConversationRepository conversationRepository;
    private final MessageRepository messageRepository;
    private final JOIRepository deviceRepository;
    private final GroqService groqService;
    private final PersonalityCatalog personalityCatalog;

    public UserChatService(
            ConversationRepository conversationRepository,
            MessageRepository messageRepository,
            JOIRepository deviceRepository,
            GroqService groqService,
            PersonalityCatalog personalityCatalog
    ) {
        this.conversationRepository = conversationRepository;
        this.messageRepository = messageRepository;
        this.deviceRepository = deviceRepository;
        this.groqService = groqService;
        this.personalityCatalog = personalityCatalog;
    }

    /** Preparação comum: dispositivo, conversa, mensagem do usuário salva e histórico montado. */
    private record Prepared(Conversation conversation, List<GroqMessage> messages, boolean goodbye) {}

    private Prepared prepare(ChatRequest request) {
        long t0 = System.nanoTime();

        JOI device = deviceRepository
                .findById(request.JOIId())
                .orElseThrow(() -> new RuntimeException("Neva não encontrada"));

        Conversation conversation = getOrCreateConversation(device);

        if (GOODBYE_TRIGGER.equalsIgnoreCase(request.message().trim())) {
            conversation.setActive(false);
            conversationRepository.save(conversation);
            return new Prepared(conversation, List.of(), true);
        }

        saveMessage(conversation, Role.USER, request.message());

        List<Message> history =
                messageRepository.findByConversationOrderByCreatedAtAsc(conversation);

        List<GroqMessage> groqMessages = buildGroqMessages(device, history);

        log.info("[T] UserChat preparação (banco): {} ms",
                (System.nanoTime() - t0) / 1_000_000);

        return new Prepared(conversation, groqMessages, false);
    }

    /** Resposta completa, sem streaming. */
    public ChatResponse chat(ChatRequest request) {
        Prepared p = prepare(request);

        if (p.goodbye()) {
            return new ChatResponse(GOODBYE_REPLY);
        }

        String response = groqService.chat(p.messages());
        saveMessage(p.conversation(), Role.ASSISTANT, response);

        return new ChatResponse(response);
    }

    /**
     * Resposta em streaming: emite o texto conforme o LLM gera.
     * A resposta completa é salva no banco quando o stream termina.
     * Deve ser assinado fora de threads do Netty (o ChatService já o faz na thread do executor).
     */
    public Flux<String> chatStream(ChatRequest request) {
        return Flux.defer(() -> {
            Prepared p = prepare(request);

            if (p.goodbye()) {
                return Flux.just(GOODBYE_REPLY);
            }

            StringBuilder full = new StringBuilder();

            return groqService.chatStream(p.messages())
                    // a gravação no banco (bloqueante) não pode rodar na thread do Netty
                    .publishOn(Schedulers.boundedElastic())
                    .doOnNext(full::append)
                    .doOnComplete(() -> {
                        String text = full.toString().trim();
                        if (!text.isEmpty()) {
                            saveMessage(p.conversation(), Role.ASSISTANT, text);
                        }
                    })
                    .doOnError(e -> log.error("Erro no streaming do LLM: {}", e.getMessage()));
        });
    }

    private Conversation getOrCreateConversation(JOI device) {
        return conversationRepository
                .findTopByDeviceAndActiveTrueOrderByCreatedAtDesc(device)
                .orElseGet(() -> {
                    Conversation conversation = new Conversation();
                    conversation.setDevice(device);
                    conversation.setCreatedAt(LocalDateTime.now());
                    conversation.setActive(true);
                    return conversationRepository.save(conversation);
                });
    }

    private void saveMessage(Conversation conversation, Role role, String content) {
        Message message = new Message();
        message.setConversation(conversation);
        message.setRole(role);
        message.setContent(content);
        message.setCreatedAt(LocalDateTime.now());
        messageRepository.save(message);
    }

    private List<GroqMessage> buildGroqMessages(JOI device, List<Message> history) {

        PersonalityType personalityType = device.getPersonality();
        PersonalityDefinition personality = personalityCatalog.get(personalityType);

        List<GroqMessage> groqMessages = new ArrayList<>();
        groqMessages.add(new GroqMessage(
                "system",
                ChatUtils.buildSystemPrompt(personality) + VOICE_RULES
        ));

        // só as últimas mensagens, mantendo a ordem cronológica
        int from = Math.max(0, history.size() - MAX_HISTORY_MESSAGES);
        for (Message message : history.subList(from, history.size())) {
            String role = switch (message.getRole()) {
                case USER -> "user";
                case ASSISTANT -> "assistant";
                default -> "user";
            };
            groqMessages.add(new GroqMessage(role, message.getContent()));
        }
        return groqMessages;
    }
}
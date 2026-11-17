package com.marcelo271.neva_back_end.chat.service;


import com.marcelo271.neva_back_end.ai.Dto.GroqMessage;
import com.marcelo271.neva_back_end.ai.service.GroqService;
import com.marcelo271.neva_back_end.chat.dto.DesktopCommand;
import com.marcelo271.neva_back_end.chat.dto.DesktopCommandResult;
import com.marcelo271.neva_back_end.mqtt.DesktopMqttListener;
import com.marcelo271.neva_back_end.mqtt.publisher.MqttPublisher;
import org.springframework.stereotype.Service;
import tools.jackson.databind.ObjectMapper;

import java.util.List;
import java.util.Map;
import java.util.UUID;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;

@Service
public class DesktopCommandService {

    private final GroqService groqService;
    private final ObjectMapper objectMapper;
    private final MqttPublisher mqttPublisher;
    private final DesktopMqttListener mqttListener;

    private static final int TIMEOUT_SECONDS = 15;

    public DesktopCommandService(
            GroqService groqService,
            ObjectMapper objectMapper,
            MqttPublisher mqttPublisher,
            DesktopMqttListener mqttListener
    ) {
        this.groqService = groqService;
        this.objectMapper = objectMapper;
        this.mqttPublisher = mqttPublisher;
        this.mqttListener = mqttListener;
    }

    public String executeCommand(Long deviceId, String message) {

        DesktopCommand command = parseCommand(message);

        String action = command.action().toUpperCase();
        String application = normalizeApplication(command.application());

        String commandId = UUID.randomUUID().toString();

        String topic = "joi/" + deviceId + "/desktop/command";

        try {
            // Registra a espera antes de publicar para não perder
            // uma resposta rápida do agente Python.
            var future = mqttListener.register(commandId);

            try {
                String payload = objectMapper.writeValueAsString(
                        Map.of(
                                "commandId", commandId,
                                "action", action,
                                "application", application
                        )
                );

                mqttPublisher.publish(topic, payload, 1);

                DesktopCommandResult result = future.get(
                        TIMEOUT_SECONDS,
                        TimeUnit.SECONDS
                );

                if (result.success()) {
                    return result.message();
                }

                return "Não consegui executar a ação: "
                        + result.message();

            } finally {
                mqttListener.cancel(commandId);
            }

        } catch (TimeoutException e) {

            return "O computador não respondeu a tempo. "
                    + "Verifique se o NEVA Desktop Agent está conectado.";

        } catch (InterruptedException e) {

            Thread.currentThread().interrupt();

            return "A execução do comando foi interrompida.";

        } catch (Exception e) {

            return "Erro ao controlar o aplicativo: "
                    + e.getMessage();
        }
    }

    private DesktopCommand parseCommand(String message) {

        List<GroqMessage> messages = List.of(
                new GroqMessage(
                        "system",
                        """
                        Extraia a ação e o aplicativo solicitado pelo usuário.

                        Responda SOMENTE com JSON válido:
                        {
                          "action": "OPEN_APPLICATION",
                          "application": "whatsapp"
                        }

                        Ações permitidas:
                        OPEN_APPLICATION
                        CLOSE_APPLICATION

                        Aplicativos permitidos:
                        whatsapp
                        vscode
                        spotify
                        discord
                        telegram
                        steam

                        Exemplos:
                        "Abra meu WhatsApp" -> OPEN_APPLICATION, whatsapp
                        "Feche o Discord" -> CLOSE_APPLICATION, discord
                        "Inicie o VS Code" -> OPEN_APPLICATION, vscode

                        Não execute ações.
                        Não inclua explicações ou Markdown.
                        """
                ),
                new GroqMessage("user", message)
        );

        try {
            String response = groqService.chat(messages)
                    .trim()
                    .replace("```json", "")
                    .replace("```", "")
                    .trim();

            return objectMapper.readValue(
                    response,
                    DesktopCommand.class
            );

        } catch (Exception e) {
            throw new IllegalArgumentException(
                    "Não foi possível interpretar o comando Desktop."
            );
        }
    }

    private String normalizeApplication(String application) {

        if (application == null) {
            throw new IllegalArgumentException(
                    "Aplicativo não informado."
            );
        }

        String normalized = application
                .trim()
                .toLowerCase();

        List<String> allowedApplications = List.of(
                "whatsapp",
                "vscode",
                "spotify",
                "discord",
                "telegram",
                "steam"
        );

        if (!allowedApplications.contains(normalized)) {
            throw new IllegalArgumentException(
                    "Aplicativo não autorizado: " + normalized
            );
        }

        return normalized;
    }
}

package com.marcelo271.neva_back_end.mqtt;

import com.marcelo271.neva_back_end.chat.dto.DesktopCommandResult;
import org.eclipse.paho.client.mqttv3.MqttClient;
import org.springframework.stereotype.Service;
import tools.jackson.databind.ObjectMapper;

import jakarta.annotation.PostConstruct;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.ConcurrentHashMap;

@Service
public class DesktopMqttListener {

    private final MqttClient mqttClient;
    private final ObjectMapper objectMapper;

    private final ConcurrentHashMap<
            String,
            CompletableFuture<DesktopCommandResult>
            > pendingCommands = new ConcurrentHashMap<>();

    public DesktopMqttListener(
            MqttClient mqttClient,
            ObjectMapper objectMapper
    ) {
        this.mqttClient = mqttClient;
        this.objectMapper = objectMapper;
    }

    @PostConstruct
    public void subscribe() throws Exception {

        mqttClient.subscribe(
                "joi/+/desktop/result",
                (topic, message) -> {

                    try {
                        String payload = new String(
                                message.getPayload(),
                                java.nio.charset.StandardCharsets.UTF_8
                        );

                        DesktopCommandResult result =
                                objectMapper.readValue(
                                        payload,
                                        DesktopCommandResult.class
                                );

                        if (result.commandId() == null) {
                            return;
                        }

                        CompletableFuture<DesktopCommandResult> future =
                                pendingCommands.remove(result.commandId());

                        if (future != null) {
                            future.complete(result);
                        }

                    } catch (Exception e) {
                        System.err.println(
                                "Erro ao processar resultado Desktop: "
                                        + e.getMessage()
                        );
                    }
                }
        );

        System.out.println(
                "Inscrito no tópico: joi/+/desktop/result"
        );
    }

    public CompletableFuture<DesktopCommandResult> register(
            String commandId
    ) {
        CompletableFuture<DesktopCommandResult> future =
                new CompletableFuture<>();

        pendingCommands.put(commandId, future);

        return future;
    }

    public void cancel(String commandId) {
        CompletableFuture<DesktopCommandResult> future =
                pendingCommands.remove(commandId);

        if (future != null) {
            future.cancel(false);
        }
    }
}
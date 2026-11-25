
package com.marcelo271.neva_back_end.device.mqtt;

import com.marcelo271.neva_back_end.device.dto.IRLearningErrorMessage;
import com.marcelo271.neva_back_end.device.dto.IRLearningResultMessage;
import com.marcelo271.neva_back_end.device.dto.IRLearningStatusMessage;
import com.marcelo271.neva_back_end.device.service.IRLearningService;

import org.eclipse.paho.client.mqttv3.*;
import org.springframework.boot.context.event.ApplicationReadyEvent;
import org.springframework.context.event.EventListener;
import org.springframework.stereotype.Component;

import tools.jackson.databind.ObjectMapper;

import java.nio.charset.StandardCharsets;

@Component
public class IRLearningMqttSubscriber {

    private static final String[] SUBSCRIPTION_TOPICS = {
            "joi/+/ir/learn/result",
            "joi/+/ir/status",
            "joi/+/ir/error"
    };

    private final MqttClient mqttClient;
    private final IRLearningService learningService;
    private final ObjectMapper objectMapper;

    public IRLearningMqttSubscriber(
            MqttClient mqttClient,
            IRLearningService learningService,
            ObjectMapper objectMapper
    ) {
        this.mqttClient = mqttClient;
        this.learningService = learningService;
        this.objectMapper = objectMapper;
    }

    @EventListener(ApplicationReadyEvent.class)
    public void initialize() throws MqttException {

        mqttClient.setCallback(new MqttCallbackExtended() {

            @Override
            public void connectComplete(
                    boolean reconnect,
                    String serverURI
            ) {
                subscribe();
            }

            @Override
            public void connectionLost(Throwable cause) {
                System.err.println(
                        "Conexão MQTT perdida: " + cause.getMessage()
                );
            }

            @Override
            public void messageArrived(
                    String topic,
                    MqttMessage message
            ) {
                handleMessage(topic, message);
            }

            @Override
            public void deliveryComplete(IMqttDeliveryToken token) {
            }
        });

        if (mqttClient.isConnected()) {
            subscribe();
        }
    }

    private void subscribe() {
        try {
            int[] qos = {1, 1, 1};

            mqttClient.subscribe(SUBSCRIPTION_TOPICS, qos);

            System.out.println(
                    "Inscrições MQTT de aprendizado IR realizadas."
            );

            for (String topic : SUBSCRIPTION_TOPICS) {
                System.out.println("Inscrito no tópico: " + topic);
            }

        } catch (MqttException e) {
            System.err.println(
                    "Erro ao assinar tópicos MQTT: " + e.getMessage()
            );
        }
    }

    private void handleMessage(
            String topic,
            MqttMessage message
    ) {
        try {
            String payload = new String(
                    message.getPayload(),
                    StandardCharsets.UTF_8
            );

            System.out.println("Mensagem MQTT recebida:");
            System.out.println("Tópico: " + topic);
            System.out.println("Payload: " + payload);

            if (topic.endsWith("/ir/learn/result")) {

                IRLearningResultMessage result =
                        objectMapper.readValue(
                                payload,
                                IRLearningResultMessage.class
                        );

                learningService.handleResult(result);

                return;
            }

            if (topic.endsWith("/ir/status")) {

                IRLearningStatusMessage status =
                        objectMapper.readValue(
                                payload,
                                IRLearningStatusMessage.class
                        );

                learningService.handleStatus(status);

                return;
            }

            if (topic.endsWith("/ir/error")) {

                IRLearningErrorMessage error =
                        objectMapper.readValue(
                                payload,
                                IRLearningErrorMessage.class
                        );

                learningService.handleError(error);
            }

        } catch (Exception e) {
            System.err.println(
                    "Erro ao processar mensagem MQTT [" + topic + "]: "
                            + e.getMessage()
            );
        }
    }
}

package com.marcelo271.neva_back_end.device.mqtt;

import org.eclipse.paho.client.mqttv3.MqttClient;
import org.eclipse.paho.client.mqttv3.MqttException;
import org.eclipse.paho.client.mqttv3.MqttMessage;
import org.springframework.stereotype.Service;

import java.nio.charset.StandardCharsets;

@Service
public class MqttPublisherService {

    private final MqttClient mqttClient;

    public MqttPublisherService(MqttClient mqttClient) {
        this.mqttClient = mqttClient;
    }

    public void publish(String topic, String payload) {
        try {
            if (!mqttClient.isConnected()) {
                throw new IllegalStateException(
                        "Cliente MQTT desconectado"
                );
            }

            MqttMessage message = new MqttMessage(
                    payload.getBytes(StandardCharsets.UTF_8)
            );

            message.setQos(1);
            message.setRetained(false);

            mqttClient.publish(topic, message);

        } catch (MqttException e) {
            throw new IllegalStateException(
                    "Falha ao publicar mensagem MQTT",
                    e
            );
        }
    }
}
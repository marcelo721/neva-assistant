
package com.marcelo271.neva_back_end.device.service;

import com.marcelo271.neva_back_end.device.entities.IRSignal;
import com.marcelo271.neva_back_end.device.entities.SmartDevice;
import com.marcelo271.neva_back_end.device.mqtt.MqttPublisherService;
import com.marcelo271.neva_back_end.device.repositories.IRSignalRepository;
import org.springframework.beans.factory.annotation.Value;
import org.springframework.stereotype.Service;
import tools.jackson.databind.ObjectMapper;

import java.util.LinkedHashMap;
import java.util.Map;

@Service
public class IRCommandService {

    private final IRSignalRepository irSignalRepository;
    private final MqttPublisherService mqttPublisherService;
    private final ObjectMapper objectMapper;

    @Value("${mqtt.topics.ir-send:joi/%d/ir/send}")
    private String topicTemplate;

    public IRCommandService(
            IRSignalRepository irSignalRepository,
            MqttPublisherService mqttPublisherService,
            ObjectMapper objectMapper
    ) {
        this.irSignalRepository = irSignalRepository;
        this.mqttPublisherService = mqttPublisherService;
        this.objectMapper = objectMapper;
    }

    public void execute(
            Long joiId,
            SmartDevice device,
            String action
    ) {

        IRSignal signal = irSignalRepository
                .findBySmartDevice_IdAndActionIgnoreCase(
                        device.getId(),
                        action
                )
                .orElseThrow(() ->
                        new IllegalArgumentException(
                                "Não existe sinal IR cadastrado para a ação "
                                        + action
                                        + " do dispositivo "
                                        + device.getName()
                        )
                );

        Map<String, Object> payload = new LinkedHashMap<>();

        payload.put("deviceId", device.getId());
        payload.put("signalId", signal.getId());
        payload.put("action", signal.getAction());
        payload.put("protocol", signal.getProtocol());
        payload.put("bits", signal.getBits());
        payload.put("value", signal.getValue());
        payload.put("frequencyHz", signal.getFrequencyHz());

        if (signal.getRawData() != null
                && !signal.getRawData().isBlank()) {

            try {
                int[] rawData = objectMapper.readValue(
                        signal.getRawData(),
                        int[].class
                );

                payload.put("rawData", rawData);

            } catch (Exception e) {
                throw new IllegalStateException(
                        "Não foi possível interpretar o rawData do sinal IR",
                        e
                );
            }
        }

        try {
            String json = objectMapper.writeValueAsString(payload);
            String topic = String.format(topicTemplate, joiId);

            mqttPublisherService.publish(topic, json);

        } catch (Exception e) {
            throw new IllegalStateException(
                    "Não foi possível enviar o comando infravermelho",
                    e
            );
        }
    }
}

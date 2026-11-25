package com.marcelo271.neva_back_end.chat.service;


import com.marcelo271.neva_back_end.JOI.repository.JOIRepository;
import com.marcelo271.neva_back_end.ai.Dto.GroqMessage;
import com.marcelo271.neva_back_end.ai.service.GroqService;
import com.marcelo271.neva_back_end.device.entities.SmartDevice;
import com.marcelo271.neva_back_end.device.repositories.SmartDeviceRepository;
import com.marcelo271.neva_back_end.device.service.IRCommandService;
import com.marcelo271.neva_back_end.device.utils.DeviceCommandUtils;
import com.marcelo271.neva_back_end.chat.dto.DeviceCommand;
import com.marcelo271.neva_back_end.chat.dto.DeviceCommandResponse;
import org.springframework.stereotype.Service;
import tools.jackson.databind.ObjectMapper;

import java.text.Normalizer;
import java.util.ArrayList;
import java.util.List;

@Service
public class DeviceCommandService {

    private final JOIRepository joiRepository;
    private final SmartDeviceRepository smartDeviceRepository;
    private final GroqService groqService;
    private final ObjectMapper objectMapper;
    private final IRCommandService irCommandService;

    public DeviceCommandService(
            JOIRepository joiRepository,
            SmartDeviceRepository smartDeviceRepository,
            GroqService groqService,
            ObjectMapper objectMapper,
            IRCommandService irCommandService
    ) {
        this.joiRepository = joiRepository;
        this.smartDeviceRepository = smartDeviceRepository;
        this.groqService = groqService;
        this.objectMapper = objectMapper;
        this.irCommandService = irCommandService;
    }

    public DeviceCommandResponse executeCommand(Long joiId, String message) {

        joiRepository.findById(joiId)
                .orElseThrow(() ->
                        new IllegalArgumentException("JOI não encontrada")
                );

        List<SmartDevice> devices =
                smartDeviceRepository.findByJoi_Id(joiId);

        if (devices.isEmpty()) {
            throw new IllegalStateException(
                    "Nenhum dispositivo cadastrado nesta JOI"
            );
        }

        DeviceCommand command = interpretCommand(message, devices);

        if (command == null) {
            return new DeviceCommandResponse(false, null);
        }

        SmartDevice device = devices.stream()
                .filter(item -> normalize(item.getName())
                        .equals(normalize(command.device())))
                .findFirst()
                .orElseThrow(() ->
                        new IllegalArgumentException(
                                "Dispositivo não encontrado: " + command.device()
                        )
                );

        executeByConnectionType(joiId, device, command);

        return new DeviceCommandResponse(true, command);
    }

    private DeviceCommand interpretCommand(
            String message,
            List<SmartDevice> devices
    ) {
        List<String> deviceNames = devices.stream()
                .map(SmartDevice::getName)
                .toList();

        List<GroqMessage> messages = new ArrayList<>();

        messages.add(new GroqMessage(
                "system",
                DeviceCommandUtils.buildSystemPrompt(deviceNames)
        ));

        messages.add(new GroqMessage("user", message));

        String response = groqService.chat(messages).trim();

        if (response.equalsIgnoreCase("INVALID")) {
            return null;
        }

        try {
            DeviceCommand command = objectMapper.readValue(
                    response,
                    DeviceCommand.class
            );

            if (command == null
                    || command.device() == null
                    || command.device().isBlank()
                    || command.action() == null
                    || command.action().isBlank()) {
                return null;
            }

            return command;

        } catch (Exception e) {
            throw new IllegalStateException(
                    "A IA retornou um comando inválido",
                    e
            );
        }
    }

    private void executeByConnectionType(
            Long joiId,
            SmartDevice device,
            DeviceCommand command
    ) {
        switch (device.getConnectionType()) {

            case IR -> irCommandService.execute(
                    joiId,
                    device,
                    command.action()
            );

            case MQTT -> throw new UnsupportedOperationException(
                    "A execução MQTT convencional ainda não foi implementada"
            );
        }
    }

    private String normalize(String value) {
        return Normalizer.normalize(
                        value.trim(),
                        Normalizer.Form.NFD
                )
                .replaceAll("\\p{M}", "")
                .toLowerCase();
    }
}
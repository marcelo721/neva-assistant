package com.marcelo271.neva_back_end.device.service;

import com.marcelo271.neva_back_end.JOI.entities.JOI;
import com.marcelo271.neva_back_end.JOI.repository.JOIRepository;
import com.marcelo271.neva_back_end.device.entities.SmartDevice;
import com.marcelo271.neva_back_end.device.enums.DeviceConnectionType;
import com.marcelo271.neva_back_end.device.repositories.SmartDeviceRepository;
import jakarta.transaction.Transactional;
import org.springframework.stereotype.Service;

import java.util.List;

@Service
public class SmartDeviceService {

    private final SmartDeviceRepository smartDeviceRepository;
    private final JOIRepository joiRepository;

    public SmartDeviceService(
            SmartDeviceRepository smartDeviceRepository,
            JOIRepository joiRepository
    ) {
        this.smartDeviceRepository = smartDeviceRepository;
        this.joiRepository = joiRepository;
    }

    @Transactional
    public SmartDevice register(
            Long joiId,
            String name,
            String deviceType,
            DeviceConnectionType connectionType
    ) {
        JOI joi = joiRepository.findById(joiId)
                .orElseThrow(() ->
                        new IllegalArgumentException("JOI não encontrada")
                );

        if (name == null || name.isBlank()) {
            throw new IllegalArgumentException("Nome do dispositivo obrigatório");
        }

        if (deviceType == null || deviceType.isBlank()) {
            throw new IllegalArgumentException("Tipo do dispositivo obrigatório");
        }

        if (connectionType == null) {
            throw new IllegalArgumentException("Tipo de conexão obrigatório");
        }

        SmartDevice device = new SmartDevice(
                name.trim(),
                deviceType.trim(),
                connectionType,
                joi
        );

        return smartDeviceRepository.save(device);
    }

    @org.springframework.transaction.annotation.Transactional(readOnly = true)
    public List<SmartDevice> findByJoi(Long joiId) {
        return smartDeviceRepository.findByJoi_Id(joiId);
    }
}

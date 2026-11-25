package com.marcelo271.neva_back_end.device.service;

import com.marcelo271.neva_back_end.device.entities.IRSignal;
import com.marcelo271.neva_back_end.device.entities.SmartDevice;
import com.marcelo271.neva_back_end.device.enums.DeviceConnectionType;
import com.marcelo271.neva_back_end.device.repositories.IRSignalRepository;
import com.marcelo271.neva_back_end.device.repositories.SmartDeviceRepository;
import org.springframework.stereotype.Service;
import org.springframework.transaction.annotation.Transactional;

@Service
public class IRSignalService {

    private final IRSignalRepository irSignalRepository;
    private final SmartDeviceRepository smartDeviceRepository;

    public IRSignalService(
            IRSignalRepository irSignalRepository,
            SmartDeviceRepository smartDeviceRepository
    ) {
        this.irSignalRepository = irSignalRepository;
        this.smartDeviceRepository = smartDeviceRepository;
    }

    @Transactional
    public IRSignal save(
            Long deviceId,
            String action,
            String protocol,
            Integer bits,
            String value,
            Integer frequencyHz,
            String rawData
    ) {
        SmartDevice device = smartDeviceRepository.findById(deviceId)
                .orElseThrow(() ->
                        new IllegalArgumentException("Dispositivo não encontrado")
                );

        if (device.getConnectionType() != DeviceConnectionType.IR) {
            throw new IllegalArgumentException(
                    "O dispositivo não utiliza conexão infravermelha"
            );
        }

        if (action == null || action.isBlank()) {
            throw new IllegalArgumentException("Ação obrigatória");
        }

        if ((rawData == null || rawData.isBlank())
                && (value == null || value.isBlank())) {
            throw new IllegalArgumentException(
                    "O sinal precisa conter rawData ou value"
            );
        }

        IRSignal signal = irSignalRepository
                .findBySmartDevice_IdAndActionIgnoreCase(
                        deviceId,
                        action.trim()
                )
                .orElseGet(IRSignal::new);

        signal.setSmartDevice(device);
        signal.setAction(action.trim());
        signal.setProtocol(protocol);
        signal.setBits(bits);
        signal.setValue(value);
        signal.setFrequencyHz(frequencyHz);
        signal.setRawData(rawData);

        return irSignalRepository.save(signal);
    }
}

package com.marcelo271.neva_back_end.device.dto;


public record IRSignalResponse(
        Long id,
        String action,
        String protocol,
        Integer bits,
        String value,
        Integer frequencyHz,
        String rawData,
        Long smartDeviceId
) {
}
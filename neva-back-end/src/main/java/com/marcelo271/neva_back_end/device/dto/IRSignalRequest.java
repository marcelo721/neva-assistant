package com.marcelo271.neva_back_end.device.dto;

public record IRSignalRequest(
        String action,
        String protocol,
        Integer bits,
        String value,
        Integer frequencyHz,
        String rawData
) {
}

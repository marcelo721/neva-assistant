package com.marcelo271.neva_back_end.device.dto;

import java.util.List;

public record IRLearningResultMessage(
        String sessionId,
        Long deviceId,
        String protocol,
        Integer bits,
        String value,
        Integer frequencyHz,
        List<Integer> rawData
) {
}

package com.marcelo271.neva_back_end.device.dto;

public record IRLearningErrorMessage(
        String sessionId,
        Long deviceId,
        String message
) {
}

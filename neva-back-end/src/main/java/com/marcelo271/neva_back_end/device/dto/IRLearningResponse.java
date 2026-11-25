package com.marcelo271.neva_back_end.device.dto;

import com.marcelo271.neva_back_end.device.enums.IRLearningStatus;

public record IRLearningResponse(
        String sessionId,
        Long deviceId,
        String action,
        IRLearningStatus status,
        Long signalId,
        String message
) {
}
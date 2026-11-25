package com.marcelo271.neva_back_end.device.dto;

import com.marcelo271.neva_back_end.device.enums.DeviceConnectionType;

public record SmartDeviceResponse(
        Long id,
        String name,
        String deviceType,
        DeviceConnectionType connectionType,
        String mqttTopic,
        Long joiId
) {
}

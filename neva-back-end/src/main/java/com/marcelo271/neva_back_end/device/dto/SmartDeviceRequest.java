package com.marcelo271.neva_back_end.device.dto;

import com.marcelo271.neva_back_end.device.enums.DeviceConnectionType;

public record SmartDeviceRequest(
        String name,
        String deviceType,
        DeviceConnectionType connectionType,
        String mqttTopic
) {
}

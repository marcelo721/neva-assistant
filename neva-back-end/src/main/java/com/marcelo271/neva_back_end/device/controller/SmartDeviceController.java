package com.marcelo271.neva_back_end.device.controller;

import com.marcelo271.neva_back_end.device.dto.SmartDeviceRequest;
import com.marcelo271.neva_back_end.device.dto.SmartDeviceResponse;
import com.marcelo271.neva_back_end.device.entities.SmartDevice;
import com.marcelo271.neva_back_end.device.service.SmartDeviceService;
import org.springframework.http.HttpStatus;
import org.springframework.web.bind.annotation.*;

import java.util.List;

@RestController
@RequestMapping("/api/v1/devices")
public class SmartDeviceController {

    private final SmartDeviceService smartDeviceService;

    public SmartDeviceController(SmartDeviceService smartDeviceService) {
        this.smartDeviceService = smartDeviceService;
    }

    @PostMapping("/{joiId}")
    @ResponseStatus(HttpStatus.CREATED)
    public SmartDeviceResponse create(
            @PathVariable Long joiId,
            @RequestBody SmartDeviceRequest request
    ) {
        SmartDevice device = smartDeviceService.register(
                joiId,
                request.name(),
                request.deviceType(),
                request.connectionType()
        );

        return toResponse(device);
    }

    @GetMapping("/{joiId}")
    public List<SmartDeviceResponse> findAll(
            @PathVariable Long joiId
    ) {
        return smartDeviceService.findByJoi(joiId)
                .stream()
                .map(this::toResponse)
                .toList();
    }

    private SmartDeviceResponse toResponse(SmartDevice device) {
        return new SmartDeviceResponse(
                device.getId(),
                device.getName(),
                device.getDeviceType(),
                device.getConnectionType(),
                device.getMqttTopic(),
                device.getJoi().getId()
        );
    }
}
package com.marcelo271.neva_back_end.device.controller;
import com.marcelo271.neva_back_end.device.dto.IRSignalRequest;
import com.marcelo271.neva_back_end.device.dto.IRSignalResponse;
import com.marcelo271.neva_back_end.device.entities.IRSignal;
import com.marcelo271.neva_back_end.device.service.IRSignalService;
import org.springframework.http.HttpStatus;
import org.springframework.web.bind.annotation.*;

@RestController
@RequestMapping("/api/v1/devices")
public class IRSignalController {

    private final IRSignalService irSignalService;

    public IRSignalController(IRSignalService irSignalService) {
        this.irSignalService = irSignalService;
    }

    @PostMapping("/{deviceId}/ir-signals")
    @ResponseStatus(HttpStatus.CREATED)
    public IRSignalResponse save(
            @PathVariable Long deviceId,
            @RequestBody IRSignalRequest request
    ) {
        IRSignal signal = irSignalService.save(
                deviceId,
                request.action(),
                request.protocol(),
                request.bits(),
                request.value(),
                request.frequencyHz(),
                request.rawData()
        );

        return new IRSignalResponse(
                signal.getId(),
                signal.getAction(),
                signal.getProtocol(),
                signal.getBits(),
                signal.getValue(),
                signal.getFrequencyHz(),
                signal.getRawData(),
                signal.getSmartDevice().getId()
        );
    }
}
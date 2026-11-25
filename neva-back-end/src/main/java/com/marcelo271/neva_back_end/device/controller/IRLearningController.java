package com.marcelo271.neva_back_end.device.controller;


import com.marcelo271.neva_back_end.device.dto.IRLearningRequest;
import com.marcelo271.neva_back_end.device.dto.IRLearningResponse;
import com.marcelo271.neva_back_end.device.service.IRLearningService;
import org.springframework.http.HttpStatus;
import org.springframework.web.bind.annotation.*;

@RestController
@RequestMapping("/api/v1")
public class IRLearningController {

    private final IRLearningService learningService;

    public IRLearningController(IRLearningService learningService) {
        this.learningService = learningService;
    }

    @PostMapping("/devices/{deviceId}/ir-learning")
    @ResponseStatus(HttpStatus.ACCEPTED)
    public IRLearningResponse start(
            @PathVariable Long deviceId,
            @RequestBody IRLearningRequest request
    ) {
        return learningService.start(
                deviceId,
                request.action()
        );
    }

    @GetMapping("/ir-learning/{sessionId}")
    public IRLearningResponse getStatus(
            @PathVariable String sessionId
    ) {
        return learningService.getStatus(sessionId);
    }

    @DeleteMapping("/ir-learning/{sessionId}")
    public IRLearningResponse cancel(
            @PathVariable String sessionId
    ) {
        return learningService.cancel(sessionId);
    }
}

package com.marcelo271.neva_back_end.device.service;


import com.marcelo271.neva_back_end.device.dto.*;
import com.marcelo271.neva_back_end.device.entities.IRLearningSession;
import com.marcelo271.neva_back_end.device.entities.IRSignal;
import com.marcelo271.neva_back_end.device.entities.SmartDevice;
import com.marcelo271.neva_back_end.device.enums.DeviceConnectionType;
import com.marcelo271.neva_back_end.device.enums.IRLearningStatus;
import com.marcelo271.neva_back_end.device.mqtt.MqttPublisherService;
import com.marcelo271.neva_back_end.device.repositories.IRLearningSessionRepository;
import com.marcelo271.neva_back_end.device.repositories.IRSignalRepository;
import com.marcelo271.neva_back_end.device.repositories.SmartDeviceRepository;
import org.springframework.beans.factory.annotation.Value;
import org.springframework.scheduling.annotation.Scheduled;
import org.springframework.stereotype.Service;
import org.springframework.transaction.annotation.Transactional;
import tools.jackson.databind.ObjectMapper;

import java.time.LocalDateTime;
import java.util.List;
import java.util.Map;
import java.util.UUID;

@Service
public class IRLearningService {

    private static final List<IRLearningStatus> ACTIVE_STATUSES =
            List.of(
                    IRLearningStatus.PENDING,
                    IRLearningStatus.LISTENING
            );

    private final IRLearningSessionRepository sessionRepository;
    private final SmartDeviceRepository deviceRepository;
    private final IRSignalRepository signalRepository;
    private final MqttPublisherService mqttPublisherService;
    private final ObjectMapper objectMapper;

    @Value("${mqtt.topics.ir-learn-start:joi/%d/ir/learn/start}")
    private String startTopic;

    @Value("${mqtt.topics.ir-learn-stop:joi/%d/ir/learn/stop}")
    private String stopTopic;

    @Value("${neva.ir-learning.timeout:30}")
    private long timeoutSeconds;

    public IRLearningService(
            IRLearningSessionRepository sessionRepository,
            SmartDeviceRepository deviceRepository,
            IRSignalRepository signalRepository,
            MqttPublisherService mqttPublisherService,
            ObjectMapper objectMapper
    ) {
        this.sessionRepository = sessionRepository;
        this.deviceRepository = deviceRepository;
        this.signalRepository = signalRepository;
        this.mqttPublisherService = mqttPublisherService;
        this.objectMapper = objectMapper;
    }

    @Transactional
    public IRLearningResponse start(Long deviceId, String action) {

        if (action == null || action.isBlank()) {
            throw new IllegalArgumentException(
                    "A ação do sinal é obrigatória"
            );
        }

        SmartDevice device = deviceRepository.findById(deviceId)
                .orElseThrow(() ->
                        new IllegalArgumentException(
                                "Dispositivo não encontrado"
                        )
                );

        if (device.getConnectionType() != DeviceConnectionType.IR) {
            throw new IllegalArgumentException(
                    "O dispositivo não utiliza conexão IR"
            );
        }

        if (sessionRepository.existsBySmartDevice_IdAndStatusIn(
                deviceId,
                ACTIVE_STATUSES
        )) {
            throw new IllegalStateException(
                    "Este dispositivo já possui uma captura em andamento"
            );
        }

        String sessionId = UUID.randomUUID().toString();

        LocalDateTime now = LocalDateTime.now();

        IRLearningSession session = new IRLearningSession();

        session.setSessionId(sessionId);
        session.setSmartDevice(device);
        session.setAction(action.trim());
        session.setStatus(IRLearningStatus.PENDING);
        session.setCreatedAt(now);
        session.setExpiresAt(now.plusSeconds(timeoutSeconds));

        sessionRepository.save(session);

        Map<String, Object> payload = Map.of(
                "sessionId", sessionId,
                "deviceId", device.getId(),
                "action", action.trim(),
                "timeout", timeoutSeconds * 1000
        );

        try {
            String json = objectMapper.writeValueAsString(payload);

            Long joiId = device.getJoi().getId();

            mqttPublisherService.publish(
                    String.format(startTopic, joiId),
                    json
            );

        } catch (Exception e) {
            session.setStatus(IRLearningStatus.FAILED);
            session.setErrorMessage(
                    "Não foi possível solicitar a captura ao ESP32"
            );

            throw new IllegalStateException(
                    "Falha ao iniciar aprendizado IR",
                    e
            );
        }

        return toResponse(
                session,
                "Solicitação de aprendizado enviada ao ESP32."
        );
    }

    @Transactional(readOnly = true)
    public IRLearningResponse getStatus(String sessionId) {

        IRLearningSession session = findSession(sessionId);

        return toResponse(
                session,
                getStatusMessage(session.getStatus())
        );
    }

    @Transactional
    public IRLearningResponse cancel(String sessionId) {

        IRLearningSession session = findSession(sessionId);

        if (!ACTIVE_STATUSES.contains(session.getStatus())) {
            throw new IllegalStateException(
                    "Esta sessão não pode mais ser cancelada"
            );
        }

        Long joiId = session.getSmartDevice().getJoi().getId();

        session.setStatus(IRLearningStatus.CANCELLED);

        try {
            mqttPublisherService.publish(
                    String.format(stopTopic, joiId),
                    objectMapper.writeValueAsString(
                            Map.of("sessionId", sessionId)
                    )
            );
        } catch (Exception e) {
            throw new IllegalStateException(
                    "Sessão cancelada no backend, mas não foi possível "
                            + "notificar o ESP32",
                    e
            );
        }

        return toResponse(
                session,
                "Aprendizado cancelado."
        );
    }

    @Transactional
    public void handleStatus(IRLearningStatusMessage message) {

        IRLearningSession session = findSession(message.sessionId());

        if (!ACTIVE_STATUSES.contains(session.getStatus())) {
            return;
        }

        if ("LISTENING".equalsIgnoreCase(message.status())) {
            session.setStatus(IRLearningStatus.LISTENING);
            return;
        }

        if ("EXPIRED".equalsIgnoreCase(message.status())) {
            session.setStatus(IRLearningStatus.EXPIRED);
            session.setErrorMessage("Tempo de captura esgotado.");
        }
    }

    @Transactional
    public void handleResult(IRLearningResultMessage message) {

        IRLearningSession session = findSession(message.sessionId());

        if (!ACTIVE_STATUSES.contains(session.getStatus())) {
            return;
        }

        SmartDevice device = session.getSmartDevice();

        if (!device.getId().equals(message.deviceId())) {
            failSession(session, "O dispositivo informado não corresponde à sessão.");
            return;
        }

        if ((message.rawData() == null || message.rawData().isEmpty())
                && (message.value() == null || message.value().isBlank())) {
            failSession(session, "O sinal recebido não possui dados.");
            return;
        }

        if (message.frequencyHz() != null
                && message.frequencyHz() <= 0) {
            failSession(session, "Frequência IR inválida.");
            return;
        }

        try {
            String rawData = message.rawData() == null
                    ? null
                    : objectMapper.writeValueAsString(message.rawData());

            IRSignal signal = signalRepository
                    .findBySmartDevice_IdAndActionIgnoreCase(
                            device.getId(),
                            session.getAction()
                    )
                    .orElseGet(IRSignal::new);

            signal.setSmartDevice(device);
            signal.setAction(session.getAction());
            signal.setProtocol(message.protocol());
            signal.setBits(message.bits());
            signal.setValue(message.value());
            signal.setFrequencyHz(message.frequencyHz());
            signal.setRawData(rawData);

            IRSignal savedSignal = signalRepository.save(signal);

            session.setSignalId(savedSignal.getId());
            session.setStatus(IRLearningStatus.COMPLETED);
            session.setCompletedAt(LocalDateTime.now());

        } catch (Exception e) {
            failSession(session, "Não foi possível salvar o sinal IR.");
            throw new IllegalStateException(
                    "Erro ao persistir sinal IR",
                    e
            );
        }
    }


    @Transactional
    public void handleError(IRLearningErrorMessage message) {

        IRLearningSession session = findSession(message.sessionId());

        if (!ACTIVE_STATUSES.contains(session.getStatus())) {
            return;
        }

        if (message.deviceId() != null &&
                !session.getSmartDevice().getId().equals(message.deviceId())) {

            failSession(
                    session,
                    "O dispositivo informado não corresponde à sessão."
            );
            return;
        }

        String errorMessage = message.message() == null ||
                message.message().isBlank()
                ? "Erro desconhecido durante a captura IR."
                : message.message();

        failSession(session, errorMessage);
    }


    @Scheduled(fixedDelay = 5000)
    @Transactional
    public void expireSessions() {

        List<IRLearningSession> expiredSessions =
                sessionRepository.findByStatusInAndExpiresAtBefore(
                        ACTIVE_STATUSES,
                        LocalDateTime.now()
                );

        for (IRLearningSession session : expiredSessions) {
            session.setStatus(IRLearningStatus.EXPIRED);
            session.setErrorMessage("Tempo de captura esgotado.");

            try {
                Long joiId = session.getSmartDevice().getJoi().getId();

                mqttPublisherService.publish(
                        String.format(stopTopic, joiId),
                        objectMapper.writeValueAsString(
                                Map.of(
                                        "sessionId",
                                        session.getSessionId()
                                )
                        )
                );
            } catch (Exception ignored) {
                // A sessão permanece expirada mesmo se o ESP32 não responder.
            }
        }
    }

    private IRLearningSession findSession(String sessionId) {

        return sessionRepository.findBySessionId(sessionId)
                .orElseThrow(() ->
                        new IllegalArgumentException(
                                "Sessão de aprendizado não encontrada"
                        )
                );
    }

    private void failSession(
            IRLearningSession session,
            String message
    ) {
        session.setStatus(IRLearningStatus.FAILED);
        session.setErrorMessage(message);
    }

    private IRLearningResponse toResponse(
            IRLearningSession session,
            String message
    ) {
        return new IRLearningResponse(
                session.getSessionId(),
                session.getSmartDevice().getId(),
                session.getAction(),
                session.getStatus(),
                session.getSignalId(),
                message
        );
    }

    private String getStatusMessage(IRLearningStatus status) {

        return switch (status) {
            case PENDING -> "Solicitação enviada ao ESP32.";
            case LISTENING -> "Aguardando sinal do controle remoto.";
            case COMPLETED -> "Sinal IR aprendido e salvo.";
            case FAILED -> "Ocorreu um erro durante o aprendizado.";
            case CANCELLED -> "Aprendizado cancelado.";
            case EXPIRED -> "Tempo de captura esgotado.";
        };
    }
}
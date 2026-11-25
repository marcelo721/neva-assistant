package com.marcelo271.neva_back_end.device.repositories;

import com.marcelo271.neva_back_end.device.entities.IRLearningSession;
import com.marcelo271.neva_back_end.device.enums.IRLearningStatus;
import org.springframework.data.jpa.repository.JpaRepository;

import java.time.LocalDateTime;
import java.util.Collection;
import java.util.List;
import java.util.Optional;

public interface IRLearningSessionRepository
        extends JpaRepository<IRLearningSession, Long> {

    Optional<IRLearningSession> findBySessionId(String sessionId);

    boolean existsBySmartDevice_IdAndStatusIn(
            Long deviceId,
            Collection<IRLearningStatus> statuses
    );

    List<IRLearningSession> findByStatusInAndExpiresAtBefore(
            Collection<IRLearningStatus> statuses,
            LocalDateTime dateTime
    );
}
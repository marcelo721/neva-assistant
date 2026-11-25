package com.marcelo271.neva_back_end.device.repositories;

import com.marcelo271.neva_back_end.device.entities.IRSignal;
import org.springframework.data.jpa.repository.JpaRepository;

import java.util.Optional;

public interface IRSignalRepository extends JpaRepository<IRSignal, Long> {

    Optional<IRSignal> findBySmartDevice_IdAndActionIgnoreCase(
            Long smartDeviceId,
            String action
    );
}

package com.marcelo271.neva_back_end.device.repositories;


import com.marcelo271.neva_back_end.device.entities.SmartDevice;
import org.springframework.data.jpa.repository.JpaRepository;

import java.util.List;
import java.util.Optional;

public interface SmartDeviceRepository extends JpaRepository<SmartDevice, Long> {

    List<SmartDevice> findByJoi_Id(Long joiId);

    Optional<SmartDevice> findByIdAndJoi_Id(Long id, Long joiId);

    Optional<SmartDevice> findByJoi_IdAndNameIgnoreCase(
            Long joiId,
            String name
    );
}

package com.marcelo271.neva_back_end.device.entities;


import com.marcelo271.neva_back_end.JOI.entities.JOI;
import com.marcelo271.neva_back_end.device.enums.DeviceConnectionType;
import jakarta.persistence.*;

@Entity
@Table(
        name = "smart_device",
        uniqueConstraints = {
                @UniqueConstraint(
                        name = "uk_smart_device_joi_name",
                        columnNames = {"joi_id", "name"}
                )
        })
public class SmartDevice {
    @Id
    @GeneratedValue(strategy = GenerationType.IDENTITY)
    private Long id;

    @Column(nullable = false)
    private String name;

    @Column(name = "device_type", nullable = false)
    private String deviceType;

    @Enumerated(EnumType.STRING)
    @Column(name = "connection_type", nullable = false)
    private DeviceConnectionType connectionType;

    @Column(name = "mqtt_topic")
    private String mqttTopic;

    @ManyToOne(fetch = FetchType.LAZY, optional = false)
    @JoinColumn(name = "joi_id", nullable = false)
    private JOI joi;

    public SmartDevice() {
    }

    public SmartDevice(
            String name,
            String deviceType,
            DeviceConnectionType connectionType,
            JOI joi
    ) {
        this.name = name;
        this.deviceType = deviceType;
        this.connectionType = connectionType;
        this.joi = joi;
    }

    public Long getId() {
        return id;
    }

    public String getName() {
        return name;
    }

    public void setName(String name) {
        this.name = name;
    }

    public String getDeviceType() {
        return deviceType;
    }

    public void setDeviceType(String deviceType) {
        this.deviceType = deviceType;
    }

    public DeviceConnectionType getConnectionType() {
        return connectionType;
    }

    public void setConnectionType(DeviceConnectionType connectionType) {
        this.connectionType = connectionType;
    }

    public String getMqttTopic() {
        return mqttTopic;
    }

    public void setMqttTopic(String mqttTopic) {
        this.mqttTopic = mqttTopic;
    }

    public JOI getJoi() {
        return joi;
    }

    public void setJoi(JOI joi) {
        this.joi = joi;
    }
}

package com.marcelo271.neva_back_end.device.entities;

import jakarta.persistence.*;

@Entity
@Table(
        name = "ir_signal",
        uniqueConstraints = {
                @UniqueConstraint(
                        name = "uk_ir_signal_device_action",
                        columnNames = {"smart_device_id", "action"}
                )
        }
)
public class IRSignal {

    @Id
    @GeneratedValue(strategy = GenerationType.IDENTITY)
    private Long id;

    @Column(nullable = false)
    private String action;

    private String protocol;

    private Integer bits;

    @Column(name = "ir_value")
    private String value;

    @Column(name = "frequency_hz")
    private Integer frequencyHz;

    @Lob
    @Column(name = "raw_data", columnDefinition = "LONGTEXT")
    private String rawData;

    @ManyToOne(fetch = FetchType.LAZY, optional = false)
    @JoinColumn(name = "smart_device_id", nullable = false)
    private SmartDevice smartDevice;

    public IRSignal() {
    }

    public Long getId() {
        return id;
    }

    public String getAction() {
        return action;
    }

    public void setAction(String action) {
        this.action = action;
    }

    public String getProtocol() {
        return protocol;
    }

    public void setProtocol(String protocol) {
        this.protocol = protocol;
    }

    public Integer getBits() {
        return bits;
    }

    public void setBits(Integer bits) {
        this.bits = bits;
    }

    public String getValue() {
        return value;
    }

    public void setValue(String value) {
        this.value = value;
    }

    public Integer getFrequencyHz() {
        return frequencyHz;
    }

    public void setFrequencyHz(Integer frequencyHz) {
        this.frequencyHz = frequencyHz;
    }

    public String getRawData() {
        return rawData;
    }

    public void setRawData(String rawData) {
        this.rawData = rawData;
    }

    public SmartDevice getSmartDevice() {
        return smartDevice;
    }

    public void setSmartDevice(SmartDevice smartDevice) {
        this.smartDevice = smartDevice;
    }
}

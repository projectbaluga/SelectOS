package main

import (
	"testing"
	"time"
)

func TestValidNativeAudit(t *testing.T) {
	valid := nativeAuditPayload{
		DeviceID: "selectos-lab-001",
		AuditID: "boot-2026-11-29-000001",
		CollectedAt: time.Date(2026,11,29,10,0,0,0,time.UTC),
		Manufacturer: "Example OEM",
		Model: "Example PC",
		FirmwareVendor: "Example Firmware",
		Firmware: "1.2.3",
		BootMode: "UEFI",
		CPUModel: "Example CPU",
		CPUCores: 8,
		MemoryBytes: 16*1024*1024*1024,
		SelectOS: "native-dev",
	}
	if !validNativeAudit(valid) { t.Fatal("expected valid one-time audit to pass") }
}

func TestRejectInvalidNativeAudit(t *testing.T) {
	base := nativeAuditPayload{DeviceID:"selectos-lab-001",AuditID:"boot-000001",CollectedAt:time.Now().UTC()}
	cases := []nativeAuditPayload{
		{AuditID:base.AuditID,CollectedAt:base.CollectedAt},
		{DeviceID:"bad/id",AuditID:base.AuditID,CollectedAt:base.CollectedAt},
		{DeviceID:base.DeviceID,AuditID:"x",CollectedAt:base.CollectedAt},
		{DeviceID:base.DeviceID,AuditID:base.AuditID},
		{DeviceID:base.DeviceID,AuditID:base.AuditID,CollectedAt:base.CollectedAt,CPUCores:4097},
		{DeviceID:base.DeviceID,AuditID:base.AuditID,CollectedAt:base.CollectedAt,Model:string(make([]byte,257))},
	}
	for i, input := range cases {
		if validNativeAudit(input) { t.Errorf("case %d unexpectedly passed validation",i) }
	}
}

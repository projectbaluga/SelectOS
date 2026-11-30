package main

import (
	"testing"
	"net/http"
	"net/http/httptest"
	"encoding/json"
	"strings"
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
		SMBIOS: nativeAuditSmbios{
			Type0: nativeAuditSmbiosType0{Vendor: "Example BIOS", Version: "1.2.3", ReleaseDate: "11/30/2026"},
			Type1: nativeAuditSmbiosType1{Manufacturer: "Example OEM", Product: "Example PC", Serial: "SYSTEM-1234"},
			Type2: nativeAuditSmbiosType2{Manufacturer: "Example Board", Product: "Example Motherboard", Serial: "BOARD-1234"},
		},
	}
	if !validNativeAudit(valid) { t.Fatal("expected valid one-time audit to pass") }
}


func TestNativeAuditPreservesSMBIOSInventory(t *testing.T) {
	input := nativeAuditPayload{
		DeviceID: "selectos-lab-001",
		AuditID: "boot-2026-11-30-000001",
		TimeZoneKnown: false,
		CollectedAt: time.Date(2026, 11, 30, 10, 0, 0, 0, time.UTC),
		SMBIOS: nativeAuditSmbios{
			Type0: nativeAuditSmbiosType0{Vendor: "Example BIOS", Version: "2.1", ReleaseDate: "11/30/2026"},
			Type1: nativeAuditSmbiosType1{Manufacturer: "Example OEM", Product: "Example PC", Serial: "SYSTEM-1234"},
			Type2: nativeAuditSmbiosType2{Manufacturer: "Example Board", Product: "Example Board Product", Serial: "BOARD-1234"},
		},
	}
	encoded, err := json.Marshal(input)
	if err != nil { t.Fatal(err) }
	var decoded nativeAuditPayload
	if err := json.Unmarshal(encoded, &decoded); err != nil { t.Fatal(err) }
	if decoded.TimeZoneKnown { t.Fatal("expected unknown firmware timezone to remain unknown") }
	if decoded.SMBIOS.Type0.Vendor != "Example BIOS" ||
		decoded.SMBIOS.Type1.Serial != "SYSTEM-1234" ||
		decoded.SMBIOS.Type2.Manufacturer != "Example Board" {
		t.Fatalf("SMBIOS inventory was not preserved: %+v", decoded.SMBIOS)
	}
	if !validNativeAudit(decoded) { t.Fatal("expected SMBIOS audit payload to validate") }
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

func TestNativeAuditID(t *testing.T) {
	for _, id := range []string{"boot-2026-11-29-000001", "machine_0001.audit"} {
		if !validNativeAuditID(id) { t.Errorf("expected audit ID %q to be valid", id) }
	}
	for _, id := range []string{"", "short", "bad/id-0001", "contains space", string(make([]byte, 81))} {
		if validNativeAuditID(id) { t.Errorf("expected audit ID %q to be rejected", id) }
	}
}

func TestNativeAuditReceiverRejectsMissingOrInvalidToken(t *testing.T) {
	t.Setenv("SELECTOS_NATIVE_AUDIT_TOKEN", strings.Repeat("s", 32))
	for _, token := range []string{"", strings.Repeat("x", 32)} {
		req := httptest.NewRequest(http.MethodPost, "/v1/native/audits", strings.NewReader("{}"))
		if token != "" { req.Header.Set("X-SelectOS-Audit-Token", token) }
		rec := httptest.NewRecorder()
		(&Server{}).receiveNativeAudit(rec, req)
		if rec.Code != http.StatusUnauthorized { t.Fatalf("token %q: got %d, want 401", token, rec.Code) }
	}
}

func TestNativeAuditReceiverRejectsMalformedPayload(t *testing.T) {
	t.Setenv("SELECTOS_NATIVE_AUDIT_TOKEN", strings.Repeat("s", 32))
	req := httptest.NewRequest(http.MethodPost, "/v1/native/audits", strings.NewReader("{"))
	req.Header.Set("X-SelectOS-Audit-Token", strings.Repeat("s", 32))
	rec := httptest.NewRecorder()
	(&Server{}).receiveNativeAudit(rec, req)
	if rec.Code != http.StatusBadRequest { t.Fatalf("got %d, want 400", rec.Code) }
}

package main

import (
	"crypto/subtle"
	"database/sql"
	"encoding/json"
	"io"
	"net/http"
	"os"
	"time"
)

type nativeAuditPayload struct {
	DeviceID       string            `json:"device_id"`
	AuditID        string            `json:"audit_id"`
	CollectedAt    time.Time         `json:"collected_at"`
	Manufacturer   string            `json:"manufacturer"`
	Model          string            `json:"model"`
	FirmwareVendor string            `json:"firmware_vendor"`
	Firmware       string            `json:"firmware_version"`
	BaseboardManufacturer string `json:"baseboard_manufacturer"`
	BaseboardProduct string `json:"baseboard_product"`
	BiosVendor string `json:"bios_vendor"`
	BiosVersion string `json:"bios_version"`
	BootMode       string            `json:"boot_mode"`
	CPUModel       string            `json:"cpu_model"`
	CPUCores       int               `json:"cpu_cores"`
	MemoryBytes    uint64            `json:"memory_bytes"`
	SelectOS       string            `json:"selectos_version"`
	Disks          []json.RawMessage `json:"disks"`
	BootEntries    []json.RawMessage `json:"boot_entries"`
}

func migrateNativeAudits(db *sql.DB) error {
	_, err := db.Exec(`CREATE TABLE IF NOT EXISTS native_audits (
		audit_id TEXT PRIMARY KEY,
		device_id TEXT NOT NULL,
		collected_at TIMESTAMPTZ NOT NULL,
		received_at TIMESTAMPTZ NOT NULL DEFAULT CURRENT_TIMESTAMP,
		remote_ip TEXT NOT NULL DEFAULT '',
		payload JSONB NOT NULL
	)`)
	if err != nil { return err }
	_, err = db.Exec(`CREATE INDEX IF NOT EXISTS native_audits_device_received_idx ON native_audits(device_id, received_at DESC)`)
	return err
}

func validNativeAudit(in nativeAuditPayload) bool {
	if !validDeviceID(in.DeviceID) || !validNativeAuditID(in.AuditID) ||
		in.CollectedAt.IsZero() || in.CollectedAt.Before(time.Date(2020,1,1,0,0,0,0,time.UTC)) ||
		in.CPUCores < 0 || in.CPUCores > 4096 {
		return false
	}
	for _, value := range []string{in.Manufacturer,in.Model,in.FirmwareVendor,in.Firmware,in.BaseboardManufacturer,in.BaseboardProduct,in.BiosVendor,in.BiosVersion,in.BootMode,in.CPUModel,in.SelectOS} {
		if len(value) > 256 { return false }
	}
	return len(in.Disks) <= 128 && len(in.BootEntries) <= 64
}

func validNativeAuditID(value string) bool {
	if len(value) < 8 || len(value) > 80 { return false }
	for _, ch := range value {
		if !(ch >= 'a' && ch <= 'z' || ch >= 'A' && ch <= 'Z' || ch >= '0' && ch <= '9' || ch == '-' || ch == '_' || ch == '.') { return false }
	}
	return true
}

func (s *Server) receiveNativeAudit(w http.ResponseWriter, r *http.Request) {
	secret := os.Getenv("SELECTOS_NATIVE_AUDIT_TOKEN")
	provided := r.Header.Get("X-SelectOS-Audit-Token")
	if len(secret) < 32 || len(provided) != len(secret) ||
		subtle.ConstantTimeCompare([]byte(secret), []byte(provided)) != 1 {
		write(w, http.StatusUnauthorized, response{"error":"native audit token is not configured or invalid"})
		return
	}
	var in nativeAuditPayload
	decoder := json.NewDecoder(http.MaxBytesReader(w, r.Body, 64*1024))
	if decoder.Decode(&in) != nil || !validNativeAudit(in) {
		write(w, http.StatusBadRequest, response{"error":"invalid native audit payload"})
		return
	}
	var trailing any
	if err := decoder.Decode(&trailing); err != io.EOF {
		write(w, http.StatusBadRequest, response{"error":"invalid trailing JSON data"})
		return
	}
	payload, err := json.Marshal(in)
	if err != nil { write(w, http.StatusBadRequest, response{"error":"invalid audit payload"}); return }
	result, err := s.db.Exec(`INSERT INTO native_audits(audit_id,device_id,collected_at,remote_ip,payload)
		VALUES($1,$2,$3,$4,$5::jsonb) ON CONFLICT(audit_id) DO NOTHING`,
		in.AuditID, in.DeviceID, in.CollectedAt.UTC(), remoteIP(r), string(payload))
	if err != nil { write(w, http.StatusInternalServerError, response{"error":"could not store native audit"}); return }
	inserted, _ := result.RowsAffected()
	write(w, http.StatusAccepted, response{"accepted":true,"duplicate":inserted == 0,"audit_id":in.AuditID})
}

func (s *Server) listNativeAudits(w http.ResponseWriter, r *http.Request, c claims) {
	rows, err := s.db.Query(`SELECT audit_id,device_id,collected_at,received_at,remote_ip,payload
		FROM native_audits ORDER BY received_at DESC LIMIT 200`)
	if err != nil { write(w, http.StatusInternalServerError, response{"error":"database error"}); return }
	defer rows.Close()
	out := []response{}
	for rows.Next() {
		var id, device, ip string
		var collected, received time.Time
		var raw []byte
		if rows.Scan(&id,&device,&collected,&received,&ip,&raw) != nil { continue }
		var payload nativeAuditPayload
		if json.Unmarshal(raw,&payload) != nil { continue }
		out = append(out,response{"audit_id":id,"device_id":device,"collected_at":collected,"received_at":received,"remote_ip":ip,"manufacturer":payload.Manufacturer,"model":payload.Model,"firmware_vendor":payload.FirmwareVendor,"firmware_version":payload.Firmware,"baseboard_manufacturer":payload.BaseboardManufacturer,"baseboard_product":payload.BaseboardProduct,"bios_vendor":payload.BiosVendor,"bios_version":payload.BiosVersion,"boot_mode":payload.BootMode,"cpu_model":payload.CPUModel,"cpu_cores":payload.CPUCores,"memory_bytes":payload.MemoryBytes,"selectos_version":payload.SelectOS,"disks":payload.Disks,"boot_entries":payload.BootEntries})
	}
	if rows.Err() != nil { write(w,http.StatusInternalServerError,response{"error":"could not read native audits"}); return }
	write(w,http.StatusOK,response{"audits":out})
}


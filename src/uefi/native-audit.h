#ifndef SELECTOS_NATIVE_AUDIT_H
#define SELECTOS_NATIVE_AUDIT_H

#include <efi.h>

#define SELECTOS_AUDIT_CONFIG_MAX 1024U
#define SELECTOS_AUDIT_BODY_MAX (64U * 1024U)
#define SELECTOS_AUDIT_DEVICE_MAX 64U
#define SELECTOS_AUDIT_TOKEN_MAX 256U

typedef struct {
    CHAR8 host[16];
    CHAR8 port[6];
    CHAR8 device_id[SELECTOS_AUDIT_DEVICE_MAX];
    CHAR8 token[SELECTOS_AUDIT_TOKEN_MAX];
    CHAR8 url[96];
} SELECTOS_AUDIT_CONFIG;

/* Parse the read-only, line-oriented ESP config and submit one audit attempt. */
BOOLEAN SelectOSAuditParseConfig(const CHAR8 *data, UINTN length,
                                 SELECTOS_AUDIT_CONFIG *config);
EFI_STATUS SelectOSNativeAudit(EFI_HANDLE imageHandle,
                               const CHAR16 *selectedLabel,
                               const CHAR16 *selectedPath);

#endif

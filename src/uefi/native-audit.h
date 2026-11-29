#ifndef SELECTOS_NATIVE_AUDIT_H
#define SELECTOS_NATIVE_AUDIT_H
#include <efi.h>
BOOLEAN SelectOSAuditRun(EFI_HANDLE image, EFI_SYSTEM_TABLE *system_table,
                         const CHAR8 *config_data, UINTN config_length,
                         const CHAR16 *selected_label, const CHAR16 *selected_path);
#endif

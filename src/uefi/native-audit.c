#include <efi.h>
#include <efilib.h>
#include "native-audit.h"
#include "native-audit-http.h"

#define SELECTOS_AUDIT_CONFIG_PATH L"\\EFI\\SelectOS\\native-audit.conf"
#define SELECTOS_HTTP_TIMEOUT_MS 5000U
#define SELECTOS_HTTP_CANCEL_WAIT_MS 1500U
#define SELECTOS_SMBIOS_MAX_BYTES (16U * 1024U * 1024U)
#define SELECTOS_SMBIOS_MAX_RECORDS 4096U

static EFI_GUID SelectOSRngGuid =
    {0x3152bca5,0xeade,0x433d,{0x86,0x2e,0xc0,0x1c,0xdc,0x29,0x1f,0x44}};
static EFI_GUID SelectOSSmbiosGuid =
    {0xeb9d2d31,0x2d88,0x11d3,{0x9a,0x16,0x00,0x90,0x27,0x3f,0xc1,0x4d}};
static EFI_GUID SelectOSSmbios3Guid =
    {0xf2fd1544,0x9794,0x4a2c,{0x99,0x2e,0xe5,0xbb,0xcf,0x20,0xe3,0x94}};
static EFI_GUID SelectOSHttpServiceBindingGuid =
    EFI_HTTP_SERVICE_BINDING_PROTOCOL_GUID;
static EFI_GUID SelectOSHttpProtocolGuid =
    EFI_HTTP_PROTOCOL_GUID;
static EFI_GUID SelectOSDhcp4ServiceBindingGuid =
    {0x9d9a39d8,0xbd42,0x4a73,{0xa4,0xd5,0x8e,0xe9,0x4b,0xe1,0x13,0x80}};
static EFI_GUID SelectOSDhcp4ProtocolGuid =
    {0x8a219718,0x4ef5,0x4761,{0x91,0xc8,0xc0,0xf0,0x4b,0xda,0x9e,0x56}};
static EFI_GUID SelectOSSimpleNetworkGuid =
    EFI_SIMPLE_NETWORK_PROTOCOL_GUID;
/* PCI I/O discovery starts NIC drivers that have not installed SNP yet. */
static EFI_GUID SelectOSPciIoGuid =
    {0x4cf5b200,0x68b8,0x4ca5,{0x9e,0xec,0xb2,0x3e,0x3f,0x50,0x02,0x9a}};

typedef struct {
    CHAR8 Type0Vendor[129];
    CHAR8 Type0Version[129];
    CHAR8 Type0Date[129];
    CHAR8 Type1Manufacturer[129];
    CHAR8 Type1Product[129];
    CHAR8 Type1Version[129];
    CHAR8 Type1Serial[129];
    CHAR8 Type2Manufacturer[129];
    CHAR8 Type2Product[129];
    CHAR8 Type2Version[129];
    CHAR8 Type2Serial[129];
} SELECTOS_SMBIOS_INVENTORY;

typedef struct _SELECTOS_DHCP4_PROTOCOL SELECTOS_DHCP4_PROTOCOL;
typedef struct {
    UINT32 DiscoverTryCount;
    UINT32 *DiscoverTimeout;
    UINT32 RequestTryCount;
    UINT32 *RequestTimeout;
    UINT8 ClientAddress[4];
    VOID *Dhcp4Callback;
    VOID *CallbackContext;
    UINT32 OptionCount;
    VOID **OptionList;
} SELECTOS_DHCP4_CONFIG_DATA;

typedef struct {
    UINT32 State;
    SELECTOS_DHCP4_CONFIG_DATA ConfigData;
    UINT8 ClientAddress[4];
    UINT8 ClientMacAddress[32];
    UINT8 ServerAddress[4];
    UINT8 RouterAddress[4];
    UINT8 SubnetMask[4];
    UINT32 LeaseTime;
    VOID *ReplyPacket;
} SELECTOS_DHCP4_MODE_DATA;

typedef EFI_STATUS (EFIAPI *SELECTOS_DHCP4_GET_MODE_DATA)(
    SELECTOS_DHCP4_PROTOCOL *, SELECTOS_DHCP4_MODE_DATA *);
typedef EFI_STATUS (EFIAPI *SELECTOS_DHCP4_CONFIGURE)(
    SELECTOS_DHCP4_PROTOCOL *, SELECTOS_DHCP4_CONFIG_DATA *);
typedef EFI_STATUS (EFIAPI *SELECTOS_DHCP4_START)(
    SELECTOS_DHCP4_PROTOCOL *, EFI_EVENT);
typedef EFI_STATUS (EFIAPI *SELECTOS_DHCP4_ACTION)(SELECTOS_DHCP4_PROTOCOL *);
struct _SELECTOS_DHCP4_PROTOCOL {
    SELECTOS_DHCP4_GET_MODE_DATA GetModeData;
    SELECTOS_DHCP4_CONFIGURE Configure;
    SELECTOS_DHCP4_START Start;
    SELECTOS_DHCP4_ACTION RenewRebind;
    SELECTOS_DHCP4_ACTION Release;
    SELECTOS_DHCP4_ACTION Stop;
    VOID *Build;
    VOID *TransmitReceive;
    VOID *Parse;
};

typedef struct {
    SELECTOS_SERVICE_BINDING *ServiceBinding;
    SELECTOS_DHCP4_PROTOCOL *Dhcp;
    EFI_HANDLE Child;
    BOOLEAN Configured;
    BOOLEAN Started;
    UINT32 DiscoverTimeout[2];
    UINT32 RequestTimeout[2];
} SELECTOS_DHCP4_CONTEXT;

static EFI_STATUS AuditAcquireDhcp4(EFI_HANDLE parent,
                                    SELECTOS_DHCP4_CONTEXT **result);
static BOOLEAN AuditDestroyDhcp4(SELECTOS_DHCP4_CONTEXT *context);
static VOID EFIAPI AuditHttpEventNotify(EFI_EVENT event, VOID *context);
static BOOLEAN AuditWaitToken(SELECTOS_HTTP_PROTOCOL *http,
                              SELECTOS_HTTP_TOKEN *token,
                              volatile BOOLEAN *completed,
                              UINTN timeoutMilliseconds);
static VOID AuditCloseEvent(EFI_EVENT *event);

typedef struct {
    SELECTOS_SERVICE_BINDING *ServiceBinding;
    SELECTOS_HTTP_PROTOCOL *Http;
    SELECTOS_DHCP4_CONTEXT *Dhcp;
    EFI_HANDLE Child;
    BOOLEAN Configured;
    BOOLEAN RequestInFlight;
    BOOLEAN ResponseInFlight;
    volatile BOOLEAN RequestDone;
    volatile BOOLEAN ResponseDone;
    EFI_EVENT RequestEvent;
    EFI_EVENT ResponseEvent;
    SELECTOS_HTTP_TOKEN RequestToken;
    SELECTOS_HTTP_TOKEN ResponseToken;
    SELECTOS_HTTP_MESSAGE RequestMessage;
    SELECTOS_HTTP_MESSAGE ResponseMessage;
    SELECTOS_HTTP_REQUEST_DATA RequestData;
    SELECTOS_HTTP_RESPONSE_DATA ResponseData;
    SELECTOS_HTTP_CONFIG_DATA HttpConfig;
    SELECTOS_HTTP_IPV4_ACCESS_POINT AccessPoint;
    SELECTOS_HTTP_HEADER Headers[4];
    CHAR16 Url[96];
    CHAR8 HostHeader[24];
    CHAR8 TokenHeader[SELECTOS_AUDIT_TOKEN_MAX];
    CHAR8 ContentLengthHeader[24];
    VOID *Body;
    UINTN BodyLength;
    VOID *ResponseBody;
    UINTN ResponseBodyCapacity;
} SELECTOS_HTTP_CONTEXT;

static BOOLEAN AuditEqual(const CHAR8 *left, const CHAR8 *right) {
    UINTN i = 0;
    if (left == NULL || right == NULL) return FALSE;
    while (left[i] != 0 && right[i] != 0) {
        if (left[i] != right[i]) return FALSE;
        ++i;
    }
    return left[i] == right[i];
}

static BOOLEAN AuditPrefix(const CHAR8 *value, const CHAR8 *prefix) {
    UINTN i = 0;
    if (value == NULL || prefix == NULL) return FALSE;
    while (prefix[i] != 0) {
        if (value[i] != prefix[i]) return FALSE;
        ++i;
    }
    return TRUE;
}

static BOOLEAN AuditCopy(const CHAR8 *source, CHAR8 *destination, UINTN capacity) {
    UINTN i = 0;
    if (source == NULL || destination == NULL || capacity == 0) return FALSE;
    while (source[i] != 0 && i + 1 < capacity) {
        destination[i] = source[i];
        ++i;
    }
    if (source[i] != 0) {
        destination[0] = 0;
        return FALSE;
    }
    destination[i] = 0;
    return TRUE;
}

static BOOLEAN AuditIPv4(const CHAR8 *source, CHAR8 destination[16]) {
    UINTN input = 0, output = 0, octet, digits, value;
    if (source == NULL || destination == NULL) return FALSE;
    for (octet = 0; octet < 4; ++octet) {
        digits = 0;
        value = 0;
        while (source[input] >= '0' && source[input] <= '9') {
            value = value * 10 + (UINTN)(source[input] - '0');
            if (value > 255 || ++digits > 3 || output >= 15) return FALSE;
            destination[output++] = source[input++];
        }
        if (digits == 0 || (digits > 1 && source[input - digits] == '0'))
            return FALSE;
        if (octet != 3) {
            if (source[input] != '.' || output >= 15) return FALSE;
            destination[output++] = source[input++];
        }
    }
    if (source[input] != 0) return FALSE;
    destination[output] = 0;
    return TRUE;
}

static BOOLEAN AuditPort(const CHAR8 *source, CHAR8 destination[6]) {
    UINTN i = 0, digits = 0, value = 0;
    if (source == NULL || source[0] == 0) return FALSE;
    while (source[i] != 0) {
        CHAR8 ch = source[i++];
        if (ch < '0' || ch > '9' || ++digits > 5) return FALSE;
        value = value * 10 + (UINTN)(ch - '0');
        if (value > 65535) return FALSE;
    }
    if (value == 0 || (digits > 1 && source[0] == '0')) return FALSE;
    return AuditCopy(source, destination, 6);
}

static BOOLEAN AuditId(const CHAR8 *value) {
    UINTN i, length = 0;
    if (value == NULL || value[0] == 0) return FALSE;
    for (i = 0; value[i] != 0; ++i) {
        CHAR8 ch = value[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.'))
            return FALSE;
        if (++length > 80) return FALSE;
    }
    return length >= 8;
}

BOOLEAN SelectOSAuditParseConfig(const CHAR8 *data, UINTN length,
                                 SELECTOS_AUDIT_CONFIG *config) {
    CHAR8 line[320];
    UINTN position = 0, seen = 0;
    if (data == NULL || config == NULL || length == 0 ||
        length >= SELECTOS_AUDIT_CONFIG_MAX) return FALSE;
    SetMem(config, sizeof(*config), 0);
    while (position < length) {
        UINTN lineLength = 0;
        CHAR8 *equals, *value;
        while (position < length && data[position] != '\n') {
            CHAR8 ch = data[position++];
            if (ch == '\r' || ch < 0x20 || ch > 0x7e ||
                lineLength + 1 >= sizeof(line)) return FALSE;
            line[lineLength++] = ch;
        }
        if (position < length) ++position;
        if (lineLength == 0) continue;
        line[lineLength] = 0;
        equals = line;
        while (*equals != 0 && *equals != '=') ++equals;
        if (*equals != '=') return FALSE;
        *equals = 0;
        value = equals + 1;
        if (*value == 0) return FALSE;

        if (AuditEqual(line, "url")) {
            CHAR8 endpoint[128];
            CHAR8 *host, *path, *colon = NULL;
            UINTN endpointLength = 0;
            if ((seen & 1) != 0 || !AuditCopy(value, endpoint, sizeof(endpoint)))
                return FALSE;
            seen |= 1;
            endpointLength = 0;
            while (endpoint[endpointLength] != 0) ++endpointLength;
            if (endpointLength >= sizeof(endpoint) ||
                !AuditPrefix(endpoint, "http://")) return FALSE;
            host = endpoint + 7;
            path = host;
            while (*path != 0 && *path != '/') {
                if (*path == ':') {
                    if (colon != NULL) return FALSE;
                    colon = path;
                }
                ++path;
            }
            if (!AuditEqual(path, "/v1/native/audits")) return FALSE;
            *path = 0;
            if (colon != NULL) {
                *colon = 0;
                if (!AuditPort(colon + 1, config->port)) return FALSE;
            } else {
                config->port[0] = '8';
                config->port[1] = '0';
                config->port[2] = 0;
            }
            if (!AuditIPv4(host, config->host) ||
                !AuditCopy(value, config->url, sizeof(config->url)))
                return FALSE;
        } else if (AuditEqual(line, "device_id")) {
            if ((seen & 2) != 0 || !AuditId(value) ||
                !AuditCopy(value, config->device_id, sizeof(config->device_id)))
                return FALSE;
            seen |= 2;
        } else if (AuditEqual(line, "token")) {
            UINTN i, tokenLength = 0;
            if ((seen & 4) != 0) return FALSE;
            while (value[tokenLength] != 0) ++tokenLength;
            if (tokenLength < 32 || tokenLength >= sizeof(config->token))
                return FALSE;
            for (i = 0; i < tokenLength; ++i)
                if (value[i] < 0x21 || value[i] > 0x7e) return FALSE;
            if (!AuditCopy(value, config->token, sizeof(config->token)))
                return FALSE;
            seen |= 4;
        } else {
            return FALSE;
        }
    }
    return seen == 7;
}

static BOOLEAN AuditLeap(UINTN year) {
    return (year % 4) == 0 && ((year % 100) != 0 || (year % 400) == 0);
}

static BOOLEAN AuditValidTime(const EFI_TIME *time) {
    static const UINT8 MonthDays[12] =
        {31,28,31,30,31,30,31,31,30,31,30,31};
    UINTN maximum;
    if (time == NULL || time->Year < 2020 || time->Year > 9999 ||
        time->Month < 1 || time->Month > 12 || time->Hour > 23 ||
        time->Minute > 59 || time->Second > 59 ||
        time->Nanosecond > 999999999 || time->Day < 1 ||
        (time->TimeZone != 2047 &&
         (time->TimeZone < -1440 || time->TimeZone > 1440)) ||
        (time->Daylight & ~3) != 0)
        return FALSE;
    maximum = MonthDays[time->Month - 1];
    if (time->Month == 2 && AuditLeap(time->Year)) ++maximum;
    return time->Day <= maximum;
}

typedef struct _SELECTOS_RNG_PROTOCOL SELECTOS_RNG_PROTOCOL;
typedef EFI_STATUS (EFIAPI *SELECTOS_RNG_GET)(
    SELECTOS_RNG_PROTOCOL *, EFI_GUID *, UINTN, UINT8 *);
struct _SELECTOS_RNG_PROTOCOL {
    SELECTOS_RNG_GET GetRNG;
};

static UINT64 AuditReadTsc(VOID) {
    UINT32 low, high;
    __asm__ __volatile__("rdtsc" : "=a"(low), "=d"(high));
    return ((UINT64)high << 32) | (UINT64)low;
}

static BOOLEAN AuditGenerateId(const EFI_TIME *time, CHAR8 output[64]) {
    UINT8 random[16];
    SELECTOS_RNG_PROTOCOL *rng = NULL;
    EFI_STATUS status;
    BOOLEAN haveRandom = FALSE;
    static const CHAR8 hex[] = "0123456789abcdef";
    UINTN used = 0, i;
    if (time == NULL || output == NULL) return FALSE;
#define ID_CHAR(c) do { output[used++] = (CHAR8)(c); } while (0)
    ID_CHAR('s'); ID_CHAR('e'); ID_CHAR('l'); ID_CHAR('-');
    ID_CHAR('0' + (time->Year / 1000) % 10);
    ID_CHAR('0' + (time->Year / 100) % 10);
    ID_CHAR('0' + (time->Year / 10) % 10);
    ID_CHAR('0' + time->Year % 10);
    ID_CHAR('-');
    ID_CHAR('0' + time->Month / 10); ID_CHAR('0' + time->Month % 10);
    ID_CHAR('0' + time->Day / 10); ID_CHAR('0' + time->Day % 10);
    ID_CHAR('-');
#undef ID_CHAR

    status = uefi_call_wrapper(BS->LocateProtocol, 3, &SelectOSRngGuid,
                               NULL, (VOID **)&rng);
    if (!EFI_ERROR(status) && rng != NULL && rng->GetRNG != NULL) {
        status = uefi_call_wrapper(rng->GetRNG, 4, rng, NULL,
                                   sizeof(random), random);
        haveRandom = !EFI_ERROR(status);
    }
    if (!haveRandom) {
        /* An audit ID is a deduplication key, not a credential. Some UEFI
         * implementations omit EFI_RNG_PROTOCOL; use the x86 TSC as a
         * per-boot fallback rather than suppressing the inventory upload.
         */
        UINT64 seed = AuditReadTsc() ^
                      ((UINT64)time->Nanosecond << 17) ^
                      ((UINT64)time->Year << 48) ^
                      ((UINT64)time->Month << 40) ^
                      ((UINT64)time->Day << 32) ^
                      (UINT64)(UINTN)ST;
        if (seed == 0) seed = 0x9e3779b97f4a7c15ULL;
        for (i = 0; i < sizeof(random); ++i) {
            seed ^= seed >> 12;
            seed ^= seed << 25;
            seed ^= seed >> 27;
            seed *= 0x2545f4914f6cdd1dULL;
            random[i] = (UINT8)(seed >> 56);
        }
    }
    for (i = 0; i < sizeof(random); ++i) {
        output[used++] = hex[random[i] >> 4];
        output[used++] = hex[random[i] & 0x0f];
    }
    output[used] = 0;
    return AuditId(output);
}

#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
static VOID AuditDiagnostic(const CHAR16 *message) {
    if (ST != NULL && ST->ConOut != NULL && message != NULL)
        uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut,
                          (CHAR16 *)message);
}
#else
#define AuditDiagnostic(message) ((VOID)0)
#endif

static VOID AuditAppendNumber(CHAR8 *output, UINTN *used, UINTN capacity,
                              UINTN value) {
    CHAR8 digits[24];
    UINTN count = 0, i;
    do {
        digits[count++] = (CHAR8)('0' + value % 10);
        value /= 10;
    } while (value != 0 && count < sizeof(digits));
    for (i = count; i > 0; --i) {
        if (*used + 1 >= capacity) return;
        output[(*used)++] = digits[i - 1];
        output[*used] = 0;
    }
}

static BOOLEAN AuditAppend(CHAR8 *output, UINTN *used, UINTN capacity,
                           const CHAR8 *text) {
    UINTN i;
    if (text == NULL) return FALSE;
    for (i = 0; text[i] != 0; ++i) {
        if (*used + 1 >= capacity) return FALSE;
        output[(*used)++] = text[i];
    }
    output[*used] = 0;
    return TRUE;
}

static BOOLEAN AuditAppendChar(CHAR8 *output, UINTN *used, UINTN capacity,
                               CHAR8 value) {
    if (*used + 1 >= capacity) return FALSE;
    output[(*used)++] = value;
    output[*used] = 0;
    return TRUE;
}

static BOOLEAN AuditAppendJsonString(CHAR8 *output, UINTN *used,
                                     UINTN capacity, const CHAR8 *value) {
    UINTN i;
    if (!AuditAppendChar(output, used, capacity, '"')) return FALSE;
    for (i = 0; value != NULL && value[i] != 0; ++i) {
        UINT8 ch = (UINT8)value[i];
        if (ch < 0x20 || ch > 0x7e) ch = '?';
        if (ch == '"' || ch == '\\')
            if (!AuditAppendChar(output, used, capacity, '\\')) return FALSE;
        if (!AuditAppendChar(output, used, capacity, (CHAR8)ch)) return FALSE;
    }
    return AuditAppendChar(output, used, capacity, '"');
}

static VOID AuditUtf16ToAscii(const CHAR16 *input, CHAR8 *output,
                              UINTN capacity) {
    UINTN i = 0;
    if (output == NULL || capacity == 0) return;
    if (input != NULL) {
        while (input[i] != 0 && i + 1 < capacity) {
            UINT16 ch = (UINT16)input[i];
            output[i] = (ch >= 0x20 && ch <= 0x7e) ? (CHAR8)ch : '?';
            ++i;
        }
    }
    output[i] = 0;
}

static VOID AuditFormatRevision(UINT32 revision, CHAR8 output[24]) {
    UINTN used = 0;
    output[0] = 0;
    AuditAppendNumber(output, &used, 24, (revision >> 16) & 0xffff);
    AuditAppendChar(output, &used, 24, '.');
    AuditAppendNumber(output, &used, 24, revision & 0xffff);
}

static VOID AuditFormatTime(const EFI_TIME *time, CHAR8 output[40]) {
    UINTN used = 0, offset;
#define TIME_CHAR(c) AuditAppendChar(output, &used, 40, (CHAR8)(c))
#define TIME_TWO(v) do { TIME_CHAR('0' + ((v) / 10) % 10); TIME_CHAR('0' + (v) % 10); } while (0)
    output[0] = 0;
    TIME_CHAR('0' + (time->Year / 1000) % 10);
    TIME_CHAR('0' + (time->Year / 100) % 10);
    TIME_CHAR('0' + (time->Year / 10) % 10);
    TIME_CHAR('0' + time->Year % 10);
    TIME_CHAR('-'); TIME_TWO(time->Month); TIME_CHAR('-'); TIME_TWO(time->Day);
    TIME_CHAR('T'); TIME_TWO(time->Hour); TIME_CHAR(':');
    TIME_TWO(time->Minute); TIME_CHAR(':'); TIME_TWO(time->Second);
    /* UEFI uses 2047 when firmware has no configured UTC offset. Keep the
     * timestamp RFC3339-parseable and disclose that its offset is unknown.
     */
    if (time->TimeZone == 0 || time->TimeZone == 2047) {
        TIME_CHAR('Z');
    } else {
        offset = (UINTN)(time->TimeZone < 0 ? -(INTN)time->TimeZone :
                         (INTN)time->TimeZone);
        TIME_CHAR(time->TimeZone < 0 ? '-' : '+');
        TIME_TWO(offset / 60); TIME_CHAR(':'); TIME_TWO(offset % 60);
    }
#undef TIME_TWO
#undef TIME_CHAR
}

static BOOLEAN AuditChecksumValid(const UINT8 *data, UINTN length) {
    UINTN i;
    UINT8 sum = 0;
    for (i = 0; i < length; ++i) sum = (UINT8)(sum + data[i]);
    return sum == 0;
}

static VOID AuditSmbiosString(const UINT8 *record, const UINT8 *tableEnd,
                              UINT8 stringIndex, CHAR8 *output,
                              UINTN capacity) {
    const UINT8 *cursor;
    UINTN current = 1, used = 0;
    if (output == NULL || capacity == 0) return;
    output[0] = 0;
    if (record == NULL || stringIndex == 0 || record[1] < 4) return;
    cursor = record + record[1];
    while (cursor + 1 < tableEnd && !(cursor[0] == 0 && cursor[1] == 0)) {
        const UINT8 *start = cursor;
        while (cursor < tableEnd && *cursor != 0) ++cursor;
        if (cursor >= tableEnd) return;
        if (current == stringIndex) {
            while (start < cursor && used + 1 < capacity) {
                UINT8 ch = *start++;
                output[used++] = (ch >= 0x20 && ch <= 0x7e) ?
                                 (CHAR8)ch : '?';
            }
            output[used] = 0;
            return;
        }
        ++current;
        ++cursor;
    }
}

static const UINT8 *AuditSmbiosNext(const UINT8 *record,
                                    const UINT8 *tableEnd) {
    const UINT8 *cursor;
    if (record == NULL || record + 4 > tableEnd || record[1] < 4 ||
        record + record[1] > tableEnd) return NULL;
    cursor = record + record[1];
    while (cursor + 1 < tableEnd) {
        if (cursor[0] == 0 && cursor[1] == 0) return cursor + 2;
        ++cursor;
    }
    return NULL;
}

static VOID AuditParseSmbiosTable(UINT8 *table, UINTN tableLength,
                                  SELECTOS_SMBIOS_INVENTORY *inventory) {
    UINT8 *cursor;
    UINT8 *end;
    UINTN records = 0;
    if (table == NULL || inventory == NULL || tableLength < 4 ||
        tableLength > SELECTOS_SMBIOS_MAX_BYTES) return;
    cursor = table;
    end = table + tableLength;
    while (cursor + 4 <= end && records++ < SELECTOS_SMBIOS_MAX_RECORDS) {
        UINT8 type = cursor[0], formattedLength = cursor[1];
        const UINT8 *next;
        if (formattedLength < 4 || cursor + formattedLength > end) break;
        if (type == 0 && formattedLength > 8) {
            AuditSmbiosString(cursor, end, cursor[4],
                              inventory->Type0Vendor, sizeof(inventory->Type0Vendor));
            AuditSmbiosString(cursor, end, cursor[5],
                              inventory->Type0Version, sizeof(inventory->Type0Version));
            AuditSmbiosString(cursor, end, cursor[8],
                              inventory->Type0Date, sizeof(inventory->Type0Date));
        } else if (type == 1 && formattedLength >= 8) {
            AuditSmbiosString(cursor, end, cursor[4],
                              inventory->Type1Manufacturer, sizeof(inventory->Type1Manufacturer));
            AuditSmbiosString(cursor, end, cursor[5],
                              inventory->Type1Product, sizeof(inventory->Type1Product));
            AuditSmbiosString(cursor, end, cursor[6],
                              inventory->Type1Version, sizeof(inventory->Type1Version));
            AuditSmbiosString(cursor, end, cursor[7],
                              inventory->Type1Serial, sizeof(inventory->Type1Serial));
        } else if (type == 2 && formattedLength >= 8) {
            AuditSmbiosString(cursor, end, cursor[4],
                              inventory->Type2Manufacturer, sizeof(inventory->Type2Manufacturer));
            AuditSmbiosString(cursor, end, cursor[5],
                              inventory->Type2Product, sizeof(inventory->Type2Product));
            AuditSmbiosString(cursor, end, cursor[6],
                              inventory->Type2Version, sizeof(inventory->Type2Version));
            AuditSmbiosString(cursor, end, cursor[7],
                              inventory->Type2Serial, sizeof(inventory->Type2Serial));
        }
        if (type == 127) break;
        next = AuditSmbiosNext(cursor, end);
        if (next == NULL || next <= cursor) break;
        cursor = (UINT8 *)next;
    }
}

static BOOLEAN AuditGuidEqual(const EFI_GUID *left, const EFI_GUID *right) {
    return left != NULL && right != NULL &&
           left->Data1 == right->Data1 && left->Data2 == right->Data2 &&
           left->Data3 == right->Data3 &&
           CompareMem(left->Data4, right->Data4, sizeof(left->Data4)) == 0;
}

static VOID AuditCollectSmbios(SELECTOS_SMBIOS_INVENTORY *inventory) {
    UINTN i;
    if (inventory == NULL || ST == NULL || ST->ConfigurationTable == NULL)
        return;
    SetMem(inventory, sizeof(*inventory), 0);
    for (i = 0; i < ST->NumberOfTableEntries; ++i) {
        EFI_CONFIGURATION_TABLE *entry = &ST->ConfigurationTable[i];
        UINT8 *point = (UINT8 *)entry->VendorTable;
        if (point == NULL) continue;
        if (AuditGuidEqual(&entry->VendorGuid, &SelectOSSmbiosGuid)) {
            UINTN entryLength, tableLength;
            UINT32 tableAddress;
            entryLength = point[5];
            if (entryLength < 31 || entryLength > 64) continue;
            if (point[0] != '_' || point[1] != 'S' || point[2] != 'M' ||
                point[3] != '_' || point[16] != '_' || point[17] != 'D' ||
                point[18] != 'M' || point[19] != 'I' || point[20] != '_')
                continue;
            if (!AuditChecksumValid(point, entryLength) ||
                !AuditChecksumValid(point + 16, 15)) continue;
            tableLength = (UINTN)point[22] | ((UINTN)point[23] << 8);
            tableAddress = (UINT32)point[24] |
                           ((UINT32)point[25] << 8) |
                           ((UINT32)point[26] << 16) |
                           ((UINT32)point[27] << 24);
            if (tableLength != 0 && tableLength <= SELECTOS_SMBIOS_MAX_BYTES &&
                tableAddress != 0)
                AuditParseSmbiosTable((UINT8 *)(UINTN)tableAddress,
                                      tableLength, inventory);
            return;
        }
        if (AuditGuidEqual(&entry->VendorGuid, &SelectOSSmbios3Guid)) {
            UINTN entryLength, tableLength;
            UINT64 tableAddress = 0;
            if (point[0] != '_' || point[1] != 'S' || point[2] != 'M' ||
                point[3] != '3' || point[4] != '_') continue;
            entryLength = point[6];
            if (entryLength < 24 || entryLength > 64 ||
                !AuditChecksumValid(point, entryLength)) continue;
            tableLength = (UINTN)point[12] | ((UINTN)point[13] << 8) |
                          ((UINTN)point[14] << 16) | ((UINTN)point[15] << 24);
            tableAddress = (UINT64)point[16] |
                           ((UINT64)point[17] << 8) |
                           ((UINT64)point[18] << 16) |
                           ((UINT64)point[19] << 24) |
                           ((UINT64)point[20] << 32) |
                           ((UINT64)point[21] << 40) |
                           ((UINT64)point[22] << 48) |
                           ((UINT64)point[23] << 56);
            if (tableLength != 0 && tableLength <= SELECTOS_SMBIOS_MAX_BYTES &&
                tableAddress != 0)
                AuditParseSmbiosTable((UINT8 *)(UINTN)tableAddress,
                                      tableLength, inventory);
            return;
        }
    }
}

static BOOLEAN AuditBuildPayload(const SELECTOS_AUDIT_CONFIG *config,
                                 const EFI_TIME *time,
                                 const CHAR16 *selectedLabel,
                                 const CHAR16 *selectedPath,
                                 CHAR8 *output, UINTN capacity,
                                 UINTN *length) {
    SELECTOS_SMBIOS_INVENTORY smbios;
    CHAR8 auditId[64], timestamp[40], firmwareVendor[129], firmwareVersion[24];
    CHAR8 label[256], path[256];
    UINTN used = 0;
    if (config == NULL || !AuditValidTime(time) || output == NULL ||
        length == NULL || capacity < 512 || capacity > SELECTOS_AUDIT_BODY_MAX ||
        !AuditGenerateId(time, auditId)) return FALSE;
    AuditCollectSmbios(&smbios);
    AuditFormatTime(time, timestamp);
    AuditUtf16ToAscii(ST != NULL ? ST->FirmwareVendor : NULL,
                      firmwareVendor, sizeof(firmwareVendor));
    AuditFormatRevision(ST != NULL ? ST->FirmwareRevision : 0, firmwareVersion);
    AuditUtf16ToAscii(selectedLabel, label, sizeof(label));
    AuditUtf16ToAscii(selectedPath, path, sizeof(path));
    output[0] = 0;
#define AUDIT_TEXT(value) do { if (!AuditAppend(output, &used, capacity, (value))) return FALSE; } while (0)
#define AUDIT_JSON(value) do { if (!AuditAppendJsonString(output, &used, capacity, (value))) return FALSE; } while (0)
    AUDIT_TEXT("{\"device_id\":"); AUDIT_JSON(config->device_id);
    AUDIT_TEXT(",\"audit_id\":"); AUDIT_JSON(auditId);
    AUDIT_TEXT(",\"collected_at\":"); AUDIT_JSON(timestamp);
    AUDIT_TEXT(",\"time_zone_known\":");
    AUDIT_TEXT(time->TimeZone == 2047 ? "false" : "true");
    AUDIT_TEXT(",\"manufacturer\":"); AUDIT_JSON(smbios.Type1Manufacturer);
    AUDIT_TEXT(",\"model\":"); AUDIT_JSON(smbios.Type1Product);
    AUDIT_TEXT(",\"firmware_vendor\":"); AUDIT_JSON(firmwareVendor);
    AUDIT_TEXT(",\"firmware_version\":"); AUDIT_JSON(firmwareVersion);
    AUDIT_TEXT(",\"boot_mode\":\"UEFI\",\"cpu_model\":\"\",\"cpu_cores\":0,\"memory_bytes\":0,\"selectos_version\":\"native-dev\",\"disks\":[],\"boot_entries\":[{\"label\":");
    AUDIT_JSON(label);
    AUDIT_TEXT(",\"path\":"); AUDIT_JSON(path);
    AUDIT_TEXT(",\"selected\":true}],\"smbios\":{\"type0\":{\"vendor\":");
    AUDIT_JSON(smbios.Type0Vendor);
    AUDIT_TEXT(",\"version\":"); AUDIT_JSON(smbios.Type0Version);
    AUDIT_TEXT(",\"release_date\":"); AUDIT_JSON(smbios.Type0Date);
    AUDIT_TEXT("},\"type1\":{\"manufacturer\":"); AUDIT_JSON(smbios.Type1Manufacturer);
    AUDIT_TEXT(",\"product\":"); AUDIT_JSON(smbios.Type1Product);
    AUDIT_TEXT(",\"version\":"); AUDIT_JSON(smbios.Type1Version);
    AUDIT_TEXT(",\"serial\":"); AUDIT_JSON(smbios.Type1Serial);
    AUDIT_TEXT("},\"type2\":{\"manufacturer\":"); AUDIT_JSON(smbios.Type2Manufacturer);
    AUDIT_TEXT(",\"product\":"); AUDIT_JSON(smbios.Type2Product);
    AUDIT_TEXT(",\"version\":"); AUDIT_JSON(smbios.Type2Version);
    AUDIT_TEXT(",\"serial\":"); AUDIT_JSON(smbios.Type2Serial);
    AUDIT_TEXT("}}}");
#undef AUDIT_TEXT
#undef AUDIT_JSON
    *length = used;
    return used <= SELECTOS_AUDIT_BODY_MAX;
}

static EFI_STATUS AuditReadConfig(EFI_HANDLE imageHandle, CHAR8 *buffer,
                                  UINTN *length) {
    EFI_LOADED_IMAGE *loadedImage = NULL;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fileSystem = NULL;
    EFI_FILE_HANDLE root = NULL, file = NULL;
    EFI_STATUS status;
    UINTN bytes = SELECTOS_AUDIT_CONFIG_MAX;
    if (buffer == NULL || length == NULL) return EFI_INVALID_PARAMETER;
    *length = 0;
    status = uefi_call_wrapper(BS->HandleProtocol, 3, imageHandle,
                               &LoadedImageProtocol, (VOID **)&loadedImage);
    if (EFI_ERROR(status) || loadedImage == NULL ||
        loadedImage->DeviceHandle == NULL) return EFI_NOT_FOUND;
    status = uefi_call_wrapper(BS->HandleProtocol, 3, loadedImage->DeviceHandle,
                               &FileSystemProtocol, (VOID **)&fileSystem);
    if (EFI_ERROR(status) || fileSystem == NULL) return EFI_NOT_FOUND;
    status = uefi_call_wrapper(fileSystem->OpenVolume, 2, fileSystem, &root);
    if (EFI_ERROR(status) || root == NULL) return status;
    status = uefi_call_wrapper(root->Open, 5, root, &file,
                               SELECTOS_AUDIT_CONFIG_PATH,
                               EFI_FILE_MODE_READ, 0);
    if (EFI_ERROR(status) || file == NULL) {
        uefi_call_wrapper(root->Close, 1, root);
        return EFI_NOT_FOUND;
    }
    status = uefi_call_wrapper(file->Read, 3, file, &bytes, buffer);
    uefi_call_wrapper(file->Close, 1, file);
    uefi_call_wrapper(root->Close, 1, root);
    if (EFI_ERROR(status) || bytes == 0 || bytes >= SELECTOS_AUDIT_CONFIG_MAX)
        return EFI_INVALID_PARAMETER;
    *length = bytes;
    return EFI_SUCCESS;
}

static VOID EFIAPI AuditHttpEventNotify(EFI_EVENT event, VOID *context) {
    (void)event;
    if (context != NULL) *(volatile BOOLEAN *)context = TRUE;
}

static BOOLEAN AuditDestroyDhcp4(SELECTOS_DHCP4_CONTEXT *context) {
    EFI_STATUS status;
    if (context == NULL) return TRUE;
    if (context->Dhcp != NULL && context->Started && context->Dhcp->Stop != NULL) {
        status = uefi_call_wrapper(context->Dhcp->Stop, 1, context->Dhcp);
        if (EFI_ERROR(status) && status != EFI_NOT_STARTED) return FALSE;
        context->Started = FALSE;
    }
    if (context->Dhcp != NULL && context->Configured &&
        context->Dhcp->Configure != NULL) {
        status = uefi_call_wrapper(context->Dhcp->Configure, 2,
                                   context->Dhcp, NULL);
        if (EFI_ERROR(status)) return FALSE;
        context->Configured = FALSE;
    }
    if (context->Child != NULL && context->ServiceBinding != NULL &&
        context->ServiceBinding->DestroyChild != NULL) {
        status = uefi_call_wrapper(context->ServiceBinding->DestroyChild, 2,
                                   context->ServiceBinding, context->Child);
        if (EFI_ERROR(status)) return FALSE;
        context->Child = NULL;
    }
    uefi_call_wrapper(BS->FreePool, 1, context);
    return TRUE;
}

/* Acquire a transient DHCP lease for the exact controller that owns the
 * HTTP Service Binding child. This only creates/stops boot-services protocol
 * children; it does not persist network settings in firmware variables.
 */
static EFI_STATUS AuditAcquireDhcp4(EFI_HANDLE parent,
                                    SELECTOS_DHCP4_CONTEXT **result) {
    SELECTOS_SERVICE_BINDING *binding = NULL;
    SELECTOS_DHCP4_CONTEXT *context = NULL;
    SELECTOS_DHCP4_CONFIG_DATA config;
    SELECTOS_DHCP4_MODE_DATA mode;
    EFI_STATUS status;
    if (result == NULL || parent == NULL) return EFI_INVALID_PARAMETER;
    *result = NULL;

    status = uefi_call_wrapper(BS->HandleProtocol, 3, parent,
                               &SelectOSDhcp4ServiceBindingGuid,
                               (VOID **)&binding);
    if (EFI_ERROR(status) || binding == NULL ||
        binding->CreateChild == NULL || binding->DestroyChild == NULL)
        return EFI_NOT_FOUND;

    status = uefi_call_wrapper(BS->AllocatePool, 3, EfiBootServicesData,
                               sizeof(*context), (VOID **)&context);
    if (EFI_ERROR(status) || context == NULL) return EFI_OUT_OF_RESOURCES;
    SetMem(context, sizeof(*context), 0);
    context->ServiceBinding = binding;

    status = uefi_call_wrapper(binding->CreateChild, 2, binding,
                               &context->Child);
    if (EFI_ERROR(status) || context->Child == NULL) {
        (VOID)AuditDestroyDhcp4(context);
        return EFI_NOT_FOUND;
    }
    status = uefi_call_wrapper(BS->HandleProtocol, 3, context->Child,
                               &SelectOSDhcp4ProtocolGuid,
                               (VOID **)&context->Dhcp);
    if (EFI_ERROR(status) || context->Dhcp == NULL ||
        context->Dhcp->Configure == NULL || context->Dhcp->Start == NULL ||
        context->Dhcp->GetModeData == NULL) {
        (VOID)AuditDestroyDhcp4(context);
        return EFI_UNSUPPORTED;
    }

    SetMem(&config, sizeof(config), 0);
    context->DiscoverTimeout[0] = 1;
    context->DiscoverTimeout[1] = 1;
    context->RequestTimeout[0] = 1;
    context->RequestTimeout[1] = 1;
    config.DiscoverTryCount = 2;
    config.DiscoverTimeout = context->DiscoverTimeout;
    config.RequestTryCount = 2;
    config.RequestTimeout = context->RequestTimeout;
    status = uefi_call_wrapper(context->Dhcp->Configure, 2,
                               context->Dhcp, &config);
    if (EFI_ERROR(status)) {
        AuditDiagnostic(L"SELECTOS_AUDIT_DHCP_CONFIGURE_FAILED\r\n");
        AuditDestroyDhcp4(context);
        return status;
    }
    context->Configured = TRUE;

    /* With a NULL completion event UEFI Start() waits for Dhcp4Bound or
     * abort. The explicit discover/request timer arrays above bound that wait.
     */
    AuditDiagnostic(L"SELECTOS_AUDIT_DHCP_STARTING\r\n");
    status = uefi_call_wrapper(context->Dhcp->Start, 2,
                               context->Dhcp, NULL);
    if (EFI_ERROR(status)) {
        AuditDiagnostic(L"SELECTOS_AUDIT_DHCP_START_FAILED\r\n");
        (VOID)AuditDestroyDhcp4(context);
        return status;
    }
    context->Started = TRUE;
    AuditDiagnostic(L"SELECTOS_AUDIT_DHCP_STARTED\r\n");
    SetMem(&mode, sizeof(mode), 0);
    status = uefi_call_wrapper(context->Dhcp->GetModeData, 2,
                               context->Dhcp, &mode);
    if (EFI_ERROR(status) || mode.State != 4 ||
        (mode.ClientAddress[0] | mode.ClientAddress[1] |
         mode.ClientAddress[2] | mode.ClientAddress[3]) == 0) {
        AuditDiagnostic(L"SELECTOS_AUDIT_DHCP_NOT_BOUND\r\n");
        (VOID)AuditDestroyDhcp4(context);
        return EFI_NO_MAPPING;
    }
    AuditDiagnostic(L"SELECTOS_AUDIT_DHCP_BOUND\r\n");
    *result = context;
    return EFI_SUCCESS;
}

static BOOLEAN AuditWaitToken(SELECTOS_HTTP_PROTOCOL *http,
                              SELECTOS_HTTP_TOKEN *token,
                              volatile BOOLEAN *completed,
                              UINTN timeoutMilliseconds) {
    UINTN elapsed;
    EFI_STATUS status;
    if (completed == NULL || token == NULL) return FALSE;
    for (elapsed = 0; elapsed < timeoutMilliseconds; elapsed += 50) {
        /* Status is written before UEFI signals Token->Event. Checking it as
         * well as the notify callback also handles firmware that updates the
         * token but fails to dispatch the notification callback promptly.
         */
        if (*completed || token->Status != EFI_NOT_READY) return TRUE;
        if (http != NULL && http->Poll != NULL) {
            status = uefi_call_wrapper(http->Poll, 1, http);
            if (EFI_ERROR(status) && status != EFI_NOT_READY &&
                status != EFI_NOT_FOUND) {
                /* The completion callback remains authoritative. */
            }
        }
        uefi_call_wrapper(BS->Stall, 1, 50000);
    }
    return *completed || token->Status != EFI_NOT_READY;
}

static VOID AuditConnectNetworkControllers(VOID) {
    EFI_HANDLE *handles = NULL;
    UINTN count = 0, i;
    EFI_STATUS status;

    AuditDiagnostic(L"SELECTOS_AUDIT_PCI_CONNECT_BEGIN\r\n");
    /* Firmware may not have bound the NIC driver yet, so looking up SNP first
     * can return an empty set. Start PCI device drivers before searching for
     * the network protocol, then recursively connect each discovered NIC.
     */
    status = uefi_call_wrapper(BS->LocateHandleBuffer, 5, ByProtocol,
                               &SelectOSPciIoGuid, NULL, &count, &handles);
    if (!EFI_ERROR(status) && handles != NULL) {
        for (i = 0; i < count; ++i)
            uefi_call_wrapper(BS->ConnectController, 4,
                              handles[i], NULL, NULL, TRUE);
        uefi_call_wrapper(BS->FreePool, 1, handles);
        handles = NULL;
    }
    AuditDiagnostic(L"SELECTOS_AUDIT_PCI_CONNECT_DONE\r\n");

    count = 0;
    status = uefi_call_wrapper(BS->LocateHandleBuffer, 5, ByProtocol,
                               &SelectOSSimpleNetworkGuid, NULL, &count, &handles);
    if (EFI_ERROR(status) || handles == NULL) {
        AuditDiagnostic(L"SELECTOS_AUDIT_SNP_NOT_FOUND\r\n");
        return;
    }
    AuditDiagnostic(L"SELECTOS_AUDIT_SNP_FOUND\r\n");
    for (i = 0; i < count; ++i)
        uefi_call_wrapper(BS->ConnectController, 4, handles[i], NULL, NULL, TRUE);
    uefi_call_wrapper(BS->FreePool, 1, handles);
    AuditDiagnostic(L"SELECTOS_AUDIT_SNP_CONNECT_DONE\r\n");
}

static VOID AuditFreeResponseBuffers(SELECTOS_HTTP_CONTEXT *context) {
    if (context == NULL) return;
    if (context->ResponseMessage.Headers != NULL) {
        uefi_call_wrapper(BS->FreePool, 1, context->ResponseMessage.Headers);
        context->ResponseMessage.Headers = NULL;
    }
    if (context->ResponseMessage.Body != NULL) {
        uefi_call_wrapper(BS->FreePool, 1, context->ResponseMessage.Body);
        if (context->ResponseMessage.Body == context->ResponseBody)
            context->ResponseBody = NULL;
        context->ResponseMessage.Body = NULL;
    }
}

static VOID AuditCloseEvent(EFI_EVENT *event) {
    if (event != NULL && *event != NULL) {
        uefi_call_wrapper(BS->CloseEvent, 1, *event);
        *event = NULL;
    }
}

/* A true return means the request token no longer references its context.
 * If cancellation cannot prove quiescence within the bounded grace period,
 * the caller deliberately leaves the child and request buffers allocated.
 */
static BOOLEAN AuditCancelAndQuiesce(SELECTOS_HTTP_CONTEXT *context,
                                     BOOLEAN response) {
    SELECTOS_HTTP_TOKEN *token;
    volatile BOOLEAN *completed;
    BOOLEAN *inFlight;
    EFI_STATUS status;
    if (context == NULL) return TRUE;
    token = response ? &context->ResponseToken : &context->RequestToken;
    completed = response ? &context->ResponseDone : &context->RequestDone;
    inFlight = response ? &context->ResponseInFlight : &context->RequestInFlight;
    if (!*inFlight) return TRUE;
    status = uefi_call_wrapper(context->Http->Cancel, 2, context->Http, token);
    (void)status;
    if (AuditWaitToken(context->Http, token, completed, SELECTOS_HTTP_CANCEL_WAIT_MS)) {
        *inFlight = FALSE;
        return TRUE;
    }
    return FALSE;
}

static VOID AuditDestroyHttpContext(SELECTOS_HTTP_CONTEXT *context,
                                    BOOLEAN destroyChild) {
    if (context == NULL) return;
    if (context->ResponseInFlight || context->RequestInFlight) return;
    /* The HTTP protocol allocates response message buffers; release them only
     * after token completion, but before resetting/destroying that child.
     */
    AuditFreeResponseBuffers(context);
    if (context->Http != NULL && context->Configured) {
        EFI_STATUS status = uefi_call_wrapper(context->Http->Configure, 2,
                                               context->Http, NULL);
        if (EFI_ERROR(status)) return; /* Keep all related children alive. */
        context->Configured = FALSE;
    }
    if (destroyChild && context->Child != NULL &&
        context->ServiceBinding != NULL &&
        context->ServiceBinding->DestroyChild != NULL) {
        EFI_STATUS status = uefi_call_wrapper(context->ServiceBinding->DestroyChild, 2,
                                               context->ServiceBinding, context->Child);
        if (EFI_ERROR(status)) return;
        context->Child = NULL;
    }
    if (!AuditDestroyDhcp4(context->Dhcp)) return;
    context->Dhcp = NULL;
    AuditCloseEvent(&context->RequestEvent);
    AuditCloseEvent(&context->ResponseEvent);
    if (context->Body != NULL)
        uefi_call_wrapper(BS->FreePool, 1, context->Body);
    if (context->ResponseBody != NULL)
        uefi_call_wrapper(BS->FreePool, 1, context->ResponseBody);
    uefi_call_wrapper(BS->FreePool, 1, context);
}

static EFI_STATUS AuditHttpPost(const SELECTOS_AUDIT_CONFIG *config,
                                const CHAR8 *payload, UINTN payloadLength) {
    EFI_HANDLE *serviceHandles = NULL;
    UINTN serviceCount = 0, i;
    EFI_STATUS status;
    SELECTOS_HTTP_CONTEXT *context = NULL;
    if (config == NULL || payload == NULL || payloadLength == 0 ||
        payloadLength > SELECTOS_AUDIT_BODY_MAX) return EFI_INVALID_PARAMETER;

    AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_BINDING_LOOKUP\r\n");
    AuditConnectNetworkControllers();
    status = uefi_call_wrapper(BS->LocateHandleBuffer, 5, ByProtocol,
                               &SelectOSHttpServiceBindingGuid, NULL,
                               &serviceCount, &serviceHandles);
    if (EFI_ERROR(status) || serviceHandles == NULL || serviceCount == 0) {
        AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_BINDING_MISSING\r\n");
        return EFI_NOT_FOUND;
    }
    AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_BINDING_FOUND\r\n");

    for (i = 0; i < serviceCount; ++i) {
        SELECTOS_SERVICE_BINDING *binding = NULL;
        EFI_HANDLE child = NULL;
        SELECTOS_HTTP_PROTOCOL *http = NULL;
        SELECTOS_DHCP4_CONTEXT *dhcpContext = NULL;
        status = uefi_call_wrapper(BS->HandleProtocol, 3, serviceHandles[i],
                                   &SelectOSHttpServiceBindingGuid,
                                   (VOID **)&binding);
        if (EFI_ERROR(status) || binding == NULL || binding->CreateChild == NULL ||
            binding->DestroyChild == NULL) continue;
        status = AuditAcquireDhcp4(serviceHandles[i], &dhcpContext);
        if (EFI_ERROR(status) || dhcpContext == NULL) {
            AuditDiagnostic(L"SELECTOS_AUDIT_DHCP_UNAVAILABLE\r\n");
            continue;
        }
        status = uefi_call_wrapper(binding->CreateChild, 2, binding, &child);
        if (EFI_ERROR(status) || child == NULL) {
            (VOID)AuditDestroyDhcp4(dhcpContext);
            continue;
        }
        AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_CHILD_CREATED\r\n");
        status = uefi_call_wrapper(BS->HandleProtocol, 3, child,
                                   &SelectOSHttpProtocolGuid, (VOID **)&http);
        if (EFI_ERROR(status) || http == NULL) {
            uefi_call_wrapper(binding->DestroyChild, 2, binding, child);
            AuditDestroyDhcp4(dhcpContext);
            continue;
        }
        AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_PROTOCOL_FOUND\r\n");
        context = NULL;
        status = uefi_call_wrapper(BS->AllocatePool, 3, EfiBootServicesData,
                                   sizeof(*context), (VOID **)&context);
        if (EFI_ERROR(status) || context == NULL) {
            uefi_call_wrapper(binding->DestroyChild, 2, binding, child);
            (VOID)AuditDestroyDhcp4(dhcpContext);
            break;
        }
        SetMem(context, sizeof(*context), 0);
        context->ServiceBinding = binding;
        context->Dhcp = dhcpContext;
        context->Child = child;
        context->Http = http;
        status = uefi_call_wrapper(BS->AllocatePool, 3, EfiBootServicesData,
                                   SELECTOS_AUDIT_BODY_MAX, &context->Body);
        if (EFI_ERROR(status) || context->Body == NULL) {
            AuditDestroyHttpContext(context, TRUE);
            context = NULL;
            break;
        }
        CopyMem(context->Body, (VOID *)payload, payloadLength);
        context->BodyLength = payloadLength;
        break;
    }
    uefi_call_wrapper(BS->FreePool, 1, serviceHandles);
    if (context == NULL) return EFI_NOT_FOUND;

    for (i = 0; config->url[i] != 0 && i + 1 < sizeof(context->Url) / sizeof(context->Url[0]); ++i)
        context->Url[i] = (CHAR16)(UINT8)config->url[i];
    if (config->url[i] != 0) {
        AuditDestroyHttpContext(context, TRUE);
        return EFI_INVALID_PARAMETER;
    }
    context->Url[i] = 0;
    if (!AuditCopy(config->host, context->HostHeader, sizeof(context->HostHeader))) {
        AuditDestroyHttpContext(context, TRUE);
        return EFI_INVALID_PARAMETER;
    }
    if (!AuditEqual(config->port, "80")) {
        UINTN hostLength = 0;
        while (context->HostHeader[hostLength] != 0) ++hostLength;
        if (hostLength + 1 + 5 >= sizeof(context->HostHeader)) {
            AuditDestroyHttpContext(context, TRUE);
            return EFI_INVALID_PARAMETER;
        }
        context->HostHeader[hostLength++] = ':';
        for (i = 0; config->port[i] != 0; ++i)
            context->HostHeader[hostLength++] = config->port[i];
        context->HostHeader[hostLength] = 0;
    }
    if (!AuditCopy(config->token, context->TokenHeader,
                   sizeof(context->TokenHeader))) {
        AuditDestroyHttpContext(context, TRUE);
        return EFI_INVALID_PARAMETER;
    }

    context->AccessPoint.UseDefaultAddress = TRUE;
    context->HttpConfig.HttpVersion = SelectHttp11;
    context->HttpConfig.TimeOutMillisec = SELECTOS_HTTP_TIMEOUT_MS;
    context->HttpConfig.LocalAddressIsIPv6 = FALSE;
    context->HttpConfig.AccessPoint.IPv4Node = &context->AccessPoint;
    status = uefi_call_wrapper(context->Http->Configure, 2,
                               context->Http, &context->HttpConfig);
    if (EFI_ERROR(status)) {
        AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_CONFIGURE_FAILED\r\n");
        AuditDestroyHttpContext(context, TRUE);
        return status;
    }
    context->Configured = TRUE;
    AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_CONFIGURED\r\n");

    status = uefi_call_wrapper(BS->CreateEvent, 5, EVT_NOTIFY_SIGNAL,
                               TPL_CALLBACK, AuditHttpEventNotify,
                               (VOID *)&context->RequestDone, &context->RequestEvent);
    if (EFI_ERROR(status)) {
        AuditDestroyHttpContext(context, TRUE);
        return status;
    }
    status = uefi_call_wrapper(BS->CreateEvent, 5, EVT_NOTIFY_SIGNAL,
                               TPL_CALLBACK, AuditHttpEventNotify,
                               (VOID *)&context->ResponseDone, &context->ResponseEvent);
    if (EFI_ERROR(status)) {
        AuditDestroyHttpContext(context, TRUE);
        return status;
    }

    context->Headers[0].FieldName = "Host";
    context->Headers[0].FieldValue = context->HostHeader;
    context->Headers[1].FieldName = "Content-Type";
    context->Headers[1].FieldValue = "application/json";
    context->Headers[2].FieldName = "X-SelectOS-Audit-Token";
    context->Headers[2].FieldValue = context->TokenHeader;
    context->ContentLengthHeader[0] = 0;
    {
        UINTN contentLengthUsed = 0;
        AuditAppendNumber(context->ContentLengthHeader, &contentLengthUsed,
                          sizeof(context->ContentLengthHeader),
                          context->BodyLength);
    }
    context->Headers[3].FieldName = "Content-Length";
    context->Headers[3].FieldValue = context->ContentLengthHeader;
    context->RequestData.Method = SelectHttpPost;
    context->RequestData.Url = context->Url;
    context->RequestMessage.Data.Request = &context->RequestData;
    context->RequestMessage.HeaderCount = 4;
    context->RequestMessage.Headers = context->Headers;
    context->RequestMessage.BodyLength = context->BodyLength;
    context->RequestMessage.Body = context->Body;
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
    Print(L"SELECTOS_AUDIT_HTTP_REQUEST_BODY length=%u first=%02x%02x%02x%02x\r\n",
          context->RequestMessage.BodyLength,
          ((UINT8 *)context->RequestMessage.Body)[0],
          ((UINT8 *)context->RequestMessage.Body)[1],
          ((UINT8 *)context->RequestMessage.Body)[2],
          ((UINT8 *)context->RequestMessage.Body)[3]);
#endif
    context->RequestToken.Event = context->RequestEvent;
    context->RequestToken.Status = EFI_NOT_READY;
    context->RequestToken.Message = &context->RequestMessage;

    status = uefi_call_wrapper(context->Http->Request, 2,
                               context->Http, &context->RequestToken);
    if (EFI_ERROR(status)) {
        AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_REQUEST_REJECTED\r\n");
        AuditDestroyHttpContext(context, TRUE);
        return status;
    }
    context->RequestInFlight = TRUE;
    AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_REQUEST_SUBMITTED\r\n");
    if (!AuditWaitToken(context->Http, &context->RequestToken,
                        &context->RequestDone, SELECTOS_HTTP_TIMEOUT_MS)) {
        AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_REQUEST_TIMEOUT\r\n");
        if (!AuditCancelAndQuiesce(context, FALSE)) {
            return EFI_TIMEOUT; /* Keep token/event/body/context/child alive for safety. */
        }
        AuditDestroyHttpContext(context, TRUE);
        return EFI_TIMEOUT;
    }
    context->RequestInFlight = FALSE;
    AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_REQUEST_COMPLETE\r\n");
    if (EFI_ERROR(context->RequestToken.Status)) {
        status = context->RequestToken.Status;
        AuditDestroyHttpContext(context, TRUE);
        return status;
    }

    context->ResponseBodyCapacity = 2048;
    status = uefi_call_wrapper(BS->AllocatePool, 3, EfiBootServicesData,
                               context->ResponseBodyCapacity,
                               &context->ResponseBody);
    if (EFI_ERROR(status) || context->ResponseBody == NULL) {
        AuditDestroyHttpContext(context, TRUE);
        return EFI_OUT_OF_RESOURCES;
    }
    SetMem(context->ResponseBody, context->ResponseBodyCapacity, 0);
    context->ResponseData.StatusCode = 0;
    context->ResponseMessage.Data.Response = &context->ResponseData;
    context->ResponseMessage.Body = context->ResponseBody;
    context->ResponseMessage.BodyLength = context->ResponseBodyCapacity;
    context->ResponseToken.Event = context->ResponseEvent;
    context->ResponseToken.Status = EFI_NOT_READY;
    context->ResponseToken.Message = &context->ResponseMessage;
    status = uefi_call_wrapper(context->Http->Response, 2,
                               context->Http, &context->ResponseToken);
    if (EFI_ERROR(status)) {
        AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_RESPONSE_REJECTED\r\n");
        AuditDestroyHttpContext(context, TRUE);
        return status;
    }
    context->ResponseInFlight = TRUE;
    AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_RESPONSE_SUBMITTED\r\n");
    if (!AuditWaitToken(context->Http, &context->ResponseToken,
                        &context->ResponseDone, SELECTOS_HTTP_TIMEOUT_MS)) {
        AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_RESPONSE_TIMEOUT\r\n");
        if (!AuditCancelAndQuiesce(context, TRUE)) {
            return EFI_TIMEOUT; /* Retain the child and all token storage until quiescent. */
        }
        AuditDestroyHttpContext(context, TRUE);
        return EFI_TIMEOUT;
    }
    context->ResponseInFlight = FALSE;
    AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_RESPONSE_COMPLETE\r\n");
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
    Print(L"SELECTOS_AUDIT_HTTP_RESPONSE_STATUS token=%r http=%u bytes=%u\r\n",
          context->ResponseToken.Status, context->ResponseData.StatusCode,
          context->ResponseMessage.BodyLength);
#endif
    if (EFI_ERROR(context->ResponseToken.Status)) {
        status = context->ResponseToken.Status;
    } else if (context->ResponseData.StatusCode < SELECTOS_HTTP_STATUS_200_OK ||
               context->ResponseData.StatusCode > SELECTOS_HTTP_STATUS_206_PARTIAL_CONTENT) {
        status = EFI_PROTOCOL_ERROR;
    } else {
        status = EFI_SUCCESS;
    }
    AuditDestroyHttpContext(context, TRUE);
    return status;
}

EFI_STATUS SelectOSNativeAudit(EFI_HANDLE imageHandle,
                               const CHAR16 *selectedLabel,
                               const CHAR16 *selectedPath) {
    CHAR8 configText[SELECTOS_AUDIT_CONFIG_MAX];
    CHAR8 *payload = NULL;
    UINTN configLength = 0, payloadLength = 0;
    SELECTOS_AUDIT_CONFIG config;
    EFI_TIME time;
    EFI_STATUS status;
    status = AuditReadConfig(imageHandle, configText, &configLength);
    if (EFI_ERROR(status)) {
        AuditDiagnostic(L"SELECTOS_AUDIT_CONFIG_READ_FAILED\r\n");
        return status;
    }
    AuditDiagnostic(L"SELECTOS_AUDIT_CONFIG_READ_OK\r\n");
    if (!SelectOSAuditParseConfig(configText, configLength, &config)) {
        AuditDiagnostic(L"SELECTOS_AUDIT_CONFIG_PARSE_FAILED\r\n");
        return EFI_INVALID_PARAMETER;
    }
    AuditDiagnostic(L"SELECTOS_AUDIT_CONFIG_PARSE_OK\r\n");
    if (ST == NULL || ST->RuntimeServices == NULL ||
        ST->RuntimeServices->GetTime == NULL) {
        AuditDiagnostic(L"SELECTOS_AUDIT_GETTIME_UNAVAILABLE\r\n");
        return EFI_UNSUPPORTED;
    }
    status = uefi_call_wrapper(ST->RuntimeServices->GetTime, 2, &time, NULL);
    if (EFI_ERROR(status)) {
        AuditDiagnostic(L"SELECTOS_AUDIT_GETTIME_FAILED\r\n");
        return status;
    }
    if (!AuditValidTime(&time)) {
        AuditDiagnostic(L"SELECTOS_AUDIT_TIME_INVALID\r\n");
        return EFI_INVALID_PARAMETER;
    }
    AuditDiagnostic(L"SELECTOS_AUDIT_TIME_OK\r\n");
    status = uefi_call_wrapper(BS->AllocatePool, 3, EfiBootServicesData,
                               SELECTOS_AUDIT_BODY_MAX, (VOID **)&payload);
    if (EFI_ERROR(status) || payload == NULL) return EFI_OUT_OF_RESOURCES;
    if (!AuditBuildPayload(&config, &time, selectedLabel, selectedPath,
                           payload, SELECTOS_AUDIT_BODY_MAX, &payloadLength)) {
        AuditDiagnostic(L"SELECTOS_AUDIT_PAYLOAD_FAILED\r\n");
        uefi_call_wrapper(BS->FreePool, 1, payload);
        return EFI_INVALID_PARAMETER;
    }
    AuditDiagnostic(L"SELECTOS_AUDIT_PAYLOAD_OK\r\n");
    status = AuditHttpPost(&config, payload, payloadLength);
    uefi_call_wrapper(BS->FreePool, 1, payload);
    if (EFI_ERROR(status))
        AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_FAILED\r\n");
    else
        AuditDiagnostic(L"SELECTOS_AUDIT_HTTP_OK\r\n");
    return status;
}

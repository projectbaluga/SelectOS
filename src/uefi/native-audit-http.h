#ifndef SELECTOS_UEFI_HTTP_H
#define SELECTOS_UEFI_HTTP_H

/* UEFI 2.x HTTP Service Binding and HTTP protocol ABI (UEFI 2.11 §29). */
#define EFI_HTTP_SERVICE_BINDING_PROTOCOL_GUID \
    {0xbdc8e6af,0xd9bc,0x4379,{0xa7,0x2a,0xe0,0xc4,0xe7,0x5d,0xae,0x1c}}
#define EFI_HTTP_PROTOCOL_GUID \
    {0x7a59b29b,0x910b,0x4171,{0x82,0x42,0xa8,0x5a,0x0d,0xf2,0x5b,0x5b}}
#ifndef EFI_SIMPLE_NETWORK_PROTOCOL_GUID
#define EFI_SIMPLE_NETWORK_PROTOCOL_GUID \
    {0xa19832b9,0xac25,0x11d3,{0x9a,0x2d,0x00,0x90,0x27,0x3f,0xc1,0x4d}}
#endif

typedef struct _SELECTOS_SERVICE_BINDING SELECTOS_SERVICE_BINDING;
typedef EFI_STATUS (EFIAPI *SELECTOS_CREATE_CHILD)(
    SELECTOS_SERVICE_BINDING *, EFI_HANDLE *);
typedef EFI_STATUS (EFIAPI *SELECTOS_DESTROY_CHILD)(
    SELECTOS_SERVICE_BINDING *, EFI_HANDLE);

struct _SELECTOS_SERVICE_BINDING {
    SELECTOS_CREATE_CHILD CreateChild;
    SELECTOS_DESTROY_CHILD DestroyChild;
};

typedef enum {
    SelectHttp10 = 0,
    SelectHttp11 = 1,
    SelectHttpUnsupported = 2
} SELECTOS_HTTP_VERSION;

typedef enum {
    SelectHttpGet = 0,
    SelectHttpPost = 1,
    SelectHttpPatch = 2,
    SelectHttpOptions = 3,
    SelectHttpConnect = 4,
    SelectHttpHead = 5,
    SelectHttpPut = 6,
    SelectHttpDelete = 7,
    SelectHttpTrace = 8,
    SelectHttpMax = 9
} SELECTOS_HTTP_METHOD;

typedef struct {
    UINT8 Addr[4];
} SELECTOS_IPV4_ADDRESS;

typedef struct {
    BOOLEAN UseDefaultAddress;
    SELECTOS_IPV4_ADDRESS LocalAddress;
    SELECTOS_IPV4_ADDRESS LocalSubnet;
    UINT16 LocalPort;
} SELECTOS_HTTP_IPV4_ACCESS_POINT;

typedef struct {
    SELECTOS_HTTP_VERSION HttpVersion;
    UINT32 TimeOutMillisec;
    BOOLEAN LocalAddressIsIPv6;
    union {
        SELECTOS_HTTP_IPV4_ACCESS_POINT *IPv4Node;
        VOID *IPv6Node;
    } AccessPoint;
} SELECTOS_HTTP_CONFIG_DATA;

typedef struct {
    SELECTOS_HTTP_METHOD Method;
    CHAR16 *Url;
} SELECTOS_HTTP_REQUEST_DATA;

/* EFI_HTTP_STATUS_CODE is an enum, not the raw numeric HTTP status.
 * The UEFI-defined 200..206 success values occupy enum values 3..9.
 */
#define SELECTOS_HTTP_STATUS_200_OK 3U
#define SELECTOS_HTTP_STATUS_206_PARTIAL_CONTENT 9U

typedef struct {
    UINT32 StatusCode;
} SELECTOS_HTTP_RESPONSE_DATA;

typedef struct {
    CHAR8 *FieldName;
    CHAR8 *FieldValue;
} SELECTOS_HTTP_HEADER;

typedef struct {
    union {
        SELECTOS_HTTP_REQUEST_DATA *Request;
        SELECTOS_HTTP_RESPONSE_DATA *Response;
    } Data;
    UINTN HeaderCount;
    SELECTOS_HTTP_HEADER *Headers;
    UINTN BodyLength;
    VOID *Body;
} SELECTOS_HTTP_MESSAGE;

typedef struct {
    EFI_EVENT Event;
    EFI_STATUS Status;
    SELECTOS_HTTP_MESSAGE *Message;
} SELECTOS_HTTP_TOKEN;

typedef struct _SELECTOS_HTTP_PROTOCOL SELECTOS_HTTP_PROTOCOL;
typedef EFI_STATUS (EFIAPI *SELECTOS_HTTP_GET_MODE_DATA)(
    SELECTOS_HTTP_PROTOCOL *, SELECTOS_HTTP_CONFIG_DATA *);
typedef EFI_STATUS (EFIAPI *SELECTOS_HTTP_CONFIGURE)(
    SELECTOS_HTTP_PROTOCOL *, SELECTOS_HTTP_CONFIG_DATA *);
typedef EFI_STATUS (EFIAPI *SELECTOS_HTTP_REQUEST)(
    SELECTOS_HTTP_PROTOCOL *, SELECTOS_HTTP_TOKEN *);
typedef EFI_STATUS (EFIAPI *SELECTOS_HTTP_CANCEL)(
    SELECTOS_HTTP_PROTOCOL *, SELECTOS_HTTP_TOKEN *);
typedef EFI_STATUS (EFIAPI *SELECTOS_HTTP_RESPONSE)(
    SELECTOS_HTTP_PROTOCOL *, SELECTOS_HTTP_TOKEN *);
typedef EFI_STATUS (EFIAPI *SELECTOS_HTTP_POLL)(SELECTOS_HTTP_PROTOCOL *);

struct _SELECTOS_HTTP_PROTOCOL {
    SELECTOS_HTTP_GET_MODE_DATA GetModeData;
    SELECTOS_HTTP_CONFIGURE Configure;
    SELECTOS_HTTP_REQUEST Request;
    SELECTOS_HTTP_CANCEL Cancel;
    SELECTOS_HTTP_RESPONSE Response;
    SELECTOS_HTTP_POLL Poll;
};

#endif

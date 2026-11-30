#include <efi.h>
#include <efilib.h>
#include <efiprot.h>
#include "native-audit.h"
#include <stdarg.h>
#ifdef SELECTOS_BRANDING_ASSETS
#include "selectos-brand-assets.h"
#endif
#define MAX_BOOT_ENTRIES 64
#define SELECTOS_CONFIG_MAX 16384
#define SELECTOS_MAX_RULES 24
#define SELECTOS_MAX_HIDE 24
#define SELECTOS_TEXT_ACCENT EFI_LIGHTBLUE
#define SELECTOS_TEXT_SELECTED EFI_BLUE
#define SELECTOS_TEXT_BACKGROUND EFI_BLUE
#define SELECTOS_GOP_NAVY_RED 0x0b
#define SELECTOS_GOP_NAVY_GREEN 0x14
#define SELECTOS_GOP_NAVY_BLUE 0x30
#define SELECTOS_GOP_SELECT_RED 0x2f
#define SELECTOS_GOP_SELECT_GREEN 0x5f
#define SELECTOS_GOP_SELECT_BLUE 0xe0
#define EFI_SIMPLE_FS_GUID { 0x964e5b22, 0x6459, 0x11d2, { 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b } }
static EFI_GUID SimpleFsGuid = EFI_SIMPLE_FS_GUID;
typedef struct { EFI_HANDLE Device; CHAR16 Path[128]; CHAR16 Label[64]; CHAR16 Subtitle[96]; INTN Order; } BOOT_ENTRY;
static BOOT_ENTRY Entries[MAX_BOOT_ENTRIES];
static UINTN EntryCount;
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
static VOID WriteTestDiagnostics(VOID) {
    EFI_HANDLE *Handles = NULL;
    UINTN HandleCount = 0, i;
    EFI_STATUS Status;
    CHAR8 Buffer[128];
    UINTN Length = 0;
    const CHAR8 Prefix[] = "SELECTOS_MANAGER_STARTED\n";
    const CHAR8 Scan[] = "SCAN_HANDLES=";
    const CHAR8 EntriesText[] = "\nENTRIES=";
    Status = uefi_call_wrapper(BS->LocateHandleBuffer, 5, ByProtocol, &SimpleFsGuid,
                               NULL, &HandleCount, &Handles);
    for (i = 0; i + 1 < sizeof(Prefix); ++i) Buffer[Length++] = Prefix[i];
    for (i = 0; i + 1 < sizeof(Scan); ++i) Buffer[Length++] = Scan[i];
    {
        CHAR8 Digits[24]; UINTN Count = 0, Value = HandleCount, j;
        do { Digits[Count++] = (CHAR8)('0' + (Value % 10)); Value /= 10; } while (Value && Count < sizeof(Digits));
        for (j = Count; j > 0; --j) Buffer[Length++] = Digits[j - 1];
    }
    for (i = 0; i + 1 < sizeof(EntriesText); ++i) Buffer[Length++] = EntriesText[i];
    {
        CHAR8 Digits[24]; UINTN Count = 0, Value = EntryCount, j;
        do { Digits[Count++] = (CHAR8)('0' + (Value % 10)); Value /= 10; } while (Value && Count < sizeof(Digits));
        for (j = Count; j > 0; --j) Buffer[Length++] = Digits[j - 1];
    }
    Buffer[Length++] = '\n';
    if (!EFI_ERROR(Status) && Handles != NULL) {
        for (i = 0; i < HandleCount; ++i) {
            EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
            EFI_FILE_HANDLE Root = NULL, File = NULL;
            UINTN WriteLength = Length;
            Status = uefi_call_wrapper(BS->HandleProtocol, 3, Handles[i], &SimpleFsGuid,
                                       (VOID **)&Fs);
            if (EFI_ERROR(Status) || Fs == NULL) continue;
            Status = uefi_call_wrapper(Fs->OpenVolume, 2, Fs, &Root);
            if (EFI_ERROR(Status) || Root == NULL) continue;
            Status = uefi_call_wrapper(Root->Open, 5, Root, &File, L"\\selectos-debug.log",
                                       EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0);
            /* Retry with a volume-relative name for firmware implementations
             * whose root handles reject a leading backslash.
             */
            if (EFI_ERROR(Status)) {
                File = NULL;
                Status = uefi_call_wrapper(Root->Open, 5, Root, &File, L"selectos-debug.log",
                                           EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0);
            }
            if (!EFI_ERROR(Status) && File != NULL) {
                uefi_call_wrapper(File->SetPosition, 2, File, 0);
                uefi_call_wrapper(File->Write, 3, File, &WriteLength, Buffer);
                uefi_call_wrapper(File->Flush, 1, File);
                uefi_call_wrapper(File->Close, 1, File);
            }
            uefi_call_wrapper(Root->Close, 1, Root);
        }
        uefi_call_wrapper(BS->FreePool, 1, Handles);
    }
}
#endif
static UINTN ConsoleWriteString(const CHAR16 *Text) {
    UINTN Count = 0;
    if (Text == NULL || ST == NULL || ST->ConOut == NULL) return 0;
    while (Text[Count] != 0) ++Count;
    uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, (CHAR16 *)Text);
    return Count;
}
static VOID AppendChar(CHAR16 *Buffer, UINTN *Length, UINTN Capacity, CHAR16 Value) {
    if (*Length + 1 < Capacity) Buffer[(*Length)++] = Value;
}
static VOID AppendString(CHAR16 *Buffer, UINTN *Length, UINTN Capacity, const CHAR16 *Value) {
    UINTN i;
    if (Value == NULL) return;
    for (i = 0; Value[i] != 0 && *Length + 1 < Capacity; ++i)
        Buffer[(*Length)++] = Value[i];
}
static VOID AppendNumber(CHAR16 *Buffer, UINTN *Length, UINTN Capacity, UINTN Value) {
    CHAR16 Digits[24];
    UINTN Count = 0, i;
    do { Digits[Count++] = (CHAR16)(L'0' + (Value % 10)); Value /= 10; }
    while (Value != 0 && Count < sizeof(Digits) / sizeof(Digits[0]));
    for (i = Count; i > 0; --i) AppendChar(Buffer, Length, Capacity, Digits[i - 1]);
}
static VOID AppendHex(CHAR16 *Buffer, UINTN *Length, UINTN Capacity, UINTN Value) {
    static const CHAR16 Hex[] = L"0123456789ABCDEF";
    CHAR16 Digits[2 * sizeof(UINTN)];
    UINTN Count = 0, i;
    AppendString(Buffer, Length, Capacity, L"0x");
    do { Digits[Count++] = Hex[Value & 0x0f]; Value >>= 4; }
    while (Value != 0 && Count < sizeof(Digits) / sizeof(Digits[0]));
    for (i = Count; i > 0; --i) AppendChar(Buffer, Length, Capacity, Digits[i - 1]);
}
static UINTN ConsoleWriteHex(UINTN Value) {
    CHAR16 Buffer[2 * sizeof(UINTN) + 3];
    UINTN Length = 0;
    AppendHex(Buffer, &Length, sizeof(Buffer) / sizeof(Buffer[0]), Value);
    Buffer[Length] = 0;
    return ConsoleWriteString(Buffer);
}
/* Format into one UTF-16 buffer and call OutputString once. Some firmware
 * console implementations do not reliably handle a stream of one-character
 * OutputString calls, especially when output is redirected to a serial log.
 */
static UINTN LocalPrint(const CHAR16 *Format, ...) {
    CHAR16 Buffer[1024];
    UINTN Length = 0, i;
    va_list Args;
    va_start(Args, Format);
    for (i = 0; Format != NULL && Format[i] != 0 && Length + 1 < sizeof(Buffer) / sizeof(Buffer[0]); ++i) {
        if (Format[i] != L'%') {
            AppendChar(Buffer, &Length, sizeof(Buffer) / sizeof(Buffer[0]), Format[i]);
            continue;
        }
        ++i;
        if (Format[i] == 0) break;
        switch (Format[i]) {
            case L's':
                AppendString(Buffer, &Length, sizeof(Buffer) / sizeof(Buffer[0]), va_arg(Args, const CHAR16 *));
                break;
            case L'u':
                AppendNumber(Buffer, &Length, sizeof(Buffer) / sizeof(Buffer[0]), va_arg(Args, UINTN));
                break;
            case L'c':
                AppendChar(Buffer, &Length, sizeof(Buffer) / sizeof(Buffer[0]), (CHAR16)va_arg(Args, int));
                break;
            case L'r':
                AppendHex(Buffer, &Length, sizeof(Buffer) / sizeof(Buffer[0]), (UINTN)va_arg(Args, EFI_STATUS));
                break;
            case L'%':
                AppendChar(Buffer, &Length, sizeof(Buffer) / sizeof(Buffer[0]), L'%');
                break;
            default:
                AppendChar(Buffer, &Length, sizeof(Buffer) / sizeof(Buffer[0]), L'%');
                AppendChar(Buffer, &Length, sizeof(Buffer) / sizeof(Buffer[0]), Format[i]);
                break;
        }
    }
    va_end(Args);
    Buffer[Length] = 0;
    return ConsoleWriteString(Buffer);
}
#define KNOWN_LOADER_COUNT 10

static BOOLEAN CopyAsciiToChar16(const char *Source, CHAR16 *Destination, UINTN Capacity) {
    UINTN i = 0;
    if (Source == NULL || Destination == NULL || Capacity == 0) return FALSE;
    while (Source[i] != 0 && i + 1 < Capacity) {
        Destination[i] = (CHAR16)(UINT8)Source[i];
        ++i;
    }
    if (Source[i] != 0) return FALSE;
    Destination[i] = 0;
    return TRUE;
}
static UINTN LoaderPrefixCount(UINTN LoaderIndex) {
    if (LoaderIndex >= KNOWN_LOADER_COUNT) return 0;
    return LoaderIndex == 0 ? 4 : 3;
}
static BOOLEAN BuildLoaderPrefix(UINTN LoaderIndex, UINTN PrefixIndex, CHAR16 *Buffer, UINTN Capacity) {
    if (LoaderIndex >= KNOWN_LOADER_COUNT || PrefixIndex >= LoaderPrefixCount(LoaderIndex)) return FALSE;
    switch (LoaderIndex) {
        case 0:
            switch (PrefixIndex) {
                case 0: return CopyAsciiToChar16("\\EFI", Buffer, Capacity);
                case 1: return CopyAsciiToChar16("\\EFI\\Microsoft", Buffer, Capacity);
                case 2: return CopyAsciiToChar16("\\EFI\\Microsoft\\Boot", Buffer, Capacity);
                case 3: return CopyAsciiToChar16("\\EFI\\Microsoft\\Boot\\bootmgfw.efi", Buffer, Capacity);
            }
            break;
        case 1:
            switch (PrefixIndex) {
                case 0: return CopyAsciiToChar16("\\EFI", Buffer, Capacity);
                case 1: return CopyAsciiToChar16("\\EFI\\ubuntu", Buffer, Capacity);
                case 2: return CopyAsciiToChar16("\\EFI\\ubuntu\\shimx64.efi", Buffer, Capacity);
            }
            break;
        case 2:
            switch (PrefixIndex) {
                case 0: return CopyAsciiToChar16("\\EFI", Buffer, Capacity);
                case 1: return CopyAsciiToChar16("\\EFI\\ubuntu", Buffer, Capacity);
                case 2: return CopyAsciiToChar16("\\EFI\\ubuntu\\grubx64.efi", Buffer, Capacity);
            }
            break;
        case 3:
            switch (PrefixIndex) {
                case 0: return CopyAsciiToChar16("\\EFI", Buffer, Capacity);
                case 1: return CopyAsciiToChar16("\\EFI\\debian", Buffer, Capacity);
                case 2: return CopyAsciiToChar16("\\EFI\\debian\\shimx64.efi", Buffer, Capacity);
            }
            break;
        case 4:
            switch (PrefixIndex) {
                case 0: return CopyAsciiToChar16("\\EFI", Buffer, Capacity);
                case 1: return CopyAsciiToChar16("\\EFI\\debian", Buffer, Capacity);
                case 2: return CopyAsciiToChar16("\\EFI\\debian\\grubx64.efi", Buffer, Capacity);
            }
            break;
        case 5:
            switch (PrefixIndex) {
                case 0: return CopyAsciiToChar16("\\EFI", Buffer, Capacity);
                case 1: return CopyAsciiToChar16("\\EFI\\fedora", Buffer, Capacity);
                case 2: return CopyAsciiToChar16("\\EFI\\fedora\\shimx64.efi", Buffer, Capacity);
            }
            break;
        case 6:
            switch (PrefixIndex) {
                case 0: return CopyAsciiToChar16("\\EFI", Buffer, Capacity);
                case 1: return CopyAsciiToChar16("\\EFI\\fedora", Buffer, Capacity);
                case 2: return CopyAsciiToChar16("\\EFI\\fedora\\grubx64.efi", Buffer, Capacity);
            }
            break;
        case 7:
            switch (PrefixIndex) {
                case 0: return CopyAsciiToChar16("\\EFI", Buffer, Capacity);
                case 1: return CopyAsciiToChar16("\\EFI\\opensuse", Buffer, Capacity);
                case 2: return CopyAsciiToChar16("\\EFI\\opensuse\\shim.efi", Buffer, Capacity);
            }
            break;
        case 8:
            switch (PrefixIndex) {
                case 0: return CopyAsciiToChar16("\\EFI", Buffer, Capacity);
                case 1: return CopyAsciiToChar16("\\EFI\\systemd", Buffer, Capacity);
                case 2: return CopyAsciiToChar16("\\EFI\\systemd\\systemd-bootx64.efi", Buffer, Capacity);
            }
            break;
        case 9:
            switch (PrefixIndex) {
                case 0: return CopyAsciiToChar16("\\EFI", Buffer, Capacity);
                case 1: return CopyAsciiToChar16("\\EFI\\refind", Buffer, Capacity);
                case 2: return CopyAsciiToChar16("\\EFI\\refind\\refind_x64.efi", Buffer, Capacity);
            }
            break;
    }
    return FALSE;
}
static BOOLEAN BuildLoaderPath(UINTN LoaderIndex, CHAR16 *Buffer, UINTN Capacity) {
    UINTN Count = LoaderPrefixCount(LoaderIndex);
    return Count != 0 && BuildLoaderPrefix(LoaderIndex, Count - 1, Buffer, Capacity);
}
static BOOLEAN BuildLoaderLabel(UINTN LoaderIndex, CHAR16 *Buffer, UINTN Capacity) {
    switch (LoaderIndex) {
        case 0: return CopyAsciiToChar16("Windows Boot Manager", Buffer, Capacity);
        case 1: return CopyAsciiToChar16("Ubuntu (shim)", Buffer, Capacity);
        case 2: return CopyAsciiToChar16("Ubuntu (GRUB)", Buffer, Capacity);
        case 3: return CopyAsciiToChar16("Debian (shim)", Buffer, Capacity);
        case 4: return CopyAsciiToChar16("Debian (GRUB)", Buffer, Capacity);
        case 5: return CopyAsciiToChar16("Fedora (shim)", Buffer, Capacity);
        case 6: return CopyAsciiToChar16("Fedora (GRUB)", Buffer, Capacity);
        case 7: return CopyAsciiToChar16("openSUSE (shim)", Buffer, Capacity);
        case 8: return CopyAsciiToChar16("systemd-boot", Buffer, Capacity);
        case 9: return CopyAsciiToChar16("rEFInd", Buffer, Capacity);
        default: return FALSE;
    }
}
static VOID PauseForKey(VOID) {
    EFI_INPUT_KEY key;
    while (uefi_call_wrapper(ST->ConIn->ReadKeyStroke, 2, ST->ConIn, &key) == EFI_NOT_READY)
        uefi_call_wrapper(BS->Stall, 1, 100000);
}
static EFI_FILE_HANDLE OpenPathFromRoot(EFI_FILE_HANDLE Root, UINTN LoaderIndex) {
    EFI_FILE_HANDLE Current = Root;
    BOOLEAN OwnsCurrent = FALSE;
    CHAR16 Path[128];
    UINTN Length = 0, Start = 0, ComponentIndex = 0;
    EFI_STATUS Status;

    if (Root == NULL || !BuildLoaderPath(LoaderIndex, Path,
                                         sizeof(Path) / sizeof(Path[0]))) {
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
        if (LoaderIndex == 2) {
            CHAR16 Marker[] = L"SELECTOS_PATH_BUILD_FAILED\r\n";
            uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
        }
#endif
        return NULL;
    }

    /* Open one path component relative to the directory opened so far.
     * Root belongs to the caller and is never closed here. Every child handle
     * is closed exactly once, after its successor has been opened or on error.
     */
    while (Path[Length] != 0) {
        ++Length;
        if (Length >= sizeof(Path) / sizeof(Path[0])) return NULL;
    }
    while (Start < Length) {
        EFI_FILE_HANDLE Next = NULL;
        UINTN End = Start;
        CHAR16 Saved;

        while (End < Length && Path[End] != L'\\') ++End;
        if (End == Start) {
            ++Start; /* Ignore the leading/root separator. */
            continue;
        }
        Saved = Path[End];
        Path[End] = 0;
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
        if (LoaderIndex == 2) {
            if (ComponentIndex == 0) { CHAR16 M[] = L"SELECTOS_OPEN_COMPONENT_EFI\r\n"; uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, M); }
            else if (ComponentIndex == 1) { CHAR16 M[] = L"SELECTOS_OPEN_COMPONENT_UBUNTU\r\n"; uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, M); }
            else if (ComponentIndex == 2) { CHAR16 M[] = L"SELECTOS_OPEN_COMPONENT_GRUB\r\n"; uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, M); }
        }
#endif
        Status = uefi_call_wrapper(Current->Open, 5, Current, &Next,
                                   &Path[Start], (UINT64)EFI_FILE_MODE_READ,
                                   (UINT64)0);
        Path[End] = Saved;
        if (EFI_ERROR(Status) || Next == NULL) {
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
            if (LoaderIndex == 2) {
                CHAR16 Marker[] = L"SELECTOS_OPEN_COMPONENT_FAILED\r\n";
                uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
                LocalPrint(L"UEFI component open status: %r\r\n", Status);
            }
#endif
            if (Next != NULL) uefi_call_wrapper(Next->Close, 1, Next);
            if (OwnsCurrent) uefi_call_wrapper(Current->Close, 1, Current);
            return NULL;
        }
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
        if (LoaderIndex == 2) {
            CHAR16 Marker[] = L"SELECTOS_OPEN_COMPONENT_OK\r\n";
            uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
        }
#endif
        if (OwnsCurrent) uefi_call_wrapper(Current->Close, 1, Current);
        Current = Next;
        OwnsCurrent = TRUE;
        ++ComponentIndex;
        Start = End + 1;
    }
    return OwnsCurrent ? Current : NULL;
}
static BOOLEAN FileExists(EFI_FILE_HANDLE Root, UINTN LoaderIndex) {
    EFI_FILE_HANDLE File = OpenPathFromRoot(Root, LoaderIndex);
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
    if (LoaderIndex == 2) {
        CHAR16 Marker[] = L"SELECTOS_TEST_CHILD_PATH_OPENED\r\n";
        CHAR16 Missing[] = L"SELECTOS_TEST_CHILD_PATH_NOT_FOUND\r\n";
        if (File != NULL) uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
        else uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Missing);
    }
#endif
    if (File == NULL) return FALSE;
    uefi_call_wrapper(File->Close, 1, File);
    return TRUE;
}
static VOID ScanVolume(EFI_HANDLE Device) {
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
    EFI_FILE_HANDLE Root = NULL;
    EFI_STATUS Status;
    UINTN j;
    if (Device == NULL || EntryCount >= MAX_BOOT_ENTRIES) return;
    Status = uefi_call_wrapper(BS->HandleProtocol, 3, Device, &SimpleFsGuid, (VOID **)&Fs);
    if (EFI_ERROR(Status) || Fs == NULL) {
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
        CHAR16 Marker[] = L"SELECTOS_SCAN_HANDLE_PROTOCOL_FAILED\r\n";
        uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
#endif
        return;
    }
    Status = uefi_call_wrapper(Fs->OpenVolume, 2, Fs, &Root);
    if (EFI_ERROR(Status) || Root == NULL) {
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
        CHAR16 Marker[] = L"SELECTOS_SCAN_OPEN_VOLUME_FAILED\r\n";
        uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
#endif
        return;
    }
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
    {
        CHAR16 Marker[] = L"SELECTOS_SCAN_VOLUME_OPENED\r\n";
        uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
    }
#endif
    for (j = 0; j < KNOWN_LOADER_COUNT; ++j) {
        if (EntryCount >= MAX_BOOT_ENTRIES) break;
        if (FileExists(Root, j)) {
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
            CHAR16 Marker[] = L"SELECTOS_SCAN_ALLOWLISTED_LOADER_FOUND\r\n";
            uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
#endif
            Entries[EntryCount].Device = Device;
            if (!BuildLoaderPath(j, Entries[EntryCount].Path, sizeof(Entries[EntryCount].Path) / sizeof(Entries[EntryCount].Path[0])) ||
                !BuildLoaderLabel(j, Entries[EntryCount].Label, sizeof(Entries[EntryCount].Label) / sizeof(Entries[EntryCount].Label[0]))) continue;
            ++EntryCount;
        }
    }
    uefi_call_wrapper(Root->Close, 1, Root);
}
static VOID ScanFilesystems(EFI_HANDLE ImageHandle) {
    EFI_HANDLE *Handles = NULL;
    EFI_LOADED_IMAGE *LoadedImage = NULL;
    UINTN HandleCount = 0, i;
    EFI_STATUS Status;
    EntryCount = 0;

    /* Prefer the volume from which this manager was loaded. This is the most
     * relevant filesystem for a chainloaded application and avoids depending
     * solely on global filesystem enumeration order.
     */
    Status = uefi_call_wrapper(BS->HandleProtocol, 3, ImageHandle,
                               &LoadedImageProtocol, (VOID **)&LoadedImage);
    if (!EFI_ERROR(Status) && LoadedImage != NULL && LoadedImage->DeviceHandle != NULL) {
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
        CHAR16 Marker[] = L"SELECTOS_SCAN_LOADED_IMAGE_VOLUME\r\n";
        uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
#endif
        ScanVolume(LoadedImage->DeviceHandle);
    } else {
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
        CHAR16 Marker[] = L"SELECTOS_SCAN_NO_LOADED_IMAGE_VOLUME\r\n";
        uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
#endif
    }

    Status = uefi_call_wrapper(BS->LocateHandleBuffer, 5, ByProtocol, &SimpleFsGuid, NULL, &HandleCount, &Handles);
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
    if (EFI_ERROR(Status)) {
        CHAR16 Marker[] = L"SELECTOS_SCAN_LOCATE_FAILED\r\n";
        uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
    } else if (HandleCount == 0 || Handles == NULL) {
        CHAR16 Marker[] = L"SELECTOS_SCAN_NO_FS_HANDLES\r\n";
        uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
    } else {
        CHAR16 Marker[] = L"SELECTOS_SCAN_FS_HANDLES_FOUND\r\n";
        uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
    }
#endif
    if (!EFI_ERROR(Status) && Handles != NULL) {
        for (i = 0; i < HandleCount && EntryCount < MAX_BOOT_ENTRIES; ++i) {
            if (LoadedImage != NULL && Handles[i] == LoadedImage->DeviceHandle) continue;
            ScanVolume(Handles[i]);
        }
    }
    if (Handles != NULL) uefi_call_wrapper(BS->FreePool, 1, Handles);
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
    if (EntryCount == 0) {
        CHAR16 Marker[] = L"SELECTOS_SCAN_ZERO_ENTRIES\r\n";
        uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
    } else {
        CHAR16 Marker[] = L"SELECTOS_SCAN_ENTRIES_FOUND\r\n";
        uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
    }
#endif
}

typedef struct { CHAR16 Match[96]; CHAR16 Name[64]; CHAR16 Subtitle[96]; INTN Order; BOOLEAN HasOrder; } MENU_RULE;
typedef struct {
    CHAR16 Name[64];
    CHAR16 Subtitle[96];
    CHAR16 Default[96];
    CHAR16 Hide[SELECTOS_MAX_HIDE][96];
    UINTN HideCount;
    MENU_RULE Rules[SELECTOS_MAX_RULES];
    UINTN RuleCount;
    BOOLEAN ShowAllEntries;
    BOOLEAN Valid;
} MENU_CONFIG;
static MENU_CONFIG MenuConfig;
static UINTN DefaultSelection = 1;

static CHAR16 MenuBrandName[64] = L"SelectOS";
static CHAR16 MenuBrandSubtitle[96] = L"Multi-boot Selector";

static BOOLEAN MenuContains(const CHAR16 *haystack, const CHAR16 *needle) {
    UINTN i, j;
    if (haystack == NULL || needle == NULL || needle[0] == 0) return FALSE;
    for (i = 0; haystack[i] != 0; ++i) {
        for (j = 0; needle[j] != 0; ++j) {
            CHAR16 a = haystack[i + j], b = needle[j];
            if (a >= L'A' && a <= L'Z') a = (CHAR16)(a + 32);
            if (b >= L'A' && b <= L'Z') b = (CHAR16)(b + 32);
            if (a != b) break;
        }
        if (needle[j] == 0) return TRUE;
    }
    return FALSE;
}
static BOOLEAN MenuEntryMatches(const BOOT_ENTRY *entry, const CHAR16 *match) {
    return entry != NULL && match != NULL &&
           (MenuContains(entry->Path, match) || MenuContains(entry->Label, match));
}
static VOID MenuCopyText(CHAR16 *dest, UINTN cap, const CHAR16 *src) {
    UINTN i = 0;
    if (dest == NULL || cap == 0) return;
    if (src != NULL) while (src[i] != 0 && i + 1 < cap) { dest[i] = src[i]; ++i; }
    dest[i] = 0;
}
typedef struct { const CHAR8 *p; const CHAR8 *end; } JSON_CURSOR;
static VOID JsonWhitespace(JSON_CURSOR *j) {
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' ||
           *j->p == '\r' || *j->p == '\n')) ++j->p;
}
static BOOLEAN JsonString(JSON_CURSOR *j, CHAR16 *out, UINTN cap) {
    UINTN used = 0;
    if (out != NULL && cap != 0) out[0] = 0;
    JsonWhitespace(j);
    if (j->p >= j->end || *j->p++ != '"') return FALSE;
    while (j->p < j->end) {
        UINT8 c = (UINT8)*j->p++;
        if (c == '"') {
            if (out != NULL && cap != 0) out[used] = 0;
            return TRUE;
        }
        if (c == '\\') {
            if (j->p >= j->end) return FALSE;
            c = (UINT8)*j->p++;
            if (c == '"' || c == '\\' || c == '/') { }
            else if (c == 'n') c = '\n';
            else if (c == 'r') c = '\r';
            else if (c == 't') c = '\t';
            else if (c == 'b' || c == 'f') c = ' ';
            else if (c == 'u') {
                UINTN k; UINT16 value = 0;
                for (k = 0; k < 4; ++k) {
                    UINT8 h;
                    if (j->p >= j->end) return FALSE;
                    h = (UINT8)*j->p++;
                    value <<= 4;
                    if (h >= '0' && h <= '9') value |= (UINT16)(h - '0');
                    else if (h >= 'a' && h <= 'f') value |= (UINT16)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') value |= (UINT16)(h - 'A' + 10);
                    else return FALSE;
                }
                if (out != NULL && cap != 0 && used + 1 < cap)
                    out[used++] = (value >= 0x20 && value <= 0x7e) ? (CHAR16)value : L'?';
                continue;
            } else return FALSE;
        }
        if (out != NULL && cap != 0 && used + 1 < cap)
            out[used++] = (c >= 0x20 && c <= 0x7e) ? (CHAR16)c : L'?';
    }
    return FALSE;
}
static BOOLEAN JsonSkipValue(JSON_CURSOR *j, UINTN depth) {
    UINTN count = 0;
    const CHAR8 *start;
    JsonWhitespace(j);
    if (depth > 12 || j->p >= j->end) return FALSE;
    if (*j->p == '"') return JsonString(j, NULL, 0);
    if (*j->p == '{') {
        ++j->p;
        JsonWhitespace(j);
        if (j->p < j->end && *j->p == '}') { ++j->p; return TRUE; }
        for (;;) {
            if (++count > 256 || !JsonString(j, NULL, 0)) return FALSE;
            JsonWhitespace(j);
            if (j->p >= j->end || *j->p++ != ':') return FALSE;
            if (!JsonSkipValue(j, depth + 1)) return FALSE;
            JsonWhitespace(j);
            if (j->p < j->end && *j->p == ',') {
                ++j->p; JsonWhitespace(j);
                if (j->p >= j->end || *j->p == '}') return FALSE;
                continue;
            }
            if (j->p < j->end && *j->p == '}') { ++j->p; return TRUE; }
            return FALSE;
        }
    }
    if (*j->p == '[') {
        ++j->p;
        JsonWhitespace(j);
        if (j->p < j->end && *j->p == ']') { ++j->p; return TRUE; }
        for (;;) {
            if (++count > 256 || !JsonSkipValue(j, depth + 1)) return FALSE;
            JsonWhitespace(j);
            if (j->p < j->end && *j->p == ',') {
                ++j->p; JsonWhitespace(j);
                if (j->p >= j->end || *j->p == ']') return FALSE;
                continue;
            }
            if (j->p < j->end && *j->p == ']') { ++j->p; return TRUE; }
            return FALSE;
        }
    }
    if (j->end - j->p >= 4 && j->p[0]=='t' && j->p[1]=='r' &&
        j->p[2]=='u' && j->p[3]=='e') { j->p += 4; return TRUE; }
    if (j->end - j->p >= 5 && j->p[0]=='f' && j->p[1]=='a' &&
        j->p[2]=='l' && j->p[3]=='s' && j->p[4]=='e') { j->p += 5; return TRUE; }
    if (j->end - j->p >= 4 && j->p[0]=='n' && j->p[1]=='u' &&
        j->p[2]=='l' && j->p[3]=='l') { j->p += 4; return TRUE; }
    start = j->p;
    if (j->p < j->end && *j->p == '-') ++j->p;
    if (j->p >= j->end) return FALSE;
    if (*j->p == '0') ++j->p;
    else if (*j->p >= '1' && *j->p <= '9') {
        do { ++j->p; } while (j->p < j->end && *j->p >= '0' && *j->p <= '9');
    } else return FALSE;
    if (j->p < j->end && *j->p == '.') {
        ++j->p;
        if (j->p >= j->end || *j->p < '0' || *j->p > '9') return FALSE;
        while (j->p < j->end && *j->p >= '0' && *j->p <= '9') ++j->p;
    }
    if (j->p < j->end && (*j->p == 'e' || *j->p == 'E')) {
        ++j->p;
        if (j->p < j->end && (*j->p == '+' || *j->p == '-')) ++j->p;
        if (j->p >= j->end || *j->p < '0' || *j->p > '9') return FALSE;
        while (j->p < j->end && *j->p >= '0' && *j->p <= '9') ++j->p;
    }
    return j->p > start;
}
static BOOLEAN JsonBoolean(JSON_CURSOR *j, BOOLEAN *value) {
    JsonWhitespace(j);
    if (j->end - j->p >= 4 && j->p[0]=='t' && j->p[1]=='r' && j->p[2]=='u' && j->p[3]=='e') {
        j->p += 4; *value = TRUE; return TRUE;
    }
    if (j->end - j->p >= 5 && j->p[0]=='f' && j->p[1]=='a' && j->p[2]=='l' && j->p[3]=='s' && j->p[4]=='e') {
        j->p += 5; *value = FALSE; return TRUE;
    }
    return FALSE;
}
static BOOLEAN JsonInteger(JSON_CURSOR *j, INTN *value) {
    BOOLEAN negative = FALSE; UINTN n = 0, digits = 0;
    JsonWhitespace(j);
    if (j->p < j->end && *j->p == '-') { negative = TRUE; ++j->p; }
    while (j->p < j->end && *j->p >= '0' && *j->p <= '9') {
        if (n > 100000) return FALSE;
        n = n * 10 + (UINTN)(*j->p++ - '0'); ++digits;
    }
    if (digits == 0) return FALSE;
    *value = negative ? -(INTN)n : (INTN)n;
    return TRUE;
}
static BOOLEAN JsonParseBrand(JSON_CURSOR *j) {
    UINTN count = 0;
    JsonWhitespace(j);
    if (j->p >= j->end || *j->p++ != '{') return FALSE;
    for (;;) {
        CHAR16 key[32], value[96];
        JsonWhitespace(j);
        if (j->p >= j->end) return FALSE;
        if (*j->p == '}') { ++j->p; return TRUE; }
        if (++count > 16 || !JsonString(j, key, 32)) return FALSE;
        JsonWhitespace(j);
        if (j->p >= j->end || *j->p++ != ':') return FALSE;
        if (!JsonString(j, value, 96)) { if (!JsonSkipValue(j, 0)) return FALSE; }
        else if (MenuContains(key, L"name")) MenuCopyText(MenuConfig.Name, 64, value);
        else if (MenuContains(key, L"subtitle")) MenuCopyText(MenuConfig.Subtitle, 96, value);
        JsonWhitespace(j);
        if (j->p < j->end && *j->p == ',') { ++j->p; JsonWhitespace(j); if (j->p >= j->end || *j->p == '}') return FALSE; continue; }
        if (j->p < j->end && *j->p == '}') { ++j->p; return TRUE; }
        return FALSE;
    }
}
static BOOLEAN JsonParseRule(JSON_CURSOR *j, MENU_RULE *rule) {
    UINTN count = 0;
    rule->Order = 10000; rule->HasOrder = FALSE;
    JsonWhitespace(j);
    if (j->p >= j->end || *j->p++ != '{') return FALSE;
    for (;;) {
        CHAR16 key[32];
        JsonWhitespace(j);
        if (j->p >= j->end) return FALSE;
        if (*j->p == '}') { ++j->p; return rule->Match[0] != 0; }
        if (++count > 16 || !JsonString(j, key, 32)) return FALSE;
        JsonWhitespace(j);
        if (j->p >= j->end || *j->p++ != ':') return FALSE;
        if (MenuContains(key,L"match")) { if (!JsonString(j,rule->Match,96)) return FALSE; }
        else if (MenuContains(key,L"name")) { if (!JsonString(j,rule->Name,64)) return FALSE; }
        else if (MenuContains(key,L"subtitle")) { if (!JsonString(j,rule->Subtitle,96)) return FALSE; }
        else if (MenuContains(key,L"order")) { if (!JsonInteger(j,&rule->Order)) return FALSE; rule->HasOrder=TRUE; }
        else if (!JsonSkipValue(j,0)) return FALSE;
        JsonWhitespace(j);
        if (j->p < j->end && *j->p == ',') { ++j->p; continue; }
        if (j->p < j->end && *j->p == '}') { ++j->p; return rule->Match[0] != 0; }
        return FALSE;
    }
}
static BOOLEAN JsonParseRules(JSON_CURSOR *j) {
    JsonWhitespace(j);
    if (j->p >= j->end || *j->p++ != '[') return FALSE;
    for (;;) {
        JsonWhitespace(j);
        if (j->p >= j->end) return FALSE;
        if (*j->p == ']') { ++j->p; return TRUE; }
        if (MenuConfig.RuleCount >= SELECTOS_MAX_RULES) return FALSE;
        if (!JsonParseRule(j, &MenuConfig.Rules[MenuConfig.RuleCount])) return FALSE;
        ++MenuConfig.RuleCount;
        JsonWhitespace(j);
        if (j->p < j->end && *j->p == ',') { ++j->p; JsonWhitespace(j); if (j->p >= j->end || *j->p == ']') return FALSE; continue; }
        if (j->p < j->end && *j->p == ']') { ++j->p; return TRUE; }
        return FALSE;
    }
}
static BOOLEAN JsonParseHide(JSON_CURSOR *j) {
    JsonWhitespace(j);
    if (j->p >= j->end || *j->p++ != '[') return FALSE;
    for (;;) {
        JsonWhitespace(j);
        if (j->p >= j->end) return FALSE;
        if (*j->p == ']') { ++j->p; return TRUE; }
        if (MenuConfig.HideCount >= SELECTOS_MAX_HIDE ||
            !JsonString(j, MenuConfig.Hide[MenuConfig.HideCount], 96)) return FALSE;
        ++MenuConfig.HideCount;
        JsonWhitespace(j);
        if (j->p < j->end && *j->p == ',') { ++j->p; JsonWhitespace(j); if (j->p >= j->end || *j->p == ']') return FALSE; continue; }
        if (j->p < j->end && *j->p == ']') { ++j->p; return TRUE; }
        return FALSE;
    }
}
static BOOLEAN JsonParseConfig(CHAR8 *data, UINTN length) {
    JSON_CURSOR j;
    UINTN count = 0;
    j.p = data; j.end = data + length;
    MenuConfig.Valid = FALSE;
    JsonWhitespace(&j);
    if (j.p >= j.end || *j.p++ != '{') return FALSE;
    for (;;) {
        CHAR16 key[40];
        JsonWhitespace(&j);
        if (j.p >= j.end) return FALSE;
        if (*j.p == '}') { ++j.p; break; }
        if (++count > 32 || !JsonString(&j,key,40)) return FALSE;
        JsonWhitespace(&j);
        if (j.p >= j.end || *j.p++ != ':') return FALSE;
        if (MenuContains(key,L"brand")) { if (!JsonParseBrand(&j)) return FALSE; }
        else if (MenuContains(key,L"os")) { if (!JsonParseRules(&j)) return FALSE; }
        else if (MenuContains(key,L"hide")) { if (!JsonParseHide(&j)) return FALSE; }
        else if (MenuContains(key,L"default")) { if (!JsonString(&j,MenuConfig.Default,96)) return FALSE; }
        else if (MenuContains(key,L"show_all_entries")) { if (!JsonBoolean(&j,&MenuConfig.ShowAllEntries)) return FALSE; }
        else if (!JsonSkipValue(&j,0)) return FALSE;
        JsonWhitespace(&j);
        if (j.p < j.end && *j.p == ',') { ++j.p; JsonWhitespace(&j); if (j.p >= j.end || *j.p == '}') return FALSE; continue; }
        if (j.p < j.end && *j.p == '}') { ++j.p; break; }
        return FALSE;
    }
    JsonWhitespace(&j);
    if (j.p != j.end) return FALSE;
    MenuConfig.Valid = TRUE;
    return TRUE;
}
static VOID LoadMenuConfig(EFI_HANDLE ImageHandle) {
    EFI_LOADED_IMAGE *Loaded = NULL;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
    EFI_FILE_HANDLE Root = NULL, File = NULL;
    EFI_STATUS Status;
    CHAR8 Buffer[SELECTOS_CONFIG_MAX];
    UINTN Bytes = sizeof(Buffer);
    Status = uefi_call_wrapper(BS->HandleProtocol,3,ImageHandle,
                               &LoadedImageProtocol,(VOID **)&Loaded);
    if (EFI_ERROR(Status) || Loaded == NULL || Loaded->DeviceHandle == NULL) return;
    Status = uefi_call_wrapper(BS->HandleProtocol,3,Loaded->DeviceHandle,
                               &SimpleFsGuid,(VOID **)&Fs);
    if (EFI_ERROR(Status) || Fs == NULL) return;
    Status = uefi_call_wrapper(Fs->OpenVolume,2,Fs,&Root);
    if (EFI_ERROR(Status) || Root == NULL) return;
    Status = uefi_call_wrapper(Root->Open,5,Root,&File,
                               L"\\EFI\\SelectOS\\select.json",
                               EFI_FILE_MODE_READ,0);
    if (EFI_ERROR(Status) || File == NULL) {
        uefi_call_wrapper(Root->Close,1,Root);
        return;
    }
    Status = uefi_call_wrapper(File->Read,3,File,&Bytes,Buffer);
    uefi_call_wrapper(File->Close,1,File);
    uefi_call_wrapper(Root->Close,1,Root);
    if (EFI_ERROR(Status) || Bytes == 0 || Bytes >= sizeof(Buffer)) return;
    if (!JsonParseConfig(Buffer,Bytes)) {
        MenuConfig.Valid = FALSE;
        MenuBrandName[0] = 0; MenuBrandSubtitle[0] = 0;
        MenuCopyText(MenuBrandName,64,L"SelectOS");
        MenuCopyText(MenuBrandSubtitle,96,L"Multi-boot Selector");
    }
}
static VOID ApplyMenuConfig(VOID) {
    UINTN i, j, out = 0;
    if (!MenuConfig.Valid) return;
    if (MenuConfig.Name[0] != 0) MenuCopyText(MenuBrandName,64,MenuConfig.Name);
    if (MenuConfig.Subtitle[0] != 0) MenuCopyText(MenuBrandSubtitle,96,MenuConfig.Subtitle);
    for (i = 0; i < EntryCount; ++i) {
        BOOLEAN hidden = FALSE, matched = FALSE;
        for (j = 0; j < MenuConfig.HideCount; ++j)
            if (MenuEntryMatches(&Entries[i],MenuConfig.Hide[j])) hidden = TRUE;
        if (hidden) continue;
        Entries[out] = Entries[i];
        Entries[out].Order = 10000 + (INTN)i;
        Entries[out].Subtitle[0] = 0;
        for (j = 0; j < MenuConfig.RuleCount; ++j) {
            MENU_RULE *rule = &MenuConfig.Rules[j];
            if (!MenuEntryMatches(&Entries[out],rule->Match)) continue;
            matched = TRUE;
            if (rule->Name[0] != 0) MenuCopyText(Entries[out].Label,64,rule->Name);
            if (rule->Subtitle[0] != 0) MenuCopyText(Entries[out].Subtitle,96,rule->Subtitle);
            if (rule->HasOrder) Entries[out].Order = rule->Order;
            break;
        }
        /* The scanner remains intentionally allowlisted. This flag controls
         * whether discovered allowlisted entries without an explicit rule are
         * also shown; hide[] always wins.
         */
        if (!matched && !MenuConfig.ShowAllEntries) continue;
        ++out;
    }
    EntryCount = out;
    for (i = 1; i < EntryCount; ++i) {
        BOOT_ENTRY item = Entries[i];
        j = i;
        while (j > 0 && Entries[j-1].Order > item.Order) {
            Entries[j] = Entries[j-1]; --j;
        }
        Entries[j] = item;
    }
    DefaultSelection = 1;
    if (MenuConfig.Default[0] != 0) {
        for (i = 0; i < EntryCount; ++i)
            if (MenuEntryMatches(&Entries[i],MenuConfig.Default)) {
                DefaultSelection = i + 1; break;
            }
    }
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
    LocalPrint(L"SELECTOS_MENU_DEFAULT_SELECTION=%u\r\n",DefaultSelection);
#endif
}


#define SELECTOS_GOP_GUID \
    { 0x9042a9de, 0x23dc, 0x4a38, { 0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a } }
static EFI_GUID SelectOSGopGuid = SELECTOS_GOP_GUID;
static EFI_GRAPHICS_OUTPUT_PROTOCOL *SelectOSGop;
static BOOLEAN SelectOSGraphicsReady;
static UINTN SelectOSMenuStartRow = 13;

static UINT32 BmpU32(const UINT8 *p) {
    return (UINT32)p[0] | ((UINT32)p[1] << 8) |
           ((UINT32)p[2] << 16) | ((UINT32)p[3] << 24);
}
static UINT16 BmpU16(const UINT8 *p) {
    return (UINT16)(p[0] | ((UINT16)p[1] << 8));
}
static EFI_STATUS GraphicsFillRect(UINTN x, UINTN y, UINTN width, UINTN height,
                                   EFI_GRAPHICS_OUTPUT_BLT_PIXEL color) {
    if (SelectOSGop == NULL || SelectOSGop->Blt == NULL) return EFI_UNSUPPORTED;
    return uefi_call_wrapper(SelectOSGop->Blt,10,SelectOSGop,&color,
                             EfiBltVideoFill,0,0,x,y,width,height,0);
}
static EFI_STATUS GraphicsDrawBmp(const UINT8 *bmp, UINTN bmpSize,
                                  UINTN destX, UINTN destY) {
    UINT32 pixelOffset, width, rawHeight, height, rowBytes, stride;
    UINT16 bits, planes;
    INT32 signedHeight;
    UINTN x, y, allocation;
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL *pixels = NULL;
    EFI_STATUS status;
    if (bmp == NULL || bmpSize < 54 || bmp[0] != 'B' || bmp[1] != 'M')
        return EFI_INVALID_PARAMETER;
    pixelOffset = BmpU32(bmp + 10);
    width = BmpU32(bmp + 18);
    signedHeight = (INT32)BmpU32(bmp + 22);
    planes = BmpU16(bmp + 26);
    bits = BmpU16(bmp + 28);
    if (BmpU32(bmp + 14) < 40 || pixelOffset < 54 ||
        signedHeight == 0 || signedHeight == (-2147483647 - 1) ||
        width == 0 || width > 512 || planes != 1 || bits != 24 ||
        BmpU32(bmp + 30) != 0 || pixelOffset >= bmpSize)
        return EFI_UNSUPPORTED;
    rawHeight = (UINT32)(signedHeight < 0 ? -signedHeight : signedHeight);
    height = rawHeight;
    if (height > 512) return EFI_UNSUPPORTED;
    rowBytes = width * 3;
    stride = (rowBytes + 3) & ~3U;
    if ((UINTN)pixelOffset + (UINTN)stride * height > bmpSize ||
        width > (UINTN)-1 / height / sizeof(*pixels))
        return EFI_BAD_BUFFER_SIZE;
    allocation = (UINTN)width * height * sizeof(*pixels);
    status = uefi_call_wrapper(BS->AllocatePool,3,EfiBootServicesData,
                               allocation,(VOID **)&pixels);
    if (EFI_ERROR(status) || pixels == NULL) return EFI_OUT_OF_RESOURCES;
    for (y = 0; y < height; ++y) {
        UINTN sourceY = signedHeight > 0 ? (height - 1 - y) : y;
        const UINT8 *row = bmp + pixelOffset + sourceY * stride;
        for (x = 0; x < width; ++x) {
            EFI_GRAPHICS_OUTPUT_BLT_PIXEL *p = &pixels[y * width + x];
            p->Blue = row[x * 3]; p->Green = row[x * 3 + 1];
            p->Red = row[x * 3 + 2]; p->Reserved = 0;
        }
    }
    status = uefi_call_wrapper(SelectOSGop->Blt,10,SelectOSGop,pixels,
                               EfiBltBufferToVideo,0,0,destX,destY,
                               width,height,width * sizeof(*pixels));
    uefi_call_wrapper(BS->FreePool,1,pixels);
    return status;
}
static BOOLEAN GraphicsPrepare(VOID) {
    EFI_STATUS status;
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL navy;
    UINTN width, height, markSize, x, y;
    SelectOSGraphicsReady = FALSE;
    SelectOSGop = NULL;
    status = uefi_call_wrapper(BS->LocateProtocol,3,&SelectOSGopGuid,
                               NULL,(VOID **)&SelectOSGop);
    if (EFI_ERROR(status) || SelectOSGop == NULL ||
        SelectOSGop->Mode == NULL || SelectOSGop->Mode->Info == NULL ||
        SelectOSGop->Blt == NULL) return FALSE;
    width = SelectOSGop->Mode->Info->HorizontalResolution;
    height = SelectOSGop->Mode->Info->VerticalResolution;
    if (width < 320 || height < 200) return FALSE;
    navy.Blue = SELECTOS_GOP_NAVY_BLUE; navy.Green = SELECTOS_GOP_NAVY_GREEN; navy.Red = SELECTOS_GOP_NAVY_RED; navy.Reserved = 0;
    status = GraphicsFillRect(0,0,width,height,navy);
    if (EFI_ERROR(status)) return FALSE;
#ifdef SELECTOS_BRANDING_ASSETS
    markSize = (width >= 1024 && height >= 768) ? 128 : 64;
    x = 32; y = 28;
    if (markSize == 128)
        status = GraphicsDrawBmp(SelectOSMark128Bmp,SelectOSMark128BmpSize,x,y);
    else
        status = GraphicsDrawBmp(SelectOSMark64Bmp,SelectOSMark64BmpSize,x,y);
    if (EFI_ERROR(status)) return FALSE;
#else
    markSize = 0; x = 0; y = 0; (void)markSize; (void)x; (void)y;
    return FALSE;
#endif
    SelectOSGraphicsReady = TRUE;
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
    LocalPrint(L"SELECTOS_GOP_READY\r\n");
#endif
    return TRUE;
}
static VOID GraphicsHighlight(UINTN index) {
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL blue;
    UINTN width, y;
    if (!SelectOSGraphicsReady || SelectOSGop == NULL ||
        SelectOSGop->Mode == NULL || SelectOSGop->Mode->Info == NULL) return;
    width = SelectOSGop->Mode->Info->HorizontalResolution;
    y = (SelectOSMenuStartRow + index) * 20;
    if (y + 18 >= SelectOSGop->Mode->Info->VerticalResolution) return;
    blue.Blue = SELECTOS_GOP_SELECT_BLUE; blue.Green = SELECTOS_GOP_SELECT_GREEN; blue.Red = SELECTOS_GOP_SELECT_RED; blue.Reserved = 0;
    if (EFI_ERROR(GraphicsFillRect(24,y,width > 48 ? width - 48 : width,18,blue)))
        SelectOSGraphicsReady = FALSE;
}
static VOID RenderMenu(UINTN selected) {
    UINTN i;
    BOOLEAN graphics;
    if (ST->ConOut != NULL)
        uefi_call_wrapper(ST->ConOut->ClearScreen,1,ST->ConOut);
    graphics = GraphicsPrepare();
    if (ST->ConOut != NULL) {
        if (graphics)
            uefi_call_wrapper(ST->ConOut->SetCursorPosition,3,ST->ConOut,2,8);
        else
            uefi_call_wrapper(ST->ConOut->SetCursorPosition,3,ST->ConOut,0,0);
        uefi_call_wrapper(ST->ConOut->SetAttribute,2,ST->ConOut,
                          EFI_TEXT_ATTR(SELECTOS_TEXT_ACCENT,SELECTOS_TEXT_BACKGROUND));
    }
    LocalPrint(L"%s\r\n",MenuBrandName);
    if (ST->ConOut != NULL)
        uefi_call_wrapper(ST->ConOut->SetAttribute,2,ST->ConOut,
                          EFI_TEXT_ATTR(EFI_LIGHTGRAY,SELECTOS_TEXT_BACKGROUND));
    LocalPrint(L"%s\r\n",MenuBrandSubtitle);
    LocalPrint(L"------------------------------------------------------------\r\n\r\n");
    SelectOSMenuStartRow = graphics ? 12 : 4;
    for (i = 0; i < EntryCount; ++i) {
        if (i == selected) {
            GraphicsHighlight(i);
            if (ST->ConOut != NULL)
                uefi_call_wrapper(ST->ConOut->SetAttribute,2,ST->ConOut,
                                  EFI_TEXT_ATTR(EFI_WHITE,SELECTOS_TEXT_SELECTED));
        } else if (ST->ConOut != NULL) {
            uefi_call_wrapper(ST->ConOut->SetAttribute,2,ST->ConOut,
                              EFI_TEXT_ATTR(EFI_LIGHTGRAY,SELECTOS_TEXT_BACKGROUND));
        }
        LocalPrint(L"  %u) %s",i+1,Entries[i].Label);
        if (Entries[i].Subtitle[0] != 0) LocalPrint(L"  — %s",Entries[i].Subtitle);
        LocalPrint(L"\r\n");
    }
    if (ST->ConOut != NULL)
        uefi_call_wrapper(ST->ConOut->SetAttribute,2,ST->ConOut,
                          EFI_TEXT_ATTR(EFI_LIGHTGRAY,SELECTOS_TEXT_BACKGROUND));
    LocalPrint(L"\r\nFirmware Secure Boot policy remains in force.\r\n");
    LocalPrint(L"SelectOS does not bypass image signature checks.\r\n");
    LocalPrint(L"Use Up/Down and Enter; press q or Esc to return to GRUB.\r\n");
    LocalPrint(L"Enter entry number, or q to return to GRUB: ");
}
static UINTN ReadSelection(UINTN initial) {
    EFI_INPUT_KEY Key;
    UINTN selected = initial > 0 && initial <= EntryCount ? initial - 1 : 0;
    UINTN value = 0;
    BOOLEAN hasDigits = FALSE;
    RenderMenu(selected);
    for (;;) {
        EFI_STATUS Status;
        do {
            Status = uefi_call_wrapper(ST->ConIn->ReadKeyStroke,2,ST->ConIn,&Key);
            if (Status == EFI_NOT_READY) uefi_call_wrapper(BS->Stall,1,100000);
        } while (Status == EFI_NOT_READY);
        if (EFI_ERROR(Status)) continue;
        if (Key.UnicodeChar == L'q' || Key.UnicodeChar == L'Q' ||
            Key.UnicodeChar == 0x1b) return 0;
        if (Key.ScanCode == 0x01) {
            if (selected > 0) --selected;
            value = 0; hasDigits = FALSE; RenderMenu(selected); continue;
        }
        if (Key.ScanCode == 0x02) {
            if (selected + 1 < EntryCount) ++selected;
            value = 0; hasDigits = FALSE; RenderMenu(selected); continue;
        }
        if (Key.UnicodeChar == L'\r') {
            if (hasDigits) return value;
            return selected + 1;
        }
        if (Key.UnicodeChar >= L'0' && Key.UnicodeChar <= L'9') {
            UINTN digit = (UINTN)(Key.UnicodeChar - L'0');
            if (value > 999) continue;
            value = value * 10 + digit;
            hasDigits = TRUE;
        } else if (Key.UnicodeChar == L'\b' && hasDigits) {
            value /= 10;
            hasDigits = value != 0;
        }
    }
}
#ifndef MEDIA_DEVICE_PATH
#define MEDIA_DEVICE_PATH 0x04
#endif
#ifndef MEDIA_FILEPATH_DP
#define MEDIA_FILEPATH_DP 0x04
#endif
#ifndef END_DEVICE_PATH_TYPE
#define END_DEVICE_PATH_TYPE 0x7f
#endif
#ifndef END_ENTIRE_DEVICE_PATH_SUBTYPE
#define END_ENTIRE_DEVICE_PATH_SUBTYPE 0xff
#endif

/* Build a file device path locally instead of using GNU-EFI's FileDevicePath.
 * Some distro-built GNU-EFI libraries use newer SIMD instructions than the
 * baseline x86-64 CPU exposed by common firmware and emulators.
 */
static EFI_DEVICE_PATH_PROTOCOL *BuildFileDevicePath(EFI_HANDLE Device, const CHAR16 *Path) {
    EFI_DEVICE_PATH_PROTOCOL *Base = NULL, *Node, *Result;
    EFI_STATUS Status;
    UINTN BaseSize = 0, NodeLength, PathChars = 0, FileNodeSize, BasePrefix, TotalSize, i;
    if (Device == NULL || Path == NULL) return NULL;
    Status = uefi_call_wrapper(BS->HandleProtocol, 3, Device, &DevicePathProtocol, (VOID **)&Base);
    if (EFI_ERROR(Status) || Base == NULL) return NULL;

    Node = Base;
    for (;;) {
        NodeLength = (UINTN)Node->Length[0] | ((UINTN)Node->Length[1] << 8);
        if (NodeLength < sizeof(EFI_DEVICE_PATH_PROTOCOL)) return NULL;
        if (Node->Type == END_DEVICE_PATH_TYPE && Node->SubType == END_ENTIRE_DEVICE_PATH_SUBTYPE) {
            if (NodeLength != sizeof(EFI_DEVICE_PATH_PROTOCOL)) return NULL;
            BaseSize += NodeLength;
            break;
        }
        if (BaseSize > 65536 - NodeLength) return NULL;
        BaseSize += NodeLength;
        Node = (EFI_DEVICE_PATH_PROTOCOL *)((UINT8 *)Node + NodeLength);
    }

    while (Path[PathChars] != 0) {
        ++PathChars;
        if (PathChars > 4096) return NULL;
    }
    FileNodeSize = sizeof(EFI_DEVICE_PATH_PROTOCOL) + (PathChars + 1) * sizeof(CHAR16);
    if (FileNodeSize > 0xffff) return NULL;
    BasePrefix = BaseSize - sizeof(EFI_DEVICE_PATH_PROTOCOL);
    TotalSize = BasePrefix + FileNodeSize + sizeof(EFI_DEVICE_PATH_PROTOCOL);
    Status = uefi_call_wrapper(BS->AllocatePool, 3, EfiBootServicesData, TotalSize, (VOID **)&Result);
    if (EFI_ERROR(Status) || Result == NULL) return NULL;

    for (i = 0; i < BasePrefix; ++i) ((UINT8 *)Result)[i] = ((UINT8 *)Base)[i];
    Node = (EFI_DEVICE_PATH_PROTOCOL *)((UINT8 *)Result + BasePrefix);
    Node->Type = MEDIA_DEVICE_PATH;
    Node->SubType = MEDIA_FILEPATH_DP;
    Node->Length[0] = (UINT8)(FileNodeSize & 0xff);
    Node->Length[1] = (UINT8)((FileNodeSize >> 8) & 0xff);
    {
        CHAR16 *Destination = (CHAR16 *)((UINT8 *)Node + sizeof(EFI_DEVICE_PATH_PROTOCOL));
        for (i = 0; i <= PathChars; ++i) Destination[i] = Path[i];
    }
    Node = (EFI_DEVICE_PATH_PROTOCOL *)((UINT8 *)Node + FileNodeSize);
    Node->Type = END_DEVICE_PATH_TYPE;
    Node->SubType = END_ENTIRE_DEVICE_PATH_SUBTYPE;
    Node->Length[0] = (UINT8)sizeof(EFI_DEVICE_PATH_PROTOCOL);
    Node->Length[1] = 0;
    return Result;
}

static EFI_STATUS LaunchEntry(EFI_HANDLE ImageHandle, const BOOT_ENTRY *Entry) {
    EFI_DEVICE_PATH_PROTOCOL *DevicePath;
    EFI_HANDLE ChildImage = NULL;
    EFI_STATUS Status;
    UINTN ExitDataSize = 0;
    CHAR16 *ExitData = NULL;
    DevicePath = BuildFileDevicePath(Entry->Device, Entry->Path);
    if (DevicePath == NULL) return EFI_OUT_OF_RESOURCES;
    Status = uefi_call_wrapper(BS->LoadImage, 6, FALSE, ImageHandle, DevicePath, NULL, 0, &ChildImage);
    uefi_call_wrapper(BS->FreePool, 1, DevicePath);
    if (EFI_ERROR(Status)) return Status;
    LocalPrint(L"\r\nStarting %s...\r\n", Entry->Label);
    Status = uefi_call_wrapper(BS->StartImage, 3, ChildImage, &ExitDataSize, &ExitData);
    if (ExitData != NULL) {
        LocalPrint(L"Loader returned: %s\r\n", ExitData);
        uefi_call_wrapper(BS->FreePool, 1, ExitData);
    }
    if (ChildImage != NULL) uefi_call_wrapper(BS->UnloadImage, 1, ChildImage);
    return Status;
}
EFI_STATUS EFIAPI efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
    BOOLEAN AuditAttempted = FALSE;
    EFI_STATUS AuditStatus = EFI_SUCCESS;
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
    if (SystemTable != NULL && SystemTable->ConOut != NULL) {
        CHAR16 Marker[] = L"SELECTOS_MANAGER_ENTRYPOINT_REACHED\r\n";
        uefi_call_wrapper(SystemTable->ConOut->OutputString, 2, SystemTable->ConOut, Marker);
    }
#endif
    InitializeLib(ImageHandle, SystemTable);
    LoadMenuConfig(ImageHandle);
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
    {
        CHAR16 Marker[] = L"SELECTOS_MANAGER_INITIALIZED\r\n";
        uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
    }
    WriteTestDiagnostics();
    {
        CHAR16 Marker[] = L"SELECTOS_DIAGNOSTICS_RETURNED\r\n";
        uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
    }
#endif
    for (;;) {
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
        { CHAR16 Marker[] = L"SELECTOS_LOOP_ENTERED\r\n"; uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker); }
#endif
        UINTN Selection;
        EFI_STATUS Status;
#ifndef SELECTOS_QEMU_TEST_DIAGNOSTICS
        uefi_call_wrapper(ST->ConOut->ClearScreen, 1, ST->ConOut);
#endif
        LocalPrint(L"SelectOS UEFI Boot Manager — experimental\r\n");
        LocalPrint(L"===========================================\r\n\r\n");
        LocalPrint(L"Scanning UEFI-readable filesystem volumes...\r\n");
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
        { CHAR16 Marker[] = L"SELECTOS_SCAN_CALL_BEGIN\r\n"; uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker); }
#endif
        ScanFilesystems(ImageHandle);
        ApplyMenuConfig();
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
        { CHAR16 Marker[] = L"SELECTOS_SCAN_CALL_END\r\n"; uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker); }
#endif
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
        {
            CHAR16 Marker[] = L"SELECTOS_SCAN_RETURNED\r\n";
            uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
        }
        WriteTestDiagnostics();
        {
            CHAR16 Marker[] = L"SELECTOS_POSTSCAN_DIAGNOSTICS_RETURNED\r\n";
            uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, Marker);
        }
#endif
        if (EntryCount == 0) {
            LocalPrint(L"\r\nNo supported EFI loader was found.\r\n");
            LocalPrint(L"No firmware boot variable or disk content was changed.\r\n");
            LocalPrint(L"\r\nPress any key to return to GRUB.\r\n");
            PauseForKey();
            return EFI_NOT_FOUND;
        }
        Selection = ReadSelection(DefaultSelection);
        if (Selection == 0) return EFI_SUCCESS;
        if (Selection > EntryCount) {
            LocalPrint(L"\r\nInvalid selection. Press any key to retry.\r\n");
            PauseForKey();
            continue;
        }
        /* Send one read-only boot snapshot per manager invocation. Audit is
         * deliberately fail-open: no status from the collector or network
         * client is allowed to gate the selected OS handoff.
         */
        if (!AuditAttempted) {
            AuditAttempted = TRUE;
            AuditStatus = SelectOSNativeAudit(ImageHandle,
                                              Entries[Selection - 1].Label,
                                              Entries[Selection - 1].Path);
#ifdef SELECTOS_QEMU_TEST_DIAGNOSTICS
            if (EFI_ERROR(AuditStatus)) {
                LocalPrint(L"SELECTOS_AUDIT_FAIL_OPEN status=%r\r\n", AuditStatus);
            } else {
                LocalPrint(L"SELECTOS_AUDIT_POST_ACCEPTED\r\n");
            }
#endif
        }
        Status = LaunchEntry(ImageHandle, &Entries[Selection - 1]);
        if (Status == EFI_SECURITY_VIOLATION) {
            LocalPrint(L"\r\nFirmware rejected this loader under its security policy.\r\n");
            LocalPrint(L"Use a trusted signed loader; Secure Boot was not changed.\r\n");
        } else if (EFI_ERROR(Status)) {
            LocalPrint(L"\r\nCould not start the selected loader: %r\r\n", Status);
        } else {
            LocalPrint(L"\r\nThe selected loader returned control to SelectOS.\r\n");
        }
        LocalPrint(L"Press any key to return to the menu.\r\n");
        PauseForKey();
    }
}

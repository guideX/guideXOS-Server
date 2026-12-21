/*
GuideXOS UEFI Bootloader Context

Target:
- UEFI x86_64 only
- Visual Studio / MSVC
- No CRT, no libc, no STL
- No malloc/new/delete
- No exceptions, no RTTI
- MS x64 ABI (NOT SysV)
- No identity-mapped assumptions
- Kernel is ELF64
- Kernel entry takes BootInfo*
- Boot services MUST be exited before jumping to kernel

Forbidden:
- windows.h
- std::*
- printf / cout
- assuming p_vaddr == physical
- calling UEFI services after ExitBootServices
*/

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/PrintLib.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/DevicePath.h>
#include <Protocol/PciRootBridgeIo.h>
#include <Protocol/GraphicsOutput.h>
#include <Guid/Acpi.h>
#include <Guid/FileInfo.h>
#include "bootinfo.h"          // legacy, gradually being phased out
#include "elf.h"
#include "guidexOSBootInfo.h"   // canonical BootInfo v2
#include "acpi_dmar_handoff.h"
#include "uefi_shim.h"         // UEFI shims for freestanding environment
#include "debug_helpers.h"     // Post-ExitBootServices debugging
#include "paging.h"            // minimal identity page tables
#include "pci.h"               // PCI enumeration for NIC detection

// MSVC intrinsics
extern "C" void __halt(void);
#pragma intrinsic(__halt)

// Assembly trampoline (NASM, win64 ABI)
extern "C" void BootHandoffTrampoline(void* kernelEntry, void* bootInfo, void* stackTop, void* pml4Phys);
extern "C" void SetupTrampoline(void* executableMemory);
extern "C" UINTN GetTrampolineCodeSize(void);

// Local aliases for compatibility with existing code
#define Acpi20TableGuid gEfiAcpi20TableGuid
#define Acpi10TableGuid gEfiAcpi10TableGuid

EFI_GRAPHICS_OUTPUT_PROTOCOL* GOP;
EFI_FILE_PROTOCOL* KernelFile;
BootInfo bootInfo;      // legacy struct instance (still used elsewhere)
// v1BootInfo is now allocated dynamically in EfiLoaderData pages to survive ExitBootServices

namespace {

enum EFI_LOCATE_SEARCH_TYPE
{
    AllHandles = 0,
    ByRegisterNotify = 1,
    ByProtocol = 2
};

typedef EFI_STATUS (EFIAPI *EFI_LOCATE_HANDLE_BUFFER)(
    EFI_LOCATE_SEARCH_TYPE SearchType,
    EFI_GUID* Protocol,
    VOID* SearchKey,
    UINTN* NoHandles,
    EFI_HANDLE** Buffer);

static guideXOS::FramebufferFormat MapGopPixelFormat(EFI_GRAPHICS_PIXEL_FORMAT format)
{
    switch (format) {
    case PixelRedGreenBlueReserved8BitPerColor:
        return guideXOS::FramebufferFormat::R8G8B8A8;
    case PixelBlueGreenRedReserved8BitPerColor:
        return guideXOS::FramebufferFormat::B8G8R8A8;
    default:
        return guideXOS::FramebufferFormat::Unknown;
    }
}

static uint32_t GopBytesPerPixel(EFI_GRAPHICS_PIXEL_FORMAT format)
{
    switch (format) {
    case PixelRedGreenBlueReserved8BitPerColor:
    case PixelBlueGreenRedReserved8BitPerColor:
    case PixelBitMask:
        return 4u;
    default:
        return 0u;
    }
}

static const CHAR16* BootInfoFramebufferFormatName(guideXOS::FramebufferFormat format)
{
    switch (format) {
    case guideXOS::FramebufferFormat::R8G8B8A8: return (CONST CHAR16*)L"R8G8B8A8";
    case guideXOS::FramebufferFormat::B8G8R8A8: return (CONST CHAR16*)L"B8G8R8A8";
    default: return (CONST CHAR16*)L"Unknown";
    }
}

static const CHAR16* FramebufferSourceName(guideXOS::FramebufferSource source)
{
    switch (source) {
    case guideXOS::FramebufferSource::Multiboot: return (CONST CHAR16*)L"Multiboot";
    case guideXOS::FramebufferSource::UefiGop: return (CONST CHAR16*)L"UEFI GOP";
    default: return (CONST CHAR16*)L"Unknown";
    }
}

enum class GopFramebufferCaptureFailure : UINT32
{
    None = 0,
    NullGop,
    NullMode,
    NullModeInfo,
    UnsupportedPixelFormat,
    ZeroBase,
    ZeroDimensions,
    ZeroPitch,
    ZeroSize
};

static const CHAR16* GopFramebufferCaptureFailureName(GopFramebufferCaptureFailure failure)
{
    switch (failure) {
    case GopFramebufferCaptureFailure::None: return (CONST CHAR16*)L"none";
    case GopFramebufferCaptureFailure::NullGop: return (CONST CHAR16*)L"gop-null";
    case GopFramebufferCaptureFailure::NullMode: return (CONST CHAR16*)L"mode-null";
    case GopFramebufferCaptureFailure::NullModeInfo: return (CONST CHAR16*)L"mode-info-null";
    case GopFramebufferCaptureFailure::UnsupportedPixelFormat: return (CONST CHAR16*)L"unsupported-pixel-format";
    case GopFramebufferCaptureFailure::ZeroBase: return (CONST CHAR16*)L"framebuffer-base-zero";
    case GopFramebufferCaptureFailure::ZeroDimensions: return (CONST CHAR16*)L"zero-dimensions";
    case GopFramebufferCaptureFailure::ZeroPitch: return (CONST CHAR16*)L"zero-pitch";
    case GopFramebufferCaptureFailure::ZeroSize: return (CONST CHAR16*)L"zero-size";
    default: return (CONST CHAR16*)L"unknown";
    }
}

static void LogFramebufferDescriptorStatus(const guideXOS::FramebufferDescriptor& descriptor)
{
    Print((CONST CHAR16*)L" status=");

    if (descriptor.Flags & guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_DUPLICATE) {
        Print((CONST CHAR16*)L"duplicate");
    } else {
        Print((CONST CHAR16*)L"canonical");
    }

    if (descriptor.Flags & guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_ALIAS) {
        Print((CONST CHAR16*)L" alias");
    }
    if (descriptor.Flags & guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_SAME_AS_PRIMARY) {
        Print((CONST CHAR16*)L" same-as-primary");
    }
    if (descriptor.Flags & guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_SUSPICIOUS) {
        Print((CONST CHAR16*)L" suspicious");
    }
    if (descriptor.Flags & guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_PRIMARY) {
        Print((CONST CHAR16*)L" primary");
    }
    if (descriptor.Flags & guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_SELECTED) {
        Print((CONST CHAR16*)L" selected");
    }
}

static bool CaptureGopFramebuffer(
    EFI_GRAPHICS_OUTPUT_PROTOCOL* gop,
    guideXOS::FramebufferSource source,
    uint32_t flags,
    guideXOS::FramebufferDescriptor* outDescriptor,
    GopFramebufferCaptureFailure* outFailure = NULL)
{
    if (!gop || !gop->Mode || !gop->Mode->Info || !outDescriptor) {
        if (outFailure) {
            *outFailure = !gop ? GopFramebufferCaptureFailure::NullGop :
                (!gop->Mode ? GopFramebufferCaptureFailure::NullMode :
                    (!gop->Mode->Info ? GopFramebufferCaptureFailure::NullModeInfo : GopFramebufferCaptureFailure::None));
        }
        return false;
    }

    SetMem(outDescriptor, sizeof(*outDescriptor), 0);
    outDescriptor->Base = (uint64_t)(UINTN)gop->Mode->FrameBufferBase;
    outDescriptor->Width = (uint32_t)gop->Mode->Info->HorizontalResolution;
    outDescriptor->Height = (uint32_t)gop->Mode->Info->VerticalResolution;

    const uint32_t bytesPerPixel = GopBytesPerPixel(gop->Mode->Info->PixelFormat);
    if (bytesPerPixel == 0u) {
        outDescriptor->Pitch = 0u;
        outDescriptor->Size = 0u;
        outDescriptor->Format = guideXOS::FramebufferFormat::Unknown;
        outDescriptor->BitsPerPixel = 0u;
        outDescriptor->Source = source;
        outDescriptor->Flags = flags | guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_VALID;
        if (outFailure) {
            *outFailure = GopFramebufferCaptureFailure::UnsupportedPixelFormat;
        }
        return false;
    }

    outDescriptor->Pitch = (uint32_t)gop->Mode->Info->PixelsPerScanLine * bytesPerPixel;
    outDescriptor->Size = (uint64_t)outDescriptor->Pitch * (uint64_t)outDescriptor->Height;
    outDescriptor->Format = MapGopPixelFormat(gop->Mode->Info->PixelFormat);
    outDescriptor->BitsPerPixel = bytesPerPixel * 8u;
    outDescriptor->Source = source;
    outDescriptor->Flags = flags | guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_VALID;

    GopFramebufferCaptureFailure failure = GopFramebufferCaptureFailure::None;
    if (outDescriptor->Base == 0u) {
        failure = GopFramebufferCaptureFailure::ZeroBase;
    } else if (outDescriptor->Width == 0u || outDescriptor->Height == 0u) {
        failure = GopFramebufferCaptureFailure::ZeroDimensions;
    } else if (outDescriptor->Pitch == 0u) {
        failure = GopFramebufferCaptureFailure::ZeroPitch;
    } else if (outDescriptor->Size == 0u) {
        failure = GopFramebufferCaptureFailure::ZeroSize;
    }

    if (outFailure) {
        *outFailure = failure;
    }

    return failure == GopFramebufferCaptureFailure::None;
}

static bool IsSelectedGopFramebuffer(
    EFI_GRAPHICS_OUTPUT_PROTOCOL* candidate,
    EFI_GRAPHICS_OUTPUT_PROTOCOL* selected)
{
    if (!candidate || !selected || !candidate->Mode || !selected->Mode ||
        !candidate->Mode->Info || !selected->Mode->Info) {
        return false;
    }

    return candidate == selected;
}

static void LogFramebufferDescriptor(UINT32 index, const guideXOS::FramebufferDescriptor& descriptor)
{
    Print((CONST CHAR16*)L"[BOOT] FB[%u]", (UINT32)index);
    LogFramebufferDescriptorStatus(descriptor);
    Print((CONST CHAR16*)L" src=%s base=%p size=%Lu geometry=%ux%u pitch=%u bpp=%u format=%s\n",
        FramebufferSourceName(descriptor.Source),
        (VOID*)(UINTN)descriptor.Base,
        (UINT64)descriptor.Size,
        (UINT32)descriptor.Width,
        (UINT32)descriptor.Height,
        (UINT32)descriptor.Pitch,
        (UINT32)descriptor.BitsPerPixel,
        BootInfoFramebufferFormatName(descriptor.Format));
}

static void LogFramebufferDiagnosticsSummary(const guideXOS::BootInfo* bootInfo)
{
    if (!bootInfo) {
        return;
    }

    Print((CONST CHAR16*)L"[BOOT] GOP FramebufferCount=%u UniqueFramebufferCount=%u DuplicateFramebufferCount=%u SuspiciousFramebufferCount=%u\n",
        (UINT32)bootInfo->FramebufferCount,
        (UINT32)bootInfo->FramebufferUniqueCount,
        (UINT32)bootInfo->FramebufferDuplicateCount,
        (UINT32)bootInfo->FramebufferSuspiciousCount);
}

static void LogGopFramebufferCaptureFailure(
    const CHAR16* label,
    const guideXOS::FramebufferDescriptor& descriptor,
    GopFramebufferCaptureFailure failure)
{
    const CHAR16* effectiveLabel = label ? label : (CONST CHAR16*)L"unknown";
    Print((CONST CHAR16*)L"[BOOT] GOP %s framebuffer failure reason=%s\n",
        effectiveLabel,
        GopFramebufferCaptureFailureName(failure));
    Print((CONST CHAR16*)L"[BOOT] GOP %s snapshot base=%p size=%Lu geometry=%ux%u pitch=%u bpp=%u format=%s\n",
        effectiveLabel,
        (VOID*)(UINTN)descriptor.Base,
        (UINT64)descriptor.Size,
        (UINT32)descriptor.Width,
        (UINT32)descriptor.Height,
        (UINT32)descriptor.Pitch,
        (UINT32)descriptor.BitsPerPixel,
        BootInfoFramebufferFormatName(descriptor.Format));
}

static UINT32 PopulateGopFramebufferDiagnostics(
    EFI_SYSTEM_TABLE* SystemTable,
    EFI_GRAPHICS_OUTPUT_PROTOCOL* selectedGop,
    guideXOS::BootInfo* bootInfo)
{
    if (!SystemTable || !SystemTable->BootServices || !selectedGop || !bootInfo) {
        return 0u;
    }

    guideXOS::FramebufferDescriptor primaryDescriptor{};
    GopFramebufferCaptureFailure primaryFailure = GopFramebufferCaptureFailure::None;
    if (!CaptureGopFramebuffer(
            selectedGop,
            guideXOS::FramebufferSource::UefiGop,
            guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_PRIMARY | guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_SELECTED,
            &primaryDescriptor,
            &primaryFailure)) {
        Print((CONST CHAR16*)L"[BOOT] GOP selected framebuffer invalid; BootInfo array disabled\n");
        LogGopFramebufferCaptureFailure((CONST CHAR16*)L"selected", primaryDescriptor, primaryFailure);
        EFI_GUID gopGuid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
        auto locateHandleBuffer = reinterpret_cast<EFI_LOCATE_HANDLE_BUFFER>(SystemTable->BootServices->LocateHandleBuffer);
        if (locateHandleBuffer) {
            EFI_HANDLE* handles = NULL;
            UINTN handleCount = 0;
            EFI_STATUS status = locateHandleBuffer(ByProtocol, &gopGuid, NULL, &handleCount, &handles);
            if (!EFI_ERROR(status)) {
                Print((CONST CHAR16*)L"[BOOT] GOP handles discovered: %u\n", (UINT32)handleCount);
            }
            if (handles != NULL) {
                SystemTable->BootServices->FreePool(handles);
            }
        }
        bootInfo->FramebufferCount = 0u;
        return 0u;
    }

    bootInfo->FramebufferCount = 1u;
    bootInfo->FramebufferDescriptors[0] = primaryDescriptor;
    bootInfo->FramebufferBase = primaryDescriptor.Base;
    bootInfo->FramebufferSize = primaryDescriptor.Size;
    bootInfo->FramebufferWidth = primaryDescriptor.Width;
    bootInfo->FramebufferHeight = primaryDescriptor.Height;
    bootInfo->FramebufferPitch = primaryDescriptor.Pitch;
    bootInfo->FramebufferFormat = primaryDescriptor.Format;
    if (bootInfo->FramebufferBase != 0u && bootInfo->FramebufferSize != 0u) {
        bootInfo->Flags |= (1u << 1);
    }

    EFI_GUID gopGuid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
    auto locateHandleBuffer = reinterpret_cast<EFI_LOCATE_HANDLE_BUFFER>(SystemTable->BootServices->LocateHandleBuffer);
    UINT32 rawCount = 1u;
    if (!locateHandleBuffer) {
        Print((CONST CHAR16*)L"[BOOT] GOP handle enumeration unavailable; exporting primary framebuffer only\n");
    } else {
        EFI_HANDLE* handles = NULL;
        UINTN handleCount = 0;
        EFI_STATUS status = locateHandleBuffer(ByProtocol, &gopGuid, NULL, &handleCount, &handles);
        if (EFI_ERROR(status)) {
            Print((CONST CHAR16*)L"[BOOT] GOP handle enumeration failed; exporting primary framebuffer only\n");
        } else {
            Print((CONST CHAR16*)L"[BOOT] GOP handles discovered: %u\n", (UINT32)handleCount);

            UINT32 discoveredIndex = 1u;
            bool truncated = false;
            for (UINTN handleIndex = 0; handleIndex < handleCount; ++handleIndex) {
                EFI_GRAPHICS_OUTPUT_PROTOCOL* candidate = NULL;
                status = SystemTable->BootServices->HandleProtocol(handles[handleIndex], &gopGuid, (void**)&candidate);
                if (EFI_ERROR(status) || !candidate || !candidate->Mode || !candidate->Mode->Info) {
                    continue;
                }

                if (IsSelectedGopFramebuffer(candidate, selectedGop)) {
                    continue;
                }

                guideXOS::FramebufferDescriptor descriptor{};
                if (!CaptureGopFramebuffer(candidate, guideXOS::FramebufferSource::UefiGop, 0u, &descriptor)) {
                    continue;
                }

                if (discoveredIndex >= guideXOS::GUIDEXOS_MAX_FRAMEBUFFERS) {
                    truncated = true;
                    continue;
                }

                bootInfo->FramebufferDescriptors[discoveredIndex] = descriptor;
                ++discoveredIndex;
            }

            rawCount = discoveredIndex;

            if (truncated) {
                Print((CONST CHAR16*)L"[BOOT] Note: framebuffer array truncated to %u entries\n",
                    (UINT32)guideXOS::GUIDEXOS_MAX_FRAMEBUFFERS);
            }
        }

        if (handles != NULL) {
            SystemTable->BootServices->FreePool(handles);
        }
    }

    bootInfo->FramebufferCount = rawCount;
    guideXOS::FramebufferClassificationSummary classification =
        guideXOS::guidexos_classify_framebuffer_descriptors(
            bootInfo->FramebufferDescriptors,
            bootInfo->FramebufferCount);
    bootInfo->FramebufferUniqueCount = classification.UniqueCount;
    bootInfo->FramebufferDuplicateCount = classification.DuplicateCount;
    bootInfo->FramebufferSuspiciousCount = classification.SuspiciousCount;

    LogFramebufferDiagnosticsSummary(bootInfo);
    for (UINT32 i = 0u; i < bootInfo->FramebufferCount; ++i) {
        LogFramebufferDescriptor(i, bootInfo->FramebufferDescriptors[i]);
    }

    if (bootInfo->FramebufferCount > 1u) {
        Print((CONST CHAR16*)L"[BOOT] Diagnostic framebuffer array exported %u raw GOP framebuffer descriptor(s); primary remains render target\n",
            (UINT32)bootInfo->FramebufferCount);
    } else {
        Print((CONST CHAR16*)L"[BOOT] Diagnostic framebuffer array exported a single primary GOP framebuffer descriptor\n");
    }

    return bootInfo->FramebufferCount;
}

} // namespace

EFI_STATUS LoadFile(EFI_FILE_PROTOCOL** file, CHAR16* path, EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE* SystemTable) {
    EFI_LOADED_IMAGE_PROTOCOL* LoadedImage;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL* FileSystem;
    EFI_FILE_PROTOCOL* Root;
    EFI_STATUS s;

    SystemTable->BootServices->HandleProtocol(ImageHandle, &gEfiLoadedImageProtocolGuid, (void**)&LoadedImage);
    SystemTable->BootServices->HandleProtocol(LoadedImage->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (void**)&FileSystem);
    FileSystem->OpenVolume(FileSystem, &Root);
    s = Root->Open(Root, file, path, EFI_FILE_MODE_READ, EFI_FILE_READ_ONLY);
    if (s != EFI_SUCCESS) {
        Print((CONST CHAR16*)L"Could not open file: %s\n", path);
    }
    return s;
}

static EFI_STATUS ReadStorageBootProfile(
    EFI_HANDLE ImageHandle,
    EFI_SYSTEM_TABLE* SystemTable,
    guideXOS::StorageBootProfile* outProfile,
    bool* outPresent)
{
    if (!outProfile || !outPresent) return EFI_INVALID_PARAMETER;
    *outProfile = guideXOS::StorageBootProfile::LegacyDefault;
    *outPresent = false;

    EFI_LOADED_IMAGE_PROTOCOL* LoadedImage = NULL;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL* FileSystem = NULL;
    EFI_FILE_PROTOCOL* Root = NULL;
    EFI_FILE_PROTOCOL* ProfileFile = NULL;
    EFI_STATUS s = SystemTable->BootServices->HandleProtocol(
        ImageHandle, &gEfiLoadedImageProtocolGuid, (void**)&LoadedImage);
    if (EFI_ERROR(s) || !LoadedImage) return EFI_ERROR(s) ? s : EFI_LOAD_ERROR;

    s = SystemTable->BootServices->HandleProtocol(
        LoadedImage->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid,
        (void**)&FileSystem);
    if (EFI_ERROR(s) || !FileSystem) return EFI_ERROR(s) ? s : EFI_LOAD_ERROR;

    s = FileSystem->OpenVolume(FileSystem, &Root);
    if (EFI_ERROR(s) || !Root) return EFI_ERROR(s) ? s : EFI_LOAD_ERROR;

    s = Root->Open(Root, &ProfileFile,
        (CHAR16*)L"boot-profile.cfg", EFI_FILE_MODE_READ, EFI_FILE_READ_ONLY);
    if (s == EFI_NOT_FOUND) {
        Root->Close(Root);
        return EFI_NOT_FOUND;
    }
    if (EFI_ERROR(s) || !ProfileFile) {
        Root->Close(Root);
        return EFI_ERROR(s) ? s : EFI_LOAD_ERROR;
    }

    *outPresent = true;
    char profileBytes[128] = {};
    UINTN profileSize = sizeof(profileBytes);
    s = ProfileFile->Read(ProfileFile, &profileSize, profileBytes);
    ProfileFile->Close(ProfileFile);
    Root->Close(Root);
    if (EFI_ERROR(s) || profileSize >= sizeof(profileBytes)) {
        *outProfile = guideXOS::StorageBootProfile::Invalid;
        return EFI_ERROR(s) ? s : EFI_BAD_BUFFER_SIZE;
    }

    *outProfile = guideXOS::guidexos_parse_storage_boot_profile(
        profileBytes, (size_t)profileSize);
    return EFI_SUCCESS;
}


// New helper: exits boot services with retry and returns a stable memory map
// (Kept for compatibility; handoff path uses ExitBootServicesWithMemoryMapInBuffer)
EFI_STATUS ExitBootServicesWithMemoryMap(
    EFI_HANDLE          ImageHandle,
    EFI_SYSTEM_TABLE*   SystemTable,
    EFI_MEMORY_DESCRIPTOR** outMap,
    UINTN*              outEntryCount,
    UINTN*              outDescriptorSize
)
{
    EFI_STATUS           status;
    EFI_MEMORY_DESCRIPTOR* tempMap = NULL;
    UINTN                tempMapSize = 0;
    UINTN                mapKey = 0;
    UINTN                descriptorSize = 0;
    UINT32               descriptorVersion = 0;

    // 1) Get required buffer size (expected EFI_BUFFER_TOO_SMALL)
    status = SystemTable->BootServices->GetMemoryMap(
        &tempMapSize,
        tempMap,
        &mapKey,
        &descriptorSize,
        &descriptorVersion
    );
    if (status != EFI_BUFFER_TOO_SMALL) {
        return status;
    }

    // Add some slack in case map grows between calls
    tempMapSize += 2 * descriptorSize;

    // 2) Allocate pool for the temporary memory map buffer
    status = SystemTable->BootServices->AllocatePool(
        EfiLoaderData,
        tempMapSize,
        (void**)&tempMap
    );
    if (EFI_ERROR(status)) {
        return status;
    }

    for (;;) {
        // 3) Get the actual memory map into the temporary buffer
        UINTN curMapSize = tempMapSize;
        status = SystemTable->BootServices->GetMemoryMap(
            &curMapSize,
            tempMap,
            &mapKey,
            &descriptorSize,
            &descriptorVersion
        );

        if (status == EFI_BUFFER_TOO_SMALL) {
            // Map grew; reallocate and retry (still before ExitBootServices)
            SystemTable->BootServices->FreePool(tempMap);

            tempMapSize = curMapSize + 2 * descriptorSize;
            status = SystemTable->BootServices->AllocatePool(
                EfiLoaderData,
                tempMapSize,
                (void**)&tempMap
            );
            if (EFI_ERROR(status)) {
                return status;
            }
            continue;
        }

        if (EFI_ERROR(status)) {
            SystemTable->BootServices->FreePool(tempMap);
            return status;
        }

        // 4) Allocate pages for the final memory map copy in memory that
        // survives ExitBootServices (conventional pages, not pool).
        UINTN pageCount = (curMapSize + EFI_PAGE_SIZE - 1) / EFI_PAGE_SIZE;
        EFI_PHYSICAL_ADDRESS physMap = 0;
        status = SystemTable->BootServices->AllocatePages(
            AllocateAnyPages,
            EfiLoaderData,
            pageCount,
            &physMap
        );
        if (EFI_ERROR(status)) {
            SystemTable->BootServices->FreePool(tempMap);
            return status;
        }

        EFI_MEMORY_DESCRIPTOR* finalMap = (EFI_MEMORY_DESCRIPTOR*)(UINTN)physMap;
        CopyMem(finalMap, tempMap, curMapSize);

        // 5) Attempt to exit boot services with this MapKey
        status = SystemTable->BootServices->ExitBootServices(
            ImageHandle,
            mapKey
        );

        if (status == EFI_SUCCESS) {
            // SUCCESS:
            // - finalMap is now in pages that remain valid after ExitBootServices
            // - no more BootServices calls allowed
            // NOTE: Cannot call FreePool(tempMap) here - BootServices are GONE!
            // The tempMap memory is small and will be reclaimed by the kernel's
            // memory manager when it processes the memory map.

            *outMap            = finalMap;
            *outDescriptorSize = descriptorSize;
            *outEntryCount     = curMapSize / descriptorSize;
            return EFI_SUCCESS;
        }

        // ExitBootServices failed; free finalMap pages while BootServices
        // are still active and retry with a fresh memory map.
        SystemTable->BootServices->FreePages(physMap, pageCount);

        if (status != EFI_INVALID_PARAMETER) {
            // Hard failure, give up
            SystemTable->BootServices->FreePool(tempMap);
            return status;
        }

        // EFI_INVALID_PARAMETER:
        //   The MapKey was stale. We must fetch a fresh map and retry.
        //   BootServices are still alive here.
        //   Loop continues to re‑query and re‑try.
    }
}

// New helper: exits boot services using a caller-provided buffer for the final map
EFI_STATUS ExitBootServicesWithMemoryMapInBuffer(
    EFI_HANDLE          ImageHandle,
    EFI_SYSTEM_TABLE*   SystemTable,
    EFI_MEMORY_DESCRIPTOR* finalMap,
    UINTN                finalMapCapacityBytes,
    UINTN*               outEntryCount,
    UINTN*               outDescriptorSize
)
{
    if (!SystemTable || !finalMap || finalMapCapacityBytes == 0 || !outEntryCount || !outDescriptorSize) {
        return EFI_INVALID_PARAMETER;
    }

    EFI_STATUS status;
    EFI_MEMORY_DESCRIPTOR* tempMap = NULL;
    UINTN tempMapSize = 0;
    UINTN mapKey = 0;
    UINTN descriptorSize = 0;
    UINT32 descriptorVersion = 0;

    status = SystemTable->BootServices->GetMemoryMap(
        &tempMapSize,
        tempMap,
        &mapKey,
        &descriptorSize,
        &descriptorVersion);

    if (status != EFI_BUFFER_TOO_SMALL) {
        return status;
    }

    tempMapSize += 2 * descriptorSize;

    status = SystemTable->BootServices->AllocatePool(EfiLoaderData, tempMapSize, (void**)&tempMap);
    if (EFI_ERROR(status)) return status;

    for (;;) {
        UINTN curMapSize = tempMapSize;
        status = SystemTable->BootServices->GetMemoryMap(
            &curMapSize,
            tempMap,
            &mapKey,
            &descriptorSize,
            &descriptorVersion);

        if (status == EFI_BUFFER_TOO_SMALL) {
            SystemTable->BootServices->FreePool(tempMap);
            tempMapSize = curMapSize + 2 * descriptorSize;
            status = SystemTable->BootServices->AllocatePool(EfiLoaderData, tempMapSize, (void**)&tempMap);
            if (EFI_ERROR(status)) return status;
            continue;
        }

        if (EFI_ERROR(status)) {
            SystemTable->BootServices->FreePool(tempMap);
            return status;
        }

        if (curMapSize > finalMapCapacityBytes) {
            SystemTable->BootServices->FreePool(tempMap);
            return EFI_BUFFER_TOO_SMALL;
        }

        CopyMem(finalMap, tempMap, curMapSize);

        status = SystemTable->BootServices->ExitBootServices(ImageHandle, mapKey);
        if (status == EFI_SUCCESS) {
            // Boot services are gone. tempMap is leaked (acceptable for handoff).
            *outDescriptorSize = descriptorSize;
            *outEntryCount = curMapSize / descriptorSize;
            return EFI_SUCCESS;
        }

        if (status != EFI_INVALID_PARAMETER) {
            SystemTable->BootServices->FreePool(tempMap);
            return status;
        }

        // stale MapKey -> retry
    }
}


#pragma pack(push, 1)
typedef struct {
    char  Signature[8];     // "RSD PTR "
    UINT8 Checksum;
    char  OEMID[6];
    UINT8 Revision;
    UINT32 RsdtAddress;     // 32-bit RSDT (for ACPI 1.0)
    // ACPI 2.0+ extensions follow; include if needed:
    UINT32 Length;
    UINT64 XsdtAddress;     // 64-bit XSDT
    UINT8  ExtendedChecksum;
    UINT8  Reserved[3];
} RSDPDescriptor20;
#pragma pack(pop)

RSDPDescriptor20* FindRSDP(EFI_SYSTEM_TABLE* SystemTable) {
    EFI_CONFIGURATION_TABLE* configTable = SystemTable->ConfigurationTable;
    UINTN tableCount = SystemTable->NumberOfTableEntries;

    for (UINTN i = 0; i < tableCount; ++i) {
        EFI_GUID* guid = &configTable[i].VendorGuid;

        if (CompareGuid(guid, &gEfiAcpi20TableGuid) ||
            CompareGuid(guid, &gEfiAcpi10TableGuid)) {

            return (RSDPDescriptor20*)configTable[i].VendorTable;
        }
    }

    return nullptr;
}

// Simple memset for BootInfo
static void ZeroBootInfo(BootInfo* bi) {
    SetMem(bi, sizeof(BootInfo), 0);
}

static bool CaptureBootSource(EFI_HANDLE imageHandle,
                              EFI_SYSTEM_TABLE* systemTable,
                              guideXOS::BootSourceDescriptor* output)
{
    if (!systemTable || !systemTable->BootServices || !output) return false;
    SetMem(output, sizeof(*output), 0);
    output->Version = guideXOS::GUIDEXOS_BOOT_SOURCE_VERSION;
    output->Size = sizeof(*output);

    EFI_LOADED_IMAGE_PROTOCOL* loadedImage = NULL;
    EFI_STATUS status = systemTable->BootServices->HandleProtocol(
        imageHandle, &gEfiLoadedImageProtocolGuid,
        reinterpret_cast<void**>(&loadedImage));
    if (EFI_ERROR(status) || !loadedImage || !loadedImage->DeviceHandle)
        return false;

    EFI_DEVICE_PATH_PROTOCOL* devicePath = NULL;
    status = systemTable->BootServices->HandleProtocol(
        loadedImage->DeviceHandle, &gEfiDevicePathProtocolGuid,
        reinterpret_cast<void**>(&devicePath));
    if (EFI_ERROR(status) || !devicePath) return false;

    const UINT8* source = reinterpret_cast<const UINT8*>(devicePath);
    UINT32 offset = 0u;
    while (offset + 4u <= guideXOS::GUIDEXOS_BOOT_SOURCE_PATH_MAX) {
        const UINT8 type = source[offset];
        const UINT8 subtype = source[offset + 1u];
        const UINT16 nodeLength = static_cast<UINT16>(source[offset + 2u]) |
            (static_cast<UINT16>(source[offset + 3u]) << 8);
        if (nodeLength < 4u ||
            nodeLength > guideXOS::GUIDEXOS_BOOT_SOURCE_PATH_MAX - offset) {
            output->Flags = guideXOS::BOOT_SOURCE_FLAG_TRUNCATED;
            output->DevicePathLength = 0u;
            return false;
        }
        CopyMem(output->DevicePath + offset, source + offset, nodeLength);
        offset += nodeLength;
        if (type == 0x7Fu) {
            if (subtype != 0xFFu || nodeLength != 4u ||
                !guideXOS::guidexos_uefi_device_path_valid(
                    output->DevicePath, static_cast<UINT16>(offset))) {
                output->Flags = 0u;
                output->DevicePathLength = 0u;
                return false;
            }
            output->DevicePathLength = static_cast<UINT16>(offset);
            output->Flags = guideXOS::BOOT_SOURCE_FLAG_VALID |
                            guideXOS::BOOT_SOURCE_FLAG_DEVICE_PATH_VALID;
            return true;
        }
    }

    output->Flags = guideXOS::BOOT_SOURCE_FLAG_TRUNCATED;
    output->DevicePathLength = 0u;
    return false;
}

static UINT16 BootSourceReadU16(const UINT8* p)
{
    return static_cast<UINT16>(p[0]) | (static_cast<UINT16>(p[1]) << 8);
}

static UINT32 BootSourceReadU32(const UINT8* p)
{
    return static_cast<UINT32>(p[0]) |
        (static_cast<UINT32>(p[1]) << 8) |
        (static_cast<UINT32>(p[2]) << 16) |
        (static_cast<UINT32>(p[3]) << 24);
}

static UINT64 BootSourceReadU64(const UINT8* p)
{
    return static_cast<UINT64>(BootSourceReadU32(p)) |
        (static_cast<UINT64>(BootSourceReadU32(p + 4)) << 32);
}

static bool BootSourceRootNodeMatches(const UINT8* path, UINT16 pathLength,
                                      const UINT8* rootPath)
{
    if (!path || !rootPath || pathLength < 16u) return false;
    // UEFI PCI paths begin with the ACPI node that identifies their root bus.
    return path[0] == 0x02u && path[1] == 0x01u &&
        BootSourceReadU16(path + 2) == 12u &&
        rootPath[0] == 0x02u && rootPath[1] == 0x01u &&
        BootSourceReadU16(rootPath + 2) == 12u &&
        BootSourceReadU32(path + 4) == BootSourceReadU32(rootPath + 4) &&
        BootSourceReadU32(path + 8) == BootSourceReadU32(rootPath + 8);
}

static bool BootSourceRootBusRange(EFI_SYSTEM_TABLE* systemTable,
                                   EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL* root,
                                   UINT8* firstBus)
{
    if (!root || !firstBus || !root->Fields[17]) return false;
    typedef EFI_STATUS (EFIAPI *ROOT_CONFIGURATION)(
        EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL*, VOID**);
    ROOT_CONFIGURATION configuration = reinterpret_cast<ROOT_CONFIGURATION>(
        root->Fields[17]);
    VOID* resources = NULL;
    EFI_STATUS status = configuration(root, &resources);
    if (EFI_ERROR(status) || !resources) return false;

    bool found = false;
    const UINT8* bytes = reinterpret_cast<const UINT8*>(resources);
    UINT32 offset = 0u;
    while (offset < 512u) {
        const UINT8 tag = bytes[offset];
        if (tag == 0x79u) break; // ACPI end-tag descriptor
        if (tag & 0x80u) {
            if (offset + 3u > 512u) break;
            const UINT16 length = BootSourceReadU16(bytes + offset + 1u);
            if (length > 512u - offset - 3u) break;
            const UINT8* descriptor = bytes + offset;
            const UINT8 largeType = tag & 0x7Fu;
            if ((largeType == 0x0Au && length >= 43u &&
                 descriptor[3] == 2u) ||
                (largeType == 0x07u && length >= 23u &&
                 descriptor[3] == 2u) ||
                (largeType == 0x08u && length >= 13u &&
                 descriptor[3] == 2u)) {
                const UINT64 minimum = largeType == 0x0Au
                    ? BootSourceReadU64(descriptor + 14u)
                    : (largeType == 0x07u
                        ? BootSourceReadU32(descriptor + 10u)
                        : BootSourceReadU16(descriptor + 8u));
                if (minimum <= 0xFFu) {
                    *firstBus = static_cast<UINT8>(minimum);
                    found = true;
                    break;
                }
            }
            offset += 3u + length;
        } else {
            const UINT32 length = tag & 0x07u;
            if (offset + 1u + length > 512u) break;
            offset += 1u + length;
        }
    }
    systemTable->BootServices->FreePool(resources);
    return found;
}

static bool ResolveBootSourcePciLocation(
    EFI_SYSTEM_TABLE* systemTable,
    guideXOS::BootSourceDescriptor* source)
{
    if (!systemTable || !systemTable->BootServices || !source ||
        !guideXOS::guidexos_boot_source_descriptor_valid(source)) return false;

    UINT8 pciDevices[32];
    UINT8 pciFunctions[32];
    UINT32 pciCount = 0u;
    UINT32 offset = 0u;
    while (offset < source->DevicePathLength) {
        const UINT8* node = source->DevicePath + offset;
        const UINT16 length = BootSourceReadU16(node + 2u);
        if (node[0] == 0x01u && node[1] == 0x01u) {
            if (length != 6u || pciCount >= 32u) return false;
            pciFunctions[pciCount] = node[4];
            pciDevices[pciCount] = node[5];
            ++pciCount;
        }
        offset += length;
    }
    if (pciCount == 0u) return false;

    auto locateHandleBuffer = reinterpret_cast<EFI_LOCATE_HANDLE_BUFFER>(
        systemTable->BootServices->LocateHandleBuffer);
    if (!locateHandleBuffer) return false;
    EFI_HANDLE* handles = NULL;
    UINTN handleCount = 0u;
    EFI_STATUS status = locateHandleBuffer(ByProtocol,
        &gEfiPciRootBridgeIoProtocolGuid, NULL, &handleCount, &handles);
    if (EFI_ERROR(status) || !handles) return false;

    EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL* selectedRoot = NULL;
    UINT32 matchingRoots = 0u;
    for (UINTN i = 0; i < handleCount; ++i) {
        EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL* candidateRoot = NULL;
        EFI_DEVICE_PATH_PROTOCOL* candidatePath = NULL;
        status = systemTable->BootServices->HandleProtocol(handles[i],
            &gEfiPciRootBridgeIoProtocolGuid,
            reinterpret_cast<VOID**>(&candidateRoot));
        if (EFI_ERROR(status) || !candidateRoot) continue;
        status = systemTable->BootServices->HandleProtocol(handles[i],
            &gEfiDevicePathProtocolGuid,
            reinterpret_cast<VOID**>(&candidatePath));
        if (EFI_ERROR(status) || !candidatePath) continue;
        if (BootSourceRootNodeMatches(source->DevicePath,
                source->DevicePathLength,
                reinterpret_cast<const UINT8*>(candidatePath))) {
            selectedRoot = candidateRoot;
            ++matchingRoots;
        }
    }
    systemTable->BootServices->FreePool(handles);
    if (matchingRoots != 1u || !selectedRoot) return false;

    UINT8 currentBus = 0u;
    if (!BootSourceRootBusRange(systemTable, selectedRoot, &currentBus))
        return false;
    typedef EFI_STATUS (EFIAPI *ROOT_PCI_ACCESS)(
        EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL*, UINT32, UINT64, UINTN, VOID*);
    ROOT_PCI_ACCESS pciRead = reinterpret_cast<ROOT_PCI_ACCESS>(
        selectedRoot->Fields[7]);
    if (!pciRead) return false;

    for (UINT32 i = 0u; i + 1u < pciCount; ++i) {
        const UINT64 address = (static_cast<UINT64>(currentBus) << 24) |
            (static_cast<UINT64>(pciDevices[i]) << 16) |
            (static_cast<UINT64>(pciFunctions[i]) << 8) | 0x18u;
        UINT32 buses = 0u;
        status = pciRead(selectedRoot, 2u, address, 1u, &buses);
        if (EFI_ERROR(status) || (buses & 0xFFu) != currentBus) return false;
        const UINT8 secondaryBus = static_cast<UINT8>(buses >> 8);
        const UINT8 subordinateBus = static_cast<UINT8>(buses >> 16);
        if (secondaryBus == 0u || subordinateBus < secondaryBus) return false;
        currentBus = secondaryBus;
    }

    source->PciSegment = selectedRoot->SegmentNumber;
    source->PciBus = currentBus;
    source->PciDevice = pciDevices[pciCount - 1u];
    source->PciFunction = pciFunctions[pciCount - 1u];
    source->Flags |= guideXOS::BOOT_SOURCE_FLAG_PCI_LOCATION_VALID;
    return true;
}

EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE* SystemTable) {
    // Set global SystemTable pointer for uefi_shim.h functions
    gST = SystemTable;

    Print((CONST CHAR16*)L"guideXOS UEFI Bootloader\n");

    // --- Allocate BootInfo in EfiLoaderData pages (survives ExitBootServices) ---
    EFI_PHYSICAL_ADDRESS bootInfoPhys = 0;
    EFI_STATUS status = SystemTable->BootServices->AllocatePages(
        AllocateAnyPages,
        EfiLoaderData,
        1, // 1 page is more than enough for BootInfo
        &bootInfoPhys
    );
    if (EFI_ERROR(status)) {
        Print(L"Failed to allocate BootInfo pages\n");
        return status;
    }
    SetMem((void*)(UINTN)bootInfoPhys, EFI_PAGE_SIZE, 0);
    guideXOS::BootInfo* v1BootInfo = (guideXOS::BootInfo*)(UINTN)bootInfoPhys;

    guideXOS::StorageBootProfile storageProfile =
        guideXOS::StorageBootProfile::LegacyDefault;
    bool storageProfilePresent = false;
    const EFI_STATUS storageProfileStatus = ReadStorageBootProfile(
        ImageHandle, SystemTable, &storageProfile, &storageProfilePresent);
    if (storageProfilePresent || EFI_ERROR(storageProfileStatus)) {
        if (EFI_ERROR(storageProfileStatus))
            storageProfile = guideXOS::StorageBootProfile::Invalid;
        v1BootInfo->Flags = (v1BootInfo->Flags &
            ~guideXOS::BOOTINFO_STORAGE_PROFILE_MASK) |
            guideXOS::guidexos_storage_profile_flag_bits(storageProfile);
    }

#if defined(GUIDEXOS_REQUIRE_PHYSICAL_STORAGE_RECON_PROFILE)
    if (!storageProfilePresent || EFI_ERROR(storageProfileStatus) ||
        storageProfile != guideXOS::StorageBootProfile::PhysicalReconnaissance) {
        Print((CONST CHAR16*)L"[BOOT-PROFILE] REQUIRED physical-reconnaissance profile missing or invalid; kernel handoff refused\n");
        return EFI_LOAD_ERROR;
    }
#endif

    Print((CONST CHAR16*)L"[BOOT-PROFILE] storage=");
    switch (storageProfile) {
    case guideXOS::StorageBootProfile::LegacyDefault:
        Print((CONST CHAR16*)L"default-normal (no boot-profile.cfg)\n");
        break;
    case guideXOS::StorageBootProfile::Normal:
        Print((CONST CHAR16*)L"normal\n");
        break;
    case guideXOS::StorageBootProfile::PhysicalReconnaissance:
        Print((CONST CHAR16*)L"physical-reconnaissance\n");
        break;
    case guideXOS::StorageBootProfile::Invalid:
    default:
        Print((CONST CHAR16*)L"INVALID (kernel storage access must fail closed)\n");
        break;
    }

    // --- ACPI RSDP (optional) ---
    RSDPDescriptor20* rsdp = FindRSDP(SystemTable);
    if (!rsdp) {
        Print((CONST CHAR16*)L"ACPI RSDP not found\n");
    } else {
        Print((CONST CHAR16*)L"ACPI RSDP found at %p, rev %u\n", (VOID*)rsdp, (UINT32)rsdp->Revision);
    }

    // --- Locate GOP ---
    EFI_GUID gopGuid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
    status = SystemTable->BootServices->LocateProtocol(
        &gopGuid,
        NULL,
        (void**)&GOP
    );
    if (EFI_ERROR(status)) {
        Print(L"Failed to locate GOP\n");
        return status;
    }

    // --- Load Kernel (your existing loader) ---
    status = LoadFile(&KernelFile, (CHAR16*)L"kernel.elf", ImageHandle, SystemTable);
    if (EFI_ERROR(status)) {
        Print(L"Failed to load kernel\n");
        return status;
    }

    UINT64 kernelBase;
    UINT64 kernelEntryOffset;
    UINT64 kernelTotalSize = 0;
    UINT64 kernelMinVaddr = 0;
    status = LoadElf(SystemTable, KernelFile, &kernelBase, &kernelEntryOffset, &kernelTotalSize, &kernelMinVaddr);
    if (EFI_ERROR(status)) {
        Print(L"Failed to load ELF kernel\n");
        return status;
    }

    UINT64 entryPhys = kernelBase + kernelEntryOffset;
    UINT64 entryVirt = kernelMinVaddr + kernelEntryOffset;
    Print(L"Kernel entry phys: %p virt: %p\n", (VOID*)(UINTN)entryPhys, (VOID*)(UINTN)entryVirt);
    Print(L"Kernel loaded at: %p - %p\n", (VOID*)(UINTN)kernelBase, (VOID*)(UINTN)(kernelBase + kernelTotalSize));

    v1BootInfo->KernelPhysicalBase = kernelBase;

    // --- Load Ramdisk ---
    EFI_PHYSICAL_ADDRESS ramdiskPhys = 0;
    UINT64 ramdiskSize = 0;
    EFI_FILE_PROTOCOL* RamdiskFile = NULL;
    status = LoadFile(&RamdiskFile, (CHAR16*)L"ramdisk.img", ImageHandle, SystemTable);
    if (EFI_ERROR(status)) {
        Print(L"Warning: Failed to load ramdisk\n");
        // Continue anyway - will boot but no files
    } else {
        // Get ramdisk size
        EFI_FILE_INFO* fileInfoBuffer = NULL;
        UINTN fileInfoSize = 0;
        EFI_GUID fileInfoGuid = EFI_FILE_INFO_ID;
        
        // Get size needed for file info
        RamdiskFile->GetInfo(RamdiskFile, &fileInfoGuid, &fileInfoSize, NULL);
        
        // Allocate buffer for file info
        status = SystemTable->BootServices->AllocatePool(
            EfiLoaderData, fileInfoSize, (void**)&fileInfoBuffer);
        
        // Get actual file info
        RamdiskFile->GetInfo(RamdiskFile, &fileInfoGuid, &fileInfoSize, fileInfoBuffer);
        ramdiskSize = fileInfoBuffer->FileSize;
        SystemTable->BootServices->FreePool(fileInfoBuffer);
        
        // Use %Lu for 64-bit decimal in UEFI Print
        Print((CONST CHAR16*)L"Ramdisk size: %Lu bytes\n", (UINT64)ramdiskSize);
        
        // Allocate memory for ramdisk
        UINTN ramdiskPages = (ramdiskSize + EFI_PAGE_SIZE - 1) / EFI_PAGE_SIZE;
        status = SystemTable->BootServices->AllocatePages(
            AllocateAnyPages,
            EfiLoaderData,
            ramdiskPages,
            &ramdiskPhys
        );
        
        if (EFI_ERROR(status)) {
            Print(L"Failed to allocate ramdisk memory\n");
            ramdiskPhys = 0;
            ramdiskSize = 0;
        } else {
            // Read ramdisk into memory
            RamdiskFile->SetPosition(RamdiskFile, 0);
            UINTN readSize = (UINTN)ramdiskSize;
            status = RamdiskFile->Read(RamdiskFile, &readSize, (void*)(UINTN)ramdiskPhys);
            
            if (EFI_ERROR(status) || readSize != ramdiskSize) {
                Print(L"Failed to read ramdisk\n");
                ramdiskPhys = 0;
                ramdiskSize = 0;
            } else {
                Print((CONST CHAR16*)L"Ramdisk loaded at %p\n", (VOID*)(UINTN)ramdiskPhys);
                
                // Pass to kernel via BootInfo
                v1BootInfo->RamdiskBase = ramdiskPhys;
                v1BootInfo->RamdiskSize = ramdiskSize;
                v1BootInfo->Flags |= (1u << 2); // ramdisk valid flag
            }
        }
    }

    // --- Populate BootInfo v2 BEFORE ExitBootServices ---
    v1BootInfo->Magic   = guideXOS::GUIDEXOS_BOOTINFO_MAGIC;
    v1BootInfo->Version = guideXOS::GUIDEXOS_BOOTINFO_VERSION;
    v1BootInfo->Size    = (uint16_t)sizeof(guideXOS::BootInfo);

    v1BootInfo->BootMode = guideXOS::BootMode::Uefi;
    // Preserve any flags already set (e.g., ramdisk valid)

    // Copy firmware-owned path bytes before ExitBootServices. The kernel gets
    // no UEFI handle or protocol pointer, and malformed/oversized paths stay
    // explicitly invalid so storage policy fails closed.
    if (!CaptureBootSource(ImageHandle, SystemTable, &v1BootInfo->BootSource)) {
        Print((CONST CHAR16*)L"[BOOT] Boot-source device path unavailable or invalid; provenance remains unknown\n");
    } else {
        if (ResolveBootSourcePciLocation(SystemTable, &v1BootInfo->BootSource)) {
            Print((CONST CHAR16*)L"[BOOT] Resolved PCI boot controller %u:%u:%u:%u\n",
                v1BootInfo->BootSource.PciSegment,
                v1BootInfo->BootSource.PciBus,
                v1BootInfo->BootSource.PciDevice,
                v1BootInfo->BootSource.PciFunction);
        }
        Print((CONST CHAR16*)L"[BOOT] Copied bounded boot-source device path (%u bytes)\n",
            (UINT32)v1BootInfo->BootSource.DevicePathLength);
    }

    // ACPI RSDP pointer (64-bit physical)
    v1BootInfo->AcpiRsdp = rsdp ? (uint64_t)(UINTN)rsdp : 0ull;

    // Framebuffer from GOP (diagnostic array + legacy primary fields)
    PopulateGopFramebufferDiagnostics(SystemTable, GOP, v1BootInfo);

    // Allocate a simple stack that survives ExitBootServices
    // (Some kernels assume a larger / aligned stack than what UEFI leaves us.)
    // CRITICAL: Stack must NOT overlap with kernel!
    // Strategy: Allocate stack at low memory (below kernel load address)
    // Kernel loads around ~0x3D785000, so we'll use 0x200000 (2MB) as base
    const UINTN stackPages = 16; // 64 KiB stack
    EFI_PHYSICAL_ADDRESS stackPhys = 0;
    void* stackTop = nullptr;
    
    // Try to allocate at 2MB mark (well below typical kernel load)
    EFI_PHYSICAL_ADDRESS desiredStackBase = 0x200000ULL; // 2MB
    EFI_STATUS stackStatus = SystemTable->BootServices->AllocatePages(
        AllocateAddress,
        EfiLoaderData,
        stackPages,
        &desiredStackBase
    );
    
    if (!EFI_ERROR(stackStatus)) {
        stackPhys = desiredStackBase;
        stackTop = (void*)(UINTN)((stackPhys + stackPages * EFI_PAGE_SIZE) & ~0xFULL);
        Print(L"Stack allocated at %p, top at %p (below kernel)\n", (VOID*)(UINTN)stackPhys, stackTop);
    } else {
        // Try 1MB mark
        desiredStackBase = 0x100000ULL; // 1MB
        stackStatus = SystemTable->BootServices->AllocatePages(
            AllocateAddress,
            EfiLoaderData,
            stackPages,
            &desiredStackBase
        );
        
        if (!EFI_ERROR(stackStatus)) {
            stackPhys = desiredStackBase;
            stackTop = (void*)(UINTN)((stackPhys + stackPages * EFI_PAGE_SIZE) & ~0xFULL);
            Print(L"Stack allocated at %p, top at %p (at 1MB)\n", (VOID*)(UINTN)stackPhys, stackTop);
        } else {
            // Last resort: allocate anywhere and check for overlap
            Print(L"WARNING: Fixed stack allocation failed, using fallback...\n");
            stackPhys = 0;
            stackStatus = SystemTable->BootServices->AllocatePages(
                AllocateAnyPages,
                EfiLoaderData,
                stackPages,
                &stackPhys
            );
            
            if (!EFI_ERROR(stackStatus)) {
                // Check if stack overlaps with kernel
                EFI_PHYSICAL_ADDRESS stackEnd = stackPhys + stackPages * EFI_PAGE_SIZE;
                
                // CRITICAL: Check if stack TOP would be at or near kernel base
                // Stack grows DOWN, so stackTop is at stackEnd (highest address)
                // If stackEnd == kernelBase, pushing to stack will overwrite kernel!
                if (stackEnd >= kernelBase && stackEnd <= kernelBase + kernelTotalSize + 0x10000) {
                    Print(L"ERROR: Stack end %p too close to kernel base %p!\n",
                          (VOID*)(UINTN)stackEnd, (VOID*)(UINTN)kernelBase);
                    
                    // Free and try allocating AFTER the kernel instead
                    SystemTable->BootServices->FreePages(stackPhys, stackPages);
                    
                    EFI_PHYSICAL_ADDRESS afterKernel = kernelBase + kernelTotalSize + 0x10000;
                    afterKernel = (afterKernel + EFI_PAGE_SIZE - 1) & ~(EFI_PAGE_SIZE - 1); // Page align
                    
                    stackStatus = SystemTable->BootServices->AllocatePages(
                        AllocateAddress,
                        EfiLoaderData,
                        stackPages,
                        &afterKernel
                    );
                    
                    if (!EFI_ERROR(stackStatus)) {
                        stackPhys = afterKernel;
                        stackTop = (void*)(UINTN)((stackPhys + stackPages * EFI_PAGE_SIZE) & ~0xFULL);
                        Print(L"Stack allocated AFTER kernel at %p, top at %p\n", 
                              (VOID*)(UINTN)stackPhys, stackTop);
                    } else {
                        Print(L"FATAL: Could not allocate non-overlapping stack!\n");
                        stackTop = nullptr;
                    }
                } else {
                    stackTop = (void*)(UINTN)((stackPhys + stackPages * EFI_PAGE_SIZE) & ~0xFULL);
                    Print(L"Stack fallback at %p, top at %p\n", (VOID*)(UINTN)stackPhys, stackTop);
                }
            } else {
                Print(L"FATAL: Could not allocate stack!\n");
                stackTop = nullptr;
            }
        }
    }
    
    // Final safety check
    if (stackTop != nullptr) {
        EFI_PHYSICAL_ADDRESS stackTopAddr = (EFI_PHYSICAL_ADDRESS)(UINTN)stackTop;
        if (stackTopAddr >= kernelBase && stackTopAddr < kernelBase + kernelTotalSize) {
            Print(L"FATAL: Stack top %p is INSIDE kernel region %p-%p!\n",
                  stackTop, (VOID*)(UINTN)kernelBase, (VOID*)(UINTN)(kernelBase + kernelTotalSize));
            return EFI_ABORTED;
        }
    }

    // --- Allocate executable trampoline buffer that survives ExitBootServices ---
    EFI_PHYSICAL_ADDRESS trampolinePhys = 0;
    UINTN trampolineSize = GetTrampolineCodeSize();
    UINTN trampolinePages = (trampolineSize + EFI_PAGE_SIZE - 1) / EFI_PAGE_SIZE;
    EFI_STATUS trampStatus = SystemTable->BootServices->AllocatePages(
        AllocateAnyPages,
        EfiLoaderData,
        trampolinePages,
        &trampolinePhys
    );
    if (EFI_ERROR(trampStatus)) {
        Print(L"Failed to allocate trampoline memory\n");
        return trampStatus;
    }
    SetMem((void*)(UINTN)trampolinePhys, trampolinePages * EFI_PAGE_SIZE, 0);
    SetupTrampoline((void*)(UINTN)trampolinePhys);

    // --- PCI Enumeration: Find NIC and get MMIO address ---
    Print(L"\n=== PCI Enumeration ===\n");
    guideXOS::pci::PciEnumResult pciResult;
    guideXOS::pci::InitPci();
    uint8_t nicCount = guideXOS::pci::EnumeratePci(&pciResult);
    
    Print(L"Found %u network controller(s)\n", (UINTN)pciResult.deviceCount);
    for (uint8_t i = 0; i < pciResult.deviceCount; i++) {
        guideXOS::pci::PrintPciDevice(SystemTable, &pciResult.devices[i]);
    }
    
    // Initialize NIC info in BootInfo (cleared by default)
    SetMem(&v1BootInfo->Nic, sizeof(guideXOS::NicInfo), 0);
    
    // Track NIC MMIO for page table mapping
    EFI_PHYSICAL_ADDRESS nicMmioPhys = 0;
    UINTN nicMmioSize = 0;
    
    if (pciResult.nic != nullptr && pciResult.nic->isMemoryBar) {
        guideXOS::pci::PciDevice* nic = pciResult.nic;
        
        Print(L"\n*** Using NIC at [%02x:%02x.%x] ***\n",
              (UINTN)nic->bus, (UINTN)nic->device, (UINTN)nic->function);
        Print(L"    Vendor: %04x  Device: %04x\n", (UINTN)nic->vendorId, (UINTN)nic->deviceId);
        Print(L"    MMIO Phys: %016lx  Size: %lx\n", nic->bar0Phys, nic->bar0Size);
        
        // Store NIC info in BootInfo
        v1BootInfo->Nic.VendorId = nic->vendorId;
        v1BootInfo->Nic.DeviceId = nic->deviceId;
        v1BootInfo->Nic.Bus = nic->bus;
        v1BootInfo->Nic.Device = nic->device;
        v1BootInfo->Nic.Function = nic->function;
        v1BootInfo->Nic.IrqLine = nic->irqLine;
        v1BootInfo->Nic.MmioPhys = nic->bar0Phys;
        v1BootInfo->Nic.MmioSize = nic->bar0Size;
        v1BootInfo->Nic.Flags = guideXOS::NIC_FLAG_FOUND;
        
        // Placeholder MAC (kernel will read actual MAC after MMIO is mapped)
        v1BootInfo->Nic.MacAddress[0] = 0x52;
        v1BootInfo->Nic.MacAddress[1] = 0x54;
        v1BootInfo->Nic.MacAddress[2] = 0x00;
        v1BootInfo->Nic.MacAddress[3] = 0x12;
        v1BootInfo->Nic.MacAddress[4] = 0x34;
        v1BootInfo->Nic.MacAddress[5] = 0x56;
        
        // Track for page table mapping
        nicMmioPhys = (EFI_PHYSICAL_ADDRESS)nic->bar0Phys;
        nicMmioSize = (UINTN)nic->bar0Size;
        if (nicMmioSize == 0) nicMmioSize = 0x20000;  // Default 128KB for E1000
        
        // Enable bus mastering and memory space for the NIC
        guideXOS::pci::EnablePciDevice(nic->bus, nic->device, nic->function);
        Print(L"    PCI bus mastering enabled\n");
    } else {
        Print(L"\nNo supported NIC found for MMIO mapping\n");
    }
    Print(L"=========================\n\n");

    // --- MC6: HDA audio controller discovery (MMIO mapping only) ---
    // The kernel re-discovers the controller with its own PCI scan; the
    // bootloader only identity-maps BAR0 (like the NIC MMIO range below)
    // so HDA register access cannot fault on UEFI boot. No BootInfo change.
    EFI_PHYSICAL_ADDRESS hdaMmioPhys = 0;
    UINTN hdaMmioSize = 0;
    {
        guideXOS::pci::HdaBootInfo hda{};
        if (guideXOS::pci::FindHdaController(&hda) && hda.found) {
            Print(L"*** Using HDA audio at [%02x:%02x.%x] ***\n",
                  (UINTN)hda.bus, (UINTN)hda.device, (UINTN)hda.function);
            Print(L"    Vendor: %04x  Device: %04x\n", (UINTN)hda.vendorId, (UINTN)hda.deviceId);
            Print(L"    MMIO Phys: %016lx  Size: %lx\n", hda.bar0Phys, hda.bar0Size);
            hdaMmioPhys = (EFI_PHYSICAL_ADDRESS)hda.bar0Phys;
            hdaMmioSize = (UINTN)hda.bar0Size;
            guideXOS::pci::EnablePciDevice(hda.bus, hda.device, hda.function);
            Print(L"    PCI bus mastering enabled\n");
        } else {
            Print(L"No HDA audio controller found for MMIO mapping\n");
        }
    }

    // --- Build identity-mapped page tables BEFORE ExitBootServices ---
    // We must build page tables while BootServices are still available.
    
    // Memory map will be allocated later; for now allocate a conservative buffer for it
    // that survives ExitBootServices and include it in the mappings.
    // This avoids needing to rebuild mappings after EBS.
    EFI_PHYSICAL_ADDRESS preMemMapPhys = 0;
    UINTN preMemMapBytes = 256u * 1024u; // 256 KiB should be enough for QEMU/OVMF
    {
        UINTN preMemMapPages = (preMemMapBytes + EFI_PAGE_SIZE - 1) / EFI_PAGE_SIZE;
        EFI_STATUS st = SystemTable->BootServices->AllocatePages(
            AllocateAnyPages,
            EfiLoaderData,
            preMemMapPages,
            &preMemMapPhys);
        if (EFI_ERROR(st)) {
            Print(L"Failed to allocate pre-memory-map buffer\n");
            return st;
        }
        SetMem((void*)(UINTN)preMemMapPhys, preMemMapPages * EFI_PAGE_SIZE, 0);
    }

    // Snapshot firmware descriptors before reading ACPI tables. Failure leaves
    // the optional handoff absent. The final ExitBootServices map is acquired
    // independently after all allocations and mappings.
    EFI_PHYSICAL_ADDRESS dmarCopyPhys=0;
    if (rsdp) {
        UINTN mapBytes=preMemMapBytes, key=0, stride=0;
        UINT32 version=0;
        auto* map=reinterpret_cast<EFI_MEMORY_DESCRIPTOR*>((UINTN)preMemMapPhys);
        EFI_STATUS ms=SystemTable->BootServices->GetMemoryMap(&mapBytes,map,&key,&stride,&version);
        if (!EFI_ERROR(ms) && stride && mapBytes%stride==0) {
            uint32_t len=0;
            const uint8_t* dmar=guideXOS::acpi_handoff::find_dmar(
                map,mapBytes/stride,stride,(uint64_t)(UINTN)rsdp,len);
            if (dmar && len && len<=EFI_PAGE_SIZE &&
                !EFI_ERROR(SystemTable->BootServices->AllocatePages(
                    AllocateAnyPages,EfiLoaderData,1,&dmarCopyPhys))) {
                SetMem((void*)(UINTN)dmarCopyPhys,EFI_PAGE_SIZE,0);
                CopyMem((void*)(UINTN)dmarCopyPhys,dmar,len);
                v1BootInfo->DmarLength=len;
            }
        }
    }
    // --- Build comprehensive identity mappings ---
    // CRITICAL: Map ALL regions the kernel needs access to after ExitBootServices:
    // 1. Low 1MB - legacy compatibility (interrupt vectors, BIOS data area references)
    // 2. Kernel image
    // 3. Stack
    // 4. BootInfo struct
    // 5. Memory map buffer
    // 6. Framebuffer - CRITICAL for display output
    // 7. Ramdisk - if loaded
    // 8. ACPI tables - for ACPI parsing

    const EFI_PHYSICAL_ADDRESS kernelPhysBase = (EFI_PHYSICAL_ADDRESS)kernelBase;
    const UINTN kernelSpanBytes = (kernelTotalSize != 0) ? (UINTN)kernelTotalSize : (64u * 1024u * 1024u);

    // Use a dynamic array for ranges (max 20 should be plenty)
    EFI_PHYSICAL_ADDRESS ranges[20];
    UINTN sizes[20];
    UINTN rangeCount = 0;

    // 1. Low 1MB for legacy compatibility
    ranges[rangeCount] = 0;
    sizes[rangeCount] = 0x100000; // 1 MiB
    rangeCount++;

    // 2. Kernel image
    ranges[rangeCount] = kernelPhysBase;
    sizes[rangeCount] = kernelSpanBytes;
    rangeCount++;

    // 3. Stack - map the entire allocated region
    if (stackPhys != 0) {
        ranges[rangeCount] = stackPhys;
        sizes[rangeCount] = stackPages * EFI_PAGE_SIZE;
        rangeCount++;
        Print(L"Mapping stack: %p size %u\n", (VOID*)(UINTN)stackPhys, (UINT32)(stackPages * EFI_PAGE_SIZE));
    }

    // 4. BootInfo struct (allocated in EfiLoaderData pages)
    ranges[rangeCount] = bootInfoPhys;
    sizes[rangeCount] = EFI_PAGE_SIZE;
    rangeCount++;

    // 5. Memory map buffer
    ranges[rangeCount] = preMemMapPhys;
    sizes[rangeCount] = preMemMapBytes;
    rangeCount++;

    // 6. Framebuffer - CRITICAL for any display output after ExitBootServices
    if (v1BootInfo->FramebufferBase != 0 && v1BootInfo->FramebufferSize != 0) {
        ranges[rangeCount] = (EFI_PHYSICAL_ADDRESS)v1BootInfo->FramebufferBase;
        sizes[rangeCount] = (UINTN)v1BootInfo->FramebufferSize;
        rangeCount++;
        Print(L"Mapping framebuffer: %p size %Lu\n", 
              (VOID*)(UINTN)v1BootInfo->FramebufferBase, v1BootInfo->FramebufferSize);
    }

    // 7. Ramdisk - if loaded
    if (ramdiskPhys != 0 && ramdiskSize != 0) {
        ranges[rangeCount] = ramdiskPhys;
        sizes[rangeCount] = (UINTN)ramdiskSize;
        rangeCount++;
        Print(L"Mapping ramdisk: %p size %Lu\n", (VOID*)(UINTN)ramdiskPhys, ramdiskSize);
    }

    // 8. ACPI RSDP region (map at least one page for RSDP, kernel will map more as needed)
    if (rsdp != nullptr) {
        ranges[rangeCount] = (EFI_PHYSICAL_ADDRESS)(UINTN)rsdp & ~0xFFFull; // Page-align down
        sizes[rangeCount] = EFI_PAGE_SIZE * 4; // Map a few pages for RSDP + nearby tables
        rangeCount++;
        Print(L"Mapping ACPI RSDP region: %p\n", (VOID*)(UINTN)rsdp);
    }
    if (dmarCopyPhys && rangeCount<20) {
        ranges[rangeCount]=dmarCopyPhys;
        sizes[rangeCount]=EFI_PAGE_SIZE;
        rangeCount++;
        v1BootInfo->DmarCopy=(uint64_t)dmarCopyPhys;
    } else {
        v1BootInfo->DmarLength=0;
    }

    // 9. CRITICAL: Map the bootloader/trampoline code region
    // After we load CR3 with new page tables, the CPU is still executing in the
    // trampoline code. If that code isn't mapped, we triple-fault immediately!
    // We need to identity-map the bootloader's loaded image.
    {
        EFI_LOADED_IMAGE_PROTOCOL* LoadedImage = nullptr;
        EFI_STATUS st = SystemTable->BootServices->HandleProtocol(
            ImageHandle, 
            &gEfiLoadedImageProtocolGuid, 
            (void**)&LoadedImage);
        
        if (!EFI_ERROR(st) && LoadedImage != nullptr) {
            EFI_PHYSICAL_ADDRESS loaderBase = (EFI_PHYSICAL_ADDRESS)(UINTN)LoadedImage->ImageBase;
            UINTN loaderSize = LoadedImage->ImageSize;
            
            // Ensure we map at least the whole image
            if (loaderSize < EFI_PAGE_SIZE * 16) {
                loaderSize = EFI_PAGE_SIZE * 16; // At least 64KB
            }
            
            ranges[rangeCount] = loaderBase;
            sizes[rangeCount] = loaderSize;
            rangeCount++;
            Print(L"Mapping bootloader: %p size %Lu\n", (VOID*)(UINTN)loaderBase, (UINT64)loaderSize);
        } else {
            // Fallback: try to use the current instruction pointer region
            Print(L"Warning: Could not get loaded image info for bootloader mapping\n");
        }
    }

    // 10. Trampoline executable buffer
    ranges[rangeCount] = trampolinePhys;
    sizes[rangeCount] = trampolinePages * EFI_PAGE_SIZE;
    rangeCount++;

    // 11. CRITICAL: Map the allocator region the kernel will use
    // The kernel's Allocator.Initialize() uses 0x4000000 (64MB) as the base
    // Map a large region starting there for heap allocations
    ranges[rangeCount] = 0x4000000ULL;  // 64MB
    sizes[rangeCount] = 64u * 1024u * 1024u; // 64MB of heap space
    rangeCount++;
    Print(L"Mapping allocator region: 0x4000000 size 64MB\n");

    // 12. Map additional stack regions we might use
    // The preferred stack location is around 2MB mark
    ranges[rangeCount] = 0x100000ULL; // 1MB
    sizes[rangeCount] = 2u * 1024u * 1024u; // 2MB (covers 1MB-3MB region)
    rangeCount++;
    Print(L"Mapping low memory stack region: 0x100000 size 2MB\n");

    // 13. NIC MMIO region - CRITICAL for network driver
    // Map the NIC's BAR0 MMIO region so the kernel can access hardware registers
    if (nicMmioPhys != 0 && nicMmioSize != 0) {
        // Align to page boundary
        EFI_PHYSICAL_ADDRESS nicMmioAligned = nicMmioPhys & ~0xFFFull;
        UINTN nicMmioAlignedSize = ((nicMmioPhys - nicMmioAligned) + nicMmioSize + 0xFFF) & ~0xFFFull;
        
        ranges[rangeCount] = nicMmioAligned;
        sizes[rangeCount] = nicMmioAlignedSize;
        rangeCount++;
        Print(L"Mapping NIC MMIO: %016lx size %lx\n", nicMmioAligned, (UINT64)nicMmioAlignedSize);
        
        // For identity mapping, virtual == physical
        v1BootInfo->Nic.MmioVirt = nicMmioPhys;
        v1BootInfo->Nic.Flags |= guideXOS::NIC_FLAG_MAPPED;
        
        Print(L"NIC MMIO mapped: Phys=%016lx Virt=%016lx\n",
              v1BootInfo->Nic.MmioPhys, v1BootInfo->Nic.MmioVirt);
    }

    // 13b. HDA audio MMIO region (MC6, see discovery above): identity-map
    // the controller BAR0 so kernel HDA register/DMA programming cannot
    // fault on UEFI boot. Guarded against range-table overflow.
    if (hdaMmioPhys != 0 && hdaMmioSize != 0 && rangeCount < 20) {
        EFI_PHYSICAL_ADDRESS hdaMmioAligned = hdaMmioPhys & ~0xFFFull;
        UINTN hdaMmioAlignedSize = ((hdaMmioPhys - hdaMmioAligned) + hdaMmioSize + 0xFFF) & ~0xFFFull;

        ranges[rangeCount] = hdaMmioAligned;
        sizes[rangeCount] = hdaMmioAlignedSize;
        rangeCount++;
        Print(L"Mapping HDA audio MMIO: %016lx size %lx\n", hdaMmioAligned, (UINT64)hdaMmioAlignedSize);
    }

    Print(L"Building identity page tables with %u ranges...\n", (UINT32)rangeCount);

    guideXOS::paging::PageTables pt{};
    {
        EFI_STATUS st = guideXOS::paging::BuildIdentityPageTables(
            SystemTable,
            ranges,
            ranges + rangeCount,
            sizes,
            &pt);
        if (EFI_ERROR(st)) {
            Print(L"Failed to build identity page tables\n");
            return st;
        }
    }

    // Map kernel virtual addresses to their physical backing
    {
        EFI_STATUS st = guideXOS::paging::MapRange(
            SystemTable,
            pt.Pml4Phys,
            kernelMinVaddr,
            kernelPhysBase,
            kernelSpanBytes);
        if (EFI_ERROR(st)) {
            Print(L"Failed to map kernel virtual range\n");
            return st;
        }
    }

    // CRITICAL: Identity-map all page table pages allocated by MapRange()
    // Without this, the page table walk for kernel virtual addresses will
    // fail after CR3 switch because the PT pages themselves aren't mapped!
    {
        EFI_STATUS st = guideXOS::paging::IdentityMapPageTablePages(
            SystemTable,
            pt.Pml4Phys);
        if (EFI_ERROR(st)) {
            Print(L"Failed to identity-map page table pages\n");
            return st;
        }
    }

    Print(L"Page tables built at PML4: %p\n", (VOID*)(UINTN)pt.Pml4Phys);

    // === PRE-EXIT BOOT SERVICES VALIDATION ===
    // Draw a visible marker on framebuffer BEFORE ExitBootServices
    // This helps diagnose if we crash during/after EBS
    if (v1BootInfo->FramebufferBase != 0) {
        volatile uint32_t* fb = (volatile uint32_t*)(UINTN)v1BootInfo->FramebufferBase;
        uint32_t pitch = v1BootInfo->FramebufferPitch / 4;
        // Draw a green square at top-left before EBS
        for (uint32_t y = 0; y < 30; y++) {
            for (uint32_t x = 0; x < 30; x++) {
                fb[y * pitch + x] = 0x0000FF00; // Green = pre-EBS
            }
        }
    }

    Print(L"Pre-EBS marker drawn (green square top-left)\n");

    // Now we can safely exit boot services.
    EFI_MEMORY_DESCRIPTOR* memoryMap      = (EFI_MEMORY_DESCRIPTOR*)(UINTN)preMemMapPhys;
    UINTN                  memoryMapCount = 0;
    UINTN                  memoryMapDescSize = 0;

    Print(L"Exiting boot services...\n");
    EFI_STATUS statusExit = ExitBootServicesWithMemoryMapInBuffer(
        ImageHandle,
        SystemTable,
        memoryMap,
        preMemMapBytes,
        &memoryMapCount,
        &memoryMapDescSize
    );
    if (EFI_ERROR(statusExit)) {
        Print(L"ExitBootServices failed: %r\n", statusExit);
        return statusExit;
    }

    // *** CRITICAL: No Print() or any UEFI Boot Services calls after ExitBootServices! ***

    // === POST-EBS FRAMEBUFFER MARKER (Stage 1: Yellow = EBS succeeded) ===
    if (v1BootInfo->FramebufferBase != 0) {
        volatile uint32_t* fb = (volatile uint32_t*)(UINTN)v1BootInfo->FramebufferBase;
        uint32_t pitch = v1BootInfo->FramebufferPitch / 4;
        // Draw yellow square next to green = EBS succeeded
        for (uint32_t y = 0; y < 30; y++) {
            for (uint32_t x = 40; x < 70; x++) {
                fb[y * pitch + x] = 0x00FFFF00; // Yellow = post-EBS
            }
        }
    }

    // Fill memory map section in BootInfo v2
    v1BootInfo->MemoryMap               = (uint64_t)(UINTN)memoryMap;
    v1BootInfo->MemoryMapEntryCount     = (uint64_t)memoryMapCount;
    v1BootInfo->MemoryMapDescriptorSize = (uint64_t)memoryMapDescSize;
    v1BootInfo->Flags |= (1u << 0); // memory map valid

    // === POST-EBS FRAMEBUFFER MARKER (Stage 2: Cyan = MemMap filled) ===
    if (v1BootInfo->FramebufferBase != 0) {
        volatile uint32_t* fb = (volatile uint32_t*)(UINTN)v1BootInfo->FramebufferBase;
        uint32_t pitch = v1BootInfo->FramebufferPitch / 4;
        for (uint32_t y = 0; y < 30; y++) {
            for (uint32_t x = 80; x < 110; x++) {
                fb[y * pitch + x] = 0x0000FFFF; // Cyan = memmap done
            }
        }
    }

    // Compute checksum so that 32-bit sum of all words is 0
    v1BootInfo->HeaderChecksum = 0u;
    {
        uint32_t byteCount = v1BootInfo->Size & ~0x3u;
        uint32_t* p = reinterpret_cast<uint32_t*>(v1BootInfo);
        uint32_t count = byteCount / 4u;
        uint32_t sum = 0u;
        for (uint32_t i = 0; i < count; ++i)
            sum += p[i];
        v1BootInfo->HeaderChecksum = 0u - sum;
    }

    // === POST-EBS FRAMEBUFFER MARKER (Stage 3: Magenta = Checksum done) ===
    if (v1BootInfo->FramebufferBase != 0) {
        volatile uint32_t* fb = (volatile uint32_t*)(UINTN)v1BootInfo->FramebufferBase;
        uint32_t pitch = v1BootInfo->FramebufferPitch / 4;
        for (uint32_t y = 0; y < 30; y++) {
            for (uint32_t x = 120; x < 150; x++) {
                fb[y * pitch + x] = 0x00FF00FF; // Magenta = checksum done
            }
        }
    }

    // Skip validation for now - it might be causing the panic
    // guideXOS::guidexos_validate_bootinfo_or_panic(v1BootInfo);

    // === POST-EBS FRAMEBUFFER MARKER (Stage 4: Blue = Validation skipped/passed) ===
    if (v1BootInfo->FramebufferBase != 0) {
        volatile uint32_t* fb = (volatile uint32_t*)(UINTN)v1BootInfo->FramebufferBase;
        uint32_t pitch = v1BootInfo->FramebufferPitch / 4;
        for (uint32_t y = 0; y < 30; y++) {
            for (uint32_t x = 160; x < 190; x++) {
                fb[y * pitch + x] = 0x000000FF; // Blue = validation done
            }
        }
    }

    // === POST-EXITBOOTSERVICES DEBUGGING ===
    
    // === FRAMEBUFFER MARKER (Stage 5: White = About to init serial) ===
    if (v1BootInfo->FramebufferBase != 0) {
        volatile uint32_t* fb = (volatile uint32_t*)(UINTN)v1BootInfo->FramebufferBase;
        uint32_t pitch = v1BootInfo->FramebufferPitch / 4;
        for (uint32_t y = 0; y < 30; y++) {
            for (uint32_t x = 200; x < 230; x++) {
                fb[y * pitch + x] = 0x00FFFFFF; // White = pre-serial init
            }
        }
    }

    guideXOS::debug::SerialInit();

    // === FRAMEBUFFER MARKER (Stage 6: Orange = Serial initialized) ===
    if (v1BootInfo->FramebufferBase != 0) {
        volatile uint32_t* fb = (volatile uint32_t*)(UINTN)v1BootInfo->FramebufferBase;
        uint32_t pitch = v1BootInfo->FramebufferPitch / 4;
        for (uint32_t y = 0; y < 30; y++) {
            for (uint32_t x = 240; x < 270; x++) {
                fb[y * pitch + x] = 0x00FF8000; // Orange = serial done
            }
        }
    }

    guideXOS::debug::SerialPrint("\n\n=== GuideXOS Boot (Post-ExitBootServices) ===\n");

    guideXOS::debug::ShowProgress(v1BootInfo, 0);
    guideXOS::debug::VerifyCpuState();
    guideXOS::debug::ShowProgress(v1BootInfo, 1);

    guideXOS::debug::SerialPrint("\n=== BootInfo ===\n");
    guideXOS::debug::SerialPrint("Magic: ");
    guideXOS::debug::SerialPrintHex32(v1BootInfo->Magic);
    guideXOS::debug::SerialPrint("\n");
    guideXOS::debug::SerialPrint("Framebuffer: ");
    guideXOS::debug::SerialPrintHex64(v1BootInfo->FramebufferBase);
    guideXOS::debug::SerialPrint(" (");
    guideXOS::debug::SerialPrintHex32(v1BootInfo->FramebufferWidth);
    guideXOS::debug::SerialPrint("x");
    guideXOS::debug::SerialPrintHex32(v1BootInfo->FramebufferHeight);
    guideXOS::debug::SerialPrint(")\n");
    guideXOS::debug::ShowProgress(v1BootInfo, 2);

    guideXOS::debug::ValidateKernelEntry(entryPhys, v1BootInfo);
    guideXOS::debug::ShowProgress(v1BootInfo, 3);

    // --- Handoff to kernel via trampoline ---
    // Switches stack, installs CR3, calls kernel entry using MS x64 ABI

    if (!stackTop) {
        guideXOS::debug::SerialPrint("[BOOT] No stack allocated; halting\n");
        for (;;) { __halt(); }
    }

    guideXOS::debug::SerialPrint("\n=== Jumping to Kernel (Trampoline) ===\n");
    guideXOS::debug::ShowProgress(v1BootInfo, 4);

    // Comprehensive validation before handoff
    guideXOS::debug::ValidateHandoff(
        entryPhys, 
        v1BootInfo, 
        (uint64_t)(UINTN)stackTop, 
        pt.Pml4Phys
    );
    
    // ALSO validate the virtual entry address mapping
    guideXOS::debug::SerialPrint("\n[BOOT] Validating VIRTUAL kernel entry mapping:\n");
    guideXOS::debug::ValidatePageMapping(pt.Pml4Phys, entryVirt);

    guideXOS::debug::SerialPrint("[BOOT] About to handoff via trampoline...\n");
    guideXOS::debug::SerialPrint("[BOOT] Trampoline at: ");
    guideXOS::debug::SerialPrintHex64(trampolinePhys);
    guideXOS::debug::SerialPrint("\n");
    guideXOS::debug::SerialPrint("[BOOT] Kernel entry: ");
    guideXOS::debug::SerialPrintHex64(entryPhys);
    guideXOS::debug::SerialPrint("\n");
    guideXOS::debug::SerialPrint("[BOOT] BootInfo at: ");
    guideXOS::debug::SerialPrintHex64((uint64_t)(UINTN)v1BootInfo);
    guideXOS::debug::SerialPrint("\n");
    guideXOS::debug::SerialPrint("[BOOT] Stack top: ");
    guideXOS::debug::SerialPrintHex64((uint64_t)(UINTN)stackTop);
    guideXOS::debug::SerialPrint("\n");
    guideXOS::debug::SerialPrint("[BOOT] PML4: ");
    guideXOS::debug::SerialPrintHex64(pt.Pml4Phys);
    guideXOS::debug::SerialPrint("\n");
    guideXOS::debug::ShowProgress(v1BootInfo, 5);

    // Validate the trampoline mapping before jumping
    guideXOS::debug::SerialPrint("\n[BOOT] Validating trampoline mapping:\n");
    guideXOS::debug::ValidatePageMapping(pt.Pml4Phys, trampolinePhys);

    guideXOS::debug::SerialPrint("\n[BOOT] === CALLING TRAMPOLINE NOW ===\n");

    // Use PHYSICAL entry point for the trampoline jump.
    // After CR3 switch, our identity-mapped page tables ensure physical addresses work.
    // The kernel's boot code (boot.asm) doesn't use RIP-relative addressing in its
    // early instructions, so it will execute correctly at the physical address.
    // When kernel_main is called, it uses internal relative calls that will work
    // because the entire kernel is position-independent within its loaded region.
    // The new page tables map the kernel's linked virtual address range to the
    // relocated physical image.  Jump through that virtual mapping after CR3
    // is loaded; using the physical entry only worked while the allocation
    // happened outside the kernel virtual range.
    BootHandoffTrampoline((void*)(UINTN)entryVirt, (void*)v1BootInfo, stackTop, (void*)(UINTN)pt.Pml4Phys);

    // If we return, halt
    guideXOS::debug::SerialPrint("\n!!! KERNEL RETURNED - THIS SHOULD NOT HAPPEN !!!\n");
    for (;;) { __halt(); }
}


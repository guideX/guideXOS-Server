#include "boot_image.h"
#include "boot_sha256.h"
#include "Protocol/LoadedImage.h"
#include "Protocol/SimpleFileSystem.h"
#include "Guid/FileInfo.h"

namespace guideXOS {
namespace boot_image {

namespace {

UINTN PagesFor(uint64_t bytes) {
    return (UINTN)((bytes + EFI_PAGE_SIZE - 1) / EFI_PAGE_SIZE);
}

bool SameBytes(const uint8_t* a, const uint8_t* b, UINTN count) {
    uint8_t difference = 0;
    for (UINTN i = 0; i < count; ++i) difference = (uint8_t)(difference | (a[i] ^ b[i]));
    return difference == 0;
}

bool AllZero(const uint8_t* bytes, UINTN count) {
    uint8_t seen = 0;
    for (UINTN i = 0; i < count; ++i) seen = (uint8_t)(seen | bytes[i]);
    return seen == 0;
}

Reason OpenBootFile(
    EFI_HANDLE imageHandle,
    EFI_SYSTEM_TABLE* systemTable,
    const CHAR16* path,
    EFI_FILE_PROTOCOL** outFile)
{
    EFI_LOADED_IMAGE_PROTOCOL* loadedImage = nullptr;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL* fileSystem = nullptr;
    EFI_FILE_PROTOCOL* root = nullptr;
    EFI_STATUS status = systemTable->BootServices->HandleProtocol(
        imageHandle, &gEfiLoadedImageProtocolGuid, (void**)&loadedImage);
    if (EFI_ERROR(status) || !loadedImage) return Reason::VolumeUnavailable;
    status = systemTable->BootServices->HandleProtocol(
        loadedImage->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (void**)&fileSystem);
    if (EFI_ERROR(status) || !fileSystem) return Reason::VolumeUnavailable;
    status = fileSystem->OpenVolume(fileSystem, &root);
    if (EFI_ERROR(status) || !root) return Reason::VolumeUnavailable;

    status = root->Open(root, outFile, (CHAR16*)path, EFI_FILE_MODE_READ, EFI_FILE_READ_ONLY);
    if (EFI_ERROR(status) || !*outFile) return Reason::FileMissing;
    return Reason::None;
}

bool FileSizeIs(EFI_FILE_PROTOCOL* file, uint64_t expected) {
    // Room for the header and any name these two files can have.
    alignas(8) uint8_t buffer[512];
    UINTN size = sizeof(buffer);
    EFI_GUID infoId = EFI_FILE_INFO_ID;
    const EFI_STATUS status = file->GetInfo(file, &infoId, &size, buffer);
    if (EFI_ERROR(status) || size < 16u) return false;
    return ((const EFI_FILE_INFO*)buffer)->FileSize == expected;
}

bool ReadExactly(EFI_FILE_PROTOCOL* file, uint8_t* destination, uint64_t bytes) {
    if (EFI_ERROR(file->SetPosition(file, 0))) return false;
    uint64_t done = 0;
    while (done < bytes) {
        const UINTN requested = (UINTN)(bytes - done);
        UINTN count = requested;
        if (EFI_ERROR(file->Read(file, &count, destination + done))) return false;
        if (count == 0 || count > requested) return false;
        done += count;
    }
    return true;
}

} // namespace

const char* ReasonName(Reason reason) {
    switch (reason) {
    case Reason::None: return "none";
    case Reason::RecordMissing: return "record-missing";
    case Reason::RecordMalformed: return "record-malformed";
    case Reason::VolumeUnavailable: return "volume-unavailable";
    case Reason::FileMissing: return "file-missing";
    case Reason::SizeMismatch: return "size-mismatch";
    case Reason::OutOfMemory: return "out-of-memory";
    case Reason::ReadFailed: return "read-failed";
    case Reason::HashFailed: return "hash-failed";
    case Reason::HashMismatch: return "hash-mismatch";
    case Reason::ElfInvalid: return "elf-invalid";
    }
    return "unknown";
}

Reason CheckRecord(const Record& record) {
    static const uint8_t magic[16] = {'G','X','O','S','-','B','O','O','T','-','I','M','A','G','E',0};
    if (!SameBytes(record.magic, magic, sizeof(magic)) || record.version != kRecordVersion) {
        return Reason::RecordMalformed;
    }
    if (record.sealed == 0) return Reason::RecordMissing;
    if (record.sealed != 1 ||
        record.kernel.bytes == 0 || record.kernel.bytes > kMaxKernelBytes ||
        record.ramdisk.bytes == 0 || record.ramdisk.bytes > kMaxRamdiskBytes ||
        AllZero(record.kernel.sha256, 32) || AllZero(record.ramdisk.sha256, 32) ||
        !AllZero(record.reserved, sizeof(record.reserved))) {
        return Reason::RecordMalformed;
    }
    return Reason::None;
}

Reason ReadVerified(
    EFI_HANDLE imageHandle,
    EFI_SYSTEM_TABLE* systemTable,
    const CHAR16* path,
    const FileRecord& expected,
    EFI_PHYSICAL_ADDRESS* outBase)
{
    *outBase = 0;
    EFI_FILE_PROTOCOL* file = nullptr;
    const Reason opened = OpenBootFile(imageHandle, systemTable, path, &file);
    if (opened != Reason::None) return opened;
    if (!FileSizeIs(file, expected.bytes)) return Reason::SizeMismatch;

    EFI_PHYSICAL_ADDRESS base = 0;
    const EFI_STATUS status = systemTable->BootServices->AllocatePages(
        AllocateAnyPages, EfiLoaderData, PagesFor(expected.bytes), &base);
    if (EFI_ERROR(status) || base == 0) return Reason::OutOfMemory;

    uint8_t* bytes = (uint8_t*)(UINTN)base;
    uint8_t digest[32] = {};
    Reason reason = Reason::None;
    if (!ReadExactly(file, bytes, expected.bytes)) {
        reason = Reason::ReadFailed;
    } else if (!gxos_boot_sha256(bytes, expected.bytes, digest)) {
        reason = Reason::HashFailed;
    } else if (!SameBytes(digest, expected.sha256, sizeof(digest))) {
        reason = Reason::HashMismatch;
    }
    if (reason != Reason::None) {
        FreeVerified(systemTable, base, expected.bytes);
        return reason;
    }
    *outBase = base;
    return Reason::None;
}

void FreeVerified(EFI_SYSTEM_TABLE* systemTable, EFI_PHYSICAL_ADDRESS base, uint64_t bytes) {
    systemTable->BootServices->FreePages(base, PagesFor(bytes));
}

} // namespace boot_image
} // namespace guideXOS

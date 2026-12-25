#pragma once

// CPU7D6: the bootloader starts only the kernel.elf and ramdisk.img it was
// built for (docs/CPU_IMPROVEMENTS_CPU7D6.md). scripts/boot-image-seal.psm1
// writes the size and SHA-256 of both files into g_bootImageRecord. A
// bootloader built without that record refuses to start anything.
//
// This does not protect the bootloader itself: whoever can replace
// BOOTX64.EFI can replace the record. That needs Secure Boot.

#include "Uefi.h"
#include <stdint.h>

namespace guideXOS {
namespace boot_image {

enum class Reason : uint32_t {
    None = 0,
    RecordMissing,        // built without a record
    RecordMalformed,
    VolumeUnavailable,
    FileMissing,
    SizeMismatch,
    OutOfMemory,
    ReadFailed,           // error or short read
    HashFailed,
    HashMismatch,
    ElfInvalid,
};

struct FileRecord {
    uint64_t bytes;
    uint8_t sha256[32];
};

// Little-endian, 128 bytes.
struct Record {
    uint8_t magic[16];    // "GXOS-BOOT-IMAGE"
    uint32_t version;     // 1
    uint32_t sealed;      // 1; 0 in a bootloader built without a record
    FileRecord kernel;
    FileRecord ramdisk;
    uint8_t reserved[24]; // zero
};
static_assert(sizeof(Record) == 128, "boot image record layout");

constexpr uint32_t kRecordVersion = 1u;
constexpr uint64_t kMaxKernelBytes = 64ull * 1024u * 1024u;
constexpr uint64_t kMaxRamdiskBytes = 1024ull * 1024u * 1024u;

extern "C" const Record g_bootImageRecord;

const char* ReasonName(Reason reason);

Reason CheckRecord(const Record& record);

// Reads `path` from the volume this bootloader was started from into new
// EfiLoaderData pages, once, and hashes that buffer. On success the caller
// owns the pages; use only this buffer from then on. On failure nothing stays
// allocated and *outBase is 0.
Reason ReadVerified(
    EFI_HANDLE imageHandle,
    EFI_SYSTEM_TABLE* systemTable,
    const CHAR16* path,
    const FileRecord& expected,
    EFI_PHYSICAL_ADDRESS* outBase);

void FreeVerified(EFI_SYSTEM_TABLE* systemTable, EFI_PHYSICAL_ADDRESS base, uint64_t bytes);

} // namespace boot_image
} // namespace guideXOS

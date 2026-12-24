// CPU7D5: runtime admission of Native ELF packages.
//
// The build inspects every shipped Native ELF with the CPU7D4 stack gate and
// compiles the results into the kernel image as one admission table
// (scripts/native-elf-admission.psm1). The kernel image is the trust root: a
// record has exactly the integrity of the code that enforces it, and nothing
// on the package volume can add, replace or relax one.
//
// A launch reads the ELF once into a bounded buffer, checks that buffer
// against its record here, and loads the image from the same buffer.
//
// This header is freestanding and has no kernel dependencies, so the hosted
// test (tests/native_elf_admission_test.cpp) runs the production decisions.
// The table format is internal; it is not part of the application ABI.

#ifndef KERNEL_NATIVE_ELF_ADMISSION_H
#define KERNEL_NATIVE_ELF_ADMISSION_H

#include <stdint.h>

namespace kernel {
namespace native_elf {
namespace admission {

// Little-endian layout, shared with scripts/native-elf-admission.psm1.
//
// Header (64 bytes)              Record (512 bytes)
//   0 magic "GXNEADM1"             0 magic "NADR"
//   8 u16 format version           4 u16 record version
//  10 u16 header bytes             6 u16 policy version
//  12 u16 record bytes             8 u32 inspector version
//  14 u16 record count            12 u32 result
//  16 u32 total bytes             16 u32 guard bytes
//  20 u32 release profile         20 u32 max gap limit (exclusive)
//  24 reserved, zero              24 u32 exception frame bytes
//                                 28 u32 finding count
//                                 32 u64 observed max gap
//                                 40 u32 ELF bytes
//                                 44 u32 manifest bytes
//                                 48 ELF SHA-256
//                                 80 manifest SHA-256
//                                112 inspector source SHA-256
//                                144 disassembler identity SHA-256
//                                176 package directory [64]
//                                240 package id [80]
//                                320 executable path [160]
//                                480 reserved, zero
constexpr uint32_t kHeaderBytes = 64u;
constexpr uint32_t kRecordBytes = 512u;
constexpr uint32_t kMaxRecords = 16u;
constexpr uint32_t kFormatVersion = 1u;
constexpr uint32_t kRecordVersion = 1u;
constexpr uint32_t kPolicyVersion = 1u;
constexpr uint32_t kInspectorVersion = 1u;
constexpr uint32_t kMaxElfBytes = 16u * 1024u * 1024u;

constexpr uint32_t kResultCompatible = 1u;
constexpr uint32_t kResultIncompatible = 2u;

constexpr uint32_t kProfileNone = 0u;  // kernel built without a table
constexpr uint32_t kProfileDevelopment = 1u;
constexpr uint32_t kProfilePacManOnly = 2u;
constexpr uint32_t kProfilePublicPreview = 3u;

constexpr uint32_t kDirectoryOffset = 176u;
constexpr uint32_t kDirectoryCapacity = 64u;
constexpr uint32_t kIdOffset = 240u;
constexpr uint32_t kIdCapacity = 80u;
constexpr uint32_t kExecutableOffset = 320u;
constexpr uint32_t kExecutableCapacity = 160u;
constexpr uint32_t kReservedOffset = 480u;

enum class Decision : uint8_t {
    Admitted = 0,
    TableMalformed,
    ProfileMismatch,
    RecordMissing,
    PackageIdentityMismatch,
    RecordVersionUnsupported,
    InspectorVersionUnsupported,
    PolicyMismatch,
    StackIncompatible,
    ManifestMismatch,
    ElfSizeMismatch,
    ElfHashMismatch,
};

inline const char* decision_name(Decision decision) {
    switch (decision) {
    case Decision::Admitted: return "admitted";
    case Decision::TableMalformed: return "admission-table-malformed";
    case Decision::ProfileMismatch: return "admission-table-profile-mismatch";
    case Decision::RecordMissing: return "inspection-record-missing";
    case Decision::PackageIdentityMismatch: return "package-identity-mismatch";
    case Decision::RecordVersionUnsupported: return "record-version-unsupported";
    case Decision::InspectorVersionUnsupported: return "inspector-version-unsupported";
    case Decision::PolicyMismatch: return "stack-policy-mismatch";
    case Decision::StackIncompatible: return "stack-guard-incompatible";
    case Decision::ManifestMismatch: return "manifest-hash-mismatch";
    case Decision::ElfSizeMismatch: return "elf-size-mismatch";
    case Decision::ElfHashMismatch: return "elf-hash-mismatch";
    }
    return "unknown";
}

// What the running kernel requires; built from its own guard constants.
struct RuntimePolicy {
    uint32_t guardBytes;
    uint32_t maxGapBytes;
    uint32_t exceptionFrameBytes;
    bool publicPreview;
};

// Identity parsed from the manifest whose digest is given here.
struct PackageClaim {
    const char* directory;
    const char* id;
    const char* executable;
    uint32_t manifestBytes;
    const uint8_t* manifestSha256;
};

struct Record {
    uint32_t recordVersion;
    uint32_t policyVersion;
    uint32_t inspectorVersion;
    uint32_t result;
    uint32_t guardBytes;
    uint32_t maxGapBytes;
    uint32_t exceptionFrameBytes;
    uint32_t findings;
    uint64_t observedGap;
    uint32_t elfBytes;
    uint32_t manifestBytes;
    const uint8_t* elfSha256;
    const uint8_t* manifestSha256;
    const char* directory;
    const char* id;
    const char* executable;
};

inline uint32_t read_u16(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8);
}
inline uint32_t read_u32(const uint8_t* p) {
    return read_u16(p) | (read_u16(p + 2) << 16);
}
inline uint64_t read_u64(const uint8_t* p) {
    return static_cast<uint64_t>(read_u32(p)) | (static_cast<uint64_t>(read_u32(p + 4)) << 32);
}

inline bool bytes_equal(const uint8_t* a, const uint8_t* b, uint32_t length) {
    if (!a || !b) return false;
    uint8_t difference = 0;
    for (uint32_t i = 0; i < length; ++i) difference |= static_cast<uint8_t>(a[i] ^ b[i]);
    return difference == 0;
}

inline bool all_zero(const uint8_t* p, uint32_t length) {
    uint8_t any = 0;
    for (uint32_t i = 0; i < length; ++i) any |= p[i];
    return any == 0;
}

inline bool text_same(const char* a, const char* b) {
    if (!a || !b) return false;
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

// One canonical encoding: printable ASCII, non-empty, NUL-terminated, and
// zero to the end of the field.
inline bool canonical_text(const uint8_t* field, uint32_t capacity) {
    uint32_t length = 0;
    while (length < capacity && field[length] != 0) {
        if (field[length] < 0x21u || field[length] > 0x7Eu) return false;
        ++length;
    }
    if (length == 0 || length == capacity) return false;
    return all_zero(field + length, capacity - length);
}

inline Record decode_record(const uint8_t* p) {
    Record record = {};
    record.recordVersion = read_u16(p + 4);
    record.policyVersion = read_u16(p + 6);
    record.inspectorVersion = read_u32(p + 8);
    record.result = read_u32(p + 12);
    record.guardBytes = read_u32(p + 16);
    record.maxGapBytes = read_u32(p + 20);
    record.exceptionFrameBytes = read_u32(p + 24);
    record.findings = read_u32(p + 28);
    record.observedGap = read_u64(p + 32);
    record.elfBytes = read_u32(p + 40);
    record.manifestBytes = read_u32(p + 44);
    record.elfSha256 = p + 48;
    record.manifestSha256 = p + 80;
    record.directory = reinterpret_cast<const char*>(p + kDirectoryOffset);
    record.id = reinterpret_cast<const char*>(p + kIdOffset);
    record.executable = reinterpret_cast<const char*>(p + kExecutableOffset);
    return record;
}

inline bool record_well_formed(const uint8_t* p) {
    if (p[0] != 'N' || p[1] != 'A' || p[2] != 'D' || p[3] != 'R') return false;
    if (!canonical_text(p + kDirectoryOffset, kDirectoryCapacity) ||
        !canonical_text(p + kIdOffset, kIdCapacity) ||
        !canonical_text(p + kExecutableOffset, kExecutableCapacity) ||
        !all_zero(p + kReservedOffset, kRecordBytes - kReservedOffset)) return false;
    const Record record = decode_record(p);
    if (record.elfBytes == 0 || record.elfBytes > kMaxElfBytes || record.manifestBytes == 0 ||
        all_zero(record.elfSha256, 32u) || all_zero(record.manifestSha256, 32u)) return false;
    // The result must agree with the measurements it summarizes.
    if (record.result == kResultCompatible) {
        return record.findings == 0 && record.observedGap < record.maxGapBytes;
    }
    return record.result == kResultIncompatible && record.findings != 0;
}

// Structural validation of the whole table. One bad record, or two records
// claiming the same package, rejects every record.
inline bool table_well_formed(const uint8_t* table, uint32_t tableBytes) {
    static const char magic[] = "GXNEADM1";
    if (!table || tableBytes < kHeaderBytes) return false;
    for (uint32_t i = 0; i < 8u; ++i) {
        if (table[i] != static_cast<uint8_t>(magic[i])) return false;
    }
    const uint32_t count = read_u16(table + 14);
    if (read_u16(table + 8) != kFormatVersion || read_u16(table + 10) != kHeaderBytes ||
        read_u16(table + 12) != kRecordBytes || count > kMaxRecords ||
        read_u32(table + 16) != tableBytes || tableBytes != kHeaderBytes + count * kRecordBytes ||
        read_u32(table + 20) > kProfilePublicPreview ||
        !all_zero(table + 24, kHeaderBytes - 24u)) return false;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t* current = table + kHeaderBytes + i * kRecordBytes;
        if (!record_well_formed(current)) return false;
        const Record a = decode_record(current);
        for (uint32_t j = 0; j < i; ++j) {
            const Record b = decode_record(table + kHeaderBytes + j * kRecordBytes);
            if (text_same(a.id, b.id) || text_same(a.directory, b.directory)) return false;
        }
    }
    return true;
}

// Decides everything that does not need the ELF bytes. Admitted here only
// means "read the ELF and call verify_elf"; *out is set whenever a record was
// found, so a refusal can report its measurements.
inline Decision select_record(const uint8_t* table, uint32_t tableBytes, const RuntimePolicy& policy,
                              const PackageClaim& claim, Record* out, bool* found) {
    if (found) *found = false;
    if (!out || !table_well_formed(table, tableBytes)) return Decision::TableMalformed;
    const uint32_t count = read_u16(table + 14);
    if (count == 0) return Decision::RecordMissing;
    if ((read_u32(table + 20) == kProfilePublicPreview) != policy.publicPreview ||
        read_u32(table + 20) == kProfileNone) return Decision::ProfileMismatch;

    bool partial = false;
    bool matched = false;
    for (uint32_t i = 0; i < count && !matched; ++i) {
        const Record record = decode_record(table + kHeaderBytes + i * kRecordBytes);
        const bool id = text_same(record.id, claim.id);
        const bool directory = text_same(record.directory, claim.directory);
        if (id && directory && text_same(record.executable, claim.executable)) {
            *out = record;
            matched = true;
        } else if (id || directory) {
            partial = true;
        }
    }
    if (!matched) return partial ? Decision::PackageIdentityMismatch : Decision::RecordMissing;
    if (found) *found = true;

    if (out->recordVersion != kRecordVersion) return Decision::RecordVersionUnsupported;
    if (out->inspectorVersion != kInspectorVersion) return Decision::InspectorVersionUnsupported;
    if (out->policyVersion != kPolicyVersion || out->guardBytes != policy.guardBytes ||
        out->maxGapBytes != policy.maxGapBytes ||
        out->exceptionFrameBytes != policy.exceptionFrameBytes) return Decision::PolicyMismatch;
    if (out->result != kResultCompatible) return Decision::StackIncompatible;
    if (claim.manifestBytes != out->manifestBytes ||
        !bytes_equal(claim.manifestSha256, out->manifestSha256, 32u)) return Decision::ManifestMismatch;
    return Decision::Admitted;
}

typedef bool (*Sha256Function)(const void* bytes, uint32_t length, uint8_t output[32]);

// Checks the retained buffer the loader will use. digest receives the
// computed SHA-256 for the log; a hash failure is a mismatch.
inline Decision verify_elf(const Record& record, const uint8_t* elf, uint32_t elfBytes,
                           Sha256Function sha256, uint8_t digest[32]) {
    if (!elf || elfBytes != record.elfBytes) return Decision::ElfSizeMismatch;
    if (!sha256 || !sha256(elf, elfBytes, digest) ||
        !bytes_equal(digest, record.elfSha256, 32u)) return Decision::ElfHashMismatch;
    return Decision::Admitted;
}

// The loader's only source of ELF bytes: a bounded copy out of the verified
// buffer.
inline bool copy_from_snapshot(const uint8_t* snapshot, uint32_t snapshotBytes, uint64_t offset,
                               void* buffer, uint32_t length) {
    if (!snapshot || !buffer || length == 0 || offset > snapshotBytes ||
        static_cast<uint64_t>(length) > snapshotBytes - offset) return false;
    const uint8_t* source = snapshot + static_cast<uint32_t>(offset);
    uint8_t* destination = static_cast<uint8_t*>(buffer);
    for (uint32_t i = 0; i < length; ++i) destination[i] = source[i];
    return true;
}

} // namespace admission

// Defined in kernel/core/native_elf_admission_table.cpp.
extern const uint8_t g_admissionTable[];
extern const uint32_t g_admissionTableBytes;

} // namespace native_elf
} // namespace kernel

#endif // KERNEL_NATIVE_ELF_ADMISSION_H

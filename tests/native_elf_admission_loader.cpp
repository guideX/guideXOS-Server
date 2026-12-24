// CPU7D5 hosted test: the production admission and load code.
//
// scripts/test-native-elf-admission.ps1 copies the ELF structures, the
// snapshot and admission functions and load_image out of
// kernel/core/native_elf_baremetal.cpp into admission_loader_extract.inc. Only
// the allocator spelling is rewritten: "new uint8_t[" to
// "new (ArenaTag()) uint8_t[" and "delete[] p;" to "ARENA_FREE(p);".
// Mutations rebuild this file alone.

#include "kernel/core/include/kernel/native_elf_admission.h"
#include "kernel/core/include/kernel/native_elf_rebase.h"
#include "tests/native_elf_admission_harness.h"

struct ArenaTag {};
void* operator new[](size_t bytes, ArenaTag) { return arena_new(bytes); }
#define ARENA_FREE(p) static_cast<void>(p)
#define g_admissionTable g_testTable
#define g_admissionTableBytes g_testTableBytes

namespace kernel {
namespace memory {
namespace guard_pages { static const uint64_t kMaxStackStepBytes = 15360u; }
namespace runtime_stack { static const uint64_t kGuardBytes = 16384u; }
}
namespace native_elf {
static const uint32_t kPageSize = 0x1000u;
static const uint32_t kReadChunkBytes = 65536u;
static const uint32_t kMaxLoadedImageBytes = 512u * 1024u * 1024u;
static uint64_t s_runtimeSequence = 1;

static bool package_path(const Package* package, const char* relative, char* output, uint32_t capacity) {
    const char* parts[4] = {"/Apps/", package->directory, "/", relative};
    uint32_t used = 0;
    for (const char* part : parts) {
        while (*part) {
            if (used + 1u >= capacity) return false;
            output[used++] = *part++;
        }
    }
    output[used] = '\0';
    return true;
}
static bool compute_sha256(const void* bytes, uint32_t length, uint8_t output[32]) { return test_sha256(bytes, length, output); }
static void serial_put_bounded(const char* value, uint32_t capacity) {
    for (uint32_t i = 0; i < capacity && value[i]; ++i) serial::putc(value[i]);
}
static void log_runtime(Runtime*, const char* message) { serial::puts(message); serial::putc('\n'); }
static void log_breadcrumb(Runtime*, const char*) {}

#include "admission_loader_extract.inc"
} // namespace native_elf
} // namespace kernel

bool production_load_image(kernel::native_elf::Runtime* runtime) { return kernel::native_elf::load_image(runtime); }

const char* production_select(bool publicPreview, const char* directory, const char* id, const char* executable,
                              uint32_t manifestBytes, const uint8_t* manifestSha256) {
    namespace ad = kernel::native_elf::admission;
    const ad::RuntimePolicy policy = {16384u, 15360u, 192u, publicPreview};
    const ad::PackageClaim claim = {directory, id, executable, manifestBytes, manifestSha256};
    ad::Record record = {};
    return ad::decision_name(ad::select_record(g_testTable, g_testTableBytes, policy, claim, &record, nullptr));
}

bool production_copy(const uint8_t* snapshot, uint32_t snapshotBytes, uint64_t offset, void* buffer, uint32_t length) {
    return kernel::native_elf::admission::copy_from_snapshot(snapshot, snapshotBytes, offset, buffer, length);
}

// Declarations shared by native_elf_admission_test.cpp and
// native_elf_admission_loader.cpp (CPU7D5 hosted tests).
#ifndef NATIVE_ELF_ADMISSION_HARNESS_H
#define NATIVE_ELF_ADMISSION_HARNESS_H

#include <stddef.h>
#include <stdint.h>
#include "sdk/include/guidexos/abi.h"

namespace kernel {
namespace serial {
void puts(const char* s);
void putc(char c);
void put_hex32(uint32_t v);
void put_hex64(uint64_t v);
}
namespace vfs {
enum { OPEN_READ = 1 };
uint8_t open(const char* path, int mode);
int64_t file_size(uint8_t handle);
int32_t read(uint8_t handle, void* buffer, uint32_t length);
void close(uint8_t handle);
}
namespace native_elf {
struct Package {
    char directory[64]; char id[80]; char executable[160];
    uint32_t manifestBytes; uint8_t manifestSha256[32]; uint64_t executableBytes;
};
struct Runtime {
    Package* package; uint8_t* verifiedElf; uint32_t verifiedElfBytes; bool admitted;
    uint8_t* image; uint64_t imageBytes; gx_result (GX_CALL *entry)(gx_app_context*);
    uint64_t loadMinimum, loadMaximum, executableMinimum, executableMaximum;
};
} // namespace native_elf
} // namespace kernel

// Provided by the test.
extern const uint8_t* g_testTable;
extern uint32_t g_testTableBytes;
void* arena_new(size_t bytes);
bool test_sha256(const void* bytes, uint32_t length, uint8_t output[32]);

// Provided by the loader unit: production code under test.
bool production_load_image(kernel::native_elf::Runtime* runtime);
const char* production_select(bool publicPreview, const char* directory, const char* id, const char* executable,
                              uint32_t manifestBytes, const uint8_t* manifestSha256);
bool production_copy(const uint8_t* snapshot, uint32_t snapshotBytes, uint64_t offset, void* buffer, uint32_t length);

#endif

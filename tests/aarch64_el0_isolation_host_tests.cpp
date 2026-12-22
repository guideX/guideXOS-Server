#include <stdint.h>
#include <cstdio>
#include <cstring>

#include "kernel/arch/arm64/phase2_el0.h"
#include "kernel/arch/arm64/phase2_mmu.h"
#include "kernel/arch/arm64/phase3_timer.h"
#include "kernel/core/include/kernel/common_physical_allocator.h"
#include "kernel/core/include/kernel/common_scheduler.h"
#include "kernel/core/include/kernel/aarch64_studio_async.h"
#include "kernel/arch/arm64/studio_elf_image.h"
#include "kernel/core/compiler/elf_writer.h"
#include "kernel/core/compiler/compiler_build_service.h"
#include "kernel/arch/arm64/compiler_backend.h"

extern "C" void* phase2_el0_host_physical_pointer(uint64_t physical_address);

static bool test_source_current = true;

namespace {

static const uint64_t kPhysicalBase = UINT64_C(0x00100000);
static const uint32_t kArenaPages = 128;
alignas(4096) static uint8_t g_physical_pages[kArenaPages][4096];
static bool g_page_allocated[kArenaPages];
static uint64_t g_current_root = kPhysicalBase;
static uint64_t g_assertions = 0;
static uint64_t g_failures = 0;
static int g_allocations_before_failure = -1;
static bool g_fail_next_release = false;
static bool g_fail_context_init = false;
static bool g_fail_scheduler_release = false;
static uint64_t g_host_counter = 0;
static uint64_t g_timer_start_count = 0;
static bool g_host_irq_enabled = false;
alignas(4096) static uint8_t g_scheduler_stacks[16][0x2000];
static bool g_scheduler_stack_used[16];
static uint32_t g_scheduler_context_count = 0;
static uint64_t g_scheduler_switch_count = 0;
static uint64_t g_interrupt_frame[40];
static kernel::compiler::BareMetalBuildService::OwnedArtifactView g_testOwnedArtifact{};
static uint64_t g_testBuildHandle;

static void expect(bool condition, const char* label);
static void allocate_scheduler_pages(uint64_t pages, uint64_t* base);
static bool release_scheduler_pages(uint64_t base, uint64_t pages);
static void* find_execution_task(uint64_t execution_id);

static uint32_t read_le32(const uint8_t* bytes, uint32_t offset)
{
    return static_cast<uint32_t>(bytes[offset]) |
        (static_cast<uint32_t>(bytes[offset + 1]) << 8) |
        (static_cast<uint32_t>(bytes[offset + 2]) << 16) |
        (static_cast<uint32_t>(bytes[offset + 3]) << 24);
}

static void write_le16(uint8_t* bytes, uint32_t offset, uint16_t value)
{
    bytes[offset] = static_cast<uint8_t>(value);
    bytes[offset + 1] = static_cast<uint8_t>(value >> 8);
}

static void write_le32(uint8_t* bytes, uint32_t offset, uint32_t value)
{
    for (uint32_t i = 0; i < 4; ++i) bytes[offset + i] = static_cast<uint8_t>(value >> (i * 8));
}

static void write_le64(uint8_t* bytes, uint32_t offset, uint64_t value)
{
    for (uint32_t i = 0; i < 8; ++i) bytes[offset + i] = static_cast<uint8_t>(value >> (i * 8));
}

struct SchedulerMockContext {
    uint64_t stack_base;
    uint64_t stack_size;
    kernel::arch::thread_entry_t entry;
    void* argument;
};
static SchedulerMockContext g_scheduler_contexts[32];
static uint64_t g_context_switch_marker = 0;

static bool make_compiler_elf(int32_t return_value, uint8_t* elf,
                              uint32_t capacity, uint32_t* elf_bytes)
{
    if (!elf || !elf_bytes) return false;
    kernel::compiler::FunctionIR function{};
    const char name[] = "gx_main";
    for (uint32_t i = 0; i < sizeof(name); ++i) function.name[i] = name[i];
    function.returnConstant = return_value;
    uint8_t code[512]{};
    uint32_t code_bytes = 0;
    if (!kernel::compiler::arm64::emit_function(
            function, code, sizeof(code), &code_bytes)) return false;
    kernel::compiler::ElfLayout layout{};
    if (!kernel::compiler::write_bootstrap_elf_for_target_at_base(
            code, code_bytes, kernel::compiler::CompilerTarget::Arm64,
            GXOS_AARCH64_STUDIO_ELF_BASE, elf, capacity, &layout)) return false;
    *elf_bytes = layout.outputBytes;
    return true;
}

static void test_studio_elf_validation_negatives()
{
    uint8_t original[16384]{};
    uint32_t size = 0;
    expect(make_compiler_elf(42, original, sizeof(original), &size) && size == 4108,
           "ELF negative controls start from authentic resident-compiler output");
    gxos_aarch64_studio_elf_image image{};
    expect(!gxos_aarch64_studio_elf_validate(original, 100, &image),
           "truncated ELF headers are rejected before field reads");
    expect(!gxos_aarch64_studio_elf_validate(original, size - 1, &image),
           "truncated load segment is rejected");

    uint8_t bad[16384]{};
    for (uint32_t i = 0; i < size; ++i) bad[i] = original[i];
    bad[18] = 62; bad[19] = 0;
    expect(!gxos_aarch64_studio_elf_validate(bad, size, &image),
           "wrong ELF machine architecture is rejected");
    for (uint32_t i = 0; i < size; ++i) bad[i] = original[i];
    write_le64(bad, 24, GXOS_AARCH64_STUDIO_ELF_BASE + 0x2000);
    expect(!gxos_aarch64_studio_elf_validate(bad, size, &image),
           "entry outside the supported compiler function is rejected");
    for (uint32_t i = 0; i < size; ++i) bad[i] = original[i];
    write_le64(bad, 80, GXOS_AARCH64_STUDIO_ELF_BASE + 0x1000);
    expect(!gxos_aarch64_studio_elf_validate(bad, size, &image),
           "incorrect fixed load base is rejected");
    for (uint32_t i = 0; i < size; ++i) bad[i] = original[i];
    write_le32(bad, 68, 7);
    expect(!gxos_aarch64_studio_elf_validate(bad, size, &image),
           "writable executable segment is rejected by W^X policy");
    for (uint32_t i = 0; i < size; ++i) bad[i] = original[i];
    write_le64(bad, 104, UINT64_C(0x100000));
    expect(!gxos_aarch64_studio_elf_validate(bad, size, &image),
           "excessive segment memory requirements are rejected");
    for (uint32_t i = 0; i < size; ++i) bad[i] = original[i];
    write_le32(bad, 64, 2);
    expect(!gxos_aarch64_studio_elf_validate(bad, size, &image),
           "dynamic and relocation-bearing load layouts are rejected");
    for (uint32_t i = 0; i < size; ++i) bad[i] = original[i];
    write_le16(bad, 56, 2);
    expect(!gxos_aarch64_studio_elf_validate(bad, size, &image),
           "overlapping or additional program segments are rejected");
    for (uint32_t i = 0; i < size; ++i) bad[i] = original[i];
    write_le64(bad, 40, 120);
    write_le16(bad, 60, 1);
    expect(!gxos_aarch64_studio_elf_validate(bad, size, &image),
           "section tables and relocation sections are unsupported");
    for (uint32_t i = 0; i < size; ++i) bad[i] = original[i];
    write_le64(bad, 112, 3);
    expect(!gxos_aarch64_studio_elf_validate(bad, size, &image),
           "invalid segment alignment is rejected");
    for (uint32_t i = 0; i < size; ++i) bad[i] = original[i];
    write_le32(bad, 0x1000, UINT32_C(0x1e202800));
    expect(!gxos_aarch64_studio_elf_validate(bad, size, &image),
           "SIMD and unsupported instruction profiles are rejected");
    for (uint32_t i = 0; i < size; ++i) bad[i] = original[i];
    bad[0x1000] = static_cast<uint8_t>(bad[0x1000] | 1);
    expect(!gxos_aarch64_studio_elf_validate(bad, size, &image),
           "integer return instructions must write the C return register w0");
}

static void set_test_owned_artifact(const uint8_t* bytes, uint64_t size,
                                    uint64_t owner_identity, uint64_t generation,
                                    uint8_t profile_valid)
{
    g_testOwnedArtifact = {};
    g_testOwnedArtifact.bytes = bytes;
    g_testOwnedArtifact.artifactSize = size;
    g_testOwnedArtifact.ownerIdentity = owner_identity;
    g_testOwnedArtifact.buildGeneration = generation;
    g_testOwnedArtifact.el0IntegerProfileValid = profile_valid;
    std::snprintf(g_testOwnedArtifact.projectId, sizeof(g_testOwnedArtifact.projectId),
                  "%s", "com.example.runsafe4a");
    std::snprintf(g_testOwnedArtifact.artifactPath, sizeof(g_testOwnedArtifact.artifactPath),
                  "%s", "build/bin/arm64/app.elf");
    std::snprintf(g_testOwnedArtifact.architecture, sizeof(g_testOwnedArtifact.architecture),
                  "%s", "arm64");
    std::snprintf(g_testOwnedArtifact.abi, sizeof(g_testOwnedArtifact.abi),
                  "%s", "guidexos-c-abi-v1");
    std::snprintf(g_testOwnedArtifact.sourceSha256, sizeof(g_testOwnedArtifact.sourceSha256),
                  "%s", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    std::snprintf(g_testOwnedArtifact.artifactSha256, sizeof(g_testOwnedArtifact.artifactSha256),
                  "%s", "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
}

static void kernel_owner_entry(void*) {}

static void expect(bool condition, const char* label)
{
    ++g_assertions;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", label);
    }
}

static void reset_fake_memory()
{
    for (uint32_t i = 0; i < kArenaPages; ++i) {
        g_page_allocated[i] = false;
        for (uint32_t j = 0; j < 4096; ++j) g_physical_pages[i][j] = 0;
    }
    g_page_allocated[0] = true; // Kernel root owned by the test fixture.
    g_page_allocated[1] = true; // Shared kernel L1 table.
    g_page_allocated[2] = true; // Shared kernel L2 table.
    g_page_allocated[3] = true; // Shared kernel L3 table.
    g_current_root = kPhysicalBase;
    uint64_t* root = reinterpret_cast<uint64_t*>(g_physical_pages[0]);
    root[0] = (kPhysicalBase + 4096) | 3;
    uint64_t* l1 = reinterpret_cast<uint64_t*>(g_physical_pages[1]);
    uint64_t* l2 = reinterpret_cast<uint64_t*>(g_physical_pages[2]);
    uint64_t* l3 = reinterpret_cast<uint64_t*>(g_physical_pages[3]);
    const uint64_t image_va = GXOS_AARCH64_STUDIO_ELF_BASE;
    const uint32_t l1_index = static_cast<uint32_t>((image_va >> 30) & 0x1ff);
    const uint32_t l2_index = static_cast<uint32_t>((image_va >> 21) & 0x1ff);
    l1[l1_index] = (kPhysicalBase + 2 * 4096) | 3;
    l2[l2_index] = (kPhysicalBase + 3 * 4096) | 3;
    const uint64_t image_window_start = image_va & ~UINT64_C(0x1fffff);
    const uint32_t first_leaf = static_cast<uint32_t>((image_window_start >> 12) & 0x1ff);
    for (uint32_t page = 0; page < 512; ++page) {
        const uint64_t va = image_window_start + static_cast<uint64_t>(page) * 4096;
        l3[(first_leaf + page) & 0x1ff] = va | 3 | (UINT64_C(1) << 2) |
            (UINT64_C(3) << 8) | (UINT64_C(1) << 10) | (UINT64_C(1) << 54);
    }
}

static uint64_t* table_at(uint64_t physical)
{
    return static_cast<uint64_t*>(phase2_el0_host_physical_pointer(physical));
}

struct Fixture {
    gxos_aarch64_el0_address_space space;
    gxos_aarch64_el0_context context;
    uint64_t owner;
    uint64_t code_page;
    uint64_t data_page;
    uint64_t stack_page;
};

static bool make_fixture(Fixture* f, uint64_t owner)
{
    if (!f) return false;
    for (uint64_t i = 0; i < sizeof(*f); ++i) reinterpret_cast<uint8_t*>(f)[i] = 0;
    f->owner = owner;
    if (!phase2_el0_address_space_create(&f->space, owner)) return false;
    const uint64_t rw = GXOS_AARCH64_EL0_PAGE_READ | GXOS_AARCH64_EL0_PAGE_WRITE;
    const uint64_t rx = GXOS_AARCH64_EL0_PAGE_READ | GXOS_AARCH64_EL0_PAGE_EXECUTE;
    const uint64_t stack = rw | GXOS_AARCH64_EL0_PAGE_STACK;
    if (!phase2_el0_allocate_page(&f->space, owner, GXOS_AARCH64_EL0_USER_BASE,
                                  rx, &f->code_page) ||
        !phase2_el0_allocate_page(&f->space, owner, GXOS_AARCH64_EL0_USER_BASE + 0x2000,
                                  rw, &f->data_page) ||
        !phase2_el0_allocate_page(&f->space, owner, GXOS_AARCH64_EL0_USER_BASE + 0x4000,
                                  stack, &f->stack_page)) return false;
    f->context.sp_el0 = GXOS_AARCH64_EL0_USER_BASE + 0x5000;
    f->context.entry_pc = GXOS_AARCH64_EL0_USER_BASE;
    f->context.pstate = 0x3c0;
    f->context.address_space_id = f->space.identity;
    f->context.owner_id = owner;
    f->context.state = GXOS_AARCH64_EL0_CONTEXT_PREPARED;
    return true;
}

static void cleanup_fixture(Fixture* f)
{
    if (!f) return;
    if (f->space.state == GXOS_AARCH64_EL0_SPACE_ACTIVE)
        phase2_el0_deactivate(&f->space);
    phase2_el0_cleanup(&f->space);
}

static void test_permissions_and_ownership()
{
    reset_fake_memory();
    Fixture a{};
    Fixture b{};
    expect(make_fixture(&a, 11), "create the first bounded child address space");
    expect(make_fixture(&b, 12), "create an independent second child address space");
    expect(a.space.identity != b.space.identity && a.space.root != b.space.root,
           "each child receives a distinct address-space identity and root");

    uint64_t* root_a = table_at(a.space.root);
    uint64_t* root_b = table_at(b.space.root);
    expect(root_a[0] == table_at(kPhysicalBase)[0],
           "child root preserves the shared kernel EL1 mapping");
    expect(root_a[128] != 0 && root_b[128] != 0 && root_a[128] != root_b[128],
           "private user translation subtrees are not inherited by another child");
    expect(root_a[128] != table_at(kPhysicalBase)[128],
           "child user subtree is absent from the kernel root");

    uint64_t descriptor = 0;
    expect(phase2_el0_query_descriptor(&a.space, GXOS_AARCH64_EL0_USER_BASE, &descriptor) &&
           ((descriptor >> 6) & 3) == 3 && (descriptor & (UINT64_C(1) << 53)) != 0 &&
           (descriptor & (UINT64_C(1) << 54)) == 0,
           "EL0 code is readable, read-only, user-executable and EL1 execute-never");
    expect(phase2_el0_query_descriptor(&a.space, GXOS_AARCH64_EL0_USER_BASE + 0x2000, &descriptor) &&
           ((descriptor >> 6) & 3) == 1 && (descriptor & (UINT64_C(1) << 53)) != 0 &&
           (descriptor & (UINT64_C(1) << 54)) != 0,
           "EL0 data is writable and execute-never at EL0 and EL1");
    expect(phase2_el0_query_descriptor(&a.space, GXOS_AARCH64_EL0_USER_BASE + 0x4000, &descriptor) &&
           ((descriptor >> 6) & 3) == 1 && (descriptor & (UINT64_C(1) << 53)) != 0 &&
           (descriptor & (UINT64_C(1) << 54)) != 0,
           "EL0 stack is writable and execute-never at EL0 and EL1");

    expect(!phase2_el0_query_descriptor(&a.space, GXOS_AARCH64_EL0_USER_BASE + 0x1000, &descriptor) &&
           !phase2_el0_query_descriptor(&a.space, GXOS_AARCH64_EL0_USER_BASE + 0x3000, &descriptor) &&
           !phase2_el0_query_descriptor(&a.space, GXOS_AARCH64_EL0_USER_BASE + 0x5000, &descriptor),
           "guard pages remain unmapped");
    expect(!phase2_el0_query_descriptor(&a.space, UINT64_C(0x40000000), &descriptor) &&
           !phase2_el0_query_descriptor(&a.space, UINT64_C(0x08000000), &descriptor),
           "kernel and device virtual addresses are outside the child user window");
    expect(phase2_el0_validate_entry(&a.space, a.context.entry_pc) != 0 &&
           !phase2_el0_validate_entry(&a.space, a.context.entry_pc + 1) &&
           !phase2_el0_validate_entry(&a.space, GXOS_AARCH64_EL0_USER_BASE + 0x2000),
           "entry validation requires aligned EL0-executable code");
    expect(phase2_el0_validate_stack(&a.space, a.context.sp_el0) != 0 &&
           !phase2_el0_validate_stack(&a.space, GXOS_AARCH64_EL0_USER_BASE + 0x3000) &&
           !phase2_el0_validate_stack(&a.space, GXOS_AARCH64_EL0_USER_BASE + 0x3000 + 16) &&
           !phase2_el0_validate_stack(&a.space, GXOS_AARCH64_EL0_USER_BASE + 0x2000 + 16),
           "stack validation rejects guard and non-stack data pages");

    expect(!phase2_el0_allocate_page(&a.space, a.owner, GXOS_AARCH64_EL0_USER_BASE + 0x6000,
           GXOS_AARCH64_EL0_PAGE_READ | GXOS_AARCH64_EL0_PAGE_WRITE |
           GXOS_AARCH64_EL0_PAGE_EXECUTE, &descriptor),
           "user-writable executable mappings are rejected");
    expect(!phase2_el0_allocate_page(&a.space, a.owner, GXOS_AARCH64_EL0_USER_BASE + 0x6000,
           GXOS_AARCH64_EL0_PAGE_READ | GXOS_AARCH64_EL0_PAGE_STACK, &descriptor),
           "stack metadata cannot omit write permission");
    expect(!phase2_el0_map_owned_page(&a.space, a.owner,
           GXOS_AARCH64_EL0_USER_BASE + 0x6000, kPhysicalBase,
           GXOS_AARCH64_EL0_PAGE_READ | GXOS_AARCH64_EL0_PAGE_WRITE),
           "kernel-owned physical pages cannot be mapped as child-owned pages");
    expect(!phase2_el0_map_owned_page(&a.space, a.owner,
           GXOS_AARCH64_EL0_USER_BASE + 0x6000, UINT64_C(0x08000000),
           GXOS_AARCH64_EL0_PAGE_READ),
           "device MMIO cannot be mapped without child ownership");
    expect(!phase2_el0_map_owned_page(&a.space, a.owner + 1,
           GXOS_AARCH64_EL0_USER_BASE + 0x6000, a.data_page,
           GXOS_AARCH64_EL0_PAGE_READ),
           "mapping with the wrong child owner is rejected");
    expect(!phase2_el0_map_owned_page(&a.space, a.owner,
           GXOS_AARCH64_EL0_USER_BASE + 0x6000, a.code_page,
           GXOS_AARCH64_EL0_PAGE_READ | GXOS_AARCH64_EL0_PAGE_WRITE),
           "a physical page cannot gain a writable alias to executable code");
    expect(!phase2_el0_map_owned_page(&a.space, a.owner,
           GXOS_AARCH64_EL0_USER_BASE + 0x6000, a.data_page + 1,
           GXOS_AARCH64_EL0_PAGE_READ),
           "unaligned and non-owned physical page input is rejected");
    expect(!phase2_el0_map_owned_page(&a.space, a.owner,
           GXOS_AARCH64_EL0_USER_BASE, a.data_page,
           GXOS_AARCH64_EL0_PAGE_READ),
           "overlapping user virtual mappings are rejected");
    expect(!phase2_el0_allocate_page(&a.space, a.owner,
           GXOS_AARCH64_EL0_USER_BASE + 1, GXOS_AARCH64_EL0_PAGE_READ, &descriptor),
           "unaligned user mapping is rejected");
    expect(!phase2_el0_allocate_page(&a.space, a.owner, UINT64_MAX & ~UINT64_C(0xfff),
           GXOS_AARCH64_EL0_PAGE_READ, &descriptor),
           "out-of-window and overflowing user ranges are rejected");

    cleanup_fixture(&a);
    cleanup_fixture(&b);
    expect(a.space.state == GXOS_AARCH64_EL0_SPACE_CLEANED &&
           b.space.state == GXOS_AARCH64_EL0_SPACE_CLEANED,
           "both child address spaces release their private resources");
}

static void test_studio_fixed_address_is_private()
{
    reset_fake_memory();
    gxos_aarch64_el0_address_space space{};
    const uint64_t owner = 19;
    expect(phase2_el0_address_space_create(&space, owner),
           "create a private child root for the compiler fixed-address image");
    const uint64_t rx = GXOS_AARCH64_EL0_PAGE_READ | GXOS_AARCH64_EL0_PAGE_EXECUTE;
    const uint64_t rw_stack = GXOS_AARCH64_EL0_PAGE_READ |
        GXOS_AARCH64_EL0_PAGE_WRITE | GXOS_AARCH64_EL0_PAGE_STACK;
    uint64_t physical = 0;
    expect(phase2_el0_allocate_page(&space, owner, GXOS_AARCH64_STUDIO_ELF_BASE,
               rx, &physical) && physical != GXOS_AARCH64_STUDIO_ELF_BASE,
           "fixed compiler image VA maps a distinct child-owned physical page");
    const uint64_t stack_end = GXOS_AARCH64_EL0_USER_LIMIT - GXOS_AARCH64_EL0_PAGE_SIZE;
    const uint64_t stack_base = stack_end - GXOS_AARCH64_STUDIO_ELF_STACK_BYTES;
    bool stack_ok = true;
    for (uint64_t offset = 0; offset < GXOS_AARCH64_STUDIO_ELF_STACK_BYTES; offset += 4096) {
        uint64_t stack_physical = 0;
        stack_ok = stack_ok && phase2_el0_allocate_page(
            &space, owner, stack_base + offset, rw_stack, &stack_physical);
    }
    expect(stack_ok && phase2_el0_validate_stack(&space, stack_end),
           "EL0 stack is separately owned with an aligned stack top");
    expect(!phase2_el0_query_descriptor(&space, GXOS_AARCH64_STUDIO_ELF_BASE - 4096,
               &physical) &&
           !phase2_el0_query_descriptor(&space, stack_base - 4096, &physical) &&
           !phase2_el0_query_descriptor(&space, stack_end, &physical),
           "image and stack retain unmapped guard pages");

    uint64_t user_descriptor = 0;
    expect(phase2_el0_query_descriptor(&space, GXOS_AARCH64_STUDIO_ELF_BASE,
               &user_descriptor) && ((user_descriptor >> 6) & 3) == 3 &&
           (user_descriptor & (UINT64_C(1) << 54)) == 0 &&
           (user_descriptor & (UINT64_C(1) << 53)) != 0,
           "EL0 text is user-readable and executable while EL1 execute stays disabled");
    uint64_t* child_root = table_at(space.root);
    uint64_t* kernel_root = table_at(space.kernel_root);
    expect(child_root[0] != kernel_root[0] &&
           ((kernel_root[0] & UINT64_C(0x000000fffffff000)) == kPhysicalBase + 4096),
           "low identity mapping tables are copy-on-write in the child root");
    uint64_t kernel_descriptor = 0;
    const uint64_t* kernel_l1 = table_at(kernel_root[0] & UINT64_C(0x000000fffffff000));
    const uint64_t* kernel_l2 = table_at(kernel_l1[(GXOS_AARCH64_STUDIO_ELF_BASE >> 30) & 0x1ff] & UINT64_C(0x000000fffffff000));
    const uint64_t* kernel_l3 = table_at(kernel_l2[(GXOS_AARCH64_STUDIO_ELF_BASE >> 21) & 0x1ff] & UINT64_C(0x000000fffffff000));
    kernel_descriptor = kernel_l3[(GXOS_AARCH64_STUDIO_ELF_BASE >> 12) & 0x1ff];
    expect(((kernel_descriptor >> 6) & 3) == 0 &&
           (kernel_descriptor & UINT64_C(0x000000fffffff000)) == GXOS_AARCH64_STUDIO_ELF_BASE,
           "kernel root retains its original privileged identity mapping");
    expect(phase2_el0_cleanup(&space),
           "ELF mapping cleanup releases the copied page tables and user pages");
}

static void test_compiler_elf_task_preparation(kernel::scheduler::Task* owner)
{
    expect(owner && kernel::scheduler::current_task() == owner,
           "Studio ELF creator is owned by the current kernel task");

    uint8_t elf42[16384]{};
    uint8_t elf43[16384]{};
    uint32_t size42 = 0;
    uint32_t size43 = 0;
    expect(make_compiler_elf(42, elf42, sizeof(elf42), &size42) &&
           make_compiler_elf(43, elf43, sizeof(elf43), &size43) &&
           size42 == 4108 && size43 == 4108,
           "production ARM64 compiler backend and ELF writer emit 42 and 43 artifacts");

    gxos_aarch64_studio_elf_image plan42{};
    gxos_aarch64_studio_elf_image plan43{};
    expect(gxos_aarch64_studio_elf_validate(elf42, size42, &plan42) &&
           gxos_aarch64_studio_elf_validate(elf43, size43, &plan43) &&
           plan42.entry_point == UINT64_C(0x51001000) &&
           plan42.return_bits == 42 && plan43.return_bits == 43,
           "ELF validator binds the fixed entry and the actual compiler return instructions");

    const char sourceSha[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    const char artifactSha[] = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    gxos_aarch64_studio_build_identity identity42{};
    identity42.owner_identity = UINT64_C(0x52554e5341464534);
    identity42.build_generation = 100;
    identity42.artifact_size = size42;
    identity42.project_id = "com.example.runsafe4a";
    identity42.artifact_path = "build/bin/arm64/app.elf";
    identity42.package_path = "";
    identity42.package_generation = 0;
    identity42.architecture = "arm64";
    identity42.abi = "guidexos-c-abi-v1";
    identity42.source_sha256 = sourceSha;
    identity42.artifact_sha256 = artifactSha;
    set_test_owned_artifact(elf42, size42, identity42.owner_identity,
                            identity42.build_generation, 1);
    uint64_t execution42 = 0;
    expect(phase2_el0_task_create_studio_build(
               &identity42, owner->id, 10000, &execution42),
           "exact immutable Build identity creates the scheduled ELF child");
    gxos_aarch64_el0_task_result mapping42{};
    const uint64_t descUserAp = UINT64_C(3) << 6;
    const uint64_t descPxn = UINT64_C(1) << 53;
    const uint64_t descUxn = UINT64_C(1) << 54;
    expect(phase2_el0_task_query(execution42, owner->id, &mapping42) &&
           mapping42.state == kernel::scheduler::EXECUTION_CREATED &&
           mapping42.compiled_entry_point == UINT64_C(0x51001000) &&
           mapping42.el0_initial_pc == GXOS_AARCH64_STUDIO_ELF_TRAMPOLINE_VA,
           "created Build child reports the compiled entry and EL0 trampoline");
    expect((mapping42.image_entry_descriptor & 3) == 3 &&
           (mapping42.image_entry_descriptor & descUserAp) == descUserAp &&
           (mapping42.image_entry_descriptor & descPxn) != 0 &&
           (mapping42.image_entry_descriptor & descUxn) == 0 &&
           (mapping42.trampoline_descriptor & descUserAp) == descUserAp &&
           (mapping42.trampoline_descriptor & descPxn) != 0 &&
           (mapping42.trampoline_descriptor & descUxn) == 0,
           "created Build child maps the ELF entry and trampoline RX for EL0");
    const bool stackPolicyValid = (mapping42.user_stack_descriptor & 3) == 3 &&
           (mapping42.user_stack_descriptor & (UINT64_C(1) << 6)) == (UINT64_C(1) << 6) &&
           (mapping42.user_stack_descriptor & (descPxn | descUxn)) == (descPxn | descUxn) &&
           mapping42.lower_stack_guard_descriptor == 0 &&
           mapping42.upper_stack_guard_descriptor == 0;
    if (!stackPolicyValid) {
        std::printf("EL0 mapping diagnostic: stack=%016llx lower_guard=%016llx upper_guard=%016llx\n",
            static_cast<unsigned long long>(mapping42.user_stack_descriptor),
            static_cast<unsigned long long>(mapping42.lower_stack_guard_descriptor),
            static_cast<unsigned long long>(mapping42.upper_stack_guard_descriptor));
    }
    expect(stackPolicyValid,
           "created Build child maps an RW-NX stack with unmapped guards");
    gxos_aarch64_studio_build_identity staleIdentity = identity42;
    staleIdentity.build_generation++;
    uint64_t staleExecution = UINT64_MAX;
    expect(!phase2_el0_task_create_studio_build(
               &staleIdentity, owner->id, 10000, &staleExecution) && staleExecution == 0,
           "stale Build generation cannot create a child");
    staleIdentity = identity42;
    staleIdentity.source_sha256 = "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc";
    staleExecution = UINT64_MAX;
    expect(!phase2_el0_task_create_studio_build(
               &staleIdentity, owner->id, 10000, &staleExecution) && staleExecution == 0,
           "source revision mismatch cannot create a child");
    set_test_owned_artifact(elf42, size42, identity42.owner_identity,
                            identity42.build_generation, 0);
    staleExecution = UINT64_MAX;
    expect(!phase2_el0_task_create_studio_build(
               &identity42, owner->id, 10000, &staleExecution) && staleExecution == 0,
           "artifact outside the validated integer ELF profile cannot create a child");

    gxos_aarch64_studio_build_identity identity43 = identity42;
    identity43.build_generation = 101;
    set_test_owned_artifact(elf43, size43, identity43.owner_identity,
                            identity43.build_generation, 1);
    uint64_t execution43 = 0;
    expect(phase2_el0_task_create_studio_build(
               &identity43, owner->id, 10000, &execution43) &&
           execution42 != execution43,
           "a second Build generation creates a distinct scheduled child identity");
    kernel::scheduler::Task* task42 = static_cast<kernel::scheduler::Task*>(
        find_execution_task(execution42));
    kernel::scheduler::Task* task43 = static_cast<kernel::scheduler::Task*>(
        find_execution_task(execution43));
    expect(task42 && task43 && task42->execution_address_space != task43->execution_address_space &&
           task42->execution_context != task43->execution_context,
           "compiled ELF tasks have distinct scheduler contexts and private roots");

    bool images_present = task42 && task43;
    bool trampolines_valid = task42 && task43;
    for (uint32_t child = 0; child < 2; ++child) {
        kernel::scheduler::Task* task = child == 0 ? task42 : task43;
        const uint8_t* expected_elf = child == 0 ? elf42 : elf43;
        if (!task) continue;
        gxos_aarch64_el0_address_space* space =
            static_cast<gxos_aarch64_el0_address_space*>(task->execution_address_space);
        gxos_aarch64_el0_context* context =
            static_cast<gxos_aarch64_el0_context*>(task->execution_context);
        const gxos_aarch64_el0_mapping* image_mapping = nullptr;
        const gxos_aarch64_el0_mapping* entry_mapping = nullptr;
        const gxos_aarch64_el0_mapping* trampoline_mapping = nullptr;
        for (uint64_t i = 0; i < space->mapping_count; ++i) {
            if (space->mappings[i].virtual_address == GXOS_AARCH64_STUDIO_ELF_BASE + 0x1000)
                image_mapping = &space->mappings[i];
            if (space->mappings[i].virtual_address == GXOS_AARCH64_STUDIO_ELF_TRAMPOLINE_VA)
                trampoline_mapping = &space->mappings[i];
        }
        for (uint64_t i = 0; i < space->mapping_count; ++i)
            if (space->mappings[i].virtual_address == (context->entry_pc & ~UINT64_C(0xfff)))
                entry_mapping = &space->mappings[i];
        const uint8_t* code = image_mapping ? static_cast<const uint8_t*>(
            phase2_el0_host_physical_pointer(image_mapping->physical_address)) : nullptr;
        const uint8_t* trampoline = trampoline_mapping ? static_cast<const uint8_t*>(
            phase2_el0_host_physical_pointer(trampoline_mapping->physical_address)) : nullptr;
        bool code_matches = image_mapping && code;
        if (code_matches) {
            for (uint32_t i = 0; i < 12; ++i)
                if (code[i] != expected_elf[0x1000 + i]) code_matches = false;
        }
        images_present = images_present && code_matches &&
            context->entry_pc == GXOS_AARCH64_STUDIO_ELF_TRAMPOLINE_VA &&
            task->execution_state == kernel::scheduler::EXECUTION_CREATED &&
            task->execution_budget != 0 && space->page_count == 7 && space->table_count == 7;
        trampolines_valid = trampolines_valid && entry_mapping && trampoline &&
            read_le32(trampoline, 0) == UINT32_C(0xaa1f03e0) &&
            read_le32(trampoline, 8) == UINT32_C(0x93407c00) &&
            read_le32(trampoline, 12) == UINT32_C(0xd2800028) &&
            read_le32(trampoline, 16) == UINT32_C(0xd4000001) &&
            read_le32(trampoline, 20) == UINT32_C(0x14000000);
        if (entry_mapping && trampoline) {
            const uint32_t bl = read_le32(trampoline, 4);
            int64_t displacement = static_cast<int64_t>(bl & UINT32_C(0x03ffffff));
            if (displacement & INT64_C(0x02000000)) displacement |= ~INT64_C(0x03ffffff);
            const int64_t target = static_cast<int64_t>(context->entry_pc + 4) +
                                   displacement * 4;
            trampolines_valid = trampolines_valid &&
                target == static_cast<int64_t>(GXOS_AARCH64_STUDIO_ELF_BASE + 0x1000);
        }
    }
    expect(images_present,
           "ELF file bytes are copied into RX child pages and stack stays separate");
    expect(trampolines_valid,
           "EL0 entry trampoline calls gx_main, sign-extends w0, issues exit SVC, then cannot fall through");

    gxos_aarch64_el0_task_result result{};
    expect(phase2_el0_task_cancel(execution42, owner->id) &&
           phase2_el0_task_query(execution42, owner->id, &result) &&
           result.state == kernel::scheduler::EXECUTION_CANCELLED && result.result_kind ==
               kernel::scheduler::EXECUTION_RESULT_CANCEL && result.resources_cleaned,
           "cancel-before-launch cleans the compiled ELF child before reap");
    // Reap once, then ensure a repeated reap is stale and cannot release twice.
    expect(phase2_el0_task_reap(execution42, owner->id) &&
           !phase2_el0_task_reap(execution42, owner->id),
           "compiled ELF child resources and task record are reaped exactly once");
    expect(phase2_el0_task_cancel(execution43, owner->id) &&
           phase2_el0_task_query(execution43, owner->id, &result) &&
           result.state == kernel::scheduler::EXECUTION_CANCELLED &&
           result.result_kind == kernel::scheduler::EXECUTION_RESULT_CANCEL &&
           phase2_el0_task_reap(execution43, owner->id),
           "43 artifact cancellation is distinct and preserves no synthetic exit result");
    identity42.owner_identity = owner->id;
    set_test_owned_artifact(elf42, size42, owner->id, identity42.build_generation, 1);
    const uint64_t before_failure = kernel::memory::allocated_pages();
    g_allocations_before_failure = 2;
    g_fail_next_release = true;
    uint64_t failed_id = UINT64_MAX;
    const bool prepared = phase2_el0_task_prepare_studio_build(&identity42, owner->id, 10000, &failed_id);
    g_allocations_before_failure = -1;
    expect(!prepared && failed_id == 0 && !g_fail_next_release,
           "hosted partial construction reports failure when cleanup release fails");
    expect(phase2_el0_retry_construction_cleanup() == 1 &&
           phase2_el0_retry_construction_cleanup() == 0 &&
           kernel::memory::allocated_pages() == before_failure,
           "hosted deferred cleanup retries once and releases all partial pages");
    uint64_t retained_id = 0;
    expect(phase2_el0_task_prepare_studio_build(&identity42, owner->id, 10000, &retained_id) &&
           phase2_el0_task_cancel(retained_id, owner->id) &&
           phase2_el0_task_reap(retained_id, owner->id) &&
           !phase2_el0_task_reap(retained_id, owner->id),
           "hosted retained Build child cancels and releases on exactly one reap");
}

static void test_studio_async_host_simulation(kernel::scheduler::Task* task)
{
    using namespace kernel::studio_async;
    uint8_t elf[16384]{};
    uint32_t size = 0;
    expect(make_compiler_elf(42, elf, sizeof(elf), &size), "hosted compiler emits async fixture");
    uint64_t owner = open_owner();
    expect(owner && owner_current(owner) && !open_owner(), "issue one owner per task incarnation");
    set_test_owned_artifact(elf, size, owner, 777, 1);
    g_testBuildHandle = 779;
    gx_studio_build_identity_v1 identity{};
    identity.size = sizeof(identity); identity.version = 1;
    expect(build_identity(owner, 779, "com.example.runsafe4a", &identity) == GX_OK &&
           identity.owner == owner && identity.build_handle == 779 && identity.generation == 777,
           "hosted Build stand-in returns transaction identity");
    uint64_t request = 0;
    const uint64_t before_failure = kernel::memory::allocated_pages();
    g_fail_context_init = true;
    g_fail_scheduler_release = true;
    expect(prepare(owner, &identity, 10000, &request) != GX_OK && !request &&
           !g_fail_context_init && !g_fail_scheduler_release,
           "partial scheduler construction retains a failed stack release");
    expect(kernel::scheduler::retry_deferred_stack_releases() == 1 &&
           kernel::scheduler::retry_deferred_stack_releases() == 0 &&
           kernel::memory::allocated_pages() == before_failure,
           "deferred scheduler stack and partial address space release exactly once");
    auto forged = identity;
    forged.artifact_path[0] ^= 1;
    expect(prepare(owner, &forged, 10000, &request) != GX_OK && !request,
           "async preparation rejects substituted paths");
    expect(prepare(owner + 1, &identity, 10000, &request) != GX_OK && !request,
           "async preparation rejects foreign owners");
    test_source_current = false;
    expect(prepare(owner, &identity, 10000, &request) != GX_OK && !request,
           "changed saved source rejects preparation");
    test_source_current = true;
    expect(prepare(owner, &identity, 10000, &request) == GX_OK && request,
           "kernel prepares an owned request without starting a child");
    gx_studio_async_result_v1 result{};
    result.size = sizeof(result); result.version = 1;
    expect(query(owner, request, &result) == GX_OK && result.state == GX_STUDIO_CREATED &&
           result.request_id == request && result.execution_id && result.execution_id != request &&
           result.result_kind == 0, "request and execution IDs are distinct and no exit is fabricated");
    expect(query(owner + 1, request, &result) != GX_OK && release(owner, request) != GX_OK,
           "foreign query and premature release are rejected");
    const uint64_t execution = result.execution_id;
    auto wrong = identity;
    ++wrong.generation;
    expect(kernel::studio_async::start(owner + 1, request, execution, &identity) != GX_OK,
           "foreign start rejected");
    expect(kernel::studio_async::start(owner, request, execution + 1, &identity) != GX_OK,
           "wrong execution rejected");
    expect(kernel::studio_async::start(owner, request, execution, &wrong) != GX_OK,
           "stale generation rejected");
    test_source_current = false;
    expect(kernel::studio_async::start(owner, request, execution, &identity) != GX_OK &&
           query(owner, request, &result) == GX_OK && result.state == GX_STUDIO_CREATED,
           "source changed after preparation cannot start");
    test_source_current = true;
    gx_studio_async_result_v2 details{};
    details.base.size = sizeof(details); details.base.version = 2;
    expect(query_details(owner, request, &details) == GX_OK &&
           details.base.execution_id == execution && !details.base.result_kind,
           "versioned details report unstarted execution");
    details.base.size = sizeof(details) - 1;
    expect(query_details(owner, request, &details) != GX_OK, "incorrect detail size rejected");
    expect(cancel(owner, request) == GX_OK && query(owner, request, &result) == GX_OK &&
           result.state == GX_STUDIO_CANCELLED && result.result_kind == kernel::scheduler::EXECUTION_RESULT_CANCEL &&
           reap(owner, request) == GX_OK && reap(owner, request) != GX_OK &&
           release(owner, request) == GX_OK && release(owner, request) != GX_OK,
           "cancel, observe, reap and release exactly once");
    expect(kernel::studio_async::start(owner, request, execution, &identity) != GX_OK,
           "released request cannot start");
    expect(prepare(owner, &identity, 10000, &request) == GX_OK &&
           query(owner, request, &result) == GX_OK, "prepare a hosted start-failure fixture");
    kernel::scheduler::set_phase(kernel::scheduler::PHASE_IDLE);
    bool started = phase2_el0_task_start(result.execution_id, task->id) != 0;
    kernel::scheduler::set_phase(kernel::scheduler::PHASE_SCHEDULED);
    expect(!started && query(owner, request, &result) == GX_OK &&
           result.state == GX_STUDIO_START_FAILED &&
           result.result_kind == kernel::scheduler::EXECUTION_RESULT_START_FAILURE &&
           result.result_value == 0 && reap(owner, request) == GX_OK && release(owner, request) == GX_OK,
           "hosted scheduler start failure is observed and reaped without an exit result");
    const uint64_t pages = kernel::memory::allocated_pages();
    expect(prepare(owner, &identity, 10000, &request) == GX_OK,
           "prepare a child owned by a departing Studio");
    expect(query(owner, request, &result) == GX_OK &&
           kernel::studio_async::start(owner, request, result.execution_id, &identity) == GX_OK &&
           query(owner, request, &result) == GX_OK && result.state == GX_STUDIO_READY,
           "hosted authorized start makes the child runnable before owner death");
    expect(kernel::studio_async::start(owner, request, result.execution_id, &identity) != GX_OK,
           "duplicate start rejected");
    const uint64_t incarnation = task->incarnation;
    task->incarnation++;
    expect(!owner_current(owner) && query(owner, request, &result) != GX_OK,
           "reused task slot cannot access the previous application owner");
    task->incarnation = incarnation;
    task_exited(incarnation);
    expect(!owner_current(owner) && query(owner, request, &result) != GX_OK,
           "unexpected task death closes the owner");
    g_fail_next_release = true;
    maintenance();
    maintenance();
    expect(kernel::memory::allocated_pages() == pages && !owner_current(owner),
           "owner death retries cleanup and reclaims child pages");
    uint64_t next = open_owner();
    expect(next && next != owner, "reopened Studio receives a fresh owner identity");
    set_test_owned_artifact(elf, size, next, 777, 1);
    identity.size = sizeof(identity); identity.version = 1;
    expect(build_identity(next, 779, "com.example.runsafe4a", &identity) == GX_OK &&
           prepare(next, &identity, 10000, &request) == GX_OK,
           "prepare a child for normal Studio close");
    close_owner(next); maintenance(); maintenance();
    expect(!owner_current(next) && kernel::memory::allocated_pages() == pages,
           "normal close reclaims the owned child exactly once");
    g_testBuildHandle = 0;
    std::puts("Studio async scheduler results are hosted simulations.");
}

static void test_context_and_svc_exit()
{
    reset_fake_memory();
    Fixture f{};
    expect(make_fixture(&f, 21), "prepare SVC qualification fixture");
    expect(phase2_el0_validate_context(&f.space, &f.context, f.owner),
           "valid EL0 context passes entry, stack, owner and PSTATE checks");
    gxos_aarch64_el0_context changed = f.context;
    changed.address_space_id++;
    expect(!phase2_el0_validate_context(&f.space, &changed, f.owner),
           "context with the wrong address-space identity is rejected");
    changed = f.context;
    changed.owner_id++;
    expect(!phase2_el0_validate_context(&f.space, &changed, f.owner),
           "context with the wrong child owner is rejected");
    changed = f.context;
    changed.pstate = 0x5; // EL1h must never be used for a child return.
    expect(!phase2_el0_validate_context(&f.space, &changed, f.owner),
           "EL1 PSTATE is rejected for an EL0 return");
    changed = f.context;
    changed.entry_pc = GXOS_AARCH64_EL0_USER_BASE + 0x2000;
    expect(!phase2_el0_validate_context(&f.space, &changed, f.owner),
           "data address cannot be used as an EL0 entry point");
    changed = f.context;
    changed.sp_el0 = GXOS_AARCH64_EL0_USER_BASE + 0x3000;
    expect(!phase2_el0_validate_context(&f.space, &changed, f.owner),
           "guard address cannot be used as an EL0 stack pointer");
    expect(!phase2_el0_validate_context(&f.space, &f.context, f.owner + 1),
           "lifecycle owner must match the address-space owner");

    expect(phase2_el0_begin_context(&f.space, &f.context, f.owner),
           "validated context activates its child-owned root");
    expect(g_current_root == f.space.root && f.space.state == GXOS_AARCH64_EL0_SPACE_ACTIVE,
           "TTBR0 selects the child root before EL0 entry");
    expect(!phase2_el0_cleanup(&f.space),
           "active address-space resources cannot be freed");

    uint64_t frame[31] = {};
    frame[0] = 42;
    frame[8] = GXOS_AARCH64_EL0_EXIT_SERVICE;
    gxos_aarch64_el0_context* returned = nullptr;
    const uint64_t svc_esr = UINT64_C(0x15) << 26;
    expect(phase2_el0_dispatch_exception(frame, GXOS_AARCH64_EL0_VECTOR_LOWER_SYNC_A64,
           svc_esr, f.context.entry_pc + 20, 0x3c0, 0, &returned),
           "expected SVC is accepted from an active EL0 child");
    expect(returned == &f.context && f.context.state == GXOS_AARCH64_EL0_CONTEXT_EXITED &&
           f.context.exit_value == 42 && f.context.fault_esr == svc_esr &&
           f.context.fault_elr == f.context.entry_pc + 20 &&
           f.context.fault_spsr == 0x3c0,
           "exit service preserves the child-provided result and exception state");
    expect(g_current_root == f.space.kernel_root &&
           f.space.state == GXOS_AARCH64_EL0_SPACE_TERMINAL,
           "SVC return restores the kernel root before lifecycle cleanup");
    expect(phase2_el0_cleanup(&f.space), "completed child resources are reclaimed");
    expect(phase2_el0_cleanup(&f.space), "cleanup remains idempotent");
}

static void run_fault_case(uint64_t owner, uint64_t vector, uint64_t esr,
                           uint64_t expected_reason, const char* label)
{
    reset_fake_memory();
    Fixture f{};
    expect(make_fixture(&f, owner), "prepare lower-EL fault fixture");
    expect(phase2_el0_begin_context(&f.space, &f.context, owner),
           "fault fixture activates its child address space");
    uint64_t frame[31] = {};
    frame[0] = 77;
    frame[8] = 99;
    gxos_aarch64_el0_context* returned = nullptr;
    expect(phase2_el0_dispatch_exception(frame, vector, esr,
           f.context.entry_pc, 0x3c0, UINT64_C(0xdead0000), &returned), label);
    expect(returned == &f.context && f.context.state == GXOS_AARCH64_EL0_CONTEXT_FAULTED &&
           f.context.fault_reason == expected_reason && f.context.fault_esr == esr &&
           f.context.fault_elr == f.context.entry_pc && f.context.fault_spsr == 0x3c0 &&
           f.context.fault_far == UINT64_C(0xdead0000),
           "lower-EL fault records ESR, ELR, SPSR, FAR and terminal state");
    expect(g_current_root == f.space.kernel_root,
           "fault path restores kernel mappings before returning");
    expect(phase2_el0_cleanup(&f.space), "faulted child resources are reclaimed");
}

static void test_faults_and_owner_integrity()
{
    run_fault_case(31, GXOS_AARCH64_EL0_VECTOR_LOWER_SYNC_A64,
                   UINT64_C(0x15) << 26, GXOS_AARCH64_EL0_FAULT_UNSUPPORTED_SVC,
                   "unsupported SVC is rejected and terminates the child");
    run_fault_case(32, GXOS_AARCH64_EL0_VECTOR_LOWER_SYNC_A64,
                   UINT64_C(0x20) << 26, GXOS_AARCH64_EL0_FAULT_INSTRUCTION_ABORT,
                   "EL0 instruction abort becomes a child fault");
    run_fault_case(33, GXOS_AARCH64_EL0_VECTOR_LOWER_SYNC_A64,
                   UINT64_C(0x24) << 26, GXOS_AARCH64_EL0_FAULT_DATA_ABORT,
                   "EL0 data abort becomes a child fault");
    run_fault_case(34, GXOS_AARCH64_EL0_VECTOR_LOWER_SYNC_A64,
                   UINT64_C(0x00) << 26, GXOS_AARCH64_EL0_FAULT_UNEXPECTED_SYNC,
                   "unexpected lower-EL synchronous exception becomes a child fault");
    run_fault_case(35, GXOS_AARCH64_EL0_VECTOR_LOWER_IRQ_A64,
                   0, GXOS_AARCH64_EL0_FAULT_UNEXPECTED_INTERRUPT,
                   "unexpected lower-EL IRQ is contained as a child fault");

    reset_fake_memory();
    Fixture f{};
    expect(make_fixture(&f, 36), "prepare exit ownership fixture");
    expect(phase2_el0_begin_context(&f.space, &f.context, f.owner),
           "exit ownership fixture enters active state");
    uint64_t frame[31] = {};
    frame[0] = 42;
    frame[8] = GXOS_AARCH64_EL0_EXIT_SERVICE;
    gxos_aarch64_el0_context* returned = nullptr;
    f.context.owner_id++;
    expect(!phase2_el0_dispatch_exception(frame, GXOS_AARCH64_EL0_VECTOR_LOWER_SYNC_A64,
           UINT64_C(0x15) << 26, f.context.entry_pc + 20, 0x3c0, 0, &returned),
           "exit from a context with mismatched child ownership is rejected");
    f.context.owner_id = f.owner;
    expect(phase2_el0_dispatch_exception(frame, GXOS_AARCH64_EL0_VECTOR_LOWER_SYNC_A64,
           UINT64_C(0x15) << 26, f.context.entry_pc + 20, 0x3c0, 0, &returned),
           "restored owner can deliver the real SVC result");
    expect(f.context.exit_value == 42 && f.context.state == GXOS_AARCH64_EL0_CONTEXT_EXITED,
           "correct owner retains the actual child exit result");
    expect(phase2_el0_cleanup(&f.space), "owned child cleanup succeeds after exit");
}

static void test_invalid_descriptors_and_repeated_cleanup()
{
    reset_fake_memory();
    Fixture malformed{};
    expect(phase2_el0_address_space_create(&malformed.space, 41),
           "create address space for malformed descriptor control");
    uint64_t* root = table_at(malformed.space.root);
    root[128] = (kPhysicalBase + 0x7000) | 1; // Block descriptor at an L0 table slot.
    uint64_t pa = 0;
    expect(!phase2_el0_allocate_page(&malformed.space, 41, GXOS_AARCH64_EL0_USER_BASE,
           GXOS_AARCH64_EL0_PAGE_READ | GXOS_AARCH64_EL0_PAGE_EXECUTE, &pa),
           "invalid block descriptor is rejected where a table is required");
    root[128] = (kPhysicalBase + 0x7000) | 3; // Table-shaped, but not owned by this child.
    expect(!phase2_el0_allocate_page(&malformed.space, 41, GXOS_AARCH64_EL0_USER_BASE,
           GXOS_AARCH64_EL0_PAGE_READ | GXOS_AARCH64_EL0_PAGE_EXECUTE, &pa),
           "unowned page-table descriptor is rejected without dereferencing it");
    root[128] = 0;
    expect(phase2_el0_cleanup(&malformed.space),
           "malformed-tree address-space cleanup remains bounded");

    reset_fake_memory();
    Fixture corrupted{};
    expect(make_fixture(&corrupted, 42), "create mapping for invalid leaf descriptor test");
    uint64_t* root_table = table_at(corrupted.space.root);
    uint64_t* l1 = table_at(root_table[128] & UINT64_C(0x000000fffffff000));
    uint64_t* l2 = table_at(l1[0] & UINT64_C(0x000000fffffff000));
    uint64_t* l3 = table_at(l2[0] & UINT64_C(0x000000fffffff000));
    l3[0] ^= UINT64_C(1) << 53; // Corrupt the EL1 execute-never code descriptor.
    expect(!phase2_el0_query_descriptor(&corrupted.space,
           GXOS_AARCH64_EL0_USER_BASE, &pa),
           "descriptor mismatch is rejected by the page-table walker");
    expect(phase2_el0_cleanup(&corrupted.space),
           "corrupted child page tables remain owned and cleanable");

    reset_fake_memory();
    gxos_aarch64_el0_address_space bounded{};
    expect(phase2_el0_address_space_create(&bounded, 43),
           "create address space for resource ceiling control");
    bool all_pages_allocated = true;
    for (uint32_t i = 0; i < 16; ++i) {
        uint64_t physical = 0;
        if (!phase2_el0_allocate_page(&bounded, 43,
                GXOS_AARCH64_EL0_USER_BASE + static_cast<uint64_t>(i) * 4096,
                GXOS_AARCH64_EL0_PAGE_READ, &physical)) all_pages_allocated = false;
    }
    uint64_t seventeenth = 0;
    expect(all_pages_allocated && bounded.page_count == 16 && bounded.mapping_count == 16 &&
           !phase2_el0_allocate_page(&bounded, 43,
               GXOS_AARCH64_EL0_USER_BASE + UINT64_C(0x10000),
               GXOS_AARCH64_EL0_PAGE_READ, &seventeenth),
           "bounded child page and mapping limits fail closed");
    expect(phase2_el0_cleanup(&bounded), "resource ceiling fixture releases all owned pages");

    reset_fake_memory();
    const uint64_t initial_free = kernel::memory::free_pages();
    for (uint32_t iteration = 0; iteration < 24; ++iteration) {
        Fixture f{};
        expect(make_fixture(&f, 100 + iteration), "repeated create and map cycle succeeds");
        expect(phase2_el0_cleanup(&f.space), "repeated cleanup cycle succeeds");
        expect(kernel::memory::free_pages() == initial_free,
               "repeated child cleanup returns every allocated page");
    }
}

static void test_kernel_and_mmio_negative_probes()
{
    reset_fake_memory();
    const uint64_t initial_free = kernel::memory::free_pages();
    gxos_aarch64_el0_negative_probe_result kernel_result{};
    expect(phase2_el0_run_negative_probe(GXOS_AARCH64_EL0_PROBE_KERNEL_DATA,
                                         0, &kernel_result),
           "kernel-data probe observes the simulated lower-EL permission fault");
    expect(kernel_result.far == UINT64_C(0x00300000),
           "kernel-data negative probe records its protected address");
    expect(((kernel_result.esr >> 26) & UINT64_C(0x3f)) == UINT64_C(0x24) &&
           (kernel_result.esr & UINT64_C(0x7f)) == UINT64_C(0x0f) &&
           kernel_result.elr == GXOS_AARCH64_EL0_USER_BASE + 16 &&
           kernel_result.spsr == UINT64_C(0x3c0),
           "kernel-data probe requires an EL0 read permission fault at the L3 leaf");
    expect(kernel_result.context_state == GXOS_AARCH64_EL0_CONTEXT_FAULTED &&
           kernel_result.fault_reason == GXOS_AARCH64_EL0_FAULT_DATA_ABORT &&
           kernel_result.child_identity != 0 && kernel_result.owner_id != 0 &&
           !kernel_result.target_access_succeeded,
           "kernel-data fault is attributed to the actual child and terminal fault state");
    expect(((kernel_result.kernel_descriptor >> 6) & UINT64_C(3)) == 2 &&
           ((kernel_result.kernel_descriptor >> 2) & UINT64_C(7)) == 1 &&
           (kernel_result.kernel_descriptor & (UINT64_C(1) << 10)) != 0 &&
           (kernel_result.kernel_descriptor & (UINT64_C(1) << 54)) != 0,
           "kernel-data target is present, accessible EL1-only normal read-only memory");
    expect(kernel_result.kernel_root_restored && kernel_result.cleanup_succeeded &&
           kernel_result.data_pages_before_cleanup == 2 &&
           kernel_result.table_pages_before_cleanup > 0 &&
           phase2_mmu_current_root() == phase2_mmu_root() &&
           kernel::memory::free_pages() == initial_free,
           "kernel-data probe restores the kernel root and releases every page");

    reset_fake_memory();
    const uint64_t mmio_free = kernel::memory::free_pages();
    gxos_aarch64_el0_negative_probe_result mmio_result{};
    expect(phase2_el0_run_negative_probe(GXOS_AARCH64_EL0_PROBE_DEVICE_MMIO,
                                         UINT64_C(0x08000000), &mmio_result),
           "GIC-distributor probe observes the simulated lower-EL permission fault");
    expect(mmio_result.far == UINT64_C(0x08000000),
           "MMIO negative probe records the protected device address");
    expect(((mmio_result.esr >> 26) & UINT64_C(0x3f)) == UINT64_C(0x24) &&
           (mmio_result.esr & UINT64_C(0x7f)) == UINT64_C(0x0f) &&
           mmio_result.elr == GXOS_AARCH64_EL0_USER_BASE + 16 &&
           mmio_result.spsr == UINT64_C(0x3c0),
           "MMIO probe requires an EL0 read permission fault at the L3 leaf");
    expect(((mmio_result.kernel_descriptor >> 6) & UINT64_C(3)) == 0 &&
           ((mmio_result.kernel_descriptor >> 2) & UINT64_C(7)) == 0 &&
           (mmio_result.kernel_descriptor & (UINT64_C(1) << 10)) != 0 &&
           (mmio_result.kernel_descriptor & (UINT64_C(1) << 54)) != 0,
           "MMIO target is present, accessible EL1-only device memory");
    expect(mmio_result.kernel_root_restored && mmio_result.cleanup_succeeded &&
           !mmio_result.target_access_succeeded &&
           phase2_mmu_current_root() == phase2_mmu_root() &&
           kernel::memory::free_pages() == mmio_free,
           "MMIO probe restores the kernel root and releases every page");
}

static void allocate_scheduler_pages(uint64_t pages, uint64_t* base)
{
    if (!base || pages != 2) { if (base) *base = 0; return; }
    for (uint32_t i = 0; i < 16; ++i) {
        if (g_scheduler_stack_used[i]) continue;
        g_scheduler_stack_used[i] = true;
        for (uint32_t j = 0; j < sizeof(g_scheduler_stacks[i]); ++j)
            g_scheduler_stacks[i][j] = 0;
        *base = reinterpret_cast<uint64_t>(g_scheduler_stacks[i]);
        return;
    }
    *base = 0;
}

static bool release_scheduler_pages(uint64_t base, uint64_t pages)
{
    if (g_fail_scheduler_release) { g_fail_scheduler_release = false; return false; }
    if (pages != 2) return false;
    for (uint32_t i = 0; i < 16; ++i) {
        if (reinterpret_cast<uint64_t>(g_scheduler_stacks[i]) != base ||
            !g_scheduler_stack_used[i]) continue;
        g_scheduler_stack_used[i] = false;
        return true;
    }
    return false;
}

static void* find_execution_task(uint64_t execution_id)
{
    if (execution_id == 0) return nullptr;
    for (uint32_t i = 0; i < 16; ++i) {
        kernel::scheduler::Task* task = kernel::scheduler::task_at(i);
        if (task && task->execution_id != 0 && task->execution_id == execution_id) return task;
    }
    return nullptr;
}

static void test_scheduled_el0_runtime_host_simulation()
{
    reset_fake_memory();
    for (uint32_t i = 0; i < 16; ++i) g_scheduler_stack_used[i] = false;
    g_scheduler_context_count = 0;
    g_scheduler_switch_count = 0;
    g_host_counter = 0;
    g_timer_start_count = 0;
    kernel::scheduler::Config config{
        allocate_scheduler_pages, 2, 1, UINT64_C(1000000), release_scheduler_pages
    };
    expect(kernel::scheduler::initialize(config),
           "common scheduler accepts the hosted EL0 runtime fixture configuration");
    expect(phase2_el0_task_runtime_ready(),
           "EL0 runtime is ready after scheduler initialization before the first task exists");
    kernel::scheduler::Task* owner = kernel::scheduler::create_task(
        501, "hosted-owner", kernel_owner_entry, nullptr, true);
    expect(owner != nullptr, "create a kernel task as child launch owner");
    kernel::scheduler::set_phase(kernel::scheduler::PHASE_SCHEDULED);
    expect(kernel::scheduler::prepare_interrupt_contexts(),
           "prepare the owner's common scheduler exception context");
    kernel::scheduler::start();
    expect(kernel::scheduler::current_task() == owner,
           "common scheduler owns the current launch task");
    expect(phase2_el0_task_runtime_ready(),
           "EL0 runtime reports its timer and scheduler dependencies ready");
    test_compiler_elf_task_preparation(owner);
    test_studio_async_host_simulation(owner);

    uint64_t finite_id = 0;
    uint64_t loop_id = 0;
    uint64_t cancel_before_id = 0;
    uint64_t cancel_running_id = 0;
    uint64_t fault_id = 0;
    expect(!phase2_el0_task_create_fixture(
               GXOS_AARCH64_EL0_FIXTURE_FINITE_PREEMPTION, 502, 10000, &finite_id),
           "reject child creation from an unowned launch task");
    expect(!phase2_el0_task_create_fixture(
               GXOS_AARCH64_EL0_FIXTURE_FINITE_PREEMPTION, owner->id, 999, &finite_id),
           "reject a child budget below the configured minimum");
    const uint8_t simd_payload[] = { 0x00, 0x28, 0x20, 0x1e }; // fadd s0, s0, s0
    expect(!phase2_el0_task_create(simd_payload, sizeof(simd_payload), owner->id,
                                   10000, &finite_id),
           "reject SIMD payloads until the child context owns FP/SIMD state");
    expect(phase2_el0_task_create_fixture(
               GXOS_AARCH64_EL0_FIXTURE_FINITE_PREEMPTION, owner->id, 10000, &finite_id) &&
           phase2_el0_task_create_fixture(
               GXOS_AARCH64_EL0_FIXTURE_NONCOOPERATIVE, owner->id, 1000, &loop_id) &&
           phase2_el0_task_create_fixture(
               GXOS_AARCH64_EL0_FIXTURE_CANCELLATION, owner->id, 5000, &cancel_before_id) &&
           phase2_el0_task_create_fixture(
               GXOS_AARCH64_EL0_FIXTURE_CANCELLATION, owner->id, 5000, &cancel_running_id) &&
           phase2_el0_task_create_fixture(
               GXOS_AARCH64_EL0_FIXTURE_PROTECTED_MEMORY_FAULT, owner->id, 5000, &fault_id),
           "create five trusted EL0 child contexts without making them runnable");

    kernel::scheduler::Task* finite = static_cast<kernel::scheduler::Task*>(
        find_execution_task(finite_id));
    kernel::scheduler::Task* loop = static_cast<kernel::scheduler::Task*>(
        find_execution_task(loop_id));
    kernel::scheduler::Task* cancel_before = static_cast<kernel::scheduler::Task*>(
        find_execution_task(cancel_before_id));
    kernel::scheduler::Task* cancel_running = static_cast<kernel::scheduler::Task*>(
        find_execution_task(cancel_running_id));
    kernel::scheduler::Task* fault = static_cast<kernel::scheduler::Task*>(
        find_execution_task(fault_id));
    expect(finite && loop && cancel_before && cancel_running && fault &&
           finite->execution_address_space != loop->execution_address_space &&
           finite->execution_context != loop->execution_context &&
           finite->owner_id == owner->id && loop->owner_id == owner->id,
           "each child owns a distinct context and address space under its parent identity");

    gxos_aarch64_el0_task_result result{};
    expect(!phase2_el0_task_start(UINT64_C(0xdead), owner->id),
           "reject start for a stale execution identity");
    expect(phase2_el0_task_query(finite_id, owner->id, &result) &&
           result.state == kernel::scheduler::EXECUTION_CREATED &&
           result.result_kind == kernel::scheduler::EXECUTION_RESULT_NONE,
           "created children remain non-runnable with no completion value");

    expect(phase2_el0_task_start(finite_id, owner->id),
           "make a fully validated child runnable through the common scheduler");
    g_host_counter = 10;
    expect(kernel::scheduler::timer_interrupt_at(g_interrupt_frame, g_host_counter) != nullptr &&
           kernel::scheduler::current_task() == finite &&
           finite->execution_state == kernel::scheduler::EXECUTION_READY,
           "host-simulated timer selection enters a ready EL0 task's kernel trampoline");
    gxos_aarch64_el0_context* finite_context =
        static_cast<gxos_aarch64_el0_context*>(finite->execution_context);
    gxos_aarch64_el0_address_space* finite_space =
        static_cast<gxos_aarch64_el0_address_space*>(finite->execution_address_space);
    expect(phase2_el0_begin_context(finite_space, finite_context, finite_context->owner_id),
           "validated child activation binds EL0 state to the selected scheduler task");

    bool repeated_preemptions = true;
    // The architectural counter is 64-bit and wraps. A short resident interval
    // that crosses UINT64_MAX must still be charged as modular elapsed ticks.
    g_host_counter = UINT64_MAX - UINT64_C(49);
    expect(kernel::scheduler::mark_el0_running(finite, g_host_counter),
           "record the initial EL0 entry immediately before counter wrap");
    uint64_t child_registers[31]{};
    child_registers[19] = UINT64_C(0x19191919);
    repeated_preemptions = phase2_el0_suspend_for_schedule(
        child_registers, finite_context->entry_pc, 0x340, finite_context->sp_el0) &&
        kernel::scheduler::timer_interrupt_at(g_interrupt_frame, UINT64_C(50)) != nullptr &&
        kernel::scheduler::current_task() == owner && finite->execution_consumed == 100;
    g_host_counter = 200;
    void* resumed = kernel::scheduler::timer_interrupt_at(g_interrupt_frame, g_host_counter);
    repeated_preemptions = repeated_preemptions &&
        kernel::scheduler::current_task() == finite && resumed &&
        (reinterpret_cast<uintptr_t>(resumed) & 1) != 0 &&
        phase2_el0_resume_for_schedule(finite_space, finite_context, finite_context->owner_id) &&
        kernel::scheduler::mark_el0_resumed(finite, g_host_counter) &&
        phase2_mmu_current_root() == finite_space->root;
    expect(repeated_preemptions && phase2_mmu_current_root() == finite_space->root,
           "host-simulated preemption restores the matching child root and GPR context");

    child_registers[19] = UINT64_C(0x20202020);
    repeated_preemptions = repeated_preemptions &&
        phase2_el0_suspend_for_schedule(child_registers, finite_context->entry_pc + 4,
                                        0x340, finite_context->sp_el0) &&
        kernel::scheduler::timer_interrupt_at(g_interrupt_frame, 500) != nullptr &&
        kernel::scheduler::current_task() == owner && finite->execution_consumed == 400;
    g_host_counter = 600;
    resumed = kernel::scheduler::timer_interrupt_at(g_interrupt_frame, g_host_counter);
    repeated_preemptions = repeated_preemptions && resumed &&
        (reinterpret_cast<uintptr_t>(resumed) & 1) != 0 &&
        phase2_el0_resume_for_schedule(finite_space, finite_context, finite_context->owner_id) &&
        kernel::scheduler::mark_el0_resumed(finite, g_host_counter);
    expect(repeated_preemptions && finite->execution_state == kernel::scheduler::EXECUTION_RUNNING,
           "a second independently saved EL0 frame resumes without losing ownership");

    uint64_t svc_frame[31]{};
    svc_frame[0] = 42;
    svc_frame[8] = GXOS_AARCH64_EL0_EXIT_SERVICE;
    gxos_aarch64_el0_context* returned_context = nullptr;
    expect(phase2_el0_dispatch_exception(
               svc_frame, GXOS_AARCH64_EL0_VECTOR_LOWER_SYNC_A64,
               UINT64_C(0x15) << 26, finite_context->entry_pc + 24,
               0x340, 0, &returned_context) && returned_context == finite_context &&
           kernel::scheduler::mark_el0_returning(finite, 700) &&
           phase2_el0_task_finish_exception(finite),
           "normal SVC completion keeps the child's actual return value and cleans its space");
    g_host_counter = 700;
    expect(kernel::scheduler::timer_interrupt_at(g_interrupt_frame, g_host_counter) != nullptr &&
           kernel::scheduler::current_task() == owner,
           "finished child returns control through the normal scheduler timer path");
    expect(phase2_el0_task_query(finite_id, owner->id, &result) &&
           result.state == kernel::scheduler::EXECUTION_COMPLETED &&
           result.result_kind == kernel::scheduler::EXECUTION_RESULT_EXIT &&
           result.result_value == 42 && result.resources_cleaned &&
           result.scheduled_counter_ticks == 500 && result.preemption_count == 2 &&
           result.el0_timer_interrupt_count == 2 && result.el0_entry_count == 1 &&
           result.el0_resume_count == 2 && result.address_space_id != 0 &&
           result.user_page_count == 2 && result.kernel_root_restored,
           "completion preserves exit 42 and reports wrapped ticks, child preemptions, resumes, and root restoration");
    expect(!phase2_el0_task_cancel(finite_id, owner->id) &&
           !kernel::scheduler::complete_el0_task(
               finite, kernel::scheduler::EXECUTION_COMPLETED,
               kernel::scheduler::EXECUTION_RESULT_EXIT, 43),
           "cancellation after exit and duplicate completion cannot replace the real result");
    expect(phase2_el0_task_reap(finite_id, owner->id) &&
           !kernel::scheduler::request_el0_cancel(finite),
           "reaping releases the inactive kernel stack and rejects the stale task pointer");

    expect(phase2_el0_task_cancel(cancel_before_id, owner->id) &&
           phase2_el0_task_query(cancel_before_id, owner->id, &result) &&
           result.state == kernel::scheduler::EXECUTION_CANCELLED &&
           result.result_kind == kernel::scheduler::EXECUTION_RESULT_CANCEL &&
           result.result_value == 0 && result.resources_cleaned,
           "cancellation before launch is terminal only after address-space cleanup");
    expect(phase2_el0_task_reap(cancel_before_id, owner->id),
           "cancelled unlaunched task can be reaped once");

    expect(phase2_el0_task_start(loop_id, owner->id),
           "start the non-cooperative trusted loop through scheduler ownership");
    g_host_counter = 800;
    expect(kernel::scheduler::timer_interrupt_at(g_interrupt_frame, g_host_counter) != nullptr &&
           kernel::scheduler::current_task() == loop,
           "scheduler dispatches the non-cooperative child fixture");
    gxos_aarch64_el0_context* loop_context =
        static_cast<gxos_aarch64_el0_context*>(loop->execution_context);
    gxos_aarch64_el0_address_space* loop_space =
        static_cast<gxos_aarch64_el0_address_space*>(loop->execution_address_space);
    expect(phase2_el0_begin_context(loop_space, loop_context, loop_context->owner_id) &&
           kernel::scheduler::mark_el0_running(loop, g_host_counter) &&
           phase2_el0_suspend_for_schedule(child_registers, loop_context->entry_pc,
                                           0x340, loop_context->sp_el0) &&
           kernel::scheduler::timer_interrupt_at(g_interrupt_frame, 1801) != nullptr &&
           kernel::scheduler::current_task() == owner &&
           loop->execution_state == kernel::scheduler::EXECUTION_TIMED_OUT &&
           phase2_el0_task_finish_preempted(loop),
           "a non-cooperative loop is stopped at the child budget on a simulated timer IRQ");
    expect(phase2_el0_task_query(loop_id, owner->id, &result) &&
           result.state == kernel::scheduler::EXECUTION_TIMED_OUT &&
           result.result_kind == kernel::scheduler::EXECUTION_RESULT_TIMEOUT &&
           result.result_value == 0 && result.resources_cleaned,
           "timeout is distinct from exit and never fabricates an exit value");
    expect(!phase2_el0_task_cancel(loop_id, owner->id) &&
           phase2_el0_task_reap(loop_id, owner->id),
           "timeout wins over later cancellation and remains reapable");

    expect(phase2_el0_task_start(cancel_running_id, owner->id),
           "start the separate cancellation target");
    g_host_counter = 1900;
    expect(kernel::scheduler::timer_interrupt_at(g_interrupt_frame, g_host_counter) != nullptr &&
           kernel::scheduler::current_task() == cancel_running,
           "cancellation target becomes scheduler owned");
    gxos_aarch64_el0_context* cancel_context =
        static_cast<gxos_aarch64_el0_context*>(cancel_running->execution_context);
    gxos_aarch64_el0_address_space* cancel_space =
        static_cast<gxos_aarch64_el0_address_space*>(cancel_running->execution_address_space);
    expect(phase2_el0_begin_context(cancel_space, cancel_context, cancel_context->owner_id) &&
           kernel::scheduler::mark_el0_running(cancel_running, g_host_counter) &&
           phase2_el0_suspend_for_schedule(child_registers, cancel_context->entry_pc,
                                           0x340, cancel_context->sp_el0) &&
           kernel::scheduler::timer_interrupt_at(g_interrupt_frame, 2000) != nullptr &&
           kernel::scheduler::current_task() == owner &&
           phase2_el0_task_cancel(cancel_running_id, owner->id),
           "external cancellation terminates a preempted non-cooperative child");
    expect(phase2_el0_task_query(cancel_running_id, owner->id, &result) &&
           result.state == kernel::scheduler::EXECUTION_CANCELLED &&
           result.result_kind == kernel::scheduler::EXECUTION_RESULT_CANCEL &&
           result.result_value == 0 && result.resources_cleaned &&
           phase2_el0_task_reap(cancel_running_id, owner->id),
           "preempted cancellation records no synthetic child return and reaps cleanly");

    expect(phase2_el0_task_start(fault_id, owner->id), "start the protected-memory fault fixture");
    g_host_counter = 2100;
    expect(kernel::scheduler::timer_interrupt_at(g_interrupt_frame, g_host_counter) != nullptr &&
           kernel::scheduler::current_task() == fault,
           "fault fixture enters through the common scheduler");
    gxos_aarch64_el0_context* fault_context =
        static_cast<gxos_aarch64_el0_context*>(fault->execution_context);
    gxos_aarch64_el0_address_space* fault_space =
        static_cast<gxos_aarch64_el0_address_space*>(fault->execution_address_space);
    expect(phase2_el0_begin_context(fault_space, fault_context, fault_context->owner_id) &&
           kernel::scheduler::mark_el0_running(fault, g_host_counter),
           "fault fixture owns an active child root before its simulated access");
    gxos_aarch64_el0_context* fault_return = nullptr;
    expect(phase2_el0_dispatch_exception(
               child_registers, GXOS_AARCH64_EL0_VECTOR_LOWER_SYNC_A64,
               (UINT64_C(0x24) << 26) | UINT64_C(0x0f),
               fault_context->entry_pc + 4, 0x340, UINT64_C(0x40000000), &fault_return) &&
           kernel::scheduler::mark_el0_returning(fault, 2150) &&
           fault_return == fault_context && phase2_el0_task_finish_exception(fault),
           "protected-memory exception becomes a fault result and restores the kernel root");
    g_host_counter = 2200;
    kernel::scheduler::timer_interrupt_at(g_interrupt_frame, g_host_counter);
    expect(kernel::scheduler::current_task() == owner &&
           phase2_el0_task_query(fault_id, owner->id, &result) &&
           result.state == kernel::scheduler::EXECUTION_FAULTED &&
           result.result_kind == kernel::scheduler::EXECUTION_RESULT_FAULT &&
           result.result_value == GXOS_AARCH64_EL0_FAULT_DATA_ABORT &&
           result.resources_cleaned && !phase2_el0_task_cancel(fault_id, owner->id) &&
           phase2_el0_task_reap(fault_id, owner->id),
           "fault wins over later cancellation and remains distinguishable after cleanup");

    uint64_t final_budget_id = 0;
    expect(phase2_el0_task_create_fixture(
               GXOS_AARCH64_EL0_FIXTURE_FINITE_PREEMPTION, owner->id, 1000,
               &final_budget_id) &&
           phase2_el0_task_start(final_budget_id, owner->id),
           "create and start a child with a finite final-return budget");
    kernel::scheduler::Task* final_budget = static_cast<kernel::scheduler::Task*>(
        find_execution_task(final_budget_id));
    g_host_counter = 2300;
    expect(final_budget &&
           kernel::scheduler::timer_interrupt_at(g_interrupt_frame, g_host_counter) != nullptr &&
           kernel::scheduler::current_task() == final_budget,
           "dispatch the final-return budget fixture");
    gxos_aarch64_el0_context* final_budget_context =
        static_cast<gxos_aarch64_el0_context*>(final_budget->execution_context);
    gxos_aarch64_el0_address_space* final_budget_space =
        static_cast<gxos_aarch64_el0_address_space*>(final_budget->execution_address_space);
    uint64_t final_budget_svc_frame[31]{};
    final_budget_svc_frame[0] = 42;
    final_budget_svc_frame[8] = GXOS_AARCH64_EL0_EXIT_SERVICE;
    gxos_aarch64_el0_context* final_budget_return = nullptr;
    g_host_counter = 2300;
    expect(phase2_el0_begin_context(final_budget_space, final_budget_context,
                                    final_budget_context->owner_id) &&
           kernel::scheduler::mark_el0_running(final_budget, g_host_counter) &&
           phase2_el0_dispatch_exception(
               final_budget_svc_frame, GXOS_AARCH64_EL0_VECTOR_LOWER_SYNC_A64,
               UINT64_C(0x15) << 26, final_budget_context->entry_pc + 24,
               0x340, 0, &final_budget_return) &&
           final_budget_return == final_budget_context,
           "capture an exit after the child budget without a preceding timer interrupt");
    g_host_counter = 3301;
    expect(kernel::scheduler::mark_el0_returning(final_budget, g_host_counter) &&
           phase2_el0_task_finish_exception(final_budget) &&
           final_budget->execution_state == kernel::scheduler::EXECUTION_TIMED_OUT &&
           final_budget->execution_result_kind == kernel::scheduler::EXECUTION_RESULT_TIMEOUT &&
           final_budget->execution_result == 0 && final_budget->resources_cleaned,
           "the final return-time counter closes the budget and suppresses a late exit value");
    g_host_counter = 3400;
    expect(kernel::scheduler::timer_interrupt_at(g_interrupt_frame, g_host_counter) != nullptr &&
           kernel::scheduler::current_task() == owner &&
           phase2_el0_task_query(final_budget_id, owner->id, &result) &&
           result.state == kernel::scheduler::EXECUTION_TIMED_OUT &&
           result.result_kind == kernel::scheduler::EXECUTION_RESULT_TIMEOUT &&
           result.result_value == 0 && result.resources_cleaned &&
           phase2_el0_task_reap(final_budget_id, owner->id),
           "reap the final-return timeout after scheduler handoff");

    expect(g_timer_start_count == 6, // Five lifecycle starts and one hosted Studio owner-death start.
           "each started execution arms the existing architectural timer path");
    std::printf("EL0 scheduled-task controls used hosted timer/exception simulation; no native proof.\n");
}

} // namespace

namespace kernel { namespace compiler { namespace BareMetalBuildService {
// Hosted stand-in for the Build service; the service has its own production-backed tests.
bool build_identity(uint64_t owner, gx_build_handle handle, const char* project,
                    gx_studio_build_identity_v1* output)
{
    if (!output || output->size < sizeof(*output) || output->version != 1 || !project ||
        owner != g_testOwnedArtifact.ownerIdentity ||
        handle != (g_testBuildHandle ? g_testBuildHandle : g_testOwnedArtifact.buildGeneration) ||
        std::strcmp(project, g_testOwnedArtifact.projectId)) return false;
    gx_studio_build_identity_v1 value{};
    value.size = sizeof(value); value.version = 1;
    value.owner = owner; value.build_handle = handle; value.generation = g_testOwnedArtifact.buildGeneration;
    value.artifact_size = g_testOwnedArtifact.artifactSize;
    value.package_generation = g_testOwnedArtifact.packageGeneration;
    std::snprintf(value.project_id, sizeof(value.project_id), "%s", project);
    std::snprintf(value.artifact_path, sizeof(value.artifact_path), "%s", g_testOwnedArtifact.artifactPath);
    std::snprintf(value.package_path, sizeof(value.package_path), "%s", g_testOwnedArtifact.packagePath);
    std::snprintf(value.architecture, sizeof(value.architecture), "%s", g_testOwnedArtifact.architecture);
    std::snprintf(value.abi, sizeof(value.abi), "%s", g_testOwnedArtifact.abi);
    std::snprintf(value.source_sha256, sizeof(value.source_sha256), "%s", g_testOwnedArtifact.sourceSha256);
    std::snprintf(value.artifact_sha256, sizeof(value.artifact_sha256), "%s", g_testOwnedArtifact.artifactSha256);
    *output = value;
    return true;
}
void abandon_owner(uint64_t) {} // Retained snapshot release remains observable in this simulation.
bool source_current(uint64_t owner, gx_build_handle handle)
{
    return test_source_current && owner == g_testOwnedArtifact.ownerIdentity &&
        handle == (g_testBuildHandle ? g_testBuildHandle : g_testOwnedArtifact.buildGeneration);
}
static uint64_t test_retained_token;
static uint64_t test_next_token = 1;
bool retain_artifact(uint64_t owner, gx_build_handle handle, const char* project,
                     uint64_t* token, OwnedArtifactView* output)
{
    if (!token || !output || !project || test_retained_token || !owner ||
        owner != g_testOwnedArtifact.ownerIdentity ||
        handle != (g_testBuildHandle ? g_testBuildHandle : g_testOwnedArtifact.buildGeneration) ||
        std::strcmp(project, g_testOwnedArtifact.projectId) != 0) return false;
    *token = test_retained_token = test_next_token++;
    *output = g_testOwnedArtifact;
    return true;
}
bool release_artifact(uint64_t owner, uint64_t token)
{
    if (!token || token != test_retained_token || owner != g_testOwnedArtifact.ownerIdentity) return false;
    test_retained_token = 0;
    return true;
}
bool current_artifact(uint64_t owner_identity, uint64_t build_generation,
                      const char* project_id, const char* artifact_path,
                      uint64_t artifact_size, const char* architecture,
                      const char* abi, const char* package_path,
                      uint64_t package_generation, const char* artifact_sha256,
                      OwnedArtifactView* output)
{
    if (output) *output = {};
    if (!output || !project_id || !artifact_path || !architecture || !abi ||
        !package_path || !artifact_sha256 || owner_identity != g_testOwnedArtifact.ownerIdentity ||
        build_generation != g_testOwnedArtifact.buildGeneration ||
        artifact_size != g_testOwnedArtifact.artifactSize ||
        std::strcmp(project_id, g_testOwnedArtifact.projectId) != 0 ||
        std::strcmp(artifact_path, g_testOwnedArtifact.artifactPath) != 0 ||
        std::strcmp(architecture, g_testOwnedArtifact.architecture) != 0 ||
        std::strcmp(abi, g_testOwnedArtifact.abi) != 0 ||
        std::strcmp(package_path, g_testOwnedArtifact.packagePath) != 0 ||
        package_generation != g_testOwnedArtifact.packageGeneration ||
        std::strcmp(artifact_sha256, g_testOwnedArtifact.artifactSha256) != 0) return false;
    *output = g_testOwnedArtifact;
    return true;
}
} } }

extern "C" void* phase2_el0_host_physical_pointer(uint64_t physical_address)
{
    if (physical_address < kPhysicalBase || (physical_address & 0xfff) != 0) return nullptr;
    const uint64_t offset = physical_address - kPhysicalBase;
    if (offset >= static_cast<uint64_t>(kArenaPages) * 4096) return nullptr;
    return g_physical_pages[offset / 4096];
}

namespace kernel {
namespace memory {

bool allocate_pages(uint64_t pages, uint64_t* base)
{
    if (g_allocations_before_failure == 0) return false;
    if (g_allocations_before_failure > 0) --g_allocations_before_failure;
    if (!base || pages == 0 || pages > kArenaPages) return false;
    for (uint32_t i = 2; i + pages <= kArenaPages; ++i) {
        bool available = true;
        for (uint64_t j = 0; j < pages; ++j) if (g_page_allocated[i + j]) available = false;
        if (!available) continue;
        for (uint64_t j = 0; j < pages; ++j) g_page_allocated[i + j] = true;
        *base = kPhysicalBase + static_cast<uint64_t>(i) * 4096;
        return true;
    }
    return false;
}

bool allocate_pages_at(uint64_t, uint64_t) { return false; }
bool release_pages(uint64_t base, uint64_t pages)
{
    if (g_fail_next_release) {
        g_fail_next_release = false;
        return false;
    }
    if (base < kPhysicalBase || (base & 0xfff) || pages == 0) return false;
    const uint64_t first = (base - kPhysicalBase) / 4096;
    if (first + pages > kArenaPages) return false;
    for (uint64_t i = 0; i < pages; ++i) {
        if (!g_page_allocated[first + i] || first + i < 2) return false;
    }
    for (uint64_t i = 0; i < pages; ++i) g_page_allocated[first + i] = false;
    return true;
}
bool is_reserved(uint64_t, uint64_t) { return false; }
bool ready() { return true; }
uint64_t total_pages() { return kArenaPages - 2; }
uint64_t free_pages()
{
    uint64_t result = 0;
    for (uint32_t i = 2; i < kArenaPages; ++i) if (!g_page_allocated[i]) ++result;
    return result;
}
uint64_t allocated_pages() { return total_pages() - free_pages(); }
uint64_t allocation_count() { return allocated_pages(); }

} // namespace memory
} // namespace kernel

uint64_t phase2_mmu_root() { return kPhysicalBase; }
uint64_t phase2_mmu_current_root() { return g_current_root; }
uint64_t phase2_mmu_descriptor_for(uint64_t virtual_address)
{
    const uint64_t physical = virtual_address & UINT64_C(0x000000fffffff000);
    const uint64_t attribute = virtual_address == UINT64_C(0x08000000) ? 0 : 1;
    const uint64_t ap = virtual_address == UINT64_C(0x00300000) ? (UINT64_C(2) << 6) : 0;
    return physical | UINT64_C(3) | (attribute << 2) | ap | (UINT64_C(3) << 8) |
           (UINT64_C(1) << 10) | (UINT64_C(1) << 53) | (UINT64_C(1) << 54);
}
uint8_t phase2_mmu_activate_root(uint64_t root)
{
    if ((root & 0xfff) != 0 || !phase2_el0_host_physical_pointer(root)) return 0;
    g_current_root = root;
    return 1;
}
extern "C" void phase3_serial_print(const char*) {}
extern "C" void phase3_serial_hex(uint64_t) {}
extern "C" uint64_t phase3_el0_enter(gxos_aarch64_el0_context*) { return 0; }

void phase3_timer_start() { ++g_timer_start_count; }
uint32_t phase3_timer_irq() { return 30; }
uint64_t phase3_timer_frequency() { return UINT64_C(1000000); }
uint64_t phase3_timer_count() { return 0; }
uint64_t phase3_timer_counter() { return g_host_counter; }

namespace kernel {
namespace arch {

interrupt_state_t irq_save()
{
    const interrupt_state_t previous = g_host_irq_enabled ? 1 : 0;
    g_host_irq_enabled = false;
    return previous;
}
void irq_restore(interrupt_state_t state) { g_host_irq_enabled = state != 0; }
void irq_enable() { g_host_irq_enabled = true; }
void irq_disable() { g_host_irq_enabled = false; }
void idle() {}
void memory_barrier() {}
const char* interface_name() { return "host-simulated-arm64"; }

void* context_init(uint64_t stack_base, uint64_t stack_size,
                   thread_entry_t entry, void* argument)
{
    if (g_fail_context_init) { g_fail_context_init = false; return nullptr; }
    if (!entry || g_scheduler_context_count >= 32) return nullptr;
    SchedulerMockContext* context = &g_scheduler_contexts[g_scheduler_context_count++];
    context->stack_base = stack_base;
    context->stack_size = stack_size;
    context->entry = entry;
    context->argument = argument;
    return context;
}

void context_switch(void** old_context, void*)
{
    ++g_scheduler_switch_count;
    if (old_context) *old_context = &g_context_switch_marker;
}

bool interrupt_frame_save(void* frame, void* destination)
{
    if (!frame || !destination) return false;
    uint64_t* target = static_cast<uint64_t*>(destination);
    for (uint32_t i = 0; i < kInterruptContextWords; ++i) target[i] = 0;
    const uint64_t* source = static_cast<const uint64_t*>(frame);
    for (uint32_t i = 0; i < 31; ++i) target[i] = source[i];
    return true;
}

bool context_to_interrupt(void* context, void* destination)
{
    if (!context || !destination) return false;
    uint64_t* target = static_cast<uint64_t*>(destination);
    for (uint32_t i = 0; i < kInterruptContextWords; ++i) target[i] = 0;
    target[0] = reinterpret_cast<uint64_t>(context);
    return true;
}

} // namespace arch
} // namespace kernel

int main()
{
    reset_fake_memory();
    test_studio_elf_validation_negatives();
    test_permissions_and_ownership();
    test_studio_fixed_address_is_private();
    test_context_and_svc_exit();
    test_faults_and_owner_integrity();
    test_invalid_descriptors_and_repeated_cleanup();
    test_kernel_and_mmio_negative_probes();
    test_scheduled_el0_runtime_host_simulation();
    if (g_failures != 0) {
        std::printf("AARCH64_EL0_HOST_FAIL assertions=%llu failures=%llu\n",
               static_cast<unsigned long long>(g_assertions),
               static_cast<unsigned long long>(g_failures));
        return 1;
    }
    std::printf("AARCH64_EL0_HOST_PASS assertions=%llu scope=structural-and-hosted-scheduler-simulation\n",
           static_cast<unsigned long long>(g_assertions));
    return 0;
}

// Host-side MMU register stubs are structural models only.

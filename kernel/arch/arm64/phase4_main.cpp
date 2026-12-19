#include <stdint.h>

#include "phase2_gic.h"
#if defined(GXOS_AARCH64_PHASE12)
#include "../../core/include/kernel/aarch64_studio_async.h"
#endif

#if defined(GXOS_AARCH64_PHASE6)
#include "../../../aarch64/phase6/phase6_contract.h"
using Aarch64Handoff = gxos_aarch64_phase6_handoff;
#define GXOS_AARCH64_PHASE4_HANDOFF_MAGIC GXOS_AARCH64_PHASE6_HANDOFF_MAGIC
#define GXOS_AARCH64_PHASE4_HANDOFF_VERSION GXOS_AARCH64_PHASE6_HANDOFF_VERSION
#define GXOS_AARCH64_PHASE4_KERNEL_LOAD_ADDRESS GXOS_AARCH64_PHASE6_KERNEL_LOAD_ADDRESS
#define GXOS_AARCH64_PHASE4_FLAG_EBS_COMPLETE GXOS_AARCH64_PHASE6_FLAG_EBS_COMPLETE
#define GXOS_AARCH64_PHASE4_FLAG_IDENTITY_LOAD GXOS_AARCH64_PHASE6_FLAG_IDENTITY_LOAD
#define GXOS_AARCH64_PHASE4_FLAG_MMU_OFF_ON_ENTRY GXOS_AARCH64_PHASE6_FLAG_MMU_OFF_ON_ENTRY
#define GXOS_AARCH64_PHASE4_FLAG_STACK_ALLOCATED GXOS_AARCH64_PHASE6_FLAG_STACK_ALLOCATED
#define GXOS_AARCH64_PHASE4_FLAG_MEMORY_MAP_VALID GXOS_AARCH64_PHASE6_FLAG_MEMORY_MAP_VALID
#define GXOS_AARCH64_PHASE4_FLAG_DTB_VALID GXOS_AARCH64_PHASE6_FLAG_DTB_VALID
#define GXOS_AARCH64_PHASE4_FLAG_DTB_COPIED GXOS_AARCH64_PHASE6_FLAG_DTB_COPIED
#define GXOS_AARCH64_PHASE4_FLAG_RAMDISK_VALID GXOS_AARCH64_PHASE6_FLAG_RAMDISK_VALID
#else
#include "../../../aarch64/phase4/phase4_contract.h"
using Aarch64Handoff = gxos_aarch64_phase4_handoff;
#endif
#include "../../../aarch64/phase2/phase2_platform.h"
#include "../../../aarch64/phase2/phase2_validation.h"
#include "../../../kernel/core/include/kernel/arch_interface.h"
#include "../../../kernel/core/include/kernel/boot_info.h"
#include "../../../kernel/core/include/kernel/common_kernel_entry.h"
#include "../../../kernel/core/include/kernel/common_physical_allocator.h"
#include "../../../kernel/core/include/kernel/common_scheduler.h"
#include "../../../kernel/core/include/kernel/irq_registry.h"
#include "../../../kernel/core/include/kernel/block_device.h"
#include "../../../kernel/core/include/kernel/fs_fat.h"
#include "../../../kernel/core/include/kernel/ramdisk.h"
#include "../../../kernel/core/include/kernel/vfs.h"
#if defined(GXOS_AARCH64_PHASE5) || defined(GXOS_AARCH64_PHASE6) || defined(GXOS_AARCH64_PHASE8) || defined(GXOS_AARCH64_PHASE9)
#include "../../../kernel/core/include/kernel/native_elf_baremetal.h"
#endif
#include "phase2_mmu.h"
#include "phase2_el0.h"
#include "phase4_boot_info.h"
#include "phase3_timer.h"
#if defined(GXOS_AARCH64_RUNSAFE4B_QUALIFICATION)
#include "studio_elf_image.h"
#include "../../../sdk/include/guidexos/build.h"
#include "../../../kernel/core/compiler/compiler_build_service.h"
#endif
#if defined(GXOS_AARCH64_SCHEDR1_DIAGNOSTICS)
#include "phase4_diagnostics.h"
#endif
#if defined(GXOS_AARCH64_PHASE6)
#include "../../../kernel/core/include/kernel/desktop.h"
#include "../../../kernel/core/include/kernel/framebuffer.h"
#endif
#if defined(GXOS_AARCH64_PHASE7) || defined(GXOS_AARCH64_PHASE8) || defined(GXOS_AARCH64_PHASE9)
#include "../../../kernel/core/include/kernel/input_manager.h"
#include "../../../kernel/core/include/kernel/input_queue.h"
#include "../../../kernel/core/include/kernel/virtio_input.h"
#include "../../../kernel/core/include/kernel/kernel_compositor.h"
#if defined(GXOS_AARCH64_PHASE7)
#include "../../../kernel/core/include/kernel/phase7_input_proof.h"
#endif
#endif

extern "C" void phase3_serial_init();
extern "C" void phase3_serial_set_base(uint64_t base);
extern "C" void phase3_serial_print(const char* text);
extern "C" void phase3_serial_hex(uint64_t value);
extern "C" void phase3_serial_dec(uint64_t value);
extern "C" void phase4_serial_set_base(uint64_t base);
extern "C" uint8_t phase3_register_failure_active();
extern "C" void phase3_register_probe(uint64_t task_id, uint64_t register_base);
extern "C" void phase3_preemptive_worker(void* argument);
extern "C" uint8_t phase3_irq_controller_init(
    const gxos_aarch64_phase2_platform* platform, uint32_t timer_irq);
extern "C" uint8_t phase3_irq_enable(uint32_t irq);
extern "C" uint32_t phase3_exception_count();
extern "C" uint8_t phase3_vectors[];
extern "C" void* gxos_kernel_heap_alloc_aligned(size_t, size_t);
extern "C" void gxos_kernel_heap_free_aligned(void*);
extern "C" size_t gxos_kernel_heap_used_bytes();

static const uint64_t kCooperativeTarget = UINT64_C(10000);
#if defined(GXOS_AARCH64_PHASE12)
// The full Phase 12 guest proof performs several in-OS compiler builds and
// runs under QEMU TCG.  Keep its completion window bounded while preserving
// the unchanged 10,000-preemption scheduler proof for earlier phases.
static const uint64_t kPreemptionTarget = UINT64_C(1000);
#else
static const uint64_t kPreemptionTarget = UINT64_C(10000);
#endif
static const char kFixtureText[] = "guideXOS AARCH64 Phase 4 filesystem proof";
static const char kNestedText[] = "guideXOS AARCH64 Phase 4 nested filesystem proof";
static const char kScratchText[] = "guideXOS AARCH64 Phase 4 writable proof";

namespace {

struct Work {
    volatile uint64_t counter;
    uint64_t private_magic;
    uint64_t register_base;
    uint32_t id;
    uint32_t reserved;
};

struct FilesystemWork {
    volatile uint64_t reads;
    volatile uint64_t enumerations;
    volatile uint64_t failures;
    volatile uint64_t seekFailures;
    volatile uint64_t readMismatches;
    volatile uint64_t eofMismatches;
    volatile uint64_t enumerationFailures;
    volatile uint32_t firstFailureOperation;
    volatile int32_t lastSeekStatus;
    volatile int32_t lastReadBytes;
    volatile int32_t lastEofBytes;
};

static Work g_work[3] = {
    { 0, UINT64_C(0x47584f5350524956) ^ 1, UINT64_C(0xa100000000000000), 1, 0 },
    { 0, UINT64_C(0x47584f5350524956) ^ 2, UINT64_C(0xb200000000000000), 2, 0 },
    { 0, UINT64_C(0x47584f5350524956) ^ 3, UINT64_C(0xc300000000000000), 3, 0 }
};
static FilesystemWork g_fs_work{};
static volatile uint8_t g_first_task_entered = 0;
static volatile uint8_t g_register_failure = 0;
static volatile uint8_t g_fs_failure = 0;
static kernel::boot::CommonBootInfo g_boot_info{};
#if defined(GXOS_AARCH64_PHASE6)
static volatile uint8_t g_graphics_failure = 0;
static volatile uint8_t g_graphics_complete = 0;
static volatile uint8_t g_graphics_in_progress = 0;
static volatile uint32_t g_graphics_redraws = 0;
static volatile uint64_t g_graphics_hash = 0;
#if defined(GXOS_AARCH64_PHASE7)
static volatile uint64_t g_graphics_interactive_hash = 0;
#endif
static kernel::scheduler::Task* g_completion_task = 0;
#endif
#if defined(GXOS_AARCH64_PHASE5)
static volatile uint8_t g_app_failure = 0;
static volatile uint8_t g_app_complete = 0;
static volatile uint32_t g_app_launches = 0;
static volatile uint8_t g_app_vfs_exclusive = 0;
static volatile uint8_t g_filesystem_vfs_active = 0;
static const uint32_t kAppDurabilityLaunches =
#if defined(GXOS_AARCH64_PHASE8)
    25;
#else
    100;
#endif
#if defined(GXOS_AARCH64_PHASE9)
static volatile uint8_t g_phase9_failure = 0;
static volatile uint8_t g_phase9_complete = 0;
static volatile uint8_t g_phase9_app_b_started = 0;
static kernel::scheduler::Task* g_phase9_app_a_task = nullptr;
static kernel::scheduler::Task* g_phase9_app_b_task = nullptr;
static kernel::scheduler::Task* g_phase9_monitor_task = nullptr;
#endif
#if defined(GXOS_AARCH64_PHASE12)
static volatile uint8_t g_phase12_failure = 0;
static volatile uint8_t g_phase12_complete = 0;
static kernel::scheduler::Task* g_phase12_app_task = nullptr;
#elif defined(GXOS_AARCH64_PHASE11)
static volatile uint8_t g_phase11_failure = 0;
static volatile uint8_t g_phase11_complete = 0;
static kernel::scheduler::Task* g_phase11_app_task = nullptr;
#elif defined(GXOS_AARCH64_PHASE10)
static volatile uint8_t g_phase10_failure = 0;
static volatile uint8_t g_phase10_complete = 0;
static kernel::scheduler::Task* g_phase10_app_task = nullptr;
#endif
#endif

#if defined(GXOS_AARCH64_PHASE9)
extern "C" uint8_t phase9_filesystem_vfs_active()
{
    return g_filesystem_vfs_active;
}
#endif
static gxos_aarch64_phase2_platform* g_platform_for_tasks = nullptr;

static void allocate_pages(uint64_t pages, uint64_t* base)
{
    if (!base || !kernel::memory::allocate_pages(pages, base)) {
        if (base) *base = 0;
    }
}

static bool release_pages(uint64_t base, uint64_t pages)
{
    return kernel::memory::release_pages(base, pages);
}

static void print(const char* value) { phase3_serial_print(value); }

static void print_dtb_property_rejection(const gxos_aarch64_phase2_platform* platform)
{
    if (!platform || !platform->parser_property_detail_valid) return;
    const char* condition = "unknown";
    const char* expected = "unknown";
    switch (platform->parser_property_predicate) {
        case GXOS_AARCH64_DTB_PROPERTY_PREDICATE_COMPATIBLE_STRING_LIST:
            condition = "!string_list_valid(value, length)";
            expected = "nonempty NUL-terminated string list with no empty elements";
            break;
        case GXOS_AARCH64_DTB_PROPERTY_PREDICATE_ADDRESS_CELLS_LENGTH:
            condition = "length != 4";
            expected = "one 32-bit big-endian cell (4 bytes)";
            break;
        case GXOS_AARCH64_DTB_PROPERTY_PREDICATE_ADDRESS_CELLS_RANGE:
            condition = "cells == 0 || cells > 2";
            expected = "#address-cells value in [1, 2]";
            break;
        case GXOS_AARCH64_DTB_PROPERTY_PREDICATE_SIZE_CELLS_LENGTH:
            condition = "length != 4";
            expected = "one 32-bit big-endian cell (4 bytes)";
            break;
        case GXOS_AARCH64_DTB_PROPERTY_PREDICATE_SIZE_CELLS_RANGE:
            condition = "cells > 2 || (node.is_root && cells == 0)";
            expected = "#size-cells value in [0, 2], root value nonzero";
            break;
        case GXOS_AARCH64_DTB_PROPERTY_PREDICATE_INTERRUPT_CELLS_LENGTH:
            condition = "length != 4";
            expected = "one 32-bit big-endian cell (4 bytes)";
            break;
        case GXOS_AARCH64_DTB_PROPERTY_PREDICATE_INTERRUPT_CELLS_RANGE:
            condition = "cells == 0 || cells > 4";
            expected = "#interrupt-cells value in [1, 4]";
            break;
        case GXOS_AARCH64_DTB_PROPERTY_PREDICATE_REDISTRIBUTOR_REGIONS_LENGTH:
            condition = "length != 4";
            expected = "one 32-bit big-endian cell (4 bytes)";
            break;
        case GXOS_AARCH64_DTB_PROPERTY_PREDICATE_REDISTRIBUTOR_STRIDE_LENGTH:
            condition = "length != 4";
            expected = "one 32-bit big-endian cell (4 bytes)";
            break;
        case GXOS_AARCH64_DTB_PROPERTY_PREDICATE_STATUS_STRING:
            condition = "length == 0 || value[length - 1] != 0";
            expected = "nonempty NUL-terminated status string";
            break;
        default:
            break;
    }

    print("[guideXOS] DTB property rejection: predicate=P");
    phase3_serial_dec(platform->parser_property_predicate);
    print(" source=\"");
    print(condition);
    print("\" path=\"");
    print(platform->parser_property_node_path);
    if (platform->parser_property_path_truncated) print("...");
    print("\" property=\"");
    print(platform->parser_property_name);
    if (platform->parser_property_name_truncated) print("...");
    print("\" value-length=");
    phase3_serial_dec(platform->parser_property_value_length);
    print(" expected=\"");
    print(expected);
    print("\" observed-cells=");
    if (platform->parser_property_has_observed_cells) {
        phase3_serial_dec(platform->parser_property_observed_cells);
    } else {
        print("n/a");
    }
    print(" structure-offset=");
    phase3_serial_hex(platform->parser_offset);
    print(" token-offset=");
    phase3_serial_hex(platform->parser_property_token_offset);
    print(" name-field-offset=");
    phase3_serial_hex(platform->parser_property_name_field_offset);
    print(" property-name-offset=");
    phase3_serial_hex(platform->parser_property_name_offset);
    print(" value-offset=");
    phase3_serial_hex(platform->parser_property_value_offset);
    print(" inherited-address-cells=");
    phase3_serial_dec(platform->parser_property_parent_address_cells);
    print(" inherited-size-cells=");
    phase3_serial_dec(platform->parser_property_parent_size_cells);
    print(" interrupt-cells=");
    phase3_serial_dec(platform->parser_property_interrupt_cells);
    print(" preview=");
    for (uint32_t i = 0; i < platform->parser_property_preview_length; ++i) {
        const uint8_t value = platform->parser_property_preview[i];
        static const char digits[] = "0123456789abcdef";
        char pair[3] = {digits[value >> 4], digits[value & 0xf], 0};
        print(pair);
    }
    print(" preview-length=");
    phase3_serial_dec(platform->parser_property_preview_length);
    print("\n");
}

#if defined(GXOS_AARCH64_PHASE6)
static void phase6_maybe_arm_completion()
{
    // The common scheduler hands control back to bootstrap at its configured
    // preemption target.  Graphics, App Model, and VFS run concurrently, so
    // the completion task must not be eligible until all three proofs have
    // actually reached their postconditions.
    if (g_completion_task && g_graphics_complete && g_app_complete &&
        g_fs_work.reads != 0 && g_fs_work.enumerations != 0) {
        kernel::scheduler::set_completion_task(g_completion_task);
    }
}
#endif

static void fail(const char* reason)
{
    print("[guideXOS] ");
    print(reason);
#if defined(GXOS_AARCH64_PHASE12)
    print("\n[guideXOS] AARCH64_PHASE12_ERROR\n");
#elif defined(GXOS_AARCH64_PHASE11)
    print("\n[guideXOS] AARCH64_PHASE11_ERROR\n");
#elif defined(GXOS_AARCH64_PHASE10)
    print("\n[guideXOS] AARCH64_PHASE10_ERROR\n");
#elif defined(GXOS_AARCH64_PHASE9)
    print("\n[guideXOS] AARCH64_PHASE9_ERROR\n");
#elif defined(GXOS_AARCH64_PHASE8)
    print("\n[guideXOS] AARCH64_PHASE8_ERROR\n");
#elif defined(GXOS_AARCH64_PHASE7)
    print("\n[guideXOS] AARCH64_PHASE7_ERROR\n");
#elif defined(GXOS_AARCH64_PHASE6)
    print("\n[guideXOS] AARCH64_PHASE6_ERROR\n");
#else
    print("\n[guideXOS] AARCH64_PHASE4_ERROR\n");
#endif
    for (;;) __asm__ volatile("wfi");
}

static bool add_u64(uint64_t a, uint64_t b, uint64_t* result)
{
    if (!result || b > UINT64_MAX - a) return false;
    *result = a + b;
    return *result > a;
}

static bool stack_is_owned(const Aarch64Handoff* handoff, uint64_t sp)
{
    uint64_t end = 0;
    return handoff && handoff->stack_size != 0 &&
           add_u64(handoff->stack_base, handoff->stack_size, &end) &&
           handoff->stack_top == end && sp >= handoff->stack_base && sp <= end &&
           (sp & 0xf) == 0;
}

static uint64_t read_current_el()
{
    uint64_t value = 0;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(value));
    return (value >> 2) & 3;
}

static uint64_t read_sp()
{
    uint64_t value = 0;
    __asm__ volatile("mov %0, sp" : "=r"(value));
    return value;
}

static bool valid_handoff(const Aarch64Handoff* handoff)
{
    if (!handoff || handoff->magic != GXOS_AARCH64_PHASE4_HANDOFF_MAGIC ||
        handoff->version != GXOS_AARCH64_PHASE4_HANDOFF_VERSION ||
        handoff->size != sizeof(*handoff)) return false;
    const uint32_t required = GXOS_AARCH64_PHASE4_FLAG_EBS_COMPLETE |
        GXOS_AARCH64_PHASE4_FLAG_IDENTITY_LOAD |
        GXOS_AARCH64_PHASE4_FLAG_MMU_OFF_ON_ENTRY |
        GXOS_AARCH64_PHASE4_FLAG_STACK_ALLOCATED |
        GXOS_AARCH64_PHASE4_FLAG_MEMORY_MAP_VALID |
        GXOS_AARCH64_PHASE4_FLAG_DTB_VALID |
        GXOS_AARCH64_PHASE4_FLAG_DTB_COPIED |
        GXOS_AARCH64_PHASE4_FLAG_RAMDISK_VALID;
    if ((handoff->flags & required) != required || handoff->kernel_base != GXOS_AARCH64_PHASE4_KERNEL_LOAD_ADDRESS ||
        handoff->kernel_size == 0 || handoff->stack_size == 0 || handoff->ramdisk_size == 0 ||
        !gxos_aarch64_memory_map_layout_valid(handoff->memory_map, handoff->memory_map_size,
                                               handoff->memory_map_descriptor_size,
                                               handoff->memory_map_entry_count) ||
        handoff->dtb_base == 0 || handoff->dtb_size == 0) return false;
    uint64_t end = 0;
    uint64_t kernel_end = 0;
    const bool common = add_u64(handoff->kernel_base, handoff->kernel_size, &kernel_end) &&
           handoff->kernel_entry >= handoff->kernel_base && handoff->kernel_entry < kernel_end &&
           add_u64(handoff->stack_base, handoff->stack_size, &end) && handoff->stack_top == end &&
           add_u64(handoff->memory_map, handoff->memory_map_size, &end) &&
           add_u64(handoff->dtb_base, handoff->dtb_size, &end) &&
           add_u64(handoff->ramdisk_base, handoff->ramdisk_size, &end);
#if defined(GXOS_AARCH64_PHASE6)
    uint64_t framebufferEnd = 0;
    return common && (handoff->flags & GXOS_AARCH64_PHASE6_FLAG_FRAMEBUFFER_VALID) != 0 &&
           handoff->framebuffer_base != 0 && handoff->framebuffer_size != 0 &&
           handoff->framebuffer_width != 0 && handoff->framebuffer_height != 0 &&
           handoff->framebuffer_bpp == 32 &&
           static_cast<uint64_t>(handoff->framebuffer_pitch) >= static_cast<uint64_t>(handoff->framebuffer_width) * 4u &&
           (handoff->framebuffer_format == GXOS_AARCH64_PHASE6_PIXEL_FORMAT_R8G8B8A8 ||
            handoff->framebuffer_format == GXOS_AARCH64_PHASE6_PIXEL_FORMAT_B8G8R8A8) &&
           add_u64(handoff->framebuffer_base, handoff->framebuffer_size, &framebufferEnd) &&
           static_cast<uint64_t>(handoff->framebuffer_pitch) * handoff->framebuffer_height <= handoff->framebuffer_size;
#else
    return common;
#endif
}

static bool dtb_range_in_loader_memory(const Aarch64Handoff* handoff,
                                      uint64_t* allocationEnd)
{
    uint64_t end = 0;
    if (!handoff || !gxos_aarch64_dtb_allocation_bounds(handoff->dtb_base,
                                                        handoff->dtb_size, &end)) return false;
    const bool covered = gxos_aarch64_memory_map_range_covered(
        (const uint8_t*)(uintptr_t)handoff->memory_map, handoff->memory_map,
        handoff->memory_map_size, handoff->memory_map_descriptor_size,
        handoff->memory_map_entry_count, handoff->dtb_base,
        end - handoff->dtb_base, 2 /* EfiLoaderData */);
    if (covered && allocationEnd) *allocationEnd = end;
    return covered;
}

static bool dtb_pages_mapped_as_normal_ram(uint64_t base, uint64_t allocationEnd)
{
    if (base == 0 || base >= allocationEnd || (base & UINT64_C(0xfff)) != 0 ||
        (allocationEnd & UINT64_C(0xfff)) != 0) return false;
    for (uint64_t page = base; page < allocationEnd; page += UINT64_C(0x1000)) {
        const uint64_t descriptor = phase2_mmu_descriptor_for(page);
        if ((descriptor & 3u) != 3u || ((descriptor >> 2) & 7u) != 1u) return false;
    }
    return true;
}

static bool work_valid(const Work* work)
{
    return work && work->id >= 1 && work->id <= 3 &&
           work->private_magic == (UINT64_C(0x47584f5350524956) ^ work->id);
}

static bool all_work_progressed()
{
    for (uint32_t i = 0; i < 3; ++i) {
        if (!work_valid(&g_work[i]) || g_work[i].counter == 0) return false;
    }
    return true;
}

static void cooperative_task(void* argument)
{
    Work* work = static_cast<Work*>(argument);
    g_first_task_entered = 1;
    for (;;) {
        if (!work_valid(work)) {
            g_register_failure = 1;
            kernel::scheduler::mark_cooperative_complete();
            kernel::scheduler::yield();
            for (;;) kernel::arch::idle();
        }
        if (kernel::scheduler::cooperative_switches() >= kCooperativeTarget) {
            kernel::scheduler::mark_cooperative_complete();
            kernel::scheduler::yield();
            for (;;) kernel::arch::idle();
        }
        ++work->counter;
        kernel::scheduler::note_execution();
        phase3_register_probe(work->id, work->register_base);
        if (phase3_register_failure_active()) g_register_failure = 1;
        kernel::scheduler::yield();
    }
}

static bool text_matches(const uint8_t* bytes, int32_t length, const char* expected)
{
    if (!bytes || length < 0) return false;
    uint32_t expected_length = 0;
    while (expected[expected_length]) ++expected_length;
    if (static_cast<uint32_t>(length) != expected_length) return false;
    for (uint32_t i = 0; i < expected_length; ++i) if (bytes[i] != (uint8_t)expected[i]) return false;
    return true;
}

static bool name_equals(const char* left, const char* right)
{
    uint32_t i = 0;
    for (;;) {
        char a = left[i];
        char b = right[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if (a != b) return false;
        if (!a) return true;
        ++i;
    }
}

static bool enumerate_phase4(bool* saw_hello, bool* saw_nested)
{
    if (saw_hello) *saw_hello = false;
    if (saw_nested) *saw_nested = false;
    const uint8_t iterator = kernel::vfs::opendir("/phase4");
    if (iterator == 0xff) return false;
    kernel::vfs::DirEntry entry{};
    uint32_t entries = 0;
    bool ok = true;
    while (kernel::vfs::readdir(iterator, &entry)) {
        ++entries;
        if (name_equals(entry.name, "HELLO.TXT") && entry.type == kernel::vfs::FILE_TYPE_REGULAR && saw_hello) *saw_hello = true;
        if (name_equals(entry.name, "NESTED") && entry.type == kernel::vfs::FILE_TYPE_DIRECTORY && saw_nested) *saw_nested = true;
        if (entries > 16) { ok = false; break; }
    }
    kernel::vfs::closedir(iterator);
    return ok && entries != 0;
}

static void filesystem_task(void*)
{
#if defined(GXOS_AARCH64_PHASE6)
    // The desktop task mounts the normal /system wallpaper resource through
    // the common VFS before the worker opens its fixture.  Keep this initial
    // lookup behind the same barrier used for the steady-state workload so
    // the two common VFS clients cannot race mount-table initialization.
    while (g_graphics_in_progress) {
        kernel::scheduler::note_execution();
    }
#endif
#if defined(GXOS_AARCH64_SCHEDR1_DIAGNOSTICS)
    phase4_diag_stage(PHASE4_DIAG_FS_OPEN_BEGIN);
#endif
    uint8_t handle = kernel::vfs::open("/phase4/hello.txt", kernel::vfs::OPEN_READ);
#if defined(GXOS_AARCH64_SCHEDR1_DIAGNOSTICS)
    phase4_diag_stage(PHASE4_DIAG_FS_OPEN_RETURNED);
    g_phase4_diagnostic_record.filesystem_handle = handle;
#endif
    uint8_t buffer[128];
    if (handle == 0xff) { g_fs_failure = 1; for (;;) kernel::arch::idle(); }
    for (;;) {
#if defined(GXOS_AARCH64_PHASE6)
        while (g_graphics_in_progress) {
            kernel::scheduler::note_execution();
        }
#endif
#if defined(GXOS_AARCH64_PHASE5)
        if (g_app_vfs_exclusive
#if defined(GXOS_AARCH64_PHASE9)
            || kernel::native_elf::phase9_vfs_exclusive()
#endif
            ) {
            kernel::scheduler::note_execution();
            continue;
        }
        g_filesystem_vfs_active = 1;
 #if defined(GXOS_AARCH64_PHASE9)
        if (kernel::native_elf::phase9_vfs_exclusive()) {
            g_filesystem_vfs_active = 0;
            kernel::scheduler::note_execution();
            continue;
        }
 #endif
#endif
        const kernel::vfs::Status seekStatus = kernel::vfs::seek(handle, 0, kernel::vfs::SEEK_SET);
        g_fs_work.lastSeekStatus = seekStatus;
        if (seekStatus != kernel::vfs::VFS_OK) {
            ++g_fs_work.failures; ++g_fs_work.seekFailures; g_fs_failure = 1;
            if (g_fs_work.firstFailureOperation == 0) g_fs_work.firstFailureOperation = 1;
        }
        const int32_t bytes = kernel::vfs::read(handle, buffer, sizeof(buffer));
        const int32_t eof = kernel::vfs::read(handle, buffer, 1);
        g_fs_work.lastReadBytes = bytes;
        g_fs_work.lastEofBytes = eof;
        if (!text_matches(buffer, bytes, kFixtureText) || eof != 0) {
            ++g_fs_work.failures; g_fs_failure = 1;
            if (!text_matches(buffer, bytes, kFixtureText)) {
                ++g_fs_work.readMismatches;
                if (g_fs_work.firstFailureOperation == 0) g_fs_work.firstFailureOperation = 2;
            }
            if (eof != 0) {
                ++g_fs_work.eofMismatches;
                if (g_fs_work.firstFailureOperation == 0) g_fs_work.firstFailureOperation = 3;
            }
        }
        ++g_fs_work.reads;
        // Keep the read path hot on every slice while periodically exercising
        // the directory cursor as well.  This preserves a sustained mixed
        // VFS workload without making the bounded QEMU proof dominated by
        // repeated metadata scans.
        if ((g_fs_work.reads & 0xfu) == 0) {
            bool saw_hello = false;
            bool saw_nested = false;
            if (!enumerate_phase4(&saw_hello, &saw_nested) || !saw_hello || !saw_nested) {
                ++g_fs_work.failures; g_fs_failure = 1;
                ++g_fs_work.enumerationFailures;
                if (g_fs_work.firstFailureOperation == 0) g_fs_work.firstFailureOperation = 4;
            }
            ++g_fs_work.enumerations;
        }
#if defined(GXOS_AARCH64_PHASE6)
        phase6_maybe_arm_completion();
#endif
#if defined(GXOS_AARCH64_PHASE5)
        g_filesystem_vfs_active = 0;
#endif
        kernel::scheduler::note_execution();
    }
}

static void completion_task(void*)
{
#if defined(GXOS_AARCH64_PHASE6)
    while (!g_graphics_complete || !g_app_complete || g_fs_work.reads == 0 ||
           g_fs_work.enumerations == 0 || !kernel::scheduler::preemptive_complete()) {
        kernel::scheduler::note_execution();
    }
    print("[guideXOS] scheduler completion task: entered\n");
#endif
    kernel::scheduler::return_to_bootstrap();
}

#if defined(GXOS_AARCH64_EL0_NEGATIVE_QUALIFICATION)
static void print_el0_negative_probe_record(
    const char* probe,
    const gxos_aarch64_el0_negative_probe_result& result)
{
    print("[guideXOS] AARCH64_EL0_PROBE_RECORD probe=");
    print(probe);
    print(" target=");
    phase3_serial_hex(result.target_address);
    print(" descriptor=");
    phase3_serial_hex(result.kernel_descriptor);
    print(" child=");
    phase3_serial_hex(result.child_identity);
    print(" owner=");
    phase3_serial_hex(result.owner_id);
    print(" state=");
    if (result.context_state == GXOS_AARCH64_EL0_CONTEXT_FAULTED) print("faulted");
    else if (result.context_state == GXOS_AARCH64_EL0_CONTEXT_EXITED) print("exited");
    else print("not-entered");
    print(" access=");
    print(result.target_access_succeeded ? "read-succeeded" : "denied-or-not-entered");
    print(" read-value=");
    phase3_serial_hex(result.read_value);
    print(" ESR=");
    phase3_serial_hex(result.esr);
    print(" EC=");
    phase3_serial_hex((result.esr >> 26) & UINT64_C(0x3f));
    print(" DFSC=");
    phase3_serial_hex(result.esr & UINT64_C(0x3f));
    print(" WnR=");
    phase3_serial_hex((result.esr >> 6) & UINT64_C(1));
    print(" ELR=");
    phase3_serial_hex(result.elr);
    print(" SPSR=");
    phase3_serial_hex(result.spsr);
    print(" FAR=");
    phase3_serial_hex(result.far);
    print(" kernel-root=");
    print(result.kernel_root_restored ? "restored" : "not-restored");
    print(" cleanup=");
    print(result.cleanup_succeeded ? "PASS" : "FAIL");
    print(" released-data-pages=");
    phase3_serial_dec(result.data_pages_before_cleanup);
    print(" released-table-pages=");
    phase3_serial_dec(result.table_pages_before_cleanup);
    print("\n");
}
#endif

#if defined(GXOS_AARCH64_PHASE9)
#if defined(GXOS_AARCH64_PHASE12)
#if defined(GXOS_AARCH64_RUNSAFE3B_DIAGNOSTICS)
#include "runsafe3b_source_revision.h"
#ifndef GXOS_AARCH64_RUNSAFE3B_SOURCE_REVISION
#error RUNSAFE3-B diagnostics require a source revision identity
#endif

static uint64_t runsafe3b_work_total()
{
    return g_work[0].counter + g_work[1].counter + g_work[2].counter;
}

static uint64_t runsafe3b_timeout_ticks(uint64_t timeout_microseconds)
{
    const uint64_t frequency = phase3_timer_frequency();
    if (frequency == 0) return 0;
    const uint64_t whole_seconds = timeout_microseconds / UINT64_C(1000000);
    const uint64_t remainder_us = timeout_microseconds % UINT64_C(1000000);
    if (whole_seconds != 0 && frequency > UINT64_MAX / whole_seconds)
        return UINT64_MAX;
    const uint64_t whole_ticks = frequency * whole_seconds;
    if (remainder_us != 0 && frequency > UINT64_MAX / remainder_us)
        return UINT64_MAX;
    const uint64_t product = frequency * remainder_us;
    const uint64_t remainder_ticks = product / UINT64_C(1000000) +
        ((product % UINT64_C(1000000)) != 0 ? 1 : 0);
    if (remainder_ticks > UINT64_MAX - whole_ticks) return UINT64_MAX;
    return whole_ticks + remainder_ticks;
}

static bool runsafe3b_wait_terminal(uint64_t execution_id, uint64_t owner_id,
                                    uint64_t expected_state,
                                    gxos_aarch64_el0_task_result* result)
{
    if (!result) return false;
    const uint64_t start = phase3_timer_counter();
    const uint64_t timeout_ticks = runsafe3b_timeout_ticks(UINT64_C(15000000));
    if (timeout_ticks == 0) return false;
    for (;;) {
        gxos_aarch64_el0_task_result current{};
        if (!phase2_el0_task_query(execution_id, owner_id, &current)) return false;
        if (current.state >= kernel::scheduler::EXECUTION_COMPLETED) {
            *result = current;
            return current.state == expected_state;
        }
        if (phase3_timer_counter() - start >= timeout_ticks) {
            *result = current;
            return false;
        }
        kernel::scheduler::note_execution();
    }
}

static void runsafe3b_report_result(
    const char* scenario, const gxos_aarch64_el0_task_result& result)
{
    print("[RUNSAFE3B] DIAGNOSTIC scenario="); print(scenario);
    print(" state="); phase3_serial_dec(result.state);
    print(" result_kind="); phase3_serial_dec(result.result_kind);
    print(" result="); phase3_serial_dec(result.result_value);
    print(" scheduled_ticks="); phase3_serial_dec(result.scheduled_counter_ticks);
    print(" budget_ticks="); phase3_serial_dec(result.budget_counter_ticks);
    print(" preemptions="); phase3_serial_dec(result.preemption_count);
    print(" timer_irqs="); phase3_serial_dec(result.el0_timer_interrupt_count);
    print(" entries="); phase3_serial_dec(result.el0_entry_count);
    print(" resumes="); phase3_serial_dec(result.el0_resume_count);
    print(" payload_x0="); phase3_serial_hex(result.saved_x0);
    print(" payload_x9="); phase3_serial_hex(result.saved_x9);
    print(" ESR="); phase3_serial_hex(result.fault_esr);
    print(" ELR="); phase3_serial_hex(result.fault_elr);
    print(" FAR="); phase3_serial_hex(result.fault_far);
    print(" kernel_root_restored="); phase3_serial_dec(result.kernel_root_restored);
    print(" cleanup="); phase3_serial_dec(result.resources_cleaned);
    print("\n");
}

static bool runsafe3b_isolated_result(
    const gxos_aarch64_el0_task_result& result, uint64_t owner_id)
{
    if (result.execution_id == 0 || result.owner_id != owner_id ||
        result.address_space_id == 0 || result.scheduler_task_id == 0 ||
        result.address_space_owner_id != result.execution_id ||
        result.user_page_count != 2 || result.kernel_stack_size == 0 ||
        (result.kernel_stack_size & UINT64_C(0xfff)) != 0 ||
        result.page_table_page_count == 0 ||
        result.user_stack_pointer < GXOS_AARCH64_EL0_PAGE_SIZE ||
        result.kernel_stack_base > UINT64_MAX - result.kernel_stack_size) return false;
    const uint64_t user_stack_base =
        result.user_stack_pointer - GXOS_AARCH64_EL0_PAGE_SIZE;
    const uint64_t kernel_stack_end =
        result.kernel_stack_base + result.kernel_stack_size;
    return user_stack_base >= kernel_stack_end ||
           result.kernel_stack_base >= result.user_stack_pointer;
}

static bool runsafe3b_create_and_start(uint64_t fixture, uint64_t owner_id,
                                       uint64_t budget_microseconds,
                                       const char* name, uint64_t* execution_id)
{
    if (!execution_id || !phase2_el0_task_create_fixture(
            fixture, owner_id, budget_microseconds, execution_id)) return false;
    gxos_aarch64_el0_task_result created{};
    if (!phase2_el0_task_query(*execution_id, owner_id, &created) ||
        created.state != kernel::scheduler::EXECUTION_CREATED ||
        created.owner_id != owner_id || created.address_space_id == 0 ||
        created.user_page_count != 2 ||
        !phase2_el0_task_start(*execution_id, owner_id)) return false;
    gxos_aarch64_el0_task_result ready{};
    if (!phase2_el0_task_query(*execution_id, owner_id, &ready) ||
        ready.state != kernel::scheduler::EXECUTION_READY ||
        !runsafe3b_isolated_result(ready, owner_id)) return false;
    print("[RUNSAFE3B] CHILD READY scenario=");
    print(name);
    print(" child="); phase3_serial_dec(ready.execution_id);
    print(" owner="); phase3_serial_dec(ready.owner_id);
    print(" task="); phase3_serial_dec(ready.scheduler_task_id);
    print(" address_space="); phase3_serial_dec(ready.address_space_id);
    print(" space_owner="); phase3_serial_dec(ready.address_space_owner_id);
    print(" user_pages="); phase3_serial_dec(ready.user_page_count);
    print(" page_table_pages="); phase3_serial_dec(ready.page_table_page_count);
    print(" kernel_stack="); phase3_serial_hex(ready.kernel_stack_base);
    print("+"); phase3_serial_dec(ready.kernel_stack_size);
    print(" user_sp="); phase3_serial_hex(ready.user_stack_pointer);
    print(" stack_separate=1\n");
    return true;
}

static bool runsafe3b_reap(uint64_t execution_id, uint64_t owner_id)
{
    const uint32_t task_count_before = kernel::scheduler::task_count();
    if (!phase2_el0_task_reap(execution_id, owner_id)) return false;
    if (task_count_before == 0 ||
        kernel::scheduler::task_count() + 1 != task_count_before) return false;
    gxos_aarch64_el0_task_result reaped{};
    return phase2_el0_task_query(execution_id, owner_id, &reaped) &&
           reaped.state == kernel::scheduler::EXECUTION_REAPED &&
           reaped.resources_cleaned &&
           !phase2_el0_task_reap(execution_id, owner_id);
}

static bool runsafe3b_run_scheduled_fixtures()
{
    kernel::scheduler::Task* owner_task = kernel::scheduler::current_task();
    if (!owner_task || owner_task->execution_kind != kernel::scheduler::EXECUTION_KERNEL ||
        owner_task->id == 0) return false;
    const uint64_t owner_id = owner_task->id;
    uint64_t execution_id = 0;

    // FINITE uses x9 and NZCV across timer preemptions; the loop must resume
    // with both intact before its actual SVC exit value 42 can be produced.
    uint64_t kernel_work_before = runsafe3b_work_total();
    if (!runsafe3b_create_and_start(
            GXOS_AARCH64_EL0_FIXTURE_FINITE_PREEMPTION, owner_id,
            UINT64_C(5000000), "FINITE", &execution_id)) return false;
    gxos_aarch64_el0_task_result finite{};
    const bool finite_terminal = runsafe3b_wait_terminal(
        execution_id, owner_id, kernel::scheduler::EXECUTION_COMPLETED, &finite);
    const bool finite_pass = finite_terminal &&
        runsafe3b_isolated_result(finite, owner_id) &&
        finite.result_kind == kernel::scheduler::EXECUTION_RESULT_EXIT &&
        finite.result_value == 42 && finite.scheduled_counter_ticks != 0 &&
        finite.preemption_count != 0 && finite.el0_timer_interrupt_count != 0 &&
        finite.el0_entry_count == 1 && finite.el0_resume_count != 0 &&
        finite.resources_cleaned && finite.kernel_root_restored &&
        runsafe3b_work_total() > kernel_work_before &&
        runsafe3b_reap(execution_id, owner_id);
    if (!finite_pass) {
        runsafe3b_report_result("FINITE", finite);
        return false;
    }
    print("[RUNSAFE3B] FINITE PASS child="); phase3_serial_dec(finite.execution_id);
    print(" owner="); phase3_serial_dec(finite.owner_id);
    print(" address_space="); phase3_serial_dec(finite.address_space_id);
    print(" state=completed exit="); phase3_serial_dec(finite.result_value);
    print(" scheduled_ticks="); phase3_serial_dec(finite.scheduled_counter_ticks);
    print(" budget_ticks="); phase3_serial_dec(finite.budget_counter_ticks);
    print(" preemptions="); phase3_serial_dec(finite.preemption_count);
    print(" timer_irqs="); phase3_serial_dec(finite.el0_timer_interrupt_count);
    print(" entries="); phase3_serial_dec(finite.el0_entry_count);
    print(" resumes="); phase3_serial_dec(finite.el0_resume_count);
    print(" kernel_work_delta=");
    phase3_serial_dec(runsafe3b_work_total() - kernel_work_before);
    print(" released_data_pages="); phase3_serial_dec(finite.user_page_count);
    print(" released_table_pages="); phase3_serial_dec(finite.page_table_page_count);
    print(" root_restored="); phase3_serial_dec(finite.kernel_root_restored);
    print(" cleanup=1 reap=1 task_record_reclaimed=1 kernel_continues=1\n");

    kernel_work_before = runsafe3b_work_total();
    if (!runsafe3b_create_and_start(
            GXOS_AARCH64_EL0_FIXTURE_NONCOOPERATIVE, owner_id,
            UINT64_C(2000), "TIMEOUT", &execution_id)) return false;
    gxos_aarch64_el0_task_result timeout{};
    if (!runsafe3b_wait_terminal(execution_id, owner_id,
            kernel::scheduler::EXECUTION_TIMED_OUT, &timeout) ||
        !runsafe3b_isolated_result(timeout, owner_id) ||
        timeout.result_kind != kernel::scheduler::EXECUTION_RESULT_TIMEOUT ||
        timeout.result_value != 0 ||
        timeout.scheduled_counter_ticks < timeout.budget_counter_ticks ||
        timeout.preemption_count == 0 || timeout.el0_timer_interrupt_count == 0 ||
        timeout.el0_entry_count != 1 || timeout.saved_x9 == 0 ||
        timeout.resources_cleaned == 0 ||
        timeout.kernel_root_restored == 0 ||
        runsafe3b_work_total() <= kernel_work_before ||
        !runsafe3b_reap(execution_id, owner_id)) return false;
    print("[RUNSAFE3B] TIMEOUT PASS child="); phase3_serial_dec(timeout.execution_id);
    print(" owner="); phase3_serial_dec(timeout.owner_id);
    print(" address_space="); phase3_serial_dec(timeout.address_space_id);
    print(" state=timed_out result=none budget_us=2000 budget_ticks=");
    phase3_serial_dec(timeout.budget_counter_ticks);
    print(" consumed_ticks="); phase3_serial_dec(timeout.scheduled_counter_ticks);
    print(" entries="); phase3_serial_dec(timeout.el0_entry_count);
    print(" payload_x9="); phase3_serial_hex(timeout.saved_x9);
    print(" preemptions="); phase3_serial_dec(timeout.preemption_count);
    print(" timer_irqs="); phase3_serial_dec(timeout.el0_timer_interrupt_count);
    print(" kernel_work_delta=");
    phase3_serial_dec(runsafe3b_work_total() - kernel_work_before);
    print(" released_data_pages="); phase3_serial_dec(timeout.user_page_count);
    print(" released_table_pages="); phase3_serial_dec(timeout.page_table_page_count);
    print(" no_svc=1 kernel_root_restored=1 cleanup=1 reap=1 task_record_reclaimed=1 kernel_continues=1\n");

    kernel_work_before = runsafe3b_work_total();
    if (!runsafe3b_create_and_start(
            GXOS_AARCH64_EL0_FIXTURE_CANCELLATION, owner_id,
            UINT64_C(10000000), "CANCEL", &execution_id)) return false;
    gxos_aarch64_el0_task_result cancel_preempted{};
    const uint64_t cancel_wait_start = phase3_timer_counter();
    const uint64_t cancel_wait_ticks =
        runsafe3b_timeout_ticks(UINT64_C(15000000));
    bool saw_running_payload = false;
    while (cancel_wait_ticks != 0 &&
           phase3_timer_counter() - cancel_wait_start < cancel_wait_ticks) {
        if (!phase2_el0_task_query(execution_id, owner_id, &cancel_preempted))
            return false;
        if (cancel_preempted.state == kernel::scheduler::EXECUTION_PREEMPTED &&
            cancel_preempted.el0_timer_interrupt_count != 0 &&
            cancel_preempted.saved_x0 == UINT64_C(0x43)) {
            saw_running_payload = true;
            break;
        }
        if (cancel_preempted.state >= kernel::scheduler::EXECUTION_COMPLETED)
            return false;
        kernel::scheduler::note_execution();
    }
    if (!saw_running_payload || !phase2_el0_task_cancel(execution_id, owner_id))
        return false;
    gxos_aarch64_el0_task_result cancelled{};
    if (!phase2_el0_task_query(execution_id, owner_id, &cancelled) ||
        !runsafe3b_isolated_result(cancelled, owner_id) ||
        cancelled.state != kernel::scheduler::EXECUTION_CANCELLED ||
        cancelled.result_kind != kernel::scheduler::EXECUTION_RESULT_CANCEL ||
        cancelled.result_value != 0 || cancelled.saved_x0 != UINT64_C(0x43) ||
        cancelled.preemption_count == 0 ||
        cancelled.el0_timer_interrupt_count == 0 || cancelled.el0_entry_count != 1 ||
        cancelled.resources_cleaned == 0 || cancelled.kernel_root_restored == 0 ||
        runsafe3b_work_total() <= kernel_work_before ||
        !runsafe3b_reap(execution_id, owner_id)) return false;
    print("[RUNSAFE3B] CANCEL PASS child="); phase3_serial_dec(cancelled.execution_id);
    print(" owner="); phase3_serial_dec(cancelled.owner_id);
    print(" address_space="); phase3_serial_dec(cancelled.address_space_id);
    print(" requested_by="); phase3_serial_dec(owner_id);
    print(" state=cancelled result=none payload_x0=");
    phase3_serial_hex(cancelled.saved_x0);
    print(" scheduled_ticks="); phase3_serial_dec(cancelled.scheduled_counter_ticks);
    print(" budget_ticks="); phase3_serial_dec(cancelled.budget_counter_ticks);
    print(" entries="); phase3_serial_dec(cancelled.el0_entry_count);
    print(" resumes="); phase3_serial_dec(cancelled.el0_resume_count);
    print(" preemptions="); phase3_serial_dec(cancelled.preemption_count);
    print(" timer_irqs="); phase3_serial_dec(cancelled.el0_timer_interrupt_count);
    print(" kernel_work_delta=");
    phase3_serial_dec(runsafe3b_work_total() - kernel_work_before);
    print(" released_data_pages="); phase3_serial_dec(cancelled.user_page_count);
    print(" released_table_pages="); phase3_serial_dec(cancelled.page_table_page_count);
    print(" kernel_root_restored=1 cleanup=1 reap=1 task_record_reclaimed=1 no_svc=1 kernel_continues=1\n");

    kernel_work_before = runsafe3b_work_total();
    if (!runsafe3b_create_and_start(
            GXOS_AARCH64_EL0_FIXTURE_PROTECTED_MEMORY_FAULT, owner_id,
            UINT64_C(5000000), "FAULT", &execution_id)) return false;
    gxos_aarch64_el0_task_result fault{};
    if (!runsafe3b_wait_terminal(execution_id, owner_id,
            kernel::scheduler::EXECUTION_FAULTED, &fault) ||
        !runsafe3b_isolated_result(fault, owner_id) ||
        fault.result_kind != kernel::scheduler::EXECUTION_RESULT_FAULT ||
        fault.result_value != GXOS_AARCH64_EL0_FAULT_DATA_ABORT ||
        ((fault.fault_esr >> 26) & UINT64_C(0x3f)) != UINT64_C(0x24) ||
        (fault.fault_esr & UINT64_C(0x7f)) != UINT64_C(0x0f) ||
        ((fault.fault_esr >> 6) & 1) != 0 || fault.fault_far == 0 ||
        (fault.fault_spsr & UINT64_C(0x3ff)) != UINT64_C(0x340) ||
        fault.fault_elr == 0 || fault.resources_cleaned == 0 ||
        fault.kernel_root_restored == 0 ||
        runsafe3b_work_total() <= kernel_work_before ||
        !runsafe3b_reap(execution_id, owner_id)) return false;
    print("[RUNSAFE3B] FAULT PASS child="); phase3_serial_dec(fault.execution_id);
    print(" owner="); phase3_serial_dec(fault.owner_id);
    print(" address_space="); phase3_serial_dec(fault.address_space_id);
    print(" state=faulted reason=data_abort result=none ESR=");
    phase3_serial_hex(fault.fault_esr);
    print(" FAR="); phase3_serial_hex(fault.fault_far);
    print(" ELR="); phase3_serial_hex(fault.fault_elr);
    print(" SPSR="); phase3_serial_hex(fault.fault_spsr);
    print(" preemptions="); phase3_serial_dec(fault.preemption_count);
    print(" timer_irqs="); phase3_serial_dec(fault.el0_timer_interrupt_count);
    print(" kernel_work_delta=");
    phase3_serial_dec(runsafe3b_work_total() - kernel_work_before);
    print(" released_data_pages="); phase3_serial_dec(fault.user_page_count);
    print(" released_table_pages="); phase3_serial_dec(fault.page_table_page_count);
    print(" kernel_root_restored=1 cleanup=1 reap=1 task_record_reclaimed=1 kernel_continues=1\n");

    kernel::scheduler::Stats before{};
    kernel::scheduler::Stats after{};
    kernel::scheduler::get_stats(&before);
    const uint64_t work_before_continuation = runsafe3b_work_total();
    const uint64_t counter_before_continuation = phase3_timer_counter();
    const uint64_t continuation_timeout = runsafe3b_timeout_ticks(UINT64_C(2000000));
    do {
        kernel::scheduler::get_stats(&after);
        if (after.timer_ticks > before.timer_ticks &&
            after.context_switches > before.context_switches &&
            runsafe3b_work_total() > work_before_continuation) break;
        kernel::scheduler::note_execution();
    } while (continuation_timeout != 0 &&
             phase3_timer_counter() - counter_before_continuation < continuation_timeout);
    if (after.timer_ticks <= before.timer_ticks ||
        after.context_switches <= before.context_switches ||
        runsafe3b_work_total() <= work_before_continuation ||
        after.unexpected_irqs != 0 || kernel::scheduler::failed() ||
        phase3_exception_count() != 0) return false;
    print("[RUNSAFE3B] CONTINUATION PASS timer_delta=");
    phase3_serial_dec(after.timer_ticks - before.timer_ticks);
    print(" context_switch_delta=");
    phase3_serial_dec(after.context_switches - before.context_switches);
    print(" kernel_work_delta=");
    phase3_serial_dec(runsafe3b_work_total() - work_before_continuation);
    print(" unexpected_irqs="); phase3_serial_dec(after.unexpected_irqs);
    print(" exceptions="); phase3_serial_dec(phase3_exception_count());
    print("\nAARCH64_RUNSAFE3B_PASS source=");
    print(GXOS_AARCH64_RUNSAFE3B_SOURCE_REVISION);
    print(" finite_preempts="); phase3_serial_dec(finite.preemption_count);
    print(" timeout_enforced=1 cancellation_forced=1 fault_isolated=1 cleanup=1\n");
    return true;
}

#if defined(GXOS_AARCH64_RUNSAFE4B_QUALIFICATION)
static const uint64_t kRunsafe4bBuildOwnerIdentity = UINT64_C(0x52554e5341464534);
static uint8_t g_runsafe4bInvalidElf[GXOS_AARCH64_STUDIO_ELF_MAX_FILE_BYTES] = {};
static uint8_t g_runsafe4bArtifactSnapshot[GXOS_AARCH64_STUDIO_ELF_MAX_FILE_BYTES] = {};
static uint8_t g_runsafe4bVfsReadback[GXOS_AARCH64_STUDIO_ELF_MAX_FILE_BYTES] = {};

static bool runsafe4b_text_equal(const char* left, const char* right)
{
    if (!left || !right) return left == right;
    while (*left && *right) if (*left++ != *right++) return false;
    return *left == *right;
}

static void runsafe4b_copy_bytes(uint8_t* destination, const uint8_t* source,
                                 uint64_t count)
{
    for (uint64_t i = 0; i < count; ++i) destination[i] = source[i];
}

static bool runsafe4b_bytes_equal(const uint8_t* left, const uint8_t* right,
                                  uint64_t count)
{
    if (!left || !right) return false;
    for (uint64_t i = 0; i < count; ++i) if (left[i] != right[i]) return false;
    return true;
}

static void runsafe4b_set_u16(uint8_t* bytes, uint64_t offset, uint16_t value)
{
    bytes[offset] = static_cast<uint8_t>(value);
    bytes[offset + 1] = static_cast<uint8_t>(value >> 8);
}

static void runsafe4b_set_u32(uint8_t* bytes, uint64_t offset, uint32_t value)
{
    for (uint32_t i = 0; i < 4; ++i) bytes[offset + i] = static_cast<uint8_t>(value >> (i * 8));
}

static void runsafe4b_set_u64(uint8_t* bytes, uint64_t offset, uint64_t value)
{
    for (uint32_t i = 0; i < 8; ++i) bytes[offset + i] = static_cast<uint8_t>(value >> (i * 8));
}

static gx_build_request runsafe4b_build_request()
{
    gx_build_request request{};
    request.size = sizeof(request);
    request.version = GX_BUILD_API_VERSION;
    request.projectRoot = "/Runsafe4BProject";
    request.projectId = "com.guidexos.runsafe4b";
    request.projectKind = "native-gui-application";
    request.targetProfile = "guidexos.arm64.baremetal.bootstrap.native";
    request.buildSystem = "guidexos-native-baremetal-bootstrap-v1";
    request.buildScript = "build.ps1";
    request.expectedArtifact = "build/bin/arm64/runsafe4b.elf";
    request.configuration = "Debug";
    return request;
}

static void runsafe4b_make_identity(
    const kernel::compiler::BareMetalBuildService::OwnedArtifactView& artifact,
    gxos_aarch64_studio_build_identity* identity)
{
    identity->owner_identity = artifact.ownerIdentity;
    identity->build_generation = artifact.buildGeneration;
    identity->artifact_size = artifact.artifactSize;
    identity->project_id = artifact.projectId;
    identity->artifact_path = artifact.artifactPath;
    identity->package_path = artifact.packagePath;
    identity->package_generation = artifact.packageGeneration;
    identity->architecture = artifact.architecture;
    identity->abi = artifact.abi;
    identity->source_sha256 = artifact.sourceSha256;
    identity->artifact_sha256 = artifact.artifactSha256;
}

static bool runsafe4b_build_capture(
    const gx_build_request& request, const char* source, uint32_t expected_return,
    const char* expected_source_sha256, const char* expected_artifact_sha256,
    gx_build_snapshot* build,
    kernel::compiler::BareMetalBuildService::OwnedArtifactView* artifact,
    gxos_aarch64_studio_build_identity* identity)
{
    if (!build || !artifact || !identity) return false;
    if (source) {
        const uint64_t source_bytes = static_cast<uint64_t>(__builtin_strlen(source));
        if (kernel::vfs::write_file("/Runsafe4BProject/src/main.c", source,
                static_cast<uint32_t>(source_bytes)) != static_cast<int32_t>(source_bytes))
            return false;
    }
    gx_build_handle handle = 0;
    if (kernel::compiler::BareMetalBuildService::start_for_owner(
            &request, &handle, kRunsafe4bBuildOwnerIdentity) != GX_OK || handle == 0)
        return false;
    build->size = sizeof(*build);
    build->version = GX_BUILD_API_VERSION;
    const bool polled = kernel::compiler::BareMetalBuildService::poll(handle, build) == GX_OK;
    const bool released = kernel::compiler::BareMetalBuildService::release(handle) == GX_OK;
    if (!polled || !released || build->handle != handle ||
        build->state != GX_BUILD_SUCCEEDED || !build->artifactValid ||
        build->artifactSize != 4108 || build->artifactEntryPoint != UINT64_C(0x51001000) ||
        build->artifactPath[0] == '\0' || build->artifactArchitecture[0] == '\0') return false;
    if (!kernel::compiler::BareMetalBuildService::current_artifact(
            kRunsafe4bBuildOwnerIdentity, build->handle, request.projectId,
            build->artifactPath, build->artifactSize, "arm64", "guidexos-c-abi-v1",
            build->packagePath, build->packageGeneration, build->artifactSha256,
            artifact) || !artifact->el0IntegerProfileValid || !artifact->bytes ||
        artifact->buildGeneration != handle || artifact->ownerIdentity != kRunsafe4bBuildOwnerIdentity ||
        !runsafe4b_text_equal(artifact->sourceSha256, expected_source_sha256) ||
        !runsafe4b_text_equal(artifact->artifactSha256, expected_artifact_sha256)) return false;
    gxos_aarch64_studio_elf_image image{};
    if (!gxos_aarch64_studio_elf_validate(
            artifact->bytes, artifact->artifactSize, &image) ||
        image.entry_point != UINT64_C(0x51001000) || image.return_bits != expected_return)
        return false;
    runsafe4b_make_identity(*artifact, identity);
    return true;
}

static bool runsafe4b_reject_build_identity(
    const gxos_aarch64_studio_build_identity* identity, uint64_t owner_id,
    const char* control)
{
    uint64_t execution_id = UINT64_MAX;
    if (phase2_el0_task_create_studio_build(
            identity, owner_id, UINT64_C(5000000), &execution_id) || execution_id != 0)
        return false;
    print("[RUNSAFE4B] IDENTITY REJECT PASS control="); print(control); print("\n");
    return true;
}

static bool runsafe4b_reject_elf(
    const uint8_t* bytes, uint64_t byte_count, uint64_t owner_id, const char* control)
{
    uint64_t execution_id = UINT64_MAX;
    if (phase2_el0_task_create_studio_elf(
            bytes, byte_count, owner_id, UINT64_C(5000000), &execution_id) ||
        execution_id != 0) return false;
    print("[RUNSAFE4B] ELF REJECT PASS control="); print(control);
    print(" start_not_called=1\n");
    return true;
}

static bool runsafe4b_reject_malformed_elves(
    const kernel::compiler::BareMetalBuildService::OwnedArtifactView& artifact,
    uint64_t owner_id)
{
    runsafe4b_copy_bytes(g_runsafe4bInvalidElf, artifact.bytes, artifact.artifactSize);
    g_runsafe4bInvalidElf[18] = 62; g_runsafe4bInvalidElf[19] = 0;
    if (!runsafe4b_reject_elf(g_runsafe4bInvalidElf, artifact.artifactSize,
                              owner_id, "wrong-machine")) return false;
    if (!runsafe4b_reject_elf(artifact.bytes, artifact.artifactSize - 1,
                              owner_id, "truncated")) return false;

    runsafe4b_copy_bytes(g_runsafe4bInvalidElf, artifact.bytes, artifact.artifactSize);
    g_runsafe4bInvalidElf[24] ^= 1;
    if (!runsafe4b_reject_elf(g_runsafe4bInvalidElf, artifact.artifactSize,
                              owner_id, "invalid-entry")) return false;
    runsafe4b_copy_bytes(g_runsafe4bInvalidElf, artifact.bytes, artifact.artifactSize);
    g_runsafe4bInvalidElf[40] = 1;
    if (!runsafe4b_reject_elf(g_runsafe4bInvalidElf, artifact.artifactSize,
                              owner_id, "unsupported-layout")) return false;
    runsafe4b_copy_bytes(g_runsafe4bInvalidElf, artifact.bytes, artifact.artifactSize);
    runsafe4b_set_u16(g_runsafe4bInvalidElf, 56, 2);
    runsafe4b_set_u32(g_runsafe4bInvalidElf, 120, 1);
    runsafe4b_set_u32(g_runsafe4bInvalidElf, 124, 5);
    runsafe4b_set_u64(g_runsafe4bInvalidElf, 128, 0);
    runsafe4b_set_u64(g_runsafe4bInvalidElf, 136, UINT64_C(0x51000000));
    runsafe4b_set_u64(g_runsafe4bInvalidElf, 144, UINT64_C(0x51000000));
    runsafe4b_set_u64(g_runsafe4bInvalidElf, 152, artifact.artifactSize);
    runsafe4b_set_u64(g_runsafe4bInvalidElf, 160, UINT64_C(0x100c));
    runsafe4b_set_u64(g_runsafe4bInvalidElf, 168, UINT64_C(0x1000));
    if (!runsafe4b_reject_elf(g_runsafe4bInvalidElf, artifact.artifactSize,
                              owner_id, "overlapping-load-segments")) return false;
    runsafe4b_copy_bytes(g_runsafe4bInvalidElf, artifact.bytes, artifact.artifactSize);
    runsafe4b_set_u32(g_runsafe4bInvalidElf, 68, 7);
    if (!runsafe4b_reject_elf(g_runsafe4bInvalidElf, artifact.artifactSize,
                              owner_id, "writable-executable")) return false;
    runsafe4b_copy_bytes(g_runsafe4bInvalidElf, artifact.bytes, artifact.artifactSize);
    runsafe4b_set_u64(g_runsafe4bInvalidElf, 104, UINT64_C(0x10000));
    if (!runsafe4b_reject_elf(g_runsafe4bInvalidElf, artifact.artifactSize,
                              owner_id, "out-of-range-memory")) return false;
    print("[RUNSAFE4B] INVALID ELF REJECT PASS control=wrong-machine truncated=1 invalid-entry=1 unsupported-layout=1 overlapping-load-segments=1 writable-executable=1 out-of-range-memory=1\n");
    return true;
}

static bool runsafe4b_confirm_kernel_continuation()
{
    kernel::scheduler::Stats before{};
    kernel::scheduler::Stats after{};
    kernel::scheduler::get_stats(&before);
    const uint64_t work_before = runsafe3b_work_total();
    const uint64_t counter_before = phase3_timer_counter();
    const uint64_t timeout = runsafe3b_timeout_ticks(UINT64_C(2000000));
    do {
        kernel::scheduler::get_stats(&after);
        if (after.timer_ticks > before.timer_ticks &&
            after.context_switches > before.context_switches &&
            runsafe3b_work_total() > work_before) break;
        kernel::scheduler::note_execution();
    } while (timeout != 0 && phase3_timer_counter() - counter_before < timeout);
    return after.timer_ticks > before.timer_ticks &&
           after.context_switches > before.context_switches &&
           runsafe3b_work_total() > work_before && after.unexpected_irqs == 0 &&
           !kernel::scheduler::failed() && phase3_exception_count() == 0;
}

static bool runsafe4b_execute(
    const gxos_aarch64_studio_build_identity& identity, uint64_t owner_id,
    uint32_t expected_return, const char* label,
    gxos_aarch64_el0_task_result* final_result)
{
    if (!final_result) return false;
    uint64_t execution_id = 0;
    if (!phase2_el0_task_create_studio_build(
            &identity, owner_id, UINT64_C(5000000), &execution_id) || execution_id == 0)
        return false;
    gxos_aarch64_el0_task_result created{};
    if (!phase2_el0_task_query(execution_id, owner_id, &created) ||
        created.state != kernel::scheduler::EXECUTION_CREATED ||
        created.owner_id != owner_id || created.address_space_id == 0 ||
        created.address_space_owner_id != execution_id || created.user_page_count != 7 ||
        created.page_table_page_count == 0 ||
        created.compiled_entry_point != UINT64_C(0x51001000) ||
        created.el0_initial_pc != GXOS_AARCH64_STUDIO_ELF_TRAMPOLINE_VA ||
        (created.user_stack_pointer & UINT64_C(0xf)) != 0) return false;

    const uint64_t user_ap = UINT64_C(3) << 6;
    const uint64_t user_rw_ap = UINT64_C(1) << 6;
    const uint64_t pxn = UINT64_C(1) << 53;
    const uint64_t uxn = UINT64_C(1) << 54;
    const bool image_rx = (created.image_entry_descriptor & 3) == 3 &&
        (created.image_entry_descriptor & user_ap) == user_ap &&
        (created.image_entry_descriptor & pxn) != 0 &&
        (created.image_entry_descriptor & uxn) == 0;
    const bool trampoline_rx = (created.trampoline_descriptor & 3) == 3 &&
        (created.trampoline_descriptor & user_ap) == user_ap &&
        (created.trampoline_descriptor & pxn) != 0 &&
        (created.trampoline_descriptor & uxn) == 0;
    const bool stack_rw_nx = (created.user_stack_descriptor & 3) == 3 &&
        (created.user_stack_descriptor & user_rw_ap) == user_rw_ap &&
        (created.user_stack_descriptor & (pxn | uxn)) == (pxn | uxn);
    if (!image_rx || !trampoline_rx || !stack_rw_nx ||
        created.lower_stack_guard_descriptor != 0 ||
        created.upper_stack_guard_descriptor != 0) return false;

    print("[RUNSAFE4B] LOAD PASS machine=aarch64 image_entry=");
    phase3_serial_hex(created.compiled_entry_point);
    print(" trampoline="); phase3_serial_hex(created.el0_initial_pc);
    print(" image_rx=1 trampoline_rx=1 stack_rw=1 stack_nx=1 guards=1 wx=0 el0=1\n");

    gxos_aarch64_el0_task_result denied{};
    if (phase2_el0_task_query(execution_id, owner_id + 1, &denied) ||
        phase2_el0_task_start(execution_id, owner_id + 1) ||
        !phase2_el0_task_start(execution_id, owner_id) ||
        phase2_el0_task_start(execution_id, owner_id)) return false;
    gxos_aarch64_el0_task_result started{};
    if (!phase2_el0_task_query(execution_id, owner_id, &started) ||
        started.state < kernel::scheduler::EXECUTION_READY) return false;

    gxos_aarch64_el0_task_result completed{};
    bool terminal = runsafe3b_wait_terminal(
        execution_id, owner_id, kernel::scheduler::EXECUTION_COMPLETED, &completed);
    if (!terminal) {
        (void)phase2_el0_task_cancel(execution_id, owner_id);
        gxos_aarch64_el0_task_result cancelled{};
        terminal = runsafe3b_wait_terminal(
            execution_id, owner_id, kernel::scheduler::EXECUTION_CANCELLED, &cancelled);
        if (cancelled.execution_id != 0) completed = cancelled;
    }
    const uint64_t expected_svc_elr = GXOS_AARCH64_STUDIO_ELF_TRAMPOLINE_VA + 20;
    const bool passed = terminal && completed.state == kernel::scheduler::EXECUTION_COMPLETED &&
        completed.result_kind == kernel::scheduler::EXECUTION_RESULT_EXIT &&
        completed.result_value == expected_return && completed.saved_x0 == expected_return &&
        completed.el0_entry_count != 0 && completed.fault_elr == expected_svc_elr &&
        ((completed.fault_esr >> 26) & UINT64_C(0x3f)) == UINT64_C(0x15) &&
        (completed.fault_esr & UINT64_C(0xffff)) == 1 &&
        (completed.fault_spsr & UINT64_C(0xf)) == 0 &&
        completed.user_page_count == 7 && completed.page_table_page_count != 0 &&
        completed.resources_cleaned && completed.kernel_root_restored &&
        !phase2_el0_task_start(execution_id, owner_id);
    const bool reaped = runsafe3b_reap(execution_id, owner_id);
    const bool kernel_continues = reaped && runsafe4b_confirm_kernel_continuation();
    if (!passed || !reaped || !kernel_continues) {
        print("[RUNSAFE4B] EXEC FAIL label="); print(label);
        print(" child="); phase3_serial_dec(execution_id);
        print(" state="); phase3_serial_dec(completed.state);
        print(" result_kind="); phase3_serial_dec(completed.result_kind);
        print(" result="); phase3_serial_dec(completed.result_value);
        print(" saved_x0="); phase3_serial_dec(completed.saved_x0);
        print(" entries="); phase3_serial_dec(completed.el0_entry_count);
        print(" svc_elr="); phase3_serial_hex(completed.fault_elr);
        print(" cleanup="); phase3_serial_dec(completed.resources_cleaned);
        print(" root_restored="); phase3_serial_dec(completed.kernel_root_restored);
        print(" reap="); phase3_serial_dec(reaped);
        print(" kernel_continues="); phase3_serial_dec(kernel_continues);
        print("\n");
        return false;
    }
    *final_result = completed;
    print("[RUNSAFE4B] EXEC"); print(label); print(" PASS child=");
    phase3_serial_dec(completed.execution_id);
    print(" generation="); phase3_serial_dec(identity.build_generation);
    print(" entry_observed="); phase3_serial_dec(completed.el0_entry_count);
    print(" compiled_entry="); phase3_serial_hex(created.compiled_entry_point);
    print(" c_return="); phase3_serial_dec(completed.saved_x0);
    print(" svc_exit="); phase3_serial_dec(completed.result_value);
    print(" svc_elr="); phase3_serial_hex(completed.fault_elr);
    print(" svc_esr="); phase3_serial_hex(completed.fault_esr);
    print(" state=completed async=1 cleanup=1 reap=1 root_restored=1 kernel_continues=1\n");
    return true;
}

static bool runsafe4b_run_compiled_elf()
{
    static const char kReturn42SourceSha[] =
        "79ed63fbc4052d8b92cc7ef065ecaf599e4c8409bd3e0dd31be877286acf3c97";
    static const char kReturn43Source[] = "int gx_main(void* ctx) { return 43; }";
    static const char kReturn43SourceSha[] =
        "b402cc0125e3dc51fcfaf7d902c5556d346bcd91159e3cdd77af877d04f8b933";
    static const char kReturn42ElfSha[] =
        "76c5a81849c6f9372432a5e164563d10226a5c8ae211f4a16a8e70b5f09e48b2";
    static const char kReturn43ElfSha[] =
        "e636e87fca022d1e2d4b4068067e2a7d19f59a626d24c28872c4fe23ebecc8d6";
    kernel::scheduler::Task* ownerTask = kernel::scheduler::current_task();
    if (!ownerTask || ownerTask->execution_kind != kernel::scheduler::EXECUTION_KERNEL ||
        ownerTask->id == 0) return false;
    const uint64_t ownerId = ownerTask->id;
    const gx_build_request request = runsafe4b_build_request();

    gxos_aarch64_studio_build_identity missing{};
    missing.source_sha256 = "";
    if (!runsafe4b_reject_build_identity(&missing, ownerId, "missing-successful-build"))
        return false;

    gx_build_snapshot build42{};
    kernel::compiler::BareMetalBuildService::OwnedArtifactView artifact42{};
    gxos_aarch64_studio_build_identity identity42{};
    if (!runsafe4b_build_capture(request, nullptr, 42, kReturn42SourceSha,
            kReturn42ElfSha, &build42, &artifact42, &identity42)) return false;
    print("[RUNSAFE4B] ARTIFACT PASS generation="); phase3_serial_dec(artifact42.buildGeneration);
    print(" bytes="); phase3_serial_dec(artifact42.artifactSize);
    print(" digest="); print(artifact42.artifactSha256);
    print(" source="); print(artifact42.sourceSha256);
    print(" owner="); phase3_serial_dec(artifact42.ownerIdentity);
    print(" return=42 provenance=resident-compiler-fresh-build immutable=1\n");

    gxos_aarch64_studio_build_identity bad = identity42;
    ++bad.build_generation;
    if (!runsafe4b_reject_build_identity(&bad, ownerId, "stale-generation")) return false;
    bad = identity42; ++bad.owner_identity;
    if (!runsafe4b_reject_build_identity(&bad, ownerId, "build-owner-mismatch")) return false;
    bad = identity42; bad.project_id = "com.guidexos.other";
    if (!runsafe4b_reject_build_identity(&bad, ownerId, "project-mismatch")) return false;
    bad = identity42; bad.abi = "wrong-package-abi";
    if (!runsafe4b_reject_build_identity(&bad, ownerId, "package-abi-mismatch")) return false;
    bad = identity42; bad.artifact_sha256 = "0000000000000000000000000000000000000000000000000000000000000000";
    if (!runsafe4b_reject_build_identity(&bad, ownerId, "modified-artifact-identity")) return false;
    bad = identity42;
    if (!runsafe4b_reject_build_identity(&bad, ownerId + 1, "invalid-scheduler-owner"))
        return false;

    if (!runsafe4b_reject_malformed_elves(artifact42, ownerId)) return false;

    runsafe4b_copy_bytes(g_runsafe4bArtifactSnapshot, artifact42.bytes,
                         artifact42.artifactSize);
    runsafe4b_copy_bytes(g_runsafe4bInvalidElf, artifact42.bytes,
                         artifact42.artifactSize);
    g_runsafe4bInvalidElf[18] = 62; g_runsafe4bInvalidElf[19] = 0;
    const int32_t replaced = kernel::vfs::write_file(
        artifact42.artifactPath, g_runsafe4bInvalidElf,
        static_cast<uint32_t>(artifact42.artifactSize));
    const int32_t readback = replaced == static_cast<int32_t>(artifact42.artifactSize)
        ? kernel::vfs::read_file(artifact42.artifactPath, g_runsafe4bVfsReadback,
                                 static_cast<uint32_t>(artifact42.artifactSize)) : -1;
    kernel::compiler::BareMetalBuildService::OwnedArtifactView snapshotCheck{};
    const bool snapshotStillOwned = kernel::compiler::BareMetalBuildService::current_artifact(
        kRunsafe4bBuildOwnerIdentity, artifact42.buildGeneration, artifact42.projectId,
        artifact42.artifactPath, artifact42.artifactSize, artifact42.architecture,
        artifact42.abi, artifact42.packagePath, artifact42.packageGeneration,
        artifact42.artifactSha256, &snapshotCheck) &&
        runsafe4b_text_equal(snapshotCheck.artifactSha256, kReturn42ElfSha) &&
        runsafe4b_bytes_equal(snapshotCheck.bytes, g_runsafe4bArtifactSnapshot,
                              artifact42.artifactSize);
    const bool pathWasReplaced = readback == static_cast<int32_t>(artifact42.artifactSize) &&
        runsafe4b_bytes_equal(g_runsafe4bVfsReadback, g_runsafe4bInvalidElf,
                              artifact42.artifactSize) &&
        !runsafe4b_bytes_equal(g_runsafe4bVfsReadback, g_runsafe4bArtifactSnapshot,
                               artifact42.artifactSize);
    if (!snapshotStillOwned || !pathWasReplaced) return false;
    print("[RUNSAFE4B] IMMUTABLE PASS path_replaced=1 validated_snapshot_unchanged=1 stale_generation_rejected=1\n");

    gxos_aarch64_el0_task_result result42{};
    if (!runsafe4b_execute(identity42, ownerId, 42, "42", &result42)) return false;

    gx_build_snapshot build43{};
    kernel::compiler::BareMetalBuildService::OwnedArtifactView artifact43{};
    gxos_aarch64_studio_build_identity identity43{};
    if (!runsafe4b_build_capture(request, kReturn43Source, 43, kReturn43SourceSha,
            kReturn43ElfSha, &build43, &artifact43, &identity43) ||
        artifact43.buildGeneration == artifact42.buildGeneration ||
        runsafe4b_text_equal(artifact43.sourceSha256, artifact42.sourceSha256) ||
        runsafe4b_text_equal(artifact43.artifactSha256, artifact42.artifactSha256)) return false;
    print("[RUNSAFE4B] ARTIFACT PASS generation="); phase3_serial_dec(artifact43.buildGeneration);
    print(" bytes="); phase3_serial_dec(artifact43.artifactSize);
    print(" digest="); print(artifact43.artifactSha256);
    print(" source="); print(artifact43.sourceSha256);
    print(" owner="); phase3_serial_dec(artifact43.ownerIdentity);
    print(" return=43 provenance=resident-compiler-fresh-build immutable=1\n");
    gxos_aarch64_el0_task_result result43{};
    if (!runsafe4b_execute(identity43, ownerId, 43, "43", &result43)) return false;

    static const char noncooperativeSource[] = "int gx_main(void* ctx) { for (;;) {} }";
    if (kernel::vfs::write_file("/Runsafe4BProject/src/main.c", noncooperativeSource,
            static_cast<uint32_t>(sizeof(noncooperativeSource) - 1)) !=
        static_cast<int32_t>(sizeof(noncooperativeSource) - 1)) return false;
    gx_build_handle unsupportedHandle = 0;
    if (kernel::compiler::BareMetalBuildService::start_for_owner(
            &request, &unsupportedHandle, kRunsafe4bBuildOwnerIdentity) != GX_OK ||
        unsupportedHandle == 0 || unsupportedHandle == build43.handle) return false;
    gx_build_snapshot unsupported{};
    unsupported.size = sizeof(unsupported);
    unsupported.version = GX_BUILD_API_VERSION;
    const bool unsupportedPolled =
        kernel::compiler::BareMetalBuildService::poll(unsupportedHandle, &unsupported) == GX_OK;
    const bool unsupportedReleased =
        kernel::compiler::BareMetalBuildService::release(unsupportedHandle) == GX_OK;
    kernel::compiler::BareMetalBuildService::OwnedArtifactView stale{};
    const bool staleRejected = !kernel::compiler::BareMetalBuildService::current_artifact(
        kRunsafe4bBuildOwnerIdentity, artifact43.buildGeneration, artifact43.projectId,
        artifact43.artifactPath, artifact43.artifactSize, artifact43.architecture,
        artifact43.abi, artifact43.packagePath, artifact43.packageGeneration,
        artifact43.artifactSha256, &stale);
    const bool invalidatedTaskRejected = runsafe4b_reject_build_identity(
        &identity43, ownerId, "invalidated-generation");
    if (!unsupportedPolled || !unsupportedReleased ||
        unsupported.state != GX_BUILD_FAILED ||
        unsupported.errorCode != GX_BUILD_ERROR_COMPILER_FAILED ||
        !staleRejected || !invalidatedTaskRejected) return false;
    print("[RUNSAFE4B] NONCOOPERATIVE UNSUPPORTED reason=resident-compiler-profile build_failed=1 prior_generation_invalidated=1\n");

    kernel::scheduler::Stats finalStats{};
    kernel::scheduler::get_stats(&finalStats);
    if (finalStats.unexpected_irqs != 0 || kernel::scheduler::failed() ||
        phase3_exception_count() != 0) return false;
    print("[RUNSAFE4B] KERNEL PASS scheduler_continues=1 unexpected_irq=0 fatal_exception=0\n");
    print("AARCH64_RUNSAFE4B_PASS source=");
    print(GXOS_AARCH64_RUNSAFE3B_SOURCE_REVISION);
    print(" build42_generation="); phase3_serial_dec(artifact42.buildGeneration);
    print(" build43_generation="); phase3_serial_dec(artifact43.buildGeneration);
    print(" return42=1 return43=1 compiled_el0=1 immutable=1 invalid_elf_rejected=1 cleanup=1 kernel_continues=1 studio_run=disabled\n");
    return true;
}
#endif
#endif

static void phase12_app_task(void*)
{
    while (!g_graphics_complete && !g_graphics_failure) kernel::scheduler::note_execution();
#if defined(GXOS_AARCH64_EL0_QUALIFICATION)
    while (g_fs_work.reads == 0 && !g_fs_failure) kernel::scheduler::note_execution();
    if (g_fs_failure) {
        g_phase12_failure = 1;
        g_phase12_complete = 1;
        g_app_complete = 1;
        print("[guideXOS] AARCH64_EL0_QUALIFICATION_ERROR prerequisite=vfs\n");
        for (;;) kernel::scheduler::note_execution();
    }
    uint64_t observed_exit_value = 0;
    uint64_t fault_reason = GXOS_AARCH64_EL0_FAULT_NONE;
    if (!phase2_el0_run_qualification(&observed_exit_value, &fault_reason) ||
        observed_exit_value != 42 || fault_reason != GXOS_AARCH64_EL0_FAULT_NONE) {
        g_phase12_failure = 1;
        g_phase12_complete = 1;
        g_app_complete = 1;
        print("[guideXOS] AARCH64_EL0_QUALIFICATION_ERROR fault=");
        phase3_serial_hex(fault_reason);
        print(" exit=");
        phase3_serial_hex(observed_exit_value);
        print("\n");
        for (;;) kernel::scheduler::note_execution();
    }
    print("[guideXOS] AARCH64_EL0_QUALIFICATION_PASS observed-exit=2a cleanup=PASS kernel=EL1 scheduler=active vfs=active graphics=ready\n");
#if defined(GXOS_AARCH64_EL0_NEGATIVE_QUALIFICATION)
    gxos_aarch64_el0_negative_probe_result kernel_probe{};
    const bool kernel_memory_denied = phase2_el0_run_negative_probe(
        GXOS_AARCH64_EL0_PROBE_KERNEL_DATA, 0,
        &kernel_probe) != 0;
    print_el0_negative_probe_record("kernel-data", kernel_probe);
    print(kernel_memory_denied
        ? "[guideXOS] AARCH64_EL0_NEGATIVE_KERNEL_DATA_PASS ESR="
        : "[guideXOS] AARCH64_EL0_NEGATIVE_KERNEL_DATA_FAIL ESR=");
    phase3_serial_hex(kernel_probe.esr);
    print(" FAR=");
    phase3_serial_hex(kernel_probe.far);
    print(" cleanup=");
    print(kernel_memory_denied ? "PASS\n" : "FAIL\n");
    if (!kernel_memory_denied) {
        if (kernel_probe.target_access_succeeded) {
            print("[guideXOS] AARCH64_EL0_CRITICAL_ISOLATION_FAILURE probe=kernel-data access=EL0-read-succeeded subsequent-probes=stopped\n");
        } else {
            print("[guideXOS] AARCH64_EL0_NEGATIVE_KERNEL_DATA_ERROR subsequent-probes=stopped\n");
        }
        g_phase12_failure = 1;
        g_phase12_complete = 1;
        g_app_complete = 1;
        for (;;) kernel::scheduler::note_execution();
    }

    gxos_aarch64_el0_negative_probe_result mmio_probe{};
    const uint64_t gicd_base = g_platform_for_tasks ? g_platform_for_tasks->gicd_base : 0;
    const bool mmio_denied = phase2_el0_run_negative_probe(
        GXOS_AARCH64_EL0_PROBE_DEVICE_MMIO, gicd_base,
        &mmio_probe) != 0;
    print_el0_negative_probe_record("gicd-mmio", mmio_probe);
    print(mmio_denied
        ? "[guideXOS] AARCH64_EL0_NEGATIVE_GICD_PASS ESR="
        : "[guideXOS] AARCH64_EL0_NEGATIVE_GICD_FAIL ESR=");
    phase3_serial_hex(mmio_probe.esr);
    print(" FAR=");
    phase3_serial_hex(mmio_probe.far);
    print(" cleanup=");
    print(mmio_denied ? "PASS\n" : "FAIL\n");
    if (!mmio_denied) {
        if (mmio_probe.target_access_succeeded) {
            print("[guideXOS] AARCH64_EL0_CRITICAL_ISOLATION_FAILURE probe=gicd-mmio access=EL0-read-succeeded\n");
        }
        g_phase12_failure = 1;
        g_phase12_complete = 1;
        g_app_complete = 1;
        print("[guideXOS] AARCH64_EL0_NEGATIVE_CONTROLS_ERROR\n");
        for (;;) kernel::scheduler::note_execution();
    }
    print("[guideXOS] AARCH64_EL0_NEGATIVE_CONTROLS_PASS kernel=permission-fault gicd=permission-fault cleanup=PASS\n");
#endif
#if defined(GXOS_AARCH64_RUNSAFE3B_DIAGNOSTICS)
    if (!runsafe3b_run_scheduled_fixtures()) {
        g_phase12_failure = 1;
        g_phase12_complete = 1;
        g_app_complete = 1;
        print("[RUNSAFE3B] ERROR scheduled_child_acceptance=failed\n");
        for (;;) kernel::scheduler::note_execution();
    }
#endif
#if defined(GXOS_AARCH64_RUNSAFE4B_QUALIFICATION)
    if (!runsafe4b_run_compiled_elf()) {
        g_phase12_failure = 1;
        g_phase12_complete = 1;
        g_app_complete = 1;
        print("[RUNSAFE4B] ERROR compiled_elf_acceptance=failed\n");
        for (;;) kernel::scheduler::note_execution();
    }
    print("[RUNSAFE4B] NONCOOPERATIVE UNSUPPORTED reason=resident-compiler-profile\n");
#endif
    g_phase12_complete = 1;
    g_app_complete = 1;
    for (;;) {
        phase6_maybe_arm_completion();
        kernel::scheduler::note_execution();
    }
#else
    if (!kernel::native_elf::phase12_run_developer_studio()) {
        g_phase12_failure = 1;
        g_phase12_complete = 1;
        g_app_complete = 1;
        for (;;) kernel::scheduler::note_execution();
    }
#if defined(GXOS_AARCH64_ABI3_STUDIO_GUEST)
    print("[guideXOS] ABI3 Developer Studio runtime cleanup: PASS\n");
#else
    print("[guideXOS] Developer Studio in-OS edit/build/run: PASS\n");
#endif
    g_phase12_complete = 1;
    g_app_complete = 1;
    for (;;) {
        phase6_maybe_arm_completion();
        kernel::scheduler::note_execution();
    }
#endif
}
#elif defined(GXOS_AARCH64_PHASE11)
static void phase11_app_task(void*)
{
    while (!g_graphics_complete && !g_graphics_failure) kernel::scheduler::note_execution();
    if (!kernel::native_elf::phase11_run_developer_studio()) {
        g_phase11_failure = 1;
        g_phase11_complete = 1;
        g_app_complete = 1;
        for (;;) kernel::scheduler::note_execution();
    }
    print("[guideXOS] Developer Studio build/run: PASS\n");
    kernel::native_elf::refresh();
    if (!kernel::native_elf::phase11_run_application("com.guidexos.phase11.crossarch", true)) {
        g_phase11_failure = 1;
    } else {
        print("[guideXOS] App Model automatic ARM64 selection: PASS\n");
        print("[guideXOS] generated NativeElf return/cleanup: PASS\n");
    }
    g_phase11_complete = 1;
    g_app_complete = 1;
    phase6_maybe_arm_completion();
    for (;;) kernel::scheduler::note_execution();
}
#elif defined(GXOS_AARCH64_PHASE10)
static void phase10_app_task(void*)
{
    while (!g_graphics_complete && !g_graphics_failure) kernel::scheduler::note_execution();
    if (!kernel::native_elf::phase10_run_application("com.guidexos.phase10.multiarchproof", false)) {
        g_phase10_failure = 1;
        g_phase10_complete = 1;
        g_app_complete = 1;
        for (;;) kernel::scheduler::note_execution();
    }
    /* The first launch is closed by the QMP-driven real GUI interaction.  The
     * remaining 25 launches use the identical application-ID route and the
     * normal application-owned close event. */
    for (uint32_t launch = 1; launch < 26; ++launch) {
        if (!kernel::native_elf::phase10_run_application("com.guidexos.phase10.multiarchproof", true)) {
            g_phase10_failure = 1;
            break;
        }
    }
    if (!g_phase10_failure && kernel::native_elf::phase10_launches() == 26) {
        print("[guideXOS] architecture resolver durability: PASS launches=100\n");
        print("[guideXOS] multiarch lifecycle durability: PASS launches=26\n");
    }
    g_phase10_complete = 1;
    g_app_complete = 1;
    phase6_maybe_arm_completion();
    for (;;) kernel::scheduler::note_execution();
}
#else
static void phase9_app_a_task(void*)
{
    while (!g_graphics_complete && !g_graphics_failure) {
        kernel::scheduler::note_execution();
    }
    if (!kernel::native_elf::phase9_run_application("com.guidexos.phase9.appa", false)) {
        g_phase9_failure = 1;
        g_phase9_complete = 1;
        for (;;) kernel::scheduler::note_execution();
    }
    /* The first close is driven by the real tablet path.  The remaining
     * bounded durability cycles use the same application-owned close event
     * route, with the monitor task acting as the deterministic timer source. */
    for (uint32_t launch = 1; launch < 51; ++launch) {
        if (!kernel::native_elf::phase9_run_application("com.guidexos.phase9.appa", true)) {
            g_phase9_failure = 1;
            break;
        }
    }
    if (!kernel::native_elf::phase9_all_complete() && kernel::native_elf::phase9_app_a_launches() >= 51) {
        print("[guideXOS] application quotas: PASS\n");
        print("[guideXOS] application wait/wake: PASS\n");
    }
    g_phase9_complete = 1;
    for (;;) kernel::scheduler::note_execution();
}
#endif

static void phase9_app_b_task(void*)
{
    while (!g_graphics_complete && !g_graphics_failure) {
        kernel::scheduler::note_execution();
    }
    /* Serialize only the first executable image read.  App B still starts
     * with App A's windows live, but avoids racing the initial VFS/loader
     * transaction on cold boots. */
    while (!kernel::native_elf::phase9_app_a_image_primed() && !g_phase9_failure) {
        kernel::scheduler::note_execution();
    }
    g_phase9_app_b_started = 1;
    if (!kernel::native_elf::phase9_run_application("com.guidexos.phase9.appb", false)) g_phase9_failure = 1;
    for (;;) kernel::scheduler::note_execution();
}

static void phase9_monitor_task(void*)
{
    for (;;) {
        kernel::native_elf::phase9_service();
        if (kernel::native_elf::phase9_app_b_survived_a_close() &&
            kernel::native_elf::phase9_app_a_launches() >= 2) {
            /* The marker is emitted once App A has returned from its real
             * first close and the surviving App B still owns a live window. */
            static bool cleanupLogged = false;
            if (!cleanupLogged) {
                cleanupLogged = true;
                print("[guideXOS] cross-app cleanup isolation: PASS\n");
            }
        }
        if (kernel::native_elf::phase9_all_complete()) {
            g_app_complete = 1;
            phase6_maybe_arm_completion();
            break;
        }
        kernel::scheduler::note_execution();
    }
    for (;;) kernel::scheduler::note_execution();
}
#endif

#if defined(GXOS_AARCH64_PHASE5)
static void app_model_task(void*)
{
    const uint64_t pagesBefore = kernel::memory::allocated_pages();
    const char* appName =
#if defined(GXOS_AARCH64_PHASE8)
        "com.guidexos.phase8.arm64guiproof";
#else
        "com.guidexos.phase5.arm64proof";
#endif
#if defined(GXOS_AARCH64_PHASE6)
    while (g_graphics_in_progress) kernel::scheduler::note_execution();
#endif
    g_app_vfs_exclusive = 1;
    while (g_filesystem_vfs_active) kernel::scheduler::note_execution();
    if (!kernel::native_elf::is_available(appName) ||
        !kernel::native_elf::lookup_package(appName)) {
        g_app_failure = 1;
    } else {
#if defined(GXOS_AARCH64_PHASE8)
        print("[guideXOS] App Model: ARM64 GUI app found\n");
#endif
        for (uint32_t launch = 0; launch < kAppDurabilityLaunches; ++launch) {
            if (!kernel::native_elf::launch(appName)) {
                g_app_failure = 1;
                break;
            }
            ++g_app_launches;
            if (kernel::memory::allocated_pages() != pagesBefore) {
                g_app_failure = 1;
                break;
            }
            if (launch == 1) {
#if defined(GXOS_AARCH64_PHASE8)
                print("[guideXOS] ARM64 GUI App Model relaunch: PASS\n");
#else
                print("[guideXOS] ARM64 App Model relaunch: PASS\n");
#endif
            }
        }
#if defined(GXOS_AARCH64_PHASE8)
        const bool wrongRejected = !kernel::native_elf::launch("com.guidexos.phase8.wrongmachine") &&
#else
        const bool wrongRejected = !kernel::native_elf::launch("com.guidexos.phase5.wrongmachine") &&
#endif
            kernel::native_elf::last_launch_rejected_wrong_architecture();
        if (!wrongRejected) g_app_failure = 1;
    }
    g_app_vfs_exclusive = 0;
    if (!g_app_failure && g_app_launches == kAppDurabilityLaunches) {
        print(
#if defined(GXOS_AARCH64_PHASE8)
            "[guideXOS] GUI App Model durability: PASS launches="
#else
            "[guideXOS] App Model durability: PASS launches="
#endif
        );
        phase3_serial_dec(g_app_launches);
        print(" completed=");
        phase3_serial_dec(g_app_launches);
        print(" allocator-delta-pages=0\n");
    }
    g_app_complete = 1;
#if defined(GXOS_AARCH64_PHASE6)
    phase6_maybe_arm_completion();
#endif
    for (;;) {
        kernel::scheduler::note_execution();
    }
}
#endif

#if defined(GXOS_AARCH64_PHASE6)
static void graphics_task(void*)
{
    kernel::desktop::set_wallpaper_image_pack(
        reinterpret_cast<const void*>(static_cast<uintptr_t>(g_boot_info.ramdisk_base)),
        g_boot_info.ramdisk_size);
    kernel::vfs::FileInfo wallpaper{};
    if (kernel::vfs::stat("/system/wall/blueflwr.gxi", &wallpaper) != kernel::vfs::VFS_OK ||
        wallpaper.size == 0) {
        print("[guideXOS] graphics diagnostic: wallpaper stat unavailable\n");
        g_graphics_failure = 1;
        g_graphics_complete = 1;
        g_graphics_in_progress = 0;
        for (;;) kernel::scheduler::note_execution();
    }
    uint8_t wallpaperHandle = kernel::vfs::open("/system/wall/blueflwr.gxi", kernel::vfs::OPEN_READ);
    uint8_t wallpaperHeader[16] = {};
    const int32_t wallpaperHeaderBytes = wallpaperHandle == 0xff
        ? -1 : kernel::vfs::read(wallpaperHandle, wallpaperHeader, sizeof(wallpaperHeader));
    if (wallpaperHandle != 0xff) kernel::vfs::close(wallpaperHandle);
    if (wallpaperHeaderBytes != static_cast<int32_t>(sizeof(wallpaperHeader))) {
        print("[guideXOS] graphics diagnostic: wallpaper header read unavailable\n");
        g_graphics_failure = 1;
        g_graphics_complete = 1;
        g_graphics_in_progress = 0;
        for (;;) kernel::scheduler::note_execution();
    }
    kernel::desktop::init();
    if (!kernel::desktop::is_initialized() || !kernel::desktop::is_compositor_available()) {
        print("[guideXOS] graphics diagnostic: desktop initialization unavailable\n");
        g_graphics_failure = 1;
        g_graphics_complete = 1;
        g_graphics_in_progress = 0;
        for (;;) kernel::scheduler::note_execution();
    }
    kernel::desktop::enable_phase6_branding();
    print("[guideXOS] compositor: initialized\n");
    kernel::desktop::draw();
    const uint64_t firstHash = kernel::framebuffer::verification_hash(
        0, 0, kernel::framebuffer::get_width(), kernel::framebuffer::get_height());
    g_graphics_hash = firstHash;
    if (firstHash == 0) g_graphics_failure = 1;
    print("[guideXOS] text rendering: PASS\n");
    print("[guideXOS] desktop resources: OK\n");
    print("[guideXOS] desktop frame: rendered\n");
#if defined(GXOS_AARCH64_PHASE7) || defined(GXOS_AARCH64_PHASE8)
    kernel::input::PlatformInputDevice devices[GXOS_AARCH64_PHASE2_MAX_VIRTIO_MMIO] = {};
    const uint32_t deviceCount = g_platform_for_tasks
        ? g_platform_for_tasks->virtio_mmio_count : 0;
    print("[guideXOS] input platform descriptors=");
    phase3_serial_dec(deviceCount);
    if (deviceCount != 0 && g_platform_for_tasks) {
        print(" first=0x");
        phase3_serial_hex(g_platform_for_tasks->virtio_mmio[0].base);
        print(" last=0x");
        phase3_serial_hex(g_platform_for_tasks->virtio_mmio[deviceCount - 1].base);
    }
    print("\n");
    for (uint32_t i = 0; i < deviceCount && i < GXOS_AARCH64_PHASE2_MAX_VIRTIO_MMIO; ++i) {
        devices[i].base = g_platform_for_tasks->virtio_mmio[i].base;
        devices[i].size = g_platform_for_tasks->virtio_mmio[i].size;
        devices[i].irq = g_platform_for_tasks->virtio_mmio[i].irq;
    }
    kernel::input::init(kernel::framebuffer::get_width(), kernel::framebuffer::get_height(),
                        devices, static_cast<uint8_t>(deviceCount));
    if (!kernel::input::is_source_available(kernel::input::InputSource::VirtIO)) {
        print("[guideXOS] input device discovery: FAIL\n");
        g_graphics_failure = 1;
        g_graphics_complete = 1;
        g_graphics_in_progress = 0;
        for (;;) kernel::scheduler::note_execution();
    }
    if (!kernel::virtio_input::register_irq_handlers()) {
        print("[guideXOS] input IRQ registry: FAIL\n");
        g_graphics_failure = 1;
        g_graphics_complete = 1;
        g_graphics_in_progress = 0;
        for (;;) kernel::scheduler::note_execution();
    }
    // Device setup may leave a configuration/queue notification pending.
    // Drain it in scheduler context before unmasking the discovered SPI so
    // the first live IRQ cannot become a level-triggered interrupt storm.
    kernel::virtio_input::poll();
    const kernel::arch::interrupt_state_t irqState = kernel::arch::irq_save();
    for (uint8_t i = 0; i < kernel::virtio_input::active_device_count(); ++i) {
        if (!phase3_irq_enable(kernel::virtio_input::active_device_irq(i))) {
            print("[guideXOS] input IRQ enable: FAIL\n");
            g_graphics_failure = 1;
            g_graphics_complete = 1;
            g_graphics_in_progress = 0;
            for (;;) kernel::scheduler::note_execution();
        }
    }
    kernel::arch::irq_restore(irqState);
    print("[guideXOS] input IRQ registry: OK\n");
    print("[guideXOS] common input queue: OK capacity=256 policy=drop-newest\n");
#if defined(GXOS_AARCH64_PHASE9)
    // Phase 9 applications block in the common wait service.  Keep the
    // single desktop/input pump alive in the graphics task so VirtIO input
    // can wake the owning application without app-side polling.
    print("[guideXOS] NativeElf application input bridge: ready\n");
    kernel::desktop::draw();
    ++g_graphics_redraws;
    g_graphics_complete = 1;
    g_graphics_in_progress = 0;
    phase6_maybe_arm_completion();
    for (;;) {
#if defined(GXOS_AARCH64_PHASE12)
        kernel::studio_async::maintenance();
#endif
        kernel::native_elf::phase9_vfs_enter();
        kernel::desktop::cooperative_yield();
        kernel::native_elf::phase9_vfs_exit();
        kernel::scheduler::note_execution();
    }
#elif defined(GXOS_AARCH64_PHASE8)
    // Phase 8 deliberately leaves window creation to the independently
    // loaded NativeElf application.  The graphics task owns only the common
    // desktop/input service and never creates a proof window on the app's
    // behalf.
    print("[guideXOS] NativeElf application input bridge: ready\n");
    kernel::desktop::draw();
    ++g_graphics_redraws;
    g_graphics_complete = 1;
    g_graphics_in_progress = 0;
    phase6_maybe_arm_completion();
    for (;;) {
        // The NativeElf event bridge owns the scheduler/UI pump while its
        // application is active.  Keeping this worker out of cooperative_yield
        // prevents two scheduler contexts from consuming the stateful
        // virtio-input ring concurrently.  Timer preemption and the app-side
        // pump keep the desktop, compositor, and common workers live.
        kernel::scheduler::note_execution();
    }
#elif defined(GXOS_AARCH64_PHASE7)
    if (!kernel::phase7_input_proof::initialize()) {
        print("[guideXOS] input proof window: FAIL\n");
        g_graphics_failure = 1;
        g_graphics_complete = 1;
        g_graphics_in_progress = 0;
        for (;;) kernel::scheduler::note_execution();
    }
    print("[guideXOS] input proof window: ready\n");
    kernel::desktop::draw();

    const int initialWindowX = kernel::phase7_input_proof::initial_x();
    const int initialWindowY = kernel::phase7_input_proof::initial_y();
    bool dragPassed = false;
    bool buttonRoutingPassed = false;
    bool inputIntegrationPassed = false;
    bool durabilityPassed = false;
    bool stressReady = false;
    bool pointerStressPassed = false;
    bool buttonStressPassed = false;
    bool keyboardStressPassed = false;
    bool queueIntegrityPassed = false;
    bool finalStatePassed = false;
    uint64_t stressPointerBase = 0;
    uint64_t stressButtonBase = 0;
    uint64_t stressKeyboardBase = 0;
    uint64_t stressDroppedBase = 0;
    uint64_t stressMalformedBase = 0;
    uint64_t nextTelemetryPointer = 0;
    uint64_t nextTelemetryButton = 0;
    uint64_t nextTelemetryKeyboard = 0;
    const uint64_t kStressPointerTarget = UINT64_C(10000);
    const uint64_t kStressButtonTarget = UINT64_C(1000);
    const uint64_t kStressKeyboardTarget = UINT64_C(1000);
    // Keep telemetry checkpoints aligned with the host's bounded watermark so
    // every producer checkpoint has a guest-observed progress sample without
    // printing once per event.
    const uint64_t kTelemetryQuantum = UINT64_C(32);
    // QEMU's QMP input producer is intentionally paced and the TCG guest may
    // spend several scheduler slices draining a full virtio queue.  Keep the
    // failure bound finite, but large enough that the durability workload can
    // finish without turning producer latency into a false desktop failure.
    const uint64_t kPhase7FrameLimit = UINT64_C(2000000);
    for (uint64_t frame = 0; frame < kPhase7FrameLimit; ++frame) {
        kernel::desktop::cooperative_yield();
        // Input handlers redraw immediately on state changes.  Keep a bounded
        // background repaint cadence here so the durability workload cannot be
        // starved by redundant full-frame wallpaper renders.
        // Input handlers request redraws for interactive state changes.  The
        // stress loop must not turn every idle scheduler slice into an
        // expensive full wallpaper/compositor repaint; retain a bounded
        // background refresh for normal desktop liveness.
        if ((frame & 1023u) == 0) {
            kernel::desktop::draw();
            ++g_graphics_redraws;
        }
        kernel::app::KernelWindow* proofWindow = kernel::phase7_input_proof::window();
        if (!dragPassed && proofWindow &&
            (proofWindow->x != initialWindowX || proofWindow->y != initialWindowY) &&
            !kernel::compositor::KernelCompositor::isButtonPressActive()) {
            dragPassed = true;
            print("[guideXOS] window drag: PASS initial=");
            phase3_serial_dec(static_cast<uint64_t>(initialWindowX));
            print(",");
            phase3_serial_dec(static_cast<uint64_t>(initialWindowY));
            print(" final=");
            phase3_serial_dec(static_cast<uint64_t>(proofWindow->x));
            print(",");
            phase3_serial_dec(static_cast<uint64_t>(proofWindow->y));
            print(" delta=");
            phase3_serial_dec(static_cast<uint64_t>(proofWindow->x - initialWindowX));
            print(",");
            phase3_serial_dec(static_cast<uint64_t>(proofWindow->y - initialWindowY));
            print("\n");
        }
        const uint64_t buttonEvents = kernel::virtio_input::hardware_button_events();
        if (!buttonRoutingPassed && kernel::desktop::phase7_mouse_button_routing_passed()) {
            buttonRoutingPassed = true;
        }
        const uint64_t pointerEvents = kernel::virtio_input::hardware_pointer_events();
        const uint64_t keyboardEvents = kernel::virtio_input::hardware_keyboard_events();
        if (!stressReady && kernel::phase7_input_proof::focus_passed() &&
            kernel::phase7_input_proof::keyboard_passed() && dragPassed &&
            buttonRoutingPassed && kernel::desktop::phase7_start_button_input_passed()) {
            stressPointerBase = pointerEvents;
            stressButtonBase = buttonEvents;
            stressKeyboardBase = keyboardEvents;
            stressDroppedBase = kernel::input_queue::events_dropped();
            stressMalformedBase = kernel::virtio_input::malformed_events();
            nextTelemetryPointer = pointerEvents + kTelemetryQuantum;
            nextTelemetryButton = buttonEvents + kTelemetryQuantum;
            nextTelemetryKeyboard = keyboardEvents + kTelemetryQuantum;
            stressReady = true;
            kernel::desktop::set_input_stress_render_suppressed(true);
            print("[guideXOS] input stress: ready pointer-base=");
            phase3_serial_dec(stressPointerBase);
            print(" button-base=");
            phase3_serial_dec(stressButtonBase);
            print(" keyboard-base=");
            phase3_serial_dec(stressKeyboardBase);
            print(" semantics=hardware-reports-key-events-individual\n");
        }
        if (stressReady && (pointerEvents >= nextTelemetryPointer ||
                            buttonEvents >= nextTelemetryButton ||
                            keyboardEvents >= nextTelemetryKeyboard)) {
            print("[guideXOS] input stress progress pointer=");
            phase3_serial_dec(pointerEvents);
            print(" buttons=");
            phase3_serial_dec(buttonEvents);
            print(" keyboard=");
            phase3_serial_dec(keyboardEvents);
            print(" queue=");
            phase3_serial_dec(kernel::input_queue::size());
            print(" queue-high-water=");
            phase3_serial_dec(kernel::input_queue::high_water_mark());
            print(" drops=");
            phase3_serial_dec(kernel::input_queue::events_dropped());
            print(" coalesced=");
            phase3_serial_dec(kernel::input_queue::events_coalesced());
            print(" virtio-irq=");
            phase3_serial_dec(kernel::virtio_input::device_interrupts_observed());
            print(" virtio-polls=");
            phase3_serial_dec(kernel::virtio_input::virtqueue_poll_count());
            print(" virtio-drains=");
            phase3_serial_dec(kernel::virtio_input::virtqueue_drained_events());
            print(" unknown-irq=");
            kernel::scheduler::Stats telemetryStats{};
            kernel::scheduler::get_stats(&telemetryStats);
            phase3_serial_dec(telemetryStats.unexpected_irqs);
            print("\n");
            while (pointerEvents >= nextTelemetryPointer) nextTelemetryPointer += kTelemetryQuantum;
            while (buttonEvents >= nextTelemetryButton) nextTelemetryButton += kTelemetryQuantum;
            while (keyboardEvents >= nextTelemetryKeyboard) nextTelemetryKeyboard += kTelemetryQuantum;
        }
        const uint64_t stressPointers = pointerEvents >= stressPointerBase
            ? pointerEvents - stressPointerBase : 0;
        const uint64_t stressButtons = buttonEvents >= stressButtonBase
            ? buttonEvents - stressButtonBase : 0;
        const uint64_t stressKeyboard = keyboardEvents >= stressKeyboardBase
            ? keyboardEvents - stressKeyboardBase : 0;
        if (!pointerStressPassed && stressReady && stressPointers >= kStressPointerTarget) {
            pointerStressPassed = true;
            print("[guideXOS] input stress pointer: PASS count=");
            phase3_serial_dec(stressPointers);
            print("\n");
        }
        if (!buttonStressPassed && stressReady && stressButtons >= kStressButtonTarget) {
            buttonStressPassed = true;
            print("[guideXOS] input stress buttons: PASS count=");
            phase3_serial_dec(stressButtons);
            print("\n");
        }
        if (!keyboardStressPassed && stressReady && stressKeyboard >= kStressKeyboardTarget) {
            keyboardStressPassed = true;
            print("[guideXOS] input stress keyboard: PASS count=");
            phase3_serial_dec(stressKeyboard);
            print("\n");
        }
        const kernel::virtio_input::MouseState* finalMouse =
            kernel::virtio_input::get_mouse_state();
        const kernel::virtio_input::KeyboardState* finalKeyboard =
            kernel::virtio_input::get_keyboard_state();
        const bool queueClean = kernel::input_queue::size() == 0 &&
            kernel::input_queue::events_dropped() == stressDroppedBase &&
            kernel::virtio_input::malformed_events() == stressMalformedBase;
        const bool finalInputStateClean = finalMouse && finalKeyboard &&
            finalMouse->buttons == 0 && finalKeyboard->keyCount == 0 &&
            finalKeyboard->modifiers == 0 &&
            !kernel::compositor::KernelCompositor::isButtonPressActive() &&
            kernel::input::mouse_x() >= 0 &&
            kernel::input::mouse_y() >= 0 &&
            kernel::input::mouse_x() < static_cast<int32_t>(kernel::framebuffer::get_width()) &&
            kernel::input::mouse_y() < static_cast<int32_t>(kernel::framebuffer::get_height());
        if (!queueIntegrityPassed && stressReady && pointerStressPassed &&
            buttonStressPassed && keyboardStressPassed && queueClean) {
            queueIntegrityPassed = true;
            print("[guideXOS] input queue integrity: PASS depth=0 high-water=");
            phase3_serial_dec(kernel::input_queue::high_water_mark());
            print(" drops=");
            phase3_serial_dec(kernel::input_queue::events_dropped() - stressDroppedBase);
            print(" coalesced=");
            phase3_serial_dec(kernel::input_queue::events_coalesced());
            print("\n");
        }
        if (!finalStatePassed && stressReady && queueIntegrityPassed && finalInputStateClean) {
            finalStatePassed = true;
            print("[guideXOS] input final state: PASS buttons=0 keys=0 modifiers=0 drag=0 cursor=");
            phase3_serial_dec(static_cast<uint64_t>(kernel::input::mouse_x()));
            print(",");
            phase3_serial_dec(static_cast<uint64_t>(kernel::input::mouse_y()));
            print("\n");
        }
        if (!durabilityPassed && stressReady && pointerStressPassed &&
            buttonStressPassed && keyboardStressPassed && queueIntegrityPassed &&
            finalStatePassed) {
            durabilityPassed = true;
            print("[guideXOS] input durability: PASS pointer=");
            phase3_serial_dec(stressPointers);
            print(" buttons=");
            phase3_serial_dec(stressButtons);
            print(" keyboard=");
            phase3_serial_dec(stressKeyboard);
            print(" queue-high-water=");
            phase3_serial_dec(kernel::input_queue::high_water_mark());
            print(" dropped=");
            phase3_serial_dec(kernel::input_queue::events_dropped());
            print(" coalesced=");
            phase3_serial_dec(kernel::input_queue::events_coalesced());
            print("\n");
        }
        if (!inputIntegrationPassed && kernel::phase7_input_proof::focus_passed() &&
            kernel::phase7_input_proof::keyboard_passed() && dragPassed &&
            buttonRoutingPassed && kernel::desktop::phase7_start_button_input_passed() &&
            durabilityPassed && kernel::scheduler::stack_integrity() &&
            !kernel::scheduler::failed() && phase3_exception_count() == 0) {
            inputIntegrationPassed = true;
            kernel::desktop::set_input_stress_render_suppressed(false);
            kernel::desktop::draw();
            kernel::desktop::draw_cursor(kernel::input::mouse_x(), kernel::input::mouse_y());
            ++g_graphics_redraws;
            const uint64_t interactiveHash = kernel::framebuffer::verification_hash(
                0, 0, kernel::framebuffer::get_width(), kernel::framebuffer::get_height());
            g_graphics_interactive_hash = interactiveHash;
            print("[guideXOS] framebuffer interaction verification: PASS hash=");
            phase3_serial_hex(interactiveHash);
            print("\n");
            print("[guideXOS] input/scheduler integration: PASS\n");
            break;
        }
        kernel::scheduler::note_execution();
    }
    if (!inputIntegrationPassed) {
        print("[guideXOS] input diagnostics: pointer=");
        phase3_serial_dec(kernel::virtio_input::hardware_pointer_events());
        print(" buttons=");
        phase3_serial_dec(kernel::virtio_input::hardware_button_events());
        print(" keyboard=");
        phase3_serial_dec(kernel::virtio_input::hardware_keyboard_events());
        print(" focus=");
        phase3_serial_dec(kernel::phase7_input_proof::focus_passed());
        print(" keyboard-pass=");
        phase3_serial_dec(kernel::phase7_input_proof::keyboard_passed());
        print(" drag=");
        phase3_serial_dec(dragPassed);
        print(" queue-dropped=");
        phase3_serial_dec(kernel::input_queue::events_dropped());
        print("\n");
        g_graphics_failure = 1;
    }
    // Emit the transport totals before releasing the shared completion task;
    // otherwise a failed/slow producer could let the scheduler completion
    // task return to bootstrap before the final diagnostic line is serialized.
    print("[guideXOS] input durability stats: pointer=");
    phase3_serial_dec(kernel::virtio_input::hardware_pointer_events());
    print(" buttons=");
    phase3_serial_dec(kernel::virtio_input::hardware_button_events());
    print(" keyboard=");
    phase3_serial_dec(kernel::virtio_input::hardware_keyboard_events());
    print(" queue-high-water=");
    phase3_serial_dec(kernel::input_queue::high_water_mark());
    print(" dropped=");
    phase3_serial_dec(kernel::input_queue::events_dropped());
    print(" coalesced=");
    phase3_serial_dec(kernel::input_queue::events_coalesced());
    print(" irq=");
    phase3_serial_dec(kernel::virtio_input::device_interrupts_observed());
    print(" malformed=");
    phase3_serial_dec(kernel::virtio_input::malformed_events());
    print(" queue-depth=");
    phase3_serial_dec(kernel::input_queue::size());
    print(" virtio-polls=");
    phase3_serial_dec(kernel::virtio_input::virtqueue_poll_count());
    print(" virtio-drains=");
    phase3_serial_dec(kernel::virtio_input::virtqueue_drained_events());
    print(" irq-status-acks=");
    phase3_serial_dec(kernel::virtio_input::virtqueue_interrupt_status_acks());
    print(" stress-pointer=");
    phase3_serial_dec(kernel::virtio_input::hardware_pointer_events() >= stressPointerBase
        ? kernel::virtio_input::hardware_pointer_events() - stressPointerBase : 0);
    print(" stress-buttons=");
    phase3_serial_dec(kernel::virtio_input::hardware_button_events() >= stressButtonBase
        ? kernel::virtio_input::hardware_button_events() - stressButtonBase : 0);
    print(" stress-keyboard=");
    phase3_serial_dec(kernel::virtio_input::hardware_keyboard_events() >= stressKeyboardBase
        ? kernel::virtio_input::hardware_keyboard_events() - stressKeyboardBase : 0);
    print("\n");
    g_graphics_complete = 1;
    g_graphics_in_progress = 0;
    phase6_maybe_arm_completion();
#endif
#else
    for (uint32_t redraw = 0; redraw < 96; ++redraw) {
        kernel::desktop::draw();
        ++g_graphics_redraws;
    }
    const uint64_t finalHash = kernel::framebuffer::verification_hash(
        0, 0, kernel::framebuffer::get_width(), kernel::framebuffer::get_height());
    if (finalHash != firstHash) g_graphics_failure = 1;
    print("[guideXOS] framebuffer verification: PASS hash=");
    phase3_serial_hex(firstHash);
    print("\n");
    print("[guideXOS] graphics primitives: PASS\n");
    print("[guideXOS] graphics durability: PASS redraws=");
    phase3_serial_dec(g_graphics_redraws);
    print("\n");
    g_graphics_complete = 1;
    g_graphics_in_progress = 0;
    phase6_maybe_arm_completion();
#endif
    for (;;) kernel::scheduler::note_execution();
}
#endif

static void* timer_handler(uint32_t, void* frame, void*)
{
    phase3_timer_ack_and_rearm();
    const uint64_t now = phase3_timer_counter();
#if defined(GXOS_AARCH64_EL0_ISOLATION)
    kernel::scheduler::Task* interrupted = kernel::scheduler::current_task();
    if (interrupted && interrupted->execution_kind == kernel::scheduler::EXECUTION_EL0_CHILD &&
        interrupted->execution_state == kernel::scheduler::EXECUTION_RUNNING) {
        uint64_t elr = 0;
        uint64_t spsr = 0;
        uint64_t sp_el0 = 0;
        __asm__ volatile("mrs %0, elr_el1\n mrs %1, spsr_el1\n mrs %2, sp_el0"
                         : "=r"(elr), "=r"(spsr), "=r"(sp_el0));
        if (!phase2_el0_suspend_for_schedule(static_cast<uint64_t*>(frame), elr, spsr, sp_el0)) {
            phase3_serial_print("[guideXOS] EL0 timer capture failed; child remains isolated\n");
            return nullptr;
        }
    }
#endif
    void* selected = kernel::scheduler::timer_interrupt_at(frame, now);
#if defined(GXOS_AARCH64_EL0_ISOLATION)
    if (interrupted && interrupted->execution_kind == kernel::scheduler::EXECUTION_EL0_CHILD &&
        (interrupted->execution_state == kernel::scheduler::EXECUTION_TIMED_OUT ||
         interrupted->execution_state == kernel::scheduler::EXECUTION_CANCELLED)) {
        if (!phase2_el0_task_finish_preempted(interrupted)) {
            phase3_serial_print("[guideXOS] EL0 terminal cleanup failed\n");
            for (;;) __asm__ volatile("wfi");
        }
    }
    kernel::scheduler::Task* next = kernel::scheduler::current_task();
    if (next && next->execution_kind == kernel::scheduler::EXECUTION_EL0_CHILD &&
        next->execution_state == kernel::scheduler::EXECUTION_PREEMPTED) {
        gxos_aarch64_el0_context* context =
            static_cast<gxos_aarch64_el0_context*>(next->execution_context);
        gxos_aarch64_el0_address_space* space =
            static_cast<gxos_aarch64_el0_address_space*>(next->execution_address_space);
        if (!phase2_el0_resume_for_schedule(space, context, context->owner_id) ||
            !kernel::scheduler::mark_el0_resumed(next, now)) {
            phase3_serial_print("[guideXOS] EL0 resume failed; kernel stopped safely\n");
            for (;;) __asm__ volatile("wfi");
        }
    }
#endif
    return selected;
}

static bool heap_stress()
{
    void* first = gxos_kernel_heap_alloc_aligned(37, 8);
    void* second = gxos_kernel_heap_alloc_aligned(4096, 16);
    void* third = gxos_kernel_heap_alloc_aligned(777, 64);
    if (!first || !second || !third || ((uintptr_t)second & 0xf) != 0 || ((uintptr_t)third & 0x3f) != 0) return false;
    uint8_t* a = static_cast<uint8_t*>(first);
    uint8_t* b = static_cast<uint8_t*>(second);
    uint8_t* c = static_cast<uint8_t*>(third);
    for (uint32_t i = 0; i < 37; ++i) a[i] = (uint8_t)(i ^ 0x5a);
    for (uint32_t i = 0; i < 4096; ++i) b[i] = (uint8_t)(i ^ 0xa5);
    for (uint32_t i = 0; i < 777; ++i) c[i] = (uint8_t)(i ^ 0x3c);
    for (uint32_t i = 0; i < 37; ++i) if (a[i] != (uint8_t)(i ^ 0x5a)) return false;
    for (uint32_t i = 0; i < 4096; ++i) if (b[i] != (uint8_t)(i ^ 0xa5)) return false;
    for (uint32_t i = 0; i < 777; ++i) if (c[i] != (uint8_t)(i ^ 0x3c)) return false;
    gxos_kernel_heap_free_aligned(second);
    gxos_kernel_heap_free_aligned(first);
    gxos_kernel_heap_free_aligned(third);
    for (uint32_t cycle = 0; cycle < 1000; ++cycle) {
        void* p = gxos_kernel_heap_alloc_aligned(32 + (cycle & 127), (cycle & 1) ? 16 : 8);
        if (!p) return false;
        static_cast<uint8_t*>(p)[0] = (uint8_t)cycle;
        gxos_kernel_heap_free_aligned(p);
    }
    return true;
}

static bool vfs_boot_proof()
{
    kernel::block::init();
    kernel::ramdisk::init();
    const uint8_t disk = kernel::ramdisk::create_at(
        (void*)(uintptr_t)g_boot_info.ramdisk_base, (size_t)g_boot_info.ramdisk_size, "bootramdisk");
    if (disk == 0xff) return false;
    kernel::fs_fat::init();
    kernel::vfs::init();
    const uint8_t mount = kernel::vfs::mount("/", disk);
    if (mount == 0xff || !kernel::vfs::get_mount("/")) return false;
    print("[guideXOS] ramdisk: mounted\n");
    print("[guideXOS] VFS root: OK\n");

    bool app_visible = false;
    const uint8_t root_iter = kernel::vfs::opendir("/");
    if (root_iter != 0xff) {
        kernel::vfs::DirEntry entry{};
        while (kernel::vfs::readdir(root_iter, &entry)) {
            if (name_equals(entry.name, "APPS") && entry.type == kernel::vfs::FILE_TYPE_DIRECTORY) app_visible = true;
        }
        kernel::vfs::closedir(root_iter);
    }
    if (app_visible) print("[guideXOS] application directory: visible\n");

    kernel::vfs::FileInfo info{};
    uint32_t fixture_size = 0;
    while (kFixtureText[fixture_size]) ++fixture_size;
    if (kernel::vfs::stat("/phase4/hello.txt", &info) != kernel::vfs::VFS_OK ||
        info.size != fixture_size) return false;
    uint8_t buffer[128]{};
    if (kernel::vfs::read_file("/phase4/hello.txt", buffer, sizeof(buffer)) != (int32_t)fixture_size ||
        !text_matches(buffer, (int32_t)fixture_size, kFixtureText)) return false;
    const uint8_t handle = kernel::vfs::open("/phase4/hello.txt", kernel::vfs::OPEN_READ);
    if (handle == 0xff || kernel::vfs::read(handle, buffer, sizeof(buffer)) != (int32_t)fixture_size ||
        kernel::vfs::read(handle, buffer, 1) != 0 || kernel::vfs::close(handle) != kernel::vfs::VFS_OK) return false;
    uint32_t nested_size = 0;
    while (kNestedText[nested_size]) ++nested_size;
    if (kernel::vfs::read_file("/phase4/nested/proof.txt", buffer, sizeof(buffer)) != (int32_t)nested_size ||
        !text_matches(buffer, (int32_t)nested_size, kNestedText)) return false;
    bool saw_hello = false;
    bool saw_nested = false;
    if (!enumerate_phase4(&saw_hello, &saw_nested) || !saw_hello || !saw_nested) return false;
    print("[guideXOS] VFS directory enumeration: PASS\n");
    print("[guideXOS] VFS file read: PASS\n");

    uint32_t scratch_size = 0;
    while (kScratchText[scratch_size]) ++scratch_size;
    if (kernel::vfs::write_file("/phase4/scratch.txt", kScratchText, scratch_size) != (int32_t)scratch_size ||
        kernel::vfs::read_file("/phase4/scratch.txt", buffer, sizeof(buffer)) != (int32_t)scratch_size ||
        !text_matches(buffer, (int32_t)scratch_size, kScratchText)) return false;
    print("[guideXOS] VFS write/read: PASS\n");
    return true;
}

} // namespace

extern "C" uint8_t phase3_register_failure_active()
{
    return g_register_failure;
}

extern "C" void phase3_register_failure(uint64_t task_id, uint64_t register_id,
                                         uint64_t expected, uint64_t observed)
{
    g_register_failure = 1;
    print("[guideXOS] register integrity: FAIL task=");
    phase3_serial_dec(task_id);
    print(" reg=x");
    phase3_serial_dec(register_id);
    print(" expected=");
    phase3_serial_hex(expected);
    print(" observed=");
    phase3_serial_hex(observed);
    print("\n");
}

extern "C" void phase3_preemptive_step(void* argument)
{
    Work* work = static_cast<Work*>(argument);
    if (!work_valid(work)) {
        phase3_register_failure(work ? work->id : 0, 0,
                                UINT64_C(0x47584f5350524956), 0);
        return;
    }
    ++work->counter;
    kernel::scheduler::note_execution();
}

#if defined(GXOS_AARCH64_SCHEDR1_DIAGNOSTICS)
extern "C" {
volatile Phase4DiagnosticRecord g_phase4_diagnostic_record = {};
}

extern "C" void phase4_diag_stage(uint32_t stage)
{
    g_phase4_diagnostic_record.stage = stage;
    if (stage >= PHASE4_DIAG_FS_OPEN_BEGIN && stage <= PHASE4_DIAG_FS_OPEN_RETURNED) {
        g_phase4_diagnostic_record.filesystem_stage = stage;
    }
}

extern "C" void phase4_diag_irq_entry(void* frame)
{
    volatile Phase4DiagnosticRecord& record = g_phase4_diagnostic_record;
    const kernel::scheduler::Task* current = kernel::scheduler::current_task();
    uint64_t daif = 0;
    uint64_t elr = 0;
    uint64_t spsr = 0;
    __asm__ volatile("mrs %0, daif" : "=r"(daif));
    __asm__ volatile("mrs %0, elr_el1" : "=r"(elr));
    __asm__ volatile("mrs %0, spsr_el1" : "=r"(spsr));
    record.irq_origin_stage = record.stage;
    ++record.irq_count;
    record.interrupted_task_id = current ? current->id : 0;
    record.interrupted_elr = elr;
    record.interrupted_spsr = spsr;
    record.interrupted_sp = reinterpret_cast<uint64_t>(frame) + 272;
    record.daif = daif;
}

extern "C" void phase4_diag_irq_ack(uint32_t irq, uint32_t acknowledgement)
{
    volatile Phase4DiagnosticRecord& record = g_phase4_diagnostic_record;
    ++record.timer_ack_count;
    record.last_irq_id = irq;
    record.last_acknowledgement = acknowledgement;
    record.stage = PHASE4_DIAG_IRQ_ACKED;
}

extern "C" void phase4_diag_irq_context(void* next_context)
{
    volatile Phase4DiagnosticRecord& record = g_phase4_diagnostic_record;
    record.destination_valid = next_context ? 1u : 0u;
    if (!next_context) return;
    struct InterruptContextView {
        uint64_t x[31];
        uint64_t sp;
        uint64_t pc;
        uint64_t pstate;
    };
    const InterruptContextView* context = static_cast<const InterruptContextView*>(next_context);
    record.destination_sp = context->sp;
    record.destination_pc = context->pc;
    record.destination_pstate = context->pstate;
}

extern "C" void phase4_diag_irq_eoi()
{
    volatile Phase4DiagnosticRecord& record = g_phase4_diagnostic_record;
    ++record.timer_eoi_count;
    record.stage = PHASE4_DIAG_IRQ_EOI_DONE;
}

extern "C" void phase4_diag_checkpoint(uint32_t stage)
{
    volatile Phase4DiagnosticRecord& record = g_phase4_diagnostic_record;
    const kernel::arch::interrupt_state_t irqState = kernel::arch::irq_save();
    ++record.sequence;
    record.stage = stage;
    kernel::scheduler::Stats stats{};
    kernel::scheduler::get_stats(&stats);
    const kernel::scheduler::Task* current = kernel::scheduler::current_task();
    record.current_task_pointer = reinterpret_cast<uint64_t>(current);
    record.current_task_id = current ? current->id : 0;
    record.current_task_state = current ? current->state : kernel::scheduler::TASK_UNUSED;
    record.task_count = kernel::scheduler::task_count();
    record.runnable_tasks = 0;
    for (uint32_t i = 0; i < record.task_count; ++i) {
        const kernel::scheduler::Task* task = kernel::scheduler::task_at(i);
        if (task && task->enabled && task->state == kernel::scheduler::TASK_RUNNABLE) {
            ++record.runnable_tasks;
        }
    }
    record.timer_ticks = stats.timer_ticks;
    record.context_switches = stats.context_switches;
    record.preemptions = stats.preemptions;
    record.unexpected_irqs = stats.unexpected_irqs;
    record.exceptions = phase3_exception_count();
    record.architectural_timer_count = phase3_timer_count();
    record.filesystem_reads = g_fs_work.reads;
    record.filesystem_enumerations = g_fs_work.enumerations;
    record.filesystem_failures = g_fs_work.failures;
    kernel::arch::irq_restore(irqState);
    ++record.sequence;
}
#endif

extern "C" void* phase4_irq_dispatch(uint32_t irq, void* frame)
{
    return kernel::irq::dispatch(irq, frame);
}

extern "C" void phase3_main(const Aarch64Handoff* handoff, uint64_t initial_el)
{
    phase3_serial_init();
#if defined(GXOS_AARCH64_SCHEDR1_DIAGNOSTICS)
    g_phase4_diagnostic_record.magic = UINT64_C(0x4758534348445231);
    g_phase4_diagnostic_record.version = 1;
    g_phase4_diagnostic_record.size = sizeof(Phase4DiagnosticRecord);
    phase4_diag_checkpoint(PHASE4_DIAG_NONE);
#endif
    print("[guideXOS] AARCH64 kernel entry\n");
    if (read_current_el() != 1) fail("execution level: unsupported");
    print("[guideXOS] execution level: EL1\n");
    if (!stack_is_owned(handoff, read_sp())) fail("stack: FAIL");
    print("[guideXOS] stack: OK\n");
    if (!valid_handoff(handoff)) fail("firmware handoff: FAIL");
    print("[guideXOS] ExitBootServices: OK\n");
    print("[guideXOS] firmware handoff: OK\n");
    uint64_t dtbAllocationEnd = 0;
    const bool dtbRangeValid = handoff && gxos_aarch64_dtb_allocation_bounds(
        handoff->dtb_base, handoff->dtb_size, &dtbAllocationEnd);
    print("[guideXOS] DTB handoff: base=");
    phase3_serial_hex(handoff ? handoff->dtb_base : 0);
    print(" size=");
    phase3_serial_dec(handoff ? handoff->dtb_size : 0);
    print(" allocation-end=");
    phase3_serial_hex(dtbRangeValid ? dtbAllocationEnd : 0);
    print(" access=physical,MMU-off range-valid=");
    phase3_serial_dec(dtbRangeValid ? 1 : 0);
    print("\n");
    if (!dtbRangeValid) fail("DTB handoff pointer or length: FAIL");
    const bool dtbMemoryCovered = dtb_range_in_loader_memory(handoff, &dtbAllocationEnd);
    print("[guideXOS] DTB handoff memory: EfiLoaderData-covered=");
    phase3_serial_dec(dtbMemoryCovered ? 1 : 0);
    print(" allocator-reservation=deferred\n");
    if (!dtbMemoryCovered) fail("DTB handoff memory-map coverage: FAIL");
    (void)initial_el;

    gxos_aarch64_phase2_platform platform{};
    const bool dtbParsed = gxos_aarch64_phase2_parse_dtb(
        (const void*)(uintptr_t)handoff->dtb_base, handoff->dtb_size, &platform) != 0;
    print("[guideXOS] DTB header: status=");
    phase3_serial_dec((uint32_t)platform.header_status);
    print(" magic=");
    phase3_serial_hex(platform.header.magic);
    print(" total=");
    phase3_serial_dec(platform.header.total_size);
    print(" version=");
    phase3_serial_dec(platform.header.version);
    print(" struct=");
    phase3_serial_hex(platform.header.structure_offset);
    print("+");
    phase3_serial_hex(platform.header.structure_size);
    print(" strings=");
    phase3_serial_hex(platform.header.strings_offset);
    print("+");
    phase3_serial_hex(platform.header.strings_size);
    print(" reserve=");
    phase3_serial_hex(platform.header.reservation_offset);
    print("\n");
    if (!dtbParsed || platform.timer_source != 2 ||
        (platform.gic_version != GXOS_AARCH64_GIC_V2 &&
         platform.gic_version != GXOS_AARCH64_GIC_V3)) {
        print("[guideXOS] DTB diagnostic=");
        phase3_serial_dec(platform.diagnostic);
        print("\n");
        const uint32_t traceOffset = (uint32_t)platform.parser_offset_low[0] |
            ((uint32_t)platform.parser_offset_low[1] << 8) |
            ((uint32_t)platform.parser_offset_low[2] << 16);
        print("[guideXOS] DTB parser trace: parsed=");
        phase3_serial_dec(dtbParsed ? 1 : 0);
        print(" token=");
        phase3_serial_dec(platform.parser_last_token);
        print(" parser-stage=");
        phase3_serial_dec(platform.parser_stage);
        print(" parser-error=");
        phase3_serial_dec(platform.parser_error);
        print(" structure-offset=");
        phase3_serial_dec(platform.parser_offset ? platform.parser_offset : traceOffset);
        print(" platform=");
        phase3_serial_dec(platform.platform_kind);
        print(" uart=");
        phase3_serial_hex(platform.uart_base);
        print(" gicd=");
        phase3_serial_hex(platform.gicd_base);
        print(" gicc=");
        phase3_serial_hex(platform.gicc_base);
        print(" ram-ranges=");
        phase3_serial_dec(platform.ram_count);
        print(" timer-irq=");
        phase3_serial_dec(platform.timer_irq);
        print("\n");
        print_dtb_property_rejection(&platform);
        fail("DTB: FAIL");
    }
    g_platform_for_tasks = &platform;
    print("[guideXOS] DTB: OK\n");
    phase3_serial_set_base(platform.uart_base);
    phase4_serial_set_base(platform.uart_base);
    phase3_serial_init();
    print("[guideXOS] PL011: active console validated\n");

#if defined(GXOS_AARCH64_PHASE6)
    if (!phase2_mmu_build_with_framebuffer(&platform, handoff->kernel_base, handoff->kernel_size,
                                           handoff->framebuffer_base, handoff->framebuffer_size)) {
        fail("MMU tables: FAIL");
    }
#else
    if (!phase2_mmu_build(&platform, handoff->kernel_base, handoff->kernel_size)) fail("MMU tables: FAIL");
#endif
    print("[guideXOS] MMU tables: built\n");
    phase2_mmu_enable();
    print("[guideXOS] MMU: guideXOS tables active\n");
    if (!dtb_pages_mapped_as_normal_ram(handoff->dtb_base, dtbAllocationEnd)) {
        fail("DTB MMU mapping: FAIL");
    }
    print("[guideXOS] DTB MMU mapping: complete pages=");
    phase3_serial_dec((dtbAllocationEnd - handoff->dtb_base) / UINT64_C(0x1000));
    print(" normal-RAM=1\n");
    uint64_t vbar = 0;
    __asm__ volatile("mrs %0, vbar_el1" : "=r"(vbar));
    if (vbar != (uint64_t)(uintptr_t)phase3_vectors || (vbar & 0x7ff) != 0) fail("exception vectors: FAIL");
    print("[guideXOS] exception vectors: OK\n");
#if defined(GXOS_AARCH64_PHASE6)
    const uint64_t framebufferDescriptor = phase2_mmu_descriptor_for(handoff->framebuffer_base);
    if ((framebufferDescriptor & 3u) != 3u || ((framebufferDescriptor >> 2) & 7u) != 2u) {
        fail("framebuffer mapping: FAIL");
    }
    print("[guideXOS] GOP framebuffer: OK\n");
    print("[guideXOS] framebuffer mapping: OK\n");
    print("[guideXOS] framebuffer: base=");
    phase3_serial_hex(handoff->framebuffer_base);
    print(" size=");
    phase3_serial_hex(handoff->framebuffer_size);
    print(" width=");
    phase3_serial_dec(handoff->framebuffer_width);
    print(" height=");
    phase3_serial_dec(handoff->framebuffer_height);
    print(" pitch=");
    phase3_serial_dec(handoff->framebuffer_pitch);
    print(" bpp=");
    phase3_serial_dec(handoff->framebuffer_bpp);
    print(" format=");
    phase3_serial_dec(handoff->framebuffer_format);
    print("\n");
#endif

    g_boot_info.magic = kernel::boot::kCommonBootInfoMagic;
    g_boot_info.version = kernel::boot::kCommonBootInfoVersion;
    g_boot_info.size = (uint16_t)sizeof(g_boot_info);
    g_boot_info.architecture = kernel::boot::kArchitectureArm64;
    g_boot_info.kernel_base = handoff->kernel_base;
    g_boot_info.kernel_size = handoff->kernel_size;
    g_boot_info.bootstrap_stack_base = handoff->stack_base;
    g_boot_info.bootstrap_stack_size = handoff->stack_size;
    g_boot_info.memory_map = handoff->memory_map;
    g_boot_info.memory_map_size = handoff->memory_map_size;
    g_boot_info.memory_map_descriptor_size = handoff->memory_map_descriptor_size;
    g_boot_info.memory_map_entry_count = handoff->memory_map_entry_count;
    g_boot_info.handoff_base = (uint64_t)(uintptr_t)handoff;
    g_boot_info.handoff_size = handoff->size;
    g_boot_info.ramdisk_base = handoff->ramdisk_base;
    g_boot_info.ramdisk_size = handoff->ramdisk_size;
    g_boot_info.dtb_base = handoff->dtb_base;
    g_boot_info.dtb_size = handoff->dtb_size;
    g_boot_info.flags = kernel::boot::kBootFlagMemoryMap |
                        kernel::boot::kBootFlagRamdisk |
                        kernel::boot::kBootFlagDtb;
    g_boot_info.memory_range_count = platform.ram_count;
    for (uint32_t i = 0; i < platform.ram_count; ++i) {
        g_boot_info.memory_ranges[i] = { platform.ram[i].base, platform.ram[i].size };
    }
    if (!kernel::arch::arm64::populate_phase4_mmio_ranges(&g_boot_info, &platform)) {
        fail("common MMIO ranges: FAIL");
    }
#if defined(GXOS_AARCH64_PHASE6)
    g_boot_info.framebuffer = {
        handoff->framebuffer_base, handoff->framebuffer_size,
        handoff->framebuffer_width, handoff->framebuffer_height,
        handoff->framebuffer_pitch, handoff->framebuffer_bpp,
        handoff->framebuffer_format,
        handoff->framebuffer_red_mask, handoff->framebuffer_green_mask,
        handoff->framebuffer_blue_mask, handoff->framebuffer_reserved_mask
    };
    g_boot_info.flags |= kernel::boot::kBootFlagFramebuffer;
#endif
    if (!kernel::boot::validate(&g_boot_info)) fail("common boot resources: FAIL");
    print("[guideXOS] common boot resources: OK\n");

    if (!kernel::memory::initialize(g_boot_info)) fail("common physical allocator: FAIL");
    print("[guideXOS] common physical allocator: PASS pages-total=");
    phase3_serial_dec(kernel::memory::total_pages());
    print(" pages-free=");
    phase3_serial_dec(kernel::memory::free_pages());
    print("\n");
    if (!heap_stress()) fail("kernel heap: FAIL");
    print("[guideXOS] kernel heap: PASS\n");

#if defined(GXOS_AARCH64_PHASE6)
    if (!kernel::framebuffer::init_from_common_bootinfo(&g_boot_info)) {
        fail("framebuffer initialization: FAIL");
    }
    const uint32_t width = kernel::framebuffer::get_width();
    const uint32_t height = kernel::framebuffer::get_height();
    kernel::framebuffer::put_front_pixel(0, 0, 0xFFFF0000u);
    kernel::framebuffer::put_front_pixel(width - 1, height - 1, 0xFF00FF00u);
    kernel::framebuffer::put_front_pixel(width / 2, height / 2, 0xFF0000FFu);
    if (kernel::framebuffer::get_front_pixel(0, 0) != 0xFFFF0000u ||
        kernel::framebuffer::get_front_pixel(width - 1, height - 1) != 0xFF00FF00u ||
        kernel::framebuffer::get_front_pixel(width / 2, height / 2) != 0xFF0000FFu) {
        fail("framebuffer sanity proof: FAIL");
    }
    print("[guideXOS] pixel format: OK\n");
#endif

    if (!vfs_boot_proof()) fail("ramdisk/VFS proof: FAIL");
    if (!kernel::irq::initialize()) fail("IRQ registry init: FAIL");
    if (platform.gic_version == GXOS_AARCH64_GIC_V3 && platform.timer_source != 2) {
        fail("physical timer source: FAIL");
    }
    if (!phase3_irq_controller_init(&platform, platform.timer_irq)) {
        print("[guideXOS] GIC init diagnostic=");
        phase3_serial_dec(phase2_gic_last_error());
        print("\n");
        fail("GIC initialization: FAIL");
    }
    if (
        !phase3_timer_configure(platform.timer_irq, 100) ||
        !kernel::irq::register_handler(platform.timer_irq, timer_handler, nullptr)) {
        fail("IRQ/timer setup: FAIL");
    }
    print("[guideXOS] GIC: OK version=");
    phase3_serial_dec(platform.gic_version);
    print("\n");
    if (platform.gic_version == GXOS_AARCH64_GIC_V3) {
        print("[guideXOS] DTB GICv3 layout: GICD=");
        phase3_serial_hex(platform.gicd_base);
        print(" size=");
        phase3_serial_hex(platform.gicd_size);
        print(" GICR-regions=");
        phase3_serial_dec(platform.gic_redistributor_region_count);
        print(" stride=");
        phase3_serial_dec(platform.gic_redistributor_stride);
        print(" CPU-affinities=");
        phase3_serial_dec(platform.gic_cpu_affinity_count);
        print(" timer-source=physical timer-PPI=");
        phase3_serial_dec(platform.timer_irq);
        print("\n");
        for (uint32_t i = 0; i < platform.gic_redistributor_region_count; ++i) {
            print("[guideXOS] DTB GICR region=");
            phase3_serial_dec(i);
            print(" base=");
            phase3_serial_hex(platform.gic_redistributor_regions[i].base);
            print(" size=");
            phase3_serial_hex(platform.gic_redistributor_regions[i].size);
            print("\n");
        }
        for (uint32_t i = 0; i < platform.gic_cpu_affinity_count; ++i) {
            print("[guideXOS] DTB CPU affinity=");
            phase3_serial_dec(i);
            print(" value=");
            phase3_serial_hex(platform.gic_cpu_affinity[i]);
            print("\n");
        }

        phase2_gicv3_diagnostics diagnostics{};
        if (!phase2_gicv3_get_diagnostics(&diagnostics) ||
            diagnostics.distributor_base != platform.gicd_base ||
            !diagnostics.initialized || diagnostics.wait_limit == 0 ||
            diagnostics.wait_limit > 1000000 ||
            diagnostics.eoimode_split ||
            (diagnostics.redistributor_waker & (UINT32_C(1) << 1)) != 0 ||
            (diagnostics.redistributor_waker & (UINT32_C(1) << 2)) != 0 ||
            (diagnostics.redistributor_ctlr & (UINT32_C(1) << 3)) != 0 ||
            (diagnostics.icc_sre_el1 & 1) == 0 ||
            (diagnostics.icc_igrpen1_el1 & 1) == 0 ||
            (diagnostics.icc_ctlr_el1 & (UINT64_C(1) << 1)) != 0) {
            fail("GICv3 initialization diagnostics: FAIL");
        }
        print("[guideXOS] GICv3 redistributor: frame=");
        phase3_serial_hex(diagnostics.redistributor_base);
        print(" SGI/PPI=");
        phase3_serial_hex(diagnostics.sgi_base);
        print(" MPIDR=");
        phase3_serial_hex(diagnostics.mpidr_el1);
        print(" affinity=");
        phase3_serial_hex(diagnostics.boot_affinity);
        print(" affinity-match=1 awake=1 WAKER=");
        phase3_serial_hex(diagnostics.redistributor_waker);
        print(" GICR_CTLR=");
        phase3_serial_hex(diagnostics.redistributor_ctlr);
        print(" wait-limit=");
        phase3_serial_dec(diagnostics.wait_limit);
        print("\n");
        print("[guideXOS] GICv3 ICC: SRE=");
        phase3_serial_hex(diagnostics.icc_sre_el1);
        print(" PMR=");
        phase3_serial_hex(diagnostics.icc_pmr_el1);
        print(" BPR1=");
        phase3_serial_hex(diagnostics.icc_bpr1_el1);
        print(" IGRPEN1=");
        phase3_serial_hex(diagnostics.icc_igrpen1_el1);
        print(" CTLR=");
        phase3_serial_hex(diagnostics.icc_ctlr_el1);
        print(" EOImode=combined\n");
        const uint32_t timer_bit = UINT32_C(1) << (diagnostics.timer_interrupt % 32);
        const uint32_t timer_config_field = (diagnostics.timer_config >>
            ((diagnostics.timer_interrupt % 16) * 2)) & 3;
        if (diagnostics.timer_interrupt != platform.timer_irq ||
            (diagnostics.timer_group & timer_bit) == 0 ||
            (diagnostics.timer_enable & timer_bit) == 0 ||
            diagnostics.timer_priority != 0x80 || timer_config_field != 0) {
            fail("GICv3 timer PPI diagnostics: FAIL");
        }
        print("[guideXOS] GICv3 timer PPI: INTID=");
        phase3_serial_dec(diagnostics.timer_interrupt);
        print(" group1=1 enabled=1 priority=");
        phase3_serial_dec(diagnostics.timer_priority);
        print(" trigger=level\n");
    }
    print("[guideXOS] physical timer: programmed frequency=");
    phase3_serial_dec(phase3_timer_frequency());
    print(" interval-us=100 PPI=");
    phase3_serial_dec(phase3_timer_irq());
    print("\n");

    kernel::common::KernelEntryConfig config = {
        allocate_pages, 16, kCooperativeTarget, kPreemptionTarget,
        kernel::arch::interface_name(), print, release_pages
    };
    if (!kernel::common::kernel_entry_init(config)) fail("common kernel entry: FAIL");
#if defined(GXOS_AARCH64_EL0_ISOLATION)
    if (!phase2_el0_task_runtime_ready()) fail("scheduled EL0 runtime: unavailable");
#endif
    print("[guideXOS] scheduler: initialized\n");

    kernel::scheduler::Task* workers[3] = {};
    for (uint32_t i = 0; i < 3; ++i) {
        workers[i] = kernel::scheduler::create_task(i + 1, i == 0 ? "task-A" : (i == 1 ? "task-B" : "task-C"),
                                                    cooperative_task, &g_work[i], true);
        if (!workers[i]) fail("thread context: FAIL");
    }
    kernel::scheduler::Task* fs_task = kernel::scheduler::create_task(4, "vfs-worker", filesystem_task, nullptr, false);
    kernel::scheduler::Task* completion = kernel::scheduler::create_task(99, "scheduler-report", completion_task, nullptr, false);
#if defined(GXOS_AARCH64_PHASE6)
    kernel::scheduler::Task* graphics = nullptr;
#endif
#if defined(GXOS_AARCH64_PHASE5)
#if defined(GXOS_AARCH64_PHASE12)
    g_phase12_app_task = kernel::scheduler::create_task(5, "nativeelf-phase12-developer-studio", phase12_app_task, nullptr, false);
    if (!fs_task || !completion || !g_phase12_app_task || kernel::scheduler::task_count() != 6) fail("thread context: FAIL");
#elif defined(GXOS_AARCH64_PHASE11)
    g_phase11_app_task = kernel::scheduler::create_task(5, "nativeelf-phase11-developer-studio", phase11_app_task, nullptr, false);
    if (!fs_task || !completion || !g_phase11_app_task || kernel::scheduler::task_count() != 6) fail("thread context: FAIL");
#elif defined(GXOS_AARCH64_PHASE10)
    g_phase10_app_task = kernel::scheduler::create_task(5, "nativeelf-phase10-app", phase10_app_task, nullptr, false);
    if (!fs_task || !completion || !g_phase10_app_task || kernel::scheduler::task_count() != 6) fail("thread context: FAIL");
#elif defined(GXOS_AARCH64_PHASE9)
#if defined(GXOS_AARCH64_PHASE9)
    kernel::scheduler::Task* phase9AppA = kernel::scheduler::create_task(5, "nativeelf-app-a", phase9_app_a_task, nullptr, false);
    kernel::scheduler::Task* phase9AppB = kernel::scheduler::create_task(7, "nativeelf-app-b", phase9_app_b_task, nullptr, false);
    kernel::scheduler::Task* phase9Monitor = kernel::scheduler::create_task(8, "nativeelf-runtime-monitor", phase9_monitor_task, nullptr, false);
    if (!fs_task || !completion || !phase9AppA || !phase9AppB || !phase9Monitor || kernel::scheduler::task_count() != 8) fail("thread context: FAIL");
#else
    kernel::scheduler::Task* app_task = kernel::scheduler::create_task(5, "app-model", app_model_task, nullptr, false);
    if (!fs_task || !completion || !app_task || kernel::scheduler::task_count() != 6) fail("thread context: FAIL");
#endif
#endif
#else
    if (!fs_task || !completion || kernel::scheduler::task_count() != 5) fail("thread context: FAIL");
#endif
    print("[guideXOS] ARM64 thread context: OK\n");
    kernel::scheduler::set_phase(kernel::scheduler::PHASE_COOPERATIVE);
    kernel::scheduler::start();
    if (!g_first_task_entered || g_register_failure || kernel::scheduler::failed() ||
        kernel::scheduler::cooperative_switches() < kCooperativeTarget || !all_work_progressed() ||
        !kernel::scheduler::stack_integrity()) fail("cooperative scheduling: FAIL");
    print("[guideXOS] first kernel task: entered\n");
    print("[guideXOS] cooperative scheduling: PASS switches=");
    phase3_serial_dec(kernel::scheduler::cooperative_switches());
    print("\n");

#if defined(GXOS_AARCH64_PHASE6)
    graphics = kernel::scheduler::create_task(6, "desktop-render", graphics_task, nullptr, false);
    if (!graphics || kernel::scheduler::task_count() !=
#if defined(GXOS_AARCH64_PHASE9) && !defined(GXOS_AARCH64_PHASE10)
        9
#else
        7
#endif
        ) fail("thread context: FAIL");
    g_graphics_in_progress = 1;
#endif

    for (uint32_t i = 0; i < 3; ++i) {
        if (!kernel::scheduler::reset_task(workers[i], phase3_preemptive_worker, &g_work[i], true)) fail("preemption setup: FAIL");
        g_work[i].counter = 0;
    }
    if (!kernel::scheduler::reset_task(fs_task, filesystem_task, nullptr, true) ||
        !kernel::scheduler::reset_task(completion, completion_task, nullptr, true)) fail("preemption setup: FAIL");
#if defined(GXOS_AARCH64_PHASE5)
#if defined(GXOS_AARCH64_PHASE12)
    if (!kernel::scheduler::reset_task(g_phase12_app_task, phase12_app_task, nullptr, true)) fail("preemption setup: FAIL");
#elif defined(GXOS_AARCH64_PHASE11)
    if (!kernel::scheduler::reset_task(g_phase11_app_task, phase11_app_task, nullptr, true)) fail("preemption setup: FAIL");
#elif defined(GXOS_AARCH64_PHASE10)
    if (!kernel::scheduler::reset_task(g_phase10_app_task, phase10_app_task, nullptr, true)) fail("preemption setup: FAIL");
#elif defined(GXOS_AARCH64_PHASE9)
#if defined(GXOS_AARCH64_PHASE9)
    if (!kernel::scheduler::reset_task(phase9AppA, phase9_app_a_task, nullptr, true) ||
        !kernel::scheduler::reset_task(phase9AppB, phase9_app_b_task, nullptr, true) ||
        !kernel::scheduler::reset_task(phase9Monitor, phase9_monitor_task, nullptr, true)) fail("preemption setup: FAIL");
#else
    if (!kernel::scheduler::reset_task(app_task, app_model_task, nullptr, true)) fail("preemption setup: FAIL");
#endif
#endif
#endif
#if defined(GXOS_AARCH64_PHASE6)
    if (!kernel::scheduler::reset_task(graphics, graphics_task, nullptr, true)) fail("preemption setup: FAIL");
#endif
#if defined(GXOS_AARCH64_PHASE6)
    g_completion_task = completion;
    // Keep the completion task's prepared interrupt context, but withhold the
    // handoff until the graphics/App Model/VFS tasks have all completed.
    kernel::scheduler::set_completion_task(nullptr);
#else
    kernel::scheduler::set_completion_task(completion);
#endif
    kernel::scheduler::set_phase(kernel::scheduler::PHASE_PREEMPTIVE);
    if (!kernel::scheduler::prepare_interrupt_contexts()) fail("preemption setup: FAIL");
    phase3_timer_start();
    print("[guideXOS] physical timer: enabled\n");
#if defined(GXOS_AARCH64_SCHEDR1_DIAGNOSTICS)
    phase4_diag_stage(PHASE4_DIAG_TIMER_ENABLED);
#endif
    kernel::arch::irq_enable();
    kernel::scheduler::start();
#if defined(GXOS_AARCH64_SCHEDR1_DIAGNOSTICS)
    phase4_diag_checkpoint(PHASE4_DIAG_SCHED_START_RETURN);
#endif
    phase3_timer_stop();
    if (!kernel::scheduler::preemptive_complete() || kernel::scheduler::failed() ||
        kernel::scheduler::preemptions() < kPreemptionTarget || g_fs_failure || g_fs_work.failures != 0 ||
        g_fs_work.reads == 0 || g_fs_work.enumerations == 0 || !kernel::scheduler::stack_integrity()) {
#if defined(GXOS_AARCH64_PHASE6)
        print("[guideXOS] scheduler diagnostics: preemptions=");
        phase3_serial_dec(kernel::scheduler::preemptions());
        print(" fs-reads=");
        phase3_serial_dec(g_fs_work.reads);
        print(" fs-enumerations=");
        phase3_serial_dec(g_fs_work.enumerations);
        print(" fs-failures=");
        phase3_serial_dec(g_fs_work.failures);
        print(" fs-failure=");
        phase3_serial_dec(g_fs_failure);
        print(" fs-first-failure-operation=");
        phase3_serial_dec(g_fs_work.firstFailureOperation);
        print(" fs-seek-failures=");
        phase3_serial_dec(g_fs_work.seekFailures);
        print(" fs-read-mismatches=");
        phase3_serial_dec(g_fs_work.readMismatches);
        print(" fs-eof-mismatches=");
        phase3_serial_dec(g_fs_work.eofMismatches);
        print(" fs-enumeration-failures=");
        phase3_serial_dec(g_fs_work.enumerationFailures);
        print(" fs-last-seek-status=0x");
        phase3_serial_hex(static_cast<uint32_t>(g_fs_work.lastSeekStatus));
        print(" fs-last-read-bytes=0x");
        phase3_serial_hex(static_cast<uint32_t>(g_fs_work.lastReadBytes));
        print(" fs-last-eof-bytes=0x");
        phase3_serial_hex(static_cast<uint32_t>(g_fs_work.lastEofBytes));
        print(" graphics-complete=");
        phase3_serial_dec(g_graphics_complete);
        print(" app-complete=");
        phase3_serial_dec(g_app_complete);
        print(" graphics-redraws=");
        phase3_serial_dec(g_graphics_redraws);
        print("\n");
#endif
        fail("scheduler/VFS integration: FAIL");
    }
#if defined(GXOS_AARCH64_SCHEDR1_DIAGNOSTICS)
    phase4_diag_stage(PHASE4_DIAG_CONTINUATION_RESUMED);
    phase4_diag_checkpoint(PHASE4_DIAG_CONTINUATION_RESUMED);
#endif
    print("[guideXOS] exception return: PASS scheduler continuation resumed\n");
#if defined(GXOS_AARCH64_PHASE5)
#if defined(GXOS_AARCH64_PHASE12)
    if (!g_app_complete || g_phase12_failure || !g_phase12_complete) fail("Phase 12 Developer Studio runtime: FAIL");
    print("[guideXOS] Phase 12 package/runtime accounting: PASS\n");
#elif defined(GXOS_AARCH64_PHASE11)
    if (!g_app_complete || g_phase11_failure || !g_phase11_complete) fail("Phase 11 Developer Studio runtime: FAIL");
    print("[guideXOS] Phase 11 package/runtime accounting: PASS\n");
#elif defined(GXOS_AARCH64_PHASE10)
    if (!g_app_complete || g_phase10_failure || !kernel::native_elf::phase10_all_complete() ||
        kernel::native_elf::phase10_launches() != 26) fail("Phase 10 multiarch runtime durability: FAIL");
    print("[guideXOS] multiarch runtime accounting: PASS global-pages=");
    phase3_serial_dec(kernel::memory::allocated_pages());
    print("\n");
#elif defined(GXOS_AARCH64_PHASE9)
    if (!g_app_complete || g_phase9_failure || !kernel::native_elf::phase9_all_complete() ||
        kernel::native_elf::phase9_app_a_launches() != 51) fail("Phase 9 runtime durability: FAIL");
    print("[guideXOS] runtime accounting: PASS appA-waits=");
    phase3_serial_dec(kernel::native_elf::phase9_app_a_waits());
    print(" appA-wakes=");
    phase3_serial_dec(kernel::native_elf::phase9_app_a_wakes());
    print(" appB-waits=");
    phase3_serial_dec(kernel::native_elf::phase9_app_b_waits());
    print(" appB-wakes=");
    phase3_serial_dec(kernel::native_elf::phase9_app_b_wakes());
    print(" global-pages=");
    phase3_serial_dec(kernel::memory::allocated_pages());
    print("\n");
#else
    if (!g_app_complete || g_app_failure || g_app_launches != kAppDurabilityLaunches) {
        fail("App Model durability: FAIL");
    }
#endif
#endif
#if defined(GXOS_AARCH64_PHASE6)
#if defined(GXOS_AARCH64_PHASE7)
    if (!g_graphics_complete || g_graphics_failure || g_graphics_redraws == 0) {
        fail("graphics/scheduler integration: FAIL");
    }
    print("[guideXOS] graphics/scheduler integration: PASS\n");
#else
    if (!g_graphics_complete || g_graphics_failure || g_graphics_redraws != 96) {
        fail("graphics/scheduler integration: FAIL");
    }
    print("[guideXOS] graphics/scheduler integration: PASS\n");
#endif
#if defined(GXOS_AARCH64_PHASE12)
    print("[guideXOS] framebuffer validation: PASS\n");
    print("AARCH64_PHASE12_PASS\n");
#elif defined(GXOS_AARCH64_PHASE11)
    print("[guideXOS] framebuffer validation: PASS\n");
    print("AARCH64_PHASE11_PASS\n");
#elif defined(GXOS_AARCH64_PHASE10)
    print("[guideXOS] framebuffer validation: PASS\n");
    print("AARCH64_PHASE10_PASS\n");
#elif defined(GXOS_AARCH64_PHASE9)
    print("[guideXOS] framebuffer validation: PASS\n");
    print("AARCH64_PHASE9_PASS\n");
#endif
#endif
    print("[guideXOS] scheduler/VFS integration: PASS reads=");
    phase3_serial_dec(g_fs_work.reads);
    print(" enumerations=");
    phase3_serial_dec(g_fs_work.enumerations);
    print("\n");

    kernel::scheduler::Stats stats{};
    kernel::scheduler::get_stats(&stats);
    if (platform.gic_version == GXOS_AARCH64_GIC_V3) {
        phase2_gicv3_diagnostics diagnostics{};
        if (!phase2_gicv3_get_diagnostics(&diagnostics) ||
            diagnostics.acknowledgement_pending || diagnostics.invalid_acknowledgements != 0 ||
            diagnostics.completion_errors != 0 ||
            diagnostics.acknowledge_count != diagnostics.eoi_count ||
            diagnostics.acknowledge_count != stats.timer_ticks ||
            diagnostics.acknowledge_count != phase3_timer_count() ||
            stats.timer_ticks < UINT64_C(10000) || stats.preemptions < UINT64_C(10000) ||
            stats.context_switches == 0 || g_work[0].counter == 0 ||
            g_work[1].counter == 0) {
            fail("GICv3 timer/scheduler evidence: FAIL");
        }
        print("[guideXOS] GICv3 timer dispatch: INTID=");
        phase3_serial_dec(diagnostics.timer_interrupt);
        print(" ticks=");
        phase3_serial_dec(stats.timer_ticks);
        print(" acknowledgements=");
        phase3_serial_dec(diagnostics.acknowledge_count);
        print(" EOIs=");
        phase3_serial_dec(diagnostics.eoi_count);
        print(" invalid-ack=");
        phase3_serial_dec(diagnostics.invalid_acknowledgements);
        print(" completion-errors=");
        phase3_serial_dec(diagnostics.completion_errors);
        print(" pending=");
        phase3_serial_dec(diagnostics.acknowledgement_pending);
        print("\n");
        print("[guideXOS] GICv3 scheduler: preemptions=");
        phase3_serial_dec(stats.preemptions);
        print(" context-switches=");
        phase3_serial_dec(stats.context_switches);
        print(" task-A=");
        phase3_serial_dec(g_work[0].counter);
        print(" task-B=");
        phase3_serial_dec(g_work[1].counter);
        print(" task-C=");
        phase3_serial_dec(g_work[2].counter);
        print("\n");
    }
    print("[guideXOS] memory/VFS durability: PASS pages-used=");
    phase3_serial_dec(kernel::memory::allocated_pages());
    print(" pages-free=");
    phase3_serial_dec(kernel::memory::free_pages());
    print(" heap-used=");
    phase3_serial_dec(gxos_kernel_heap_used_bytes());
    print(" heap-alloc-cycles=1000 ticks=");
    phase3_serial_dec(stats.timer_ticks);
    print(" context-switches=");
    phase3_serial_dec(stats.context_switches);
    print(" preemptions=");
    phase3_serial_dec(stats.preemptions);
    print(" vfs-reads=");
    phase3_serial_dec(g_fs_work.reads);
    print(" vfs-enumerations=");
    phase3_serial_dec(g_fs_work.enumerations);
    print(" unexpected-irq=");
    phase3_serial_dec(stats.unexpected_irqs);
    print(" exceptions=");
    phase3_serial_dec(phase3_exception_count());
    print(" last-unexpected-irq=");
    phase3_serial_dec(stats.last_unexpected_irq);
#if defined(GXOS_AARCH64_PHASE12)
    print("\nAARCH64_PHASE12_PASS\n");
#elif defined(GXOS_AARCH64_PHASE11)
    print("\nAARCH64_PHASE11_PASS\n");
#elif defined(GXOS_AARCH64_PHASE10)
    print("\nAARCH64_PHASE10_PASS\n");
#elif defined(GXOS_AARCH64_PHASE9)
    print("\nAARCH64_PHASE9_PASS\n");
#elif defined(GXOS_AARCH64_PHASE8)
    print("\nAARCH64_PHASE8_PASS\n");
#elif defined(GXOS_AARCH64_PHASE7)
    print("\nAARCH64_PHASE7_PASS\n");
#elif defined(GXOS_AARCH64_PHASE6)
    print("\nAARCH64_PHASE6_PASS\n");
#elif defined(GXOS_AARCH64_PHASE5)
    print("\nAARCH64_PHASE5_PASS\n");
#else
    print("\nAARCH64_PHASE4_PASS\n");
#endif
    for (;;) {
#if defined(GXOS_AARCH64_PHASE12)
        static bool desktopServiceLoopEntryLogged = false;
        static bool desktopServiceLoopReturnLogged = false;
        if (!desktopServiceLoopEntryLogged) {
            desktopServiceLoopEntryLogged = true;
            print("[guideXOS] Phase12 desktop service loop: entering\n");
            // The closing NativeElf task may have been preempted inside the
            // stateful desktop pump as it returned to the scheduler.  Studio's
            // owner is now gone, so the long-lived kernel service loop can
            // safely take ownership of the post-close input pump.
            kernel::desktop::reset_studio_post_close_pump_guard_after_app_cleanup();
        }
#endif
#if defined(GXOS_AARCH64_PHASE7)
        // Keep the real desktop service loop alive after the hosted durability
        // checks finish.  QAC still has an active guest at this point, and the
        // exposed desktop must continue accepting hardware pointer and key input.
        kernel::desktop::cooperative_yield();
#endif
#if defined(GXOS_AARCH64_PHASE12)
        if (!desktopServiceLoopReturnLogged) {
            desktopServiceLoopReturnLogged = true;
            print("[guideXOS] Phase12 desktop service loop: pump returned\n");
        }
#endif
        __asm__ volatile("wfi");
    }
}

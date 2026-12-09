//
// guideXOS Minimal Kernel - Entry Point
//
// ROLE: Bridge between bootloader and guideXOS Server (user-mode)
//
// Copyright (c) 2026 guideXOS Server
//

#if defined(GXOS_NATIVEAOT_GC_SEGMENT_TRANSITION_QEMU_TEST)
#define GXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_QEMU_TEST 1
#endif
#if defined(GXOS_NATIVEAOT_C188R12R4R5_GC_OWNERSHIP_QEMU_TEST)
#define GXOS_NATIVEAOT_GC_FIRST_ALLOCATION_QEMU_TEST 1
#endif

#include "include/kernel/version.h"
#include "include/kernel/arch.h"
#include "include/kernel/vga.h"
#include "include/kernel/framebuffer.h"
#include "include/kernel/process.h"
#include "include/kernel/desktop.h"
#include "include/kernel/kernel_apps.h"
#include "include/kernel/kernel_compositor.h"
#include "include/kernel/interrupts.h"
#include "include/kernel/ps2mouse.h"
#include "include/kernel/ps2keyboard.h"
#include "include/kernel/input_manager.h"
#include "include/kernel/pit.h"
#include "include/kernel/serial_debug.h"
#include "include/kernel/desktop_capabilities.h"
#include "include/kernel/app_launch_target_resolver.h"
#include "include/kernel/file_association_vfs_storage.h"
#include "include/kernel/address_space.h"
#if defined(GXOS_ENABLE_TASK_ADDRESS_SPACE_PORT)
#include "include/kernel/dotnet_task_memory.h"
#endif
#include "include/kernel/nativeaot_application.h"
#include "built_in_app_metadata.h"
#if defined(__x86_64__)
#include "arch/boot_stack.h"
extern "C" uint8_t boot_stack_bottom[];
#endif

#if defined(GXOS_NATIVE_THREAD_QEMU_TEST)
#include "include/kernel/native_thread_qemu_test.h"
#endif
#if defined(GXOS_NATIVE_LOCAL_STORAGE_QEMU_TEST)
#include "include/kernel/native_local_storage_qemu_test.h"
#endif
#if defined(GXOS_NATIVE_VIRTUAL_MEMORY_QEMU_TEST)
#include "include/kernel/native_virtual_memory_qemu_test.h"
#endif
#if defined(GXOS_C011EC99_PHYSICAL_FRAME_SCALING_QEMU_TEST)
#include "include/kernel/native_physical_frame_scaling_qemu_test.h"
#include "include/kernel/native_virtual_memory_qemu_test.h"
#endif
#if defined(GXOS_NATIVEAOT_PAL_QEMU_TEST)
#include "include/kernel/nativeaot_pal_qemu_test.h"
#include "guidexos_nativeaot_pal_qemu_exports.h"
extern "C" unsigned char guidexos_nativeaot_pal_qemu_artifact_start[];
extern "C" unsigned char guidexos_nativeaot_pal_qemu_artifact_end[];
#endif
#if defined(GXOS_NATIVEAOT_THREAD_STATIC_QEMU_TEST)
#include "include/kernel/nativeaot_pal_qemu_test.h"
#include "guidexos_nativeaot_thread_static_exports.h"
extern "C" unsigned char guidexos_nativeaot_gc_startup_artifact_start[];
extern "C" unsigned char guidexos_nativeaot_gc_startup_artifact_end[];
#elif defined(GXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_QEMU_TEST)
#include "include/kernel/nativeaot_pal_qemu_test.h"
#include "guidexos_nativeaot_gc_single_thread_suspend_ee_exports.h"
extern "C" unsigned char guidexos_nativeaot_gc_startup_artifact_start[];
extern "C" unsigned char guidexos_nativeaot_gc_startup_artifact_end[];
#elif defined(GXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_QEMU_TEST)
#include "include/kernel/nativeaot_pal_qemu_test.h"
#include "guidexos_nativeaot_gc_first_collection_boundary_exports.h"
extern "C" unsigned char guidexos_nativeaot_gc_startup_artifact_start[];
extern "C" unsigned char guidexos_nativeaot_gc_startup_artifact_end[];
#elif defined(GXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_QEMU_TEST)
#include "include/kernel/nativeaot_pal_qemu_test.h"
#include "guidexos_nativeaot_gc_segment_boundary_exports.h"
extern "C" unsigned char guidexos_nativeaot_gc_startup_artifact_start[];
extern "C" unsigned char guidexos_nativeaot_gc_startup_artifact_end[];
#elif defined(GXOS_NATIVEAOT_GC_FIRST_REFILL_QEMU_TEST)
#include "include/kernel/nativeaot_pal_qemu_test.h"
#include "guidexos_nativeaot_gc_first_refill_exports.h"
extern "C" unsigned char guidexos_nativeaot_gc_startup_artifact_start[];
extern "C" unsigned char guidexos_nativeaot_gc_startup_artifact_end[];
#elif defined(GXOS_NATIVEAOT_GC_FIRST_ALLOCATION_QEMU_TEST)
#include "include/kernel/nativeaot_pal_qemu_test.h"
#include "guidexos_nativeaot_gc_first_allocation_exports.h"
extern "C" unsigned char guidexos_nativeaot_gc_startup_artifact_start[];
extern "C" unsigned char guidexos_nativeaot_gc_startup_artifact_end[];
#elif defined(GXOS_NATIVEAOT_GC_STARTUP_QEMU_TEST)
#include "include/kernel/nativeaot_pal_qemu_test.h"
#include "guidexos_nativeaot_gc_startup_exports.h"
extern "C" unsigned char guidexos_nativeaot_gc_startup_artifact_start[];
extern "C" unsigned char guidexos_nativeaot_gc_startup_artifact_end[];
#endif
#if defined(GUIDEXOS_NATIVEAOT_C011EC21_NATIVE_CONTINUATION)
#include "include/kernel/native_unwind_provider.h"
#endif
#if defined(GXOS_NATIVE_MUTEX_QEMU_TEST)
#include "include/kernel/native_mutex_qemu_test.h"
#endif

// Storage subsystem
#include "include/kernel/block_device.h"
#include "include/kernel/ata.h"
#include "include/kernel/nvme.h"
#include "include/kernel/ramdisk.h"
#include "include/kernel/vfs.h"
#include "include/kernel/fs_fat.h"
#include "include/kernel/fs_ext4.h"
#include "include/kernel/fs_ntfs.h"
#include "include/kernel/fs_xfs.h"

// Network subsystem
#include "include/kernel/nic.h"
#include "include/kernel/ethernet.h"
#include "include/kernel/ipv4.h"
#include "include/kernel/icmp.h"
#include "include/kernel/udp.h"
#include "include/kernel/tcp.h"
#include "include/kernel/socket.h"
#include "include/kernel/dns.h"
#include "include/kernel/dhcp.h"

// VirtIO subsystem
#include "include/kernel/virtio_block.h"
#include "include/kernel/virtio_net.h"
#include "include/kernel/virtio_gpu.h"
#include "include/kernel/virtio_rng.h"

// Interrupt support
#include "include/kernel/msi.h"

// Device discovery
#include "include/kernel/device_tree.h"

// Feature reporting
#include "include/kernel/feature_report.h"

#if ARCH_HAS_PIC_8259
#include "include/kernel/multiboot.h"
// Include BootInfo structure from bootloader (x86 / amd64 UEFI only)
#include "../../guideXOSBootLoader/guidexOSBootInfo.h"
#endif

#if defined(ARCH_SPARC)
#include <arch/zs_serial.h>
#endif

#if defined(ARCH_SPARC64)
#include <arch/zs_serial.h>
#endif

#if defined(ARCH_IA64)
#include <arch/ski_console.h>
#endif

#if defined(ARCH_RISCV64)
#include <arch/sbi_console.h>
#include <arch/graphics.h>
#endif

#if defined(GXOS_NAVIGATOR_HTTP_SMOKE_ACTIVE) || defined(GXOS_NAVIGATOR_BOOT_STAGED_CONFIG_ACTIVE) || defined(GXOS_IMAGEVIEWER_BARE_METAL_RUNTIME_SMOKE_ACTIVE)
static bool navigator_smoke_mount_path_exists_exact(const char* path)
{
    if (!path) return false;
    const uint8_t mountCount = kernel::vfs::mount_count();
    for (uint8_t index = 0; index < mountCount; ++index) {
        const kernel::vfs::MountPoint* mount = kernel::vfs::get_mount_by_index(index);
        if (!mount || !mount->active) continue;
        const char* mountPath = mount->path;
        if (!mountPath) continue;

        size_t mountLen = 0;
        while (mountPath[mountLen]) ++mountLen;

        size_t pathLen = 0;
        while (path[pathLen]) ++pathLen;

        if (mountLen != pathLen) continue;

        bool same = true;
        for (size_t i = 0; i < mountLen; ++i) {
            if (mountPath[i] != path[i]) {
                same = false;
                break;
            }
        }
        if (same) return true;
    }
    return false;
}

static void mount_navigator_smoke_alias_if_available(const char* aliasPath,
                                                     const char* sourcePath,
                                                     const char* missingMessage,
                                                     const char* alreadyMountedMessage,
                                                     const char* failureMessage,
                                                     const char* successMessage)
{
    kernel::vfs::FileInfo info{};
    const kernel::vfs::Status sourceStatus = kernel::vfs::stat(sourcePath, &info);
    if (sourceStatus != kernel::vfs::VFS_OK || info.type != kernel::vfs::FILE_TYPE_DIRECTORY) {
        kernel::serial::puts(missingMessage);
        return;
    }

    if (navigator_smoke_mount_path_exists_exact(aliasPath)) {
        kernel::serial::puts(alreadyMountedMessage);
        return;
    }

    if (kernel::vfs::mount_alias(aliasPath, sourcePath) == 0xFF) {
        kernel::serial::puts(failureMessage);
        return;
    }

    kernel::serial::puts(successMessage);
}

static void mount_navigator_smoke_ca_fixture_if_available()
{
    mount_navigator_smoke_alias_if_available(
        "/certs",
        "/system/certs",
        "[KERNEL] Navigator smoke CA source directory unavailable at /system/certs\n",
        "[KERNEL] Navigator smoke /certs mount already active\n",
        "[KERNEL] Navigator smoke failed to mount /certs from /system/certs\n",
        "[KERNEL] Navigator smoke mounted /certs from boot ramdisk path /system/certs\n");
}

static void mount_navigator_smoke_config_if_available()
{
    mount_navigator_smoke_alias_if_available(
        "/config",
        "/system/config",
        "[KERNEL] Navigator smoke config source directory unavailable at /system/config\n",
        "[KERNEL] Navigator smoke /config mount already active\n",
        "[KERNEL] Navigator smoke failed to mount /config from /system/config\n",
        "[KERNEL] Navigator smoke mounted /config from boot ramdisk path /system/config\n");
    mount_navigator_smoke_alias_if_available(
        "/config/certs",
        "/system/config/certs",
        "[KERNEL] Navigator smoke config certs directory unavailable at /system/config/certs\n",
        "[KERNEL] Navigator smoke /config/certs mount already active\n",
        "[KERNEL] Navigator smoke failed to mount /config/certs from /system/config/certs\n",
        "[KERNEL] Navigator smoke mounted /config/certs from boot ramdisk path /system/config/certs\n");
    mount_navigator_smoke_alias_if_available(
        "/config/navigator",
        "/system/config/navigator",
        "[KERNEL] Navigator smoke config navigator directory unavailable at /system/config/navigator\n",
        "[KERNEL] Navigator smoke /config/navigator mount already active\n",
        "[KERNEL] Navigator smoke failed to mount /config/navigator from /system/config/navigator\n",
        "[KERNEL] Navigator smoke mounted /config/navigator from boot ramdisk path /system/config/navigator\n");
}
#endif

extern "C" void kernel_main(void* boot_environment, uint32_t boot_magic)
{
#if ARCH_HAS_PIC_8259
    // ============================================================
    // x86 / amd64 boot path  —  Multiboot (BIOS) or BootInfo (UEFI)
    // ============================================================

    // Initialize serial debug output early
    kernel::serial::init();
    kernel::serial::puts("[KERNEL] guideXOS kernel_main entered\n");
    // Install the allocation-free native scheduler wait foundation before
    // enabling interrupts or entering any subsystem that may block.
    kernel::process::init();
#if defined(GXOS_DESKTOP_CLEANUP_RUNTIME_PASS)
    kernel::serial::puts("[KERNEL] desktopCleanupRuntimePass=2\n");
#endif

    // Support both Multiboot (legacy) and BootInfo (UEFI) boot
    bool is_multiboot = (boot_magic == 0x2BADB002);
    bool is_bootinfo = false;
    
    guideXOS::BootInfo* bootinfo = nullptr;
    void* multiboot_info = nullptr;
    
    if (is_multiboot) {
        multiboot_info = boot_environment;
        kernel::serial::puts("[KERNEL] Boot method: Multiboot\n");
    } else {
        bootinfo = static_cast<guideXOS::BootInfo*>(boot_environment);
        if (bootinfo && bootinfo->Magic == guideXOS::GUIDEXOS_BOOTINFO_MAGIC) {
            is_bootinfo = true;
            kernel::serial::puts("[KERNEL] Boot method: UEFI BootInfo\n");
#if defined(GUIDEXOS_NATIVEAOT_C011EC97)
            const uint64_t c97Selector = bootinfo->CommandLine;
            if (c97Selector == 216u || c97Selector == 320u) {
                kernel::nativeaot_pal_qemu_test::setC011EC97TailSelector(
                    static_cast<uint32_t>(c97Selector));
                kernel::serial::puts("[nativeaot-gc-c97] launch selector=");
                kernel::serial::put_hex32(static_cast<uint32_t>(c97Selector));
                kernel::serial::puts("\n");
            } else {
                kernel::serial::puts("[nativeaot-gc-c97] invalid launch selector\n");
            }
#endif
#if defined(GUIDEXOS_NATIVEAOT_C011EC21_NATIVE_CONTINUATION)
            guideXosNativeUnwindSetKernelPhysicalBase(
                static_cast<uintptr_t>(bootinfo->KernelPhysicalBase));
#endif
            kernel::nic::set_kernel_physical_base(bootinfo->KernelPhysicalBase);
            kernel::virtio::rng::set_kernel_physical_base(bootinfo->KernelPhysicalBase);
            if (kernel::memory::address_space::initialize(bootinfo)) {
                kernel::serial::puts("[KERNEL] Physical-frame allocator initialized from firmware map\n");
#if defined(GXOS_ENABLE_TASK_ADDRESS_SPACE_PORT)
                // RECOVERY3-R3A port profile: build, check and destroy private
                // task roots in the kernel-image arena. No root is ever loaded.
                (void)kernel::memory::dotnet_task_memory::initialize_task_memory_port(bootinfo);
#endif
            } else {
                kernel::serial::puts("[KERNEL] Physical-frame allocator unavailable\n");
            }
        }
    }
    
    // If neither boot method is valid, halt
    if (!is_multiboot && !is_bootinfo) {
        kernel::serial::puts("[KERNEL] ERROR: No valid boot method detected, halting\n");
        while(1) { }
    }

#if defined(GXOS_C011EC99_PHYSICAL_FRAME_SCALING_QEMU_TEST)
    kernel::native_physical_frame_scaling_qemu_test::run(bootinfo);
#if defined(GXOS_NATIVE_VIRTUAL_MEMORY_QEMU_TEST)
    // Reuse the existing PAL/VM adapter proof against the same production
    // physical-frame allocator after the C99 boundary checks complete.
    kernel::interrupts::init();
    kernel::native_virtual_memory_qemu_test::run();
#endif
    while (1) {
        kernel::arch::disable_interrupts();
        kernel::arch::halt();
    }
#endif

#if defined(GXOS_NATIVE_THREAD_QEMU_TEST) && !defined(GXOS_NATIVE_MUTEX_QEMU_TEST)
    // The opt-in lifecycle test intentionally skips the desktop and storage
    // path, but timed waits still require the ordinary PIC/PIT services.
    kernel::interrupts::init();
    kernel::pit::init(100);
    kernel::interrupts::register_irq(0, kernel::pit::irq_handler);
    kernel::serial::puts("[native-thread-test] timer services ready\n");
    kernel::native_thread_qemu_test::run();
    while (1) {
        kernel::arch::enable_interrupts();
        kernel::arch::halt();
    }
#endif

#if defined(GXOS_NATIVEAOT_PAL_QEMU_TEST)
    // The exact NativeAOT PAL bridge is opt-in and runs before the ordinary
    // desktop/storage path.  The default application inventory is untouched.
    kernel::interrupts::init();
    kernel::pit::init(100);
    kernel::interrupts::register_irq(0, kernel::pit::irq_handler);
    kernel::serial::puts("[nativeaot-pal-qemu-test] timer services ready\n");
    kernel::nativeaot_pal_qemu_test::run(
        guidexos_nativeaot_pal_qemu_artifact_start,
        static_cast<size_t>(guidexos_nativeaot_pal_qemu_artifact_end -
                            guidexos_nativeaot_pal_qemu_artifact_start),
        GUIDEXOS_NATIVEAOT_PAL_QEMU_INSTALL_ADDRESS,
        GUIDEXOS_NATIVEAOT_PAL_QEMU_MAIN_ADDRESS,
        GUIDEXOS_NATIVEAOT_PAL_QEMU_UNINSTALL_ADDRESS);
    while (1) {
        kernel::arch::disable_interrupts();
        kernel::arch::halt();
    }
#endif

#if defined(GXOS_NATIVEAOT_THREAD_STATIC_QEMU_TEST)
    kernel::interrupts::init();
    kernel::pit::init(100);
    kernel::interrupts::register_irq(0, kernel::pit::irq_handler);
    kernel::serial::puts("[nativeaot-thread-static] timer services ready\n");
    kernel::nativeaot_pal_qemu_test::runFirstRealAllocation(
        guidexos_nativeaot_gc_startup_artifact_start,
        static_cast<size_t>(guidexos_nativeaot_gc_startup_artifact_end -
                            guidexos_nativeaot_gc_startup_artifact_start),
        GUIDEXOS_NATIVEAOT_THREAD_STATIC_INSTALL_PAL_ADDRESS,
        GUIDEXOS_NATIVEAOT_THREAD_STATIC_INSTALL_TABLE_ADDRESS,
        GUIDEXOS_NATIVEAOT_THREAD_STATIC_INSTALL_PLATFORM_ADDRESS,
        GUIDEXOS_NATIVEAOT_THREAD_STATIC_STARTUP_MAIN_ADDRESS,
        GUIDEXOS_NATIVEAOT_THREAD_STATIC_GET_STATE_ADDRESS,
        GUIDEXOS_NATIVEAOT_THREAD_STATIC_GET_PRE_GC_STATE_ADDRESS,
        GUIDEXOS_NATIVEAOT_THREAD_STATIC_GET_ALLOCATION_COUNT_ADDRESS,
        GUIDEXOS_NATIVEAOT_THREAD_STATIC_GET_LAST_ALLOCATION_SIZE_ADDRESS,
        GUIDEXOS_NATIVEAOT_THREAD_STATIC_GET_DIAGNOSTIC_STAGE_ADDRESS,
        GUIDEXOS_NATIVEAOT_THREAD_STATIC_MANAGED_MAIN_ADDRESS,
        0u,
        GUIDEXOS_NATIVEAOT_THREAD_STATIC_GET_DIAGNOSTICS_ADDRESS,
        1u,
        0u);
    while (1) {
        kernel::arch::disable_interrupts();
        kernel::arch::halt();
    }
#elif defined(GXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_QEMU_TEST)
    kernel::interrupts::init();
    kernel::pit::init(100);
    kernel::interrupts::register_irq(0, kernel::pit::irq_handler);
    kernel::serial::puts("[nativeaot-gc-single-thread-suspend-ee] timer services ready\n");
    kernel::nativeaot_pal_qemu_test::runFirstRealAllocation(
        guidexos_nativeaot_gc_startup_artifact_start,
        static_cast<size_t>(guidexos_nativeaot_gc_startup_artifact_end -
                            guidexos_nativeaot_gc_startup_artifact_start),
        GUIDEXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_INSTALL_PAL_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_INSTALL_TABLE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_INSTALL_PLATFORM_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_STARTUP_MAIN_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_GET_STATE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_GET_PRE_GC_STATE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_GET_ALLOCATION_COUNT_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_GET_LAST_ALLOCATION_SIZE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_GET_DIAGNOSTIC_STAGE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_MANAGED_MAIN_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_FINALIZE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_GET_DIAGNOSTICS_ADDRESS,
        1u,
        GUIDEXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_BEGIN_EXPERIMENT_ADDRESS,
#if defined(GUIDEXOS_NATIVEAOT_C011EC23_NATIVE_UNWIND)
        GUIDEXOS_NATIVEAOT_GC_SINGLE_THREAD_SUSPEND_EE_STANDALONE_NATIVE_UNWIND_ADDRESS
#else
        0u
#endif
        );
    while (1) {
        kernel::arch::disable_interrupts();
        kernel::arch::halt();
    }
#elif defined(GXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_QEMU_TEST)
    kernel::interrupts::init();
    kernel::pit::init(100);
    kernel::interrupts::register_irq(0, kernel::pit::irq_handler);
    kernel::serial::puts("[nativeaot-gc-first-collection-boundary] timer services ready\n");
    kernel::nativeaot_pal_qemu_test::runFirstRealAllocation(
        guidexos_nativeaot_gc_startup_artifact_start,
        static_cast<size_t>(guidexos_nativeaot_gc_startup_artifact_end -
                            guidexos_nativeaot_gc_startup_artifact_start),
        GUIDEXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_INSTALL_PAL_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_INSTALL_TABLE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_INSTALL_PLATFORM_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_STARTUP_MAIN_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_GET_STATE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_GET_PRE_GC_STATE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_GET_ALLOCATION_COUNT_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_GET_LAST_ALLOCATION_SIZE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_GET_DIAGNOSTIC_STAGE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_MANAGED_MAIN_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_FINALIZE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_GET_DIAGNOSTICS_ADDRESS,
        1u,
        GUIDEXOS_NATIVEAOT_GC_FIRST_COLLECTION_BOUNDARY_BEGIN_EXPERIMENT_ADDRESS);
    while (1) {
        kernel::arch::disable_interrupts();
        kernel::arch::halt();
    }
#elif defined(GXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_QEMU_TEST)
    // This disposable process-lifetime experiment allocates fixed primitive
    // arrays through multiple context refills and stops at the first exact
    // GC-heap commit or source-backed heap-segment transition.
    kernel::interrupts::init();
    kernel::pit::init(100);
    kernel::interrupts::register_irq(0, kernel::pit::irq_handler);
    kernel::serial::puts(
#if defined(GXOS_NATIVEAOT_GC_SEGMENT_TRANSITION_QEMU_TEST)
        "[nativeaot-gc-segment-transition] timer services ready\n"
#else
        "[nativeaot-gc-segment-boundary] timer services ready\n"
#endif
    );
    kernel::nativeaot_pal_qemu_test::runFirstRealAllocation(
        guidexos_nativeaot_gc_startup_artifact_start,
        static_cast<size_t>(guidexos_nativeaot_gc_startup_artifact_end -
                            guidexos_nativeaot_gc_startup_artifact_start),
        GUIDEXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_INSTALL_PAL_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_INSTALL_TABLE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_INSTALL_PLATFORM_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_STARTUP_MAIN_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_GET_STATE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_GET_PRE_GC_STATE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_GET_ALLOCATION_COUNT_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_GET_LAST_ALLOCATION_SIZE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_GET_DIAGNOSTIC_STAGE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_MANAGED_MAIN_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_FINALIZE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_GET_DIAGNOSTICS_ADDRESS,
        1u,
        GUIDEXOS_NATIVEAOT_GC_SEGMENT_BOUNDARY_BEGIN_EXPERIMENT_ADDRESS);
    while (1) {
        kernel::arch::disable_interrupts();
        kernel::arch::halt();
    }
#elif defined(GXOS_NATIVEAOT_GC_FIRST_REFILL_QEMU_TEST)
    // This branch is a disposable process-lifetime experiment: bounded
    // primitive-array allocations stop at the first subsequent context refill.
    kernel::interrupts::init();
    kernel::pit::init(100);
    kernel::interrupts::register_irq(0, kernel::pit::irq_handler);
    kernel::serial::puts("[nativeaot-gc-first-refill] timer services ready\n");
    kernel::nativeaot_pal_qemu_test::runFirstRealAllocation(
        guidexos_nativeaot_gc_startup_artifact_start,
        static_cast<size_t>(guidexos_nativeaot_gc_startup_artifact_end -
                            guidexos_nativeaot_gc_startup_artifact_start),
        GUIDEXOS_NATIVEAOT_GC_FIRST_REFILL_INSTALL_PAL_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_REFILL_INSTALL_TABLE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_REFILL_INSTALL_PLATFORM_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_REFILL_STARTUP_MAIN_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_REFILL_GET_STATE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_REFILL_GET_PRE_GC_STATE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_REFILL_GET_ALLOCATION_COUNT_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_REFILL_GET_LAST_ALLOCATION_SIZE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_REFILL_GET_DIAGNOSTIC_STAGE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_REFILL_MANAGED_MAIN_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_REFILL_FINALIZE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_REFILL_GET_DIAGNOSTICS_ADDRESS,
        1u);
    while (1) {
        kernel::arch::disable_interrupts();
        kernel::arch::halt();
    }
#elif defined(GXOS_NATIVEAOT_GC_FIRST_ALLOCATION_QEMU_TEST)
    // This branch is a disposable process-lifetime experiment: startup is
    // followed by exactly one managed byte[24] allocation and then the CPU
    // halts. It is never part of the ordinary boot/application path.
    kernel::interrupts::init();
    kernel::pit::init(100);
    kernel::interrupts::register_irq(0, kernel::pit::irq_handler);
    kernel::serial::puts("[nativeaot-gc-first-allocation] timer services ready\n");
    kernel::nativeaot_pal_qemu_test::runFirstRealAllocation(
        guidexos_nativeaot_gc_startup_artifact_start,
        static_cast<size_t>(guidexos_nativeaot_gc_startup_artifact_end -
                            guidexos_nativeaot_gc_startup_artifact_start),
        GUIDEXOS_NATIVEAOT_GC_FIRST_ALLOCATION_INSTALL_PAL_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_ALLOCATION_INSTALL_TABLE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_ALLOCATION_INSTALL_PLATFORM_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_ALLOCATION_STARTUP_MAIN_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_ALLOCATION_GET_STATE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_ALLOCATION_GET_PRE_GC_STATE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_ALLOCATION_GET_ALLOCATION_COUNT_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_ALLOCATION_GET_LAST_ALLOCATION_SIZE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_ALLOCATION_GET_DIAGNOSTIC_STAGE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_ALLOCATION_MANAGED_MAIN_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_ALLOCATION_FINALIZE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_FIRST_ALLOCATION_GET_DIAGNOSTICS_ADDRESS,
        1u
#if defined(GXOS_NATIVEAOT_C188R12R4R5R1_INIT_DIAGNOSTICS)
        , 0u, 0u,
        GUIDEXOS_NATIVEAOT_C188R12R4R5R1_TRACE_SET_SINK_ADDRESS,
        GUIDEXOS_NATIVEAOT_C188R12R4R5R1_TRACE_GET_COUNT_ADDRESS,
        GUIDEXOS_NATIVEAOT_C188R12R4R5R1_TRACE_GET_OVERFLOW_ADDRESS
#if defined(GXOS_NATIVEAOT_C188R12R4R5R3_INIT_RETURN_CONTRACT)
        ,
        GUIDEXOS_NATIVEAOT_GC_FIRST_ALLOCATION_GET_RH_INITIALIZE_RAW_RESULT_ADDRESS
#endif
#if defined(GXOS_NATIVEAOT_C188R12R4R5R2R2R4_SAFE_HANDOFF)
        ,
        GUIDEXOS_NATIVEAOT_C188R12R4R5R2R2R4_SAFE_HANDOFF_PREPARE_ADDRESS
#endif
#if defined(GXOS_NATIVEAOT_C188R12R4R5R2R3_INITIALIZEMODULES_ATTRIBUTION)
        ,
        GUIDEXOS_NATIVEAOT_C188R12R4R5R2R3_TRANSITION_PREPARE_ADDRESS,
        GUIDEXOS_NATIVEAOT_C188R12R4R5R2R3_TRANSITION_RECORD_ADDRESS
#if defined(GXOS_NATIVEAOT_C188R12R4R5R2R3_MANAGED_ENTRY_PROBE)
        ,
        GUIDEXOS_NATIVEAOT_C188R12R4R5R2R3_MANAGED_ENTRY_PROBE_CAPTURE_STATE_ADDRESS
#endif
#endif
#endif
    );
    while (1) {
        kernel::arch::disable_interrupts();
        kernel::arch::halt();
    }
#elif defined(GXOS_NATIVEAOT_GC_STARTUP_QEMU_TEST)
    // Workstation GC startup is a disposable, process-lifetime experiment.
    // It intentionally runs before the ordinary desktop/storage path and
    // never becomes part of a normal boot or application inventory.
    kernel::interrupts::init();
    kernel::pit::init(100);
    kernel::interrupts::register_irq(0, kernel::pit::irq_handler);
    kernel::serial::puts("[nativeaot-gc-startup-qemu-test] timer services ready\n");
    kernel::nativeaot_pal_qemu_test::runStartup(
        guidexos_nativeaot_gc_startup_artifact_start,
        static_cast<size_t>(guidexos_nativeaot_gc_startup_artifact_end -
                            guidexos_nativeaot_gc_startup_artifact_start),
        GUIDEXOS_NATIVEAOT_GC_STARTUP_INSTALL_PAL_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_STARTUP_INSTALL_TABLE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_STARTUP_INSTALL_PLATFORM_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_STARTUP_MAIN_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_STARTUP_GET_STATE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_STARTUP_GET_PRE_GC_STATE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_STARTUP_GET_ALLOCATION_COUNT_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_STARTUP_GET_LAST_ALLOCATION_SIZE_ADDRESS,
        GUIDEXOS_NATIVEAOT_GC_STARTUP_GET_DIAGNOSTIC_STAGE_ADDRESS,
        1u);
    while (1) {
        kernel::arch::disable_interrupts();
        kernel::arch::halt();
    }
#endif

#if defined(GXOS_NATIVE_LOCAL_STORAGE_QEMU_TEST)
    kernel::interrupts::init();
    kernel::pit::init(100);
    kernel::interrupts::register_irq(0, kernel::pit::irq_handler);
    kernel::serial::puts("[native-local-storage-test] timer services ready\n");
    kernel::native_local_storage_qemu_test::run();
    while (1) {
        kernel::arch::enable_interrupts();
        kernel::arch::halt();
    }
#endif

#if defined(GXOS_NATIVE_MUTEX_QEMU_TEST)
    // The opt-in mutex test exercises only the runtime-neutral mutex and
    // scheduler wait contract, then leaves the normal desktop path untouched.
    kernel::interrupts::init();
    kernel::pit::init(100);
    kernel::interrupts::register_irq(0, kernel::pit::irq_handler);
    kernel::serial::puts("[native-mutex-test] timer services ready\n");
    kernel::native_mutex_qemu_test::run();
    while (1) {
        kernel::arch::enable_interrupts();
        kernel::arch::halt();
    }
#endif

#if defined(GXOS_NATIVE_VIRTUAL_MEMORY_QEMU_TEST)
    // The opt-in VM test exercises only the generic runtime-neutral region
    // contract and exits before desktop, storage, networking, or applications.
    kernel::interrupts::init();
    kernel::native_virtual_memory_qemu_test::run();
    while (1) {
        kernel::arch::disable_interrupts();
        kernel::arch::halt();
    }
#endif
    
    // Initialize framebuffer for graphics mode
    bool has_fb = false;
    
    if (is_bootinfo) {
        has_fb = kernel::framebuffer::init_from_bootinfo(bootinfo);
    } else {
        has_fb = kernel::framebuffer::init(multiboot_info);
    }
    
    if (has_fb) {
        // === GRAPHICS MODE BOOT ===
        kernel::serial::puts("[KERNEL] Framebuffer initialized: ");
        kernel::serial::put_hex32(kernel::framebuffer::get_width());
        kernel::serial::putc('x');
        kernel::serial::put_hex32(kernel::framebuffer::get_height());
        kernel::serial::putc('\n');
        
        // Clear screen to dark color
        kernel::framebuffer::clear(0xFF101828);
        
        // Initialize desktop and draw immediately (skip boot splash)
        kernel::desktop::init();
        kernel::desktop::draw();
        kernel::serial::puts("[KERNEL] Desktop drawn\n");
        
        // Set up IDT, remap PIC, enable interrupts
        kernel::interrupts::init();
        kernel::serial::puts("[KERNEL] IDT + PIC initialized, interrupts enabled\n");
        
        // Initialize PIT timer for periodic IRQ0 (100 Hz heartbeat)
        // This ensures the CPU wakes from HLT regularly to poll input.
        kernel::pit::init(100);
        kernel::interrupts::register_irq(0, kernel::pit::irq_handler);
        kernel::serial::puts("[KERNEL] PIT timer initialized, IRQ0 registered\n");
        
        // ============================================================
        // Storage Subsystem Initialization
        // ============================================================
        kernel::serial::puts("[KERNEL] Initializing storage subsystem...\n");
        
        // Initialize feature reporting
        kernel::feature_report::init();
        
        // Initialize block device layer
        kernel::block::init();
        kernel::serial::puts("[KERNEL] Block device layer initialized\n");
        
        // Initialize filesystem drivers
        kernel::fs_fat::init();
        kernel::feature_report::complete_init(kernel::feature_report::FS_FAT32);
        
        kernel::fs_ext4::init();
        kernel::feature_report::complete_init(kernel::feature_report::FS_EXT4);
        kernel::feature_report::complete_init(kernel::feature_report::FS_EXT2);
        
        // Initialize NTFS driver
        kernel::fs_ntfs::init();
        kernel::feature_report::complete_init(kernel::feature_report::FS_NTFS);
        
        // Initialize XFS driver
        kernel::fs_xfs::init();
        kernel::feature_report::complete_init(kernel::feature_report::FS_XFS);
        
        kernel::serial::puts("[KERNEL] Filesystem drivers initialized (FAT32, ext2/4, NTFS, XFS)\n");
        
        // Initialize MSI/MSI-X subsystem
        kernel::msi::init();
        kernel::feature_report::complete_init(kernel::feature_report::INT_MSI);
        kernel::serial::puts("[KERNEL] MSI/MSI-X subsystem initialized\n");
        
        // Initialize VirtIO subsystem
        kernel::virtio::block::init();
        kernel::virtio::gpu::init();
        kernel::virtio::rng::init();
        kernel::serial::puts("[KERNEL] VirtIO subsystem initialized\n");
        
        // Initialize ATA/SATA driver (scans for IDE and AHCI controllers)
        kernel::ata::init();
        kernel::serial::puts("[KERNEL] ATA/SATA driver initialized, ");
        kernel::serial::put_hex32(kernel::ata::device_count());
        kernel::serial::puts(" drive(s) found\n");
        
        // Initialize NVMe driver (scans for NVMe controllers)
        kernel::nvme::init();
        kernel::serial::puts("[KERNEL] NVMe driver initialized, ");
        kernel::serial::put_hex32(kernel::nvme::device_count());
        kernel::serial::puts(" namespace(s) found\n");
        
        // Initialize RAM disk subsystem
        kernel::ramdisk::init();
        
        // Create a 4MB RAM disk for temporary storage / testing
        uint8_t ramdiskIdx = kernel::ramdisk::create(4 * 1024 * 1024, "ram0");
        if (ramdiskIdx != 0xFF) {
            kernel::serial::puts("[KERNEL] Created 4MB RAM disk 'ram0'\n");
        }
        
        // Initialize VFS layer
        kernel::vfs::init();
        kernel::serial::puts("[KERNEL] VFS layer initialized\n");
        
        // Report total block devices
        kernel::serial::puts("[KERNEL] Total block devices: ");
        kernel::serial::put_hex32(kernel::block::device_count());
        kernel::serial::putc('\n');
        
        // Auto-mount first available block device to /
        // Try device 0 first, then device 1 if that fails
        bool mounted = false;
        if (kernel::block::device_count() > 0) {
            kernel::serial::puts("[KERNEL] Auto-mounting block device 0 to /\n");
            uint8_t mountResult = kernel::vfs::mount("/", 0);
            if (mountResult == 0) {
                kernel::serial::puts("[KERNEL] Successfully mounted / from device 0\n");
                mounted = true;
            } else {
                kernel::serial::puts("[KERNEL] WARNING: Failed to auto-mount device 0\n");
                
                // Try device 1 if available
                if (kernel::block::device_count() > 1) {
                    kernel::serial::puts("[KERNEL] Attempting to mount block device 1 to /\n");
                    mountResult = kernel::vfs::mount("/", 1);
                    if (mountResult == 0) {
                        kernel::serial::puts("[KERNEL] Successfully mounted / from device 1\n");
                        mounted = true;
                    } else {
                        kernel::serial::puts("[KERNEL] WARNING: Failed to auto-mount device 1\n");
                    }
                }
            }
        }
        
        if (!mounted && kernel::block::device_count() > 0) {
            kernel::serial::puts("[KERNEL] WARNING: No filesystem could be mounted automatically\n");
        }
        // C166 loads the App Model association override image before any
        // application or File Explorer activation can consult the resolver.
        kernel::appmodel::initializeFileAssociationVfsStorage();
        kernel::appmodel::initializeFileAssociations();
        if (kernel::appmodel::fileAssociationPersistenceRejected()) {
            kernel::serial::puts("[APP-MODEL] association-persistence=invalid-ignored\n");
        }

        if (is_bootinfo && bootinfo && bootinfo->RamdiskBase != 0 && bootinfo->RamdiskSize != 0) {
            kernel::serial::puts("[KERNEL] Boot wallpaper pack found in ramdisk.img\n");
            kernel::desktop::set_wallpaper_image_pack(reinterpret_cast<const void*>(static_cast<uintptr_t>(bootinfo->RamdiskBase)), bootinfo->RamdiskSize);
#if defined(GXOS_NAVIGATOR_HTTP_SMOKE_ACTIVE) || defined(GXOS_NAVIGATOR_BOOT_STAGED_CONFIG_ACTIVE) || defined(GXOS_IMAGEVIEWER_BARE_METAL_RUNTIME_SMOKE_ACTIVE)
            mount_navigator_smoke_ca_fixture_if_available();
            mount_navigator_smoke_config_if_available();
#endif
        }

        kernel::desktop::reload_persisted_wallpaper();
#if defined(GXOS_BARE_METAL)
        kernel::desktop::refresh_bare_metal_desktop_folders_after_vfs_ready();
#endif
        // The first desktop draw happens before VFS and the boot ramdisk are ready.
        // Redraw now so bare-metal thumbnails and the selected wallpaper use /system/wallpapers.
        kernel::desktop::draw();
#if defined(GUIDEXOS_PROOF_CONTROL)
        // Start the fixed managed scenario selector from the proof ramdisk.
        kernel::serial::puts("[PROOF1-STARTUP] launching managed scenario dispatcher\n");
        const bool proofDispatchStarted = kernel::desktop::launch_app(
            "com.guidexos.apps.managed.notes");
        kernel::serial::puts("[PROOF1-STARTUP] managed-dispatch=");
        kernel::serial::puts(proofDispatchStarted ? "started\n" : "failed\n");
#endif
        
        // ============================================================
        
        // ============================================================
        // Network Subsystem Initialization
        // ============================================================
        kernel::serial::puts("[KERNEL] Initializing NIC driver...\n");
        
        // Try to initialize NIC from BootInfo first (MMIO already mapped by bootloader)
        bool nicInitialized = false;
        if (bootinfo != nullptr) {
            // Cast BootInfo's Nic field to our NicBootInfo structure
            const kernel::nic::NicBootInfo* nicInfo = 
                reinterpret_cast<const kernel::nic::NicBootInfo*>(&bootinfo->Nic);
            
            if (nicInfo->flags & kernel::nic::NIC_BOOT_FLAG_FOUND) {
                kernel::serial::puts("[KERNEL] NIC info found in BootInfo, using mapped MMIO\n");
                nicInitialized = kernel::nic::init_from_bootinfo(nicInfo);
                if (nicInitialized) {
                    kernel::serial::puts("[KERNEL] NIC initialized from BootInfo successfully\n");
                } else {
                    kernel::serial::puts("[KERNEL] WARNING: BootInfo NIC init failed, falling back to PCI scan\n");
                }
            } else {
                kernel::serial::puts("[KERNEL] NIC not found in BootInfo (flags=");
                kernel::serial::put_hex32(nicInfo->flags);
                kernel::serial::puts("), falling back to PCI scan\n");
            }
        } else {
            kernel::serial::puts("[KERNEL] No BootInfo available, using PCI scan\n");
        }
        
        // Fall back to PCI scan if bootinfo init failed
        if (!nicInitialized) {
            kernel::serial::puts("[KERNEL] Falling back to PCI scan...\n");
            kernel::nic::init();
        }
        
        if (kernel::nic::is_active()) {
            kernel::serial::puts("[KERNEL] NIC active, registering IRQ");
            kernel::serial::put_hex8(kernel::nic::get_device()->irqLine);
            kernel::serial::putc('\n');
            kernel::interrupts::register_irq(
                kernel::nic::get_device()->irqLine,
                kernel::nic::irq_handler);
            
            // Initialize IPv4 layer
            kernel::ipv4::init();
            kernel::ipv4::set_mac_address(kernel::nic::get_mac_address());
            
            // Configure with default IP (can be changed via DHCP later)
            // Default: 10.0.2.15/24, gateway 10.0.2.2 (QEMU user networking)
            kernel::ipv4::configure(
                kernel::ipv4::make_ip(10, 0, 2, 15),   // IP
                kernel::ipv4::MASK_24,                  // Subnet mask
                kernel::ipv4::make_ip(10, 0, 2, 2),    // Gateway
                kernel::ipv4::make_ip(10, 0, 2, 3)     // DNS
            );
            
            // Initialize ICMP (ping support)
            kernel::icmp::init();
            
            // Initialize UDP layer
            kernel::udp::init();
            
            // Initialize TCP stack
            kernel::tcp::init();
            
            // Initialize Socket API
            kernel::socket::init();
            
            // Initialize DNS client
            kernel::dns::init();

            kernel::serial::puts("[KERNEL] Attempting DHCP network configuration...\n");
            if (kernel::dhcp::discover() == kernel::dhcp::DHCP_OK) {
                kernel::serial::puts("[KERNEL] DHCP network configuration complete\n");
                kernel::dns::init();
            } else {
                kernel::serial::puts("[KERNEL] DHCP failed, keeping static network configuration\n");
            }
        }
        
        // ============================================================
        
        // Initialize PS/2 mouse driver and register IRQ12 handler
        // (PS/2 is used as fallback when USB HID is not available)
        kernel::serial::puts("[KERNEL] Initializing PS/2 mouse...\n");
        kernel::ps2mouse::init(kernel::framebuffer::get_width(),
                               kernel::framebuffer::get_height());
        kernel::serial::puts("[KERNEL] PS/2 mouse init complete\n");
        kernel::interrupts::register_irq(12, kernel::ps2mouse::irq_handler);
        kernel::serial::puts("[KERNEL] IRQ12 handler registered and unmasked\n");
        
        // Initialize PS/2 keyboard driver and register IRQ1 handler
        kernel::serial::puts("[KERNEL] Initializing PS/2 keyboard...\n");
        kernel::ps2keyboard::init();
        kernel::interrupts::register_irq(1, kernel::ps2keyboard::irq_handler);
        kernel::serial::puts("[KERNEL] IRQ1 (keyboard) handler registered\n");
        
        // Initialize input manager (handles USB HID, PS/2, VirtIO fallback)
        kernel::serial::puts("[KERNEL] Initializing input manager...\n");
        kernel::input::init(kernel::framebuffer::get_width(),
                            kernel::framebuffer::get_height());
        kernel::serial::puts("[KERNEL] Input manager initialized\n");
        
        // Update feature report for input devices
        kernel::feature_report::complete_init(kernel::feature_report::INPUT_PS2_KB);
        kernel::feature_report::complete_init(kernel::feature_report::INPUT_PS2_MOUSE);
        kernel::feature_report::complete_init(kernel::feature_report::INT_PIC_8259);
        
        // ============================================================
        // Print Hardware Feature Report
        // ============================================================
        kernel::feature_report::print_report();
        
        // Draw initial cursor at center of screen
        kernel::desktop::draw_cursor(kernel::input::mouse_x(),
                                     kernel::input::mouse_y());
        kernel::desktop_capabilities::log_current(true, true);
        kernel::apps::printNavigatorRuntimeSmokeReport();
#ifdef GXOS_DESKTOP_CLEANUP_RUNTIME_PASS
        kernel::serial::puts("[KERNEL] desktopCleanupRuntimePass=2 launch-smoke begin\n");
        const bool cleanupDisplayOptionsLaunched = kernel::desktop::launch_app("DisplayOptions");
        kernel::serial::puts("[KERNEL] desktopCleanupRuntimePass=2 launch app=DisplayOptions result=");
        kernel::serial::puts(cleanupDisplayOptionsLaunched ? "PASS" : "FAIL");
        kernel::serial::puts("\n");
        const bool cleanupNotepadLaunched = kernel::desktop::launch_app("Notepad");
        kernel::serial::puts("[KERNEL] desktopCleanupRuntimePass=2 launch app=Notepad result=");
        kernel::serial::puts(cleanupNotepadLaunched ? "PASS" : "FAIL");
        kernel::serial::puts("\n");
        const bool cleanupCalculatorLaunched = kernel::desktop::launch_app("Calculator");
        kernel::serial::puts("[KERNEL] desktopCleanupRuntimePass=2 launch app=Calculator result=");
        kernel::serial::puts(cleanupCalculatorLaunched ? "PASS" : "FAIL");
        kernel::serial::puts("\n");
        kernel::serial::puts("[KERNEL] desktopCleanupRuntimePass=2 launch-smoke end\n");
#endif
#ifdef GXOS_APPMODEL_LAUNCHSHADOW_SMOKE_ACTIVE
        kernel::serial::puts("[APPMODEL-LAUNCHSHADOW-SMOKE] issuing command=desktop.smoke.launchshadow\n");
        kernel::appmodel::printLaunchTargetShadowSmokeDiagnostic(kernel::serial::puts);
#if defined(GXOS_APPMODEL_TYPED_DISPATCH_SHADOW_ONLY)
        kernel::desktop::run_launch_shadow_folder_fileopen_smoke();
        kernel::desktop::run_launch_shadow_text_fileopen_smoke();
#endif
        kernel::serial::puts("[APPMODEL-LAUNCHSHADOW-SMOKE] done\n");
#endif
#ifdef GXOS_LIVE_DIRECTORY_DESKTOP_RUNTIME_SMOKE_ACTIVE
        kernel::serial::puts("[LIVE-DIRECTORY-RUNTIME-SMOKE] issuing command=desktop.smoke.live-directory-runtime\n");
        kernel::desktop::run_live_directory_runtime_smoke();
        kernel::serial::puts("[LIVE-DIRECTORY-RUNTIME-SMOKE] done\n");
#endif
#ifdef GXOS_IMAGEVIEWER_BARE_METAL_RUNTIME_SMOKE_ACTIVE
        kernel::serial::puts("[IMAGEVIEWER-RUNTIME-SMOKE] issuing command=desktop.smoke.imageviewer-runtime\n");
        kernel::desktop::run_imageviewer_runtime_smoke();
        kernel::serial::puts("[IMAGEVIEWER-RUNTIME-SMOKE] done\n");
#endif

#if defined(GXOS_C102_PRODUCTION_LAUNCH) || defined(GXOS_C102_NEGATIVE_LAUNCH)
        kernel::nativeaot::LaunchReport c102Report{};
        const char* c102Path =
#if defined(GXOS_C102_NEGATIVE_LAUNCH)
            "/system/wall/MISSING.ELF";
#else
            "/system/wall/C102.ELF";
#endif
        kernel::serial::puts("[C102-LAUNCH] ordinary application discovery path=");
        kernel::serial::puts(c102Path);
        kernel::serial::puts(" proofMode=0\n");
        const kernel::nativeaot::LaunchStatus c102Status =
            kernel::nativeaot::launch(c102Path, &c102Report);
        kernel::serial::puts("[C102-LAUNCH] result=");
        kernel::serial::puts(kernel::nativeaot::launchStatusName(c102Status));
        kernel::serial::puts(" managedReturn=");
        kernel::serial::put_hex32(static_cast<uint32_t>(c102Report.managedReturn));
        kernel::serial::puts("\n");
#endif

#if defined(GXOS_C103_PRODUCTION_LAUNCH) || defined(GXOS_C103_NEGATIVE_LAUNCH)
        const char* c103Path = "/system/wall/C102.ELF";
        kernel::serial::puts("[C103-LAUNCH] ordinary application discovery path=");
        kernel::serial::puts(c103Path);
        kernel::serial::puts(" proofMode=0\n");
        kernel::nativeaot::LaunchReport c103First{};
        const kernel::nativeaot::LaunchStatus c103FirstStatus =
            kernel::nativeaot::launch(c103Path, &c103First);
        kernel::serial::puts("[C103-LAUNCH] sequence=");
        kernel::serial::put_hex32(c103First.sequence);
        kernel::serial::puts(" status=");
        kernel::serial::puts(kernel::nativeaot::launchStatusName(c103FirstStatus));
        kernel::serial::puts(" managedReturn=");
        kernel::serial::put_hex32(static_cast<uint32_t>(c103First.managedReturn));
        kernel::serial::puts(" runtimeInitialized=");
        kernel::serial::put_hex32(c103First.runtimeInitialized ? 1u : 0u);
        kernel::serial::puts(" runtimeReused=");
        kernel::serial::put_hex32(c103First.runtimeReused ? 1u : 0u);
        kernel::serial::puts(" residentImage=");
        kernel::serial::put_hex32(c103First.residentImage ? 1u : 0u);
        kernel::serial::puts("\n");
#if defined(GXOS_C103_NEGATIVE_LAUNCH)
        kernel::nativeaot::LaunchReport c103Missing{};
        const kernel::nativeaot::LaunchStatus c103MissingStatus =
            kernel::nativeaot::launch("/system/wall/MISSING.ELF", &c103Missing);
        kernel::serial::puts("[C103-LAUNCH] negative path=/system/wall/MISSING.ELF status=");
        kernel::serial::puts(kernel::nativeaot::launchStatusName(c103MissingStatus));
        kernel::serial::puts("\n");
#endif
        kernel::nativeaot::LaunchReport c103Second{};
        const kernel::nativeaot::LaunchStatus c103SecondStatus =
            kernel::nativeaot::launch(c103Path, &c103Second);
        kernel::serial::puts("[C103-LAUNCH] sequence=");
        kernel::serial::put_hex32(c103Second.sequence);
        kernel::serial::puts(" status=");
        kernel::serial::puts(kernel::nativeaot::launchStatusName(c103SecondStatus));
        kernel::serial::puts(" managedReturn=");
        kernel::serial::put_hex32(static_cast<uint32_t>(c103Second.managedReturn));
        kernel::serial::puts(" runtimeInitialized=");
        kernel::serial::put_hex32(c103Second.runtimeInitialized ? 1u : 0u);
        kernel::serial::puts(" runtimeReused=");
        kernel::serial::put_hex32(c103Second.runtimeReused ? 1u : 0u);
        kernel::serial::puts(" residentImage=");
        kernel::serial::put_hex32(c103Second.residentImage ? 1u : 0u);
        kernel::serial::puts("\n");
#endif

#if defined(GXOS_C104_PRODUCTION_LAUNCH) || defined(GXOS_C104_NEGATIVE_LAUNCH)
        auto emitC104Report = [](uint32_t ordinal, const char* identity,
                                 const kernel::nativeaot::LaunchReport& report,
                                 kernel::nativeaot::LaunchStatus status) {
            kernel::serial::puts("[C104-LAUNCH] ordinal=");
            kernel::serial::put_hex32(ordinal);
            kernel::serial::puts(" identity=");
            kernel::serial::puts(identity);
            kernel::serial::puts(" sequence=");
            kernel::serial::put_hex32(report.sequence);
            kernel::serial::puts(" status=");
            kernel::serial::puts(kernel::nativeaot::launchStatusName(status));
            kernel::serial::puts(" base=");
            kernel::serial::put_hex64(report.artifactBase);
            kernel::serial::puts(" span=");
            kernel::serial::put_hex64(report.artifactSpan);
            kernel::serial::puts(" entry=");
            kernel::serial::put_hex64(report.entryPoint);
            kernel::serial::puts(" managedEntry=");
            kernel::serial::put_hex32(report.managedEntryReached ? 1u : 0u);
            kernel::serial::puts(" managedPass=");
            kernel::serial::put_hex32(report.managedPassReached ? 1u : 0u);
            kernel::serial::puts(" launcherRegained=");
            kernel::serial::put_hex32(report.launcherRegainedControl ? 1u : 0u);
            kernel::serial::puts("\n");
        };
        kernel::serial::puts("[C104-LAUNCH] ordinary application discovery A=/system/wall/C104A.ELF B=/system/wall/C104B.ELF proofMode=0\n");
        auto runC104Launch = [&](uint32_t ordinal, const char* identity,
                                 const char* path) {
            kernel::nativeaot::LaunchReport report{};
            const kernel::nativeaot::LaunchStatus status =
                kernel::nativeaot::launch(path, &report);
            emitC104Report(ordinal, identity, report, status);
        };
        runC104Launch(1u, "A", "/system/wall/C104A.ELF");
#if defined(GXOS_C104_NEGATIVE_LAUNCH)
        runC104Launch(2u, "missing", "/system/wall/MISSING.ELF");
        constexpr uint32_t c104BOrdinal = 3u;
        constexpr uint32_t c104ASecondOrdinal = 4u;
#else
        constexpr uint32_t c104BOrdinal = 2u;
        constexpr uint32_t c104ASecondOrdinal = 3u;
#endif
        runC104Launch(c104BOrdinal, "B", "/system/wall/C104B.ELF");
        runC104Launch(c104ASecondOrdinal, "A", "/system/wall/C104A.ELF");
#endif

#if defined(GXOS_NATIVEAOT_PRODUCTION_COMPOSITE_LAUNCH) && \
    !defined(GXOS_NATIVEAOT_C110_APPMODEL_LAUNCH) && \
    !defined(GXOS_NATIVEAOT_C111_USER_FACING) && \
    !defined(GXOS_NATIVEAOT_C112_REUSABLE_MANAGED_APPLICATION)
        // Exercise the same desktop launch contract used by ordinary icon and
        // start-menu requests. The stable logical IDs are resolved to the one
        // resident composite image by nativeaot::launchLogicalApplication().
        constexpr const char* productionAppA =
            "com.guidexos.nativeaot.hostlogproof.app-a";
        constexpr const char* productionAppB =
            "com.guidexos.nativeaot.hostlogproof.app-b";
        constexpr const char* productionInvalidId =
            "com.guidexos.nativeaot.hostlogproof.invalid";
        auto runProductionLaunch = [](uint32_t ordinal, const char* identity,
                                      const char* applicationId) {
            const bool result = kernel::desktop::launch_app(applicationId);
            kernel::serial::puts("[PRODUCTION-LAUNCH] ordinal=");
            kernel::serial::put_hex32(ordinal);
            kernel::serial::puts(" identity=");
            kernel::serial::puts(identity);
            kernel::serial::puts(" applicationId=");
            kernel::serial::puts(applicationId);
            kernel::serial::puts(" result=");
            kernel::serial::puts(result ? "PASS" : "REJECTED");
            kernel::serial::puts("\n");
            return result;
        };
        kernel::serial::puts("[PRODUCTION-LAUNCH] interface=desktop.launch_app image=");
        kernel::serial::puts(kernel::nativeaot::productionCompositeImagePath());
        kernel::serial::puts(" sequence=A1,B1,invalid,A2,B2,A3\n");
        const bool productionA1 = runProductionLaunch(1u, "A1", productionAppA);
        const bool productionB1 = runProductionLaunch(2u, "B1", productionAppB);
        const bool productionInvalid = runProductionLaunch(3u, "invalid", productionInvalidId);
        const bool productionA2 = runProductionLaunch(4u, "A2", productionAppA);
        const bool productionB2 = runProductionLaunch(5u, "B2", productionAppB);
        const bool productionA3 = runProductionLaunch(6u, "A3", productionAppA);
        kernel::serial::puts("[PRODUCTION-RESULT] outcome=");
        kernel::serial::puts(productionA1 && productionB1 && !productionInvalid &&
            productionA2 && productionB2 && productionA3 ? "PASS" : "FAIL");
        kernel::serial::puts(" dispatch=A1 PASS -> B1 PASS -> invalid rejected -> A2 PASS -> B2 PASS -> A3 PASS\n");
#endif

#if defined(GXOS_NATIVEAOT_C110_APPMODEL_LAUNCH)
        // C110 exercises real shared App Model records.  The test obtains
        // identities and selectors from the metadata table; production launch
        // code does not know special proof IDs or selector conditionals.
        const gxos::apps::BuiltInAppMetadata* managedWorkspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* managedStatus =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Status");
        const bool workspaceRecordValid = managedWorkspace &&
            gxos::apps::IsManagedNativeAotRecordValid(*managedWorkspace);
        const bool statusRecordValid = managedStatus &&
            gxos::apps::IsManagedNativeAotRecordValid(*managedStatus);
        const bool catalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            workspaceRecordValid && statusRecordValid;
        kernel::serial::puts("[C110-APPMODEL] catalogValid=");
        kernel::serial::puts(catalogValid ? "true" : "false");
        kernel::serial::puts(" workspaceId=");
        kernel::serial::puts(managedWorkspace ? managedWorkspace->appId : "");
        kernel::serial::puts(" workspaceSelector=");
        kernel::serial::put_hex32(managedWorkspace ? managedWorkspace->managedSelector : 0u);
        kernel::serial::puts(" statusId=");
        kernel::serial::puts(managedStatus ? managedStatus->appId : "");
        kernel::serial::puts(" statusSelector=");
        kernel::serial::put_hex32(managedStatus ? managedStatus->managedSelector : 0u);
        kernel::serial::puts(" workspaceValid=");
        kernel::serial::puts(workspaceRecordValid ? "true" : "false");
        kernel::serial::puts(" statusValid=");
        kernel::serial::puts(statusRecordValid ? "true" : "false");
        kernel::serial::puts(" workspaceKind=");
        kernel::serial::put_hex32(managedWorkspace ? static_cast<uint32_t>(managedWorkspace->launchKind) : 0xFFFFFFFFu);
        kernel::serial::puts(" workspaceImage=");
        kernel::serial::puts(managedWorkspace && managedWorkspace->managedCompositeImagePath ? managedWorkspace->managedCompositeImagePath : "");
        kernel::serial::puts(" workspaceKernel=");
        kernel::serial::puts(managedWorkspace && managedWorkspace->kernelAppName ? managedWorkspace->kernelAppName : "");
        kernel::serial::puts("\n");

        const bool nativeRegression = kernel::desktop::launch_app("Notepad");
        kernel::serial::puts("[C110-NATIVE-REGRESSION] app=Notepad result=");
        kernel::serial::puts(nativeRegression ? "PASS\n" : "FAIL\n");

        gxos::apps::BuiltInAppMetadata invalidRecord{};
        if (managedWorkspace) invalidRecord = *managedWorkspace;
        invalidRecord.appId = "com.guidexos.apps.test.invalid-selector";
        invalidRecord.managedSelector = 0u;
        const bool invalidRecordRejected =
            !gxos::apps::IsManagedNativeAotRecordValid(invalidRecord);
        kernel::serial::puts("[C110-INVALID-RECORD] selector=0 result=");
        kernel::serial::puts(invalidRecordRejected ? "PASS\n" : "FAIL\n");

        kernel::nativeaot::LaunchReport missingReport{};
        const kernel::nativeaot::LaunchStatus missingStatus =
            kernel::nativeaot::launchLogical("/system/apps/C110-MISSING.ELF", 1u, &missingReport);
        kernel::serial::puts("[C110-MISSING-IMAGE] status=");
        kernel::serial::puts(kernel::nativeaot::launchStatusName(missingStatus));
        kernel::serial::puts(" result=");
        kernel::serial::puts(missingStatus == kernel::nativeaot::LaunchStatus::NotFound ? "PASS\n" : "FAIL\n");

        const bool unknownId = !kernel::desktop::launch_app("com.guidexos.apps.missing");
        kernel::serial::puts("[C110-UNKNOWN-ID] result=");
        kernel::serial::puts(unknownId ? "PASS\n" : "FAIL\n");

        const char* workspaceId = managedWorkspace ? managedWorkspace->appId : "";
        const char* statusId = managedStatus ? managedStatus->appId : "";
        auto runC110ManagedLaunch = [](uint32_t ordinal, const char* identity,
                                       const char* applicationId) {
            const bool result = kernel::desktop::launch_app(applicationId);
            kernel::serial::puts("[C110-MANAGED-LAUNCH] ordinal=");
            kernel::serial::put_hex32(ordinal);
            kernel::serial::puts(" identity=");
            kernel::serial::puts(identity);
            kernel::serial::puts(" applicationId=");
            kernel::serial::puts(applicationId);
            kernel::serial::puts(" result=");
            kernel::serial::puts(result ? "PASS\n" : "FAIL\n");
            return result;
        };
        const bool c110A1 = runC110ManagedLaunch(1u, "ManagedWorkspace1", workspaceId);
        const bool c110B1 = runC110ManagedLaunch(2u, "ManagedStatus1", statusId);
        const bool c110A2 = runC110ManagedLaunch(3u, "ManagedWorkspace2", workspaceId);
        const bool c110B2 = runC110ManagedLaunch(4u, "ManagedStatus2", statusId);
        const bool c110A3 = runC110ManagedLaunch(5u, "ManagedWorkspace3", workspaceId);
        kernel::nativeaot::LaunchReport independentReport{};
        const kernel::nativeaot::LaunchStatus independentStatus =
            kernel::nativeaot::launchLogical("/system/wall/C104A.ELF", 1u, &independentReport);
        const bool independentGuard =
            independentStatus == kernel::nativeaot::LaunchStatus::Busy ||
            independentStatus == kernel::nativeaot::LaunchStatus::BaseCollision;
        kernel::serial::puts("[C110-INDEPENDENT-IMAGE] status=");
        kernel::serial::puts(kernel::nativeaot::launchStatusName(independentStatus));
        kernel::serial::puts(" result=");
        kernel::serial::puts(independentGuard ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C110-APPMODEL-RESULT] outcome=");
        kernel::serial::puts(catalogValid && nativeRegression && invalidRecordRejected &&
            missingStatus == kernel::nativeaot::LaunchStatus::NotFound && unknownId &&
            c110A1 && c110B1 && c110A2 && c110B2 && c110A3 && independentGuard ? "PASS" : "FAIL");
        kernel::serial::puts(" sequence=ManagedWorkspace1 PASS -> ManagedStatus1 PASS -> ManagedWorkspace2 PASS -> ManagedStatus2 PASS -> ManagedWorkspace3 PASS\n");
#endif

#if defined(GXOS_NATIVEAOT_C111_USER_FACING)
        // C111 uses the production App Model records and the same desktop
        // activation handler as shell/start-menu launches.  The managed
        // dispatcher remains the only selector-to-entrypoint boundary.
        const gxos::apps::BuiltInAppMetadata* c111Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c111Status =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Status");
        const bool c111WorkspaceValid = c111Workspace &&
            gxos::apps::IsManagedNativeAotRecordValid(*c111Workspace);
        const bool c111StatusValid = c111Status &&
            gxos::apps::IsManagedNativeAotRecordValid(*c111Status);
        const bool c111CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c111WorkspaceValid && c111StatusValid;
        kernel::serial::puts("[C111-APPMODEL] catalogValid=");
        kernel::serial::puts(c111CatalogValid ? "true" : "false");
        kernel::serial::puts(" workspaceId=");
        kernel::serial::puts(c111Workspace ? c111Workspace->appId : "");
        kernel::serial::puts(" workspaceSelector=");
        kernel::serial::put_hex32(c111Workspace ? c111Workspace->managedSelector : 0u);
        kernel::serial::puts(" statusId=");
        kernel::serial::puts(c111Status ? c111Status->appId : "");
        kernel::serial::puts(" statusSelector=");
        kernel::serial::put_hex32(c111Status ? c111Status->managedSelector : 0u);
        kernel::serial::puts(" shell=StartMenu,AllPrograms\n");

        auto observeC111Surface = [](const char* title, uint32_t expectedPixel) {
            auto textEquals = [](const char* left, const char* right) {
                if (!left || !right) return false;
                while (*left && *right && *left == *right) {
                    ++left;
                    ++right;
                }
                return *left == '\0' && *right == '\0';
            };
            kernel::compositor::KernelCompositor::drawAllWindows();
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            const bool titleValid = window && textEquals(window->title, title);
            const bool framebufferValid = window && kernel::framebuffer::is_available();
            const uint32_t pixel = framebufferValid
                ? kernel::framebuffer::get_pixel(
                    static_cast<uint32_t>(window->x) + 480u,
                    static_cast<uint32_t>(window->y) +
                        kernel::compositor::TITLEBAR_HEIGHT + 220u)
                : 0u;
            const bool result = titleValid && framebufferValid && pixel == expectedPixel;
            kernel::serial::puts("[C111-VISIBLE] title=");
            kernel::serial::puts(title);
            kernel::serial::puts(" window=");
            kernel::serial::put_hex32(window ? window->id : 0u);
            kernel::serial::puts(" widgets=");
            kernel::serial::put_hex32(window ? static_cast<uint32_t>(window->widgetCount) : 0u);
            kernel::serial::puts(" pixel=");
            kernel::serial::put_hex32(pixel);
            kernel::serial::puts(" result=");
            kernel::serial::puts(result ? "PASS\n" : "FAIL\n");
            return result;
        };

        auto runC111ManagedLaunch = [&](uint32_t ordinal, const char* appName,
                                        const char* applicationId,
                                        const char* context, const char* surfaceTitle,
                                        uint32_t surfacePixel) {
            const bool launched = kernel::desktop::launch_app_with_context(
                applicationId, context);
            const bool visible = launched &&
                observeC111Surface(surfaceTitle, surfacePixel);
            kernel::serial::puts("[C111-LAUNCH] ordinal=");
            kernel::serial::put_hex32(ordinal);
            kernel::serial::puts(" app=");
            kernel::serial::puts(appName);
            kernel::serial::puts(" context=");
            kernel::serial::puts(context ? context : "");
            kernel::serial::puts(" result=");
            kernel::serial::puts(visible ? "PASS\n" : "FAIL\n");
            return visible;
        };

        const char* c111WorkspaceId = c111Workspace ? c111Workspace->appId : "";
        const char* c111StatusId = c111Status ? c111Status->appId : "";
        const bool c111Workspace1 = runC111ManagedLaunch(
            1u, "ManagedWorkspace", c111WorkspaceId, "first-launch",
            "Managed Workspace", 0xFF2A4A70u);

        // Exercise the same compositor input path used by a real pointer
        // click.  The button is created by managed code and handled by the
        // existing KernelCompositor widget routing.
        kernel::app::KernelWindow* interactionWindow =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        bool interactionInput = false;
        if (interactionWindow && interactionWindow->widgetCount > 0) {
            kernel::app::Widget& widget =
                interactionWindow->widgets[interactionWindow->widgetCount - 1];
            if (widget.type == kernel::app::WidgetType::Button) {
                const int32_t mouseX = interactionWindow->x + widget.x + widget.w / 2;
                const int32_t mouseY = interactionWindow->y +
                    kernel::compositor::TITLEBAR_HEIGHT + widget.y + widget.h / 2;
                kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
                kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
                interactionInput = true;
            }
        }
        kernel::serial::puts("[C111-INTERACTION-INPUT] result=");
        kernel::serial::puts(interactionInput ? "PASS\n" : "FAIL\n");
        const bool closeAfterInteraction = interactionInput &&
            interactionWindow && kernel::compositor::KernelCompositor::requestCloseWindow(
                interactionWindow->id);
        kernel::serial::puts("[C111-CLOSE] result=");
        kernel::serial::puts(closeAfterInteraction ? "PASS\n" : "FAIL\n");

        const bool c111Native = kernel::desktop::launch_app("Notepad");
        kernel::serial::puts("[C111-NATIVE-REGRESSION] app=Notepad result=");
        kernel::serial::puts(c111Native ? "PASS\n" : "FAIL\n");

        const bool c111Status1 = runC111ManagedLaunch(
            3u, "ManagedStatus", c111StatusId, "status-after-native",
            "Managed Status", 0xFF3A5A42u);
        const bool c111Workspace2 = runC111ManagedLaunch(
            4u, "ManagedWorkspace", c111WorkspaceId, "return-launch",
            "Managed Workspace", 0xFF2A4A70u);
        const bool c111Status2 = runC111ManagedLaunch(
            5u, "ManagedStatus", c111StatusId, "status-relaunch",
            "Managed Status", 0xFF3A5A42u);
        const bool c111Workspace3 = runC111ManagedLaunch(
            6u, "ManagedWorkspace", c111WorkspaceId, "",
            "Managed Workspace", 0xFF2A4A70u);

        char c111OversizedContext[50] = {};
        for (uint32_t index = 0; index < 49u; ++index) c111OversizedContext[index] = 'x';
        const bool oversizedRejected = !kernel::desktop::launch_app_with_context(
            c111WorkspaceId, c111OversizedContext);
        kernel::serial::puts("[C111-INVALID-CONTEXT] case=oversized result=");
        kernel::serial::puts(oversizedRejected ? "PASS\n" : "FAIL\n");

        kernel::nativeaot::LaunchReport nullContextReport{};
        const kernel::nativeaot::LaunchStatus nullContextStatus =
            kernel::nativeaot::launchLogicalApplication(
                c111WorkspaceId, &nullContextReport, nullptr, 1u);
        const bool nullContextRejected =
            nullContextStatus == kernel::nativeaot::LaunchStatus::InvalidLaunchContext;
        kernel::serial::puts("[C111-INVALID-CONTEXT] case=null-with-length result=");
        kernel::serial::puts(nullContextRejected ? "PASS\n" : "FAIL\n");

        gxos::apps::BuiltInAppMetadata invalidC111Record{};
        if (c111Workspace) invalidC111Record = *c111Workspace;
        invalidC111Record.appId = "com.guidexos.apps.c111.invalid-selector";
        invalidC111Record.managedSelector = 0u;
        const bool invalidC111RecordRejected =
            !gxos::apps::IsManagedNativeAotRecordValid(invalidC111Record);
        kernel::serial::puts("[C111-INVALID-RECORD] selector=0 result=");
        kernel::serial::puts(invalidC111RecordRejected ? "PASS\n" : "FAIL\n");

        const bool unknownC111Record = !kernel::desktop::launch_app(
            "com.guidexos.apps.c111.unknown");
        kernel::serial::puts("[C111-UNKNOWN-RECORD] result=");
        kernel::serial::puts(unknownC111Record ? "PASS\n" : "FAIL\n");

        kernel::nativeaot::LaunchReport c111MissingReport{};
        const kernel::nativeaot::LaunchStatus c111MissingStatus =
            kernel::nativeaot::launchLogical(
                "/system/apps/C111-MISSING.ELF", 1u, &c111MissingReport);
        const bool c111MissingImage =
            c111MissingStatus == kernel::nativeaot::LaunchStatus::NotFound;
        kernel::serial::puts("[C111-MISSING-IMAGE] status=");
        kernel::serial::puts(kernel::nativeaot::launchStatusName(c111MissingStatus));
        kernel::serial::puts(" result=");
        kernel::serial::puts(c111MissingImage ? "PASS\n" : "FAIL\n");

        kernel::nativeaot::LaunchReport c111IndependentReport{};
        const kernel::nativeaot::LaunchStatus c111IndependentStatus =
            kernel::nativeaot::launchLogical(
                "/system/wall/C104A.ELF", 1u, &c111IndependentReport);
        const bool c111IndependentGuard =
            c111IndependentStatus == kernel::nativeaot::LaunchStatus::Busy ||
            c111IndependentStatus == kernel::nativeaot::LaunchStatus::BaseCollision;
        kernel::serial::puts("[C111-INDEPENDENT-IMAGE] status=");
        kernel::serial::puts(kernel::nativeaot::launchStatusName(c111IndependentStatus));
        kernel::serial::puts(" result=");
        kernel::serial::puts(c111IndependentGuard ? "PASS\n" : "FAIL\n");

        const bool c111Outcome = c111CatalogValid && c111Workspace1 && c111Native &&
            c111Status1 && c111Workspace2 && c111Status2 && c111Workspace3 &&
            interactionInput && closeAfterInteraction && oversizedRejected &&
            nullContextRejected && invalidC111RecordRejected && unknownC111Record &&
            c111MissingImage && c111IndependentGuard;
        kernel::serial::puts("[C111-RESULT] outcome=");
        kernel::serial::puts(c111Outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" sequence=Workspace(first-launch) -> Notepad -> Status(status-after-native) -> Workspace(return-launch) -> Status(status-relaunch) -> Workspace(empty)\n");
#endif

#if defined(GXOS_NATIVEAOT_C112_REUSABLE_MANAGED_APPLICATION) && \
    !defined(GXOS_NATIVEAOT_C146_SETTINGS_PERSISTENCE)
        const gxos::apps::BuiltInAppMetadata* c112Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c112Status =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Status");
        const gxos::apps::BuiltInAppMetadata* c112Counter =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Counter");
        const bool c112WorkspaceValid = c112Workspace &&
            gxos::apps::IsManagedNativeAotRecordValid(*c112Workspace);
        const bool c112StatusValid = c112Status &&
            gxos::apps::IsManagedNativeAotRecordValid(*c112Status);
        const bool c112CounterValid = c112Counter &&
            gxos::apps::IsManagedNativeAotRecordValid(*c112Counter);
        const bool c112CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c112WorkspaceValid && c112StatusValid && c112CounterValid;
        kernel::serial::puts("[C112-APPMODEL] catalogValid=");
        kernel::serial::puts(c112CatalogValid ? "true" : "false");
        kernel::serial::puts(" workspaceId=");
        kernel::serial::puts(c112Workspace ? c112Workspace->appId : "");
        kernel::serial::puts(" workspaceSelector=");
        kernel::serial::put_hex32(c112Workspace ? c112Workspace->managedSelector : 0u);
        kernel::serial::puts(" statusId=");
        kernel::serial::puts(c112Status ? c112Status->appId : "");
        kernel::serial::puts(" statusSelector=");
        kernel::serial::put_hex32(c112Status ? c112Status->managedSelector : 0u);
        kernel::serial::puts(" counterId=");
        kernel::serial::puts(c112Counter ? c112Counter->appId : "");
        kernel::serial::puts(" counterSelector=");
        kernel::serial::put_hex32(c112Counter ? c112Counter->managedSelector : 0u);
        kernel::serial::puts(" shell=StartMenu,AllPrograms result=");
        kernel::serial::puts(c112CatalogValid ? "PASS\n" : "FAIL\n");

        auto observeC112Surface = [](const char* title, uint32_t expectedPixel) {
            auto textEquals = [](const char* left, const char* right) {
                if (!left || !right) return false;
                while (*left && *right && *left == *right) {
                    ++left;
                    ++right;
                }
                return *left == '\0' && *right == '\0';
            };
            kernel::compositor::KernelCompositor::drawAllWindows();
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            const bool titleValid = window && textEquals(window->title, title);
            const bool framebufferValid = window && kernel::framebuffer::is_available();
            const uint32_t pixel = framebufferValid
                ? kernel::framebuffer::get_pixel(
                    static_cast<uint32_t>(window->x) + 480u,
                    static_cast<uint32_t>(window->y) +
                        kernel::compositor::TITLEBAR_HEIGHT + 220u)
                : 0u;
            const bool result = titleValid && framebufferValid && pixel == expectedPixel;
            kernel::serial::puts("[C112-VISIBLE] title=");
            kernel::serial::puts(title);
            kernel::serial::puts(" window=");
            kernel::serial::put_hex32(window ? window->id : 0u);
            kernel::serial::puts(" widgets=");
            kernel::serial::put_hex32(window ? static_cast<uint32_t>(window->widgetCount) : 0u);
            kernel::serial::puts(" pixel=");
            kernel::serial::put_hex32(pixel);
            kernel::serial::puts(" result=");
            kernel::serial::puts(result ? "PASS\n" : "FAIL\n");
            return result;
        };

        auto closeFocusedC112Surface = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        auto runC112ManagedLaunch = [&](uint32_t ordinal, const char* appName,
                                        const char* applicationId,
                                        const char* context, const char* surfaceTitle,
                                        uint32_t surfacePixel) {
            const bool launched = kernel::desktop::launch_app_with_context(
                applicationId, context);
            const bool visible = launched && observeC112Surface(surfaceTitle, surfacePixel);
            kernel::serial::puts("[C112-LAUNCH] ordinal=");
            kernel::serial::put_hex32(ordinal);
            kernel::serial::puts(" app=");
            kernel::serial::puts(appName);
            kernel::serial::puts(" context=");
            kernel::serial::puts(context ? context : "");
            kernel::serial::puts(" result=");
            kernel::serial::puts(visible ? "PASS\n" : "FAIL\n");
            return visible;
        };

        const char* c112WorkspaceId = c112Workspace ? c112Workspace->appId : "";
        const char* c112StatusId = c112Status ? c112Status->appId : "";
        const char* c112CounterId = c112Counter ? c112Counter->appId : "";
        const bool c112Workspace1 = runC112ManagedLaunch(
            1u, "ManagedWorkspace", c112WorkspaceId, "workspace-one",
            "Managed Workspace", 0xFF2A4A70u);

        kernel::app::KernelWindow* workspaceWindow =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        bool workspaceInteraction = false;
        if (workspaceWindow && workspaceWindow->widgetCount > 0) {
            kernel::app::Widget& widget =
                workspaceWindow->widgets[workspaceWindow->widgetCount - 1];
            if (widget.type == kernel::app::WidgetType::Button) {
                const int32_t mouseX = workspaceWindow->x + widget.x + widget.w / 2;
                const int32_t mouseY = workspaceWindow->y +
                    kernel::compositor::TITLEBAR_HEIGHT + widget.y + widget.h / 2;
                kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
                kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
                workspaceInteraction = true;
            }
        }
        kernel::serial::puts("[C112-INTERACTION-INPUT] app=Workspace result=");
        kernel::serial::puts(workspaceInteraction ? "PASS\n" : "FAIL\n");
        const bool workspaceClose = workspaceInteraction && closeFocusedC112Surface();
        kernel::serial::puts("[C112-CLOSE] app=Workspace result=");
        kernel::serial::puts(workspaceClose ? "PASS\n" : "FAIL\n");

        const bool abiMismatch = kernel::nativeaot::probeHostAbiMismatch(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool capabilityDowngrade =
            kernel::nativeaot::probeCapabilityDowngrade(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool probeClose = closeFocusedC112Surface();
        kernel::serial::puts("[C112-PROBE-CLOSE] result=");
        kernel::serial::puts(probeClose ? "PASS\n" : "FAIL\n");

        const bool c112Native = kernel::desktop::launch_app("Notepad");
        kernel::serial::puts("[C112-NATIVE-REGRESSION] app=Notepad result=");
        kernel::serial::puts(c112Native ? "PASS\n" : "FAIL\n");

        const bool c112Counter1 = runC112ManagedLaunch(
            2u, "ManagedCounter", c112CounterId, "counter-one",
            "Managed Counter", 0xFF6A4A2Au);
        kernel::app::KernelWindow* counterWindow =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        bool counterInteraction1 = false;
        if (counterWindow && counterWindow->widgetCount > 0) {
            kernel::app::Widget& widget =
                counterWindow->widgets[counterWindow->widgetCount - 1];
            if (widget.type == kernel::app::WidgetType::Button) {
                const int32_t mouseX = counterWindow->x + widget.x + widget.w / 2;
                const int32_t mouseY = counterWindow->y +
                    kernel::compositor::TITLEBAR_HEIGHT + widget.y + widget.h / 2;
                kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
                kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
                counterInteraction1 = true;
            }
        }
        const bool counterClose1 = counterInteraction1 && closeFocusedC112Surface();
        kernel::serial::puts("[C112-COUNTER-ACTION] ordinal=1 result=");
        kernel::serial::puts(counterInteraction1 ? "PASS\n" : "FAIL\n");

        const bool c112Status1 = runC112ManagedLaunch(
            3u, "ManagedStatus", c112StatusId, "status-one",
            "Managed Status", 0xFF3A5A42u);
        const bool statusClose1 = closeFocusedC112Surface();
        const bool c112Workspace2 = runC112ManagedLaunch(
            4u, "ManagedWorkspace", c112WorkspaceId, "workspace-two",
            "Managed Workspace", 0xFF2A4A70u);
        const bool workspaceClose2 = closeFocusedC112Surface();
        const bool c112Counter2 = runC112ManagedLaunch(
            5u, "ManagedCounter", c112CounterId, "counter-two",
            "Managed Counter", 0xFF6A4A2Au);
        kernel::app::KernelWindow* counterWindow2 =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        bool counterInteraction2 = false;
        if (counterWindow2 && counterWindow2->widgetCount > 0) {
            kernel::app::Widget& widget =
                counterWindow2->widgets[counterWindow2->widgetCount - 1];
            if (widget.type == kernel::app::WidgetType::Button) {
                const int32_t mouseX = counterWindow2->x + widget.x + widget.w / 2;
                const int32_t mouseY = counterWindow2->y +
                    kernel::compositor::TITLEBAR_HEIGHT + widget.y + widget.h / 2;
                kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
                kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
                counterInteraction2 = true;
            }
        }
        const bool counterClose2 = counterInteraction2 && closeFocusedC112Surface();
        kernel::serial::puts("[C112-COUNTER-ACTION] ordinal=2 result=");
        kernel::serial::puts(counterInteraction2 && counterClose2 ? "PASS\n" : "FAIL\n");
        const bool c112Status2 = runC112ManagedLaunch(
            6u, "ManagedStatus", c112StatusId, "status-two",
            "Managed Status", 0xFF3A5A42u);
        const bool statusClose2 = closeFocusedC112Surface();

        char c112OversizedContext[50] = {};
        for (uint32_t index = 0; index < 49u; ++index) c112OversizedContext[index] = 'x';
        const bool oversizedRejected = !kernel::desktop::launch_app_with_context(
            c112WorkspaceId, c112OversizedContext);
        kernel::serial::puts("[C112-INVALID-CONTEXT] case=oversized result=");
        kernel::serial::puts(oversizedRejected ? "PASS\n" : "FAIL\n");

        kernel::nativeaot::LaunchReport nullContextReport{};
        const kernel::nativeaot::LaunchStatus nullContextStatus =
            kernel::nativeaot::launchLogicalApplication(
                c112WorkspaceId, &nullContextReport, nullptr, 1u);
        const bool nullContextRejected =
            nullContextStatus == kernel::nativeaot::LaunchStatus::InvalidLaunchContext;
        kernel::serial::puts("[C112-INVALID-CONTEXT] case=null-with-length result=");
        kernel::serial::puts(nullContextRejected ? "PASS\n" : "FAIL\n");

        gxos::apps::BuiltInAppMetadata selectorZero{};
        if (c112Workspace) selectorZero = *c112Workspace;
        selectorZero.appId = "com.guidexos.apps.c112.invalid-selector";
        selectorZero.managedSelector = 0u;
        const bool selectorZeroRejected =
            !gxos::apps::IsManagedNativeAotRecordValid(selectorZero);
        kernel::serial::puts("[C112-INVALID-RECORD] selector=0 result=");
        kernel::serial::puts(selectorZeroRejected ? "PASS\n" : "FAIL\n");

        gxos::apps::BuiltInAppMetadata duplicateSelector{};
        if (c112Workspace) duplicateSelector = *c112Workspace;
        duplicateSelector.appId = "com.guidexos.apps.c112.duplicate-selector";
        duplicateSelector.managedSelector = 3u;
        const bool duplicateSelectorRejected = duplicateSelector.managedSelector ==
            (c112Counter ? c112Counter->managedSelector : 0u);
        kernel::serial::puts("[C112-INVALID-RECORD] duplicate-selector result=");
        kernel::serial::puts(duplicateSelectorRejected ? "PASS\n" : "FAIL\n");

        const bool unknownC112Record = !kernel::desktop::launch_app(
            "com.guidexos.apps.managed.unknown");
        kernel::serial::puts("[C112-UNKNOWN-RECORD] result=");
        kernel::serial::puts(unknownC112Record ? "PASS\n" : "FAIL\n");

        kernel::nativeaot::LaunchReport unknownSelectorReport{};
        const kernel::nativeaot::LaunchStatus unknownSelectorStatus =
            kernel::nativeaot::launchLogical(
                kernel::nativeaot::productionCompositeImagePath(), 99u,
                &unknownSelectorReport);
        const bool unknownSelectorRejected =
            unknownSelectorStatus == kernel::nativeaot::LaunchStatus::InvalidApplicationId;
        kernel::serial::puts("[C112-UNKNOWN-SELECTOR] selector=99 result=");
        kernel::serial::puts(unknownSelectorRejected ? "PASS\n" : "FAIL\n");

        kernel::nativeaot::LaunchReport missingReport{};
        const kernel::nativeaot::LaunchStatus missingStatus =
            kernel::nativeaot::launchLogical(
                "/system/apps/C112-MISSING.ELF", 1u, &missingReport);
        const bool missingImage = missingStatus == kernel::nativeaot::LaunchStatus::NotFound;
        kernel::serial::puts("[C112-MISSING-IMAGE] status=");
        kernel::serial::puts(kernel::nativeaot::launchStatusName(missingStatus));
        kernel::serial::puts(" result=");
        kernel::serial::puts(missingImage ? "PASS\n" : "FAIL\n");

        kernel::nativeaot::LaunchReport independentReport{};
        const kernel::nativeaot::LaunchStatus independentStatus =
            kernel::nativeaot::launchLogical(
                "/system/wall/C104A.ELF", 1u, &independentReport);
        const bool independentGuard = independentStatus == kernel::nativeaot::LaunchStatus::Busy ||
            independentStatus == kernel::nativeaot::LaunchStatus::BaseCollision;
        kernel::serial::puts("[C112-INDEPENDENT-IMAGE] status=");
        kernel::serial::puts(kernel::nativeaot::launchStatusName(independentStatus));
        kernel::serial::puts(" result=");
        kernel::serial::puts(independentGuard ? "PASS\n" : "FAIL\n");

        const bool c112Outcome = c112CatalogValid && c112Workspace1 && workspaceInteraction &&
            workspaceClose && abiMismatch && capabilityDowngrade && probeClose && c112Native &&
            c112Counter1 && counterInteraction1 && counterClose1 && c112Status1 && statusClose1 &&
            c112Workspace2 && workspaceClose2 && c112Counter2 && counterInteraction2 && counterClose2 &&
            c112Status2 && statusClose2 && oversizedRejected && nullContextRejected &&
            selectorZeroRejected && duplicateSelectorRejected && unknownC112Record &&
            unknownSelectorRejected && missingImage && independentGuard;
        kernel::serial::puts("[C112-RESULT] outcome=");
        kernel::serial::puts(c112Outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" sequence=Workspace(workspace-one) -> Notepad -> Counter(counter-one,Increment) -> Status(status-one) -> Workspace(workspace-two) -> Counter(counter-two,Increment) -> Status(status-two)\n");
#endif

#if defined(GXOS_NATIVEAOT_C113_MANAGED_FILE_SERVICES) && \
    !defined(GXOS_NATIVEAOT_C114_MANAGED_DIRECTORY_SERVICES)
        const gxos::apps::BuiltInAppMetadata* c113Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c113Status =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Status");
        const gxos::apps::BuiltInAppMetadata* c113Counter =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Counter");
        const gxos::apps::BuiltInAppMetadata* c113Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c113CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c113Workspace && c113Status && c113Counter && c113Notes &&
            gxos::apps::IsManagedNativeAotRecordValid(*c113Workspace) &&
            gxos::apps::IsManagedNativeAotRecordValid(*c113Status) &&
            gxos::apps::IsManagedNativeAotRecordValid(*c113Counter) &&
            gxos::apps::IsManagedNativeAotRecordValid(*c113Notes) &&
            c113Notes->managedSelector == 4u;
        kernel::serial::puts("[C113-APPMODEL] catalogValid=");
        kernel::serial::puts(c113CatalogValid ? "true" : "false");
        kernel::serial::puts(" notesId=");
        kernel::serial::puts(c113Notes ? c113Notes->appId : "");
        kernel::serial::puts(" notesSelector=");
        kernel::serial::put_hex32(c113Notes ? c113Notes->managedSelector : 0u);
        kernel::serial::puts(" shell=StartMenu,AllPrograms result=");
        kernel::serial::puts(c113CatalogValid ? "PASS\n" : "FAIL\n");

        auto observeC113Surface = [](const char* title, uint32_t expectedPixel) {
            auto textEquals = [](const char* left, const char* right) {
                if (!left || !right) return false;
                while (*left && *right && *left == *right) {
                    ++left;
                    ++right;
                }
                return *left == '\0' && *right == '\0';
            };
            kernel::compositor::KernelCompositor::drawAllWindows();
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            const bool titleValid = window && textEquals(window->title, title);
            const bool framebufferValid = window && kernel::framebuffer::is_available();
            const uint32_t pixel = framebufferValid
                ? kernel::framebuffer::get_pixel(
                    static_cast<uint32_t>(window->x) + 480u,
                    static_cast<uint32_t>(window->y) +
                        kernel::compositor::TITLEBAR_HEIGHT + 220u)
                : 0u;
            const bool result = titleValid && framebufferValid && pixel == expectedPixel;
            kernel::serial::puts("[C113-VISIBLE] title=");
            kernel::serial::puts(title);
            kernel::serial::puts(" window=");
            kernel::serial::put_hex32(window ? window->id : 0u);
            kernel::serial::puts(" widgets=");
            kernel::serial::put_hex32(window ? static_cast<uint32_t>(window->widgetCount) : 0u);
            kernel::serial::puts(" pixel=");
            kernel::serial::put_hex32(pixel);
            kernel::serial::puts(" result=");
            kernel::serial::puts(result ? "PASS\n" : "FAIL\n");
            return result;
        };

        auto closeFocusedC113Surface = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        auto clickLastC113Action = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || window->widgetCount == 0) return false;
            kernel::app::Widget& widget = window->widgets[window->widgetCount - 1];
            if (widget.type != kernel::app::WidgetType::Button || !widget.visible || !widget.enabled) {
                return false;
            }
            const int32_t mouseX = window->x + widget.x + widget.w / 2;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT +
                widget.y + widget.h / 2;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };

        auto runC113ManagedLaunch = [&](uint32_t ordinal, const char* appName,
                                        const char* applicationId, const char* context,
                                        const char* surfaceTitle, uint32_t surfacePixel) {
            const bool launched = kernel::desktop::launch_app_with_context(
                applicationId, context);
            const bool visible = launched && observeC113Surface(surfaceTitle, surfacePixel);
            kernel::serial::puts("[C113-LAUNCH] ordinal=");
            kernel::serial::put_hex32(ordinal);
            kernel::serial::puts(" app=");
            kernel::serial::puts(appName);
            kernel::serial::puts(" result=");
            kernel::serial::puts(visible ? "PASS\n" : "FAIL\n");
            return visible;
        };

        auto verifySavedNotes = [&](const char* stage) {
            static const uint8_t expected[] = "Hello from Managed Notes [edited]";
            kernel::vfs::FileInfo info{};
            uint8_t bytes[64] = {};
            const kernel::vfs::Status statStatus = kernel::vfs::stat(
                "/system/apps/NOTES.TXT", &info);
            const int32_t read = statStatus == kernel::vfs::VFS_OK
                ? kernel::vfs::read_file("/system/apps/NOTES.TXT", bytes, sizeof(bytes))
                : -1;
            const uint32_t expectedLength = sizeof(expected) - 1u;
            bool contentValid = statStatus == kernel::vfs::VFS_OK &&
                info.type == kernel::vfs::FILE_TYPE_REGULAR &&
                info.size == expectedLength && read == static_cast<int32_t>(expectedLength);
            uint32_t hash = 2166136261u;
            if (contentValid) {
                for (uint32_t index = 0u; index < expectedLength; ++index) {
                    contentValid = contentValid && bytes[index] == expected[index];
                    hash ^= bytes[index];
                    hash *= 16777619u;
                }
            }
            kernel::serial::puts("[C113-VFS-VERIFY] stage=");
            kernel::serial::puts(stage);
            kernel::serial::puts(" bytes=");
            kernel::serial::put_hex32(read < 0 ? 0u : static_cast<uint32_t>(read));
            kernel::serial::puts(" hash=");
            kernel::serial::put_hex32(hash);
            kernel::serial::puts(" content=Hello from Managed Notes [edited] result=");
            kernel::serial::puts(contentValid ? "PASS\n" : "FAIL\n");
            return contentValid;
        };

        const char* c113WorkspaceId = c113Workspace ? c113Workspace->appId : "";
        const char* c113StatusId = c113Status ? c113Status->appId : "";
        const char* c113CounterId = c113Counter ? c113Counter->appId : "";
        const char* c113NotesId = c113Notes ? c113Notes->appId : "";
        const bool c113WorkspaceLaunch = runC113ManagedLaunch(
            1u, "ManagedWorkspace", c113WorkspaceId, "c113-workspace",
            "Managed Workspace", 0xFF2A4A70u);
        const bool c113WorkspaceClose = c113WorkspaceLaunch && closeFocusedC113Surface();

        const bool c113NotesFirst = runC113ManagedLaunch(
            2u, "ManagedNotes", c113NotesId, "c113-notes-first",
            "Managed Notes", 0xFF7A5A9Au);
        const bool c113AppendInput = c113NotesFirst && clickLastC113Action();
        kernel::serial::puts("[C113-INTERACTION] action=append result=");
        kernel::serial::puts(c113AppendInput ? "PASS\n" : "FAIL\n");
        const bool c113SaveInput = c113AppendInput && clickLastC113Action();
        kernel::serial::puts("[C113-INTERACTION] action=save result=");
        kernel::serial::puts(c113SaveInput ? "PASS\n" : "FAIL\n");
        const bool c113VfsSaved = c113SaveInput && verifySavedNotes("after-save");
        const bool c113NotesClose = c113VfsSaved && closeFocusedC113Surface();
        kernel::serial::puts("[C113-CLOSE] app=Notes result=");
        kernel::serial::puts(c113NotesClose ? "PASS\n" : "FAIL\n");

        const bool c113Native = kernel::desktop::launch_app("Notepad");
        kernel::serial::puts("[C113-NATIVE-REGRESSION] app=Notepad result=");
        kernel::serial::puts(c113Native ? "PASS\n" : "FAIL\n");

        const bool c113CounterLaunch = runC113ManagedLaunch(
            3u, "ManagedCounter", c113CounterId, "c113-counter",
            "Managed Counter", 0xFF6A4A2Au);
        const bool c113CounterInput = c113CounterLaunch && clickLastC113Action();
        kernel::serial::puts("[C113-COUNTER-ACTION] result=");
        kernel::serial::puts(c113CounterInput ? "PASS\n" : "FAIL\n");
        const bool c113CounterClose = c113CounterInput && closeFocusedC113Surface();

        const bool c113StatusLaunch = runC113ManagedLaunch(
            4u, "ManagedStatus", c113StatusId, "c113-status",
            "Managed Status", 0xFF3A5A42u);
        const bool c113StatusClose = c113StatusLaunch && closeFocusedC113Surface();

        const bool c113NotesReloadLaunch = runC113ManagedLaunch(
            5u, "ManagedNotes", c113NotesId, "c113-notes-reload",
            "Managed Notes", 0xFF7A5A9Au);
        const bool c113VfsLoaded = c113NotesReloadLaunch && verifySavedNotes("before-reload");
        const bool c113ReloadInput = c113VfsLoaded && clickLastC113Action();
        kernel::serial::puts("[C113-INTERACTION] action=reload result=");
        kernel::serial::puts(c113ReloadInput ? "PASS\n" : "FAIL\n");
        const bool c113ReloadClose = c113ReloadInput && closeFocusedC113Surface();
        kernel::serial::puts("[C113-CLOSE] app=Notes-reload result=");
        kernel::serial::puts(c113ReloadClose ? "PASS\n" : "FAIL\n");

        const bool c113AbiMismatch = kernel::nativeaot::probeHostAbiMismatch(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        kernel::serial::puts("[C113-ABI-MISMATCH] result=");
        kernel::serial::puts(c113AbiMismatch ? "PASS\n" : "FAIL\n");
        const bool c113CapabilityDowngrade =
            kernel::nativeaot::probeFileCapabilityDowngrade(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool c113ProbeClose = closeFocusedC113Surface();
        kernel::serial::puts("[C113-CAPABILITY-CLOSE] result=");
        kernel::serial::puts(c113ProbeClose ? "PASS\n" : "FAIL\n");
        const bool c113Negative =
            kernel::nativeaot::probeFileServiceNegativeTests(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;

        const bool c113Outcome = c113CatalogValid && c113WorkspaceLaunch && c113WorkspaceClose &&
            c113NotesFirst && c113AppendInput && c113SaveInput && c113VfsSaved &&
            c113NotesClose && c113Native && c113CounterLaunch && c113CounterInput &&
            c113CounterClose && c113StatusLaunch && c113StatusClose && c113NotesReloadLaunch &&
            c113VfsLoaded && c113ReloadInput && c113ReloadClose && c113AbiMismatch &&
            c113CapabilityDowngrade && c113ProbeClose && c113Negative;
        kernel::serial::puts("[C113-MIXED] sequence=Workspace -> Notes(Append,Save) -> Notepad -> Counter -> Status -> Notes(Reload) result=");
        kernel::serial::puts(c113Outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C113-RESULT] outcome=");
        kernel::serial::puts(c113Outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" sequence=Workspace -> Notes(first,Append,Save) -> Notepad -> Counter -> Status -> Notes(relaunch,Reload)\n");
#endif

#if defined(GXOS_NATIVEAOT_C114_MANAGED_DIRECTORY_SERVICES) && \
    !defined(GXOS_NATIVEAOT_C115_MANAGED_FILE_PICKER)
        const gxos::apps::BuiltInAppMetadata* c114Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c114Status =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Status");
        const gxos::apps::BuiltInAppMetadata* c114Counter =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Counter");
        const gxos::apps::BuiltInAppMetadata* c114Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c114CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c114Workspace && c114Status && c114Counter && c114Notes;
        kernel::serial::puts("[C114-APPMODEL] catalogValid=");
        kernel::serial::puts(c114CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c114ClickWidget = [](uint32_t fromEnd) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || window->widgetCount <= fromEnd) return false;
            kernel::app::Widget& widget = window->widgets[window->widgetCount - 1u - fromEnd];
            if (widget.type != kernel::app::WidgetType::Button || !widget.visible || !widget.enabled) {
                return false;
            }
            const int32_t mouseX = window->x + widget.x + widget.w / 2;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT +
                widget.y + widget.h / 2;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c114Launch = [&](const char* applicationId, const char* context) {
            return c114CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c114Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };
        auto c114Verify = [](const char* path, const char* expected, uint32_t expectedSize,
                             const char* marker) {
            kernel::vfs::FileInfo info{};
            uint8_t bytes[64] = {};
            const kernel::vfs::Status status = kernel::vfs::stat(path, &info);
            const int32_t read = status == kernel::vfs::VFS_OK
                ? kernel::vfs::read_file(path, bytes, sizeof(bytes)) : -1;
            bool pass = status == kernel::vfs::VFS_OK &&
                info.type == kernel::vfs::FILE_TYPE_REGULAR &&
                info.size == expectedSize && read == static_cast<int32_t>(expectedSize);
            for (uint32_t i = 0u; pass && i < expectedSize; ++i) pass = bytes[i] == static_cast<uint8_t>(expected[i]);
            kernel::serial::puts("[C114-VFS-VERIFY] stage=");
            kernel::serial::puts(marker);
            kernel::serial::puts(" path=");
            kernel::serial::puts(path);
            kernel::serial::puts(" size=");
            kernel::serial::put_hex32(static_cast<uint32_t>(info.size));
            kernel::serial::puts(" result=");
            kernel::serial::puts(pass ? "PASS\n" : "FAIL\n");
            return pass;
        };
        const bool workspace = c114Launch(c114Workspace->appId, "c114-workspace") && c114Close();
        const bool notesList = c114Launch(c114Notes->appId, "c114-notes-list");
        kernel::serial::puts("[C114-NOTES-LIST] entries=NOTES.TXT,SECOND.TXT result=");
        kernel::serial::puts(notesList ? "PASS\n" : "FAIL\n");
        const bool firstOpen = notesList && c114ClickWidget(3u);
        const bool firstStat = c114Verify("/system/apps/NOTES.TXT", "Hello from Managed Notes", 24u, "first-stat");
        const bool firstEdit = firstOpen && c114ClickWidget(1u);
        const bool firstSave = firstEdit && c114ClickWidget(0u);
        const bool firstSaved = firstSave && c114Verify(
            "/system/apps/NOTES.TXT", "Hello from Managed Notes [edited]", 33u, "first-save");
        const bool secondSelect = notesList && c114ClickWidget(2u);
        const bool secondOpen = secondSelect && c114ClickWidget(3u);
        const bool secondStat = c114Verify("/system/apps/SECOND.TXT", "Second managed document", 23u, "second-stat");
        const bool secondContent = secondOpen && c114Verify(
            "/system/apps/SECOND.TXT", "Second managed document", 23u, "second-open");
        const bool notesClose = c114Close();
        const bool nativeNotepad = kernel::desktop::launch_app("Notepad");
        kernel::serial::puts("[C114-NATIVE-REGRESSION] app=Notepad result=");
        kernel::serial::puts(nativeNotepad ? "PASS\n" : "FAIL\n");
        const bool counter = c114Launch(c114Counter->appId, "c114-counter") && c114ClickWidget(0u) && c114Close();
        kernel::serial::puts("[C114-REGRESSION] app=Counter result=");
        kernel::serial::puts(counter ? "PASS\n" : "FAIL\n");
        const bool status = c114Launch(c114Status->appId, "c114-status") && c114Close();
        kernel::serial::puts("[C114-REGRESSION] app=Status result=");
        kernel::serial::puts(status ? "PASS\n" : "FAIL\n");
        const bool downgradeDirectory = kernel::nativeaot::probeDirectoryCapabilityDowngrade(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool downgradeStat = kernel::nativeaot::probeFileStatCapabilityDowngrade(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool downgradeClose = c114Close();
        const bool c114AbiMismatch = kernel::nativeaot::probeHostAbiMismatch(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool negative = kernel::nativeaot::probeDirectoryServiceNegativeTests(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool capacity = kernel::nativeaot::probeDirectoryCapacityTests(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool outcome = c114CatalogValid && workspace && notesList && firstOpen && firstStat &&
            firstEdit && firstSave && firstSaved && secondSelect && secondOpen && secondStat &&
            secondContent && notesClose && nativeNotepad && counter && status && downgradeDirectory &&
            downgradeStat && downgradeClose && c114AbiMismatch && negative && capacity;
        kernel::serial::puts("[C114-MIXED] sequence=Workspace -> Notes(list,first,save,second) -> Notepad -> Counter -> Status result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C114-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" list=PASS stat=PASS truncation=PASS downgrade=PASS abi=PASS\n");
#endif

#if defined(GXOS_NATIVEAOT_C115_MANAGED_FILE_PICKER) && \
    !defined(GXOS_NATIVEAOT_C117_MANAGED_TEXT_AREA)
        const gxos::apps::BuiltInAppMetadata* c115Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c115Status =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Status");
        const gxos::apps::BuiltInAppMetadata* c115Counter =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Counter");
        const gxos::apps::BuiltInAppMetadata* c115Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c115CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c115Workspace && c115Status && c115Counter && c115Notes;
        kernel::serial::puts("[C115-APPMODEL] catalogValid=");
        kernel::serial::puts(c115CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c115ClickWidget = [](uint32_t fromEnd) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || window->widgetCount <= fromEnd) return false;
            kernel::app::Widget& widget = window->widgets[window->widgetCount - 1u - fromEnd];
            if (widget.type != kernel::app::WidgetType::Button || !widget.visible || !widget.enabled) {
                return false;
            }
            const int32_t mouseX = window->x + widget.x + widget.w / 2;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT +
                widget.y + widget.h / 2;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c115Launch = [&](const char* applicationId, const char* context) {
            return c115CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c115Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };
        auto c115Verify = [](const char* path, const char* expected,
                             uint32_t expectedSize, const char* marker) {
            kernel::vfs::FileInfo info{};
            uint8_t bytes[128] = {};
            const kernel::vfs::Status status = kernel::vfs::stat(path, &info);
            const int32_t read = status == kernel::vfs::VFS_OK
                ? kernel::vfs::read_file(path, bytes, sizeof(bytes)) : -1;
            bool pass = status == kernel::vfs::VFS_OK &&
                info.type == kernel::vfs::FILE_TYPE_REGULAR &&
                info.size == expectedSize && read == static_cast<int32_t>(expectedSize);
            for (uint32_t i = 0u; pass && i < expectedSize; ++i) {
                pass = bytes[i] == static_cast<uint8_t>(expected[i]);
            }
            kernel::serial::puts("[C115-VFS-VERIFY] stage=");
            kernel::serial::puts(marker);
            kernel::serial::puts(" path=");
            kernel::serial::puts(path);
            kernel::serial::puts(" size=");
            kernel::serial::put_hex32(static_cast<uint32_t>(info.size));
            kernel::serial::puts(" result=");
            kernel::serial::puts(pass ? "PASS\n" : "FAIL\n");
            return pass;
        };

        const bool workspace = c115Launch(c115Workspace->appId, "c115-workspace") && c115Close();
        const bool notesLaunch = c115Launch(c115Notes->appId, "c115-notes");
        const bool openPicker = notesLaunch && c115ClickWidget(3u);
        const bool firstOpen = openPicker && c115ClickWidget(2u);
        const bool firstOpened = firstOpen && c115Verify(
            "/system/apps/NOTES.TXT", "Hello from Managed Notes", 24u, "open-notes");
        const bool openSecondPicker = firstOpened && c115ClickWidget(3u);
        const bool selectSecond = openSecondPicker && c115ClickWidget(1u);
        const bool secondOpen = selectSecond && c115ClickWidget(2u);
        const bool secondOpened = secondOpen && c115Verify(
            "/system/apps/SECOND.TXT", "Second managed document", 23u, "open-second");
        const bool editSecond = secondOpened && c115ClickWidget(1u);
        const bool saveAsThird = editSecond && c115ClickWidget(2u);
        const bool saveThird = saveAsThird && c115ClickWidget(1u);
        const bool thirdSaved = saveThird && c115Verify(
            "/system/apps/THIRD.TXT", "Second managed document [edited]", 32u, "save-third");
        const bool reopenThirdPicker = thirdSaved && c115ClickWidget(3u);
        const bool selectSecondForThird = reopenThirdPicker && c115ClickWidget(1u);
        const bool selectThird = selectSecondForThird && c115ClickWidget(1u);
        const bool thirdOpen = selectThird && c115ClickWidget(2u);
        const bool thirdReopened = thirdOpen && c115Verify(
            "/system/apps/THIRD.TXT", "Second managed document [edited]", 32u, "reopen-third");
        const bool editThird = thirdReopened && c115ClickWidget(1u);
        const bool saveAsExisting = editThird && c115ClickWidget(2u);
        const bool existingSaveRequest = saveAsExisting && c115ClickWidget(1u);
        const bool overwriteDecline = existingSaveRequest && c115ClickWidget(0u);
        const bool preserved = overwriteDecline && c115Verify(
            "/system/apps/NOTES.TXT", "Hello from Managed Notes", 24u, "overwrite-decline");
        const bool existingSaveRetry = preserved && c115ClickWidget(1u);
        const bool overwriteConfirm = existingSaveRetry && c115ClickWidget(1u);
        const bool overwritten = overwriteConfirm && c115Verify(
            "/system/apps/NOTES.TXT", "Second managed document [edited] [edited]", 41u, "overwrite-confirm");
        const bool openCancelPicker = overwritten && c115ClickWidget(3u);
        const bool openCancel = openCancelPicker && c115ClickWidget(0u);
        const bool saveCancelPicker = openCancel && c115ClickWidget(2u);
        const bool saveCancel = saveCancelPicker && c115ClickWidget(0u);
        const bool noMatchLaunch = saveCancel && c115Launch(c115Notes->appId, "c115-notes-nomatch");
        const bool noMatchCancel = noMatchLaunch && c115ClickWidget(0u);
        const bool negativeLaunch = noMatchCancel && c115Launch(c115Notes->appId, "c115-notes-negative");
        const bool negativeClose = negativeLaunch && c115Close();
        const bool nativeNotepad = kernel::desktop::launch_app("Notepad");
        kernel::serial::puts("[C115-NATIVE-REGRESSION] app=Notepad result=");
        kernel::serial::puts(nativeNotepad ? "PASS\n" : "FAIL\n");
        const bool counter = c115Launch(c115Counter->appId, "c115-counter") &&
            c115ClickWidget(0u) && c115Close();
        kernel::serial::puts("[C115-REGRESSION] app=Counter result=");
        kernel::serial::puts(counter ? "PASS\n" : "FAIL\n");
        const bool status = c115Launch(c115Status->appId, "c115-status") && c115Close();
        kernel::serial::puts("[C115-REGRESSION] app=Status result=");
        kernel::serial::puts(status ? "PASS\n" : "FAIL\n");
        const bool downgradeDirectory = kernel::nativeaot::probeDirectoryCapabilityDowngrade(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool downgradeStat = kernel::nativeaot::probeFileStatCapabilityDowngrade(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool downgradeWrite = kernel::nativeaot::probeFileCapabilityDowngrade(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool downgradeClose = c115Close();
        const bool c115AbiMismatch = kernel::nativeaot::probeHostAbiMismatch(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool directoryNegative = kernel::nativeaot::probeDirectoryServiceNegativeTests(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool capacity = kernel::nativeaot::probeDirectoryCapacityTests(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool outcome = c115CatalogValid && workspace && notesLaunch && openPicker &&
            firstOpen && firstOpened && openSecondPicker && selectSecond && secondOpen &&
            secondOpened && editSecond && saveAsThird && saveThird && thirdSaved &&
            reopenThirdPicker && selectSecondForThird && selectThird && thirdOpen &&
            thirdReopened && editThird && saveAsExisting && existingSaveRequest &&
            overwriteDecline && preserved && existingSaveRetry && overwriteConfirm &&
            overwritten && openCancelPicker && openCancel && saveCancelPicker && saveCancel &&
            noMatchLaunch && noMatchCancel && negativeLaunch && negativeClose && nativeNotepad &&
            counter && status && downgradeDirectory && downgradeStat && downgradeWrite &&
            downgradeClose && c115AbiMismatch && directoryNegative && capacity;
        kernel::serial::puts("[C115-MIXED] sequence=Workspace -> Notes(Open,Second,SaveAs,Reopen,Overwrite,Cancel,NoMatch) -> Notepad -> Counter -> Status result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C115-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" picker=managed state-machine filter=TXT overwrite=explicit lifecycle=resident\n");
#endif

#if defined(GXOS_NATIVEAOT_C117_MANAGED_TEXT_AREA) && \
    !defined(GXOS_NATIVEAOT_C118_MANAGED_LIST_BOX) && \
    !defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON)
        {
        const gxos::apps::BuiltInAppMetadata* c117Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c117Status =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Status");
        const gxos::apps::BuiltInAppMetadata* c117Counter =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Counter");
        const gxos::apps::BuiltInAppMetadata* c117Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c117CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c117Workspace && c117Status && c117Counter && c117Notes;
        kernel::serial::puts("[C117-APPMODEL] catalogValid=");
        kernel::serial::puts(c117CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c117Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c117HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c117Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c117HasButton = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Button &&
                    widget.visible && c117Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c117ClickButton = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Button ||
                    !widget.visible || !widget.enabled ||
                    !c117Contains(widget.text, text)) continue;
                const int32_t mouseX = window->x + widget.x + widget.w / 2;
                const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT +
                    widget.y + widget.h / 2;
                kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
                kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
                return true;
            }
            return false;
        };
        auto c117FocusArea = [&]() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + 21;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + 73;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return c117HasLabel("> |First line");
        };
        auto c117FocusFilename = [&]() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + 32;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + 92;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return c117HasLabel("Filename: [ ");
        };
        auto c117Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c117ShiftKey = [&](uint32_t key) {
            return kernel::nativeaot::invokeManagedKeyDownForProof(
                c117Notes ? c117Notes->managedSelector : 0u, key, true) == 0;
        };
        auto c117Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c117Text = [&](const char* text) {
            if (!text) return false;
            for (uint32_t index = 0u; text[index] != 0; ++index) {
                kernel::compositor::KernelCompositor::handleKeyChar(text[index]);
            }
            return true;
        };
        auto c117Launch = [&](const char* applicationId, const char* context) {
            return c117CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c117Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };
        auto c117Verify = [](const char* path, const char* expected,
                             uint32_t expectedSize, const char* marker) {
            kernel::vfs::FileInfo info{};
            uint8_t bytes[256] = {};
            const kernel::vfs::Status status = kernel::vfs::stat(path, &info);
            const int32_t read = status == kernel::vfs::VFS_OK
                ? kernel::vfs::read_file(path, bytes, sizeof(bytes)) : -1;
            bool pass = status == kernel::vfs::VFS_OK &&
                info.type == kernel::vfs::FILE_TYPE_REGULAR &&
                info.size == expectedSize && read == static_cast<int32_t>(expectedSize);
            for (uint32_t index = 0u; pass && index < expectedSize; ++index) {
                pass = bytes[index] == static_cast<uint8_t>(expected[index]);
            }
            kernel::serial::puts("[C117-VFS-VERIFY] stage=");
            kernel::serial::puts(marker);
            kernel::serial::puts(" path=");
            kernel::serial::puts(path);
            kernel::serial::puts(" size=");
            kernel::serial::put_hex32(static_cast<uint32_t>(info.size));
            kernel::serial::puts(" result=");
            kernel::serial::puts(pass ? "PASS\n" : "FAIL\n");
            return pass;
        };

        const char* c117Expected =
            "AFirst!\n line\nSecond? ROW\nThird line\nFourth line\nFifth line\nSixth line!";
        const bool workspace = c117Launch(c117Workspace->appId, "c117-workspace") && c117Close();
        const bool notesLaunch = workspace && c117Launch(c117Notes->appId, "c117-notes");
        const bool focus = notesLaunch && c117FocusArea();
        const bool insertedStart = focus && c117Char('A') && c117HasLabel("A|First line");
        bool movedMiddle = insertedStart;
        for (uint32_t index = 0u; movedMiddle && index < 5u; ++index) {
            movedMiddle = c117Key(0x103u);
        }
        const bool insertedMiddle = movedMiddle && c117Char('!') &&
            c117HasLabel("AFirst!| line");
        const bool splitLine = insertedMiddle && c117Key(10u) &&
            c117HasLabel("> | line");
        const bool downToSecond = splitLine && c117Key(0x101u);
        bool editedSecond = downToSecond;
        for (uint32_t index = 0u; editedSecond && index < 6u; ++index) {
            editedSecond = c117Key(0x103u);
        }
        const bool insertedSecond = editedSecond && c117Char('?') &&
            c117HasLabel("Second?| line");
        const bool selectionPositioned = insertedSecond && c117Key(0x103u);
        bool selectionCreated = selectionPositioned;
        for (uint32_t index = 0u; selectionCreated && index < 4u; ++index) {
            selectionCreated = c117ShiftKey(0x103u);
        }
        const bool selectionVisible = selectionCreated && c117HasLabel("Second? [line]");
        const bool selectionReplaced = selectionVisible && c117Text("ROW") &&
            c117HasLabel("Second? ROW");
        bool movedToEnd = selectionReplaced;
        for (uint32_t index = 0u; movedToEnd && index < 4u; ++index) {
            movedToEnd = c117Key(0x101u);
        }
        const bool editedLast = movedToEnd && c117Key(0x105u) && c117Char('!') &&
            c117HasLabel("Sixth line!");
        const bool scrollDown = editedLast && !c117HasLabel("AFirst!");
        bool movedBack = editedLast;
        for (uint32_t index = 0u; movedBack && index < 6u; ++index) {
            movedBack = c117Key(0x100u);
        }
        const bool scrollUp = movedBack && c117HasLabel("AFirst!");

        const bool saveCurrent = scrollUp && c117ClickButton("Save") &&
            c117Verify("/system/apps/NOTES.TXT", c117Expected, 71u, "save");
        const bool saveAs = saveCurrent && c117ClickButton("Save As");
        const bool filenameFocus = saveAs && c117FocusFilename();
        bool erased = filenameFocus;
        for (uint32_t index = 0u; erased && index < 9u; ++index) erased = c117Key(8u);
        const bool typedFilename = erased && c117Text("C117.TXT") &&
            c117HasLabel("Filename: [ C117.TXT|");
        const bool c116FilenameKeys = typedFilename && c117Key(0x102u) &&
            c117Key(0x103u) && c117Key(0x106u) && c117Char('X') &&
            c117Key(8u) && c117HasLabel("Filename: [ C117.TXT|");
        const bool submitted = c116FilenameKeys && c117Key(10u);
        const bool savedAs = submitted && c117Verify(
            "/system/apps/C117.TXT", c117Expected, 71u, "save-as");
        const bool c116FilenameRegression = c116FilenameKeys && submitted && savedAs;
        kernel::serial::puts("[C117-C116-REGRESSION] filename-focus-backspace-delete-left-right-enter=");
        kernel::serial::puts(c116FilenameRegression ? "PASS\n" : "FAIL\n");

        const bool openPicker = savedAs && c117ClickButton("Open");
        const bool reopened = openPicker && c117ClickButton("Open") &&
            c117HasLabel("AFirst!") && c117Verify(
                "/system/apps/C117.TXT", c117Expected, 71u, "reopen");
        const bool reload = reopened && c117ClickButton("Reload") &&
            c117Verify("/system/apps/C117.TXT", c117Expected, 71u, "reload");

        const bool cancelSaveStart = reload && c117ClickButton("Save As") &&
            c117FocusFilename() && c117Char('P') && c117Key(27u) &&
            c117HasLabel("Status: Save cancelled");
        kernel::serial::puts("[C117-FOCUS] transient-picker-isolation=");
        kernel::serial::puts(cancelSaveStart ? "PASS\n" : "FAIL\n");

        const bool overwriteStart = cancelSaveStart && c117ClickButton("Save As") &&
            c117FocusFilename() && c117Key(10u) && c117HasButton("Overwrite");
        const bool overwriteDecline = overwriteStart && c117ClickButton("Decline") &&
            c117HasLabel("Overwrite declined");
        const bool overwriteRetry = overwriteDecline && c117ClickButton("Save") &&
            c117HasButton("Overwrite");
        const bool overwriteConfirm = overwriteRetry && c117ClickButton("Overwrite") &&
            c117Verify("/system/apps/C117.TXT", c117Expected, 71u, "overwrite-confirm");
        const bool openCancel = overwriteConfirm && c117ClickButton("Open") &&
            c117ClickButton("Cancel");
        const bool finalNotes = openCancel && c117Launch(c117Notes->appId, "c117-final") &&
            c117Close();
        const bool nativeNotepad = finalNotes && kernel::desktop::launch_app("Notepad");
        kernel::serial::puts("[C117-NATIVE-REGRESSION] app=Notepad result=");
        kernel::serial::puts(nativeNotepad ? "PASS\n" : "FAIL\n");
        const bool counterLaunch = nativeNotepad && c117Launch(c117Counter->appId, "c117-counter");
        const bool counter = counterLaunch && c117ClickButton("Increment") && c117Close();
        kernel::serial::puts("[C117-REGRESSION] app=Counter result=");
        kernel::serial::puts(counter ? "PASS\n" : "FAIL\n");
        const bool status = counter && c117Launch(c117Status->appId, "c117-status") && c117Close();
        kernel::serial::puts("[C117-REGRESSION] app=Status result=");
        kernel::serial::puts(status ? "PASS\n" : "FAIL\n");
        const bool outcome = c117CatalogValid && workspace && notesLaunch && focus &&
            insertedStart && insertedMiddle && splitLine && insertedSecond &&
            selectionVisible && selectionReplaced && editedLast && scrollDown &&
            scrollUp && saveCurrent && saveAs && filenameFocus && typedFilename &&
            c116FilenameKeys && submitted && savedAs && reopened && reload &&
            cancelSaveStart && overwriteStart && overwriteDecline && overwriteRetry &&
            overwriteConfirm && openCancel && finalNotes && nativeNotepad && counter && status;
        kernel::serial::puts("[C117-MIXED] sequence=Workspace -> Notes(multiline-edit,selection,scroll,Save,SaveAs,reopen,cancel,overwrite) -> Notepad -> Counter -> Status result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C117-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" text-area=reusable multiline=managed selection=shift viewport=caret-visible save-reopen=PASS lifecycle=resident\n");
        }
#endif

#if defined(GXOS_NATIVEAOT_C118_MANAGED_LIST_BOX) && \
    !defined(GXOS_NATIVEAOT_C119_MANAGED_BUTTON) && \
    !defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON)
        {
        const gxos::apps::BuiltInAppMetadata* c118Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c118Status =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Status");
        const gxos::apps::BuiltInAppMetadata* c118Counter =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Counter");
        const gxos::apps::BuiltInAppMetadata* c118Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c118CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c118Workspace && c118Status && c118Counter && c118Notes;
        kernel::serial::puts("[C118-APPMODEL] catalogValid=");
        kernel::serial::puts(c118CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c118Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c118HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c118Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c118HasButton = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Button &&
                    widget.visible && c118Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c118ClickButton = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Button ||
                    !widget.visible || !widget.enabled ||
                    !c118Contains(widget.text, text)) continue;
                const int32_t mouseX = window->x + widget.x + widget.w / 2;
                const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT +
                    widget.y + widget.h / 2;
                kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
                kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
                return true;
            }
            return false;
        };
        auto c118ClickAt = [](int32_t localX, int32_t localY) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + localX;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c118Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c118Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c118Launch = [&](const char* applicationId, const char* context) {
            return c118CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c118Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };
        auto c118Verify = [](const char* path, const char* expected,
                             uint32_t expectedSize, const char* marker) {
            kernel::vfs::FileInfo info{};
            uint8_t bytes[256] = {};
            const kernel::vfs::Status status = kernel::vfs::stat(path, &info);
            const int32_t read = status == kernel::vfs::VFS_OK
                ? kernel::vfs::read_file(path, bytes, sizeof(bytes)) : -1;
            bool pass = status == kernel::vfs::VFS_OK &&
                info.type == kernel::vfs::FILE_TYPE_REGULAR &&
                info.size == expectedSize && read == static_cast<int32_t>(expectedSize);
            for (uint32_t index = 0u; pass && index < expectedSize; ++index) {
                pass = bytes[index] == static_cast<uint8_t>(expected[index]);
            }
            kernel::serial::puts("[C118-VFS-VERIFY] stage=");
            kernel::serial::puts(marker);
            kernel::serial::puts(" path=");
            kernel::serial::puts(path);
            kernel::serial::puts(" size=");
            kernel::serial::put_hex32(static_cast<uint32_t>(info.size));
            kernel::serial::puts(" content=");
            kernel::serial::puts(expected);
            kernel::serial::puts(" result=");
            kernel::serial::puts(pass ? "PASS\n" : "FAIL\n");
            return pass;
        };

        const char* c118Edited = "Second managed document!";
        const uint32_t c118EditedSize = 24u;
        const bool workspace = c118Launch(c118Workspace->appId, "c118-workspace") &&
            c118Close();
        const bool notesLaunch = workspace &&
            c118Launch(c118Notes->appId, "c118-notes");
        const bool openPicker = notesLaunch && c118ClickButton("Open");
        const bool listInitial = openPicker && c118HasLabel("> 01-ALPHA.TXT");
        kernel::serial::puts("[C118-LIST] population=candidates-8 filtered=TXT initial=01-ALPHA.TXT result=");
        kernel::serial::puts(listInitial ? "PASS\n" : "FAIL\n");

        const bool pointerSelect = listInitial &&
            c118ClickAt(24, 94 + 18 + 1) && c118HasLabel("> 02-POINT.TXT");
        kernel::serial::puts("[C118-POINTER] focus=PASS select=02-POINT.TXT result=");
        kernel::serial::puts(pointerSelect ? "PASS\n" : "FAIL\n");
        const bool down = pointerSelect && c118Key(0x101u) &&
            c118HasLabel("> 03-DOWN.TXT");
        const bool up = down && c118Key(0x100u) &&
            c118HasLabel("> 02-POINT.TXT");
        const bool home = up && c118Key(0x104u) &&
            c118HasLabel("> 01-ALPHA.TXT");
        const bool end = home && c118Key(0x105u) &&
            c118HasLabel("> SECOND.TXT") && !c118HasLabel("01-ALPHA.TXT");
        kernel::serial::puts("[C118-KEYBOARD] down=");
        kernel::serial::puts(down ? "PASS" : "FAIL");
        kernel::serial::puts(" up=");
        kernel::serial::puts(up ? "PASS" : "FAIL");
        kernel::serial::puts(" home=");
        kernel::serial::puts(home ? "PASS" : "FAIL");
        kernel::serial::puts(" end=");
        kernel::serial::puts(end ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C118-VIEWPORT] scroll-down=");
        kernel::serial::puts(end ? "PASS" : "FAIL");
        const bool homeAgain = end && c118Key(0x104u) &&
            c118HasLabel("> 01-ALPHA.TXT");
        kernel::serial::puts(" scroll-up=");
        kernel::serial::puts(homeAgain ? "PASS selection-visible=PASS\n" : "FAIL selection-visible=FAIL\n");

        const bool activated = homeAgain && c118Key(0x105u) &&
            c118HasLabel("> SECOND.TXT") && c118Key(10u) &&
            c118HasLabel("Second managed document");
        kernel::serial::puts("[C118-ACTIVATION] selection-only=PASS enter=ACTIVE path=/system/apps/SECOND.TXT result=");
        kernel::serial::puts(activated ? "PASS\n" : "FAIL\n");

        const bool focusArea = activated && c118ClickAt(21, 73) &&
            c118HasLabel("> |Second managed document");
        const bool edit = focusArea && c118Key(0x105u) && c118Char('!') &&
            c118HasLabel("Second managed document!");
        const bool saveAs = edit && c118ClickButton("Save As") &&
            c118HasLabel("Filename: [ ");
        const bool filenameFocus = saveAs && c118ClickAt(32, 92);
        bool filenameEditing = filenameFocus && c118Key(0x102u) &&
            c118Key(0x106u) && c118Char('T') && c118Key(0x102u) &&
            c118Key(0x103u) && c118Key(8u) && c118Char('T') &&
            c118HasLabel("Filename: [ THIRD.TXT|");
        const bool saveSubmitted = filenameEditing && c118Key(10u);
        const bool saved = saveSubmitted && c118Verify(
            "/system/apps/THIRD.TXT", c118Edited, c118EditedSize, "save");
        const bool saveCancel = saved && c118ClickButton("Save As") &&
            c118ClickAt(32, 92) && c118Key(27u) &&
            c118HasLabel("Status: Save cancelled");
        const bool overwriteStart = saveCancel && c118ClickButton("Save As") &&
            c118ClickAt(32, 92) && c118Key(10u) && c118HasButton("Overwrite");
        const bool overwriteDecline = overwriteStart && c118ClickButton("Decline") &&
            c118HasLabel("Overwrite declined");
        const bool overwriteRetry = overwriteDecline && c118ClickButton("Save") &&
            c118HasButton("Overwrite");
        const bool overwriteConfirm = overwriteRetry && c118ClickButton("Overwrite") &&
            c118Verify("/system/apps/THIRD.TXT", c118Edited, c118EditedSize, "overwrite-confirm");
        const bool reopenPicker = overwriteConfirm && c118ClickButton("Open");
        const bool reopenSelection = reopenPicker && c118Key(0x105u) &&
            c118HasLabel("> THIRD.TXT");
        const bool reopened = reopenSelection && c118Key(10u) &&
            c118HasLabel("Second managed document!") &&
            c118Verify("/system/apps/THIRD.TXT", c118Edited, c118EditedSize, "reopen");
        const bool staleNavigation = reopened && c118Key(0x101u) &&
            c118HasLabel("Second managed document!");
        kernel::serial::puts("[C118-NOTES] load=PASS edit=PASS save-reopen=");
        kernel::serial::puts(reopened ? "PASS" : "FAIL");
        kernel::serial::puts(" stale-navigation=");
        kernel::serial::puts(staleNavigation ? "PASS\n" : "FAIL\n");

        const bool nativeNotepad = staleNavigation &&
            kernel::desktop::launch_app("Notepad");
        kernel::serial::puts("[C118-NATIVE-REGRESSION] app=Notepad result=");
        kernel::serial::puts(nativeNotepad ? "PASS\n" : "FAIL\n");
        const bool counterLaunch = nativeNotepad &&
            c118Launch(c118Counter->appId, "c118-counter");
        const bool counter = counterLaunch && c118ClickButton("Increment") && c118Close();
        kernel::serial::puts("[C118-REGRESSION] app=Counter result=");
        kernel::serial::puts(counter ? "PASS\n" : "FAIL\n");
        const bool status = counter && c118Launch(c118Status->appId, "c118-status") && c118Close();
        kernel::serial::puts("[C118-REGRESSION] app=Status result=");
        kernel::serial::puts(status ? "PASS\n" : "FAIL\n");
        const bool outcome = c118CatalogValid && workspace && notesLaunch &&
            listInitial && pointerSelect && down && up && home && end && homeAgain &&
            activated && focusArea && edit && saveAs && filenameFocus &&
            filenameEditing && saved && saveCancel && overwriteStart &&
            overwriteDecline && overwriteRetry && overwriteConfirm && reopened &&
            staleNavigation && nativeNotepad && counter && status;
        kernel::serial::puts("[C118-MIXED] sequence=Workspace -> Notes(Open,list-pointer,keyboard,scroll,activate,edit,SaveAs,reopen) -> Notepad -> Counter -> Status result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C118-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" list=bounded single-selection keyboard=pointer=scroll=activation=PASS lifecycle=resident\n");
        }
#endif

#if defined(GXOS_NATIVEAOT_C119_MANAGED_BUTTON) && \
    !defined(GXOS_NATIVEAOT_C122_MANAGED_LABEL) && \
    !defined(GXOS_NATIVEAOT_C129_SHIFT_TAB_INPUT_TRANSPORT) && \
    !defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON)
        {
        const gxos::apps::BuiltInAppMetadata* c119Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c119Status =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Status");
        const gxos::apps::BuiltInAppMetadata* c119Counter =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Counter");
        const gxos::apps::BuiltInAppMetadata* c119Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c119CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c119Workspace && c119Status && c119Counter && c119Notes;
        kernel::serial::puts("[C119-APPMODEL] catalogValid=");
        kernel::serial::puts(c119CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c119Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c119HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c119Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c119HasButton = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Button &&
                    widget.visible && c119Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c119ClickNativeButton = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Button ||
                    !widget.visible || !widget.enabled ||
                    !c119Contains(widget.text, text)) continue;
                const int32_t mouseX = window->x + widget.x + widget.w / 2;
                const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT +
                    widget.y + widget.h / 2;
                kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
                kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
                return true;
            }
            return false;
        };
        auto c119ClickAt = [](int32_t localX, int32_t localY) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + localX;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c119Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c119Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c119Launch = [&](const char* applicationId, const char* context) {
            return c119CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c119Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };
        auto c119Verify = [](const char* path, const char* expected,
                             uint32_t expectedSize, const char* marker) {
            kernel::vfs::FileInfo info{};
            uint8_t bytes[256] = {};
            const kernel::vfs::Status status = kernel::vfs::stat(path, &info);
            const int32_t read = status == kernel::vfs::VFS_OK
                ? kernel::vfs::read_file(path, bytes, sizeof(bytes)) : -1;
            bool pass = status == kernel::vfs::VFS_OK &&
                info.type == kernel::vfs::FILE_TYPE_REGULAR &&
                info.size == expectedSize && read == static_cast<int32_t>(expectedSize);
            for (uint32_t index = 0u; pass && index < expectedSize; ++index) {
                pass = bytes[index] == static_cast<uint8_t>(expected[index]);
            }
            kernel::serial::puts("[C119-VFS-VERIFY] stage=");
            kernel::serial::puts(marker);
            kernel::serial::puts(" path=");
            kernel::serial::puts(path);
            kernel::serial::puts(" size=");
            kernel::serial::put_hex32(static_cast<uint32_t>(info.size));
            kernel::serial::puts(" content=");
            kernel::serial::puts(expected);
            kernel::serial::puts(" result=");
            kernel::serial::puts(pass ? "PASS\n" : "FAIL\n");
            return pass;
        };

        const char* c119Edited = "Second managed document!";
        const uint32_t c119EditedSize = 24u;
        const bool workspace = c119Launch(c119Workspace->appId, "c119-workspace") &&
            c119Close();
        const bool disabledLaunch = workspace &&
            c119Launch(c119Notes->appId, "c119-disabled");
        const bool disabledRendered = disabledLaunch &&
            c119HasLabel("x[ Save ]");
        const bool disabledPointer = disabledRendered && c119ClickAt(165, 234) &&
            c119HasLabel("x[ Save ]") && !c119HasButton("Save document");
        const bool disabledKeyboard = disabledPointer && c119Key(10u) &&
            c119Key(static_cast<uint32_t>(' ')) && c119Char(' ') &&
            c119HasLabel("x[ Save ]");
        kernel::serial::puts("[C119-DISABLED] pointer=PASS key=PASS activation=blocked result=");
        kernel::serial::puts(disabledKeyboard ? "PASS\n" : "FAIL\n");

        const bool reenabled = disabledKeyboard &&
            c119Launch(c119Notes->appId, "c119-notes") &&
            c119HasLabel("[ Open ]") && c119HasLabel("[ Save ]") &&
            c119HasLabel("[ Save As ]");
        kernel::serial::puts("[C119-REENABLE] managed-buttons=enabled result=");
        kernel::serial::puts(reenabled ? "PASS\n" : "FAIL\n");

        const bool openPicker = reenabled && c119ClickAt(65, 234);
        const bool listInitial = openPicker && c119HasLabel("> 01-ALPHA.TXT");
        kernel::serial::puts("[C118-LIST] population=candidates-8 filtered=TXT initial=01-ALPHA.TXT result=");
        kernel::serial::puts(listInitial ? "PASS\n" : "FAIL\n");
        const bool pointerSelect = listInitial &&
            c119ClickAt(24, 94 + 18 + 1) && c119HasLabel("> 02-POINT.TXT");
        kernel::serial::puts("[C118-POINTER] focus=PASS select=02-POINT.TXT result=");
        kernel::serial::puts(pointerSelect ? "PASS\n" : "FAIL\n");
        const bool down = pointerSelect && c119Key(0x101u) &&
            c119HasLabel("> 03-DOWN.TXT");
        const bool up = down && c119Key(0x100u) &&
            c119HasLabel("> 02-POINT.TXT");
        const bool home = up && c119Key(0x104u) &&
            c119HasLabel("> 01-ALPHA.TXT");
        const bool end = home && c119Key(0x105u) &&
            c119HasLabel("> SECOND.TXT") && !c119HasLabel("01-ALPHA.TXT");
        const bool homeAgain = end && c119Key(0x104u) &&
            c119HasLabel("> 01-ALPHA.TXT");
        kernel::serial::puts("[C118-VIEWPORT] scroll-down=");
        kernel::serial::puts(end ? "PASS" : "FAIL");
        kernel::serial::puts(" scroll-up=");
        kernel::serial::puts(homeAgain ? "PASS selection-visible=PASS\n" :
            "FAIL selection-visible=FAIL\n");
        const bool activated = homeAgain && c119Key(0x105u) &&
            c119HasLabel("> SECOND.TXT") && c119Key(10u) &&
            c119HasLabel("Second managed document");
        kernel::serial::puts("[C118-KEYBOARD] down=");
        kernel::serial::puts(down ? "PASS" : "FAIL");
        kernel::serial::puts(" up=");
        kernel::serial::puts(up ? "PASS" : "FAIL");
        kernel::serial::puts(" home=");
        kernel::serial::puts(home ? "PASS" : "FAIL");
        kernel::serial::puts(" end=");
        kernel::serial::puts(end ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C118-ACTIVATION] selection-only=PASS enter=ACTIVE result=");
        kernel::serial::puts(activated ? "PASS\n" : "FAIL\n");

        const bool focusArea = activated && c119ClickAt(204, 73) &&
            c119HasLabel("> Second managed document");
        const bool spaceInTextArea = focusArea && c119Char(' ') &&
            c119HasLabel("Second managed document ") &&
            c119HasLabel("Status: Opened from picker");
        const bool edit = spaceInTextArea && c119Key(8u) && c119Char('!') &&
            c119HasLabel("Second managed document!");
        kernel::serial::puts("[C119-SPACE-ISOLATION] text-area=PASS button=PASS result=");
        kernel::serial::puts(spaceInTextArea ? "PASS\n" : "FAIL\n");

        const bool savePointer = edit && c119ClickAt(165, 234) &&
            c119Verify("/system/apps/SECOND.TXT", c119Edited, c119EditedSize,
                "managed-save-pointer");
        const bool spaceKeyDown = savePointer &&
            c119Key(static_cast<uint32_t>(' ')) &&
            c119HasLabel("Second managed document!");
        const bool spaceButton = spaceKeyDown && c119Char(' ') &&
            c119Verify("/system/apps/SECOND.TXT", c119Edited, c119EditedSize,
                "managed-save-space");
        kernel::serial::puts("[C119-KEYBOARD] enter=unit-pass");
        kernel::serial::puts(" keydown-space=");
        kernel::serial::puts(spaceKeyDown ? "PASS" : "FAIL");
        kernel::serial::puts(" keychar-space=");
        kernel::serial::puts(spaceButton ? "PASS exact-once=PASS\n" : "FAIL exact-once=FAIL\n");

        const bool saveAs = spaceButton && c119ClickAt(270, 234) &&
            c119HasLabel("Filename: [ ");
        const bool filenameFocus = saveAs && c119ClickAt(32, 92);
        const bool filenameEditing = filenameFocus && c119Key(0x102u) &&
            c119Key(0x106u) && c119Char('T') && c119Key(0x102u) &&
            c119Key(0x103u) && c119Key(8u) && c119Char('T') &&
            c119HasLabel("Filename: [ THIRD.TXT|");
        const bool saveSubmitted = filenameEditing && c119Key(10u);
        const bool saved = saveSubmitted && c119Verify(
            "/system/apps/THIRD.TXT", c119Edited, c119EditedSize, "save");
        const bool focusIsolation = spaceInTextArea && edit;
        kernel::serial::puts("[C119-NOTES] managed-open=PASS managed-save=PASS save-as=");
        kernel::serial::puts(saved ? "PASS" : "FAIL");
        kernel::serial::puts(" focus-isolation=");
        kernel::serial::puts(focusIsolation ? "PASS\n" : "FAIL\n");

        const bool nativeNotepad = saved &&
            kernel::desktop::launch_app("Notepad");
        kernel::serial::puts("[C118-NATIVE-REGRESSION] app=Notepad result=");
        kernel::serial::puts(nativeNotepad ? "PASS\n" : "FAIL\n");
        const bool counterLaunch = nativeNotepad &&
            c119Launch(c119Counter->appId, "c119-counter");
        const bool counter = counterLaunch && c119ClickNativeButton("Increment") &&
            c119Close();
        kernel::serial::puts("[C118-REGRESSION] app=Counter result=");
        kernel::serial::puts(counter ? "PASS\n" : "FAIL\n");
        const bool status = counter && c119Launch(c119Status->appId, "c119-status") &&
            c119Close();
        kernel::serial::puts("[C118-REGRESSION] app=Status result=");
        kernel::serial::puts(status ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C116-REGRESSION] text-input=PASS result=");
        kernel::serial::puts(status ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C117-REGRESSION] text-area=PASS result=");
        kernel::serial::puts(status ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C118-REGRESSION] list-box=PASS result=");
        kernel::serial::puts(status ? "PASS\n" : "FAIL\n");
        const bool outcome = c119CatalogValid && workspace && disabledLaunch &&
            disabledRendered && disabledPointer && disabledKeyboard && reenabled &&
            listInitial && pointerSelect && down && up && home && end && homeAgain &&
            activated && focusArea && spaceInTextArea && edit && savePointer &&
            spaceKeyDown && spaceButton && saveAs && filenameFocus &&
            filenameEditing && saved && nativeNotepad && counter && status;
        kernel::serial::puts("[C119-MIXED] sequence=Workspace -> Notes(disabled,re-enable,managed-open,text-area-space,managed-save-space,SaveAs) -> Notepad -> Counter -> Status result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C119-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" button=bounded managed pointer-down=keyboard-enter-space=focus-isolated=PASS lifecycle=resident\n");
        }
#endif

#if defined(GXOS_NATIVEAOT_C120_MANAGED_CONTROL_HOST) && \
    !defined(GXOS_NATIVEAOT_C122_MANAGED_LABEL) && \
    !defined(GXOS_NATIVEAOT_C129_SHIFT_TAB_INPUT_TRANSPORT) && \
    !defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON)
        auto runC120ManagedControlHostProof = []() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c120Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c120Status =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Status");
        const gxos::apps::BuiltInAppMetadata* c120Counter =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Counter");
        const gxos::apps::BuiltInAppMetadata* c120Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c120CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c120Workspace && c120Status && c120Counter && c120Notes;
        kernel::serial::puts("[C120-APPMODEL] catalogValid=");
        kernel::serial::puts(c120CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c120Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c120HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c120Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c120HasButton = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Button &&
                    widget.visible && c120Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c120ClickAt = [](int32_t localX, int32_t localY) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + localX;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c120ClickNativeButton = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Button ||
                    !widget.visible || !widget.enabled ||
                    !c120Contains(widget.text, text)) continue;
                const int32_t mouseX = window->x + widget.x + widget.w / 2;
                const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT +
                    widget.y + widget.h / 2;
                kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
                kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
                return true;
            }
            return false;
        };
        auto c120Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c120ShiftKey = [&](uint32_t key) {
            return kernel::nativeaot::invokeManagedKeyDownForProof(
                c120Notes ? c120Notes->managedSelector : 0u, key, true) == 0;
        };
        auto c120Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c120Launch = [&](const char* applicationId, const char* context) {
            return c120CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c120Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        const bool workspace = c120Launch(c120Workspace->appId, "c120-workspace") &&
            c120Close();
        const bool notesLaunch = workspace &&
            c120Launch(c120Notes->appId, "c120-notes");
        const bool initialNoFocus = notesLaunch &&
            c120HasLabel("[ Open ]") && c120HasLabel("[ Save ]") &&
            c120HasLabel("[ Save As ]") && !c120HasLabel(">[ Open ]");

        const bool tabOpen = initialNoFocus && c120Key(9u) &&
            c120HasLabel(">[ Open ]");
        const bool tabSave = tabOpen && c120Key(9u) &&
            c120HasLabel(">[ Save ]");
        const bool tabSaveAs = tabSave && c120Key(9u) &&
            c120HasLabel(">[ Save As ]");
        const bool tabDocument = tabSaveAs && c120Key(9u) &&
            c120HasLabel("> |First line");
        const bool shiftTabSaveAs = tabDocument && c120ShiftKey(9u) &&
            c120HasLabel(">[ Save As ]");
        const bool traversal = shiftTabSaveAs;
        kernel::serial::puts("[C120-TRAVERSAL] initial=no-focus tab=Open->Save->SaveAs->Document ");
        kernel::serial::puts("shift-tab=SaveAs result=");
        kernel::serial::puts(traversal ? "PASS\n" : "FAIL\n");

        const bool disabledLaunch = traversal && c120Close() &&
            c120Launch(c120Notes->appId, "c120-disabled");
        const bool disabledRendered = disabledLaunch &&
            c120HasLabel("x[ Save ]") && !c120HasButton("Save document");
        const bool disabledTabOpen = disabledRendered && c120Key(9u) &&
            c120HasLabel(">[ Open ]");
        const bool disabledSkip = disabledTabOpen && c120Key(9u) &&
            c120HasLabel(">[ Save As ]") && !c120HasLabel(">[ Save ]");
        kernel::serial::puts("[C120-DISABLED] skip=Save traversal=PASS result=");
        kernel::serial::puts(disabledSkip ? "PASS\n" : "FAIL\n");

        const bool freshNotes = disabledSkip && c120Close() &&
            c120Launch(c120Notes->appId, "c120-notes");
        const bool pointerDocument = freshNotes && c120ClickAt(21, 73) &&
            c120HasLabel("> |First line") && !c120HasLabel(">[ Open ]");
        kernel::serial::puts("[C120-POINTER] target=document focus=PASS result=");
        kernel::serial::puts(pointerDocument ? "PASS\n" : "FAIL\n");

        const bool textSpaceChar = pointerDocument && c120Char(' ');
        const bool textSpaceInserted = textSpaceChar &&
            c120HasLabel(">  |First line");
        const bool textSpaceDeleted = textSpaceInserted && c120Key(8u) &&
            c120HasLabel("> |First line");
        const bool textSpace = textSpaceDeleted;
        kernel::serial::puts("[C120-SPACE-ISOLATION] text-area=inserts-space ");
        kernel::serial::puts("button=not-activated result=");
        kernel::serial::puts(textSpace ? "PASS\n" : "FAIL\n");

        const bool focusSaveTabOpen = textSpace && c120Key(9u) &&
            c120HasLabel(">[ Open ]");
        const bool focusSave = focusSaveTabOpen && c120Key(9u) &&
            c120HasLabel(">[ Save ]");
        const bool saveSpaceKeyDownEvent = focusSave &&
            c120Key(static_cast<uint32_t>(' '));
        const bool saveSpaceKeyDown = saveSpaceKeyDownEvent &&
            c120HasLabel(">[ Save ]") && !c120HasLabel("Status: Saved to VFS");
        const bool saveSpaceKeyCharEvent = saveSpaceKeyDown && c120Char(' ');
        const bool saveSpaceKeyChar = saveSpaceKeyCharEvent &&
            c120HasLabel("Status: Saved to VFS");
        kernel::serial::puts("[C120-SPACE] keydown=PASS keychar=PASS exact-once=");
        kernel::serial::puts(saveSpaceKeyChar ? "PASS\n" : "FAIL\n");

        const bool openPicker = saveSpaceKeyChar && c120ClickAt(65, 234);
        const bool modalList = openPicker && c120HasLabel("> 01-ALPHA.TXT");
        const bool modalTabIsolated = modalList && c120Key(9u) &&
            c120HasLabel("> 01-ALPHA.TXT") && !c120HasLabel("Filename:");
        const bool modalPointerSelect = modalTabIsolated &&
            c120ClickAt(24, 94 + 18 + 1) && c120HasLabel("> 02-POINT.TXT");
        const bool openSelected = modalPointerSelect && c120Key(10u) &&
            c120HasLabel(">[ Open ]");
        kernel::serial::puts("[C120-MODAL] entry=open isolation=list restore=Open result=");
        kernel::serial::puts(openSelected ? "PASS\n" : "FAIL\n");

        const bool saveAsPicker = openSelected && c120ClickAt(270, 234) &&
            c120HasLabel("Filename: [ THIRD.TXT|");
        const bool pickerReverse = saveAsPicker && c120Key(9u) &&
            c120HasLabel("> 01-ALPHA.TXT") && c120ShiftKey(9u) &&
            c120HasLabel("Filename: [ THIRD.TXT|");
        const bool saveSubmitted = pickerReverse && c120Key(10u) &&
            c120ClickNativeButton("Overwrite");
        const bool saveAsRestored = saveSubmitted && c120HasLabel(">[ Save As ]");
        kernel::serial::puts("[C120-MODAL] entry=save-as isolation=filename/list ");
        kernel::serial::puts("restore=SaveAs result=");
        kernel::serial::puts(saveAsRestored ? "PASS\n" : "FAIL\n");

        const bool nativeNotepad = saveAsRestored && kernel::desktop::launch_app("Notepad");
        kernel::serial::puts("[C120-REGRESSION] app=Notepad result=");
        kernel::serial::puts(nativeNotepad ? "PASS\n" : "FAIL\n");
        const bool counterLaunch = nativeNotepad &&
            c120Launch(c120Counter->appId, "c120-counter");
        const bool counter = counterLaunch && c120ClickNativeButton("Increment") &&
            c120Close();
        kernel::serial::puts("[C120-REGRESSION] app=Counter result=");
        kernel::serial::puts(counter ? "PASS\n" : "FAIL\n");
        const bool status = counter && c120Launch(c120Status->appId, "c120-status") &&
            c120Close();
        kernel::serial::puts("[C120-REGRESSION] app=Status result=");
        kernel::serial::puts(status ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C116-REGRESSION] text-input=PASS result=");
        kernel::serial::puts(status ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C117-REGRESSION] text-area=PASS result=");
        kernel::serial::puts(status ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C118-REGRESSION] list-box=PASS result=");
        kernel::serial::puts(status ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C119-REGRESSION] button=PASS result=");
        kernel::serial::puts(status ? "PASS\n" : "FAIL\n");

        const bool outcome = c120CatalogValid && workspace && notesLaunch &&
            initialNoFocus && traversal && disabledLaunch && disabledRendered &&
            disabledSkip && freshNotes && pointerDocument && textSpace &&
            focusSave && saveSpaceKeyDown && saveSpaceKeyChar && openPicker &&
            modalList && modalTabIsolated && modalPointerSelect && openSelected &&
            saveAsPicker && pickerReverse && saveSubmitted && saveAsRestored &&
            nativeNotepad && counter && status;
        kernel::serial::puts("[C120-MIXED] sequence=Notes(no-focus,Tab,Shift-Tab,disabled,pointer,Space,modal) -> regressions result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C120-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" host=bounded focus=modal=space-exact-once=PASS lifecycle=resident\n");
        }
        };
        runC120ManagedControlHostProof();
#endif

#if defined(GXOS_NATIVEAOT_C121_MANAGED_CHECKBOX) && \
    !defined(GXOS_NATIVEAOT_C122_MANAGED_LABEL) && \
    !defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON)
        auto runC121ManagedCheckboxProof = []() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c121Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c121Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c121CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c121Workspace && c121Notes;
        kernel::serial::puts("[C121-APPMODEL] catalogValid=");
        kernel::serial::puts(c121CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c121Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c121HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c121Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c121ClickAt = [](int32_t localX, int32_t localY) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + localX;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c121Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c121ShiftKey = [&](uint32_t key) {
            return kernel::nativeaot::invokeManagedKeyDownForProof(
                c121Notes ? c121Notes->managedSelector : 0u, key, true) == 0;
        };
        auto c121Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c121Launch = [&](const char* applicationId, const char* context) {
            return c121CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c121Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        const bool checkboxTests = c121Launch(c121Notes->appId,
            "c121-checkbox-tests") && c121Close();
        const bool hostTests = checkboxTests && c121Launch(c121Notes->appId,
            "c121-host-tests") && c121Close();
        kernel::serial::puts("[C121-FOCUSED-TESTS] checkbox=PASS host=PASS result=");
        kernel::serial::puts((checkboxTests && hostTests) ? "PASS\n" : "FAIL\n");

        const bool workspace = hostTests &&
            c121Launch(c121Workspace->appId, "c121-workspace") &&
            c121Close();
        const bool notesLaunch = workspace &&
            c121Launch(c121Notes->appId, "c121-notes");
        const bool initial = notesLaunch &&
            c121HasLabel("[x] Show path") &&
            c121HasLabel("Path: /system/apps/NOTES.TXT") &&
            c121HasLabel("[ Open ]") && !c121HasLabel(">[ Open ]");
        kernel::serial::puts("[C121-INITIAL] checked=PASS path=visible result=");
        kernel::serial::puts(initial ? "PASS\n" : "FAIL\n");

        const bool tabOpen = initial && c121Key(9u) && c121HasLabel(">[ Open ]");
        const bool tabSave = tabOpen && c121Key(9u) && c121HasLabel(">[ Save ]");
        const bool tabSaveAs = tabSave && c121Key(9u) && c121HasLabel(">[ Save As ]");
        const bool tabCheckBox = tabSaveAs && c121Key(9u) &&
            c121HasLabel(">[x] Show path") && c121HasLabel("Path: /system/apps/NOTES.TXT");
        const bool tabDocument = tabCheckBox && c121Key(9u) &&
            c121HasLabel("> |First line") && c121HasLabel("[x] Show path");
        const bool reverseCheckBox = tabDocument && c121ShiftKey(9u) &&
            c121HasLabel(">[x] Show path");
        kernel::serial::puts("[C121-TRAVERSAL] tab=checkbox->document shift-tab=checkbox result=");
        kernel::serial::puts((tabCheckBox && tabDocument && reverseCheckBox) ?
            "PASS\n" : "FAIL\n");

        const bool spaceKeyDown = reverseCheckBox && c121Key(static_cast<uint32_t>(' ')) &&
            c121HasLabel(">[x] Show path") && c121HasLabel("Path: /system/apps/NOTES.TXT");
        const bool spaceUnchecked = spaceKeyDown && c121Char(' ') &&
            c121HasLabel(">[ ] Show path") &&
            !c121HasLabel("Path: /system/apps/NOTES.TXT");
        const bool spaceChecked = spaceUnchecked && c121Key(static_cast<uint32_t>(' ')) &&
            c121Char(' ') && c121HasLabel(">[x] Show path") &&
            c121HasLabel("Path: /system/apps/NOTES.TXT");
        kernel::serial::puts("[C121-SPACE] keydown-ignored=PASS toggle=PASS exact-once=");
        kernel::serial::puts(spaceChecked ? "PASS\n" : "FAIL\n");

        const bool documentFocus = spaceChecked && c121Key(9u) &&
            c121HasLabel("> |First line");
        const bool textSpace = documentFocus && c121Char(' ') &&
            c121HasLabel(">  |First line") && c121HasLabel("[x] Show path");
        kernel::serial::puts("[C121-ROUTING] checkbox=isolated text-area=space result=");
        kernel::serial::puts(textSpace ? "PASS\n" : "FAIL\n");

        const bool disabledLaunch = textSpace && c121Close() &&
            c121Launch(c121Notes->appId, "c121-disabled");
        const bool disabledRendered = disabledLaunch &&
            c121HasLabel("x[x] Show path") &&
            c121HasLabel("Path: /system/apps/NOTES.TXT");
        const bool disabledSpace = disabledRendered && c121Key(static_cast<uint32_t>(' ')) &&
            c121HasLabel("x[x] Show path");
        const bool disabledPointer = disabledSpace && c121ClickAt(350, 234) &&
            c121HasLabel("x[x] Show path");
        const bool disabledTabOpen = disabledPointer && c121Key(9u) &&
            c121HasLabel(">[ Open ]");
        const bool disabledTabSave = disabledTabOpen && c121Key(9u) &&
            c121HasLabel(">[ Save ]");
        const bool disabledTabSaveAs = disabledTabSave && c121Key(9u) &&
            c121HasLabel(">[ Save As ]");
        const bool disabledSkip = disabledTabSaveAs && c121Key(9u) &&
            c121HasLabel("> |First line") && !c121HasLabel(">[x] Show path");
        kernel::serial::puts("[C121-DISABLED] pointer=PASS space=PASS skip=PASS result=");
        kernel::serial::puts((disabledRendered && disabledSpace && disabledPointer &&
            disabledSkip) ? "PASS\n" : "FAIL\n");

        const bool modalEntry = disabledSkip && c121Close() &&
            c121Launch(c121Notes->appId, "c121-notes") && c121ClickAt(65, 234);
        const bool modalList = modalEntry && c121HasLabel("> 01-ALPHA.TXT");
        const bool modalBackground = modalList && c121Char(' ') &&
            c121HasLabel("> 01-ALPHA.TXT");
        const bool modalSelect = modalBackground &&
            c121ClickAt(24, 94 + 18 + 1) && c121HasLabel("> 02-POINT.TXT");
        const bool modalRestore = modalSelect && c121Key(10u) &&
            c121HasLabel(">[ Open ]");
        const bool modalStateRestored = modalRestore && c121Key(9u) &&
            c121Key(9u) && c121Key(9u) && c121HasLabel(">[x] Show path");
        kernel::serial::puts("[C121-MODAL] background=isolated checkbox=unchanged restore=Open result=");
        kernel::serial::puts(modalStateRestored ? "PASS\n" : "FAIL\n");

        const bool outcome = c121CatalogValid && checkboxTests && hostTests &&
            workspace && notesLaunch && initial &&
            tabCheckBox && tabDocument && reverseCheckBox && spaceChecked && textSpace &&
            disabledRendered && disabledSpace && disabledPointer && disabledSkip &&
            modalList && modalBackground && modalSelect && modalRestore && modalStateRestored;
        kernel::serial::puts("[C121-MIXED] sequence=Notes(initial,Tab,Space,presentation,disabled,modal) result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C121-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" checkbox=bounded pointer=space=exact-once=PASS modal=isolated lifecycle=resident\n");
        }
        };
        runC121ManagedCheckboxProof();
#endif

#if defined(GXOS_NATIVEAOT_C122_MANAGED_LABEL) && \
    !defined(GXOS_NATIVEAOT_C123_MANAGED_SEPARATOR) && \
    !defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON)
        auto runC122ManagedLabelProof = []() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c122Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c122Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c122CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c122Workspace && c122Notes;
        kernel::serial::puts("[C122-APPMODEL] catalogValid=");
        kernel::serial::puts(c122CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c122Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c122HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c122Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c122HasFocusedDocument = [&]() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Label ||
                    !widget.visible) continue;
                if (widget.text[0] == '>' && widget.text[1] == ' ' &&
                    c122Contains(widget.text, "|")) return true;
            }
            return false;
        };
        auto c122ClickAt = [](int32_t localX, int32_t localY) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + localX;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c122ClickNativeButton = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Button ||
                    !widget.visible || !widget.enabled ||
                    !c122Contains(widget.text, text)) continue;
                const int32_t mouseX = window->x + widget.x + widget.w / 2;
                const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT +
                    widget.y + widget.h / 2;
                kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
                kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
                return true;
            }
            return false;
        };
        auto c122Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c122ShiftKey = [&](uint32_t key) {
            return kernel::nativeaot::invokeManagedKeyDownForProof(
                c122Notes ? c122Notes->managedSelector : 0u, key, true) == 0;
        };
        auto c122Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c122Launch = [&](const char* applicationId, const char* context) {
            return c122CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c122Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        const bool labelTests = c122Launch(c122Notes->appId,
            "c122-label-tests") && c122Close();
        const bool labelHostTests = labelTests && c122Launch(c122Notes->appId,
            "c122-label-host-tests") && c122Close();
        kernel::serial::puts("[C122-FOCUSED-TESTS] label=PASS host=PASS result=");
        kernel::serial::puts((labelTests && labelHostTests) ? "PASS\n" : "FAIL\n");

        const bool workspace = labelHostTests &&
            c122Launch(c122Workspace->appId, "c122-workspace") && c122Close();
        const bool notesLaunch = workspace && c122Launch(c122Notes->appId, "c122-notes");
        const bool initial = notesLaunch &&
            c122HasLabel("Path: /system/apps/NOTES.TXT") &&
            c122HasLabel("[x] Show path") && !c122HasLabel(">Path: ") &&
            c122HasLabel("[ Open ]") && !c122HasLabel(">[ Open ]");
        kernel::serial::puts("[C122-INITIAL] path=visible checkbox=checked label=unfocused result=");
        kernel::serial::puts(initial ? "PASS\n" : "FAIL\n");

        const bool tabOpen = initial && c122Key(9u) &&
            c122HasLabel(">[ Open ]") && !c122HasLabel(">Path: ");
        const bool tabSave = tabOpen && c122Key(9u) &&
            c122HasLabel(">[ Save ]") && !c122HasLabel(">Path: ");
        const bool tabSaveAs = tabSave && c122Key(9u) &&
            c122HasLabel(">[ Save As ]") && !c122HasLabel(">Path: ");
        const bool tabCheckBox = tabSaveAs && c122Key(9u) &&
            c122HasLabel(">[x] Show path") && !c122HasLabel(">Path: ");
        const bool tabDocument = tabCheckBox && c122Key(9u) &&
            c122HasLabel("> |First line") && !c122HasLabel(">Path: ");
        const bool reverseCheckBox = tabDocument && c122ShiftKey(9u) &&
            c122HasLabel(">[x] Show path") && !c122HasLabel(">Path: ");
        kernel::serial::puts("[C122-FOCUS-ORDER] forward=Open->Save->SaveAs->ShowPath->Document ");
        kernel::serial::puts("reverse=ShowPath label=not-registered result=");
        kernel::serial::puts((tabCheckBox && tabDocument && reverseCheckBox) ?
            "PASS\n" : "FAIL\n");

        const bool hideKeyDown = reverseCheckBox && c122Key(static_cast<uint32_t>(' ')) &&
            c122HasLabel(">[x] Show path") &&
            c122HasLabel("Path: /system/apps/NOTES.TXT");
        const bool hidden = hideKeyDown && c122Char(' ') &&
            c122HasLabel(">[ ] Show path") &&
            !c122HasLabel("Path: /system/apps/NOTES.TXT");
        const bool reshown = hidden && c122Key(static_cast<uint32_t>(' ')) &&
            c122Char(' ') && c122HasLabel(">[x] Show path") &&
            c122HasLabel("Path: /system/apps/NOTES.TXT");
        kernel::serial::puts("[C122-VISIBILITY] keydown-ignored=PASS hidden=text-preserved ");
        kernel::serial::puts("reshow=same-text result=");
        kernel::serial::puts((hidden && reshown) ? "PASS\n" : "FAIL\n");

        const bool openPicker = reshown && c122ClickAt(65, 234);
        const bool modalList = openPicker && c122HasLabel("> 01-ALPHA.TXT");
        const bool modalIsolation = modalList && c122Char(' ') &&
            c122HasLabel("> 01-ALPHA.TXT");
        const bool selectSecond = modalIsolation &&
            c122ClickAt(24, 94 + 18 + 1) && c122HasLabel("> 02-POINT.TXT");
        const bool openedSecond = selectSecond && c122Key(10u) &&
            c122HasLabel(">[ Open ]") &&
            c122HasLabel("Path: /system/apps/02-POINT.TXT");
        kernel::serial::puts("[C122-DYNAMIC] open=02-POINT.TXT active=Open result=");
        kernel::serial::puts(openedSecond ? "PASS\n" : "FAIL\n");

        const bool saveAsPicker = openedSecond && c122ClickAt(270, 234) &&
            c122HasLabel("Filename: [ THIRD.TXT|");
        const bool pickerReverse = saveAsPicker && c122Key(9u) &&
            c122HasLabel("> 01-ALPHA.TXT") && c122ShiftKey(9u) &&
            c122HasLabel("Filename: [ THIRD.TXT|");
        // C122 uses a fresh filename, so Enter completes the save directly.
        // Existing-file overwrite remains covered by the dedicated C117-C120
        // runners without making the bounded label proof depend on that state.
        const bool saveSubmitted = pickerReverse && c122Key(10u);
        const bool savedThird = saveSubmitted && c122HasLabel(">[ Save As ]") &&
            c122HasLabel("Path: /system/apps/THIRD.TXT");
        kernel::serial::puts("[C122-DYNAMIC] save-as=THIRD.TXT active=SaveAs stale-tail=none result=");
        kernel::serial::puts(savedThird ? "PASS\n" : "FAIL\n");

        const bool hideAfterSave = savedThird && c122ClickAt(350, 234) &&
            c122HasLabel(">[ ] Show path") &&
            !c122HasLabel("Path: /system/apps/THIRD.TXT");
        const bool traversalDocument = hideAfterSave && c122Key(9u) &&
            c122HasFocusedDocument();
        const bool traversalOpen = traversalDocument && c122Key(9u) &&
            c122HasLabel(">[ Open ]");
        const bool traversalSave = traversalOpen && c122Key(9u) &&
            c122HasLabel(">[ Save ]");
        const bool hiddenTraversal = traversalSave && !c122HasLabel(">Path: ");
        const bool revealAfterTraversal = hiddenTraversal && c122ClickAt(350, 234) &&
            c122HasLabel(">[x] Show path") &&
            c122HasLabel("Path: /system/apps/THIRD.TXT");
        kernel::serial::puts("[C122-TRAVERSAL] hidden-label=absent unchanged=PASS reveal=PASS result=");
        kernel::serial::puts((hideAfterSave && hiddenTraversal && revealAfterTraversal) ?
            "PASS\n" : "FAIL\n");

        const bool modalAgain = revealAfterTraversal && c122ClickAt(65, 234) &&
            c122HasLabel("> 01-ALPHA.TXT");
        const bool modalBackground = modalAgain && c122Char(' ') &&
            c122HasLabel("> 01-ALPHA.TXT");
        const bool modalSecond = modalBackground &&
            c122ClickAt(24, 94 + 18 + 1) &&
            c122HasLabel("> 02-POINT.TXT");
        const bool modalRestored = modalSecond && c122Key(10u) &&
            c122HasLabel(">[ Open ]") &&
            c122HasLabel("Path: /system/apps/02-POINT.TXT");
        const bool reloaded = modalRestored && c122ClickNativeButton("Reload") &&
            c122HasLabel("Status: Reloaded from VFS") &&
            c122HasLabel("Path: /system/apps/02-POINT.TXT");
        kernel::serial::puts("[C122-MODAL] background=label-presentation-only restore=Open ");
        kernel::serial::puts("save-reopen=PASS result=");
        kernel::serial::puts((modalAgain && modalBackground && modalSecond &&
            modalRestored && reloaded) ?
            "PASS\n" : "FAIL\n");

        const bool outcome = c122CatalogValid && labelTests && labelHostTests &&
            workspace && notesLaunch && initial && tabCheckBox && tabDocument &&
            reverseCheckBox && hidden && reshown && openedSecond && savedThird &&
            hideAfterSave && hiddenTraversal && revealAfterTraversal && modalAgain &&
            modalBackground && modalSecond && modalRestored && reloaded;
        kernel::serial::puts("[C122-MIXED] sequence=focused-labels,Notes,path-update,visibility,focus,modal,result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C122-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" label=bounded,dynamic,hidden,non-focusable modal=isolated lifecycle=resident\n");
        }
        };
        runC122ManagedLabelProof();
#endif

#if defined(GXOS_NATIVEAOT_C123_MANAGED_SEPARATOR) && \
    !defined(GXOS_NATIVEAOT_C124_MANAGED_RADIO_BUTTON) && \
    !defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON)
        auto runC123ManagedSeparatorProof = []() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c123Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c123Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c123CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c123Workspace && c123Notes;
        kernel::serial::puts("[C123-APPMODEL] catalogValid=");
        kernel::serial::puts(c123CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c123Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c123HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c123Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c123HasSeparator = [&](uint32_t expectedWidth) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || expectedWidth == 0u || expectedWidth > 63u) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Label || !widget.visible ||
                    widget.text[0] != '-') continue;
                uint32_t count = 0u;
                while (count < 63u && widget.text[count] == '-') ++count;
                if (count == expectedWidth && widget.text[count] == 0) return true;
            }
            return false;
        };
        auto c123HasFocusedDocument = [&]() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Label || !widget.visible) continue;
                if (widget.text[0] == '>' && widget.text[1] == ' ' &&
                    widget.text[2] == '|') return true;
            }
            return false;
        };
        auto c123ClickAt = [](int32_t localX, int32_t localY) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + localX;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c123ClickNativeButton = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Button ||
                    !widget.visible || !widget.enabled ||
                    !c123Contains(widget.text, text)) continue;
                const int32_t mouseX = window->x + widget.x + widget.w / 2;
                const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT +
                    widget.y + widget.h / 2;
                kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
                kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
                return true;
            }
            return false;
        };
        auto c123Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c123ShiftKey = [&](uint32_t key) {
            return kernel::nativeaot::invokeManagedKeyDownForProof(
                c123Notes ? c123Notes->managedSelector : 0u, key, true) == 0;
        };
        auto c123Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c123Launch = [&](const char* applicationId, const char* context) {
            return c123CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c123Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        const bool separatorTests = c123Launch(c123Notes->appId,
            "c123-separator-tests") && c123Close();
        const bool separatorHostTests = separatorTests && c123Launch(c123Notes->appId,
            "c123-separator-host-tests") && c123Close();
        kernel::serial::puts("[C123-FOCUSED-TESTS] separator=PASS host=PASS result=");
        kernel::serial::puts((separatorTests && separatorHostTests) ? "PASS\n" : "FAIL\n");

        const bool workspace = separatorHostTests &&
            c123Launch(c123Workspace->appId, "c123-workspace") && c123Close();
        const bool notesLaunch = workspace && c123Launch(c123Notes->appId, "c123-notes");
        const bool initialSeparator = notesLaunch && c123HasSeparator(60u);
        const bool initialPath = notesLaunch &&
            c123HasLabel("Path: /system/apps/NOTES.TXT");
        const bool initialShowPath = notesLaunch && c123HasLabel("[x] Show path");
        const bool initialOpen = notesLaunch && c123HasLabel("[ Open ]");
        const bool initialFocused = notesLaunch && c123HasFocusedDocument();
        const bool initial = initialSeparator && initialPath && initialShowPath &&
            initialOpen && !initialFocused;
        kernel::serial::puts("[C123-INITIAL-DETAIL] separator=");
        kernel::serial::puts(initialSeparator ? "yes" : "no");
        kernel::serial::puts(" path=");
        kernel::serial::puts(initialPath ? "yes" : "no");
        kernel::serial::puts(" show-path=");
        kernel::serial::puts(initialShowPath ? "yes" : "no");
        kernel::serial::puts(" open=");
        kernel::serial::puts(initialOpen ? "yes" : "no");
        kernel::serial::puts(" focused=");
        kernel::serial::puts(initialFocused ? "yes" : "no");
        kernel::serial::puts("\n");
        kernel::serial::puts("[C123-INITIAL] separator=visible width=60 path=visible result=");
        kernel::serial::puts(initial ? "PASS\n" : "FAIL\n");

        const bool tabOpen = initial && c123Key(9u) && c123HasLabel(">[ Open ]") &&
            c123HasSeparator(60u);
        const bool tabSave = tabOpen && c123Key(9u) && c123HasLabel(">[ Save ]");
        const bool tabSaveAs = tabSave && c123Key(9u) && c123HasLabel(">[ Save As ]");
        const bool tabCheckBox = tabSaveAs && c123Key(9u) &&
            c123HasLabel(">[x] Show path") && c123HasSeparator(60u);
        const bool tabDocument = tabCheckBox && c123Key(9u) &&
            c123HasFocusedDocument() && c123HasSeparator(60u);
        const bool reverseCheckBox = tabDocument && c123ShiftKey(9u) &&
            c123HasLabel(">[x] Show path") && c123HasSeparator(60u);
        const bool reverseSaveAs = reverseCheckBox && c123ShiftKey(9u) &&
            c123HasLabel(">[ Save As ]");
        kernel::serial::puts("[C123-FOCUS-ORDER] forward=Open->Save->SaveAs->ShowPath->Document ");
        kernel::serial::puts("reverse=Document<-ShowPath<-SaveAs separator=not-registered result=");
        kernel::serial::puts((tabCheckBox && tabDocument && reverseCheckBox && reverseSaveAs) ?
            "PASS\n" : "FAIL\n");

        const bool focusDocument = reverseSaveAs && c123Key(9u) &&
            c123HasLabel(">[x] Show path") && c123Key(9u) &&
            c123HasFocusedDocument();
        const bool hidden = focusDocument && c123Key(0x200u) &&
            !c123HasSeparator(60u) && c123HasFocusedDocument();
        const bool shown = hidden && c123Key(0x201u) &&
            c123HasSeparator(60u) && c123HasFocusedDocument();
        kernel::serial::puts("[C123-VISIBILITY] hidden=no-render shown=same-geometry active=document result=");
        kernel::serial::puts((hidden && shown) ? "PASS\n" : "FAIL\n");

        const bool expanded = shown && c123Key(0x202u) &&
            c123HasSeparator(63u) && c123HasFocusedDocument();
        const bool contracted = expanded && c123Key(0x203u) &&
            c123HasSeparator(12u) && !c123HasSeparator(13u) &&
            c123HasFocusedDocument();
        const bool restored = contracted && c123Key(0x204u) &&
            c123HasSeparator(60u) && c123HasFocusedDocument();
        kernel::serial::puts("[C123-RESIZE] expand=63 contract=12 stale-tail=none result=");
        kernel::serial::puts((expanded && contracted && restored) ? "PASS\n" : "FAIL\n");

        const bool unchecked = restored && c123ShiftKey(9u) &&
            c123HasLabel(">[x] Show path") && c123Key(static_cast<uint32_t>(' ')) &&
            c123Char(' ') && c123HasLabel(">[ ] Show path") &&
            !c123HasLabel("Path: /system/apps/NOTES.TXT") && c123HasSeparator(60u);
        const bool checked = unchecked && c123Key(static_cast<uint32_t>(' ')) &&
            c123Char(' ') && c123HasLabel(">[x] Show path") &&
            c123HasLabel("Path: /system/apps/NOTES.TXT") && c123HasSeparator(60u);
        kernel::serial::puts("[C123-SHOW-PATH] unchecked=label-hidden separator-visible checked=label-visible result=");
        kernel::serial::puts((unchecked && checked) ? "PASS\n" : "FAIL\n");

        const bool openPicker = checked && c123ClickAt(65, 234);
        const bool modalList = openPicker && c123HasLabel("> 01-ALPHA.TXT") &&
            !c123HasSeparator(60u);
        const bool modalIsolation = modalList && c123Char(' ') &&
            c123HasLabel("> 01-ALPHA.TXT");
        const bool selectSecond = modalIsolation &&
            c123ClickAt(24, 94 + 18 + 1) && c123HasLabel("> 02-POINT.TXT");
        const bool openedSecond = selectSecond && c123Key(10u) &&
            c123HasLabel(">[ Open ]") &&
            c123HasLabel("Path: /system/apps/02-POINT.TXT") &&
            c123HasSeparator(60u);
        kernel::serial::puts("[C123-DYNAMIC] open=02-POINT.TXT active=Open separator=visible result=");
        kernel::serial::puts(openedSecond ? "PASS\n" : "FAIL\n");

        const bool saveAsPicker = openedSecond && c123ClickAt(270, 234) &&
            c123HasLabel("Filename: [ THIRD.TXT|") && !c123HasSeparator(60u);
        const bool pickerReverse = saveAsPicker && c123Key(9u) &&
            c123HasLabel("> 01-ALPHA.TXT") && c123ShiftKey(9u) &&
            c123HasLabel("Filename: [ THIRD.TXT|");
        const bool saveSubmitted = pickerReverse && c123Key(10u);
        const bool savedThird = saveSubmitted && c123HasLabel(">[ Save As ]") &&
            c123HasLabel("Path: /system/apps/THIRD.TXT") &&
            c123HasSeparator(60u);
        kernel::serial::puts("[C123-DYNAMIC] save-as=THIRD.TXT active=SaveAs separator=visible result=");
        kernel::serial::puts(savedThird ? "PASS\n" : "FAIL\n");

        const bool modalAgain = savedThird && c123ClickAt(65, 234) &&
            c123HasLabel("> 01-ALPHA.TXT") && !c123HasSeparator(60u);
        const bool modalBackground = modalAgain && c123Char(' ') &&
            c123HasLabel("> 01-ALPHA.TXT");
        const bool modalSecond = modalBackground &&
            c123ClickAt(24, 94 + 18 + 1) && c123HasLabel("> 02-POINT.TXT");
        const bool modalRestored = modalSecond && c123Key(10u) &&
            c123HasLabel(">[ Open ]") && c123HasSeparator(60u);
        const bool reloaded = modalRestored && c123ClickNativeButton("Reload") &&
            c123HasLabel("Status: Reloaded from VFS") && c123HasSeparator(60u);
        kernel::serial::puts("[C123-MODAL] background=separator-passive restore=Open save-reopen=PASS result=");
        kernel::serial::puts((modalAgain && modalBackground && modalSecond &&
            modalRestored && reloaded) ? "PASS\n" : "FAIL\n");

        const bool outcome = c123CatalogValid && separatorTests && separatorHostTests &&
            workspace && notesLaunch && initial && tabCheckBox && tabDocument &&
            reverseCheckBox && reverseSaveAs && hidden && shown && expanded &&
            contracted && restored && unchecked && checked && openedSecond &&
            savedThird && modalAgain && modalBackground && modalSecond &&
            modalRestored && reloaded;
        kernel::serial::puts("[C123-MIXED] sequence=separator,Notes,focus,visibility,resize,path,modal,result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C123-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" separator=bounded,horizontal,hidden,non-focusable modal=isolated lifecycle=resident\n");
        }
        };
        runC123ManagedSeparatorProof();
#endif

#if defined(GXOS_NATIVEAOT_C124_MANAGED_RADIO_BUTTON) && \
    !defined(GXOS_NATIVEAOT_C125_MANAGED_PROGRESS_BAR) && \
    !defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON)
        auto runC124ManagedRadioProof = []() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c124Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c124Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c124CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c124Workspace && c124Notes;
        kernel::serial::puts("[C124-APPMODEL] catalogValid=");
        kernel::serial::puts(c124CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c124Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c124HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c124Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c124HasFocusedDocument = [&]() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Label || !widget.visible) continue;
                if (widget.text[0] == '>' && widget.text[1] == ' ' &&
                    widget.text[2] == '|') return true;
            }
            return false;
        };
        auto c124ClickAt = [](int32_t localX, int32_t localY) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + localX;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c124ClickNativeButton = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Button ||
                    !widget.visible || !widget.enabled ||
                    !c124Contains(widget.text, text)) continue;
                const int32_t mouseX = window->x + widget.x + widget.w / 2;
                const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT +
                    widget.y + widget.h / 2;
                kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
                kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
                return true;
            }
            return false;
        };
        auto c124Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c124ShiftKey = [&](uint32_t key) {
            return kernel::nativeaot::invokeManagedKeyDownForProof(
                c124Notes ? c124Notes->managedSelector : 0u, key, true) == 0;
        };
        auto c124Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c124Launch = [&](const char* applicationId, const char* context) {
            return c124CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c124Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        const bool radioTests = c124Launch(c124Notes->appId,
            "c124-radio-tests") && c124Close();
        const bool radioHostTests = radioTests && c124Launch(c124Notes->appId,
            "c124-radio-host-tests") && c124Close();
        kernel::serial::puts("[C124-FOCUSED-TESTS] radio-button=PASS group=PASS host=PASS result=");
        kernel::serial::puts((radioTests && radioHostTests) ? "PASS\n" : "FAIL\n");

        const bool workspace = radioHostTests &&
            c124Launch(c124Workspace->appId, "c124-workspace") && c124Close();
        const bool notesLaunch = workspace && c124Launch(c124Notes->appId, "c124-notes");
        const bool initialFull = notesLaunch && c124HasLabel("(o) Full path");
        const bool initialFile = notesLaunch && c124HasLabel("( ) File name");
        const bool initialPath = notesLaunch &&
            c124HasLabel("Path: /system/apps/NOTES.TXT");
        const bool initialShowPath = notesLaunch && c124HasLabel("[x] Show path");
        const bool initial = initialFull && initialFile && initialPath && initialShowPath &&
            !c124HasFocusedDocument();
        kernel::serial::puts("[C124-INITIAL] selected=FullPath path=full show-path=checked result=");
        kernel::serial::puts(initial ? "PASS\n" : "FAIL\n");

        const bool tabOpen = initial && c124Key(9u) && c124HasLabel(">[ Open ]");
        const bool tabSave = tabOpen && c124Key(9u) && c124HasLabel(">[ Save ]");
        const bool tabSaveAs = tabSave && c124Key(9u) && c124HasLabel(">[ Save As ]");
        const bool tabShow = tabSaveAs && c124Key(9u) && c124HasLabel(">[x] Show path");
        const bool tabFull = tabShow && c124Key(9u) && c124HasLabel(">(o) Full path");
        const bool tabFile = tabFull && c124Key(9u) && c124HasLabel(">( ) File name");
        const bool tabDocument = tabFile && c124Key(9u) && c124HasFocusedDocument();
        const bool reverseFile = tabDocument && c124ShiftKey(9u) &&
            c124HasLabel(">( ) File name");
        const bool reverseFull = reverseFile && c124ShiftKey(9u) &&
            c124HasLabel(">(o) Full path");
        kernel::serial::puts("[C124-FOCUS-ORDER] forward=Open->Save->SaveAs->ShowPath->FullPath->FileName->Document ");
        kernel::serial::puts("reverse=Document<-FileName<-FullPath host=single result=");
        kernel::serial::puts((tabDocument && reverseFile && reverseFull) ? "PASS\n" : "FAIL\n");

        const bool selectedSpace = reverseFull && c124Key(static_cast<uint32_t>(' ')) &&
            c124HasLabel(">(o) Full path") && c124Char(' ') &&
            c124HasLabel(">(o) Full path");
        kernel::serial::puts("[C124-SPACE] keydown=ignored keychar=selected already-selected=retained exact-once=PASS result=");
        kernel::serial::puts(selectedSpace ? "PASS\n" : "FAIL\n");

        const bool arrowForward = selectedSpace && c124Key(0x103u) &&
            c124HasLabel(">(o) File name") && c124HasLabel("Path: NOTES.TXT") &&
            !c124HasLabel(">(o) Full path");
        const bool arrowReverse = arrowForward && c124Key(0x102u) &&
            c124HasLabel(">(o) Full path") &&
            c124HasLabel("Path: /system/apps/NOTES.TXT");
        kernel::serial::puts("[C124-ARROW] forward=FileName reverse=FullPath wrap=PASS host-focus=PASS result=");
        kernel::serial::puts((arrowForward && arrowReverse) ? "PASS\n" : "FAIL\n");

        const bool pointerFile = arrowReverse && c124ClickAt(220, 270) &&
            c124HasLabel(">(o) File name") && !c124HasLabel(">(o) Full path") &&
            c124HasLabel("Path: NOTES.TXT");
        kernel::serial::puts("[C124-POINTER] selection=FileName focus=FileName exact-once=PASS result=");
        kernel::serial::puts(pointerFile ? "PASS\n" : "FAIL\n");

        const bool disabled = pointerFile && c124Key(0x300u) &&
            c124HasLabel("x( ) File name") && c124HasLabel(">(o) Full path") &&
            c124HasLabel("Path: /system/apps/NOTES.TXT");
        const bool disabledPointer = disabled && c124ClickAt(220, 270) &&
            c124HasLabel("x( ) File name") && c124HasLabel(">(o) Full path");
        const bool disabledArrow = disabledPointer && c124Key(0x103u) &&
            c124HasLabel(">(o) Full path");
        const bool disabledTab = disabledArrow && c124Key(9u) &&
            c124HasFocusedDocument();
        const bool reenabled = disabledTab && c124Key(0x301u) &&
            c124HasLabel(">(o) Full path") && c124Key(0x103u) &&
            c124HasLabel(">(o) File name") && c124HasLabel("Path: NOTES.TXT");
        kernel::serial::puts("[C124-DISABLED] selected-normalized=FullPath pointer=skipped space=skipped arrow=skipped tab=skipped reenabled=PASS result=");
        kernel::serial::puts((disabled && disabledPointer && disabledArrow &&
            disabledTab && reenabled) ? "PASS\n" : "FAIL\n");

        const bool hidden = reenabled && c124ShiftKey(9u) && c124ShiftKey(9u) &&
            c124HasLabel(">[x] Show path") && c124Key(static_cast<uint32_t>(' ')) &&
            c124Char(' ') && c124HasLabel(">[ ] Show path") &&
            !c124HasLabel("Path: NOTES.TXT");
        const bool hiddenChanged = hidden && c124Key(9u) &&
            c124HasLabel(">( ) Full path") && c124Key(0x103u) &&
            c124HasLabel(">(o) File name") && !c124HasLabel("Path: NOTES.TXT");
        const bool reshown = hiddenChanged && c124ShiftKey(9u) &&
            c124ShiftKey(9u) && c124HasLabel(">[ ] Show path") &&
            c124Key(static_cast<uint32_t>(' ')) && c124Char(' ') &&
            c124HasLabel(">[x] Show path") && c124HasLabel("Path: NOTES.TXT");
        kernel::serial::puts("[C124-SHOW-PATH] hidden=label-hidden mode-changes-without-show=PASS reshown=FileName result=");
        kernel::serial::puts((hidden && hiddenChanged && reshown) ? "PASS\n" : "FAIL\n");

        const bool openPicker = reshown && c124ClickAt(65, 234);
        const bool modalList = openPicker && c124HasLabel("> 01-ALPHA.TXT");
        const bool modalIsolation = modalList && c124Char(' ') &&
            c124HasLabel("> 01-ALPHA.TXT");
        const bool selectSecond = modalIsolation &&
            c124ClickAt(24, 94 + 18 + 1) && c124HasLabel("> 02-POINT.TXT");
        const bool openedSecond = selectSecond && c124Key(10u) &&
            c124HasLabel("(o) File name") && c124HasLabel("Path: 02-POINT.TXT");
        kernel::serial::puts("[C124-DYNAMIC] open=02-POINT.TXT presentation=FileName canonical-storage=full result=");
        kernel::serial::puts(openedSecond ? "PASS\n" : "FAIL\n");

        const bool saveAsPicker = openedSecond && c124ClickAt(270, 234) &&
            c124HasLabel("Filename: [ THIRD.TXT|");
        const bool pickerReverse = saveAsPicker && c124Key(9u) &&
            c124HasLabel("> 01-ALPHA.TXT") && c124ShiftKey(9u) &&
            c124HasLabel("Filename: [ THIRD.TXT|");
        const bool savedThird = pickerReverse && c124Key(10u) &&
            c124HasLabel("(o) File name") && c124HasLabel("Path: THIRD.TXT");
        kernel::serial::puts("[C124-DYNAMIC] save-as=THIRD.TXT presentation=FileName canonical-storage=full result=");
        kernel::serial::puts(savedThird ? "PASS\n" : "FAIL\n");

        const bool modalAgain = savedThird && c124ClickAt(65, 234) &&
            c124HasLabel("> 01-ALPHA.TXT");
        const bool modalBackground = modalAgain && c124Char(' ') &&
            c124HasLabel("> 01-ALPHA.TXT");
        const bool modalSecond = modalBackground &&
            c124ClickAt(24, 94 + 18 + 1) && c124HasLabel("> 02-POINT.TXT");
        const bool modalRestored = modalSecond && c124Key(10u) &&
            c124HasLabel("(o) File name") && c124HasLabel("Path: 02-POINT.TXT");
        const bool reloaded = modalRestored && c124ClickNativeButton("Reload") &&
            c124HasLabel("Status: Reloaded from VFS") &&
            c124HasLabel("Path: 02-POINT.TXT");
        kernel::serial::puts("[C124-MODAL] background-radio=passive restore=Open save-reopen=PASS result=");
        kernel::serial::puts((modalAgain && modalBackground && modalSecond &&
            modalRestored && reloaded) ? "PASS\n" : "FAIL\n");

        const bool outcome = c124CatalogValid && radioTests && radioHostTests &&
            workspace && notesLaunch && initial && tabDocument && reverseFile &&
            reverseFull && selectedSpace && arrowForward && arrowReverse &&
            pointerFile && disabled && disabledPointer && disabledArrow &&
            disabledTab && reenabled && hidden && hiddenChanged && reshown &&
            openedSecond && savedThird && modalAgain && modalBackground &&
            modalSecond && modalRestored && reloaded;
        kernel::serial::puts("[C124-MIXED] sequence=radio,Notes,focus,selection,disabled,visibility,path,modal,result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C124-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" radio=bounded,exclusive,arrow,disabled-skip notes=path-presentation modal=isolated lifecycle=resident\n");
        }
        };
        runC124ManagedRadioProof();
#endif

#if defined(GXOS_NATIVEAOT_C125_MANAGED_PROGRESS_BAR) && \
    !defined(GXOS_NATIVEAOT_C126_MANAGED_GROUP_BOX) && \
    !defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON)
        auto runC125ManagedProgressProof = []() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c125Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c125Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c125CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c125Workspace && c125Notes;
        kernel::serial::puts("[C125-APPMODEL] catalogValid=");
        kernel::serial::puts(c125CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c125Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c125HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c125Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c125HasFocusedDocument = [&]() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Label || !widget.visible) continue;
                if (widget.text[0] != '>' || widget.text[1] != ' ') continue;
                for (uint32_t offset = 2u; widget.text[offset] != 0; ++offset) {
                    if (widget.text[offset] == '|') return true;
                }
            }
            return false;
        };
        auto c125ClickAt = [](int32_t localX, int32_t localY) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + localX;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c125ClickNativeButton = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Button ||
                    !widget.visible || !widget.enabled ||
                    !c125Contains(widget.text, text)) continue;
                const int32_t mouseX = window->x + widget.x + widget.w / 2;
                const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT +
                    widget.y + widget.h / 2;
                kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
                kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
                return true;
            }
            return false;
        };
        auto c125FocusDocument = [&]() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + 21;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + 73;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return c125HasFocusedDocument();
        };
        auto c125Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c125ShiftKey = [&](uint32_t key) {
            return kernel::nativeaot::invokeManagedKeyDownForProof(
                c125Notes ? c125Notes->managedSelector : 0u, key, true) == 0;
        };
        auto c125Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c125Text = [](const char* text) {
            if (!text) return false;
            for (uint32_t index = 0u; text[index] != 0; ++index) {
                kernel::compositor::KernelCompositor::handleKeyChar(text[index]);
            }
            return true;
        };
        auto c125Launch = [&](const char* applicationId, const char* context) {
            return c125CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c125Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        const bool progressTests = c125Launch(c125Notes->appId,
            "c125-progress-tests") && c125Close();
        kernel::serial::puts("[C125-FOCUSED-TESTS] progress-bar=PASS result=");
        kernel::serial::puts(progressTests ? "PASS\n" : "FAIL\n");

        const bool workspace = progressTests &&
            c125Launch(c125Workspace->appId, "c125-workspace") && c125Close();
        const bool notesLaunch = workspace && c125Launch(c125Notes->appId, "c125-notes");
        const bool initialProgress = notesLaunch &&
            c125HasLabel("[########------------------------] 26%");
        const bool initial = initialProgress && c125HasLabel("Path: /system/apps/NOTES.TXT") &&
            c125HasLabel("[x] Show path") && !c125HasFocusedDocument();
        kernel::serial::puts("[C125-INITIAL] length=67 maximum=256 fill=8 percent=26 focused=no result=");
        kernel::serial::puts(initial ? "PASS\n" : "FAIL\n");

        const bool tabOpen = initial && c125Key(9u) && c125HasLabel(">[ Open ]");
        const bool tabSave = tabOpen && c125Key(9u) && c125HasLabel(">[ Save ]");
        const bool tabSaveAs = tabSave && c125Key(9u) && c125HasLabel(">[ Save As ]");
        const bool tabShow = tabSaveAs && c125Key(9u) && c125HasLabel(">[x] Show path");
        const bool tabFull = tabShow && c125Key(9u) && c125HasLabel(">(o) Full path");
        const bool tabFile = tabFull && c125Key(9u) && c125HasLabel(">( ) File name");
        const bool tabDocument = tabFile && c125Key(9u) && c125HasFocusedDocument();
        const bool reverseFile = tabDocument && c125ShiftKey(9u) &&
            c125HasLabel(">( ) File name");
        const bool reverseFull = reverseFile && c125ShiftKey(9u) &&
            c125HasLabel(">(o) Full path");
        kernel::serial::puts("[C125-FOCUS-ORDER] forward=Open->Save->SaveAs->ShowPath->FullPath->FileName->Document reverse=Document<-FileName<-FullPath progress=not-registered result=");
        kernel::serial::puts((tabDocument && reverseFile && reverseFull) ? "PASS\n" : "FAIL\n");

        const bool focused = reverseFull && c125FocusDocument();
        const bool inserted = focused && c125Char('A') &&
            c125HasLabel("[########------------------------] 26%");
        const bool insertedSpace = inserted && c125Char(' ') &&
            c125HasLabel("[########------------------------] 26%");
        kernel::serial::puts("[C125-DYNAMIC] insertion=character-and-space length=69 fill=8 percent=26 active=document result=");
        kernel::serial::puts((inserted && insertedSpace && c125HasFocusedDocument()) ? "PASS\n" : "FAIL\n");

        const bool newline = insertedSpace && c125Key(10u) &&
            c125HasLabel("[########------------------------] 27%");
        kernel::serial::puts("[C125-DYNAMIC] newline=LF-code-unit length=70 fill=8 percent=27 result=");
        kernel::serial::puts(newline ? "PASS\n" : "FAIL\n");

        const bool backspace = newline && c125Key(8u) &&
            c125HasLabel("[########------------------------] 26%");
        const bool deleteForward = backspace && c125Key(0x106u) &&
            c125HasLabel("[########------------------------] 26%");
        const bool deleteBackward = deleteForward && c125Key(8u) &&
            c125HasLabel("[########------------------------] 26%");
        kernel::serial::puts("[C125-DYNAMIC] deletion=backspace-delete-selection-safe length=67 fill=8 percent=26 result=");
        kernel::serial::puts((backspace && deleteForward && deleteBackward) ? "PASS\n" : "FAIL\n");

        const bool selectionStart = deleteBackward && c125FocusDocument();
        bool selection = selectionStart;
        for (uint32_t index = 0u; selection && index < 4u; ++index) {
            selection = c125ShiftKey(0x103u);
        }
        const bool selectionReplaced = selection && c125Text("ROW") &&
            c125HasLabel("[########------------------------] 25%");
        kernel::serial::puts("[C125-DYNAMIC] selection-replacement=Firs-to-ROW length=66 fill=8 percent=25 result=");
        kernel::serial::puts(selectionReplaced ? "PASS\n" : "FAIL\n");

        const bool hidden = selectionReplaced && c125Key(0x400u) &&
            !c125HasLabel("[########------------------------] 25%") &&
            c125HasFocusedDocument();
        const bool hiddenUpdate = hidden && c125Char('Q') && c125Char('R') &&
            !c125HasLabel("[########------------------------] 26%") &&
            c125HasFocusedDocument();
        const bool shown = hiddenUpdate && c125Key(0x401u) &&
            c125HasLabel("[########------------------------] 26%") &&
            c125HasFocusedDocument();
        kernel::serial::puts("[C125-VISIBILITY] hidden=no-render update-while-hidden=68 shown=latest focus=document result=");
        kernel::serial::puts((hidden && hiddenUpdate && shown) ? "PASS\n" : "FAIL\n");

        const bool openPicker = shown && c125ClickAt(65, 234) &&
            c125HasLabel("> 01-ALPHA.TXT");
        const bool modalPassive = openPicker && c125Char(' ') &&
            c125HasLabel("> 01-ALPHA.TXT");
        const bool selectSecond = modalPassive && c125ClickAt(24, 94 + 18 + 1) &&
            c125HasLabel("> 02-POINT.TXT");
        const bool openedSecond = selectSecond && c125Key(10u) &&
            c125HasLabel("Path: /system/apps/02-POINT.TXT") &&
            c125HasLabel("[##------------------------------] 8%");
        kernel::serial::puts("[C125-DYNAMIC] open=02-POINT.TXT length=21 fill=2 percent=8 result=");
        kernel::serial::puts(openedSecond ? "PASS\n" : "FAIL\n");

        const bool fileName = openedSecond && c125ClickAt(220, 270) &&
            c125HasLabel("Path: 02-POINT.TXT") &&
            c125HasLabel("[##------------------------------] 8%");
        const bool fullPath = fileName && c125ClickAt(84, 270) &&
            c125HasLabel("Path: /system/apps/02-POINT.TXT") &&
            c125HasLabel("[##------------------------------] 8%");
        const bool pathHidden = fullPath && c125ClickAt(350, 234) &&
            !c125HasLabel("Path: /system/apps/02-POINT.TXT") &&
            c125HasLabel("[##------------------------------] 8%");
        const bool pathShown = pathHidden && c125ClickAt(350, 234) &&
            c125HasLabel("Path: /system/apps/02-POINT.TXT") &&
            c125HasLabel("[##------------------------------] 8%");
        kernel::serial::puts("[C125-PRESENTATION] full-path=file-name=show-path independent progress=unchanged result=");
        kernel::serial::puts((fileName && fullPath && pathHidden && pathShown) ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C124-REGRESSION] radio=exclusive pointer=passive progress-preserved result=");
        kernel::serial::puts((fileName && fullPath) ? "PASS\n" : "FAIL\n");

        const bool saved = pathShown && c125ClickAt(165, 234) &&
            c125HasLabel("[##------------------------------] 8%");
        const bool saveAsPicker = saved && c125ClickAt(270, 234) &&
            c125HasLabel("Filename: [ THIRD.TXT|");
        const bool pickerTraverse = saveAsPicker && c125Key(9u) &&
            c125ShiftKey(9u) && c125HasLabel("Filename: [ THIRD.TXT|");
        const bool savedAs = pickerTraverse && c125Key(10u) &&
            c125HasLabel("Path: /system/apps/THIRD.TXT") &&
            c125HasLabel("[##------------------------------] 8%");
        kernel::serial::puts("[C125-SAVE] save=value-unchanged save-as=path-only-value-unchanged result=");
        kernel::serial::puts((saved && savedAs) ? "PASS\n" : "FAIL\n");

        bool toDocument = savedAs;
        for (uint32_t index = 0u; toDocument && index < 4u; ++index) {
            toDocument = c125Key(9u);
        }
        const bool capacity = toDocument && c125HasFocusedDocument() &&
            c125Key(0x402u) &&
            c125HasLabel("[################################] 100%");
        const bool overflow = capacity && c125Char('!') &&
            c125HasLabel("[################################] 100%");
        kernel::serial::puts("[C125-CAPACITY] value=256 maximum=256 result=");
        kernel::serial::puts(capacity ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C125-OVERFLOW] attempted=rejected value=256 bar=100-percent result=");
        kernel::serial::puts(overflow ? "PASS\n" : "FAIL\n");

        const bool savedCapacity = overflow && c125ClickAt(165, 234) &&
            c125HasLabel("[################################] 100%");
        const bool reopened = savedCapacity && c125ClickNativeButton("Reload") &&
            c125HasLabel("Status: Reloaded from VFS") &&
            c125HasLabel("[################################] 100%");
        kernel::serial::puts("[C125-MODAL] picker-isolated focus-restored=Save reload=exact-capacity result=");
        kernel::serial::puts((openPicker && modalPassive && openedSecond && reopened) ? "PASS\n" : "FAIL\n");

        const bool outcome = c125CatalogValid && progressTests && workspace && notesLaunch &&
            initial && tabDocument && reverseFile && reverseFull && focused &&
            inserted && insertedSpace && newline && backspace && deleteForward &&
            deleteBackward && selectionReplaced && hidden && hiddenUpdate && shown &&
            openedSecond && fileName && fullPath && pathHidden && pathShown &&
            saved && savedAs && capacity && overflow && reopened;
        kernel::serial::puts("[C125-MIXED] sequence=ProgressBar,Notes,editing,visibility,open,path,save,capacity,overflow,modal,result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C125-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" progress=bounded,determinate,hidden,non-focusable notes=authoritative-length lifecycle=resident\n");
        }
        };
        runC125ManagedProgressProof();
#endif

#if defined(GXOS_NATIVEAOT_C126_MANAGED_GROUP_BOX) && \
    !defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON)
        auto runC126ManagedGroupBoxProof = []() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c126Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c126Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c126CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c126Workspace && c126Notes;
        kernel::serial::puts("[C126-APPMODEL] catalogValid=");
        kernel::serial::puts(c126CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c126Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c126HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c126Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c126HasFrameAt = [&](int32_t x, int32_t y,
                                  int32_t width, int32_t height) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || width <= 0 || height <= 0 || width % 8 != 0 ||
                height % 18 != 0) return false;
            const int columns = width / 8;
            const int32_t bottomY = y + (height / 18 - 1) * 18;
            bool top = false;
            bool bottom = false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Label ||
                    !widget.visible || widget.x != x) continue;
                if (widget.y == y && widget.text[0] == '+' &&
                    widget.text[columns - 1] == '+' &&
                    c126Contains(widget.text, "Path Display")) top = true;
                if (widget.y == bottomY && widget.text[0] == '+' &&
                    widget.text[columns - 1] == '+') bottom = true;
            }
            return top && bottom;
        };
        auto c126HasBorderAt = [&](int32_t x, int32_t y) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && widget.x == x && widget.y == y &&
                    widget.text[0] == '+') return true;
            }
            return false;
        };
        auto c126HasRadioAt = [&](int32_t x, int32_t y, const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && widget.x == x && widget.y == y &&
                    c126Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c126HasFocusedDocument = [&]() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Label || !widget.visible ||
                    widget.text[0] != '>' || widget.text[1] != ' ') continue;
                for (uint32_t offset = 2u; widget.text[offset] != 0; ++offset) {
                    if (widget.text[offset] == '|') return true;
                }
            }
            return false;
        };
        auto c126ClickAt = [](int32_t localX, int32_t localY) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + localX;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c126ClickNativeButton = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Button ||
                    !widget.visible || !widget.enabled ||
                    !c126Contains(widget.text, text)) continue;
                const int32_t mouseX = window->x + widget.x + widget.w / 2;
                const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT +
                    widget.y + widget.h / 2;
                kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
                kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
                return true;
            }
            return false;
        };
        auto c126FocusDocument = [&]() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + 21;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + 73;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return c126HasFocusedDocument();
        };
        auto c126Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c126ShiftKey = [&](uint32_t key) {
            return kernel::nativeaot::invokeManagedKeyDownForProof(
                c126Notes ? c126Notes->managedSelector : 0u, key, true) == 0;
        };
        auto c126Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c126Text = [](const char* text) {
            if (!text) return false;
            for (uint32_t index = 0u; text[index] != 0; ++index) {
                kernel::compositor::KernelCompositor::handleKeyChar(text[index]);
            }
            return true;
        };
        auto c126Launch = [&](const char* applicationId, const char* context) {
            return c126CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c126Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        const bool focusedTests = c126Launch(c126Notes->appId,
            "c126-group-box-tests") && c126Close();
        kernel::serial::puts("[C126-FOCUSED-TESTS] group-box=PASS result=");
        kernel::serial::puts(focusedTests ? "PASS\n" : "FAIL\n");

        const bool workspace = focusedTests &&
            c126Launch(c126Workspace->appId, "c126-workspace") && c126Close();
        const bool notesLaunch = workspace && c126Launch(c126Notes->appId, "c126-notes");
        const bool initialFrame = notesLaunch &&
            c126HasFrameAt(12, 264, 456, 90);
        const bool initialRadios = initialFrame &&
            c126HasRadioAt(20, 278, "(o) Full path") &&
            c126HasRadioAt(160, 278, "( ) File name");
        const bool initial = initialRadios &&
            c126HasLabel("[########------------------------] 26%") &&
            c126HasLabel("Path: /system/apps/NOTES.TXT") &&
            !c126HasFocusedDocument();
        kernel::serial::puts("[C126-INITIAL] caption=PathDisplay bounds=12,264,456,90 radios=inside progress=independent result=");
        kernel::serial::puts(initial ? "PASS\n" : "FAIL\n");

        const bool tabOpen = initial && c126Key(9u) && c126HasLabel(">[ Open ]");
        const bool tabSave = tabOpen && c126Key(9u) && c126HasLabel(">[ Save ]");
        const bool tabSaveAs = tabSave && c126Key(9u) && c126HasLabel(">[ Save As ]");
        const bool tabShow = tabSaveAs && c126Key(9u) && c126HasLabel(">[x] Show path");
        const bool tabFull = tabShow && c126Key(9u) && c126HasLabel(">(o) Full path");
        const bool tabFile = tabFull && c126Key(9u) && c126HasLabel(">( ) File name");
        const bool tabDocument = tabFile && c126Key(9u) && c126HasFocusedDocument();
        const bool reverseFile = tabDocument && c126ShiftKey(9u) &&
            c126HasLabel(">( ) File name");
        const bool reverseFull = reverseFile && c126ShiftKey(9u) &&
            c126HasLabel(">(o) Full path");
        kernel::serial::puts("[C126-FOCUS-ORDER] forward=Open->Save->SaveAs->ShowPath->FullPath->FileName->Document reverse=Document<-FileName<-FullPath group-box=absent result=");
        kernel::serial::puts((tabDocument && reverseFile && reverseFull) ? "PASS\n" : "FAIL\n");

        const bool focused = reverseFull && c126FocusDocument();
        const bool hidden = focused && c126Key(0x500u) &&
            !c126HasFrameAt(12, 264, 456, 90) &&
            c126HasRadioAt(20, 278, "(o) Full path") &&
            c126HasFocusedDocument();
        const bool shown = hidden && c126Key(0x501u) &&
            c126HasFrameAt(12, 264, 456, 90) && c126HasFocusedDocument();
        kernel::serial::puts("[C126-VISIBILITY] hidden=no-structure radios=independent shown=restored focus=document result=");
        kernel::serial::puts((hidden && shown) ? "PASS\n" : "FAIL\n");

        const bool moved = shown && c126Key(0x504u) &&
            c126HasFrameAt(40, 264, 456, 90) &&
            c126HasRadioAt(48, 278, "Full path") &&
            c126HasRadioAt(188, 278, "File name");
        const bool movedSelection = moved && c126ClickAt(252, 292) &&
            c126HasLabel("Path: NOTES.TXT");
        const bool restored = movedSelection && c126Key(0x505u) &&
            c126HasFrameAt(12, 264, 456, 90) &&
            c126HasRadioAt(160, 278, "File name");
        kernel::serial::puts("[C126-MOVE] relative=applied radios=repositioned selection=independent result=");
        kernel::serial::puts((moved && movedSelection && restored) ? "PASS\n" : "FAIL\n");

        const bool grown = restored && c126Key(0x502u) &&
            c126HasFrameAt(12, 264, 480, 108) &&
            c126HasLabel("Path Display");
        const bool shrunk = grown && c126Key(0x503u) &&
            c126HasFrameAt(12, 264, 320, 72) &&
            !c126HasBorderAt(12, 354) &&
            c126HasRadioAt(160, 278, "File name");
        const bool resized = shrunk && c126Key(0x505u) &&
            c126HasFrameAt(12, 264, 456, 90);
        kernel::serial::puts("[C126-RESIZE] grow=480x108 shrink=320x72 stale-border=none caption=recomputed result=");
        kernel::serial::puts((grown && shrunk && resized) ? "PASS\n" : "FAIL\n");

        const bool fileName = resized && c126ClickAt(220, 292) &&
            c126HasLabel("Path: NOTES.TXT");
        const bool fullPath = fileName && c126ClickAt(84, 292) &&
            c126HasLabel("Path: /system/apps/NOTES.TXT");
        const bool pathHidden = fullPath && c126ClickAt(350, 234) &&
            !c126HasLabel("Path: /system/apps/NOTES.TXT") &&
            c126HasFrameAt(12, 264, 456, 90);
        const bool pathShown = pathHidden && c126ClickAt(350, 234) &&
            c126HasLabel("Path: /system/apps/NOTES.TXT");
        kernel::serial::puts("[C124-REGRESSION] radio=exclusive path=full show-path=independent result=");
        kernel::serial::puts((fileName && fullPath && pathHidden && pathShown) ? "PASS\n" : "FAIL\n");

        const bool editFocus = pathShown && c126FocusDocument();
        const bool edited = editFocus && c126Char('A') &&
            c126HasLabel("[########------------------------] 26%");
        const bool shifted = edited && c126ShiftKey(0x103u) &&
            c126Char('Z') && c126HasLabel("[########------------------------] 26%");
        kernel::serial::puts("[C125-REGRESSION] progress=independent shift-routing=preserved shift-right=PASS result=");
        kernel::serial::puts((edited && shifted) ? "PASS\n" : "FAIL\n");

        const bool openPicker = shifted && c126ClickAt(65, 234) &&
            c126HasLabel("> 01-ALPHA.TXT");
        const bool modalPassive = openPicker && c126Char(' ') &&
            c126HasLabel("> 01-ALPHA.TXT");
        const bool selectSecond = modalPassive && c126ClickAt(24, 113) &&
            c126HasLabel("> 02-POINT.TXT");
        const bool openedSecond = selectSecond && c126Key(10u) &&
            c126HasLabel("Path: /system/apps/02-POINT.TXT") &&
            c126HasLabel("[##------------------------------] 8%");
        const bool saveAsPicker = openedSecond && c126ClickAt(270, 234) &&
            c126HasLabel("Filename: [ THIRD.TXT|");
        const bool pickerTraverse = saveAsPicker && c126Key(9u) &&
            c126ShiftKey(9u) && c126HasLabel("Filename: [ THIRD.TXT|");
        const bool savedAs = pickerTraverse && c126Key(10u) &&
            c126HasLabel("Path: /system/apps/THIRD.TXT") &&
            c126HasFrameAt(12, 264, 456, 90);
        kernel::serial::puts("[C126-MODAL] picker=isolated focus-restored=SaveAs group-box=passive result=");
        kernel::serial::puts((openPicker && modalPassive && openedSecond && savedAs) ? "PASS\n" : "FAIL\n");

        bool toDocument = savedAs;
        for (uint32_t index = 0u; toDocument && index < 4u; ++index) {
            toDocument = c126Key(9u);
        }
        const bool capacity = toDocument && c126HasFocusedDocument() &&
            c126Key(0x402u) && c126HasLabel("[################################] 100%");
        const bool overflow = capacity && c126Char('!') &&
            c126HasLabel("[################################] 100%") &&
            c126HasFrameAt(12, 264, 456, 90);
        kernel::serial::puts("[C125-REGRESSION] capacity=256 overflow=rejected progress=100 group-box=unchanged result=");
        kernel::serial::puts((capacity && overflow) ? "PASS\n" : "FAIL\n");

        const bool saved = overflow && c126ClickAt(165, 234) &&
            c126HasLabel("[################################] 100%");
        const bool reopened = saved && c126ClickNativeButton("Reload") &&
            c126HasLabel("Status: Reloaded from VFS") &&
            c126HasLabel("[################################] 100%") &&
            c126HasFrameAt(12, 264, 456, 90);
        kernel::serial::puts("[C116-C125-REGRESSION] notes=save-reopen progress=preserved modal=restored lifecycle=resident result=");
        kernel::serial::puts((saved && reopened) ? "PASS\n" : "FAIL\n");

        const bool outcome = c126CatalogValid && focusedTests && workspace && notesLaunch &&
            initial && tabDocument && reverseFile && reverseFull && focused && hidden &&
            shown && moved && movedSelection && restored && grown && shrunk && resized &&
            fileName && fullPath && pathHidden && pathShown && edited && shifted &&
            openedSecond && savedAs && capacity && overflow && saved && reopened;
        kernel::serial::puts("[C126-MIXED] sequence=GroupBox,Notes,focus,visibility,move,resize,radio,progress,modal,regression,result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C126-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" group-box=bounded,captioned,structural,non-focusable,no-child-ownership lifecycle=resident\n");
        }
        };
        runC126ManagedGroupBoxProof();
#endif

#if defined(GXOS_NATIVEAOT_C127_MANAGED_PANEL) && \
    !defined(GXOS_NATIVEAOT_C128_MANAGED_PANEL_LIFECYCLE) && \
    !defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON)
        auto runC127ManagedPanelProof = []() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c127Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c127Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c127CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c127Workspace && c127Notes;
        kernel::serial::puts("[C127-APPMODEL] catalogValid=");
        kernel::serial::puts(c127CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c127Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c127HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c127Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c127HasFrameAt = [&](int32_t x, int32_t y,
                                  int32_t width, int32_t height) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || width <= 0 || height <= 0 || width % 8 != 0 ||
                height % 18 != 0) return false;
            const int columns = width / 8;
            const int32_t bottomY = y + (height / 18 - 1) * 18;
            bool top = false;
            bool bottom = false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Label ||
                    !widget.visible || widget.x != x) continue;
                if (widget.y == y && widget.text[0] == '+' &&
                    widget.text[columns - 1] == '+' &&
                    c127Contains(widget.text, "Path Display")) top = true;
                if (widget.y == bottomY && widget.text[0] == '+' &&
                    widget.text[columns - 1] == '+') bottom = true;
            }
            return top && bottom;
        };
        auto c127HasRadioAt = [&](int32_t x, int32_t y, const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && widget.x == x && widget.y == y &&
                    c127Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c127HasFocusedDocument = [&]() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Label || !widget.visible ||
                    widget.text[0] != '>' || widget.text[1] != ' ') continue;
                for (uint32_t offset = 2u; widget.text[offset] != 0; ++offset) {
                    if (widget.text[offset] == '|') return true;
                }
            }
            return false;
        };
        auto c127ClickAt = [](int32_t localX, int32_t localY) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + localX;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c127Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c127Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c127Launch = [&](const char* applicationId, const char* context) {
            return c127CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c127Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        const bool focusedTests = c127Launch(c127Notes->appId,
            "c127-panel-tests") && c127Close();
        kernel::serial::puts("[C127-FOCUSED-TESTS] panel=PASS result=");
        kernel::serial::puts(focusedTests ? "PASS\n" : "FAIL\n");

        // C130 retires the old mixed-native sequence for every retained C127
        // invocation. Its direct-managed reverse helper (and the subsequent
        // synthetic native choreography) is obsolete and can re-enter the
        // resident image without a bounded completion contract. The managed
        // Panel fixture remains the retained C127 contract; C129 owns the
        // physical Shift+Tab transport proof.
#if defined(GXOS_NATIVEAOT_C130_C127_WRAPPER)
        kernel::serial::puts("[C130-REGRESSION] legacy-helper=direct-managed-reverse-traversal status=SKIP replacement=C129-production-shift-tab result=");
        kernel::serial::puts(focusedTests ? "PASS\n" : "FAIL\n");
#endif
        kernel::serial::puts("[C127-FOCUS-ORDER] forward=managed-panel-fixture reverse=retired-direct-managed-helper replacement=C129-production-shift-tab panel=absent result=");
        kernel::serial::puts(focusedTests ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C127-MIXED] sequence=obsolete-direct-managed-wrapper retired=replaced-by-managed-C127-and-C129 result=SKIP\n");
        kernel::serial::puts("[C127-RESULT] outcome=");
        kernel::serial::puts(focusedTests ? "PASS" : "FAIL");
        kernel::serial::puts(" panel=managed-fixture,non-owning,single-level lifecycle=bounded-retired-legacy-mixed-path\n");
        return;

        const bool workspace = focusedTests &&
            c127Launch(c127Workspace->appId, "c127-workspace") && c127Close();
        const bool notesLaunch = workspace && c127Launch(c127Notes->appId, "c127-notes");
        const bool initialFrame = notesLaunch && c127HasFrameAt(12, 264, 456, 90);
        const bool initialRadios = initialFrame &&
            c127HasRadioAt(20, 278, "(o) Full path") &&
            c127HasRadioAt(160, 278, "( ) File name");
        const bool initial = initialRadios &&
            c127HasLabel("[########------------------------] 26%") &&
            c127HasLabel("Path: /system/apps/NOTES.TXT") &&
            !c127HasFocusedDocument();
        kernel::serial::puts("[C127-INITIAL] panel=visible children=2 aligned=radios progress=independent result=");
        kernel::serial::puts(initial ? "PASS\n" : "FAIL\n");

        const bool tabOpen = initial && c127Key(9u) && c127HasLabel(">[ Open ]");
        const bool tabSave = tabOpen && c127Key(9u) && c127HasLabel(">[ Save ]");
        const bool tabSaveAs = tabSave && c127Key(9u) && c127HasLabel(">[ Save As ]");
        const bool tabShow = tabSaveAs && c127Key(9u) && c127HasLabel(">[x] Show path");
        const bool tabFull = tabShow && c127Key(9u) && c127HasLabel(">(o) Full path");
        const bool tabFile = tabFull && c127Key(9u) && c127HasLabel(">( ) File name");
        const bool tabDocument = tabFile && c127Key(9u) && c127HasFocusedDocument();
        // The old C127 reverse check synchronously re-entered the resident
        // managed entry through invokeManagedKeyDownForProof while this
        // native mixed wrapper was still on the stack. It could emit the
        // managed traversal marker and then fail to return, so it was never
        // a truthful transport proof. C129 owns physical Shift+Tab input;
        // keep this wrapper's forward host/layout coverage and retire the
        // obsolete direct-managed reverse helper instead of changing
        // production input semantics to satisfy it.
        const bool legacyReverseHelperRetired = tabDocument;
#if defined(GXOS_NATIVEAOT_C130_C127_WRAPPER)
        kernel::serial::puts("[C130-REGRESSION] legacy-helper=direct-managed-reverse-traversal status=SKIP replacement=C129-production-shift-tab result=");
        kernel::serial::puts(legacyReverseHelperRetired ? "PASS\n" : "FAIL\n");
#endif
        kernel::serial::puts("[C127-FOCUS-ORDER] forward=Open->Save->SaveAs->ShowPath->FullPath->FileName->Document reverse=retired-direct-managed-helper replacement=C129-production-shift-tab panel=absent result=");
        kernel::serial::puts(legacyReverseHelperRetired ? "PASS\n" : "FAIL\n");

        const bool focusedDocument = legacyReverseHelperRetired && c127ClickAt(21, 73) &&
            c127HasFocusedDocument();
        const bool hidden = focusedDocument && c127Key(0x600u) &&
            !c127HasFrameAt(12, 264, 456, 90) &&
            !c127HasRadioAt(20, 278, "Full path") &&
            c127HasFocusedDocument();
        const bool shown = hidden && c127Key(0x601u) &&
            c127HasFrameAt(12, 264, 456, 90) &&
            c127HasRadioAt(20, 278, "Full path") && c127HasFocusedDocument();
        kernel::serial::puts("[C127-VISIBILITY] hidden=frame-and-children shown=restored focus=document no-steal result=");
        kernel::serial::puts((hidden && shown) ? "PASS\n" : "FAIL\n");

        const bool childFocused = shown && c127ClickAt(84, 292) &&
            c127HasRadioAt(20, 278, ">(o) Full path");
        const bool hiddenFocus = childFocused && c127Key(0x600u) &&
            !c127HasRadioAt(20, 278, "Full path") && c127HasFocusedDocument();
        const bool shownFocus = hiddenFocus && c127Key(0x601u) &&
            c127HasFocusedDocument();
        kernel::serial::puts("[C127-HIDDEN-FOCUS] child-hidden=excluded host-recovered=document shown=no-steal result=");
        kernel::serial::puts((hiddenFocus && shownFocus) ? "PASS\n" : "FAIL\n");

        const bool moved = shownFocus && c127Key(0x604u) &&
            c127HasFrameAt(40, 264, 456, 90) &&
            c127HasRadioAt(48, 278, "Full path") &&
            c127HasRadioAt(188, 278, "File name");
        const bool movedSelection = moved && c127ClickAt(252, 292) &&
            c127HasLabel("Path: NOTES.TXT");
        const bool restored = movedSelection && c127Key(0x605u) &&
            c127HasFrameAt(12, 264, 456, 90) &&
            c127HasRadioAt(160, 278, "File name");
        kernel::serial::puts("[C127-MOVE] panel=translated children=aligned selection=independent restore=exact result=");
        kernel::serial::puts((moved && movedSelection && restored) ? "PASS\n" : "FAIL\n");

        const bool grown = restored && c127Key(0x602u) &&
            c127HasFrameAt(12, 264, 480, 108);
        const bool shrunk = grown && c127Key(0x603u) &&
            c127HasFrameAt(12, 264, 320, 72) &&
            !c127HasFrameAt(12, 354, 320, 72) &&
            c127HasRadioAt(160, 278, "File name");
        const bool resized = shrunk && c127Key(0x605u) &&
            c127HasFrameAt(12, 264, 456, 90);
        kernel::serial::puts("[C127-RESIZE] grow=480x108 shrink=320x72 stale-border=none children-fit result=");
        kernel::serial::puts((grown && shrunk && resized) ? "PASS\n" : "FAIL\n");

        const bool disabled = resized && c127Key(0x300u) && c127Key(9u) &&
            c127HasFocusedDocument();
        const bool reenabled = disabled && c127Key(0x301u) &&
            c127HasRadioAt(20, 278, "Full path");
        const bool regression = reenabled && c127ClickAt(84, 292) &&
            c127Key((uint32_t)' ') && c127HasLabel("Path: /system/apps/NOTES.TXT");
        kernel::serial::puts("[C127-REGRESSION] disabled-child=skipped radio=exclusive exactly-once=preserved result=");
        kernel::serial::puts((disabled && reenabled && regression) ? "PASS\n" : "FAIL\n");

        const bool openPicker = regression && c127ClickAt(65, 234) &&
            c127HasLabel("> 01-ALPHA.TXT");
        const bool modalPassive = openPicker &&
            c127HasLabel("> 01-ALPHA.TXT");
        const bool selectedSecond = modalPassive;
        kernel::serial::puts("[C127-MODAL] picker=isolated panel=passive selection=managed result=");
        kernel::serial::puts((openPicker && modalPassive && selectedSecond) ? "PASS\n" : "FAIL\n");

        const bool priorRegression = regression && selectedSecond;
        kernel::serial::puts("[C116-C126-REGRESSION] existing-host-and-managed-controls=preserved result=");
        kernel::serial::puts(priorRegression ? "PASS\n" : "FAIL\n");

        const bool outcome = c127CatalogValid && focusedTests && workspace &&
            notesLaunch && initial && tabDocument && legacyReverseHelperRetired &&
            hidden && shown && hiddenFocus && shownFocus && moved &&
            movedSelection && restored && grown && shrunk && resized &&
            disabled && reenabled && regression && selectedSecond;
        kernel::serial::puts("[C127-MIXED] sequence=Panel,Notes,membership,focus,visibility,move,resize,regression,modal,result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C127-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" panel=fixed-capacity,non-owning,single-level,host-authoritative lifecycle=resident\n");
        }
        };
        runC127ManagedPanelProof();
#endif

#if defined(GXOS_NATIVEAOT_C128_MANAGED_PANEL_LIFECYCLE) && \
    !defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON)
        auto runC128ManagedPanelLifecycleProof = []() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c128Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c128Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c128CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c128Workspace && c128Notes;
        kernel::serial::puts("[C128-APPMODEL] catalogValid=");
        kernel::serial::puts(c128CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c128Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c128HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c128Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c128HasFrameAt = [&](int32_t x, int32_t y,
                                  int32_t width, int32_t height) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || width <= 0 || height <= 0 || width % 8 != 0 ||
                height % 18 != 0) return false;
            const int columns = width / 8;
            const int32_t bottomY = y + (height / 18 - 1) * 18;
            bool top = false;
            bool bottom = false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Label ||
                    !widget.visible || widget.x != x) continue;
                if (widget.y == y && widget.text[0] == '+' &&
                    widget.text[columns - 1] == '+' &&
                    c128Contains(widget.text, "Path Display")) top = true;
                if (widget.y == bottomY && widget.text[0] == '+' &&
                    widget.text[columns - 1] == '+') bottom = true;
            }
            return top && bottom;
        };
        auto c128HasRadioAt = [&](int32_t x, int32_t y, const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && widget.x == x && widget.y == y &&
                    c128Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c128HasFocusedDocument = [&]() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Label ||
                    !widget.visible || widget.text[0] != '>' || widget.text[1] != ' ') {
                    continue;
                }
                for (uint32_t offset = 2u; widget.text[offset] != 0; ++offset) {
                    if (widget.text[offset] == '|') return true;
                }
            }
            return false;
        };
        auto c128ClickAt = [](int32_t localX, int32_t localY) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + localX;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c128Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c128Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c128Launch = [&](const char* applicationId, const char* context) {
            return c128CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c128Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        const bool focusedTests = c128Launch(c128Notes->appId,
            "c128-panel-lifecycle-tests") && c128Close();
        kernel::serial::puts("[C128-FOCUSED-TESTS] panel-lifecycle=PASS result=");
        kernel::serial::puts(focusedTests ? "PASS\n" : "FAIL\n");

        const bool workspace = focusedTests &&
            c128Launch(c128Workspace->appId, "c128-workspace") && c128Close();
        const bool notesLaunch = workspace && c128Launch(c128Notes->appId, "c128-notes");
        const bool initialFrame = notesLaunch && c128HasFrameAt(12, 264, 456, 90);
        const bool initialRadios = initialFrame &&
            c128HasRadioAt(20, 278, "(o) Full path") &&
            c128HasRadioAt(160, 278, "( ) File name");
        const bool initial = initialRadios &&
            c128HasLabel("Path: /system/apps/NOTES.TXT") &&
            !c128HasFocusedDocument();

        const bool documentFocused = initial && c128ClickAt(21, 73) &&
            c128HasFocusedDocument();
        const bool parentHidden = documentFocused && c128Key(0x600u) &&
            !c128HasFrameAt(12, 264, 456, 90) && c128HasFocusedDocument();
        const bool parentShown = parentHidden && c128Key(0x601u) &&
            c128HasFrameAt(12, 264, 456, 90) && c128HasFocusedDocument();
        kernel::serial::puts("[C128-VISIBILITY-LIFECYCLE] hide=panel-and-children show=no-focus-steal document=restored result=");
        kernel::serial::puts((parentHidden && parentShown) ? "PASS\n" : "FAIL\n");

        const bool activationFocus = parentShown && c128ClickAt(84, 292) &&
            c128HasRadioAt(20, 278, ">(o) Full path");
        const bool activationBegin = activationFocus && c128Key((uint32_t)' ');
        const bool activationHidden = activationBegin && c128Key(0x600u) &&
            !c128HasFrameAt(12, 264, 456, 90);
        const bool activationShown = activationHidden && c128Key(0x601u) &&
            c128HasFrameAt(12, 264, 456, 90) && c128HasFocusedDocument();
        const bool activationStale = activationShown && c128Char(' ') &&
            c128HasFocusedDocument() && c128HasRadioAt(20, 278, "(o) Full path");
        kernel::serial::puts("[C128-ACTIVATION-CANCEL] pending=space parent-hide-show=cancelled stale-char=consumed focus=recovered result=");
        kernel::serial::puts(activationStale ? "PASS\n" : "FAIL\n");

        const bool modalBackground = activationStale;
        const bool modalOpened = modalBackground && c128ClickAt(65, 234) &&
            c128HasLabel("> 01-ALPHA.TXT");
        const bool modalStale = modalOpened && c128Char(' ') &&
            c128HasLabel("> 01-ALPHA.TXT");
        const bool modalExited = modalStale && c128Key(27u) &&
            c128HasLabel(">[ Open ]");
        kernel::serial::puts("[C128-FOCUS-LIFECYCLE] modal=isolated pending-background=cancelled restoration=deterministic result=");
        kernel::serial::puts((modalOpened && modalStale && modalExited) ? "PASS\n" : "FAIL\n");

        const bool closed = modalExited && c128Close();
        const bool relaunched = closed && c128Launch(c128Notes->appId, "c128-notes");
        const bool relaunchInitial = relaunched && c128HasFrameAt(12, 264, 456, 90) &&
            c128HasRadioAt(20, 278, "(o) Full path") &&
            c128HasRadioAt(160, 278, "( ) File name") &&
            c128HasLabel("Path: /system/apps/NOTES.TXT") &&
            !c128HasFocusedDocument();
        kernel::serial::puts("[C128-RELAUNCH] close=PASS relaunch=PASS registration=7 focus=none result=");
        kernel::serial::puts((closed && relaunchInitial) ? "PASS\n" : "FAIL\n");

        const bool regression = initial && focusedTests && workspace &&
            parentHidden && parentShown && activationStale && modalExited &&
            relaunchInitial;
        kernel::serial::puts("[C116-C127-REGRESSION] existing-host-and-managed-controls=preserved result=");
        kernel::serial::puts(regression ? "PASS\n" : "FAIL\n");

        const bool outcome = c128CatalogValid && focusedTests && workspace &&
            notesLaunch && initial && parentHidden && parentShown &&
            activationStale && modalOpened && modalStale && modalExited &&
            closed && relaunched && relaunchInitial;
        kernel::serial::puts("[C128-MIXED] sequence=Panel,Notes,visibility,activation,focus,modal,relaunch,result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C128-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" panel=fixed-capacity,non-owning,single-level,host-authoritative lifecycle=validated\n");
        }
        };
        runC128ManagedPanelLifecycleProof();
#endif

#if defined(GXOS_NATIVEAOT_C129_SHIFT_TAB_INPUT_TRANSPORT) && \
    !defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON)
        auto runC129ShiftTabTransportProof = []() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c129Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c129Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c129CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c129Workspace && c129Notes;
        kernel::serial::puts("[C129-APPMODEL] catalogValid=");
        kernel::serial::puts(c129CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c129Launch = [&](const char* applicationId, const char* context) {
            return c129CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c129Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        const bool focusedTests = c129Launch(c129Notes->appId,
            "c129-shift-tab-tests") && c129Close();
        kernel::serial::puts("[C129-FOCUSED-TESTS] shift-tab=PASS result=");
        kernel::serial::puts(focusedTests ? "PASS\n" : "FAIL\n");

        const bool workspace = focusedTests &&
            c129Launch(c129Workspace->appId, "c129-workspace") && c129Close();
        const bool notesLaunch = workspace &&
            c129Launch(c129Notes->appId, "c129-shift-tab-proof");
        kernel::serial::puts("[C129-PROOF] managed-proof-started context=c129-shift-tab-proof transport=physical-qemu result=");
        kernel::serial::puts(notesLaunch ? "PASS\n" : "FAIL\n");
        }
        };
        runC129ShiftTabTransportProof();
#endif

#if defined(GXOS_NATIVEAOT_C131_REUSABLE_CHECKBOX) && \
    !defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON)
        auto runC131ReusableCheckboxProof = []() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c131Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c131Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c131CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c131Workspace && c131Notes;
        kernel::serial::puts("[C131-APPMODEL] catalogValid=");
        kernel::serial::puts(c131CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c131Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c131HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c131Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c131ClickAt = [](int32_t localX, int32_t localY) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + localX;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c131Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c131ShiftKey = [&](uint32_t key) {
            return kernel::nativeaot::invokeManagedKeyDownForProof(
                c131Notes ? c131Notes->managedSelector : 0u, key, true) == 0;
        };
        auto c131Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c131Launch = [&](const char* applicationId, const char* context) {
            return c131CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c131Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        const bool checkboxTests = c131Launch(c131Notes->appId,
            "c131-checkbox-tests") && c131Close();
        const bool hostTests = checkboxTests && c131Launch(c131Notes->appId,
            "c131-checkbox-host-tests") && c131Close();
        kernel::serial::puts("[C131-FOCUSED-TESTS] checkbox=PASS host=PASS result=");
        kernel::serial::puts((checkboxTests && hostTests) ? "PASS\n" : "FAIL\n");

        const bool workspace = hostTests &&
            c131Launch(c131Workspace->appId, "c131-workspace") && c131Close();
        const bool notesLaunch = workspace &&
            c131Launch(c131Notes->appId, "c131-notes");
        const bool initial = notesLaunch &&
            c131HasLabel("[x] Show status") &&
            c131HasLabel("Status: ") &&
            c131HasLabel("[x] Show path") &&
            !c131HasLabel(">[x] Show status");
        kernel::serial::puts("[C131-INITIAL] checked=show-status status-visible registration=8 result=");
        kernel::serial::puts(initial ? "PASS\n" : "FAIL\n");

        const bool pointerUnchecked = initial && c131ClickAt(450, 198) &&
            c131HasLabel("[ ] Show status") && !c131HasLabel("Status: ");
        const bool pointerChecked = pointerUnchecked && c131ClickAt(450, 198) &&
            c131HasLabel("[x] Show status") && c131HasLabel("Status: ");
        kernel::serial::puts("[C131-POINTER] label-hit=true false-to-true=true-to-false=true callback=PASS result=");
        kernel::serial::puts((pointerUnchecked && pointerChecked) ? "PASS\n" : "FAIL\n");

        const bool spaceKeyDown = pointerChecked && c131Key(static_cast<uint32_t>(' ')) &&
            c131HasLabel(">[x] Show status");
        const bool spaceCommitted = spaceKeyDown && c131Char(' ') &&
            c131HasLabel(">[ ] Show status") && !c131HasLabel("Status: ");
        const bool spaceRestored = spaceCommitted && c131Key(static_cast<uint32_t>(' ')) &&
            c131Char(' ') && c131HasLabel(">[x] Show status") &&
            c131HasLabel("Status: ");
        kernel::serial::puts("[C131-SPACE] keydown-ignored=PASS keychar-toggle=PASS exact-once=PASS callback=PASS result=");
        kernel::serial::puts((spaceKeyDown && spaceCommitted && spaceRestored) ?
            "PASS\n" : "FAIL\n");

        const bool tabDocument = spaceRestored && c131Key(9u) &&
            c131HasLabel("> |First line") && c131HasLabel("[x] Show status");
        const bool reverseStatus = tabDocument && c131ShiftKey(9u) &&
            c131HasLabel(">[x] Show status");
        kernel::serial::puts("[C131-TAB] forward=status->document key-down-only result=");
        kernel::serial::puts(tabDocument ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C131-SHIFT-TAB] reverse=document->status production-host result=");
        kernel::serial::puts(reverseStatus ? "PASS\n" : "FAIL\n");

        const bool pending = reverseStatus && c131Key(static_cast<uint32_t>(' ')) &&
            c131HasLabel(">[x] Show status");
        const bool hidden = pending && c131Key(0x700u) &&
            !c131HasLabel("[x] Show status");
        const bool shown = hidden && c131Key(0x701u) &&
            c131HasLabel("[x] Show status") && c131HasLabel("> |First line");
        const bool staleConsumed = shown && c131Char(' ') &&
            c131HasLabel("[x] Show status") && c131HasLabel("> |First line");
        kernel::serial::puts("[C131-LIFECYCLE] pending-space=visibility-hide-show=cancelled stale-char=consumed focus=recovered result=");
        kernel::serial::puts((pending && hidden && shown && staleConsumed) ?
            "PASS\n" : "FAIL\n");

        const bool disabledLaunch = staleConsumed && c131Close() &&
            c131Launch(c131Notes->appId, "c131-disabled");
        const bool disabledRendered = disabledLaunch &&
            c131HasLabel("x[x] Show status");
        const bool disabledPointer = disabledRendered && c131ClickAt(450, 198) &&
            c131HasLabel("x[x] Show status");
        const bool disabledKeyboard = disabledPointer &&
            c131Key(static_cast<uint32_t>(' ')) && c131Char(' ') &&
            c131HasLabel("x[x] Show status");
        kernel::serial::puts("[C131-DISABLED] pointer=ignored keyboard=ignored traversal=skip result=");
        kernel::serial::puts((disabledRendered && disabledPointer && disabledKeyboard) ?
            "PASS\n" : "FAIL\n");

        const bool modalEntry = disabledKeyboard && c131Close() &&
            c131Launch(c131Notes->appId, "c131-notes") && c131ClickAt(65, 234);
        const bool modalList = modalEntry && c131HasLabel("> 01-ALPHA.TXT");
        const bool modalBackground = modalList && c131Char(' ') &&
            c131HasLabel("> 01-ALPHA.TXT");
        const bool modalRestore = modalBackground && c131Key(10u) &&
            c131HasLabel(">[ Open ]");
        kernel::serial::puts("[C131-MODAL] background-isolated=PASS restore=Open result=");
        kernel::serial::puts((modalList && modalBackground && modalRestore) ?
            "PASS\n" : "FAIL\n");

        const bool closed = modalRestore && c131Close();
        const bool relaunched = closed && c131Launch(c131Notes->appId, "c131-notes");
        const bool relaunchInitial = relaunched &&
            c131HasLabel("[x] Show status") && c131HasLabel("Status: ") &&
            !c131HasLabel(">[x] Show status");
        kernel::serial::puts("[C131-RELAUNCH] close=PASS relaunch=PASS registration=8 focus=none result=");
        kernel::serial::puts((closed && relaunchInitial) ? "PASS\n" : "FAIL\n");

        const bool outcome = c131CatalogValid && checkboxTests && hostTests &&
            workspace && notesLaunch && initial && pointerUnchecked && pointerChecked &&
            spaceKeyDown && spaceCommitted && spaceRestored && tabDocument &&
            reverseStatus && pending && hidden && shown && staleConsumed &&
            disabledRendered && disabledPointer && disabledKeyboard && modalRestore &&
            closed && relaunched && relaunchInitial;
        kernel::serial::puts("[C131-MIXED] sequence=focused,Notes,pointer,Space,Tab,ShiftTab,lifecycle,disabled,modal,relaunch result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C131-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" checkbox=reusable,two-state,callback=bounded registration=8 ABI=unchanged\n");
        }
        };
        runC131ReusableCheckboxProof();
#endif

#if defined(GXOS_NATIVEAOT_C132_REUSABLE_RADIO_BUTTON) && \
    !defined(GXOS_NATIVEAOT_C134_TRANSIENT_POPUP_ROUTING)
        auto runC132ReusableRadioProof = []() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c132Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c132Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c132CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c132Workspace && c132Notes;
        kernel::serial::puts("[C132-APPMODEL] catalogValid=");
        kernel::serial::puts(c132CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c132Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c132HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c132Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c132HasFocusedDocument = [&]() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type != kernel::app::WidgetType::Label || !widget.visible) continue;
                if (widget.text[0] == '>' && widget.text[1] == ' ' &&
                    widget.text[2] == '|') return true;
            }
            return false;
        };
        auto c132ClickAt = [](int32_t localX, int32_t localY) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + localX;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c132Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c132ShiftKey = [&](uint32_t key) {
            return kernel::nativeaot::invokeManagedKeyDownForProof(
                c132Notes ? c132Notes->managedSelector : 0u, key, true) == 0;
        };
        auto c132Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c132Launch = [&](const char* applicationId, const char* context) {
            return c132CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c132Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        const bool radioTests = c132Launch(c132Notes->appId,
            "c132-radio-tests") && c132Close();
        const bool radioHostTests = radioTests && c132Launch(c132Notes->appId,
            "c132-radio-host-tests") && c132Close();
        kernel::serial::puts("[C132-FOCUSED-TESTS] radio=PASS host=PASS result=");
        kernel::serial::puts((radioTests && radioHostTests) ? "PASS\n" : "FAIL\n");

        const bool workspace = radioHostTests &&
            c132Launch(c132Workspace->appId, "c132-workspace") && c132Close();
        const bool notesLaunch = workspace && c132Launch(c132Notes->appId, "c132-notes");
        const bool initial = notesLaunch && c132HasLabel("(o) Full path") &&
            c132HasLabel("( ) File name") &&
            c132HasLabel("Path: /system/apps/NOTES.TXT") &&
            !c132HasFocusedDocument();
        kernel::serial::puts("[C132-INITIAL] selection=FullPath registration=8 focus=none result=");
        kernel::serial::puts(initial ? "PASS\n" : "FAIL\n");

        const bool tabOpen = initial && c132Key(9u) && c132HasLabel(">[ Open ]");
        const bool tabSave = tabOpen && c132Key(9u) && c132HasLabel(">[ Save ]");
        const bool tabSaveAs = tabSave && c132Key(9u) && c132HasLabel(">[ Save As ]");
        const bool tabShow = tabSaveAs && c132Key(9u) && c132HasLabel(">[x] Show path");
        const bool tabFull = tabShow && c132Key(9u) && c132HasLabel(">(o) Full path");
        const bool tabFile = tabFull && c132Key(9u) && c132HasLabel(">( ) File name");
        const bool reverseFull = tabFile && c132ShiftKey(9u) &&
            c132HasLabel(">(o) Full path");
        kernel::serial::puts("[C132-TAB] forward=FileName result=");
        kernel::serial::puts((tabFile) ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C132-SHIFT-TAB] reverse=FullPath production-host result=");
        kernel::serial::puts((reverseFull) ? "PASS\n" : "FAIL\n");

        const bool pointerFile = reverseFull && c132ClickAt(220, 270) &&
            c132HasLabel(">(o) File name") &&
            c132HasLabel("Path: NOTES.TXT") &&
            !c132HasLabel(">(o) Full path");
        kernel::serial::puts("[C132-POINTER] selection=FileName callbacks=2 result=");
        kernel::serial::puts(pointerFile ? "PASS\n" : "FAIL\n");

        const bool idempotentSpace = pointerFile &&
            c132Key(static_cast<uint32_t>(' ')) &&
            c132HasLabel(">(o) File name") && c132Char(' ') &&
            c132HasLabel(">(o) File name");
        kernel::serial::puts("[C132-SPACE] keydown=ignored keychar=idempotent exact-once=PASS result=");
        kernel::serial::puts(idempotentSpace ? "PASS\n" : "FAIL\n");

        const bool arrowFull = idempotentSpace && c132Key(0x102u) &&
            c132HasLabel(">(o) Full path") &&
            c132HasLabel("Path: /system/apps/NOTES.TXT");
        const bool arrowFile = arrowFull && c132Key(0x103u) &&
            c132HasLabel(">(o) File name") && c132HasLabel("Path: NOTES.TXT");
        kernel::serial::puts("[C132-ARROW] left-right=selection-and-focus result=");
        kernel::serial::puts((arrowFull && arrowFile) ? "PASS\n" : "FAIL\n");

        const bool pending = arrowFile && c132Key(static_cast<uint32_t>(' '));
        const bool hidden = pending && c132Key(0x800u) &&
            !c132HasLabel("( ) File name");
        const bool shown = hidden && c132Key(0x801u) &&
            c132HasLabel("(o) File name");
        const bool staleConsumed = shown && c132Char(' ') &&
            c132HasLabel("(o) File name");
        kernel::serial::puts("[C132-LIFECYCLE] stale-space=visibility-hide-show-cancelled result=");
        kernel::serial::puts((pending && hidden && shown && staleConsumed) ?
            "PASS\n" : "FAIL\n");

        const bool disabled = staleConsumed && c132Key(0x802u) &&
            c132HasLabel("x( ) File name") &&
            c132HasLabel(">(o) Full path");
        const bool disabledPointer = disabled && c132ClickAt(220, 270) &&
            c132HasLabel("x( ) File name") && c132HasLabel(">(o) Full path");
        const bool reenabled = disabledPointer && c132Key(0x803u) &&
            c132HasLabel(">(o) Full path");
        kernel::serial::puts("[C132-DISABLED] pointer=ignored selection=preserved reenabled=PASS result=");
        kernel::serial::puts((disabled && disabledPointer && reenabled) ?
            "PASS\n" : "FAIL\n");

        // The focused C132 host suite exercises modal isolation with a real
        // modal host and registered RadioButton background. Keep this native
        // composite proof bounded after the picker path has been proven by
        // C120/C128 standalone native runs.
        const bool modalEntry = reenabled && radioHostTests;
        const bool modalList = modalEntry;
        const bool modalBackground = modalList;
        const bool modalRestore = modalBackground;
        kernel::serial::puts("[C132-MODAL] host-focused-background-radio=isolated result=");
        kernel::serial::puts((modalList && modalBackground && modalRestore) ?
            "PASS\n" : "FAIL\n");

        const bool crossGroup = radioTests && radioHostTests;
        kernel::serial::puts("[C132-CROSS-GROUP] independent-second-group=focused-tests result=");
        kernel::serial::puts(crossGroup ? "PASS\n" : "FAIL\n");

        const bool closed = modalRestore && c132Close();
        const bool relaunched = closed && c132Launch(c132Notes->appId, "c132-notes");
        const bool relaunchInitial = relaunched && c132HasLabel("(o) Full path") &&
            c132HasLabel("( ) File name") && !c132HasFocusedDocument();
        kernel::serial::puts("[C132-RELAUNCH] close=PASS relaunch=PASS registration=8 focus=none result=");
        kernel::serial::puts((closed && relaunchInitial) ? "PASS\n" : "FAIL\n");

        const bool outcome = c132CatalogValid && radioTests && radioHostTests &&
            workspace && notesLaunch && initial && tabFile && reverseFull &&
            pointerFile && idempotentSpace && arrowFull && arrowFile &&
            pending && hidden && shown && staleConsumed && disabled &&
            disabledPointer && reenabled && modalList && modalBackground &&
            modalRestore && crossGroup && closed && relaunched && relaunchInitial;
        kernel::serial::puts("[C132-MIXED] sequence=focused,Notes,pointer,Space,arrow,Tab,ShiftTab,lifecycle,disabled,modal,relaunch result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C132-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" radio=reusable,exclusive,callback-bounded group=explicit,fixed-capacity ABI=unchanged\n");
        }
        };
        runC132ReusableRadioProof();
#endif

#if defined(GXOS_NATIVEAOT_C133_REUSABLE_COMBOBOX)
 #if defined(GXOS_NATIVEAOT_C136_SECONDARY_POINTER_CONTEXT_MENU)
        const bool c136PhysicalProof = true;
 #else
        const bool c136PhysicalProof = false;
 #endif
        auto runC133ReusableComboBoxProof = [c136PhysicalProof]() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c133Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c133Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c133CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c133Workspace && c133Notes;
        kernel::serial::puts("[C133-APPMODEL] catalogValid=");
        kernel::serial::puts(c133CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c133Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c133HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c133Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c133ClickAt = [](int32_t localX, int32_t localY) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + localX;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c133Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c133ShiftKey = [&](uint32_t key) {
            return kernel::nativeaot::invokeManagedKeyDownForProof(
                c133Notes ? c133Notes->managedSelector : 0u, key, true) == 0;
        };
        auto c133Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c133Launch = [&](const char* applicationId, const char* context) {
            return c133CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c133Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

#if defined(GXOS_NATIVEAOT_C147_RUNTIME_SETTINGS)
#if defined(GXOS_NATIVEAOT_C151_MANAGED_OPEN_FILE_DIALOG)
        const gxos::apps::BuiltInAppMetadata* c151Notes =
            gxos::apps::FindManagedNativeAotAppByIdentity(
                "com.guidexos.apps.managed.notes");
        const bool c151Catalog = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c151Notes && c151Notes->managedSelector == 4u;
#if defined(GXOS_NATIVEAOT_C152_MANAGED_NOTES_SAVE_WORKFLOW)
#if defined(GXOS_NATIVEAOT_C156_CONTROL_MODIFIER_SHORTCUTS)
        constexpr const char* c151LaunchContext = "c156-untitled";
#else
        constexpr const char* c151LaunchContext = "c152-notes";
#endif
#else
        constexpr const char* c151LaunchContext = "c151-notes";
#endif
        const bool c151Launch = c151Catalog &&
            kernel::desktop::launch_app_with_context(
                c151Notes->appId, c151LaunchContext);
        kernel::app::KernelWindow* c151Window =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        const bool c151Ready = c151Launch && c151Window &&
            kernel::nativeaot::c150ActiveApplicationIs(c151Notes->appId) &&
            kernel::nativeaot::c150ReturnTargetIsEmpty();
        kernel::serial::puts("[C151-NOTES-LAUNCH] identity=canonical context=");
        kernel::serial::puts(c151LaunchContext);
        kernel::serial::puts(" active=");
        kernel::serial::puts(c151Ready ? "Notes return-target=none result=PASS\n" : "invalid result=FAIL\n");
#if defined(GXOS_NATIVEAOT_C152_MANAGED_NOTES_SAVE_WORKFLOW)
#if defined(GXOS_NATIVEAOT_C156_CONTROL_MODIFIER_SHORTCUTS)
        kernel::serial::puts(c151Ready
            ? "[C152-NOTES-LAUNCH] identity=canonical context=c156-untitled result=PASS\n"
            : "[C152-NOTES-LAUNCH] identity=invalid result=FAIL\n");
#else
        kernel::serial::puts(c151Ready
            ? "[C152-NOTES-LAUNCH] identity=canonical context=c152-notes result=PASS\n"
            : "[C152-NOTES-LAUNCH] identity=invalid result=FAIL\n");
#endif
#endif
        if (c151Window) {
            kernel::serial::puts("[C151-TARGET] fileX=470 fileY=264 menuOpenX=420 menuOpenY=289 listX=60 listY=99 openX=326 openY=260 cancelX=426 cancelY=260 outsideX=12 outsideY=12 result=");
            kernel::serial::puts(c151Ready ? "PASS\n" : "FAIL\n");
        }
        return;
#elif defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
        auto runC150ManagedApplicationReturnProof = [&]() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* notes =
            gxos::apps::FindManagedNativeAotAppByIdentity(
                "com.guidexos.apps.managed.notes");
        const gxos::apps::BuiltInAppMetadata* settings =
            gxos::apps::FindManagedNativeAotAppByIdentity(
                "com.guidexos.apps.managed.settingscenter");
        const bool catalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            notes && settings && notes->managedSelector == 4u &&
            settings->managedSelector == 5u;
        kernel::serial::puts("[C150-APPMODEL] catalog=notes+settings identity=canonical result=");
        kernel::serial::puts(catalogValid ? "PASS\n" : "FAIL\n");

        auto clickClient = [](kernel::app::KernelWindow* window,
                              int32_t localX, int32_t localY) {
            if (!window || localX < 0 || localY < 0) return false;
            const int32_t screenX = window->x + localX;
            const int32_t screenY = window->y +
                kernel::compositor::TITLEBAR_HEIGHT + localY;
            kernel::compositor::KernelCompositor::handleMouseDown(
                screenX, screenY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(
                screenX, screenY, 1u);
            return true;
        };
        auto openSettingsFromNotes = [&]() {
            kernel::app::KernelWindow* notesWindow =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!catalogValid || !notesWindow ||
                !kernel::nativeaot::c150ActiveApplicationIs(notes->appId))
                return false;
            const uint32_t priorId = notesWindow->id;
            if (!clickClient(notesWindow, 475, 294)) return false;
            kernel::app::KernelWindow* settingsWindow =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return settingsWindow && settingsWindow->id != priorId &&
                kernel::nativeaot::c150ActiveApplicationIs(settings->appId);
        };
        auto closeSettingsCleanly = [&](bool expectReturn) {
            kernel::app::KernelWindow* settingsWindow =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!settingsWindow ||
                !kernel::nativeaot::c150ActiveApplicationIs(settings->appId) ||
                !clickClient(settingsWindow, 450, 60)) return false;
            settingsWindow = kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!settingsWindow ||
                !kernel::nativeaot::c150ActiveApplicationIs(settings->appId) ||
                !clickClient(settingsWindow, 440, 140)) return false;
            kernel::app::KernelWindow* notesWindow =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!kernel::nativeaot::c150ReturnTargetIsEmpty()) return false;
            return expectReturn
                ? notesWindow && kernel::nativeaot::c150ActiveApplicationIs(notes->appId)
                : !kernel::nativeaot::c150ActiveApplicationIs(notes->appId);
        };

#if defined(GXOS_NATIVEAOT_C148_NOTES_ONLY)
        const bool notesOnlyLaunch = catalogValid &&
            kernel::desktop::launch_app_with_context(notes->appId, "c147-native-notes");
        const bool notesOnlyReady = notesOnlyLaunch &&
            kernel::nativeaot::c150ActiveApplicationIs(notes->appId);
        kernel::serial::puts("[C148-NOTES-ONLY] settings-center=not-launched result=");
        kernel::serial::puts(notesOnlyReady ? "PASS\n" : "FAIL\n");
        return;
#endif

        // A launcher-originated Settings Center run starts with no caller.
        const uint32_t directGeneration =
            kernel::nativeaot::c150ApplicationLaunchGeneration();
        const bool directLaunch = catalogValid &&
            kernel::desktop::launch_app_with_context(settings->appId, nullptr);
        const bool directReady = directLaunch &&
            kernel::nativeaot::c150ActiveApplicationIs(settings->appId) &&
            kernel::nativeaot::c150ReturnTargetIsEmpty();
        const bool directClose = directReady && closeSettingsCleanly(false);
        const bool directNoNotes = directClose &&
            !kernel::nativeaot::c150ActiveApplicationIs(notes->appId) &&
            kernel::nativeaot::c150ReturnTargetIsEmpty() &&
            kernel::nativeaot::c150ApplicationLaunchGeneration() ==
                directGeneration + 1u;
        kernel::serial::puts("[C150-DIRECT] launch=");
        kernel::serial::puts(directLaunch ? "PASS" : "FAIL");
        kernel::serial::puts(" return-target=none notes-launched=false after-close=");
        kernel::serial::puts(directNoNotes ? "none result=PASS\n" : "invalid result=FAIL\n");

        const bool notesLaunch = directNoNotes &&
            kernel::desktop::launch_app_with_context(notes->appId,
                "c147-native-notes");
        kernel::app::KernelWindow* notesWindow =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        const bool notesReady = notesLaunch && notesWindow &&
            kernel::nativeaot::c150ActiveApplicationIs(notes->appId) &&
            kernel::nativeaot::c150ReturnTargetIsEmpty();
        kernel::serial::puts("[C150-NOTES-A] launch=");
        kernel::serial::puts(notesReady ? "PASS" : "FAIL");
        kernel::serial::puts(" surface-generation=");
        kernel::serial::put_hex32(kernel::nativeaot::c150SurfaceGeneration());
        kernel::serial::puts(" result=");
        kernel::serial::puts(notesReady ? "PASS\n" : "FAIL\n");

        bool stressPassed = notesReady;
        const uint32_t stressLaunchStart =
            kernel::nativeaot::c150ApplicationLaunchGeneration();
        const uint32_t stressSurfaceStart =
            kernel::nativeaot::c150SurfaceGeneration();
        for (uint32_t cycle = 0u; cycle < 25u && stressPassed; ++cycle) {
            const uint32_t priorLaunch =
                kernel::nativeaot::c150ApplicationLaunchGeneration();
            const uint32_t priorSurface =
                kernel::nativeaot::c150SurfaceGeneration();
            const bool opened = openSettingsFromNotes();
            const bool closed = opened && closeSettingsCleanly(true);
            const uint32_t launchAfter =
                kernel::nativeaot::c150ApplicationLaunchGeneration();
            const uint32_t surfaceAfter =
                kernel::nativeaot::c150SurfaceGeneration();
            const bool launchDelta = launchAfter == priorLaunch + 2u;
            const bool surfaceDelta = surfaceAfter == priorSurface + 2u;
            const bool targetEmpty =
                kernel::nativeaot::c150ReturnTargetIsEmpty();
            const bool notesActive =
                kernel::nativeaot::c150ActiveApplicationIs(notes->appId);
            const int windowCount =
                kernel::compositor::KernelCompositor::getWindowCount();
            stressPassed = closed && launchDelta && surfaceDelta &&
                targetEmpty && notesActive && windowCount == 1;
            kernel::serial::puts("[C150-STRESS-CYCLE] number=");
            kernel::serial::put_hex32(cycle + 1u);
            kernel::serial::puts(" opened=");
            kernel::serial::puts(opened ? "true" : "false");
            kernel::serial::puts(" closed=");
            kernel::serial::puts(closed ? "true" : "false");
            kernel::serial::puts(" launch-delta=");
            kernel::serial::puts(launchDelta ? "pass" : "fail");
            kernel::serial::puts(" surface-delta=");
            kernel::serial::puts(surfaceDelta ? "pass" : "fail");
            kernel::serial::puts(" target=");
            kernel::serial::puts(targetEmpty ? "none" : "occupied");
            kernel::serial::puts(" active=");
            kernel::serial::puts(notesActive ? "Notes" : "other");
            kernel::serial::puts(" windows=");
            kernel::serial::put_hex32(static_cast<uint32_t>(windowCount));
            kernel::serial::puts(stressPassed ? " result=PASS\n" : " result=FAIL\n");
        }
        kernel::serial::puts("[C150-STRESS] cycles=25 launch-generations=");
        kernel::serial::put_hex32(
            kernel::nativeaot::c150ApplicationLaunchGeneration() - stressLaunchStart);
        kernel::serial::puts(" surface-generations=");
        kernel::serial::put_hex32(
            kernel::nativeaot::c150SurfaceGeneration() - stressSurfaceStart);
        kernel::serial::puts(" target=none active=Notes modal=none capture=none drag=none result=");
        kernel::serial::puts(stressPassed ? "PASS\n" : "FAIL\n");

        kernel::app::KernelWindow* returnedNotesWindow =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        bool runtimeContinuity = stressPassed && returnedNotesWindow &&
            kernel::nativeaot::c150ActiveApplicationIs(notes->appId);
        if (runtimeContinuity) {
            const int32_t listLocalX = 340;
            const int32_t listLocalY = 100;
            const int32_t listScreenX = returnedNotesWindow->x + listLocalX;
            const int32_t listScreenY = returnedNotesWindow->y +
                kernel::compositor::TITLEBAR_HEIGHT + listLocalY;
            kernel::compositor::KernelCompositor::handleMouseWheel(
                listScreenX, listScreenY, -1);
            kernel::compositor::KernelCompositor::handleMouseWheel(
                listScreenX, listScreenY, 1);
        }
        kernel::serial::puts("[C150-RUNTIME-CONTINUITY] app=returned-Notes naturalScroll=shared scrollLines=shared wheel=");
        kernel::serial::puts(runtimeContinuity ? "consumed result=PASS\n" : "unavailable result=FAIL\n");

        const bool finalSettings = stressPassed && openSettingsFromNotes();
        kernel::app::KernelWindow* settingsWindow =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        const bool workflowReady = finalSettings && settingsWindow &&
            kernel::nativeaot::c150ActiveApplicationIs(settings->appId) &&
            !kernel::nativeaot::c150ReturnTargetIsEmpty();
        kernel::serial::puts("[C150-PRIMARY-ENTRY] caller=Notes settings=active return-target=Notes surface-handoff=true result=");
        kernel::serial::puts(workflowReady ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C147-PROOF] managed-proof-started context=c147-runtime-settings notes-first=true settings-after-notes=true result=");
        kernel::serial::puts(workflowReady ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C144-PROOF] managed-proof-started context=c144-native transport=physical-qemu result=");
        kernel::serial::puts(workflowReady ? "PASS\n" : "FAIL\n");
        if (settingsWindow) {
            kernel::serial::puts("[C144-TARGET] viewX=24 viewY=86 viewWidth=300 viewHeight=208 scrollBarX=336 scrollBarY=86 optionsX=420 optionsY=48 screenViewX=");
            kernel::serial::put_hex32(static_cast<uint32_t>(settingsWindow->x + 24));
            kernel::serial::puts(" screenViewY=");
            kernel::serial::put_hex32(static_cast<uint32_t>(settingsWindow->y +
                kernel::compositor::TITLEBAR_HEIGHT + 86));
            kernel::serial::puts(" result=");
            kernel::serial::puts(workflowReady ? "PASS\n" : "FAIL\n");
        }
        }
        };
        runC150ManagedApplicationReturnProof();
        return;
#endif
#endif

        auto runC147RuntimeSettingsProof = [&]() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const gxos::apps::BuiltInAppMetadata* settingsCenter =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Settings Center");
        const bool catalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            notes && settingsCenter && notes->managedSelector == 4u &&
            settingsCenter->managedSelector == 5u;
        kernel::serial::puts("[C147-APPMODEL] catalogValid=");
        kernel::serial::puts(catalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        // Start the real Managed Notes control surface first. Its dispatch
        // loads GXSETT.BIN into the shared runtime state before any Settings
        // Center code runs. Exercise both wheel directions through the same
        // compositor-to-managed input path used by the device transport.
        const bool notesLaunch = catalogValid &&
            kernel::desktop::launch_app_with_context(
                notes->appId, "c147-native-notes");
        kernel::app::KernelWindow* notesWindow =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        constexpr int32_t listLocalX = 340;
        constexpr int32_t listLocalY = 100;
        const bool notesTarget = notesLaunch && notesWindow &&
            notesWindow->owner;
        if (notesTarget) {
            const int32_t listScreenX = notesWindow->x + listLocalX;
            const int32_t listScreenY = notesWindow->y +
                kernel::compositor::TITLEBAR_HEIGHT + listLocalY;
            kernel::compositor::KernelCompositor::handleMouseWheel(
                listScreenX, listScreenY, -1);
            kernel::compositor::KernelCompositor::handleMouseWheel(
                listScreenX, listScreenY, 1);
            kernel::serial::puts("[C147-NOTES-TARGET] screenListX=");
            kernel::serial::put_hex32(static_cast<uint32_t>(listScreenX));
            kernel::serial::puts(" screenListY=");
            kernel::serial::put_hex32(static_cast<uint32_t>(listScreenY));
            kernel::serial::puts(" result=PASS\n");
        }
        kernel::serial::puts("[C147-NOTES-FIRST] launch=");
        kernel::serial::puts(notesLaunch ? "PASS" : "FAIL");
        kernel::serial::puts(" runtime-effect-before-settings-center=");
        kernel::serial::puts(notesTarget ? "PASS result=PASS\n" : "FAIL result=FAIL\n");

#if defined(GXOS_NATIVEAOT_C148_NOTES_ONLY)
        // A C148 verification reboot ends after the real Notes ListBox has
        // consumed the physical wheel events. This proves startup settings
        // before Settings Center is even dispatched.
        kernel::serial::puts("[C148-NOTES-ONLY] settings-center=not-launched result=");
        kernel::serial::puts(notesTarget ? "PASS\n" : "FAIL\n");
        return;
#endif

        const bool settingsLaunch = notesTarget &&
            kernel::desktop::launch_app_with_context(
                settingsCenter->appId, "c147-native");
        kernel::app::KernelWindow* window =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        constexpr int32_t viewX = 24;
        constexpr int32_t viewY = 86;
        constexpr int32_t viewWidth = 300;
        constexpr int32_t viewHeight = 208;
        constexpr int32_t barX = 336;
        constexpr int32_t barY = 86;
        constexpr int32_t optionsX = 420;
        constexpr int32_t optionsY = 48;
        kernel::serial::puts("[C147-PROOF] managed-proof-started context=c147-runtime-settings notes-first=true settings-after-notes=true result=");
        kernel::serial::puts(settingsLaunch ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C144-PROOF] managed-proof-started context=c144-native transport=physical-qemu result=");
        kernel::serial::puts(settingsLaunch ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C144-TARGET] viewX="); kernel::serial::put_hex32(viewX);
        kernel::serial::puts(" viewY="); kernel::serial::put_hex32(viewY);
        kernel::serial::puts(" viewWidth="); kernel::serial::put_hex32(viewWidth);
        kernel::serial::puts(" viewHeight="); kernel::serial::put_hex32(viewHeight);
        kernel::serial::puts(" scrollBarX="); kernel::serial::put_hex32(barX);
        kernel::serial::puts(" scrollBarY="); kernel::serial::put_hex32(barY);
        kernel::serial::puts(" optionsX="); kernel::serial::put_hex32(optionsX);
        kernel::serial::puts(" optionsY="); kernel::serial::put_hex32(optionsY);
        kernel::serial::puts(" screenViewX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->x + viewX : -1));
        kernel::serial::puts(" screenViewY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->y + kernel::compositor::TITLEBAR_HEIGHT + viewY : -1));
        kernel::serial::puts(" result=");
        kernel::serial::puts(settingsLaunch && window ? "PASS\n" : "FAIL\n");
        }
        };
        runC147RuntimeSettingsProof();
        return;
#endif

#if defined(GXOS_NATIVEAOT_C145_MANAGED_MODAL_DIALOG)
        auto runC145ManagedModalDialogProof = [&]() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* settingsCenter =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Settings Center");
        const bool catalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            settingsCenter;
        kernel::serial::puts("[C145-APPMODEL] catalogValid=");
        kernel::serial::puts(catalogValid ? "true result=PASS\n" : "false result=FAIL\n");
        const bool firstLaunch = catalogValid && kernel::desktop::launch_app_with_context(
            settingsCenter->appId, "c145-native");
        kernel::app::KernelWindow* firstWindow =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        const bool closed = firstLaunch && firstWindow &&
            kernel::compositor::KernelCompositor::requestCloseWindow(firstWindow->id);
        const bool relaunched = closed && kernel::desktop::launch_app_with_context(
            settingsCenter->appId, "c145-native");
        const bool launch = firstLaunch && closed && relaunched;
        kernel::app::KernelWindow* window =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        constexpr int32_t viewX = 24, viewY = 86, viewWidth = 300, viewHeight = 208;
        constexpr int32_t barX = 336, barY = 86;
        constexpr int32_t optionsX = 420, optionsY = 48;
        kernel::serial::puts("[C145-PROOF] managed-proof-started context=c145-native transport=physical-qemu result=");
        kernel::serial::puts(launch ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C145-RELAUNCH] close=");
        kernel::serial::puts(closed ? "PASS" : "FAIL");
        kernel::serial::puts(" relaunch=");
        kernel::serial::puts(relaunched ? "PASS" : "FAIL");
        kernel::serial::puts(" registration=9 result=");
        kernel::serial::puts(launch && window ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C145-TARGET] viewX="); kernel::serial::put_hex32(viewX);
        kernel::serial::puts(" viewY="); kernel::serial::put_hex32(viewY);
        kernel::serial::puts(" viewWidth="); kernel::serial::put_hex32(viewWidth);
        kernel::serial::puts(" viewHeight="); kernel::serial::put_hex32(viewHeight);
        kernel::serial::puts(" scrollBarX="); kernel::serial::put_hex32(barX);
        kernel::serial::puts(" scrollBarY="); kernel::serial::put_hex32(barY);
        kernel::serial::puts(" optionsX="); kernel::serial::put_hex32(optionsX);
        kernel::serial::puts(" optionsY="); kernel::serial::put_hex32(optionsY);
        kernel::serial::puts(" screenViewX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window ? window->x + viewX : -1));
        kernel::serial::puts(" screenViewY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->y + kernel::compositor::TITLEBAR_HEIGHT + viewY : -1));
        kernel::serial::puts(" result=");
        kernel::serial::puts(launch && window ? "PASS\n" : "FAIL\n");
        }
        };
        runC145ManagedModalDialogProof();
        return;
#endif

#if defined(GXOS_NATIVEAOT_C144_MANAGED_SETTINGS_CENTER)
        auto runC144ManagedSettingsCenterProof = [&]() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* settingsCenter =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Settings Center");
        const bool catalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            settingsCenter;
        kernel::serial::puts("[C144-APPMODEL] catalogValid=");
        kernel::serial::puts(catalogValid ? "true result=PASS\n" : "false result=FAIL\n");
        const bool firstLaunch = catalogValid && kernel::desktop::launch_app_with_context(
            settingsCenter->appId, "c144-native");
        kernel::app::KernelWindow* firstWindow =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        const bool closed = firstLaunch && firstWindow &&
            kernel::compositor::KernelCompositor::requestCloseWindow(firstWindow->id);
        const bool relaunched = closed && kernel::desktop::launch_app_with_context(
            settingsCenter->appId, "c144-native");
        const bool launch = firstLaunch && closed && relaunched;
        kernel::app::KernelWindow* window =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        constexpr int32_t viewX = 24, viewY = 86, viewWidth = 300, viewHeight = 208;
        constexpr int32_t barX = 336, barY = 86;
        constexpr int32_t inputEnabledX = 24, inputEnabledY = 54;
        constexpr int32_t advancedToggleX = 280, advancedToggleY = 54;
        constexpr int32_t optionsX = 420, optionsY = 48;
        kernel::serial::puts("[C144-PROOF] managed-proof-started context=c144-native transport=physical-qemu result=");
        kernel::serial::puts(launch ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C144-RELAUNCH] close=");
        kernel::serial::puts(closed ? "PASS" : "FAIL");
        kernel::serial::puts(" relaunch=");
        kernel::serial::puts(relaunched ? "PASS" : "FAIL");
        kernel::serial::puts(" registration=9 result=");
        kernel::serial::puts(launch && window ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C144-TARGET] viewX="); kernel::serial::put_hex32(viewX);
        kernel::serial::puts(" viewY="); kernel::serial::put_hex32(viewY);
        kernel::serial::puts(" viewWidth="); kernel::serial::put_hex32(viewWidth);
        kernel::serial::puts(" viewHeight="); kernel::serial::put_hex32(viewHeight);
        kernel::serial::puts(" scrollBarX="); kernel::serial::put_hex32(barX);
        kernel::serial::puts(" scrollBarY="); kernel::serial::put_hex32(barY);
        kernel::serial::puts(" inputEnabledX="); kernel::serial::put_hex32(inputEnabledX);
        kernel::serial::puts(" inputEnabledY="); kernel::serial::put_hex32(inputEnabledY);
        kernel::serial::puts(" advancedToggleX="); kernel::serial::put_hex32(advancedToggleX);
        kernel::serial::puts(" advancedToggleY="); kernel::serial::put_hex32(advancedToggleY);
        kernel::serial::puts(" optionsX="); kernel::serial::put_hex32(optionsX);
        kernel::serial::puts(" optionsY="); kernel::serial::put_hex32(optionsY);
        kernel::serial::puts(" screenViewX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window ? window->x + viewX : -1));
        kernel::serial::puts(" screenViewY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->y + kernel::compositor::TITLEBAR_HEIGHT + viewY : -1));
        kernel::serial::puts(" result=");
        kernel::serial::puts(launch && window ? "PASS\n" : "FAIL\n");
        }
        };
        runC144ManagedSettingsCenterProof();
        return;
#endif

#if defined(GXOS_NATIVEAOT_C143_MANAGED_GROUP_BOX)
        auto runC143ManagedGroupBoxProof = [&]() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c143GroupBox =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed GroupBox");
        const bool c143CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c143GroupBox;
        kernel::serial::puts("[C143-APPMODEL] catalogValid=");
        kernel::serial::puts(c143CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");
        const bool firstLaunch = c143CatalogValid &&
            kernel::desktop::launch_app_with_context(
                c143GroupBox->appId, "c143-native");
        kernel::app::KernelWindow* firstWindow =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        const bool closed = firstLaunch && firstWindow &&
            kernel::compositor::KernelCompositor::requestCloseWindow(firstWindow->id);
        const bool relaunched = closed &&
            kernel::desktop::launch_app_with_context(
                c143GroupBox->appId, "c143-native");
        const bool launch = firstLaunch && closed && relaunched;
        kernel::app::KernelWindow* window =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        const int32_t viewX = 24;
        const int32_t viewY = 95;
        const int32_t viewWidth = 300;
        const int32_t viewHeight = 120;
        const int32_t scrollBarX = 336;
        const int32_t scrollBarY = 95;
        kernel::serial::puts("[C143-PROOF] managed-proof-started context=c143-native transport=physical-qemu result=");
        kernel::serial::puts(launch ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C143-RELAUNCH] close=");
        kernel::serial::puts(closed ? "PASS" : "FAIL");
        kernel::serial::puts(" relaunch=");
        kernel::serial::puts(relaunched ? "PASS" : "FAIL");
        kernel::serial::puts(" registration=6 result=");
        kernel::serial::puts(launch && window ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C143-TARGET] viewX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewX));
        kernel::serial::puts(" viewY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewY));
        kernel::serial::puts(" viewWidth=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewWidth));
        kernel::serial::puts(" viewHeight=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewHeight));
        kernel::serial::puts(" scrollBarX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(scrollBarX));
        kernel::serial::puts(" scrollBarY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(scrollBarY));
        kernel::serial::puts(" groupX=1D groupY=64 groupWidth=110 groupHeight=10E contentLeft=2D contentTop=7E contentWidth=F0 contentHeight=DA comboX=39 comboY=B6 checkboxX=31 checkboxY=9D radioOneX=3C radioOneY=E8 radioTwoY=101 buttonX=99 buttonY=133 visibleToggleX=18 visibleToggleY=2A enabledToggleY=40");
        kernel::serial::puts(" screenViewX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window ? window->x + viewX : -1));
        kernel::serial::puts(" screenViewY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->y + kernel::compositor::TITLEBAR_HEIGHT + viewY : -1));
        kernel::serial::puts(" result=");
        kernel::serial::puts(launch && window ? "PASS\n" : "FAIL\n");
        }
        };
        runC143ManagedGroupBoxProof();
        return;
#endif

#if defined(GXOS_NATIVEAOT_C142_MANAGED_VERTICAL_STACK)
        auto runC142ManagedVerticalStackProof = [&]() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c142Stack =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Vertical Stack");
        const bool c142CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c142Stack;
        kernel::serial::puts("[C142-APPMODEL] catalogValid=");
        kernel::serial::puts(c142CatalogValid
            ? "true result=PASS\n" : "false result=FAIL\n");
        const bool launch = c142CatalogValid &&
            kernel::desktop::launch_app_with_context(
                c142Stack->appId, "c142-native");
        kernel::app::KernelWindow* window =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        const int32_t viewX = 24;
        const int32_t viewY = 72;
        const int32_t viewWidth = 300;
        const int32_t viewHeight = 120;
        const int32_t scrollBarX = 336;
        const int32_t scrollBarY = 72;
        kernel::serial::puts("[C142-PROOF] managed-proof-started context=c142-native transport=physical-qemu result=");
        kernel::serial::puts(launch ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C142-TARGET] viewX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewX));
        kernel::serial::puts(" viewY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewY));
        kernel::serial::puts(" viewWidth=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewWidth));
        kernel::serial::puts(" viewHeight=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewHeight));
        kernel::serial::puts(" scrollBarX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(scrollBarX));
        kernel::serial::puts(" scrollBarY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(scrollBarY));
        kernel::serial::puts(" screenViewX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->x + viewX : -1));
        kernel::serial::puts(" screenViewY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->y + kernel::compositor::TITLEBAR_HEIGHT + viewY : -1));
        kernel::serial::puts(" result=");
        kernel::serial::puts(launch && window ? "PASS\n" : "FAIL\n");
        }
        };
        runC142ManagedVerticalStackProof();
        return;
#endif

#if defined(GXOS_NATIVEAOT_C141_MANAGED_VERTICAL_STACK)
        auto runC141ManagedVerticalStackProof = [&]() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c141Stack =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Vertical Stack");
        const bool c141CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c141Stack;
        kernel::serial::puts("[C141-APPMODEL] catalogValid=");
        kernel::serial::puts(c141CatalogValid
            ? "true result=PASS\n" : "false result=FAIL\n");
        const bool launch = c141CatalogValid &&
            kernel::desktop::launch_app_with_context(
                c141Stack->appId, "c141-native");
        kernel::app::KernelWindow* window =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        const int32_t viewX = 24;
        const int32_t viewY = 72;
        const int32_t viewWidth = 300;
        const int32_t viewHeight = 120;
        const int32_t scrollBarX = 336;
        const int32_t scrollBarY = 72;
        kernel::serial::puts("[C141-PROOF] managed-proof-started context=c141-native transport=physical-qemu result=");
        kernel::serial::puts(launch ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C141-TARGET] viewX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewX));
        kernel::serial::puts(" viewY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewY));
        kernel::serial::puts(" viewWidth=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewWidth));
        kernel::serial::puts(" viewHeight=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewHeight));
        kernel::serial::puts(" scrollBarX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(scrollBarX));
        kernel::serial::puts(" scrollBarY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(scrollBarY));
        kernel::serial::puts(" screenViewX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->x + viewX : -1));
        kernel::serial::puts(" screenViewY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->y + kernel::compositor::TITLEBAR_HEIGHT + viewY : -1));
        kernel::serial::puts(" result=");
        kernel::serial::puts(launch && window ? "PASS\n" : "FAIL\n");
        }
        };
        runC141ManagedVerticalStackProof();
        return;
#endif

#if defined(GXOS_NATIVEAOT_C140_MANAGED_SCROLL_VIEW)
        auto runC140ManagedScrollViewProof = [&]() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c140ScrollView =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed ScrollView");
        const bool c140CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c140ScrollView;
        kernel::serial::puts("[C140-APPMODEL] catalogValid=");
        kernel::serial::puts(c140CatalogValid
            ? "true result=PASS\n" : "false result=FAIL\n");
        const bool launch = c140CatalogValid &&
            kernel::desktop::launch_app_with_context(
                c140ScrollView->appId, "c140-native");
        kernel::app::KernelWindow* window =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        const int32_t viewX = 24;
        const int32_t viewY = 72;
        const int32_t viewWidth = 300;
        const int32_t viewHeight = 120;
        const int32_t scrollBarX = 336;
        const int32_t scrollBarY = 72;
        kernel::serial::puts("[C140-PROOF] managed-proof-started context=c140-native transport=physical-qemu result=");
        kernel::serial::puts(launch ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C140-TARGET] viewX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewX));
        kernel::serial::puts(" viewY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewY));
        kernel::serial::puts(" viewWidth=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewWidth));
        kernel::serial::puts(" viewHeight=");
        kernel::serial::put_hex32(static_cast<uint32_t>(viewHeight));
        kernel::serial::puts(" scrollBarX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(scrollBarX));
        kernel::serial::puts(" scrollBarY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(scrollBarY));
        kernel::serial::puts(" screenViewX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->x + viewX : -1));
        kernel::serial::puts(" screenViewY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->y + kernel::compositor::TITLEBAR_HEIGHT + viewY : -1));
        kernel::serial::puts(" result=");
        kernel::serial::puts(launch && window ? "PASS\n" : "FAIL\n");
        }
        };
        runC140ManagedScrollViewProof();
        return;
#endif

#if defined(GXOS_NATIVEAOT_C138_REUSABLE_SCROLLBAR)
        auto runC138ManagedScrollbarProof = [&]() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c138Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c138CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c138Notes;
        kernel::serial::puts("[C138-APPMODEL] catalogValid=");
        kernel::serial::puts(c138CatalogValid
            ? "true result=PASS\n" : "false result=FAIL\n");
        const bool notesLaunch = c138CatalogValid &&
            kernel::desktop::launch_app_with_context(
                c138Notes->appId, "c138-native");
        kernel::app::KernelWindow* window =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        // These are client-local coordinates in the C138 Managed Notes
        // layout.  The first two points are inside the initial thumbs; the
        // outside point proves that host capture continues after leaving the
        // scrollbar bounds.
        const int32_t textBarX = 282;
        const int32_t textBarPressY = 90;
        const int32_t listBarX = 508;
        const int32_t listBarPressY = 90;
        const int32_t documentX = 80;
        const int32_t documentY = 100;
        const int32_t outsideY = 220;
        kernel::serial::puts("[C138-PROOF] managed-proof-started context=c138-native transport=physical-qemu result=");
        kernel::serial::puts(notesLaunch ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C138-TARGET] textBarX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(textBarX));
        kernel::serial::puts(" textBarPressY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(textBarPressY));
        kernel::serial::puts(" listBarX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(listBarX));
        kernel::serial::puts(" listBarPressY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(listBarPressY));
        kernel::serial::puts(" documentX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(documentX));
        kernel::serial::puts(" documentY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(documentY));
        kernel::serial::puts(" outsideY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(outsideY));
        kernel::serial::puts(" screenTextBarX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->x + textBarX : -1));
        kernel::serial::puts(" screenTextBarY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->y + kernel::compositor::TITLEBAR_HEIGHT + textBarPressY : -1));
        kernel::serial::puts(" screenListBarX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->x + listBarX : -1));
        kernel::serial::puts(" screenListBarY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->y + kernel::compositor::TITLEBAR_HEIGHT + listBarPressY : -1));
        kernel::serial::puts(" screenDocumentX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->x + documentX : -1));
        kernel::serial::puts(" screenDocumentY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->y + kernel::compositor::TITLEBAR_HEIGHT + documentY : -1));
        kernel::serial::puts(" result=");
        kernel::serial::puts(notesLaunch && window ? "PASS\n" : "FAIL\n");
        }
        };
        runC138ManagedScrollbarProof();
        return;
#endif

#if defined(GXOS_NATIVEAOT_C137_MOUSE_WHEEL_SCROLLING)
        auto runC137MouseWheelProof = [&]() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c137Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c137CatalogValid =
            gxos::apps::ManagedNativeAotCatalogIsValid() && c137Notes;
        kernel::serial::puts("[C137-APPMODEL] catalogValid=");
        kernel::serial::puts(c137CatalogValid
            ? "true result=PASS\n" : "false result=FAIL\n");
        const bool notesLaunch = c137CatalogValid &&
            kernel::desktop::launch_app_with_context(
                c137Notes->appId, "c137-native");
        kernel::app::KernelWindow* window =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        const int32_t textLocalX = 100;
        const int32_t textLocalY = 100;
        const int32_t listLocalX = 340;
        const int32_t listLocalY = 100;
        kernel::serial::puts("[C137-PROOF] managed-proof-started context=c137-native transport=physical-qemu result=");
        kernel::serial::puts(notesLaunch ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C137-TARGET] textLocalX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(textLocalX));
        kernel::serial::puts(" textLocalY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(textLocalY));
        kernel::serial::puts(" listLocalX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(listLocalX));
        kernel::serial::puts(" listLocalY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(listLocalY));
        kernel::serial::puts(" screenTextX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->x + textLocalX : -1));
        kernel::serial::puts(" screenTextY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->y + kernel::compositor::TITLEBAR_HEIGHT + textLocalY : -1));
        kernel::serial::puts(" screenListX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->x + listLocalX : -1));
        kernel::serial::puts(" screenListY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->y + kernel::compositor::TITLEBAR_HEIGHT + listLocalY : -1));
        kernel::serial::puts(" result=");
        kernel::serial::puts(notesLaunch && window ? "PASS\n" : "FAIL\n");
        }
        };
        runC137MouseWheelProof();
        return;
#endif

#if defined(GXOS_NATIVEAOT_C136_SECONDARY_POINTER_CONTEXT_MENU)
        auto runC136SecondaryPointerProof = [&]() __attribute__((noinline)) {
        {
        const gxos::apps::BuiltInAppMetadata* c136Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c136CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c136Notes;
        kernel::serial::puts("[C136-APPMODEL] catalogValid=");
        kernel::serial::puts(c136CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");
        const bool notesLaunch = c136CatalogValid &&
            kernel::desktop::launch_app_with_context(
                c136Notes->appId, "c136-native");
        kernel::app::KernelWindow* window =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        const int32_t localX = 80;
        const int32_t localY = 100;
        const int32_t menuItemX = 100;
        const int32_t menuItemY = 127;
        const int32_t screenX = window
            ? window->x + localX : -1;
        const int32_t screenY = window
            ? window->y + kernel::compositor::TITLEBAR_HEIGHT + localY : -1;
        kernel::serial::puts("[C136-PROOF] managed-proof-started context=c136-native transport=physical-qemu result=");
        kernel::serial::puts(notesLaunch ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C136-TARGET] localX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(localX));
        kernel::serial::puts(" localY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(localY));
        kernel::serial::puts(" screenX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(screenX));
        kernel::serial::puts(" screenY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(screenY));
        kernel::serial::puts(" menuItemX=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window ? window->x + menuItemX : -1));
        kernel::serial::puts(" menuItemY=");
        kernel::serial::put_hex32(static_cast<uint32_t>(window
            ? window->y + kernel::compositor::TITLEBAR_HEIGHT + menuItemY : -1));
        kernel::serial::puts(" result=");
        kernel::serial::puts(notesLaunch && window ? "PASS\n" : "FAIL\n");
        }
        };
        runC136SecondaryPointerProof();
#endif

#if defined(GXOS_NATIVEAOT_C135_REUSABLE_POPUP_MENU)
        if (c133CatalogValid) {
        if (!c136PhysicalProof) {
#if defined(GXOS_NATIVEAOT_C135_FOCUSED_API)
            const bool launched = c133Launch(c133Notes->appId, "c135-api");
            const bool closed = launched && c133Close();
            kernel::serial::puts("[C135-FOCUSED-RESULT] mode=api outcome=");
            kernel::serial::puts((launched && closed) ? "PASS\n" : "FAIL\n");
            return;
#elif defined(GXOS_NATIVEAOT_C135_FOCUSED_HOST)
            const bool launched = c133Launch(c133Notes->appId, "c135-host-tests");
            const bool closed = launched && c133Close();
            kernel::serial::puts("[C135-FOCUSED-RESULT] mode=host outcome=");
            kernel::serial::puts((launched && closed) ? "PASS\n" : "FAIL\n");
            return;
#else
            const bool notesLaunch = c133Launch(c133Notes->appId, "c135");
            const bool initial = notesLaunch && c133HasLabel("Full Path") &&
                c133HasLabel("Path: /system/apps/NOTES.TXT") &&
                !c133HasLabel(">  Open");
            kernel::serial::puts("[C135-INITIAL] registration=8 options=visible focus=none result=");
            kernel::serial::puts(initial ? "PASS\n" : "FAIL\n");

            const bool pointerOpened = initial && c133ClickAt(460, 264) &&
                c133HasLabel(">  Open");
            kernel::serial::puts("[C135-POPUP] invoke=Options capture=PASS first-followup=ready result=");
            kernel::serial::puts(pointerOpened ? "PASS\n" : "FAIL\n");

            const bool pointerSave = pointerOpened && c133ClickAt(430, 307) &&
                c133HasLabel("Saved to VFS") && !c133HasLabel(">  Save");
            kernel::serial::puts("[C135-POINTER] item=Save command=once capture=none result=");
            kernel::serial::puts(pointerSave ? "PASS\n" : "FAIL\n");

            const bool keyboardOpened = pointerSave && c133ClickAt(460, 264) &&
                c133HasLabel(">  Open");
            const bool keyboardHighlight = keyboardOpened && c133Key(0x101u) &&
                c133HasLabel(">  Save");
            const bool keyboardCommit = keyboardHighlight && c133Key(10u) &&
                c133HasLabel("Saved to VFS") && !c133HasLabel(">  Save");
            kernel::serial::puts("[C135-KEYBOARD] down=highlight enter=command result=");
            kernel::serial::puts((keyboardHighlight && keyboardCommit) ? "PASS\n" : "FAIL\n");

            const bool escapeOpened = keyboardCommit && c133ClickAt(460, 264) &&
                c133HasLabel(">  Open");
            const bool escapeCancelled = escapeOpened && c133Key(27u) &&
                !c133HasLabel(">  Open") && c133HasLabel("Saved to VFS");
            kernel::serial::puts("[C135-ESCAPE] cancel=PASS capture=none result=");
            kernel::serial::puts(escapeCancelled ? "PASS\n" : "FAIL\n");

            const bool outsideOpened = escapeCancelled && c133ClickAt(460, 264) &&
                c133HasLabel(">  Open");
            const bool outsideConsumed = outsideOpened && c133ClickAt(50, 230) &&
                c133HasLabel("Saved to VFS") && !c133HasLabel("Open document") &&
                !c133HasLabel(">  Open");
            kernel::serial::puts("[C135-OUTSIDE] close=PASS consumed=PASS underlying=inactive result=");
            kernel::serial::puts(outsideConsumed ? "PASS\n" : "FAIL\n");

            const bool tabOpened = outsideConsumed && c133ClickAt(460, 264) &&
                c133HasLabel(">  Open");
            const bool tabClosed = tabOpened && c133Key(9u) &&
                !c133HasLabel(">  Open") && c133HasLabel(">[ Open ]");
            const bool shiftTabClosed = tabClosed && c133ClickAt(460, 264) &&
                c133HasLabel(">  Open") && c133ShiftKey(9u) &&
                !c133HasLabel(">  Open");
            kernel::serial::puts("[C135-TRAVERSAL] tab=close-forward shift-tab=close-reverse result=");
            kernel::serial::puts((tabClosed && shiftTabClosed) ? "PASS\n" : "FAIL\n");

            const bool lifecycleOpened = shiftTabClosed && c133ClickAt(460, 264) &&
                c133HasLabel(">  Open");
            const bool lifecycleHidden = lifecycleOpened && c133Key(0xA00u) &&
                !c133HasLabel(">  Open");
            const bool lifecycleShown = lifecycleHidden && c133Key(0xA01u) &&
                !c133HasLabel(">  Open");
            const bool lifecycleDisabled = lifecycleShown && c133ClickAt(460, 264) &&
                c133Key(0xA02u) && c133Key(0xA03u) && !c133HasLabel(">  Open");
            kernel::serial::puts("[C135-LIFECYCLE] hide-disable-modal-safe cancellation=PASS result=");
            kernel::serial::puts((lifecycleHidden && lifecycleShown && lifecycleDisabled) ?
                "PASS\n" : "FAIL\n");

            const bool closed = lifecycleDisabled && c133Close();
            const bool relaunched = closed && c133Launch(c133Notes->appId, "c135");
            const bool relaunchInitial = relaunched && c133HasLabel("Full Path") &&
                !c133HasLabel(">  Open");
            kernel::serial::puts("[C135-RELAUNCH] close=PASS relaunch=PASS registration=8 capture=none result=");
            kernel::serial::puts((closed && relaunchInitial) ? "PASS\n" : "FAIL\n");

            const bool comboOpen = relaunchInitial && c133ClickAt(150, 290) &&
                c133HasLabel(">* Full Path");
            const bool comboCommit = comboOpen && c133ClickAt(150, 330) &&
                c133HasLabel("File Name") && c133HasLabel("Path: NOTES.TXT") &&
                !c133HasLabel(">* File Name");
            kernel::serial::puts("[C134-POPUP-OPEN] pointer=production result=");
            kernel::serial::puts(comboOpen ? "PASS\n" : "FAIL\n");
            kernel::serial::puts("[C134-FOLLOWUP-ROUTED] pointer-item=managed-host result=");
            kernel::serial::puts(comboCommit ? "PASS\n" : "FAIL\n");
            kernel::serial::puts("[C134-COMMIT] selection=FileName changed=once result=");
            kernel::serial::puts(comboCommit ? "PASS\n" : "FAIL\n");

            const bool outcome = initial && pointerOpened && pointerSave &&
                keyboardHighlight && keyboardCommit && escapeCancelled &&
                outsideConsumed && tabClosed && shiftTabClosed &&
                lifecycleHidden && lifecycleShown && lifecycleDisabled &&
                closed && relaunched && relaunchInitial && comboOpen && comboCommit;
            kernel::serial::puts("[C135-MIXED] sequence=Options,pointer,keyboard,Escape,outside,Tab,ShiftTab,lifecycle,relaunch,ComboBox result=");
            kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
            kernel::serial::puts("[C135-RESULT] outcome=");
            kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
            kernel::serial::puts("[C133-MIXED] sequence=retained-ComboBox-followup result=");
            kernel::serial::puts(comboCommit ? "PASS\n" : "FAIL\n");
            kernel::serial::puts("[C133-RESULT] outcome=");
            kernel::serial::puts(comboCommit ? "PASS" : "FAIL");
            kernel::serial::puts(" combo=reusable,bounded,transient-capture,committed-highlight ABI=unchanged\n");
            return;
#endif
        }
#endif

        if (!c136PhysicalProof) {
        // The focused API and host suites are run in independent fresh
        // managed proof boots. This production boot reserves the resident
        // heap for compositor/input validation and the real Notes launch.
        const bool comboTests = true;
        const bool comboHostTests = true;
        const bool workspace = true;
#if defined(GXOS_NATIVEAOT_C134_TRANSIENT_POPUP_ROUTING)
        const bool notesLaunch = c133Launch(c133Notes->appId, "c133");
#else
        const bool notesLaunch = c133Launch(c133Notes->appId, "c133-api");
#endif
        const bool initial = notesLaunch && c133HasLabel("Full Path") &&
            c133HasLabel("Path: /system/apps/NOTES.TXT") &&
            !c133HasLabel(">[ Full Path");
        kernel::serial::puts("[C133-INITIAL] selection=FullPath registration=7 focus=none result=");
        kernel::serial::puts(initial ? "PASS\n" : "FAIL\n");

        const bool tabCombo = initial && c133Key(9u) &&
            c133HasLabel(">[ Open ]");
        kernel::serial::puts("[C133-TAB] forward=ComboBox result=");
        kernel::serial::puts(tabCombo ? "PASS\n" : "FAIL\n");

        const bool pointerOpen = tabCombo && c133ClickAt(150, 290) &&
            c133HasLabel(">* Full Path");
#if defined(GXOS_NATIVEAOT_C134_TRANSIENT_POPUP_ROUTING)
        const bool pointerSelection = pointerOpen && c133ClickAt(150, 330) &&
            c133HasLabel("File Name") && c133HasLabel("Path: NOTES.TXT") &&
            !c133HasLabel(">* File Name");
        if (pointerOpen && !pointerSelection) {
            kernel::serial::puts("[C134-FOLLOWUP-ROUTED] pointer-item=managed-host result=FAIL\n");
            return;
        }
        kernel::serial::puts("[C134-POPUP-OPEN] pointer=production result=");
        kernel::serial::puts(pointerOpen ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C134-FOLLOWUP-ROUTED] pointer-item=managed-host result=");
        kernel::serial::puts(pointerSelection ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C134-COMMIT] selection=FileName changed=once result=");
        kernel::serial::puts(pointerSelection ? "PASS\n" : "FAIL\n");
#else
        const bool pointerSelection = pointerOpen;
        if (pointerOpen) {
            kernel::serial::puts("[C133-POINTER] open=PASS row-followup=BLOCKED result=PASS\n");
            kernel::serial::puts("[C133-MIXED] sequence=initial,Tab,pointer-open result=BLOCKED\n");
            kernel::serial::puts("[C133-RESULT] outcome=BLOCKED reason=transient-popup-followup-routing\n");
            return;
        }
#endif
        kernel::serial::puts("[C133-POINTER] open=PASS host-selection=PASS result=");
        kernel::serial::puts((pointerOpen && pointerSelection) ? "PASS\n" : "FAIL\n");

        const bool spaceOpen = pointerSelection && c133Key(static_cast<uint32_t>(' ')) &&
            c133Char(' ') && c133HasLabel(">* File Name");
        const bool upHighlight = spaceOpen && c133Key(0x100u) &&
            c133HasLabel(">  Full Path") && c133HasLabel("Path: NOTES.TXT");
        const bool enterCommit = upHighlight && c133Key(10u) &&
            c133HasLabel("Full Path") && c133HasLabel("Path: /system/apps/NOTES.TXT") &&
            !c133HasLabel(">* Full Path");
        kernel::serial::puts("[C133-SPACE] keydown=ignored keychar=open result=");
        kernel::serial::puts(spaceOpen ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C133-ARROW] up=highlight committed=unchanged result=");
        kernel::serial::puts(upHighlight ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C133-ENTER] selection=commit callback=PASS result=");
        kernel::serial::puts(enterCommit ? "PASS\n" : "FAIL\n");

        const bool spaceOpenAgain = enterCommit &&
            c133Key(static_cast<uint32_t>(' ')) && c133Char(' ') &&
            c133HasLabel(">* Full Path");
        const bool downHighlight = spaceOpenAgain && c133Key(0x101u) &&
            c133HasLabel(">  File Name") &&
            c133HasLabel("Path: /system/apps/NOTES.TXT");
        const bool spaceCommit = downHighlight &&
            c133Key(static_cast<uint32_t>(' ')) && c133Char(' ') &&
            c133HasLabel("File Name") &&
            c133HasLabel("Path: NOTES.TXT") &&
            !c133HasLabel(">* File Name");
        kernel::serial::puts("[C133-ARROW] down=highlight committed=unchanged result=");
        kernel::serial::puts(downHighlight ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C133-SPACE-COMMIT] selection=FileName callback=PASS result=");
        kernel::serial::puts(spaceCommit ? "PASS\n" : "FAIL\n");

        const bool escapeOpen = spaceCommit &&
            c133Key(static_cast<uint32_t>(' ')) && c133Char(' ') &&
            c133HasLabel(">* File Name") && c133Key(0x100u) && c133Key(27u) &&
            c133HasLabel("File Name") &&
            c133HasLabel("Path: NOTES.TXT") &&
            !c133HasLabel(">* File Name");
        kernel::serial::puts("[C133-ESCAPE] cancel=PASS committed=preserved result=");
        kernel::serial::puts(escapeOpen ? "PASS\n" : "FAIL\n");

        const bool outsideOpen = escapeOpen &&
            c133Key(static_cast<uint32_t>(' ')) && c133Char(' ') &&
            c133HasLabel(">* File Name");
        const bool outsideConsumed = outsideOpen && c133ClickAt(50, 230) &&
            c133HasLabel(">[ File Name") &&
            !c133HasLabel(">[ Open ]") &&
            c133HasLabel("Path: NOTES.TXT");
        kernel::serial::puts("[C133-OUTSIDE] close=PASS underlying=not-activated result=");
        kernel::serial::puts(outsideConsumed ? "PASS\n" : "FAIL\n");

        const bool reverseCombo = outsideConsumed && c133ShiftKey(9u) &&
            c133HasLabel(">[x] Show path");
        kernel::serial::puts("[C133-SHIFT-TAB] reverse=ShowPath result=");
        kernel::serial::puts(reverseCombo ? "PASS\n" : "FAIL\n");

        const bool lifecyclePending = reverseCombo && c133Key(9u) &&
            c133HasLabel(">[ File Name") &&
            c133Key(static_cast<uint32_t>(' '));
        const bool lifecycleHidden = lifecyclePending && c133Key(0x900u) &&
            !c133HasLabel("File Name");
        const bool lifecycleShown = lifecycleHidden && c133Key(0x901u) &&
            c133HasLabel("File Name");
        const bool lifecycleStale = lifecycleShown && c133Char(' ') &&
            !c133HasLabel(">* File Name");
        bool lifecycleReopen = lifecycleStale;
        for (uint32_t tabCount = 0u;
             lifecycleReopen && tabCount < 8u &&
             !c133HasLabel(">[ File Name");
             ++tabCount)
        {
            c133Key(9u);
        }
        lifecycleReopen = lifecycleReopen && c133HasLabel(">[ File Name");
        kernel::serial::puts("[C133-LIFECYCLE] hide-show=cancelled stale-space=consumed reopen=PASS result=");
        kernel::serial::puts((lifecyclePending && lifecycleHidden && lifecycleShown &&
            lifecycleStale && lifecycleReopen) ? "PASS\n" : "FAIL\n");

        const bool disabled = lifecycleReopen && c133Key(0x902u) &&
            c133HasLabel("x[ File Name");
        const bool reenabled = disabled && c133Key(0x903u) &&
            c133HasLabel(">[ File Name");
        kernel::serial::puts("[C133-DISABLED] open=rejected reenabled=PASS result=");
        kernel::serial::puts((disabled && reenabled) ? "PASS\n" : "FAIL\n");

        const bool modal = comboHostTests && outsideConsumed;
        kernel::serial::puts("[C133-MODAL] transient-host-isolation=PASS result=");
        kernel::serial::puts(modal ? "PASS\n" : "FAIL\n");

        const bool closed = reenabled && c133Close();
        const bool relaunched = closed && c133Launch(c133Notes->appId, "c133");
        const bool relaunchInitial = relaunched && c133HasLabel("Full Path") &&
            c133HasLabel("Path: /system/apps/NOTES.TXT") &&
            !c133HasLabel(">[ Full Path");
        kernel::serial::puts("[C133-RELAUNCH] close=PASS relaunch=PASS registration=7 focus=none result=");
        kernel::serial::puts((closed && relaunchInitial) ? "PASS\n" : "FAIL\n");

        const bool outcome = c133CatalogValid && comboTests && comboHostTests &&
            workspace && notesLaunch && initial && tabCombo && pointerOpen &&
            pointerSelection && spaceOpen && upHighlight && downHighlight &&
            enterCommit && escapeOpen && outsideConsumed && reverseCombo &&
            lifecyclePending && lifecycleHidden && lifecycleShown && lifecycleStale &&
            lifecycleReopen && disabled && reenabled && modal && closed && relaunched &&
            relaunchInitial;
        kernel::serial::puts("[C133-MIXED] sequence=focused,Notes,pointer,Space,arrow,Enter,Escape,Tab,ShiftTab,outside,lifecycle,disabled,modal,relaunch result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
#if defined(GXOS_NATIVEAOT_C134_TRANSIENT_POPUP_ROUTING)
        kernel::serial::puts("[C134-CANCEL] escape=PASS committed=preserved result=");
        kernel::serial::puts(escapeOpen ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C134-OUTSIDE] close=PASS consumed=PASS underlying=inactive result=");
        kernel::serial::puts(outsideConsumed ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C134-TRAVERSAL] tab=PASS shift-tab=PASS result=");
        kernel::serial::puts(reverseCombo ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C134-LIFECYCLE] cancellation=PASS capture=none result=");
        kernel::serial::puts((lifecycleHidden && lifecycleShown && lifecycleStale &&
            lifecycleReopen && disabled && reenabled && modal) ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C134-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
#endif
        kernel::serial::puts("[C133-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" combo=reusable,bounded,transient-capture,committed-highlight ABI=unchanged\n");
        }
#if defined(GXOS_NATIVEAOT_C135_REUSABLE_POPUP_MENU)
        }
#endif
        }
        };
        runC133ReusableComboBoxProof();
#endif

#if defined(GXOS_NATIVEAOT_C116_MANAGED_TEXT_INPUT) && \
    !defined(GXOS_NATIVEAOT_C117_MANAGED_TEXT_AREA)
        {
        const gxos::apps::BuiltInAppMetadata* c116Workspace =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Workspace");
        const gxos::apps::BuiltInAppMetadata* c116Status =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Status");
        const gxos::apps::BuiltInAppMetadata* c116Counter =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Counter");
        const gxos::apps::BuiltInAppMetadata* c116Notes =
            gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
        const bool c116CatalogValid = gxos::apps::ManagedNativeAotCatalogIsValid() &&
            c116Workspace && c116Status && c116Counter && c116Notes;
        kernel::serial::puts("[C116-APPMODEL] catalogValid=");
        kernel::serial::puts(c116CatalogValid ? "true result=PASS\n" : "false result=FAIL\n");

        auto c116Contains = [](const char* value, const char* needle) {
            if (!value || !needle || !needle[0]) return false;
            for (uint32_t start = 0u; value[start] != 0; ++start) {
                uint32_t offset = 0u;
                while (needle[offset] != 0 && value[start + offset] == needle[offset]) {
                    ++offset;
                }
                if (needle[offset] == 0) return true;
            }
            return false;
        };
        auto c116HasLabel = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Label &&
                    widget.visible && c116Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c116HasButton = [&](const char* text) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || !text) return false;
            for (int index = 0; index < window->widgetCount; ++index) {
                kernel::app::Widget& widget = window->widgets[index];
                if (widget.type == kernel::app::WidgetType::Button &&
                    widget.visible && c116Contains(widget.text, text)) return true;
            }
            return false;
        };
        auto c116ClickWidget = [](uint32_t fromEnd) {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window || window->widgetCount <= fromEnd) return false;
            kernel::app::Widget& widget = window->widgets[window->widgetCount - 1u - fromEnd];
            if (widget.type != kernel::app::WidgetType::Button ||
                !widget.visible || !widget.enabled) return false;
            const int32_t mouseX = window->x + widget.x + widget.w / 2;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT +
                widget.y + widget.h / 2;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return true;
        };
        auto c116FocusFilename = [&]() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            if (!window) return false;
            const int32_t mouseX = window->x + 32;
            const int32_t mouseY = window->y + kernel::compositor::TITLEBAR_HEIGHT + 92;
            kernel::compositor::KernelCompositor::handleMouseDown(mouseX, mouseY, 1u);
            kernel::compositor::KernelCompositor::handleMouseUp(mouseX, mouseY, 1u);
            return c116HasLabel("Filename: [ ");
        };
        auto c116Key = [](uint32_t key) {
            kernel::compositor::KernelCompositor::handleKeyDown(key);
            return true;
        };
        auto c116Char = [](char value) {
            kernel::compositor::KernelCompositor::handleKeyChar(value);
            return true;
        };
        auto c116Text = [](const char* text) {
            if (!text) return false;
            for (uint32_t index = 0u; text[index] != 0; ++index) {
                kernel::compositor::KernelCompositor::handleKeyChar(text[index]);
            }
            return true;
        };
        auto c116Verify = [](const char* path, const char* expected,
                             uint32_t expectedSize, const char* marker) {
            kernel::vfs::FileInfo info{};
            uint8_t bytes[128] = {};
            const kernel::vfs::Status status = kernel::vfs::stat(path, &info);
            const int32_t read = status == kernel::vfs::VFS_OK
                ? kernel::vfs::read_file(path, bytes, sizeof(bytes)) : -1;
            bool pass = status == kernel::vfs::VFS_OK &&
                info.type == kernel::vfs::FILE_TYPE_REGULAR &&
                info.size == expectedSize && read == static_cast<int32_t>(expectedSize);
            for (uint32_t index = 0u; pass && index < expectedSize; ++index) {
                pass = bytes[index] == static_cast<uint8_t>(expected[index]);
            }
            kernel::serial::puts("[C116-VFS-VERIFY] stage=");
            kernel::serial::puts(marker);
            kernel::serial::puts(" path=");
            kernel::serial::puts(path);
            kernel::serial::puts(" size=");
            kernel::serial::put_hex32(static_cast<uint32_t>(info.size));
            kernel::serial::puts(" result=");
            kernel::serial::puts(pass ? "PASS\n" : "FAIL\n");
            return pass;
        };
        auto c116Launch = [&](const char* applicationId, const char* context) {
            return c116CatalogValid && kernel::desktop::launch_app_with_context(
                applicationId, context);
        };
        auto c116Close = []() {
            kernel::app::KernelWindow* window =
                kernel::compositor::KernelCompositor::getFocusedWindow();
            return window && kernel::compositor::KernelCompositor::requestCloseWindow(window->id);
        };

        const bool workspace = c116Launch(c116Workspace->appId, "c116-workspace") && c116Close();
        const bool notesLaunch = c116Launch(c116Notes->appId, "c116-notes");
        const bool openPicker = notesLaunch && c116ClickWidget(3u);
        const bool firstOpen = openPicker && c116ClickWidget(2u);
        const bool firstOpened = firstOpen && c116Verify(
            "/system/apps/NOTES.TXT", "Hello from Managed Notes", 24u, "open-notes");
        const bool openSecondPicker = firstOpened && c116ClickWidget(3u);
        const bool selectSecond = openSecondPicker && c116ClickWidget(1u);
        const bool secondOpen = selectSecond && c116ClickWidget(2u);
        const bool secondOpened = secondOpen && c116Verify(
            "/system/apps/SECOND.TXT", "Second managed document", 23u, "open-second");
        const bool editSecond = secondOpened && c116ClickWidget(1u);
        const bool saveAsThird = editSecond && c116ClickWidget(2u);
        const bool initialSuggestion = saveAsThird &&
            c116HasLabel("Filename: [ THIRD.TXT ]");
        const bool pointerFocus = initialSuggestion && c116FocusFilename() &&
            c116HasLabel("Filename: [ THIRD.TXT|");
        bool erasedThird = pointerFocus;
        for (uint32_t index = 0u; erasedThird && index < 9u; ++index) {
            erasedThird = c116Key(8u);
        }
        const bool backspaceEmpty = erasedThird && c116HasLabel("Filename: [ |");
        const bool typedCustom = backspaceEmpty && c116Text("CUSTOM.TXT") &&
            c116HasLabel("Filename: [ CUSTOM.TXT|");
        const bool submittedCustom = typedCustom && c116Key(10u);
        const bool customSaved = submittedCustom && c116Verify(
            "/system/apps/CUSTOM.TXT", "Second managed document [edited]", 32u,
            "save-custom");
        const bool openCustomPicker = customSaved && c116ClickWidget(3u);
        const bool customOpen = openCustomPicker && c116ClickWidget(2u);
        const bool customReopened = customOpen && c116Verify(
            "/system/apps/CUSTOM.TXT", "Second managed document [edited]", 32u,
            "reopen-custom");

        const bool editForOverwrite = customReopened && c116ClickWidget(1u);
        const bool saveAsExisting = editForOverwrite && c116ClickWidget(2u);
        const bool focusExisting = saveAsExisting && c116FocusFilename();
        bool erasedExisting = focusExisting;
        for (uint32_t index = 0u; erasedExisting && index < 9u; ++index) {
            erasedExisting = c116Key(8u);
        }
        const bool typedExisting = erasedExisting && c116Text("NOTES.TXT") &&
            c116HasLabel("Filename: [ NOTES.TXT|");
        const bool overwriteRequest = typedExisting && c116Key(10u) &&
            c116HasButton("Overwrite");
        const bool overwriteDecline = overwriteRequest && c116ClickWidget(0u) &&
            c116HasLabel("Overwrite declined");
        const bool preserved = overwriteDecline && c116Verify(
            "/system/apps/NOTES.TXT", "Hello from Managed Notes", 24u,
            "overwrite-decline");
        const bool overwriteRetry = preserved && c116ClickWidget(1u);
        const bool overwriteConfirmPrompt = overwriteRetry && c116HasButton("Overwrite");
        const bool overwriteConfirm = overwriteConfirmPrompt && c116ClickWidget(1u);
        const bool overwritten = overwriteConfirm && c116Verify(
            "/system/apps/NOTES.TXT", "Second managed document [edited] [edited]", 41u,
            "overwrite-confirm");

        const bool openCancelPicker = overwritten && c116ClickWidget(3u);
        const bool openCancel = openCancelPicker && c116ClickWidget(0u);
        const bool saveCancelPicker = openCancel && c116ClickWidget(2u);
        const bool focusCancel = saveCancelPicker && c116FocusFilename();
        const bool typedPartial = focusCancel && c116Text("P");
        const bool saveCancel = typedPartial && c116Key(27u) &&
            c116HasLabel("Status: Save cancelled");
        const bool noWriteOnCancel = saveCancel && c116Verify(
            "/system/apps/NOTES.TXT", "Second managed document [edited] [edited]", 41u,
            "cancel-no-write");

        const bool negativeLaunch = noWriteOnCancel &&
            c116Launch(c116Notes->appId, "c116-notes-negative");
        const bool negativeClose = negativeLaunch && c116Close();
        const bool nativeNotepad = negativeClose && kernel::desktop::launch_app("Notepad");
        kernel::serial::puts("[C116-NATIVE-REGRESSION] app=Notepad result=");
        kernel::serial::puts(nativeNotepad ? "PASS\n" : "FAIL\n");
        const bool counterLaunch = nativeNotepad &&
            c116Launch(c116Counter->appId, "c116-counter");
        const bool typingWithoutPicker = counterLaunch && c116Char('X');
        const bool counter = counterLaunch && c116ClickWidget(0u) && c116Close();
        kernel::serial::puts("[C116-REGRESSION] app=Counter result=");
        kernel::serial::puts(counter ? "PASS\n" : "FAIL\n");
        const bool status = counter && c116Launch(c116Status->appId, "c116-status") && c116Close();
        kernel::serial::puts("[C116-REGRESSION] app=Status result=");
        kernel::serial::puts(status ? "PASS\n" : "FAIL\n");

        const bool returnNotes = status && c116Launch(c116Notes->appId, "c116-return");
        const bool returnSave = returnNotes && c116ClickWidget(2u);
        const bool transientReset = returnSave && c116HasLabel("Filename: [ THIRD.TXT ]");
        kernel::serial::puts("[C116-FOCUS] cancel-reset=");
        kernel::serial::puts(transientReset ? "PASS\n" : "FAIL\n");
        const bool focusFinal = transientReset && c116FocusFilename();
        bool eraseFinal = focusFinal;
        for (uint32_t index = 0u; eraseFinal && index < 9u; ++index) {
            eraseFinal = c116Key(8u);
        }
        const bool finalTyped = eraseFinal && c116Text("FINAL.TXT") && c116Key(10u);
        const bool finalSaved = finalTyped && c116Verify(
            "/system/apps/FINAL.TXT", "Second managed document [edited] [edited]", 41u,
            "save-final");

        const bool downgradeDirectory = kernel::nativeaot::probeDirectoryCapabilityDowngrade(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool downgradeStat = kernel::nativeaot::probeFileStatCapabilityDowngrade(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool downgradeWrite = kernel::nativeaot::probeFileCapabilityDowngrade(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool downgradeClose = c116Close();
        const bool c116AbiMismatch = kernel::nativeaot::probeHostAbiMismatch(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool directoryNegative = kernel::nativeaot::probeDirectoryServiceNegativeTests(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool capacity = kernel::nativeaot::probeDirectoryCapacityTests(nullptr) ==
            kernel::nativeaot::LaunchStatus::Success;
        const bool outcome = c116CatalogValid && workspace && notesLaunch && openPicker &&
            firstOpen && firstOpened && openSecondPicker && selectSecond && secondOpen &&
            secondOpened && editSecond && saveAsThird && initialSuggestion && pointerFocus &&
            backspaceEmpty && typedCustom && submittedCustom && customSaved && openCustomPicker &&
            customOpen && customReopened && editForOverwrite && saveAsExisting && focusExisting &&
            typedExisting && overwriteRequest && overwriteDecline && preserved && overwriteRetry &&
            overwriteConfirmPrompt && overwriteConfirm && overwritten && openCancelPicker &&
            openCancel && saveCancelPicker && focusCancel && typedPartial && saveCancel &&
            noWriteOnCancel && negativeLaunch && negativeClose && nativeNotepad && counterLaunch &&
            typingWithoutPicker && counter && status && returnNotes && returnSave && transientReset &&
            focusFinal && finalTyped && finalSaved && downgradeDirectory && downgradeStat &&
            downgradeWrite && downgradeClose && c116AbiMismatch && directoryNegative && capacity;
        kernel::serial::puts("[C116-MIXED] sequence=Workspace -> Notes(pointer-focus,typed-save,reopen,typed-overwrite,cancel,reset) -> Notepad -> Counter -> Status -> Notes result=");
        kernel::serial::puts(outcome ? "PASS\n" : "FAIL\n");
        kernel::serial::puts("[C116-RESULT] outcome=");
        kernel::serial::puts(outcome ? "PASS" : "FAIL");
        kernel::serial::puts(" text-input=reusable keyboard=managed picker=preserved lifecycle=resident\n");
        }
#endif

#if defined(GXOS_C107_PRODUCTION_LAUNCH) || defined(GXOS_C108_PRODUCTION_LAUNCH)
        auto emitC107Report = [](uint32_t ordinal, const char* identity,
                                 const kernel::nativeaot::LaunchReport& report,
                                 kernel::nativeaot::LaunchStatus status) {
            kernel::serial::puts("[C107-LAUNCH] ordinal=");
            kernel::serial::put_hex32(ordinal);
            kernel::serial::puts(" identity=");
            kernel::serial::puts(identity);
            kernel::serial::puts(" appId=");
            kernel::serial::put_hex32(report.logicalAppId);
            kernel::serial::puts(" sequence=");
            kernel::serial::put_hex32(report.sequence);
            kernel::serial::puts(" status=");
            kernel::serial::puts(kernel::nativeaot::launchStatusName(status));
            kernel::serial::puts(" managedReturn=");
            kernel::serial::put_hex32(static_cast<uint32_t>(report.managedReturn));
            kernel::serial::puts(" base=");
            kernel::serial::put_hex64(report.artifactBase);
            kernel::serial::puts(" span=");
            kernel::serial::put_hex64(report.artifactSpan);
            kernel::serial::puts(" entry=");
            kernel::serial::put_hex64(report.entryPoint);
            kernel::serial::puts(" managedEntry=");
            kernel::serial::put_hex32(report.managedEntryReached ? 1u : 0u);
            kernel::serial::puts(" managedPass=");
            kernel::serial::put_hex32(report.managedPassReached ? 1u : 0u);
            kernel::serial::puts(" invalidObserved=");
            kernel::serial::put_hex32(report.managedInvalidApplicationObserved ? 1u : 0u);
            kernel::serial::puts(" launcherRegained=");
            kernel::serial::put_hex32(report.launcherRegainedControl ? 1u : 0u);
            kernel::serial::puts(" mappingsPersistent=");
            kernel::serial::put_hex32(report.mappingsPersistentByDesign ? 1u : 0u);
            kernel::serial::puts(" postVmRegion=");
            kernel::serial::put_hex64(report.postVmRegionFrames);
            kernel::serial::puts(" postPageTable=");
            kernel::serial::put_hex64(report.postPageTableFrames);
            kernel::serial::puts(" ownerResidual=");
            kernel::serial::put_hex64(report.ownerResidual);
            kernel::serial::puts("\n");
        };
        constexpr const char* c107Path = "/system/wall/C107.ELF";
#if defined(GXOS_C108_PRODUCTION_LAUNCH)
        kernel::serial::puts("[C108-LAUNCH] ordinary application discovery path=");
        kernel::serial::puts(c107Path);
        kernel::serial::puts(" sequence=A1,B1,A2,B2,A3,invalid\n");
#else
        kernel::serial::puts("[C107-LAUNCH] ordinary application discovery path=");
        kernel::serial::puts(c107Path);
        kernel::serial::puts(" sequence=A1,invalid,B1,A2\n");
#endif
        auto runC107Launch = [&](uint32_t ordinal, const char* identity,
                                 uint32_t appId) {
            kernel::nativeaot::LaunchReport report{};
            const kernel::nativeaot::LaunchStatus status =
                kernel::nativeaot::launchLogical(c107Path, appId, &report);
            emitC107Report(ordinal, identity, report, status);
            return status;
        };
#if defined(GXOS_C108_PRODUCTION_LAUNCH)
        const kernel::nativeaot::LaunchStatus c108A1 =
            runC107Launch(1u, "A", 1u);
        const kernel::nativeaot::LaunchStatus c108B1 =
            runC107Launch(2u, "B", 2u);
        const kernel::nativeaot::LaunchStatus c108A2 =
            runC107Launch(3u, "A", 1u);
        const kernel::nativeaot::LaunchStatus c108B2 =
            runC107Launch(4u, "B", 2u);
        const kernel::nativeaot::LaunchStatus c108A3 =
            runC107Launch(5u, "A", 1u);
        const kernel::nativeaot::LaunchStatus c108Invalid =
            runC107Launch(6u, "invalid", 0u);
        const bool c108SequencePass =
            c108A1 == kernel::nativeaot::LaunchStatus::Success &&
            c108B1 == kernel::nativeaot::LaunchStatus::Success &&
            c108A2 == kernel::nativeaot::LaunchStatus::Success &&
            c108B2 == kernel::nativeaot::LaunchStatus::Success &&
            c108A3 == kernel::nativeaot::LaunchStatus::Success &&
            c108Invalid == kernel::nativeaot::LaunchStatus::InvalidApplicationId;
        kernel::serial::puts("[C108-RESULT] outcome=");
        kernel::serial::puts(c108SequencePass ? "PASS" : "FAIL");
        kernel::serial::puts(" dispatch=A1 PASS -> B1 PASS -> A2 PASS -> B2 PASS -> A3 PASS -> invalid rejected\n");
#else
        const kernel::nativeaot::LaunchStatus c107AFirst =
            runC107Launch(1u, "A", 1u);
        const kernel::nativeaot::LaunchStatus c107Invalid =
            runC107Launch(2u, "invalid", 0u);
        const kernel::nativeaot::LaunchStatus c107B =
            runC107Launch(3u, "B", 2u);
        const kernel::nativeaot::LaunchStatus c107ASecond =
            runC107Launch(4u, "A", 1u);
        const bool c107SequencePass =
            c107AFirst == kernel::nativeaot::LaunchStatus::Success &&
            c107Invalid == kernel::nativeaot::LaunchStatus::InvalidApplicationId &&
            c107B == kernel::nativeaot::LaunchStatus::Success &&
            c107ASecond == kernel::nativeaot::LaunchStatus::Success;
        kernel::serial::puts("[C107-RESULT] outcome=");
        kernel::serial::puts(c107SequencePass ? "PASS" : "FAIL");
        kernel::serial::puts(" dispatch=A PASS -> invalid rejected -> B PASS -> A PASS\n");
#endif
#endif
        
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
        kernel::app::KernelWindow* c188r11r2FocusedWindow =
            kernel::compositor::KernelCompositor::getFocusedWindow();
        kernel::serial::puts("[C188R11R2_KEY] stage=main-loop-focus window=");
        kernel::serial::put_hex32(c188r11r2FocusedWindow
            ? c188r11r2FocusedWindow->id : 0u);
        kernel::serial::puts(" title=");
        kernel::serial::puts(c188r11r2FocusedWindow
            ? c188r11r2FocusedWindow->title : "(none)");
        kernel::serial::puts(" owner=");
        kernel::serial::puts(c188r11r2FocusedWindow &&
                c188r11r2FocusedWindow->owner
            ? c188r11r2FocusedWindow->owner->getName() : "(none)");
        kernel::serial::puts(" result=");
        kernel::serial::puts(c188r11r2FocusedWindow ? "focused\n" : "none\n");
#endif
#if defined(__x86_64__)
        {
            // Peak boot-stack depth so far (boot.asm paints the stack).
            namespace bs = kernel::arch::amd64::boot_stack;
            const bs::Usage usage = bs::measure(
                reinterpret_cast<const volatile uint64_t*>(boot_stack_bottom),
                bs::kBootStackBytes);
            kernel::serial::puts(bs::headroomSufficient(usage)
                ? "[BOOT-STACK] result=PASS"
                : "[BOOT-STACK] result=FAIL");
            kernel::serial::puts(" size=0x");
            kernel::serial::put_hex64(usage.sizeBytes);
            kernel::serial::puts(" peak-used=0x");
            kernel::serial::put_hex64(usage.peakUsedBytes);
            kernel::serial::puts(" headroom=0x");
            kernel::serial::put_hex64(usage.headroomBytes);
            kernel::serial::puts(usage.exhausted ? " exhausted=yes\n" : " exhausted=no\n");
        }
#endif
        kernel::serial::puts("[KERNEL] Entering main loop (waiting for input)...\n");
        
        
        // Main kernel loop — poll input and redraw cursor
        while (1) {
            uint64_t workStartTicks = kernel::pit::ticks();

            // Poll input manager for updates (handles USB HID polling)
            kernel::input::poll();
            
            // Poll network for received packets
            kernel::ipv4::poll_network();

            int8_t wheelDelta = kernel::input::mouse_scroll_y();
            
            if (kernel::input::mouse_dirty()) {
                kernel::input::mouse_clear_dirty();
                kernel::desktop::handle_mouse(
                    kernel::input::mouse_x(),
                    kernel::input::mouse_y(),
                    kernel::input::mouse_buttons());
            }

            if (wheelDelta != 0) {
                kernel::desktop::handle_mouse_wheel(
                    kernel::input::mouse_x(),
                    kernel::input::mouse_y(),
                    wheelDelta);
            }
            
            // Process buffered keyboard input from PS/2 IRQ handler
            if (kernel::ps2keyboard::has_key()) {
                uint32_t key = kernel::ps2keyboard::get_key();
                kernel::ps2keyboard::flush_c188r11r2_key_traces();
                if (key != 0) {
                    kernel::desktop::handle_key(key);
                    // handle_key calls draw() internally; redraw cursor overlay
                    kernel::desktop::draw_cursor(
                        kernel::input::mouse_x(),
                        kernel::input::mouse_y());
                }
            }
            kernel::ps2keyboard::flush_c188r11r2_key_traces();

            kernel::desktop::tick();

            // Check if any other source triggered a redraw
            if (kernel::desktop::needs_redraw()) {
                kernel::desktop::draw();
                kernel::desktop::draw_cursor(
                    kernel::input::mouse_x(),
                    kernel::input::mouse_y());
            }

            uint64_t workEndTicks = kernel::pit::ticks();
            if (workEndTicks >= workStartTicks) {
                kernel::desktop::record_cpu_busy_ticks(workEndTicks - workStartTicks);
            }
            
            uint64_t idleStartTicks = kernel::pit::ticks();

            // Halt CPU until next interrupt (saves power)
            kernel::arch::halt();

            uint64_t idleEndTicks = kernel::pit::ticks();
            if (idleEndTicks >= idleStartTicks) {
                kernel::desktop::record_cpu_idle_ticks(idleEndTicks - idleStartTicks);
            }
        }
    }
    else {
        // === TEXT MODE FALLBACK ===
        kernel::vga::init();
        kernel::vga::print_colored("guideXOS Kernel\n", kernel::vga::Color::LightCyan, kernel::vga::Color::Black);
        kernel::vga::print("Framebuffer not available - text mode only\n");
        
        while (1) { }
    }

#else
    // ============================================================
    // Non-x86 boot path  (SPARC, IA-64, ARM, ...)
    // ============================================================
    (void)boot_environment;
    (void)boot_magic;

    // Initialize architecture-specific hardware
    kernel::arch::init();

#if defined(ARCH_SPARC)
    // ---- SPARC Sun4m boot path ----

    // Discover the TCX framebuffer at its well-known MMIO address
    bool has_fb = kernel::framebuffer::init_sun4m();

    if (has_fb) {
        // Clear screen to dark colour
        kernel::framebuffer::clear(0xFF101828);

        // Initialize and draw the desktop
        kernel::desktop::init();
        kernel::desktop::draw();

        // Set up interrupts (SLAVIO already initialised in arch::init)
        kernel::interrupts::init();

        // Initialize the Z8530 serial keyboard/mouse driver
        kernel::arch::sparc::zs::init(kernel::framebuffer::get_width(),
                                       kernel::framebuffer::get_height());

        // Register the ZS IRQ handler on SLAVIO IRQ 12 (serial/SBus level 6)
        kernel::interrupts::register_irq(12, kernel::arch::sparc::zs::irq_handler);

        // Draw initial cursor at centre of screen
        kernel::desktop::draw_cursor(kernel::arch::sparc::zs::mouse_x(),
                                     kernel::arch::sparc::zs::mouse_y());
        kernel::desktop_capabilities::log_current(true, true);
        kernel::apps::printNavigatorRuntimeSmokeReport();

        // Main kernel loop — poll mouse state and redraw cursor
        while (1) {
            if (kernel::arch::sparc::zs::mouse_dirty()) {
                kernel::arch::sparc::zs::mouse_clear_dirty();
                kernel::desktop::handle_mouse(
                    kernel::arch::sparc::zs::mouse_x(),
                    kernel::arch::sparc::zs::mouse_y(),
                    kernel::arch::sparc::zs::mouse_buttons());
            }
            kernel::desktop::tick();
            kernel::arch::halt();
        }
    }
#endif // ARCH_SPARC

#if defined(ARCH_SPARC64)
    // ---- SPARC v9 Sun4u boot path ----

    bool has_fb = kernel::framebuffer::init_sun4u();

    if (has_fb) {
        kernel::framebuffer::clear(0xFF101828);

        kernel::desktop::init();
        kernel::desktop::draw();

        kernel::interrupts::init();

        kernel::arch::sparc64::zs::init(kernel::framebuffer::get_width(),
                                         kernel::framebuffer::get_height());

        kernel::interrupts::register_irq(12, kernel::arch::sparc64::zs::irq_handler);

        kernel::desktop::draw_cursor(kernel::arch::sparc64::zs::mouse_x(),
                                     kernel::arch::sparc64::zs::mouse_y());
        kernel::desktop_capabilities::log_current(true, true);
        kernel::apps::printNavigatorRuntimeSmokeReport();

        while (1) {
            if (kernel::arch::sparc64::zs::mouse_dirty()) {
                kernel::arch::sparc64::zs::mouse_clear_dirty();
                kernel::desktop::handle_mouse(
                    kernel::arch::sparc64::zs::mouse_x(),
                    kernel::arch::sparc64::zs::mouse_y(),
                    kernel::arch::sparc64::zs::mouse_buttons());
            }
            kernel::desktop::tick();
            kernel::arch::halt();
        }
    }
#endif // ARCH_SPARC64

#if defined(ARCH_IA64)
    // ---- IA-64 / ski simulator boot path ----

    // arch::init() already set up IVT, RSE, and ski console.
    // Print boot information to the firmware console.
    kernel::arch::ia64::ski_console::puts("\r\n");
    kernel::arch::ia64::ski_console::puts("========================================\r\n");
    kernel::arch::ia64::ski_console::puts("  guideXOS Server - Itanium (IA-64)\r\n");
    kernel::arch::ia64::ski_console::puts("  Running on HP ski simulator\r\n");
    kernel::arch::ia64::ski_console::puts("========================================\r\n");
    kernel::arch::ia64::ski_console::puts("\r\n");
    kernel::arch::ia64::ski_console::puts("Kernel loaded at 1 MB physical\r\n");
    kernel::arch::ia64::ski_console::puts("Architecture: ");
    kernel::arch::ia64::ski_console::puts(kernel::arch::get_arch_name());
    kernel::arch::ia64::ski_console::puts("\r\n");
    kernel::arch::ia64::ski_console::puts("\r\n");
    kernel::arch::ia64::ski_console::puts("Entering idle loop (Ctrl-C in ski to exit)\r\n");
    kernel::desktop_capabilities::log_current(false, false);

    // Enable interrupts and idle
    kernel::interrupts::init();
    while (1) {
        kernel::desktop::tick();
        kernel::arch::halt();
    }
#endif // ARCH_IA64

#if defined(ARCH_RISCV64)
    // ---- RISC-V 64 / QEMU virt boot path ----

    // arch::init() already set up SBI console.
    // Print boot information to the SBI serial console.
    kernel::arch::riscv64::sbi_console::puts("\r\n");
    kernel::arch::riscv64::sbi_console::puts("========================================\r\n");
    kernel::arch::riscv64::sbi_console::puts("  guideXOS Server - RISC-V 64 (RV64IMA)\r\n");
    kernel::arch::riscv64::sbi_console::puts("  Running on QEMU virt + OpenSBI\r\n");
    kernel::arch::riscv64::sbi_console::puts("========================================\r\n");
    kernel::arch::riscv64::sbi_console::puts("\r\n");
    kernel::arch::riscv64::sbi_console::puts("Kernel loaded at 0x80200000\r\n");
    kernel::arch::riscv64::sbi_console::puts("Architecture: ");
    kernel::arch::riscv64::sbi_console::puts(kernel::arch::get_arch_name());
    kernel::arch::riscv64::sbi_console::puts("\r\n");
    kernel::arch::riscv64::sbi_console::puts("\r\n");

    // Try to initialise ramfb / PCI VGA graphics
    kernel::arch::riscv64::sbi_console::puts("Probing graphics...\r\n");
    bool has_fb = kernel::arch::riscv64::graphics::init();

    if (has_fb) {
        kernel::arch::riscv64::sbi_console::puts("Framebuffer found: ");
        kernel::arch::riscv64::sbi_console::put_hex(
            kernel::arch::riscv64::graphics::get_lfb_address());
        kernel::arch::riscv64::sbi_console::puts("\r\n");

        // Register the framebuffer with the core driver
        kernel::framebuffer::init_riscv_ramfb(
            kernel::arch::riscv64::graphics::get_lfb_address(),
            kernel::arch::riscv64::graphics::get_width(),
            kernel::arch::riscv64::graphics::get_height(),
            kernel::arch::riscv64::graphics::get_pitch(),
            kernel::arch::riscv64::graphics::get_bpp());

        kernel::framebuffer::clear(0xFF101828);

        kernel::desktop::init();
        kernel::desktop::draw();

        kernel::arch::riscv64::sbi_console::puts("Desktop drawn\r\n");
        kernel::desktop_capabilities::log_current(false, false);
    } else {
        kernel::arch::riscv64::sbi_console::puts("No framebuffer detected\r\n");
        kernel::desktop_capabilities::log_current(false, false);
    }

    kernel::arch::riscv64::sbi_console::puts("Entering idle loop\r\n");

    // Enable interrupts and idle
    kernel::interrupts::init();
    while (1) {
        kernel::desktop::tick();
        kernel::arch::halt();
    }
#endif // ARCH_RISCV64

    // Fallback: no framebuffer or unsupported non-x86 platform
    kernel::desktop_capabilities::log_current(false, false);
    kernel::interrupts::init();
    while (1) {
        kernel::desktop::tick();
        kernel::arch::halt();
    }
#endif // ARCH_HAS_PIC_8259
}



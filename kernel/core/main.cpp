//
// guideXOS Minimal Kernel - Entry Point
//
// ROLE: Bridge between bootloader and guideXOS Server (user-mode)
//
// Copyright (c) 2026 guideXOS Server
//

#include "include/kernel/version.h"
#include "include/kernel/build_identity.h"
#include "include/kernel/amd64_memory_foundation.h"
#include "include/kernel/protected_task.h"
#include "include/kernel/physical_frame_owner.h"
#include "include/kernel/arch.h"
#include "include/kernel/vga.h"
#include "include/kernel/framebuffer.h"
#include "include/kernel/process.h"
#include "include/kernel/desktop.h"
#include "include/kernel/kernel_apps.h"
#include "include/kernel/kernel_app.h"
#include "include/kernel/kernel_compositor.h"
#include "include/kernel/interrupts.h"
#include "include/kernel/ps2mouse.h"
#include "include/kernel/ps2keyboard.h"
#include "include/kernel/input_manager.h"
#include "include/kernel/pit.h"
#include "include/kernel/pci_audio.h"
#include "include/kernel/serial_debug.h"
#include "include/kernel/desktop_capabilities.h"
#include "include/kernel/app_launch_target_resolver.h"
#include "include/kernel/mmio.h"
#include "include/kernel/qemu_display_input_proof.h"
#include "include/kernel/qemu_display_resolution_rebuild_proof.h"
#include "include/kernel/qemu_display_resolution_persistence_proof.h"
#include "display_configuration_service.h"
#include "include/kernel/file_clipboard.h"
#include "include/kernel/native_elf_baremetal.h"
#if defined(GXOS_ENABLE_CPL3_FAULT_RECOVERY_DIAGNOSTIC)
#include "include/kernel/cpl3_fault_recovery_diagnostic_gate.h"
#endif

// Storage subsystem
#include "include/kernel/block_device.h"
#include "include/kernel/ata.h"
#include "include/kernel/nvme.h"
#include "include/kernel/ramdisk.h"
#include "include/kernel/vfs.h"
#include "include/kernel/user_data_volume.h"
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
#include "include/kernel/network_settings_provider.h"
#include "include/kernel/system_service_bridge.h"
#include "include/kernel/qemu_network_configuration_proof.h"

// VirtIO subsystem
#include "include/kernel/virtio_block.h"
#include "include/kernel/virtio_net.h"
#include "include/kernel/virtio_gpu.h"
#include "include/kernel/qemu_display_configuration_control_proof.h"
#include "include/kernel/qemu_display_configuration_persistence_proof.h"
#include "include/kernel/qemu_display_events_proof.h"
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
#include "include/kernel/ramdisk_integrity_diagnostic.h"
#endif

// Existing proof builds historically selected their coordinator through the
// control/persistence flags.  Preserve that behavior while making proof
// activation a distinct internal concept that is never inferred for manual
// mode.
#if !defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_MODE) && \
    (defined(GXOS_QEMU_VIRTIO_GPU_DISPLAY_CONFIGURATION_CONTROL_ACTIVE) || \
     defined(GXOS_QEMU_VIRTIO_GPU_DISPLAY_CONFIGURATION_PERSISTENCE_ACTIVE))
#define GXOS_QEMU_VIRTIO_GPU_PROOF_ACTIVE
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

#if defined(GXOS_PHYSICAL1_DIAGNOSTICS) && ARCH_HAS_PIC_8259
enum : uint32_t {
    PHYSICAL1_STAGE_DESKTOP_INIT = 1u,
    PHYSICAL1_STAGE_INTERRUPT_SETUP = 2u,
    PHYSICAL1_STAGE_PIT_SETUP = 3u,
    PHYSICAL1_STAGE_CPL3_DIAGNOSTIC = 4u,
    PHYSICAL1_STAGE_AUDIO_INIT = 5u,
    PHYSICAL1_STAGE_BLOCK_INIT = 6u,
    PHYSICAL1_STAGE_FILESYSTEM_INIT = 7u,
    PHYSICAL1_STAGE_VIRTIO_INIT = 8u,
    PHYSICAL1_STAGE_ATA_SCAN = 9u,
    PHYSICAL1_STAGE_NVME_SCAN = 10u,
    PHYSICAL1_STAGE_VFS_INIT = 11u,
    PHYSICAL1_STAGE_STORAGE_MOUNT = 12u,
    PHYSICAL1_STAGE_PACKAGE_DISCOVERY = 13u,
    PHYSICAL1_STAGE_NETWORK_INIT = 14u,
    PHYSICAL1_STAGE_DHCP = 15u,
    PHYSICAL1_STAGE_PS2_MOUSE_INIT = 16u,
    PHYSICAL1_STAGE_PS2_KEYBOARD_INIT = 17u,
    PHYSICAL1_STAGE_INPUT_MANAGER_INIT = 18u,
    PHYSICAL1_STAGE_DESKTOP_LOOP = 19u,
    PHYSICAL1_STAGE_CPL3_READINESS = 20u
};

extern "C" {
volatile uint32_t gxos_physical1_stage = 0u;
volatile uint32_t gxos_physical1_stage_phase = 0u;
volatile uint64_t gxos_physical1_loop_iterations = 0u;
}

static uint64_t physical1_read_rflags()
{
    uint64_t flags = 0u;
#if defined(__x86_64__) || defined(_M_X64)
    asm volatile("pushfq; popq %0" : "=r"(flags) : : "memory");
#else
    uint32_t flags32 = 0u;
    asm volatile("pushfl; popl %0" : "=r"(flags32) : : "memory");
    flags = flags32;
#endif
    return flags;
}

static void physical1_checkpoint(uint32_t stage, uint32_t phase, const char* name)
{
    gxos_physical1_stage = stage;
    gxos_physical1_stage_phase = phase;
    kernel::serial::puts("[PHYSICAL1] stage=");
    kernel::serial::put_hex32(stage);
    kernel::serial::puts(" phase=");
    kernel::serial::puts(phase == 1u ? "enter" : "complete");
    kernel::serial::puts(" name=");
    kernel::serial::puts(name);
    kernel::serial::puts(" irq0=");
    kernel::serial::put_hex64(kernel::pit::ticks());
    kernel::serial::puts(" IF=");
    kernel::serial::putc((physical1_read_rflags() & (1ull << 9)) != 0u ? '1' : '0');
    kernel::serial::putc('\n');
}

static void physical1_visible_heartbeat(bool active)
{
    const uint32_t color = active ? 0xFF20D080u : 0xFFFFA020u;
    for (uint32_t y = 0u; y < 8u; ++y) {
        for (uint32_t x = 0u; x < 8u; ++x) {
            kernel::framebuffer::put_front_pixel(4u + x, 4u + y, color);
        }
    }
}
#endif

#if defined(GXOS_PHYSICAL1_DIAGNOSTICS) && ARCH_HAS_PIC_8259
#define GXOS_PHYSICAL1_CHECKPOINT(stage, phase, name) \
    physical1_checkpoint((stage), (phase), (name))
#else
#define GXOS_PHYSICAL1_CHECKPOINT(stage, phase, name) do { } while (0)
#endif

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

static void mount_navigator_boot_ca_store_if_available()
{
    mount_navigator_smoke_alias_if_available(
        "/certs",
        "/system/certs",
        "[KERNEL] Navigator boot CA source directory unavailable at /system/certs\n",
        "[KERNEL] Navigator /certs mount already active\n",
        "[KERNEL] Navigator failed to mount /certs from /system/certs\n",
        "[KERNEL] Navigator mounted /certs from boot ramdisk path /system/certs\n");
}

static void mount_navigator_boot_config_if_available()
{
    mount_navigator_smoke_alias_if_available(
        "/config",
        "/system/config",
        "[KERNEL] Navigator boot config source directory unavailable at /system/config\n",
        "[KERNEL] Navigator /config mount already active\n",
        "[KERNEL] Navigator failed to mount /config from /system/config\n",
        "[KERNEL] Navigator mounted /config from boot ramdisk path /system/config\n");
    mount_navigator_smoke_alias_if_available(
        "/config/certs",
        "/system/config/certs",
        "[KERNEL] Navigator boot config certs directory unavailable at /system/config/certs\n",
        "[KERNEL] Navigator /config/certs mount already active\n",
        "[KERNEL] Navigator failed to mount /config/certs from /system/config/certs\n",
        "[KERNEL] Navigator mounted /config/certs from boot ramdisk path /system/config/certs\n");
    mount_navigator_smoke_alias_if_available(
        "/config/navigator",
        "/system/config/navigator",
        "[KERNEL] Navigator boot config navigator directory unavailable at /system/config/navigator\n",
        "[KERNEL] Navigator /config/navigator mount already active\n",
        "[KERNEL] Navigator failed to mount /config/navigator from /system/config/navigator\n",
        "[KERNEL] Navigator mounted /config/navigator from boot ramdisk path /system/config/navigator\n");
}

#if ARCH_HAS_PIC_8259
namespace {

static void serial_put_u32_decimal(uint32_t value)
{
    char buffer[11];
    int index = 10;
    buffer[index] = '\0';

    do {
        buffer[--index] = static_cast<char>('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u && index > 0);

    kernel::serial::puts(&buffer[index]);
}

#if defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
static bool manual_logical_mode_supported(int32_t width, int32_t height)
{
    return (width == 1280 && height == 800) ||
           (width == 1024 && height == 768) ||
           (width == 800 && height == 600);
}

static void manual_copy_text(char* destination, uint32_t capacity, const char* source)
{
    if (destination == nullptr || capacity == 0u) return;
    uint32_t index = 0u;
    if (source != nullptr) {
        while (source[index] != '\0' && index + 1u < capacity) {
            destination[index] = source[index];
            ++index;
        }
    }
    destination[index] = '\0';
}

static bool manual_active_configuration_has_valid_modes(
    const gxos::display::DisplayConfigurationSnapshot& snapshot)
{
    if (snapshot.outputCount != 2u) return false;
    for (uint32_t index = 0u; index < 2u; ++index) {
        const gxos::display::DisplayConfigurationOutput& output = snapshot.outputs[index];
        if (output.enabled == 0u || !manual_logical_mode_supported(output.width, output.height)) {
            return false;
        }
    }
    return true;
}

static bool initialize_manual_logical_configuration()
{
    gxos::display::DisplayConfigurationCommand query{};
    query.version = gxos::display::kDisplayConfigurationContractVersion;
    query.structureSize = sizeof(query);
    query.requestId = gxos::display::DisplayConfigurationService::nextRequestId();
    query.commandType = static_cast<uint32_t>(gxos::display::DisplayConfigurationCommandType::QueryActiveConfiguration);
    gxos::display::DisplayConfigurationResponse activeResponse{};
    const bool queried = gxos::display::DisplayConfigurationService::submit(query, activeResponse) &&
        activeResponse.success != 0u;
    if (!queried || activeResponse.activeConfiguration.outputCount != 2u) {
        kernel::serial::puts("[QEMU-MANUAL] logical configuration initialization=blocked reason=two operational outputs are not active\n");
        return false;
    }

    if (manual_active_configuration_has_valid_modes(activeResponse.activeConfiguration) &&
        activeResponse.persistedLoaded != 0u) {
        kernel::serial::puts("[QEMU-MANUAL] logical configuration source=persistence-or-active result=preserved\n");
        return true;
    }

    if (manual_active_configuration_has_valid_modes(activeResponse.activeConfiguration)) {
        kernel::serial::puts("[QEMU-MANUAL] logical configuration source=validated-default result=committing-through-public-service\n");
    }

    gxos::display::DisplayConfigurationCommand apply{};
    apply.version = gxos::display::kDisplayConfigurationContractVersion;
    apply.structureSize = sizeof(apply);
    apply.requestId = gxos::display::DisplayConfigurationService::nextRequestId();
    apply.commandType = static_cast<uint32_t>(gxos::display::DisplayConfigurationCommandType::ApplyConfiguration);
    apply.flags = gxos::display::DisplayConfigurationFlagCommitPersistence;
    apply.origin = static_cast<uint32_t>(gxos::display::DisplayConfigurationRequestOrigin::UserApply);
    apply.requestedConfiguration.mode = static_cast<uint32_t>(gxos::display::DisplayConfigurationMode::Extend);
    apply.requestedConfiguration.outputCount = 2u;
    manual_copy_text(apply.requestedConfiguration.primaryOutputId,
                     sizeof(apply.requestedConfiguration.primaryOutputId),
                     activeResponse.activeConfiguration.primaryOutputId);

    bool primaryFound = false;
    for (uint32_t index = 0u; index < 2u; ++index) {
        apply.requestedConfiguration.outputs[index] = activeResponse.activeConfiguration.outputs[index];
        gxos::display::DisplayConfigurationOutput& output = apply.requestedConfiguration.outputs[index];
        output.width = 1280;
        output.height = 800;
        output.virtualX = index == 0u ? 0 : 1280;
        output.virtualY = 0;
        manual_copy_text(output.modeId, sizeof(output.modeId), "qemu-1280x800");
        output.enabled = 1u;
        output.primary = (!primaryFound && activeResponse.activeConfiguration.outputs[index].primary != 0u) ? 1u : 0u;
        if (output.primary != 0u) primaryFound = true;
    }
    if (!primaryFound) {
        apply.requestedConfiguration.outputs[0].primary = 1u;
        manual_copy_text(apply.requestedConfiguration.primaryOutputId,
                         sizeof(apply.requestedConfiguration.primaryOutputId),
                         apply.requestedConfiguration.outputs[0].stableId);
    }

    gxos::display::DisplayConfigurationResponse response{};
    const bool submitted = gxos::display::DisplayConfigurationService::submit(apply, response);
    const bool configurationReady = submitted && response.success != 0u &&
        response.activeConfiguration.outputCount == 2u &&
        response.activeConfiguration.outputs[0].width == 1280 &&
        response.activeConfiguration.outputs[0].height == 800 &&
        response.activeConfiguration.outputs[1].width == 1280 &&
        response.activeConfiguration.outputs[1].height == 800;
    kernel::serial::puts("[QEMU-MANUAL] logical configuration initialization=public-service result=");
    kernel::serial::puts(configurationReady ? "ready" : "blocked");
    kernel::serial::puts(" persistenceCommitted=");
    kernel::serial::puts(response.persistenceCommitted != 0u ? "yes" : "no");
    kernel::serial::puts(" diagnostic=");
    kernel::serial::puts(response.diagnostic[0] != '\0' ? response.diagnostic : "none");
    kernel::serial::putc('\n');
    return configurationReady;
}

static bool verify_manual_display_options_launch()
{
    if (!kernel::app::AppManager::isAppAvailable("DisplayOptions")) return false;

    kernel::app::KernelApp* existing = nullptr;
    for (int index = 0; index < kernel::app::AppManager::getRunningAppCount(); ++index) {
        kernel::app::KernelApp* app = kernel::app::AppManager::getRunningApp(index);
        if (app != nullptr && app->getName() != nullptr &&
            app->getName()[0] == 'D' && app->getName()[1] == 'i') {
            existing = app;
            break;
        }
    }
    if (existing != nullptr) return existing->getWindow() != nullptr;

    const int windowsBefore = kernel::compositor::KernelCompositor::getWindowCount();
    if (!kernel::desktop::launch_app("DisplayOptions")) return false;
    kernel::app::KernelApp* launched = nullptr;
    for (int index = 0; index < kernel::app::AppManager::getRunningAppCount(); ++index) {
        kernel::app::KernelApp* app = kernel::app::AppManager::getRunningApp(index);
        if (app != nullptr && app->getName() != nullptr &&
            app->getName()[0] == 'D' && app->getName()[1] == 'i') {
            launched = app;
            break;
        }
    }
    const bool createdWindow = launched != nullptr && launched->getWindow() != nullptr &&
        kernel::compositor::KernelCompositor::getWindowCount() > windowsBefore;
    if (launched != nullptr) kernel::app::AppManager::closeApp(launched);
    return createdWindow;
}

static bool handle_manual_topology_control_key(uint32_t key)
{
    // PS/2 F9..F12 are 0x118..0x11B in ps2keyboard.cpp.  These are explicit
    // QEMU-only test controls; they never claim genuine host hotplug.
    uint32_t injectedKind = 0u;
    const char* label = nullptr;
    if (key == 0x118u) {
        injectedKind = static_cast<uint32_t>(gxos::display::VirtioGpuInjectedTopologyChangeKind::OutputRemoval);
        label = "secondary-removal-injected";
    } else if (key == 0x119u) {
        injectedKind = static_cast<uint32_t>(gxos::display::VirtioGpuInjectedTopologyChangeKind::OutputAddition);
        label = "secondary-restoration-injected";
    } else if (key == 0x11Au) {
        injectedKind = static_cast<uint32_t>(gxos::display::VirtioGpuInjectedTopologyChangeKind::PreferredGeometry);
        label = "preferred-geometry-change-injected";
    } else if (key == 0x11Bu) {
        gxos::display::DisplayConfigurationCommand query{};
        query.version = gxos::display::kDisplayConfigurationContractVersion;
        query.structureSize = sizeof(query);
        query.requestId = gxos::display::DisplayConfigurationService::nextRequestId();
        query.commandType = static_cast<uint32_t>(gxos::display::DisplayConfigurationCommandType::QueryPendingTopologyChange);
        gxos::display::DisplayConfigurationResponse pending{};
        if (!gxos::display::DisplayConfigurationService::submit(query, pending) ||
            pending.pendingTopology == 0u) {
            kernel::serial::puts("[QEMU-MANUAL] topology control=clear-pending result=no-pending-state\n");
            return true;
        }
        gxos::display::DisplayConfigurationCommand dismiss{};
        dismiss.version = gxos::display::kDisplayConfigurationContractVersion;
        dismiss.structureSize = sizeof(dismiss);
        dismiss.requestId = gxos::display::DisplayConfigurationService::nextRequestId();
        dismiss.commandType = static_cast<uint32_t>(gxos::display::DisplayConfigurationCommandType::DismissPendingTopologyChange);
        dismiss.origin = static_cast<uint32_t>(gxos::display::DisplayConfigurationRequestOrigin::UserApply);
        dismiss.topologyGeneration = pending.detectedTopologyChange.topologyGeneration;
        gxos::display::DisplayConfigurationResponse response{};
        const bool cleared = gxos::display::DisplayConfigurationService::submit(dismiss, response) && response.success != 0u;
        kernel::serial::puts("[QEMU-MANUAL] topology control=clear-pending result=");
        kernel::serial::puts(cleared ? "cleared" : "blocked");
        kernel::serial::puts(" injectedEvent=no\n");
        return true;
    } else {
        return false;
    }

    const bool injected = kernel::virtio::gpu::inject_display_topology_change_for_test(injectedKind);
    kernel::serial::puts("[QEMU-MANUAL] topology control=");
    kernel::serial::puts(label);
    kernel::serial::puts(" result=");
    kernel::serial::puts(injected ? "pending" : "blocked");
    kernel::serial::puts(" injectedEvent=yes automaticApply=no genuineDeviceEvent=no\n");
    return true;
}

static void log_manual_dual_monitor_validation_banner()
{
    gxos::display::DisplayConfigurationCommand command{};
    command.version = gxos::display::kDisplayConfigurationContractVersion;
    command.structureSize = sizeof(command);
    command.requestId = gxos::display::DisplayConfigurationService::nextRequestId();
    command.commandType = static_cast<uint32_t>(gxos::display::DisplayConfigurationCommandType::QueryActiveConfiguration);
    gxos::display::DisplayConfigurationResponse response{};
    const bool queried = gxos::display::DisplayConfigurationService::submit(command, response) &&
        response.success != 0u;

    kernel::serial::puts("Manual dual-monitor validation: backend=virtio-gpu outputs=");
    if (!queried) {
        kernel::serial::puts("unknown mode=unknown primary=unknown resolutions=unknown virtualDesktop=unknown");
    } else {
        serial_put_u32_decimal(response.activeConfiguration.outputCount);
        kernel::serial::puts(" mode=");
        kernel::serial::puts(response.activeConfiguration.mode ==
            static_cast<uint32_t>(gxos::display::DisplayConfigurationMode::Extend) ? "Extend" : "Mirror");
        kernel::serial::puts(" primary=");
        uint32_t primary = 0u;
        for (uint32_t index = 0u; index < response.activeConfiguration.outputCount; ++index) {
            if (response.activeConfiguration.outputs[index].primary != 0u) {
                primary = index + 1u;
                break;
            }
        }
        serial_put_u32_decimal(primary);
        kernel::serial::puts(" resolutions=");
        for (uint32_t index = 0u; index < response.activeConfiguration.outputCount; ++index) {
            if (index != 0u) kernel::serial::putc(',');
            kernel::serial::puts("Display ");
            serial_put_u32_decimal(index + 1u);
            kernel::serial::putc(':');
            serial_put_u32_decimal(static_cast<uint32_t>(response.activeConfiguration.outputs[index].width));
            kernel::serial::putc('x');
            serial_put_u32_decimal(static_cast<uint32_t>(response.activeConfiguration.outputs[index].height));
        }
        kernel::serial::puts(" virtualDesktop=");
        serial_put_u32_decimal(static_cast<uint32_t>(response.activeConfiguration.virtualDesktopWidth));
        kernel::serial::putc('x');
        serial_put_u32_decimal(static_cast<uint32_t>(response.activeConfiguration.virtualDesktopHeight));
    }
    kernel::serial::puts(" persistence=/display.cfg topologyTestControls=enabled=yes");
    kernel::serial::puts(" topologyInjectionAvailable=yes automaticProof=disabled realHardware=no");
    kernel::serial::puts(" displayOptionsRegistered=yes displayOptionsLaunchPath=normal-app-model\n");
}

static bool emit_manual_readiness_report(bool persistenceReady)
{
    kernel::virtio::gpu::VirtioGpuDisplayReadiness backendReadiness{};
    const bool backendQueried = kernel::virtio::gpu::get_display_readiness(&backendReadiness);
    gxos::display::DisplayConfigurationCommand query{};
    query.version = gxos::display::kDisplayConfigurationContractVersion;
    query.structureSize = sizeof(query);
    query.requestId = gxos::display::DisplayConfigurationService::nextRequestId();
    query.commandType = static_cast<uint32_t>(gxos::display::DisplayConfigurationCommandType::QueryActiveConfiguration);
    gxos::display::DisplayConfigurationResponse active{};
    const bool activeReady = gxos::display::DisplayConfigurationService::submit(query, active) && active.success != 0u;
    const bool desktopReady = kernel::desktop::is_initialized() && kernel::desktop::is_compositor_available();
    const bool displayOptionsRegistered = kernel::app::AppManager::isAppAvailable("DisplayOptions");
    const bool displayOptionsLaunchable = displayOptionsRegistered && verify_manual_display_options_launch();
    const bool logicalModesValid = activeReady && manual_active_configuration_has_valid_modes(active.activeConfiguration);
    const bool outputsReady = backendQueried && backendReadiness.operationalOutputCount == 2u &&
        backendReadiness.displayMonitorCount == 2u && backendReadiness.displayRenderTargetCount == 2u &&
        activeReady && active.activeConfiguration.outputCount == 2u;
    const bool ready = backendReadiness.backendInitialized != 0u && outputsReady && desktopReady &&
        displayOptionsRegistered && displayOptionsLaunchable && logicalModesValid &&
        backendReadiness.presenterActive != 0u && persistenceReady &&
        backendReadiness.topologyControlsAvailable != 0u;

    kernel::serial::puts("[QEMU-MANUAL] DisplayMonitor count=");
    serial_put_u32_decimal(backendReadiness.displayMonitorCount);
    kernel::serial::puts(" DisplayRenderTarget count=");
    serial_put_u32_decimal(backendReadiness.displayRenderTargetCount);
    kernel::serial::puts(" presenter=");
    kernel::serial::puts(backendReadiness.presenterActive != 0u ? "live" : "inactive");
    kernel::serial::puts(" logicalModes=");
    kernel::serial::puts(logicalModesValid ? "valid" : "invalid");
    kernel::serial::puts(" virtualDesktop=");
    serial_put_u32_decimal(activeReady ? static_cast<uint32_t>(active.activeConfiguration.virtualDesktopWidth) : 0u);
    kernel::serial::putc('x');
    serial_put_u32_decimal(activeReady ? static_cast<uint32_t>(active.activeConfiguration.virtualDesktopHeight) : 0u);
    kernel::serial::puts(" hostGtkWindowSize=host-managed-qemu-gtk resourceDimensions=guest-reported logicalActiveResolution=service-reported\n");

    kernel::serial::puts("Manual dual-monitor readiness: backend=virtio-gpu outputs=");
    serial_put_u32_decimal(backendReadiness.operationalOutputCount);
    kernel::serial::puts(" desktop=");
    kernel::serial::puts(desktopReady ? "ready" : "blocked");
    kernel::serial::puts(" shell=");
    kernel::serial::puts(desktopReady ? "ready" : "blocked");
    kernel::serial::puts(" startMenu=");
    kernel::serial::puts(desktopReady ? "ready" : "blocked");
    kernel::serial::puts(" displayOptionsRegistered=");
    kernel::serial::puts(displayOptionsRegistered ? "yes" : "no");
    kernel::serial::puts(" displayOptionsLaunchable=");
    kernel::serial::puts(displayOptionsLaunchable ? "yes" : "no");
    kernel::serial::puts(" presenter=");
    kernel::serial::puts(backendReadiness.presenterActive != 0u ? "live" : "inactive");
    kernel::serial::puts(" proofCoordinator=disabled persistence=");
    kernel::serial::puts(persistenceReady ? "ready" : "blocked");
    kernel::serial::puts(" topologyTestControls=");
    kernel::serial::puts(backendReadiness.topologyControlsAvailable != 0u ? "yes" : "no");
    kernel::serial::puts(" realHardware=no result=");
    kernel::serial::puts(ready ? "ready\n" : "blocked\n");
    if (!ready) {
        kernel::serial::puts("[QEMU-MANUAL] readiness blocker=");
        if (!backendReadiness.backendInitialized) kernel::serial::puts("backend-not-initialized");
        else if (!outputsReady) kernel::serial::puts("two-operational-outputs-or-target-inventory-unavailable");
        else if (!desktopReady) kernel::serial::puts("normal-desktop-not-initialized");
        else if (!displayOptionsRegistered) kernel::serial::puts("DisplayOptions-not-registered");
        else if (!displayOptionsLaunchable) kernel::serial::puts("DisplayOptions-window-launch-failed");
        else if (!logicalModesValid) kernel::serial::puts("active-logical-modes-invalid");
        else if (!backendReadiness.presenterActive) kernel::serial::puts("live-presenter-inactive");
        else if (!persistenceReady) kernel::serial::puts("persistent-storage-not-writable");
        else kernel::serial::puts("topology-test-controls-unavailable");
        kernel::serial::putc('\n');
    }
    return ready;
}
#endif

static const char* framebuffer_format_name(guideXOS::FramebufferFormat format)
{
    switch (format) {
    case guideXOS::FramebufferFormat::R8G8B8A8: return "R8G8B8A8";
    case guideXOS::FramebufferFormat::B8G8R8A8: return "B8G8R8A8";
    default: return "Unknown";
    }
}

static const char* multiboot_framebuffer_format_name(const kernel::multiboot::Info* info)
{
    if (!info) {
        return "Unknown";
    }

    switch (info->framebuffer_type) {
    case kernel::multiboot::FRAMEBUFFER_TYPE_RGB:
        switch (info->framebuffer_bpp) {
        case 32: return "RGB32";
        case 24: return "RGB24";
        case 16: return "RGB565";
        default: return "RGB-direct";
        }
    case kernel::multiboot::FRAMEBUFFER_TYPE_INDEXED:
        return "Indexed";
    case kernel::multiboot::FRAMEBUFFER_TYPE_EGA_TEXT:
        return "Text";
    default:
        return "Unknown";
    }
}

static void log_framebuffer_descriptor(
    const char* source,
    uint32_t framebufferCount,
    uint32_t index,
    uint32_t descriptorFlags,
    uint64_t base,
    uint64_t size,
    uint32_t width,
    uint32_t height,
    uint32_t pitch,
    uint32_t bpp,
    const char* format)
{
    kernel::serial::puts("[KERNEL] Framebuffer source=");
    kernel::serial::puts(source ? source : "(unknown)");
    kernel::serial::puts(" framebufferCount=");
    serial_put_u32_decimal(framebufferCount);
    kernel::serial::puts(" index=");
    serial_put_u32_decimal(index);

    kernel::serial::puts(" status=");
    if (descriptorFlags & guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_DUPLICATE) {
        kernel::serial::puts("duplicate");
    } else {
        kernel::serial::puts("canonical");
    }
    if (descriptorFlags & guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_ALIAS) {
        kernel::serial::puts(" alias");
    }
    if (descriptorFlags & guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_SAME_AS_PRIMARY) {
        kernel::serial::puts(" same-as-primary");
    }
    if (descriptorFlags & guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_SUSPICIOUS) {
        kernel::serial::puts(" suspicious");
    }
    if (descriptorFlags & guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_PRIMARY) {
        kernel::serial::puts(" primary");
    }
    if (descriptorFlags & guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_SELECTED) {
        kernel::serial::puts(" selected");
    }
    kernel::serial::puts(" base=");
    kernel::serial::put_hex64(base);
    kernel::serial::puts(" size=");
    kernel::serial::put_hex64(size);
    kernel::serial::puts(" geometry=");
    serial_put_u32_decimal(width);
    kernel::serial::putc('x');
    serial_put_u32_decimal(height);
    kernel::serial::puts(" pitch=");
    serial_put_u32_decimal(pitch);
    kernel::serial::puts(" bpp=");
    serial_put_u32_decimal(bpp);
    kernel::serial::puts(" format=");
    kernel::serial::puts(format ? format : "(unknown)");
    kernel::serial::puts("\n");
}

static void log_framebuffer_summary(
    uint32_t framebufferCount,
    uint32_t uniqueFramebufferCount,
    uint32_t duplicateFramebufferCount,
    uint32_t suspiciousFramebufferCount,
    uint32_t activeFramebufferTargetCount,
    uint32_t disabledFramebufferCandidateCount)
{
    kernel::serial::puts("[KERNEL] FramebufferCount=");
    serial_put_u32_decimal(framebufferCount);
    kernel::serial::puts(" UniqueFramebufferCount=");
    serial_put_u32_decimal(uniqueFramebufferCount);
    kernel::serial::puts(" DuplicateFramebufferCount=");
    serial_put_u32_decimal(duplicateFramebufferCount);
    kernel::serial::puts(" SuspiciousFramebufferCount=");
    serial_put_u32_decimal(suspiciousFramebufferCount);
    kernel::serial::puts(" ActiveFramebufferTargetCount=");
    serial_put_u32_decimal(activeFramebufferTargetCount);
    kernel::serial::puts(" DisabledDiagnosticFramebufferCandidateCount=");
    serial_put_u32_decimal(disabledFramebufferCandidateCount);
    kernel::serial::puts("\n");
}

#if defined(GXOS_RAMDISK_INTEGRITY_DIAGNOSTICS)
static uint64_t s_ramdiskDiagnosticExpectedCr3 = 0u;
static const guideXOS::BootInfo* s_ramdiskDiagnosticBootInfo = nullptr;

static const volatile uint64_t* ramdisk_diag_read_page_table(void*, uint64_t physicalAddress)
{
    if (physicalAddress >= guideXOS::ramdisk_diagnostic::kPhysicalIdentityLimit ||
        (physicalAddress & guideXOS::ramdisk_diagnostic::kPageMask) != 0u) {
        return nullptr;
    }
    // The loader identity-maps every page-table page before handing off CR3.
    return reinterpret_cast<const volatile uint64_t*>(
        static_cast<uintptr_t>(physicalAddress));
}

static bool ramdisk_diag_mapping_present(
    guideXOS::ramdisk_diagnostic::MappingStatus status)
{
    return status == guideXOS::ramdisk_diagnostic::MappingStatus::Mapped4K ||
           status == guideXOS::ramdisk_diagnostic::MappingStatus::Mapped2M ||
           status == guideXOS::ramdisk_diagnostic::MappingStatus::Mapped1G;
}

static bool ramdisk_diag_identity_mapping(uint64_t root, uint64_t virtualAddress,
                                          guideXOS::ramdisk_diagnostic::Mapping* out)
{
    if (!out) return false;
    const guideXOS::ramdisk_diagnostic::MappingStatus status =
        guideXOS::ramdisk_diagnostic::translate(
            root, virtualAddress, &ramdisk_diag_read_page_table, nullptr, out);
    return ramdisk_diag_mapping_present(status) &&
           out->physicalAddress == virtualAddress;
}

static const char* ramdisk_diag_firmware_reservation(
    const guideXOS::BootInfo* bi, uint64_t root)
{
    if (!bi || bi->MemoryMap == 0u || bi->MemoryMapEntryCount == 0u ||
        bi->MemoryMapEntryCount > kernel::memory::kMaxFirmwareMemoryDescriptors ||
        bi->MemoryMapDescriptorSize < sizeof(kernel::memory::FirmwareMemoryDescriptor) ||
        bi->MemoryMapDescriptorSize > 256u ||
        (bi->MemoryMapDescriptorSize & 7u) != 0u ||
        bi->MemoryMapEntryCount > UINT64_MAX / bi->MemoryMapDescriptorSize) {
        return "unavailable";
    }
    const uint64_t mapBytes = bi->MemoryMapEntryCount * bi->MemoryMapDescriptorSize;
    if (mapBytes == 0u || bi->MemoryMap > UINT64_MAX - mapBytes) {
        return "unavailable";
    }
    const uint64_t mapEnd = bi->MemoryMap + mapBytes;
    const uint64_t firstPage = bi->MemoryMap & ~guideXOS::ramdisk_diagnostic::kPageMask;
    const uint64_t lastPage = (mapEnd - 1u) & ~guideXOS::ramdisk_diagnostic::kPageMask;
    for (uint64_t page = firstPage; page <= lastPage; page += 4096u) {
        guideXOS::ramdisk_diagnostic::Mapping mapping{};
        if (!ramdisk_diag_identity_mapping(root, page, &mapping)) {
            return "map-unverified";
        }
    }

    const uint64_t ramdiskEnd = bi->RamdiskBase + bi->RamdiskSize;
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(
        static_cast<uintptr_t>(bi->MemoryMap));
    bool overlapsLoaderData = false;
    for (uint64_t index = 0u; index < bi->MemoryMapEntryCount; ++index) {
        const kernel::memory::FirmwareMemoryDescriptor* descriptor =
            reinterpret_cast<const kernel::memory::FirmwareMemoryDescriptor*>(
                bytes + index * bi->MemoryMapDescriptorSize);
        if (descriptor->numberOfPages == 0u ||
            descriptor->numberOfPages > UINT64_MAX / 4096u) continue;
        const uint64_t descriptorBytes = descriptor->numberOfPages * 4096u;
        if (descriptor->physicalStart > UINT64_MAX - descriptorBytes) continue;
        const uint64_t descriptorEnd = descriptor->physicalStart + descriptorBytes;
        if (bi->RamdiskBase < descriptorEnd && descriptor->physicalStart < ramdiskEnd &&
            descriptor->type == kernel::memory::kEfiLoaderDataMemoryType) {
            overlapsLoaderData = true;
            if (descriptor->physicalStart <= bi->RamdiskBase && descriptorEnd >= ramdiskEnd) {
                return "efi-loader-data-full";
            }
        }
    }
    return overlapsLoaderData ? "efi-loader-data-partial" : "not-efi-loader-data";
}

static void ramdisk_diag_checkpoint(const char* stage,
                                    const guideXOS::BootInfo* bi,
                                    uint64_t expectedCr3)
{
    const uint64_t currentCr3 = kernel::arch::read_cr3();
    const uint64_t currentRoot = currentCr3 &
        guideXOS::ramdisk_diagnostic::kAddressMask;
    const uint64_t expectedRoot = expectedCr3 &
        guideXOS::ramdisk_diagnostic::kAddressMask;
    const bool expectedRootMatches = expectedRoot != 0u && currentRoot == expectedRoot;

    kernel::serial::puts("S22R28R3R2_STAGE stage=");
    kernel::serial::puts(stage ? stage : "unknown");
    kernel::serial::puts(" currentCR3=0x");
    kernel::serial::put_hex64(currentCr3);
    kernel::serial::puts(" expectedCR3=0x");
    kernel::serial::put_hex64(expectedCr3);
    kernel::serial::puts(" rootMatch=");
    kernel::serial::puts(expectedRootMatches ? "yes" : "no");
    if (!bi || bi->Magic != guideXOS::GUIDEXOS_BOOTINFO_MAGIC ||
        bi->Version != guideXOS::GUIDEXOS_BOOTINFO_VERSION ||
        bi->Size != sizeof(guideXOS::BootInfo) || bi->RamdiskBase == 0u ||
        bi->RamdiskSize < guideXOS::ramdisk_diagnostic::kSectorBytes ||
        bi->RamdiskBase > UINT64_MAX - bi->RamdiskSize) {
        kernel::serial::puts(" bootinfo-or-ramdisk=invalid\n");
        return;
    }

    kernel::serial::puts(" base=0x");
    kernel::serial::put_hex64(bi->RamdiskBase);
    kernel::serial::puts(" length=0x");
    kernel::serial::put_hex64(bi->RamdiskSize);
    kernel::serial::puts(" addressContract=physical vaUsed=0x");
    kernel::serial::put_hex64(
        guideXOS::ramdisk_diagnostic::kKernelRamdiskVirtualBase);
    kernel::serial::puts(" mapping=");

    guideXOS::ramdisk_diagnostic::Mapping ramdiskMapping{};
    guideXOS::ramdisk_diagnostic::Mapping lastMapping{};
    guideXOS::ramdisk_diagnostic::MappingStatus status =
        guideXOS::ramdisk_diagnostic::MappingStatus::Invalid;
    guideXOS::ramdisk_diagnostic::MappingStatus lastStatus =
        guideXOS::ramdisk_diagnostic::MappingStatus::Invalid;
    bool rangeMapped = false;
    uint64_t backingPagesVerified = 0u;
    uint64_t firstMapMismatch = 0u;
    if (!expectedRootMatches) {
        kernel::serial::puts("unverified-root-mismatch");
    } else {
        status = guideXOS::ramdisk_diagnostic::translate(
            currentRoot,
            guideXOS::ramdisk_diagnostic::kKernelRamdiskVirtualBase,
            &ramdisk_diag_read_page_table, nullptr, &ramdiskMapping);
        lastStatus = guideXOS::ramdisk_diagnostic::translate(
            currentRoot,
            guideXOS::ramdisk_diagnostic::kKernelRamdiskVirtualBase +
                bi->RamdiskSize - 1u,
            &ramdisk_diag_read_page_table, nullptr, &lastMapping);
        kernel::serial::puts(guideXOS::ramdisk_diagnostic::mapping_status_name(status));
        if (ramdisk_diag_mapping_present(status)) {
            kernel::serial::puts(":phys=0x");
            kernel::serial::put_hex64(ramdiskMapping.physicalAddress);
            kernel::serial::puts(" shift=0x");
            kernel::serial::put_hex32(ramdiskMapping.pageShift);
            kernel::serial::puts(" writable=");
            kernel::serial::puts(ramdiskMapping.writable ? "yes" : "no");
            kernel::serial::puts(" user=");
            kernel::serial::puts(ramdiskMapping.user ? "yes" : "no");
            kernel::serial::puts(" executable=");
            kernel::serial::puts(ramdiskMapping.executable ? "yes" : "no");
            rangeMapped = guideXOS::ramdisk_diagnostic::range_maps_to_physical(
                currentRoot,
                guideXOS::ramdisk_diagnostic::kKernelRamdiskVirtualBase,
                bi->RamdiskBase, bi->RamdiskSize,
                &ramdisk_diag_read_page_table, nullptr,
                &backingPagesVerified, &firstMapMismatch) &&
                ramdisk_diag_mapping_present(lastStatus) &&
                lastMapping.physicalAddress == bi->RamdiskBase + bi->RamdiskSize - 1u;
        }
    }

    kernel::serial::puts(" fullRangeBacking=");
    kernel::serial::puts(rangeMapped &&
        ramdiskMapping.physicalAddress == bi->RamdiskBase ? "yes" : "no");
    kernel::serial::puts(" backingPagesVerified=");
    kernel::serial::put_hex64(backingPagesVerified);
    kernel::serial::puts(" firstMapMismatch=0x");
    kernel::serial::put_hex64(firstMapMismatch);
    kernel::serial::puts(" fnv1a64=");
    if (expectedRootMatches && rangeMapped &&
        ramdiskMapping.physicalAddress == bi->RamdiskBase) {
        guideXOS::ramdisk_diagnostic::SectorZero sector{};
        if (guideXOS::ramdisk_diagnostic::observe_sector_zero(
                reinterpret_cast<const void*>(static_cast<uintptr_t>(
                    guideXOS::ramdisk_diagnostic::kKernelRamdiskVirtualBase)),
                &sector)) {
            kernel::serial::put_hex64(sector.fnv1a64);
            kernel::serial::puts(" bpb(sig=0x");
            kernel::serial::put_hex16(sector.signature);
            kernel::serial::puts(" bps=0x");
            kernel::serial::put_hex16(sector.bytesPerSector);
            kernel::serial::puts(" spc=0x");
            kernel::serial::put_hex8(sector.sectorsPerCluster);
            kernel::serial::puts(" reserved=0x");
            kernel::serial::put_hex16(sector.reservedSectors);
            kernel::serial::puts(" fats=0x");
            kernel::serial::put_hex8(sector.fatCount);
            kernel::serial::puts(")");
        } else {
            kernel::serial::puts("unavailable");
        }
    } else {
        kernel::serial::puts("unavailable(mapping-unverified)");
    }

    kernel::serial::puts(" firmwareReservation=");
    kernel::serial::puts(expectedRootMatches ?
        ramdisk_diag_firmware_reservation(bi, currentRoot) : "map-unverified");
    kernel::serial::puts(" taskArena=0x");
    kernel::serial::put_hex64(bi->TaskFrameArenaBase);
    kernel::serial::puts("/0x");
    kernel::serial::put_hex64(bi->TaskFrameArenaSize);
    const bool arenaRangeValid = bi->TaskFrameArenaBase <=
        UINT64_MAX - bi->TaskFrameArenaSize;
    const uint64_t arenaEnd = arenaRangeValid ?
        bi->TaskFrameArenaBase + bi->TaskFrameArenaSize : 0u;
    const uint64_t ramdiskEnd = bi->RamdiskBase + bi->RamdiskSize;
    const bool overlapsArena = arenaRangeValid && bi->TaskFrameArenaSize != 0u &&
        bi->RamdiskBase < arenaEnd && bi->TaskFrameArenaBase < ramdiskEnd;
    kernel::serial::puts(" taskArenaRelation=");
    kernel::serial::puts(!arenaRangeValid ? "invalid" :
        (overlapsArena ? "overlap" : "outside-task-arena"));
    kernel::serial::puts(" frameOwner=");
    kernel::serial::puts(kernel::memory::frame_owner_initialized() ?
        "initialized-task-arena-only" : "not-initialized");
    kernel::serial::puts("\n");
}
#endif

} // namespace

#if defined(GXOS_RAMDISK_INTEGRITY_DIAGNOSTICS)
extern "C" void kernel_ramdisk_early_entry_checkpoint(void* bootInfo,
                                                        uint64_t expectedCr3)
{
    kernel::serial::init();
    s_ramdiskDiagnosticExpectedCr3 = expectedCr3;
    s_ramdiskDiagnosticBootInfo = static_cast<const guideXOS::BootInfo*>(bootInfo);
    ramdisk_diag_checkpoint("kernel-entry-after-cr3",
                            s_ramdiskDiagnosticBootInfo, expectedCr3);
}

extern "C" void kernel_ramdisk_attachment_checkpoint(const void* ramdiskBase,
                                                       uint64_t ramdiskSize)
{
    if (!s_ramdiskDiagnosticBootInfo ||
        reinterpret_cast<uintptr_t>(ramdiskBase) !=
            guideXOS::ramdisk_diagnostic::kKernelRamdiskVirtualBase ||
        ramdiskSize != s_ramdiskDiagnosticBootInfo->RamdiskSize) {
        kernel::serial::puts("S22R28R3R2_STAGE stage=kernel-before-ramdisk-attach status=bootinfo-range-mismatch\n");
        return;
    }
    ramdisk_diag_checkpoint("kernel-before-ramdisk-attach",
                            s_ramdiskDiagnosticBootInfo,
                            s_ramdiskDiagnosticExpectedCr3);
}
#endif
#endif

#if defined(GXOS_QEMU_VIRTIO_GPU_DISPLAY_CONFIGURATION_CONTROL_ACTIVE) || defined(GXOS_QEMU_VIRTIO_GPU_DISPLAY_CONFIGURATION_PERSISTENCE_ACTIVE)
static bool initialize_qemu_display_configuration_storage()
{
    kernel::serial::puts("[QEMU-PERSISTENCE] initializing writable display configuration store\n");
    kernel::feature_report::init();
    kernel::block::init();
    kernel::fs_fat::init();
    kernel::msi::init();
    kernel::virtio::block::init();
    kernel::ata::init();
    kernel::nvme::init();
    kernel::vfs::init();

    bool mounted = kernel::vfs::get_mount("/") != nullptr;
    for (uint8_t index = 0u; !mounted && index < kernel::block::device_count(); ++index) {
        if (kernel::vfs::mount("/", index) != 0xFF) mounted = true;
    }
    kernel::serial::puts("[QEMU-PERSISTENCE] config store mount=");
    kernel::serial::puts(mounted ? "ready" : "unavailable");
    kernel::serial::puts(" writable=expected artifact=ESP\n");
    return mounted;
}
#endif

static bool is_transient_block_device(const kernel::block::BlockDevice* device)
{
    if (!device || !device->name[0]) return true;
    if (device->name[0] == 'r' && device->name[1] == 'a' && device->name[2] == 'm') return true;
    if (device->name[0] == 'w' && device->name[1] == 'a' && device->name[2] == 'l' &&
        device->name[3] == 'l' && device->name[4] == 'i' && device->name[5] == 'm' &&
        device->name[6] == 'g' && device->name[7] == '\0') return true;
    return false;
}

static bool mount_persistent_storage()
{
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
    // The preview package source must remain the immutable boot image at `/`.
    // User data is discovered later and mounted only at `/Documents`.
    kernel::serial::puts("[KERNEL] Public preview: writable root-device discovery disabled; trusted boot image owns /\n");
    return false;
#else
    if (kernel::vfs::get_mount("/")) {
        kernel::serial::puts("[KERNEL] Persistent storage already mounted at /\n");
        return true;
    }

    for (uint8_t index = 0; index < kernel::block::MAX_BLOCK_DEVICES; ++index) {
        const kernel::block::BlockDevice* device = kernel::block::get_device(index);
        if (!device || is_transient_block_device(device) || !device->readFn || !device->writeFn) continue;

        kernel::serial::puts("[KERNEL] Trying persistent storage device ");
        kernel::serial::puts(device->name);
        kernel::serial::puts(" at /\n");
        const uint8_t mountResult = kernel::vfs::mount("/", index);
        if (mountResult != 0xFF) {
            kernel::serial::puts("[KERNEL] Successfully mounted persistent storage from ");
            kernel::serial::puts(device->name);
            kernel::serial::puts("\n");
            return true;
        }
    }

    kernel::serial::puts("[KERNEL] WARNING: No writable persistent storage filesystem found\n");
    return false;
#endif
}

#if defined(GXOS_ENABLE_CPL3_FAULT_RECOVERY_DIAGNOSTIC)
static kernel::cpl3_fault_recovery_diagnostic::Gate s_cpl3FaultRecoveryDiagnosticGate;
static bool s_cpl3NormalTaskBaselinePassed = false;

static bool cpl3_diagnostic_text_equal(const char* left, const char* right)
{
    if (!left || !right) return false;
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static bool cpl3_diagnostic_mount_is_fat32(const char* label,
                                           const char* path,
                                           const char* exactMountPath,
                                           bool requireWritable,
                                           bool requireAlias,
                                           const char* expectedSource)
{
    const kernel::vfs::MountPoint* mount = kernel::vfs::get_mount(path);
    const bool exactPath = mount && cpl3_diagnostic_text_equal(mount->path, exactMountPath);
    const kernel::fs_fat::FATVolume* volume = mount &&
        mount->fsType == kernel::vfs::FS_TYPE_FAT32
        ? kernel::fs_fat::get_volume(mount->fsVolumeIndex) : nullptr;
    const bool volumeReady = volume && volume->mounted &&
        volume->type == kernel::fs_fat::FAT_TYPE_FAT32;
    const bool writableReady = !requireWritable || (mount && !mount->readOnly);
    const bool aliasReady = !requireAlias || (mount && mount->alias &&
        cpl3_diagnostic_text_equal(mount->sourcePrefix, expectedSource));

    kernel::serial::puts("[CPL3-FAULT-GATE] mount ");
    kernel::serial::puts(label);
    kernel::serial::puts(" state=");
    kernel::serial::puts(!mount ? "absent" : "present");
    if (mount) {
        kernel::serial::puts(" path=");
        kernel::serial::puts(mount->path);
        kernel::serial::puts(" fs=");
        kernel::serial::puts(kernel::vfs::fs_type_name(mount->fsType));
        kernel::serial::puts(" active=");
        kernel::serial::puts(mount->active ? "yes" : "no");
        kernel::serial::puts(" readOnly=");
        kernel::serial::puts(mount->readOnly ? "yes" : "no");
        kernel::serial::puts(" alias=");
        kernel::serial::puts(mount->alias ? "yes" : "no");
        kernel::serial::puts(" volume=");
        kernel::serial::puts(volumeReady ? "mounted-fat32" : "not-mounted-fat32");
        if (mount->alias) {
            kernel::serial::puts(" source=");
            kernel::serial::puts(mount->sourcePrefix);
        }
    }
    kernel::serial::puts(" result=");
    kernel::serial::puts((mount && mount->active && exactPath && volumeReady &&
                          writableReady && aliasReady) ? "PASS\n" : "FAIL\n");
    return mount && mount->active && exactPath && volumeReady && writableReady && aliasReady;
}
static bool cpl3_diagnostic_directory_ready(const char* label, const char* path)
{
    kernel::vfs::FileInfo info{};
    const kernel::vfs::Status status = kernel::vfs::stat(path, &info);
    const bool ready = status == kernel::vfs::VFS_OK &&
        info.type == kernel::vfs::FILE_TYPE_DIRECTORY;
    kernel::serial::puts("[CPL3-FAULT-GATE] path=");
    kernel::serial::puts(path);
    kernel::serial::puts(" kind=");
    kernel::serial::puts(label);
    kernel::serial::puts(" status=");
    kernel::serial::puts(kernel::vfs::status_name(status));
    kernel::serial::puts(" type=");
    kernel::serial::put_hex8(static_cast<uint8_t>(info.type));
    kernel::serial::puts(" result=");
    kernel::serial::puts(ready ? "PASS\n" : "FAIL\n");
    return ready;
}

static bool cpl3_diagnostic_readiness(const char* phase,
                                     bool requireNormalCpl3Baseline = true)
{
    kernel::serial::puts("[CPL3-FAULT-GATE] readiness phase=");
    kernel::serial::puts(phase);
    kernel::serial::puts(" normalCpl3Baseline=");
    kernel::serial::puts(!requireNormalCpl3Baseline ? "DEFERRED\n" :
        (s_cpl3NormalTaskBaselinePassed ? "PASS\n" : "FAIL\n"));

    const bool rootMountReady = cpl3_diagnostic_mount_is_fat32(
        "root", "/", "/", false, false, nullptr);
    const kernel::vfs::MountPoint* rootMount = kernel::vfs::get_mount("/");
    const kernel::vfs::MountPoint* appsMount = kernel::vfs::get_mount("/Apps");
    const bool trustedRootReady = rootMount && rootMount->readOnly &&
        kernel::ramdisk::is_readonly_release_image_device(
            rootMount->blockDevIndex, rootMount->blockDeviceGeneration);
    kernel::serial::puts("[CPL3-FAULT-GATE] root-source=");
    kernel::serial::puts(trustedRootReady ? "read-only-release-ramdisk PASS\n" :
                                           "not-read-only-release-ramdisk FAIL\n");
    const bool appsMountReady = cpl3_diagnostic_mount_is_fat32(
        "apps-resolution", "/Apps", rootMount ? rootMount->path : nullptr,
        false, false, nullptr) && appsMount == rootMount && rootMount && !rootMount->alias;
    kernel::serial::puts("[CPL3-FAULT-GATE] mount apps-source=");
    kernel::serial::puts(appsMountReady ? "root-fat32 PASS\n" : "root-fat32 FAIL\n");

    const bool documentsMountReady = cpl3_diagnostic_mount_is_fat32(
        "documents", "/Documents", "/Documents", true, false, nullptr);
    const bool appDataMountReady = cpl3_diagnostic_mount_is_fat32(
        "appdata", "/AppData", "/AppData", true, true, "/APPDATA");
    const kernel::user_data_volume::MountStatus userDataStatus =
        kernel::user_data_volume::last_mount_status();
    const bool userDataMountReady = userDataStatus == kernel::user_data_volume::MOUNT_OK ||
        userDataStatus == kernel::user_data_volume::MOUNT_ALREADY_READY;
    kernel::serial::puts("[CPL3-FAULT-GATE] user-data-mount status=");
    kernel::serial::puts(kernel::user_data_volume::mount_status_name(userDataStatus));
    kernel::serial::puts(" result=");
    kernel::serial::puts(userDataMountReady ? "PASS\n" : "FAIL\n");
    const bool rootPathReady = cpl3_diagnostic_directory_ready("root", "/");
    const bool appsPathReady = cpl3_diagnostic_directory_ready("apps", "/Apps");
    const bool documentsPathReady = cpl3_diagnostic_directory_ready("documents", "/Documents");
    const bool appDataPathReady = cpl3_diagnostic_directory_ready("appdata", "/AppData");
    const bool packagePathReady = cpl3_diagnostic_directory_ready("package", "/Apps/PacMan");

    kernel::vfs::FileInfo manifestInfo{};
    const kernel::vfs::Status manifestStatus = kernel::vfs::stat(
        "/Apps/PacMan/app.json", &manifestInfo);
    const bool manifestReady = manifestStatus == kernel::vfs::VFS_OK &&
        manifestInfo.type == kernel::vfs::FILE_TYPE_REGULAR && manifestInfo.size > 0;
    kernel::serial::puts("[CPL3-FAULT-GATE] path=/Apps/PacMan/app.json status=");
    kernel::serial::puts(kernel::vfs::status_name(manifestStatus));
    kernel::serial::puts(" type=");
    kernel::serial::put_hex8(static_cast<uint8_t>(manifestInfo.type));
    kernel::serial::puts(" bytes=");
    kernel::serial::put_hex64(manifestInfo.size);
    kernel::serial::puts(" result=");
    kernel::serial::puts(manifestReady ? "PASS\n" : "FAIL\n");

    const kernel::native_elf::PackageInfo* pacman =
        kernel::native_elf::registered_package("PacMan");
    char executablePath[256] = {};
    bool executablePathBuilt = false;
    if (pacman) {
        uint32_t rootLength = 0;
        uint32_t executableLength = 0;
        while (pacman->root[rootLength]) ++rootLength;
        while (pacman->executable[executableLength]) ++executableLength;
        if (rootLength + 1u + executableLength < sizeof(executablePath)) {
            for (uint32_t index = 0; index < rootLength; ++index) {
                executablePath[index] = pacman->root[index];
            }
            executablePath[rootLength] = '/';
            for (uint32_t index = 0; index < executableLength; ++index) {
                executablePath[rootLength + 1u + index] = pacman->executable[index];
            }
            executablePath[rootLength + 1u + executableLength] = '\0';
            executablePathBuilt = true;
        }
    }
    kernel::vfs::FileInfo executableInfo{};
    const kernel::vfs::Status executableStatus = executablePathBuilt
        ? kernel::vfs::stat(executablePath, &executableInfo) : kernel::vfs::VFS_ERR_INVALID;
    const bool executableReady = executableStatus == kernel::vfs::VFS_OK &&
        executableInfo.type == kernel::vfs::FILE_TYPE_REGULAR && pacman &&
        executableInfo.size == pacman->executableBytes;
    const bool discoveryReady = pacman && pacman->valid && pacman->executableBytes > 0 &&
        executableReady;
    kernel::serial::puts("[CPL3-FAULT-GATE] app-discovery package=PacMan state=");
    kernel::serial::puts(pacman ? "registered" : "missing");
    if (pacman) {
        kernel::serial::puts(" id=");
        kernel::serial::puts(pacman->id);
        kernel::serial::puts(" executable=");
        kernel::serial::puts(pacman->executable);
        kernel::serial::puts(" bytes=");
        kernel::serial::put_hex64(pacman->executableBytes);
    }
    kernel::serial::puts(" executableStatus=");
    kernel::serial::puts(kernel::vfs::status_name(executableStatus));
    if (executablePathBuilt) {
        kernel::serial::puts(" executablePath=");
        kernel::serial::puts(executablePath);
    }
    kernel::serial::puts(" result=");
    kernel::serial::puts(discoveryReady ? "PASS\n" : "FAIL\n");

    const bool normalBaselineReady = !requireNormalCpl3Baseline ||
        s_cpl3NormalTaskBaselinePassed;
    const bool ready = normalBaselineReady && rootMountReady && trustedRootReady &&
        appsMountReady && userDataMountReady &&
        documentsMountReady && appDataMountReady && rootPathReady && appsPathReady &&
        documentsPathReady && appDataPathReady && packagePathReady && manifestReady &&
        discoveryReady;
    kernel::serial::puts("[CPL3-FAULT-GATE] readiness result=");
    kernel::serial::puts(ready ? "READY\n" : "BLOCKED; no fault injection\n");
    return ready;
}
#endif

extern "C" void kernel_main(void* boot_environment, uint32_t boot_magic)
{
#if ARCH_HAS_PIC_8259
    // ============================================================
    // x86 / amd64 boot path  â€”  Multiboot (BIOS) or BootInfo (UEFI)
    // ============================================================

    // Initialize serial debug output early
    kernel::serial::init();
    kernel::serial::puts("[GXOS-BUILD] identity=");
    kernel::serial::puts(GXOS_BUILD_IDENTITY);
    kernel::serial::puts(" probe=");
    kernel::serial::puts(GXOS_BUILD_PROBE_ID);
    kernel::serial::puts("\n");
    kernel::serial::puts("[KERNEL] guideXOS kernel_main entered\n");
#if defined(GXOS_DESKTOP_CLEANUP_RUNTIME_PASS)
    kernel::serial::puts("[KERNEL] desktopCleanupRuntimePass=2\n");
#endif

    // Support both Multiboot (legacy) and BootInfo (UEFI) boot
    bool is_multiboot = (boot_magic == 0x2BADB002);
    bool is_bootinfo = false;
    
    guideXOS::BootInfo* bootinfo = nullptr;
    kernel::multiboot::Info* multiboot_info = nullptr;
    
    if (is_multiboot) {
        multiboot_info = static_cast<kernel::multiboot::Info*>(boot_environment);
        kernel::serial::puts("[KERNEL] Boot method: Multiboot\n");
    } else {
        bootinfo = static_cast<guideXOS::BootInfo*>(boot_environment);
        if (bootinfo && bootinfo->Magic == guideXOS::GUIDEXOS_BOOTINFO_MAGIC) {
            is_bootinfo = true;
            kernel::serial::puts("[KERNEL] Boot method: UEFI BootInfo\n");
            kernel::mmio::set_kernel_physical_base(bootinfo->KernelPhysicalBase);
            kernel::nic::set_kernel_physical_base(bootinfo->KernelPhysicalBase);
            kernel::virtio::rng::set_kernel_physical_base(bootinfo->KernelPhysicalBase);
            kernel::virtio::gpu::set_kernel_physical_base(bootinfo->KernelPhysicalBase);
        }
    }
    
    // If neither boot method is valid, halt
    if (!is_multiboot && !is_bootinfo) {
        kernel::serial::puts("[KERNEL] ERROR: No valid boot method detected, halting\n");
        while(1) { }
    }

    if (is_bootinfo) {
        // Initialize only the bounded task-frame owner. The address-space
        // fixture remains a hosted diagnostic; no task CR3 is activated here.
        (void)kernel::memory::initialize_amd64_task_memory(bootinfo);
#if defined(GXOS_RAMDISK_INTEGRITY_DIAGNOSTICS)
        ramdisk_diag_checkpoint("kernel-after-frame-owner-init", bootinfo,
                                s_ramdiskDiagnosticExpectedCr3);
#endif
    }
    
    // Initialize framebuffer for graphics mode
    bool has_fb = false;
#if defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
    bool manualPersistenceReady = false;
    bool manualReadinessReported = false;
#endif
    
    if (is_bootinfo) {
        has_fb = kernel::framebuffer::init_from_bootinfo(bootinfo);
    } else {
        has_fb = kernel::framebuffer::init(multiboot_info);
    }

    // Diagnostic-only virtio-gpu probe runs regardless of framebuffer
    // handoff success so QEMU display discovery logs are still captured
    // on GOP/BootInfo paths that do not expose a usable framebuffer array.
    kernel::virtio::gpu::init();

    bool qemuManualVirtualFramebuffer = false;
#if defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
    if (!has_fb) {
        // VirtIO-GPU owns the visible scanouts in this explicitly QEMU-only
        // validation build.  Give the normal desktop lifecycle the bounded
        // software canvas it expects; the live presenter copies this canvas
        // into the already-active VirtIO-GPU resources.
        qemuManualVirtualFramebuffer = kernel::framebuffer::init_virtual(2560u, 800u);
        has_fb = qemuManualVirtualFramebuffer;
        kernel::serial::puts("[QEMU-MANUAL] softwareCanvas=2560x800 hostGtkWindowSize=host-managed-qemu-gtk realHardware=no\n");
    }
#endif
    
    if (has_fb) {
        if (qemuManualVirtualFramebuffer) {
            kernel::serial::puts("[KERNEL] QEMU-only VirtIO-GPU manual virtual framebuffer ready; firmware GOP remains disabled\n");
        } else if (is_bootinfo && bootinfo) {
            uint32_t framebufferCount = bootinfo->FramebufferCount;
            if (framebufferCount > guideXOS::GUIDEXOS_MAX_FRAMEBUFFERS) {
                kernel::serial::puts("[KERNEL] WARNING: BootInfo framebufferCount exceeds array bound; truncating log\n");
                framebufferCount = guideXOS::GUIDEXOS_MAX_FRAMEBUFFERS;
            }

            const kernel::framebuffer::DiagnosticFramebufferInventorySummary& framebufferInventory =
                kernel::framebuffer::diagnostic_framebuffer_inventory_summary();
            log_framebuffer_summary(
                framebufferInventory.RawCount,
                framebufferInventory.UniqueCount,
                framebufferInventory.DuplicateCount,
                framebufferInventory.SuspiciousCount,
                framebufferInventory.ActiveRenderTargetCount,
                framebufferInventory.DisabledCandidateCount);

            if (framebufferCount == 0u) {
                kernel::serial::puts("[KERNEL] WARNING: BootInfo framebufferCount=0; logging primary framebuffer fields only\n");
                log_framebuffer_descriptor(
                    "UEFI BootInfo",
                    0u,
                    0u,
                    guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_PRIMARY | guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_SELECTED,
                    bootinfo->FramebufferBase,
                    bootinfo->FramebufferSize,
                    bootinfo->FramebufferWidth,
                    bootinfo->FramebufferHeight,
                    bootinfo->FramebufferPitch,
                    kernel::framebuffer::get_bpp(),
                    framebuffer_format_name(bootinfo->FramebufferFormat));
            } else {
                for (uint32_t i = 0; i < framebufferCount; ++i) {
                    const guideXOS::FramebufferDescriptor& descriptor = bootinfo->FramebufferDescriptors[i];
                    log_framebuffer_descriptor(
                        "UEFI BootInfo",
                        framebufferCount,
                        i,
                        descriptor.Flags,
                        descriptor.Base,
                        descriptor.Size,
                        descriptor.Width,
                        descriptor.Height,
                        descriptor.Pitch,
                        descriptor.BitsPerPixel,
                        framebuffer_format_name(descriptor.Format));
                }
            }

            // TODO: once bare-metal multi-target rendering is enabled, feed this
            // diagnostic descriptor list into the compositor's multi-framebuffer
            // render/present path; primary remains render target for now.
        } else {
            log_framebuffer_descriptor(
                "Multiboot",
                1u,
                0u,
                guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_PRIMARY | guideXOS::FRAMEBUFFER_DESCRIPTOR_FLAG_SELECTED,
                reinterpret_cast<uint64_t>(kernel::framebuffer::get_buffer()),
                static_cast<uint64_t>(kernel::framebuffer::get_pitch()) * static_cast<uint64_t>(kernel::framebuffer::get_height()),
                kernel::framebuffer::get_width(),
                kernel::framebuffer::get_height(),
                kernel::framebuffer::get_pitch(),
                kernel::framebuffer::get_bpp(),
                multiboot_framebuffer_format_name(multiboot_info));
        }

        // === GRAPHICS MODE BOOT ===
        kernel::serial::puts("[KERNEL] Framebuffer ready\n");
        
        // Clear screen to dark color
        kernel::framebuffer::clear(0xFF101828);
        
        // Initialize desktop and draw immediately (skip boot splash)
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_DESKTOP_INIT, 1u, "desktop-init");
        kernel::desktop::init();
        kernel::desktop::draw();
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_DESKTOP_INIT, 2u, "first-frame-presented");
#if defined(GXOS_PHYSICAL1_DIAGNOSTICS)
        physical1_visible_heartbeat(false);
#endif
        kernel::serial::puts("[KERNEL] Desktop drawn\n");
        
        // Set up IDT, remap PIC, enable interrupts
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_INTERRUPT_SETUP, 1u, "idt-pic-setup");
        kernel::interrupts::init();
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_INTERRUPT_SETUP, 2u, "idt-pic-enabled");
        kernel::serial::puts("[KERNEL] IDT + PIC initialized, interrupts enabled\n");
        
        // Initialize PIT timer for periodic IRQ0 (100 Hz heartbeat)
        // This ensures the CPU wakes from HLT regularly to poll input.
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_PIT_SETUP, 1u, "pit-init-register");
        kernel::pit::init(100);
        kernel::interrupts::register_irq(0, kernel::pit::irq_handler);
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_PIT_SETUP, 2u, "pit-irq0-registered");
        kernel::serial::puts("[KERNEL] PIT timer initialized, IRQ0 registered\n");

#if defined(GXOS_ENABLE_CPL3_DIAGNOSTIC) && \
    !defined(GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC)
        // Development-only, bounded CPL3 proof. The task runs on dedicated
        // kernel lifecycle/entry stacks and exits before normal services start.
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_CPL3_DIAGNOSTIC, 1u, "cpl3-s22r34-sequence");
#if defined(GXOS_ENABLE_CPL3_FAULT_RECOVERY_DIAGNOSTIC)
        s_cpl3NormalTaskBaselinePassed = kernel::protected_task::run_cpl3_diagnostic();
#else
        (void)kernel::protected_task::run_cpl3_diagnostic();
#endif
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_CPL3_DIAGNOSTIC, 2u, "cpl3-s22r34-complete");
#endif

        // MC6: detect HDA audio controllers once at boot (bounded PCI
        // scan + CORB/RIRB + codec enumeration; no DMA here). The desktop
        // volume UI and the lazy app-audio bring-up share this discovery.
        // The kernel slide base must be set first on UEFI boot: CORB/RIRB
        // DMA addresses are translated with it (raw virtual addresses
        // misdirect DMA whenever the load base differs from the link
        // base). On Multiboot the load base equals the link base, so the
        // identity default stands.
        if (is_bootinfo && bootinfo) {
            kernel::pci_audio::set_kernel_physical_base(bootinfo->KernelPhysicalBase);
            kernel::native_elf::audio_set_kernel_physical_base(bootinfo->KernelPhysicalBase);
        }
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_AUDIO_INIT, 1u, "pci-audio-init");
        kernel::pci_audio::init();
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_AUDIO_INIT, 2u, "pci-audio-init-complete");
        kernel::serial::puts("[KERNEL] Audio controllers detected: ");
        kernel::serial::put_hex8(kernel::pci_audio::controller_count());
        kernel::serial::puts("\n");
#if defined(GXOS_AUDIO_BOOT_SELFTEST)
        // Opt-in full DMA proof (QEMU proof builds only, never default:
        // it audibly exercises the hardware). See
        // kernel::native_elf::app_audio_boot_selftest.
        kernel::native_elf::app_audio_boot_selftest();
#endif

        // ============================================================
        // Storage Subsystem Initialization
        // ============================================================
        kernel::serial::puts("[KERNEL] Initializing storage subsystem...\n");
        
        // Initialize feature reporting
        kernel::feature_report::init();
        
        // Initialize block device layer
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_BLOCK_INIT, 1u, "block-device-init");
        kernel::block::init();
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_BLOCK_INIT, 2u, "block-device-init-complete");
        kernel::serial::puts("[KERNEL] Block device layer initialized\n");
        
        // Initialize filesystem drivers
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_FILESYSTEM_INIT, 1u, "filesystem-drivers-init");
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
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_FILESYSTEM_INIT, 2u, "filesystem-drivers-init-complete");
        
        kernel::serial::puts("[KERNEL] Filesystem drivers initialized (FAT32, ext2/4, NTFS, XFS)\n");
        
        // Initialize MSI/MSI-X subsystem
        kernel::msi::init();
        kernel::feature_report::complete_init(kernel::feature_report::INT_MSI);
        kernel::serial::puts("[KERNEL] MSI/MSI-X subsystem initialized\n");
        
        // Initialize VirtIO subsystem
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_VIRTIO_INIT, 1u, "virtio-block-rng-init");
        kernel::virtio::block::init();
        kernel::virtio::rng::init();
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_VIRTIO_INIT, 2u, "virtio-block-rng-init-complete");
        kernel::serial::puts("[KERNEL] VirtIO subsystem initialized\n");
        
        // Initialize ATA/SATA driver (scans for IDE and AHCI controllers)
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_ATA_SCAN, 1u, "ata-sata-scan");
        kernel::ata::init();
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_ATA_SCAN, 2u, "ata-sata-scan-complete");
        kernel::serial::puts("[KERNEL] ATA/SATA driver initialized, ");
        kernel::serial::put_hex32(kernel::ata::device_count());
        kernel::serial::puts(" drive(s) found\n");
        
        // Initialize NVMe driver (scans for NVMe controllers)
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_NVME_SCAN, 1u, "nvme-scan");
        kernel::nvme::init();
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_NVME_SCAN, 2u, "nvme-scan-complete");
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
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_VFS_INIT, 1u, "vfs-init");
        kernel::vfs::init();
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_VFS_INIT, 2u, "vfs-init-complete");
        kernel::serial::puts("[KERNEL] VFS layer initialized\n");
        
        // Report total block devices
        kernel::serial::puts("[KERNEL] Total block devices: ");
        kernel::serial::put_hex32(kernel::block::device_count());
        kernel::serial::putc('\n');
        
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_STORAGE_MOUNT, 1u, "persistent-storage-mount");
        const bool mounted = mount_persistent_storage();
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_STORAGE_MOUNT, 2u, "persistent-storage-mount-complete");
        kernel::native_elf::log_apps_lifecycle_checkpoint(
            kernel::native_elf::APPS_CHECKPOINT_INITIAL_MOUNT);

        if (is_bootinfo && bootinfo && bootinfo->RamdiskBase != 0 && bootinfo->RamdiskSize != 0) {
            kernel::serial::puts("[KERNEL] Boot wallpaper pack found in ramdisk.img\n");
            kernel::desktop::set_wallpaper_image_pack(
                reinterpret_cast<const void*>(static_cast<uintptr_t>(
                    guideXOS::ramdisk_diagnostic::kKernelRamdiskVirtualBase)),
                bootinfo->RamdiskSize);
#if defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE)
            (void)kernel::user_data_volume::mount_documents();
#endif
            mount_navigator_boot_ca_store_if_available();
            mount_navigator_boot_config_if_available();
        }

        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_PACKAGE_DISCOVERY, 1u, "vfs-settings-and-app-discovery");
        kernel::desktop::reload_persisted_wallpaper();
        kernel::desktop::reload_persisted_system_desktop_icons();
#if defined(GXOS_BARE_METAL)
        kernel::desktop::refresh_bare_metal_desktop_folders_after_vfs_ready();
#endif
        // Discover external NativeElf packages only after the persistent FAT
        // filesystem is mounted. The loader consumes /Apps through VFS and
        // never reaches back to a host filesystem path at runtime.
        kernel::native_elf::discover();
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_PACKAGE_DISCOVERY, 2u, "vfs-settings-and-app-discovery-complete");
        // The first desktop draw happens before VFS and the boot ramdisk are ready.
        // Redraw now so bare-metal thumbnails and the selected wallpaper use /system/wallpapers.
        kernel::desktop::draw();
#if defined(GXOS_PHYSICAL1_DIAGNOSTICS)
        physical1_visible_heartbeat(false);
#endif

#if defined(GXOS_ENABLE_S22R31_CPL3_TERMINATION_DIAGNOSTIC)
        // S22R31's task sequence includes a non-cooperative workload. Do not
        // enter CPL3 until the trusted root, /Apps, disposable user-data mounts,
        // and package discovery have passed the same checks used by fault
        // recovery. The task runner itself performs the three normal cycles
        // before it can reach the S22R31 cancellation workload.
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_CPL3_READINESS, 1u, "cpl3-readiness-check");
        const bool s22r31StartupReady = cpl3_diagnostic_readiness(
            "before-gate-a-normal-cycles", false);
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_CPL3_READINESS, 2u, "cpl3-readiness-check-complete");
        kernel::serial::puts("[S22R31-GATE-A] startup-mounts-and-app-discovery=");
        kernel::serial::puts(s22r31StartupReady ? "PASS\n" : "BLOCKED no-CPL3-task-started\n");
        if (s22r31StartupReady) {
            GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_CPL3_DIAGNOSTIC, 1u, "s22r34-deferred-sequence");
            s_cpl3NormalTaskBaselinePassed =
                kernel::protected_task::run_cpl3_diagnostic();
            GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_CPL3_DIAGNOSTIC, 2u, "s22r34-deferred-sequence-complete");
            kernel::serial::puts("[S22R31] diagnostic-sequence=");
            kernel::serial::puts(s_cpl3NormalTaskBaselinePassed
                ? "PASS\n" : "FAIL later-stage-stopped\n");
        } else {
            GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_CPL3_DIAGNOSTIC, 1u, "s22r34-deferred-sequence-blocked");
            GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_CPL3_DIAGNOSTIC, 2u, "s22r34-no-task-started");
            s_cpl3NormalTaskBaselinePassed = false;
        }
#endif

#if defined(GXOS_ENABLE_CPL3_FAULT_RECOVERY_DIAGNOSTIC)
        // Keep deliberate faults behind the normal CPL3 baseline, completed
        // VFS mounts, and successful /Apps package discovery. QAC can inspect
        // this read-only snapshot and then request each stage independently.
        if (s_cpl3FaultRecoveryDiagnosticGate.establish_readiness(
                cpl3_diagnostic_readiness("post-discovery"))) {
            kernel::serial::puts("[CPL3-FAULT-GATE] trigger=CTRL+ALT+D state=ARMED\n");
        } else {
            kernel::serial::puts("[CPL3-FAULT-GATE] trigger=CTRL+ALT+D state=BLOCKED\n");
        }
#endif

#if defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
#if defined(GXOS_QEMU_VIRTIO_GPU_DISPLAY_CONFIGURATION_PERSISTENCE_ACTIVE)
        manualPersistenceReady = mounted;
        if (manualPersistenceReady) {
            gxos::display::DisplayConfigurationService::requestStartupRestore();
        }
#else
        manualPersistenceReady = false;
#endif
#ifdef GXOS_FILE_OPERATIONS_RUNTIME_SMOKE_ACTIVE
        // Run the storage/clipboard regression immediately after VFS mount.
        // Network initialization can wait for DHCP on QEMU or physical
        // hardware, so it must not gate this filesystem-specific smoke result.
        kernel::serial::puts("[FILE-OPS-RUNTIME-SMOKE] issuing command=file-operations.runtime\n");
#ifdef GXOS_FILE_OPERATIONS_TRASH_RUNTIME_SMOKE_ACTIVE
        kernel::file_clipboard::run_trash_runtime_smoke();
#else
        kernel::file_clipboard::run_runtime_smoke();
#endif
        kernel::serial::puts("[FILE-OPS-RUNTIME-SMOKE] done\n");
#endif
#endif // GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE
        
        // ============================================================
        
        // ============================================================
        // Network Subsystem Initialization
        // ============================================================
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_NETWORK_INIT, 1u, "nic-and-network-init");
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
            GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_DHCP, 1u, "dhcp-discover");
            if (kernel::dhcp::discover() == kernel::dhcp::DHCP_OK) {
                kernel::serial::puts("[KERNEL] DHCP network configuration complete\n");
                kernel::dns::init();
            } else {
                kernel::serial::puts("[KERNEL] DHCP failed, keeping static network configuration\n");
            }
            GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_DHCP, 2u, "dhcp-discover-complete");
        }
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_NETWORK_INIT, 2u, "nic-and-network-init-complete");

        // Exercise the bounded Settings provider against the live kernel-owned
        // NIC/DHCP/IPv4 state once initialization is complete. This is also a
        // serial-visible runtime diagnostic for QEMU and hardware bring-up.
        gxos::network_settings::NetworkSnapshot settingsNetwork{};
        const gxos::network_settings::Result settingsNetworkResult =
            kernel::network_settings_provider::readSnapshot(&settingsNetwork);
        kernel::serial::puts("[SettingsNetwork] result=");
        kernel::serial::put_hex8(static_cast<uint8_t>(settingsNetworkResult));
        kernel::serial::puts(" state=");
        kernel::serial::put_hex8(static_cast<uint8_t>(settingsNetwork.state));
        kernel::serial::puts(" adapters=");
        kernel::serial::put_hex32(settingsNetwork.adapterCount);
        kernel::serial::putc('\n');
        for (uint32_t i = 0; i < settingsNetwork.adapterCount &&
             i < gxos::network_settings::kMaxAdapters; ++i) {
            const gxos::network_settings::NetworkInterfaceInfo& adapter = settingsNetwork.adapters[i];
            kernel::serial::puts("[SettingsNetwork] adapter=");
            kernel::serial::puts(adapter.name);
            kernel::serial::puts(" driver=");
            kernel::serial::puts(adapter.driver);
            kernel::serial::puts(" link=");
            kernel::serial::put_hex8(static_cast<uint8_t>(adapter.linkState));
            kernel::serial::puts(" dhcp=");
            kernel::serial::put_hex8(static_cast<uint8_t>(adapter.dhcpState));
            auto printNetworkAddress = [](const char* label,
                                          const gxos::network_settings::IPv4Value& address) {
                kernel::serial::puts(label);
                if (!address.available) {
                    kernel::serial::puts("unavailable");
                    return;
                }
                char text[16]{};
                if (gxos::network_settings::formatIPv4(address.value, text))
                    kernel::serial::puts(text);
                else
                    kernel::serial::puts("unavailable");
            };
            printNetworkAddress(" ipv4=", adapter.ipv4Address);
            printNetworkAddress(" mask=", adapter.subnetMask);
            printNetworkAddress(" gateway=", adapter.gateway);
            printNetworkAddress(" dns=", adapter.dns);
            kernel::serial::putc('\n');
        }
#if defined(GXOS_QEMU_NETWORK_CONFIGURATION_TRANSACTION_PROOF)
        kernel::qemu_network_configuration_proof::run();
#endif
        kernel::system_service_bridge::init();
        
        // ============================================================
        
        // Initialize PS/2 mouse driver and register IRQ12 handler
        // (PS/2 is used as fallback when USB HID is not available)
        kernel::serial::puts("[KERNEL] Initializing PS/2 mouse...\n");
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_PS2_MOUSE_INIT, 1u, "ps2-mouse-init");
        kernel::ps2mouse::init(kernel::framebuffer::get_width(),
                               kernel::framebuffer::get_height());
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_PS2_MOUSE_INIT, 2u, "ps2-mouse-init-complete");
        kernel::serial::puts("[KERNEL] PS/2 mouse init complete\n");
        kernel::interrupts::register_irq(12, kernel::ps2mouse::irq_handler);
        kernel::serial::puts("[KERNEL] IRQ12 handler registered and unmasked\n");
        
        // Initialize PS/2 keyboard driver and register IRQ1 handler
        kernel::serial::puts("[KERNEL] Initializing PS/2 keyboard...\n");
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_PS2_KEYBOARD_INIT, 1u, "ps2-keyboard-init");
        kernel::ps2keyboard::init();
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_PS2_KEYBOARD_INIT, 2u, "ps2-keyboard-init-complete");
        kernel::interrupts::register_irq(1, kernel::ps2keyboard::irq_handler);
        kernel::serial::puts("[KERNEL] IRQ1 (keyboard) handler registered\n");
        
        // Initialize input manager (handles USB HID, PS/2, VirtIO fallback)
        kernel::serial::puts("[KERNEL] Initializing input manager...\n");
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_INPUT_MANAGER_INIT, 1u, "input-manager-init");
        kernel::input::init(kernel::framebuffer::get_width(),
                            kernel::framebuffer::get_height());
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_INPUT_MANAGER_INIT, 2u, "input-manager-init-complete");
        kernel::serial::puts("[KERNEL] Input manager initialized\n");
#if defined(GXOS_PHYSICAL1_DIAGNOSTICS)
        kernel::serial::puts("[PHYSICAL1-USB] main-path=input::init; usb::init/xHCI discovery has no call from kernel_main\n");
#endif
        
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
#ifdef GXOS_AUDIO_BOOT_SELFTEST
        // MC6 app-level proof (proof builds only): launch the real AudioBeep
        // sample (permitted) and its permission-denied twin through the
        // production play_pcm path on real hardware. AudioBeep exits on its
        // own; the twin stays silent. Missile Command is exercised in a
        // follow-up run with monitor-driven input (it needs Escape to exit).
        kernel::native_elf::app_audio_app_proof();
#endif
        kernel::serial::puts("[KERNEL] Entering main loop (waiting for input)...\n");
        GXOS_PHYSICAL1_CHECKPOINT(PHYSICAL1_STAGE_DESKTOP_LOOP, 1u, "desktop-loop-enter");
#if defined(GXOS_PHYSICAL1_DIAGNOSTICS)
        uint64_t physical1LoopIterations = 0u;
#endif
        
        
        // Main kernel loop â€” poll input and redraw cursor
        while (1) {
#if defined(GXOS_PHYSICAL1_DIAGNOSTICS)
            ++physical1LoopIterations;
            gxos_physical1_loop_iterations = physical1LoopIterations;
            if ((physical1LoopIterations & 0x3Fu) == 0u) {
                physical1_visible_heartbeat(((physical1LoopIterations >> 6) & 1u) != 0u);
            }
#endif
            uint64_t workStartTicks = kernel::pit::ticks();

#if defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
            if (!manualReadinessReported) {
#if defined(GXOS_QEMU_VIRTIO_GPU_DISPLAY_CONFIGURATION_PERSISTENCE_ACTIVE)
                for (uint32_t restoreAttempt = 0u; restoreAttempt < 8u; ++restoreAttempt) {
                    gxos::display::DisplayConfigurationService::processPendingAtSafePoint();
                    kernel::virtio::gpu::presentation_tick();
                    if (gxos::display::DisplayConfigurationService::startupRestoreComplete()) break;
                }
#endif
                if (gxos::display::DisplayConfigurationService::startupRestoreComplete()) {
                    const bool manualLogicalConfigurationReady = initialize_manual_logical_configuration();
                    (void)manualLogicalConfigurationReady;
                    kernel::desktop::request_redraw();
                    log_manual_dual_monitor_validation_banner();
                    const bool manualReadinessReady = emit_manual_readiness_report(manualPersistenceReady);
                    (void)manualReadinessReady;
                    manualReadinessReported = true;
                } else {
                    manualPersistenceReady = false;
                    const bool manualReadinessReady = emit_manual_readiness_report(false);
                    (void)manualReadinessReady;
                    manualReadinessReported = true;
                }
            }
#endif

            // Poll input manager for updates (handles USB HID polling)
            kernel::input::poll();

            // Service bounded host-runtime requests on the dedicated COM2
            // channel. This reads current kernel providers per request.
            kernel::system_service_bridge::poll();
            
            // Poll network for received packets
            kernel::ipv4::poll_network();

            int8_t wheelDelta = kernel::input::mouse_scroll_y();
            
            if (kernel::input::mouse_dirty()) {
                kernel::input::mouse_clear_dirty();
                kernel::desktop::handle_mouse(
                    kernel::input::mouse_x(),
                    kernel::input::mouse_y(),
                    kernel::input::mouse_buttons());
#if defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
                // The manual VirtIO-GPU presenter is dirty-aware and copies
                // the normal desktop canvas asynchronously.  The legacy
                // framebuffer path presents directly from handle_mouse();
                // explicitly publish the same invalidation for QEMU manual
                // mode so pointer movement and clicks become visible.
                kernel::desktop::request_redraw();
#endif
            }

            if (wheelDelta != 0) {
                kernel::desktop::handle_mouse_wheel(
                    kernel::input::mouse_x(),
                    kernel::input::mouse_y(),
                    wheelDelta);
#if defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
                kernel::desktop::request_redraw();
#endif
            }
            
            // Process buffered keyboard input from PS/2 IRQ handler
            if (kernel::ps2keyboard::has_key()) {
                uint32_t modifiers = 0u;
                uint32_t key = kernel::ps2keyboard::get_key_with_modifiers(&modifiers);
                if (key != 0) {
#if defined(GXOS_ENABLE_CPL3_FAULT_RECOVERY_DIAGNOSTIC)
                    const bool cpl3DiagnosticKey =
                        kernel::cpl3_fault_recovery_diagnostic::Gate::is_trigger_key(key, modifiers);
                    if (cpl3DiagnosticKey) {
                        if (s_cpl3FaultRecoveryDiagnosticGate.request(key, modifiers)) {
                            kernel::serial::puts("[CPL3-FAULT-GATE] trigger accepted state=REQUESTED\n");
                        } else {
                            kernel::serial::puts("[CPL3-FAULT-GATE] trigger rejected state=");
                            kernel::serial::put_hex8(static_cast<uint8_t>(
                                s_cpl3FaultRecoveryDiagnosticGate.state()));
                            kernel::serial::puts("\n");
                        }
                    } else
#endif
                    {
#if defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
                    if (handle_manual_topology_control_key(key)) {
                        kernel::desktop::request_redraw();
                    } else
#endif
                    kernel::desktop::handle_key_with_modifiers(key, modifiers);
                    }
#if defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
                    // handle_key() redraws the software canvas directly, but
                    // the live VirtIO-GPU presenter must also observe an
                    // invalidation before it will transfer that canvas.
                    kernel::desktop::request_redraw();
#endif
                    // handle_key calls draw() internally; redraw cursor overlay
                    kernel::desktop::draw_cursor(
                        kernel::input::mouse_x(),
                        kernel::input::mouse_y());
                }
            }

            kernel::desktop::tick();

            // MC6: sustain the bare-metal audio pump on the desktop cadence
            // even when no application is running. Without this, mixer
            // voices queued just before app exit would never complete and
            // the DMA ring would loop stale content instead of decaying to
            // silence. Bounded, non-blocking, never sleeps.
            kernel::native_elf::app_audio_pump();

#if defined(GXOS_ENABLE_CPL3_FAULT_RECOVERY_DIAGNOSTIC)
            if (s_cpl3FaultRecoveryDiagnosticGate.state() ==
                kernel::cpl3_fault_recovery_diagnostic::GateState::Requested) {
                const bool readinessStillValid =
                    cpl3_diagnostic_readiness("before-execution");
                if (s_cpl3FaultRecoveryDiagnosticGate.begin(readinessStillValid)) {
                    const auto stage = s_cpl3FaultRecoveryDiagnosticGate.stage();
                    kernel::serial::puts("[CPL3-FAULT-GATE] diagnostic=begin stage=0x");
                    kernel::serial::put_hex8(static_cast<uint8_t>(stage));
                    kernel::serial::puts(" context=kernel-main-loop\n");
                    const bool passed =
                        kernel::protected_task::run_cpl3_fault_recovery_diagnostic(stage);
                    (void)s_cpl3FaultRecoveryDiagnosticGate.finish(passed);
                    kernel::serial::puts("[CPL3-FAULT-GATE] diagnostic=complete stage=0x");
                    kernel::serial::put_hex8(static_cast<uint8_t>(stage));
                    kernel::serial::puts(passed ? " result=PASS\n" : " result=FAIL\n");
                } else {
                    kernel::serial::puts("[CPL3-FAULT-GATE] diagnostic=blocked; no fault injection\n");
                }
            }
#endif

            // Check if any other source triggered a redraw
            if (kernel::desktop::needs_redraw()) {
                kernel::desktop::draw();
                kernel::desktop::draw_cursor(
                    kernel::input::mouse_x(),
                    kernel::input::mouse_y());
            }

            // The virtio-gpu live path consumes the normal desktop update
            // cadence; it does not own desktop/window state or input routing.
            kernel::virtio::gpu::presentation_tick();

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
#if defined(GXOS_QEMU_VIRTIO_GPU_PROBE_ACTIVE) && defined(GXOS_QEMU_VIRTIO_GPU_COMPOSITOR_LIVE)
        // QEMU virtio-gpu owns its scanout resources rather than exporting a
        // GOP framebuffer.  Keep this small probe-only pump separate from the
        // normal text fallback so the bounded live proof still receives PIT
        // ticks without creating a product compositor loop.
        kernel::interrupts::init();
        kernel::pit::init(100);
        kernel::interrupts::register_irq(0, kernel::pit::irq_handler);
#if defined(GXOS_QEMU_VIRTIO_GPU_DISPLAY_CONFIGURATION_CONTROL_ACTIVE) || defined(GXOS_QEMU_VIRTIO_GPU_DISPLAY_CONFIGURATION_PERSISTENCE_ACTIVE)
        const bool displayConfigurationStoreReady = initialize_qemu_display_configuration_storage();
        (void)displayConfigurationStoreReady;
#if defined(GXOS_QEMU_VIRTIO_GPU_DISPLAY_CONFIGURATION_PERSISTENCE_ACTIVE)
        gxos::display::DisplayConfigurationService::requestStartupRestore();
        for (uint32_t restoreAttempt = 0u; restoreAttempt < 8u &&
             !gxos::display::DisplayConfigurationService::startupRestoreComplete(); ++restoreAttempt) {
            gxos::display::DisplayConfigurationService::processPendingAtSafePoint();
            kernel::virtio::gpu::presentation_tick();
        }
#endif
#endif
        int32_t inputLeft = 0;
        int32_t inputTop = 0;
        int32_t inputRight = 0;
        int32_t inputBottom = 0;
        uint8_t inputMonitorCount = 0;
        kernel::display_input::DisplayInputMonitor inputMonitors[
            kernel::display_input::kDisplayInputMaxMonitors];
        const bool inputLayoutReady = kernel::virtio::gpu::get_display_input_layout(
            &inputLeft, &inputTop, &inputRight, &inputBottom,
            inputMonitors, kernel::display_input::kDisplayInputMaxMonitors,
            &inputMonitorCount);
        if (inputLayoutReady && inputMonitorCount > 0u) {
            const int32_t virtualWidth = inputRight - inputLeft;
            const int32_t virtualHeight = inputBottom - inputTop;
            kernel::serial::puts("[INPUT] QEMU input path=ps2-relative virtualDesktop=");
            serial_put_u32_decimal(static_cast<uint32_t>(virtualWidth));
            kernel::serial::putc('x');
            serial_put_u32_decimal(static_cast<uint32_t>(virtualHeight));
            kernel::serial::puts(" monitors=");
            serial_put_u32_decimal(inputMonitorCount);
            kernel::serial::putc('\n');
            kernel::ps2mouse::init(static_cast<uint32_t>(virtualWidth),
                                   static_cast<uint32_t>(virtualHeight));
            kernel::interrupts::register_irq(12, kernel::ps2mouse::irq_handler);
            kernel::input::init(static_cast<uint32_t>(virtualWidth),
                                static_cast<uint32_t>(virtualHeight));
            kernel::input::configure_display_layout(
                inputLeft, inputTop, inputRight, inputBottom,
                inputMonitors, inputMonitorCount);
            kernel::input::set_mapping_diagnostics(true, 96u);
#if !defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
            kernel::qemu_display_input_proof::init(
                virtualWidth, virtualHeight,
                kernel::input::get_display_input_mapper());
#endif
        } else {
            kernel::serial::puts(
                "[INPUT-PROOF] headAwareAbsolute=unavailable reason=virtio-gpu monitor geometry unavailable; live presentation retained\n");
        }
#if defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
        log_manual_dual_monitor_validation_banner();
#elif defined(GXOS_QEMU_VIRTIO_GPU_PROOF_ACTIVE) && defined(GXOS_QEMU_VIRTIO_GPU_DISPLAY_CONFIGURATION_CONTROL_ACTIVE)
        kernel::qemu_display_resolution_rebuild_proof::run();
        kernel::qemu_display_configuration_control_proof::run();
#elif defined(GXOS_QEMU_VIRTIO_GPU_PROOF_ACTIVE) && defined(GXOS_QEMU_VIRTIO_GPU_DISPLAY_CONFIGURATION_PERSISTENCE_ACTIVE)
        kernel::qemu_display_configuration_persistence_proof::run();
        kernel::qemu_display_resolution_persistence_proof::run();
#endif
#if defined(GXOS_QEMU_VIRTIO_GPU_DISPLAY_EVENTS_ACTIVE) && defined(GXOS_QEMU_VIRTIO_GPU_PROOF_ACTIVE) && !defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
        kernel::qemu_display_events_proof::run();
#endif
        kernel::serial::puts(
#if defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
            "[KERNEL] QEMU-only virtio-gpu manual presentation pump active; automatic proof disabled\n"
#else
            "[KERNEL] QEMU-only virtio-gpu live presentation pump active\n"
#endif
        );
        while (!kernel::virtio::gpu::presentation_finished()) {
            if (inputLayoutReady) {
                kernel::input::poll();
                if (kernel::input::mouse_dirty()) {
                    kernel::input::mouse_clear_dirty();
                    const kernel::display_input::DisplayPointerEvent* pointer =
                        kernel::input::get_last_pointer_event();
                    if (pointer != nullptr) {
#if !defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
                        kernel::qemu_display_input_proof::handle(*pointer);
#endif
                    }
                }
            }
            kernel::virtio::gpu::presentation_tick();
            // Consume the normal compositor invalidation request after the
            // live presenter has observed it, allowing clean-frame skips.
            (void)kernel::desktop::needs_redraw();
            kernel::arch::halt();
        }
        if (inputLayoutReady) {
#if !defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
            kernel::qemu_display_input_proof::finish();
#endif
            const kernel::display_input::DisplayInputMapperCounters* counters =
                kernel::input::get_mapping_counters();
            if (counters != nullptr) {
                kernel::serial::puts("[INPUT-MAP] summary eventsSeen=");
                serial_put_u32_decimal(counters->eventsSeen);
                kernel::serial::puts(" valid=");
                serial_put_u32_decimal(counters->validEvents);
                kernel::serial::puts(" invalid=");
                serial_put_u32_decimal(counters->invalidEvents);
                kernel::serial::puts(" relative=");
                serial_put_u32_decimal(counters->relativeEvents);
                kernel::serial::puts(" headAbsolute=");
                serial_put_u32_decimal(counters->headAbsoluteEvents);
                kernel::serial::puts(" normalizedAbsolute=");
                serial_put_u32_decimal(counters->normalizedAbsoluteEvents);
                kernel::serial::puts(" unknownHeadFallbacks=");
                serial_put_u32_decimal(counters->unknownHeadFallbacks);
                kernel::serial::puts(" clamped=");
                serial_put_u32_decimal(counters->clampedEvents);
                kernel::serial::putc('\n');
            }
        }
#if defined(GXOS_QEMU_VIRTIO_GPU_MANUAL_VALIDATION_ACTIVE)
        kernel::serial::puts("[KERNEL] QEMU-only virtio-gpu manual presentation pump remains active until QEMU exit\n");
#else
        kernel::serial::puts("[KERNEL] QEMU-only virtio-gpu bounded live presentation pump stopped\n");
#endif
        while (1) {
            kernel::arch::halt();
        }
#else
        // === TEXT MODE FALLBACK ===
        kernel::vga::init();
        kernel::vga::print_colored("guideXOS Kernel\n", kernel::vga::Color::LightCyan, kernel::vga::Color::Black);
        kernel::vga::print("Framebuffer not available - text mode only\n");
        if (is_bootinfo && bootinfo) {
            const kernel::framebuffer::DiagnosticFramebufferInventorySummary& framebufferInventory =
                kernel::framebuffer::diagnostic_framebuffer_inventory_summary();
            log_framebuffer_summary(
                framebufferInventory.RawCount,
                framebufferInventory.UniqueCount,
                framebufferInventory.DuplicateCount,
                framebufferInventory.SuspiciousCount,
                framebufferInventory.ActiveRenderTargetCount,
                framebufferInventory.DisabledCandidateCount);
        }
        log_framebuffer_descriptor(
            is_bootinfo ? "UEFI BootInfo" : "Multiboot",
            0u,
            0u,
            0u,
            0u,
            0u,
            0u,
            0u,
            0u,
            0u,
            "Unknown");

        while (1) { }
#endif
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

        // Main kernel loop â€” poll mouse state and redraw cursor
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



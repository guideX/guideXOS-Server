// Bare-metal Native ELF package discovery and execution.
//
// This is the small external-app bridge used when the desktop is running
// directly in the UEFI kernel.  It consumes the same /Apps package manifest
// and guidexos-c-abi-v1 table as the hosted runtime, but resolves package
// files through the kernel VFS and renders through the kernel compositor.

#ifndef KERNEL_NATIVE_ELF_BAREMETAL_H
#define KERNEL_NATIVE_ELF_BAREMETAL_H

#include <stdint.h>
#include "kernel/native_elf_security_policy.h"

namespace kernel {
namespace native_elf {

// Stable App Model metadata for a package that has passed manifest, target,
// ABI, and VFS executable validation.  The strings point at the discovered
// package table and remain valid until the next discovery pass.
struct PackageInfo {
    bool valid;
    char directory[64];
    char root[128];
    char id[80];
    char displayName[80];
    char icon[64];
    char executable[160];
    char entryPoint[48];
    char abi[64];
    char architecture[32];
    char minimumServerVersion[32];
    uint32_t manifestBytes;
    uint8_t manifestSha256[32];
    security::SourceState sourceState;
    uint64_t executableBytes;
    bool startMenuVisible;
    // Whether the manifest grants "audio.output". Parsed boundedly at
    // discovery; gates the play_pcm host call like the hosted runtime.
    bool hasAudioOutput;
};

#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC)
// Fixed, kernel-granted resource for the S22R36 CPL3 service diagnostic.
// The caller supplies this numeric ID; it cannot supply a path.
static const uint32_t kS22R36PacManManifestResourceId = 1u;

struct S22R36ResourceAuthorization {
    uint32_t resourceId;
    uint32_t expectedBytes;
    uint8_t mountIndex;
    uint8_t blockDeviceIndex;
    uint8_t volumeIndex;
    uint8_t reserved;
    uint64_t sourceGeneration;
};

bool authorize_s22r36_resource(uint32_t resourceId,
                               S22R36ResourceAuthorization* outAuthorization);
bool s22r36_resource_source_current(
    const S22R36ResourceAuthorization& authorization);
#endif

enum AppsLifecycleCheckpoint : uint8_t {
    APPS_CHECKPOINT_INITIAL_MOUNT = 1,
    APPS_CHECKPOINT_PACMAN_REGISTERED,
    APPS_CHECKPOINT_BEFORE_START_MENU_REFRESH,
    APPS_CHECKPOINT_AFTER_START_MENU_REFRESH,
};

// Emit a bounded S22R11 snapshot of storage, /Apps resolution, PacMan files,
// App Model registration, and (when supplied) Start-menu membership.
void log_apps_lifecycle_checkpoint(AppsLifecycleCheckpoint checkpoint,
                                  bool menuStateAvailable = false,
                                  bool menuHasPacMan = false,
                                  uint32_t menuAppCount = 0);

// Scan the mounted /Apps tree for supported NativeElf packages.
void discover();

// Launch a discovered package by display name, id, package directory, or the
// short PacMan compatibility label.  Returns only after the app exits.
bool launch(const char* appName);
#if defined(GXOS_S22R40_MANIFEST_VIEWER)
bool protected_snapshot_digest(const uint8_t* bytes, uint32_t length, uint8_t digest[32]);
#endif

// App Model and taskbar dispatch require an exact canonical ID. Display names
// and package-directory aliases remain available through launch().
bool launch_by_id(const char* appId);

// Whether a supported external NativeElf package was discovered.
bool is_available(const char* appName);

// Resolve a package through the same discovery table used by launch().  A
// non-null result means the package has a real bare-metal target, not merely a
// manifest entry.
const PackageInfo* lookup_package(const char* appName);

// Inspect the current package table without triggering a discovery pass.
const PackageInfo* registered_package(const char* appName);

// Exact-ID lookup for taskbar grouping and pin validation.
const PackageInfo* lookup_package_by_id(const char* appId);
const PackageInfo* registered_package_by_id(const char* appId);

// Enumerate the same validated package table used by lookup_package().
uint32_t package_count();
const PackageInfo* package_at(uint32_t index);

// Kernel main-loop audio pump (MC6, always available, safe when idle).
void app_audio_pump();

// Kernel slide base for App Model audio DMA translation
// (base + (virt - 0x100000), same convention as nic/virtio/mmio).
void audio_set_kernel_physical_base(uint64_t physicalBase);

#if defined(GXOS_AUDIO_BOOT_SELFTEST)
// Opt-in bare-metal audio proof (MC6): runs the app-audio backend
// self-test against real hardware at boot and reports PASS/FAIL over
// serial. Defined in kernel/core/native_elf_baremetal.cpp; enabled via
// EXTRA_CFLAGS=-DGXOS_AUDIO_BOOT_SELFTEST (QEMU proof builds only).
void app_audio_boot_selftest();
// Opt-in app-level proof (MC6, same flag): launches the real AudioBeep
// sample and its permission-denied twin through the production path.
void app_audio_app_proof();
#endif

} // namespace native_elf
} // namespace kernel

#endif // KERNEL_NATIVE_ELF_BAREMETAL_H

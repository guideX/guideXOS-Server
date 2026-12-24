#include <stddef.h>

#if defined(HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE)
#define C188R11_STARTUP_INITIALIZE_BEGIN 0xC188B001u
#define C188R11_STARTUP_INITIALIZE_READY 0xC188B002u
#define C188R11_STARTUP_READY_REENTRY 0xC188B003u
#define C188R11_STARTUP_BOOTSTRAP_BEGIN 0xC188B004u
#define C188R11_STARTUP_BOOTSTRAP_READY 0xC188B005u
#endif

// This is the application-owned NativeAOT bootstrap seam.  The production
// guideXOS launcher passes the neutral startup tables through this stable
// application-owned seam.  The wrapper installs them into the runtime before
// performing the normal RhInitialize step and entering authentic managed code.
typedef struct C102NativeAotStartupContext {
    void* legacyPalHooks;
    void* palHookTable;
    void* gcPlatformTable;
    void* managedContext;
    int (*installTls)(void);
    void (*startupMarker)(unsigned int stage);
} C102NativeAotStartupContext;

extern int guidexos_nativeaot_pal_install_hooks(const void* hooks);
extern void guidexos_nativeaot_pal_set_startup_marker(void (*marker)(unsigned int stage));
extern int guidexos_nativeaot_pal_install_hook_table(const void* table);
extern int guidexos_nativeaot_gc_install_startup_platform_hooks(const void* table);
extern int guidexos_nativeaot_prepare_managed_entry(void);
// RhInitialize is a C++ bool-returning NativeAOT ABI.  Keep the C wrapper's
// declaration one byte wide so a failed startup cannot be widened from stale
// upper return-register bits into an apparent success.
extern unsigned char RhInitialize(int isDll);
extern int ManagedMain(void* context);
#if defined(HOSTLOGPROOF_TASK_ARENA_BINDING)
// RECOVERY3-R3B2: appended to the startup context for images whose arena is
// supplied by a native task owner. Binding happens before any runtime state.
#include "dotnet_task_arena_contract.h"
typedef struct R3B2NativeAotStartupContext {
    C102NativeAotStartupContext base;
    uint64_t taskArenaMagic;
    const guidexos_nativeaot_task_arena_binding* taskArena;
} R3B2NativeAotStartupContext;
extern int guidexos_nativeaot_bind_task_arena(
    const guidexos_nativeaot_task_arena_binding* binding);
#endif

enum {
    kStartupUninitialized = 0,
    kStartupInitializing = 1,
    kStartupReady = 2,
    kStartupFailed = 3,
};

// NativeAOT has no supported in-process shutdown boundary. The application
// image keeps runtime/module registration resident and later launches only
// re-enter ManagedMain. A partial startup is terminal for this image; retrying
// hooks or RhInitialize would create a mixed runtime state.
static unsigned int g_startupState = kStartupUninitialized;

__declspec(dllexport) int __cdecl
GuideXosNativeAotApplicationEntry(void* rawContext)
{
    C102NativeAotStartupContext* context =
        (C102NativeAotStartupContext*)rawContext;
    if (context == NULL || context->legacyPalHooks == NULL ||
        context->palHookTable == NULL || context->gcPlatformTable == NULL ||
        context->managedContext == NULL) {
        return -101;
    }

#if defined(HOSTLOGPROOF_TASK_ARENA_BINDING)
    if (((R3B2NativeAotStartupContext*)rawContext)->taskArenaMagic !=
        GUIDEXOS_TASK_ARENA_STARTUP_MAGIC) {
        return -106;
    }
    // The runtime cannot be re-pointed at, or restarted on, another arena.
    if (g_startupState != kStartupUninitialized) {
        return -108;
    }
#endif
    if (g_startupState == kStartupReady) {
#if defined(HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE)
        if (context->startupMarker != NULL)
            context->startupMarker(C188R11_STARTUP_READY_REENTRY);
#endif
        if (context->installTls == NULL || context->installTls() != 0) {
            return -103;
        }
        return ManagedMain(context->managedContext);
    }
    if (g_startupState != kStartupUninitialized) {
        return -104;
    }
    g_startupState = kStartupInitializing;
#if defined(HOSTLOGPROOF_TASK_ARENA_BINDING)
    if (guidexos_nativeaot_bind_task_arena(
            ((R3B2NativeAotStartupContext*)rawContext)->taskArena) != 0) {
        g_startupState = kStartupFailed;
        return -107;
    }
#endif
#if defined(HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE)
    if (context->startupMarker != NULL)
        context->startupMarker(C188R11_STARTUP_INITIALIZE_BEGIN);
#endif
    guidexos_nativeaot_pal_set_startup_marker(context->startupMarker);
    if (context->startupMarker != NULL) context->startupMarker(1u);
    if (guidexos_nativeaot_pal_install_hooks(context->legacyPalHooks) != 0) {
        g_startupState = kStartupFailed;
        return -102;
    }
    if (context->startupMarker != NULL) context->startupMarker(2u);
    if (guidexos_nativeaot_pal_install_hook_table(context->palHookTable) != 0) {
        g_startupState = kStartupFailed;
        return -102;
    }
    if (context->startupMarker != NULL) context->startupMarker(3u);
    if (guidexos_nativeaot_gc_install_startup_platform_hooks(
            context->gcPlatformTable) != 0) {
        g_startupState = kStartupFailed;
        return -102;
    }
    if (context->startupMarker != NULL) context->startupMarker(4u);
    if (context->startupMarker != NULL) context->startupMarker(5u);
    if (!RhInitialize(0)) {
        g_startupState = kStartupFailed;
        return -100;
    }
    if (context->startupMarker != NULL) context->startupMarker(6u);
    if (context->installTls == NULL || context->installTls() != 0) {
        g_startupState = kStartupFailed;
        return -103;
    }
    if (context->startupMarker != NULL) context->startupMarker(7u);
#if defined(HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE)
    if (context->startupMarker != NULL)
        context->startupMarker(C188R11_STARTUP_BOOTSTRAP_BEGIN);
#else
    if (context->startupMarker != NULL) context->startupMarker(8u);
#endif
    if (guidexos_nativeaot_prepare_managed_entry() != 0) {
        g_startupState = kStartupFailed;
        return -105;
    }
#if defined(HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE)
    if (context->startupMarker != NULL)
        context->startupMarker(C188R11_STARTUP_BOOTSTRAP_READY);
#else
    if (context->startupMarker != NULL) context->startupMarker(9u);
#endif
    g_startupState = kStartupReady;
#if defined(HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE)
    if (context->startupMarker != NULL)
        context->startupMarker(C188R11_STARTUP_INITIALIZE_READY);
#endif
    int managedResult = ManagedMain(context->managedContext);
    return managedResult;
}

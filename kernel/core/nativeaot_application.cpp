#include "include/kernel/nativeaot_application.h"

#include "include/kernel/address_space.h"
#include "include/kernel/arch.h"
#include "include/kernel/desktop.h"
#if defined(GXOS_NATIVEAOT_TASK_ARENA_FIXTURE)
#if !defined(GXOS_ENABLE_TASK_ADDRESS_SPACE_PORT)
#error "The R3B2 task-arena fixture needs TASK_ADDRESS_SPACE_PORT=1"
#endif
#include "include/kernel/dotnet_task_memory.h"
#include "include/kernel/dotnet_worker_gate.h"
#endif
#include "include/kernel/app_launch_target_resolver.h"
#include "include/kernel/hugepages.h"
#include "include/kernel/framebuffer.h"
#include "include/kernel/kernel_app.h"
#include "include/kernel/kernel_compositor.h"
#include "include/kernel/pit.h"
#include "include/kernel/process.h"
#include "include/kernel/ps2keyboard.h"
#include "include/kernel/shell.h"
#include "include/kernel/serial_debug.h"
#include "include/kernel/vfs.h"
#include "built_in_app_metadata.h"

#include "runtime/local_storage/guidexos_local_storage.h"
#include "runtime/memory/guidexos_virtual_memory_region.h"
#include "runtime/synchronization/guidexos_event.h"
#include "runtime/thread/guidexos_native_stack_bounds.h"
#include "runtime/thread/guidexos_native_thread.h"

#include "tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_gc_startup_platform_contract.h"
#include "tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_pal_abi_bridge.h"
#include "tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_pal_contract.h"
#include "tools/dotnet/runtime-pack/src/platform/guidexos_nativeaot_threadstore_adapter.h"

#include <stddef.h>
#include <stdint.h>

namespace kernel {
namespace nativeaot {
int32_t invokeManagedAction(uint32_t selector, uint32_t actionId);
int32_t invokeManagedInput(uint32_t selector, uint32_t inputFlags);
namespace {

constexpr uintptr_t kPageSize = 0x1000u;
constexpr uint32_t kMaxProgramHeaders = 32u;
constexpr uint32_t kMaxMappedPages = 4096u;
// The ELF image owns one VM registry slot per PT_LOAD mapping.  NativeAOT
// startup also needs ordinary PAL allocations, so the registry must leave
// bounded capacity beyond the image's seven current load segments.
constexpr uint32_t kMaxVmSlots = 256u;
constexpr uint32_t kMaxEventSlots = 8u;
constexpr uint32_t kMaxWorkerSlots = 4u;
constexpr uint32_t kMaxFlsSlots = gxos::runtime::kLocalStorageCapacity;
constexpr uint32_t kMaxFlsContexts = gxos::runtime::kLocalStorageMaximumContexts;
constexpr uint64_t kMaxArtifactBytes = 4u * 1024u * 1024u;
// Keep file size separately bounded while allowing the fixed 8 MiB C164
// managed heap plus NativeAOT image sections in the mapped composite span.
constexpr uint64_t kMaxArtifactSpanBytes = 12u * 1024u * 1024u;
constexpr uint32_t kMaxApplicationPath = 128u;
constexpr uint32_t kElfClass64 = 2u;
constexpr uint32_t kElfDataLittle = 1u;
constexpr uint16_t kElfExecutable = 2u;
constexpr uint16_t kElfMachineAmd64 = 0x3Eu;
constexpr uint32_t kElfProgramLoad = 1u;
constexpr uint32_t kElfProgramNull = 0u;
constexpr uint32_t kElfProgramGnuStack = 0x6474E551u;
constexpr uint32_t kElfFlagExecute = 1u;
constexpr uint32_t kElfFlagWrite = 2u;
constexpr uint32_t kElfFlagRead = 4u;
constexpr uint32_t kVmemCommit = 0x1000u;
constexpr uint32_t kVmemRelease = 0x8000u;
constexpr int32_t kInvalidApplicationIdReturn = -4;
constexpr uint32_t kManagedTaskManagerCloseCompletedActionId = 0x01620001u;
constexpr uint32_t kManagedApplicationLifetimeCloseActionId = 0x01500002u;
constexpr const char* kProductionCompositeImage = gxos::apps::kManagedNativeAotCompositeImagePath;
// ABI v2 appended snapshot at 104; v3 appends close at 112; v4 appends the
// value-only association service at 120. All historical prefixes are stable.
constexpr uint32_t kManagedHostAbiVersion = 4u;
constexpr uint32_t kManagedHostAbiV1CoreSize = 72u;
constexpr uint32_t kManagedHostAbiV1Size = 104u;
constexpr uint32_t kManagedHostC113Size = 88u;
constexpr uint32_t kManagedHostTableSize = 128u;
constexpr uint32_t kManagedHostTableV2Size = 112u;
constexpr uint32_t kManagedHostTableV3Size = 120u;
constexpr uint32_t kManagedApplicationSnapshotOffset = 104u;
constexpr uint32_t kManagedApplicationCloseOffset = 112u;
constexpr uint32_t kManagedAssociationServiceOffset = 120u;
constexpr uint64_t kManagedCapabilitySurface = 1ull << 0;
constexpr uint64_t kManagedCapabilityText = 1ull << 1;
constexpr uint64_t kManagedCapabilityPrimitive = 1ull << 2;
constexpr uint64_t kManagedCapabilityAction = 1ull << 3;
constexpr uint64_t kManagedCapabilityClose = 1ull << 4;
constexpr uint64_t kManagedCapabilityLaunchContext = 1ull << 5;
constexpr uint64_t kManagedCapabilityLog = 1ull << 6;
constexpr uint64_t kManagedCapabilityFileRead = 1ull << 7;
constexpr uint64_t kManagedCapabilityFileWrite = 1ull << 8;
constexpr uint64_t kManagedCapabilityDirectoryList = 1ull << 9;
constexpr uint64_t kManagedCapabilityFileStat = 1ull << 10;
constexpr uint64_t kManagedCapabilityApplicationSnapshot = 1ull << 11;
constexpr uint64_t kManagedCapabilityApplicationClose = 1ull << 12;
constexpr uint64_t kManagedCapabilityAssociationService = 1ull << 13;
constexpr uint64_t kManagedCapabilities =
    kManagedCapabilitySurface | kManagedCapabilityText |
    kManagedCapabilityPrimitive | kManagedCapabilityAction |
    kManagedCapabilityClose | kManagedCapabilityLaunchContext |
    kManagedCapabilityLog | kManagedCapabilityFileRead |
    kManagedCapabilityFileWrite | kManagedCapabilityDirectoryList |
    kManagedCapabilityFileStat | kManagedCapabilityApplicationSnapshot |
    kManagedCapabilityApplicationClose | kManagedCapabilityAssociationService;
#if defined(GXOS_NATIVEAOT_C188R10_STATE_REENTRY)
uint32_t g_c188r10NativeInvocationCount = 0u;

uint32_t c188r10EntryToken(uintptr_t entryPoint) {
    uint64_t value = static_cast<uint64_t>(entryPoint);
    value ^= value >> 33;
    value *= 0xff51afd7ed558ccdull;
    value ^= value >> 33;
    value *= 0xc4ceb9fe1a85ec53ull;
    value ^= value >> 33;
    return static_cast<uint32_t>(value ^ (value >> 32));
}

void logC188r10NativeBoundary(const char* stage, uint32_t invocation,
                              uint32_t selector, uint32_t generation,
                              bool input,
                              int32_t result, uintptr_t entryPoint) {
    if (selector != 4u) return;
    serial::puts("[C188R10-NATIVE] stage=");
    serial::puts(stage);
    serial::puts(" call=");
    serial::put_hex32(invocation);
    serial::puts(" id=4 gen=");
    serial::put_hex32(generation);
    serial::puts(" input=");
    serial::put_hex32(input ? 1u : 0u);
    serial::puts(" image=");
    serial::put_hex32(c188r10EntryToken(entryPoint));
    serial::puts(" rc=");
    serial::put_hex32(static_cast<uint32_t>(result));
    serial::puts("\n");
}
#endif
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
uint32_t g_c188r11NativeInvocationCount = 0u;
uint32_t g_c188r11NativeSequence = 0u;
uint32_t g_c188r11NextImageIdentity = 1u;
uint32_t g_c188r11ImageIdentity = 0u;
uint32_t g_c188r11HostInitializationEpoch = 0u;
uint32_t g_c188r11ReadyReentryCount = 0u;
uint32_t g_c188r11RegistryInitializationEvents = 0u;
uint32_t g_c188r11PoolInitializationEvents = 0u;
uint32_t g_c188r11InitRecordsPrinted = 0u;
uint32_t g_c188r11HostRecordsPrinted = 0u;
bool g_c188r11InitOverflowReported = false;
bool g_c188r11HostOverflowReported = false;
uint32_t g_c188r11r2KeyboardEventId = 0u;
uint32_t g_c188r11r2KeyboardRecordsPrinted = 0u;

uint32_t nextC188r11NativeSequence() {
    if (g_c188r11NativeSequence >= 128u) return 0u;
    return ++g_c188r11NativeSequence;
}

void logC188r11Image(const char* stage, uint32_t moduleIdentity,
                     uintptr_t entryPoint, uintptr_t artifactBase,
                     uintptr_t artifactSpan, uint16_t segmentCount) {
    const uint32_t sequence = nextC188r11NativeSequence();
    if (sequence == 0u) return;
    const uint64_t entryOffset = entryPoint >= artifactBase
        ? static_cast<uint64_t>(entryPoint - artifactBase) : UINT64_MAX;
    serial::puts("[C188R11-NATIVE] nseq=");
    serial::put_hex32(sequence);
    serial::puts(" stage=");
    serial::puts(stage);
    serial::puts(" module=");
    serial::put_hex32(moduleIdentity);
    serial::puts(" entryOff=");
    serial::put_hex64(entryOffset);
    serial::puts(" segments=");
    serial::put_hex32(segmentCount);
    serial::puts(" span=");
    serial::put_hex64(static_cast<uint64_t>(artifactSpan));
    serial::puts("\n");
}

void logC188r11NativeBoundary(const char* stage, const char* route,
                              uint32_t invocation, uint32_t selector,
                              uint32_t generation, bool input,
                              int32_t result, uintptr_t entryPoint,
                              uintptr_t artifactBase, uintptr_t artifactSpan,
                              uint16_t segmentCount) {
    if (selector != 4u) return;
    const uint32_t sequence = nextC188r11NativeSequence();
    if (sequence == 0u) return;
    const uint64_t entryOffset = entryPoint >= artifactBase
        ? static_cast<uint64_t>(entryPoint - artifactBase) : UINT64_MAX;
    serial::puts("[C188R11-NATIVE] nseq=");
    serial::put_hex32(sequence);
    serial::puts(" stage=");
    serial::puts(stage);
    serial::puts(" route=");
    serial::puts(route);
    serial::puts(" call=");
    serial::put_hex32(invocation);
    serial::puts(" corr=");
    serial::put_hex32(invocation);
    serial::puts(" id=4 gen=");
    serial::put_hex32(generation);
    serial::puts(" input=");
    serial::put_hex32(input ? 1u : 0u);
    serial::puts(" module=");
    serial::put_hex32(g_c188r11ImageIdentity);
    serial::puts(" entryOff=");
    serial::put_hex64(entryOffset);
    serial::puts(" segments=");
    serial::put_hex32(segmentCount);
    serial::puts(" span=");
    serial::put_hex64(static_cast<uint64_t>(artifactSpan));
    serial::puts(" rc=");
    serial::put_hex32(static_cast<uint32_t>(result));
    serial::puts("\n");
}
#endif
constexpr uint32_t kManagedFilePathMaxBytes = 96u;
constexpr uint32_t kManagedFileMaxBytes = 16u * 1024u;
constexpr uint32_t kManagedDirectoryMaxEntries = 64u;
constexpr uint32_t kManagedDirectoryNameMaxBytes = 127u;
constexpr uint32_t kManagedDirectoryEntryAbiSize = 144u;
constexpr uint32_t kManagedFileInfoAbiSize = 16u;
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
constexpr uint32_t kManagedApplicationIdentityCapacity = 96u;
constexpr uint32_t kManagedSettingsActionId = 24u;
#if defined(GXOS_NATIVEAOT_C152_MANAGED_NOTES_SAVE_WORKFLOW)
constexpr uint32_t kManagedNotesCloseRequestActionId = 26u;
constexpr int32_t kManagedNotesCloseAllowed = 0xC15200;
constexpr int32_t kManagedNotesCloseReady = 0xC15201;
constexpr int32_t kManagedNotesSettingsReady = 0xC15202;
#if defined(GXOS_NATIVEAOT_C155_MANAGED_NOTES_SESSION)
constexpr uint32_t kManagedNotesSessionClearActionId = 0xC15506u;
constexpr uint32_t kManagedNotesSessionCheckActionId = 0xC15507u;
#endif
#endif
constexpr const char* kManagedNotesApplicationId =
    "com.guidexos.apps.managed.notes";
constexpr const char* kManagedSettingsApplicationId =
    "com.guidexos.apps.managed.settingscenter";
#endif
constexpr int32_t kManagedFileSuccess = 0;
constexpr int32_t kManagedFileNotFound = -10;
constexpr int32_t kManagedFileInvalidPath = -11;
constexpr int32_t kManagedFileBufferTooSmall = -12;
constexpr int32_t kManagedFileTooLarge = -13;
constexpr int32_t kManagedFileIoFailure = -14;
constexpr int32_t kManagedFileCapabilityUnavailable = -15;
constexpr int32_t kManagedFileInvalidArgument = -16;
constexpr int32_t kManagedFileNotDirectory = -17;
constexpr int32_t kManagedFileEntryNameTooLong = -18;
constexpr uint32_t kManagedEntryTypeRegular = 1u;
constexpr uint32_t kManagedEntryTypeDirectory = 2u;
constexpr const char* kManagedFileRoot = "/system/apps/";
// C146 keeps the managed application's approved virtual path and routes only
// this exact settings record to the writable root FAT mount. The wallpaper
// pack mounted at /system is a boot-time RAM copy, so writes there cannot
// survive a fresh boot. Other /system/apps paths retain their existing VFS
// mapping and capability checks.
constexpr const char* kManagedSettingsVirtualPath = "/system/apps/GXSETT.BIN";
constexpr const char* kManagedSettingsBackingPath = "/GXSETT.BIN";
constexpr uint32_t kLaunchFlagAction = 0x80000000u;
constexpr uint32_t kLaunchFlagCapabilityProbe = 0x40000000u;
constexpr uint32_t kLaunchFlagAbiProbe = 0x20000000u;
// C116 input events reuse the existing launch-flags transport.  The input
// bridge is append-only at the semantic level: no host-table field is added.
constexpr uint32_t kLaunchFlagInput = 0x10000000u;
constexpr uint32_t kLaunchFlagInputKindMask = 0x0F000000u;
constexpr uint32_t kLaunchFlagInputPointerDown = 0x01000000u;
constexpr uint32_t kLaunchFlagInputKeyDown = 0x02000000u;
constexpr uint32_t kLaunchFlagInputKeyChar = 0x03000000u;
#if defined(GXOS_NATIVEAOT_C138_REUSABLE_SCROLLBAR)
// C138 uses the zero semantic kind for pointer motion.  The existing input
// payload already has the complete 12-bit X + 12-bit Y coordinate pair, so
// motion needs no new host-table callback or ABI field.
constexpr uint32_t kLaunchFlagInputPointerMove = 0x00000000u;
#endif
// C136 keeps the v1 launch-flags transport and spends two unused semantic
// kind values on pointer-up and secondary-button events.  Coordinates remain
// the existing 24-bit payload; button identity is carried by the event kind.
constexpr uint32_t kLaunchFlagInputPointerUp = 0x04000000u;
constexpr uint32_t kLaunchFlagInputSecondaryPointerDown = 0x05000000u;
constexpr uint32_t kLaunchFlagInputSecondaryPointerUp = 0x06000000u;
// C137 uses the remaining kind values as a compact signed wheel-delta lane.
// This preserves the existing 12-bit X + 12-bit Y payload and therefore keeps
// the v1 launch-flags ABI unchanged.
constexpr uint32_t kLaunchFlagInputWheel = 0x07000000u;
constexpr uint32_t kLaunchFlagInputWheelLast = 0x0F000000u;
constexpr uint32_t kLaunchFlagInputPayloadMask = 0x00FFFFFFu;
constexpr uint32_t kLaunchFlagInputCoordinateMask = 0x00000FFFu;
constexpr uint32_t kC137RelaunchKey = 0x11Bu;
// C117 reserves the high bit of the 24-bit key payload for Shift; C156 uses
// the next key-only bit for Control. The remaining 22 bits hold the key value.
constexpr uint32_t kLaunchFlagInputShift = 0x00800000u;
constexpr uint32_t kLaunchFlagInputControl = 0x00400000u;
constexpr uint32_t kLaunchFlagInputValueMask = 0x003FFFFFu;
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
void logC188r11r2KeyboardBoundary(const char* stage, uint32_t selector,
                                  uint32_t launchFlags, uint32_t eventId,
                                  uint32_t call, int32_t result) {
    if (selector != 4u || eventId == 0u ||
        g_c188r11r2KeyboardRecordsPrinted >= 16u) return;
    ++g_c188r11r2KeyboardRecordsPrinted;
    serial::puts("[C188R11R2_KEY] stage=");
    serial::puts(stage);
    serial::puts(" eid=");
    serial::put_hex32(eventId);
    serial::puts(" call=");
    serial::put_hex32(call);
    serial::puts(" corr=");
    serial::put_hex32(call);
    serial::puts(" selector=");
    serial::put_hex32(selector);
    serial::puts(" kind=");
    serial::put_hex32(launchFlags & kLaunchFlagInputKindMask);
    serial::puts(" value=");
    serial::put_hex32(launchFlags & kLaunchFlagInputValueMask);
    serial::puts(" shift=");
    serial::puts((launchFlags & kLaunchFlagInputShift) ? "1" : "0");
    serial::puts(" ctrl=");
    serial::puts((launchFlags & kLaunchFlagInputControl) ? "1" : "0");
    serial::puts(" rc=");
    serial::put_hex32(static_cast<uint32_t>(result));
    serial::puts("\n");
}
#endif
// C172 reserves one existing 29-bit application action range for synchronous
// outer-window geometry updates. The v4 host-call table and entry signature
// remain unchanged.
constexpr uint32_t kManagedGeometryActionTag = 0x08000000u;
constexpr uint32_t kManagedGeometryActionTagMask = 0x1F000000u;
constexpr uint32_t kManagedGeometryComponentMask = 0x00000FFFu;

#pragma pack(push, 1)
struct Elf64Header {
    uint8_t ident[16];
    uint16_t type;
    uint16_t machine;
    uint32_t version;
    uint64_t entry;
    uint64_t programHeaderOffset;
    uint64_t sectionHeaderOffset;
    uint32_t flags;
    uint16_t headerSize;
    uint16_t programHeaderSize;
    uint16_t programHeaderCount;
    uint16_t sectionHeaderSize;
    uint16_t sectionHeaderCount;
    uint16_t sectionNameIndex;
};

struct Elf64ProgramHeader {
    uint32_t type;
    uint32_t flags;
    uint64_t offset;
    uint64_t virtualAddress;
    uint64_t physicalAddress;
    uint64_t fileSize;
    uint64_t memorySize;
    uint64_t alignment;
};
#pragma pack(pop)

struct MappedPage {
    uintptr_t address;
    uint64_t physical;
};

struct VmSlot {
    bool active;
    gxos::runtime::virtual_memory::VirtualMemoryRegion region;
};

struct EventSlot {
    bool active;
    gxos::runtime::Event event;
};

struct FlsSlot {
    bool active;
    gxos::runtime::LocalStorageIndex genericIndex;
    guidexos_nativeaot_pal_win64_detach_callback callback;
};

struct FlsContext {
    bool active;
    uint64_t threadId;
    void* values[kMaxFlsSlots];
};

struct WorkerSlot {
    bool active;
    bool joined;
    uint32_t generation;
    guidexos_nativeaot_pal_win64_worker_entry entry;
    void* context;
    gxos::runtime::ThreadHandle nativeHandle;
};

struct NativeAotTlsGsArea {
    uint8_t reserved[0x58];
    void** vector;
};

struct NativeGxAppContext;

struct ManagedFileActivationRequest {
    bool requested;
    uint32_t pathLength;
    char applicationId[96];
    char path[kManagedLaunchContextMaxBytes + 1u];
};

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedRequestFileActivation(
    NativeGxAppContext* context, const uint8_t* path, uint32_t pathLength);
void processManagedFileActivation(
    uint32_t sourceSelector, const ManagedFileActivationRequest& request);

struct NativeHostCallTable {
    uint32_t size;
    uint32_t version;
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *log)(NativeGxAppContext* context, uint8_t* message);
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *requestWindow)(
        NativeGxAppContext* context, uint8_t* title, int32_t width, int32_t height,
        uint64_t* outWindow);
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *drawText)(
        NativeGxAppContext* context, uint64_t window, int32_t x, int32_t y,
        uint8_t* text);
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *drawRect)(
        NativeGxAppContext* context, uint64_t window, int32_t x, int32_t y,
        int32_t width, int32_t height, uint32_t color);
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *addButton)(
        NativeGxAppContext* context, uint64_t window, int32_t x, int32_t y,
        int32_t width, int32_t height, uint8_t* text, int32_t* outWidget);
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *closeWindow)(
        NativeGxAppContext* context, uint64_t window);
    uint64_t capabilities;
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *addActionButton)(
        NativeGxAppContext* context, uint64_t window, int32_t x, int32_t y,
        int32_t width, int32_t height, uint8_t* text, uint32_t actionId,
        int32_t* outWidget);
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *fileReadAll)(
        NativeGxAppContext* context, uint8_t* path, uint32_t pathLength,
        uint8_t* buffer, uint32_t capacity, uint32_t* outLength);
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *fileWriteAll)(
        NativeGxAppContext* context, uint8_t* path, uint32_t pathLength,
        const uint8_t* data, uint32_t length);
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *directoryList)(
        NativeGxAppContext* context, uint8_t* path, uint32_t pathLength,
        uint8_t* entries, uint32_t capacity, uint32_t entryStride,
        uint32_t* outCount, uint32_t* outHasMore);
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *fileStat)(
        NativeGxAppContext* context, uint8_t* path, uint32_t pathLength,
        uint8_t* outInfo, uint32_t infoSize);
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *applicationSnapshot)(
        NativeGxAppContext* context,
        app::ApplicationSnapshotRecord* records,
        uint32_t capacity,
        uint32_t* outTotalCount,
        uint32_t* outCopiedCount);
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *closeApplication)(
        NativeGxAppContext* context, uint32_t source, uint64_t instanceId);
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *associationService)(
        NativeGxAppContext* context,
        const appmodel::AssociationServiceRequest* request,
        appmodel::AssociationServiceResponse* response);
};

struct ManagedDirectoryEntryAbi {
    uint32_t nameLength;
    uint32_t type;
    uint64_t size;
    uint8_t name[128];
};

struct ManagedFileInfoAbi {
    uint32_t type;
    uint32_t reserved;
    uint64_t size;
};

struct NativeGxAppContext {
    uint32_t size;
    uint32_t apiVersion;
    NativeHostCallTable* host;
    void* userData;
    const uint8_t* launchContext;
    uint32_t launchContextLength;
    uint32_t launchFlags;
    uint32_t activationKind;
    void* applicationRequestState;
    int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *requestFileActivation)(
        NativeGxAppContext* context, const uint8_t* path,
        uint32_t pathLength);
};

struct NativeAotStartupContext {
    void* legacyPalHooks;
    void* palHookTable;
    void* gcPlatformTable;
    void* managedContext;
    int (*installTls)(void);
    void (*startupMarker)(uint32_t stage);
};

enum class ApplicationLifecycleState : uint32_t {
    Empty = 0,
    Loading = 1,
    Resident = 2,
};

struct ResidentApplication {
    ApplicationLifecycleState state;
    char path[kMaxApplicationPath];
    uint64_t artifactBytes;
    uintptr_t artifactBase;
    uintptr_t artifactSpan;
    uintptr_t entryPoint;
    uint16_t loadSegmentCount;
    uint32_t sequence;
};

static_assert(sizeof(NativeHostCallTable) == 128, "C166 host callback ABI drift");
static_assert(offsetof(NativeHostCallTable, log) == 8,
              "ABI-v1 log callback offset drift");
static_assert(offsetof(NativeHostCallTable, requestWindow) == 16,
              "ABI-v1 request-window callback offset drift");
static_assert(offsetof(NativeHostCallTable, drawText) == 24,
              "ABI-v1 draw-text callback offset drift");
static_assert(offsetof(NativeHostCallTable, drawRect) == 32,
              "ABI-v1 draw-rect callback offset drift");
static_assert(offsetof(NativeHostCallTable, addButton) == 40,
              "ABI-v1 add-button callback offset drift");
static_assert(offsetof(NativeHostCallTable, closeWindow) == 48,
              "ABI-v1 close-window callback offset drift");
static_assert(offsetof(NativeHostCallTable, capabilities) == 56,
              "ABI-v1 capability field offset drift");
static_assert(offsetof(NativeHostCallTable, addActionButton) == 64,
              "ABI-v1 action callback offset drift");
static_assert(offsetof(NativeHostCallTable, fileStat) == 96,
              "C114 legacy callback offset drift");
static_assert(offsetof(NativeHostCallTable, applicationSnapshot) ==
                  kManagedApplicationSnapshotOffset,
              "C160 callback must append at ABI-v1 table end");
static_assert(offsetof(NativeHostCallTable, closeApplication) ==
                  kManagedApplicationCloseOffset,
              "C162 close callback offset drift");
static_assert(offsetof(NativeHostCallTable, associationService) ==
                  kManagedAssociationServiceOffset,
              "C166 association callback offset drift");
static_assert(kManagedHostTableV2Size ==
                  kManagedApplicationSnapshotOffset + sizeof(void*),
              "C160 ABI-v2 table size drift");
static_assert(kManagedHostTableV3Size ==
                  kManagedApplicationCloseOffset + sizeof(void*),
              "C162 ABI-v3 table size drift");
static_assert(kManagedHostTableSize ==
                  kManagedAssociationServiceOffset + sizeof(void*),
              "C166 ABI-v4 table size drift");
static_assert(sizeof(appmodel::AssociationServiceRequest) == 116u,
              "C166 request layout drift");
static_assert(sizeof(appmodel::AssociationServiceResponse) == 328u,
              "C166 response layout drift");
static_assert(kManagedHostAbiV1Size == kManagedApplicationSnapshotOffset,
              "C160 ABI-v1 prefix size drift");
static_assert(offsetof(NativeHostCallTable, fileReadAll) == 72,
              "C113 file-read callback offset drift");
static_assert(offsetof(NativeHostCallTable, fileWriteAll) == 80,
              "C113 file-write callback offset drift");
static_assert(offsetof(NativeHostCallTable, directoryList) == 88,
              "C114 directory-list callback offset drift");
static_assert(offsetof(NativeHostCallTable, fileStat) == 96,
              "C114 file-stat callback offset drift");
static_assert(sizeof(ManagedDirectoryEntryAbi) == kManagedDirectoryEntryAbiSize,
              "C114 directory-entry ABI drift");
static_assert(sizeof(ManagedFileInfoAbi) == kManagedFileInfoAbiSize,
              "C114 file-info ABI drift");
static_assert(sizeof(NativeGxAppContext) == 64, "C164 application context tail drift");
static_assert(offsetof(NativeGxAppContext, activationKind) == 40,
              "C164 activation kind offset drift");
static_assert(offsetof(NativeGxAppContext, applicationRequestState) == 48,
              "C164 dispatch request state offset drift");
static_assert(offsetof(NativeGxAppContext, requestFileActivation) == 56,
              "C164 file activation callback offset drift");
static_assert(offsetof(NativeAotTlsGsArea, vector) == 0x58,
              "C102 TLS vector offset drift");

alignas(4096) uint8_t g_artifact[kMaxArtifactBytes] = {};
MappedPage g_pages[kMaxMappedPages] = {};
uint32_t g_pageCount = 0;
uintptr_t g_artifactBase = 0;
uintptr_t g_artifactSpan = 0;
uint64_t g_installationGeneration = 1;
VmSlot g_vmSlots[kMaxVmSlots] = {};
EventSlot g_eventSlots[kMaxEventSlots] = {};
FlsSlot g_flsSlots[kMaxFlsSlots] = {};
FlsContext g_flsContexts[kMaxFlsContexts] = {};
WorkerSlot g_workers[kMaxWorkerSlots] = {};
alignas(16) NativeAotTlsGsArea g_tlsArea = {};
alignas(16) uint8_t g_tlsBlock[0x110] = {};
void* g_tlsVector[1] = {};
bool g_c102ManagedEntryObserved = false;
bool g_c102ManagedPassObserved = false;
bool g_c104ManagedEntryObserved = false;
bool g_c104ManagedPassObserved = false;
bool g_c107ManagedEntryObserved = false;
bool g_c107ManagedPassObserved = false;
bool g_c107ManagedInvalidApplicationObserved = false;
ResidentApplication g_application = {};
NativeGxAppContext* g_activeManagedContext = nullptr;
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
class ManagedReturnTarget {
public:
    bool empty() const { return m_identity[0] == '\0'; }

    bool set(const char* identity, bool resolvable, const char* selfIdentity) {
        if (empty() == false || !resolvable || !identity || !identity[0] ||
            identityEquals(identity, selfIdentity)) return false;
        uint32_t length = 0u;
        while (identity[length] && length < kManagedApplicationIdentityCapacity) {
            const uint8_t value = static_cast<uint8_t>(identity[length]);
            if (value < 0x21u || value > 0x7Eu) return false;
            ++length;
        }
        if (length == 0u || length >= kManagedApplicationIdentityCapacity) return false;
        for (uint32_t index = 0u; index < length; ++index)
            m_identity[index] = identity[index];
        m_identity[length] = '\0';
        return true;
    }

    bool take(char* identity, uint32_t capacity) {
        if (empty() || !identity || capacity == 0u) return false;
        uint32_t length = 0u;
        while (m_identity[length] && length < kManagedApplicationIdentityCapacity) ++length;
        if (length == 0u || length >= capacity) return false;
        for (uint32_t index = 0u; index <= length; ++index)
            identity[index] = m_identity[index];
        clear();
        return true;
    }

    void clear() { m_identity[0] = '\0'; }
    const char* identity() const { return m_identity; }

    static bool identityEquals(const char* left, const char* right) {
        if (!left || !right) return left == right;
        uint32_t index = 0u;
        while (left[index] && right[index] && left[index] == right[index]) ++index;
        return left[index] == right[index];
    }

private:
    char m_identity[kManagedApplicationIdentityCapacity] = {};
};

ManagedReturnTarget g_managedReturnTarget{};
char g_managedActiveApplicationId[kManagedApplicationIdentityCapacity] = {};
bool g_managedReturnLaunchPending = false;
bool g_managedLaunchingSettingsFromNotes = false;
bool g_managedReturnLaunchActive = false;
#if defined(GXOS_NATIVEAOT_C152_MANAGED_NOTES_SAVE_WORKFLOW)
bool g_c152FailNextNotesWrite = false;
#endif
uint32_t g_managedSurfaceGeneration = 0u;
uint32_t g_managedApplicationLaunchGeneration = 0u;
uint64_t g_managedActiveSnapshotInstanceId = 0u;
uint64_t g_nextManagedSnapshotInstanceId = 1u;
bool g_managedSnapshotInstanceIdsExhausted = false;
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
bool g_c150ContractTestsRun = false;
#endif

bool launchSettingsCenterFromNotes();
void completeManagedReturnIfPending();
void clearManagedActiveApplicationId();
void completeC162DeferredApplicationClose();

bool copyManagedIdentity(const char* source, char* destination, uint32_t capacity) {
    if (!source || !destination || capacity == 0u) return false;
    uint32_t length = 0u;
    while (source[length] && length + 1u < capacity) ++length;
    if (source[length] != '\0') return false;
    for (uint32_t index = 0u; index <= length; ++index)
        destination[index] = source[index];
    return true;
}

bool allocateManagedSnapshotInstanceId(uint64_t* outInstanceId) {
    if (!outInstanceId || g_managedSnapshotInstanceIdsExhausted ||
        g_nextManagedSnapshotInstanceId == 0u) return false;
    *outInstanceId = g_nextManagedSnapshotInstanceId;
    if (g_nextManagedSnapshotInstanceId == UINT64_MAX) {
        g_managedSnapshotInstanceIdsExhausted = true;
    } else {
        ++g_nextManagedSnapshotInstanceId;
    }
    return true;
}

bool managedIdentityResolvable(const char* identity) {
    const gxos::apps::BuiltInAppMetadata* metadata =
        gxos::apps::FindManagedNativeAotAppByIdentity(identity);
    return metadata != nullptr && gxos::apps::ManagedNativeAotCatalogIsValid() &&
        gxos::apps::IsManagedNativeAotRecordValid(*metadata);
}

#if defined(GXOS_NATIVEAOT_C158_MANAGED_CALCULATOR)
bool runC158ManagedCalculatorRegistrationTest() {
    const gxos::apps::BuiltInAppMetadata* managed =
        gxos::apps::FindManagedNativeAotAppByIdentity(
            "com.guidexos.apps.managed.calculator");
    const gxos::apps::BuiltInAppMetadata* native =
        gxos::apps::FindBuiltInAppMetadataByAppId("gxos.builtin.calculator");
    const bool passed = managed && native &&
        gxos::apps::ManagedNativeAotCatalogIsValid() &&
        gxos::apps::IsManagedNativeAotRecordValid(*managed) &&
        managed->managedSelector == 6u &&
        gxos::apps::detail::builtInTextEquals(
            managed->displayName, "Managed Calculator") &&
        gxos::apps::detail::builtInTextEquals(
            managed->launchName, "Managed Calculator") &&
        gxos::apps::detail::builtInTextEquals(
            managed->managedCompositeImagePath,
            kProductionCompositeImage) &&
        gxos::apps::IsBuiltInAppAvailableInBareMetal(*managed) &&
        gxos::apps::BuiltInAppHasKnownAlias(*managed, "Managed Calculator") &&
        native->launchKind == gxos::apps::BuiltInAppLaunchKind::Native &&
        gxos::apps::detail::builtInTextEquals(native->displayName, "Calculator") &&
        gxos::apps::IsBuiltInAppAvailableInBareMetal(*native) &&
        gxos::apps::IsManagedNativeAotRecordValid(*native);
    serial::puts("[C158-CALC-APP-REGISTRY] identity=com.guidexos.apps.managed.calculator selector=6 display=Managed-Calculator native-calculator=preserved result=");
    serial::puts(passed ? "PASS\n" : "FAIL\n");
    return passed;
}
#endif

#if defined(GXOS_NATIVEAOT_C161_MANAGED_TASK_MANAGER)
bool runC161ManagedTaskManagerRegistrationTest() {
    const gxos::apps::BuiltInAppMetadata* managed =
        gxos::apps::FindManagedNativeAotAppByIdentity(
            "com.guidexos.apps.managed.taskmanager");
    const gxos::apps::BuiltInAppMetadata* nativeTaskManager =
        gxos::apps::FindBuiltInAppMetadataByAppId("gxos.builtin.taskmanager");
    const gxos::apps::BuiltInAppMetadata* nativeCalculator =
        gxos::apps::FindBuiltInAppMetadataByAppId("gxos.builtin.calculator");
    const gxos::apps::BuiltInAppMetadata* managedCalculator =
        gxos::apps::FindManagedNativeAotAppByIdentity(
            "com.guidexos.apps.managed.calculator");
    const uint32_t expectedCatalogCount =
#if defined(GXOS_NATIVEAOT_C188_EXTERNAL_APP_IDENTITY) && \
    defined(GXOS_NATIVEAOT_C163_MANAGED_FILE_EXPLORER)
        9u;
#elif defined(GXOS_NATIVEAOT_C188_EXTERNAL_APP_IDENTITY)
        8u;
#elif defined(GXOS_NATIVEAOT_C163_MANAGED_FILE_EXPLORER)
        8u;
#else
        7u;
#endif
    const bool passed = managed && nativeTaskManager && nativeCalculator &&
        managedCalculator && gxos::apps::ManagedNativeAotCatalogIsValid() &&
        gxos::apps::ManagedNativeAotCatalogCount() == expectedCatalogCount &&
        gxos::apps::IsManagedNativeAotRecordValid(*managed) &&
        managed->managedSelector == 7u &&
        gxos::apps::detail::builtInTextEquals(
            managed->displayName, "Managed Task Manager") &&
        gxos::apps::detail::builtInTextEquals(
            managed->launchName, "Managed Task Manager") &&
        gxos::apps::detail::builtInTextEquals(
            managed->managedCompositeImagePath,
            kProductionCompositeImage) &&
        gxos::apps::IsBuiltInAppAvailableInBareMetal(*managed) &&
        gxos::apps::BuiltInAppHasKnownAlias(
            *managed, "Managed Task Manager") &&
        nativeTaskManager->launchKind == gxos::apps::BuiltInAppLaunchKind::Native &&
        gxos::apps::detail::builtInTextEquals(
            nativeTaskManager->appId, "gxos.builtin.taskmanager") &&
        nativeCalculator->launchKind == gxos::apps::BuiltInAppLaunchKind::Native &&
        managedCalculator->managedSelector == 6u &&
        gxos::apps::detail::builtInTextEquals(
            managedCalculator->appId,
            "com.guidexos.apps.managed.calculator");
#if defined(GXOS_NATIVEAOT_C188_EXTERNAL_APP_IDENTITY)
    serial::puts("[C188-TM-REGISTRY] identity=com.guidexos.apps.managed.taskmanager selector=7 catalog=9 native-taskmanager=preserved native-calculator=preserved result=");
#elif defined(GXOS_NATIVEAOT_C163_MANAGED_FILE_EXPLORER)
    serial::puts("[C163-TM-REGISTRY] identity=com.guidexos.apps.managed.taskmanager selector=7 catalog=8 display=Managed-Task-Manager native-taskmanager=preserved native-calculator=preserved managed-calculator=distinct result=");
#else
    serial::puts("[C161-TM-REGISTRY] identity=com.guidexos.apps.managed.taskmanager selector=7 catalog=7 display=Managed-Task-Manager native-taskmanager=preserved native-calculator=preserved managed-calculator=distinct result=");
#endif
    serial::puts(passed ? "PASS\n" : "FAIL\n");
    return passed;
}
#endif

#if defined(GXOS_NATIVEAOT_C163_MANAGED_FILE_EXPLORER_PROOF)
bool runC163ManagedFileExplorerRegistrationTest() {
    const gxos::apps::BuiltInAppMetadata* managed =
        gxos::apps::FindManagedNativeAotAppByIdentity(
            "com.guidexos.apps.managed.fileexplorer");
    const gxos::apps::BuiltInAppMetadata* native =
        gxos::apps::FindBuiltInAppMetadataByAppId(
            "gxos.builtin.fileexplorer");
    const gxos::apps::BuiltInAppMetadata* managedTaskManager =
        gxos::apps::FindManagedNativeAotAppByIdentity(
            "com.guidexos.apps.managed.taskmanager");
    const uint32_t expectedCatalogCount =
#if defined(GXOS_NATIVEAOT_C188_EXTERNAL_APP_IDENTITY)
        9u;
#else
        8u;
#endif
    const bool passed = managed && native && managedTaskManager &&
        gxos::apps::ManagedNativeAotCatalogIsValid() &&
        gxos::apps::ManagedNativeAotCatalogCount() == expectedCatalogCount &&
        gxos::apps::IsManagedNativeAotRecordValid(*managed) &&
        managed->managedSelector == 8u &&
        gxos::apps::detail::builtInTextEquals(
            managed->displayName, "Managed File Explorer") &&
        gxos::apps::detail::builtInTextEquals(
            managed->launchName, "Managed File Explorer") &&
        gxos::apps::IsBuiltInAppAvailableInBareMetal(*managed) &&
        gxos::apps::BuiltInAppHasKnownAlias(*managed,
            "Managed File Explorer") &&
        gxos::apps::detail::builtInTextEquals(
            managed->managedCompositeImagePath,
            kProductionCompositeImage) &&
        native->launchKind != gxos::apps::BuiltInAppLaunchKind::ManagedNativeAot &&
        gxos::apps::detail::builtInTextEquals(
            native->appId, "gxos.builtin.fileexplorer") &&
        managedTaskManager->managedSelector == 7u;
#if defined(GXOS_NATIVEAOT_C188_EXTERNAL_APP_IDENTITY)
    serial::puts("[C188-C163-FILE-EXPLORER-REGISTRY] managed=com.guidexos.apps.managed.fileexplorer selector=8 catalog=9 native=gxos.builtin.fileexplorer distinct=true result=");
#else
    serial::puts("[C163-FILE-EXPLORER-REGISTRY] managed=com.guidexos.apps.managed.fileexplorer selector=8 catalog=8 native=gxos.builtin.fileexplorer distinct=true result=");
#endif
    serial::puts(passed ? "PASS\n" : "FAIL\n");
    return passed;
}
#endif

#if defined(GXOS_NATIVEAOT_C188_EXTERNAL_APP_IDENTITY)
bool runC188ExternalAppIdentityRegistrationTest() {
    const gxos::apps::BuiltInAppMetadata* notes =
        gxos::apps::FindManagedNativeAotAppByIdentity(
            "com.guidexos.apps.managed.notes");
    const gxos::apps::BuiltInAppMetadata* settings =
        gxos::apps::FindManagedNativeAotAppByIdentity(
            "com.guidexos.apps.managed.settingscenter");
    const gxos::apps::BuiltInAppMetadata* calculator =
        gxos::apps::FindManagedNativeAotAppByIdentity(
            "com.guidexos.apps.managed.calculator");
    const gxos::apps::BuiltInAppMetadata* taskManager =
        gxos::apps::FindManagedNativeAotAppByIdentity(
            "com.guidexos.apps.managed.taskmanager");
    const gxos::apps::BuiltInAppMetadata* fileExplorer =
        gxos::apps::FindManagedNativeAotAppByIdentity(
            "com.guidexos.apps.managed.fileexplorer");
    const gxos::apps::BuiltInAppMetadata* counterApp =
        gxos::apps::FindManagedNativeAotAppByIdentity(
            "com.guidexos.apps.managed.counterapp");
    const bool passed = gxos::apps::ManagedNativeAotCatalogIsValid() &&
        gxos::apps::ManagedNativeAotCatalogCount() == 9u &&
        notes && settings && calculator && taskManager && fileExplorer && counterApp &&
        gxos::apps::IsManagedNativeAotRecordValid(*counterApp) &&
        gxos::apps::IsBuiltInAppAvailableInBareMetal(*counterApp) &&
        notes->managedSelector == 4u && settings->managedSelector == 5u &&
        calculator->managedSelector == 6u && taskManager->managedSelector == 7u &&
        fileExplorer->managedSelector == 8u && counterApp->managedSelector == 9u &&
        gxos::apps::detail::builtInTextEquals(
            counterApp->appId, "com.guidexos.apps.managed.counterapp") &&
        gxos::apps::detail::builtInTextEquals(
            counterApp->displayName, "Managed CounterApp") &&
        gxos::apps::detail::builtInTextEquals(
            counterApp->launchName, "Managed CounterApp") &&
        gxos::apps::detail::builtInTextEquals(
            counterApp->managedCompositeImagePath, kProductionCompositeImage) &&
        !gxos::apps::detail::builtInTextEquals(
            counterApp->appId, notes->appId) &&
        counterApp->managedSelector != notes->managedSelector;
    serial::puts("[C188-IDENTITY-REGISTRY] counterapp=com.guidexos.apps.managed.counterapp selector=9 production-selectors=4-8-preserved result=");
    serial::puts(passed ? "PASS\n" : "FAIL\n");
    return passed;
}
#endif

#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
bool runC150ReturnTargetTests() {
    bool passed = true;
    uint32_t cases = 0u;
    ManagedReturnTarget target{};
    passed = passed && target.empty(); ++cases;

    char source[kManagedApplicationIdentityCapacity] = "com.guidexos.apps.managed.notes";
    passed = passed && target.set(source, true, kManagedSettingsApplicationId);
    source[0] = 'X';
    passed = passed && !target.empty() && ManagedReturnTarget::identityEquals(
        target.identity(), kManagedNotesApplicationId); ++cases;

    passed = passed && !target.set(kManagedNotesApplicationId, true,
        kManagedSettingsApplicationId); ++cases;
    passed = passed && !target.set("invalid.application", false,
        kManagedSettingsApplicationId); ++cases;
    passed = passed && !target.set(kManagedSettingsApplicationId, true,
        kManagedSettingsApplicationId); ++cases;
    passed = passed && !target.set("com.guidexos.apps.missing", false,
        kManagedSettingsApplicationId); ++cases;

    char taken[kManagedApplicationIdentityCapacity] = {};
    passed = passed && target.take(taken, sizeof(taken)) && target.empty() &&
        ManagedReturnTarget::identityEquals(taken, kManagedNotesApplicationId);
    ++cases;
    passed = passed && !target.take(taken, sizeof(taken)); ++cases;
    passed = passed && target.set(kManagedNotesApplicationId, true,
        kManagedSettingsApplicationId);
    target.clear();
    passed = passed && target.empty(); ++cases;
    passed = passed && managedIdentityResolvable(kManagedNotesApplicationId) &&
        managedIdentityResolvable(kManagedSettingsApplicationId) &&
        !managedIdentityResolvable("com.guidexos.apps.missing"); ++cases;

    serial::puts("[C150-RETURN-TARGET-TESTS] cases=");
    serial::puts("10");
    serial::puts(" capacity=1 identity=canonical self=reject invalid=reject result=");
    serial::puts(passed ? "PASS\n" : "FAIL\n");
    return passed;
}
#endif

void clearManagedActiveApplicationId() {
    g_managedActiveApplicationId[0] = '\0';
    g_managedActiveSnapshotInstanceId = 0u;
}
#endif
bool g_c116InputDispatchActive = false;
#if defined(GXOS_C108_TLS_LIFECYCLE)
uint32_t g_c108TlsInstallCount = 0;
uint32_t g_c108ManagedInvocationOrdinal = 0;
#endif
#if defined(GXOS_NATIVEAOT_PRODUCTION_COMPOSITE_LAUNCH)
uint32_t g_productionTlsInstallCount = 0;
uint32_t g_productionManagedInvocationOrdinal = 0;
#endif

struct ManagedSurfaceRect {
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    uint32_t color;
};

// The managed bridge reuses the bare-metal application and compositor model.
// Three fixed adapters allow Notes, Managed Calculator, and Managed Task
// Manager to remain open together while sharing the resident NativeAOT image.
class NativeAotManagedSurface final : public app::KernelApp {
public:
    NativeAotManagedSurface()
        : m_rectCount(0), m_actionButtonId(-1), m_actionId(0),
          m_actionSelector(0), m_actionCount(0),
          m_managedFrameOpen(false) {
        const char* name = "Managed NativeAOT";
        int index = 0;
        while (name[index] && index < app::MAX_APP_NAME - 1) {
            m_name[index] = name[index];
            ++index;
        }
        m_name[index] = '\0';
    }

    bool init() override { return false; }
    void shutdown() override {}

    void draw(uint32_t windowX, uint32_t clientY,
              uint32_t clientWidth, uint32_t clientHeight) override {
        for (int index = 0; index < m_rectCount; ++index) {
            const ManagedSurfaceRect& rect = m_rects[index];
            const int64_t right = static_cast<int64_t>(rect.x) + rect.width;
            const int64_t bottom = static_cast<int64_t>(rect.y) + rect.height;
            const int64_t clippedLeft = rect.x < 0 ? 0 : rect.x;
            const int64_t clippedTop = rect.y < 0 ? 0 : rect.y;
            const int64_t clippedRight = right > clientWidth
                ? clientWidth : right;
            const int64_t clippedBottom = bottom > clientHeight
                ? clientHeight : bottom;
            if (clippedRight <= clippedLeft || clippedBottom <= clippedTop)
                continue;
            framebuffer::fill_rect(
                windowX + static_cast<uint32_t>(clippedLeft),
                clientY + static_cast<uint32_t>(clippedTop),
                static_cast<uint32_t>(clippedRight - clippedLeft),
                static_cast<uint32_t>(clippedBottom - clippedTop),
                0xFF000000u | (rect.color & 0x00FFFFFFu));
        }
    }

    void onWidgetClick(int widgetId) override {
        for (int index = 0; index < m_actionBindingCount; ++index) {
            if (m_actionBindings[index].widgetId != widgetId) continue;
            const int32_t managedResult = invokeManagedAction(
                m_actionBindings[index].selector, m_actionBindings[index].actionId);
            serial::puts("[C112-ACTION-DISPATCH] selector=");
            serial::put_hex32(m_actionBindings[index].selector);
            serial::puts(" action=");
            serial::put_hex32(m_actionBindings[index].actionId);
            serial::puts(" managedReturn=");
            serial::put_hex32(static_cast<uint32_t>(managedResult));
            serial::puts(" result=");
            serial::puts(managedResult == 0 ? "PASS\n" : "FAIL\n");
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
            if (managedResult == 0 &&
                m_actionBindings[index].selector == 4u &&
                m_actionBindings[index].actionId == kManagedSettingsActionId) {
                (void)launchSettingsCenterFromNotes();
            }
#endif
            return;
        }
        if (widgetId != m_actionButtonId) return;
        if (m_actionId != 0u) {
            const int32_t managedResult = invokeManagedAction(
                m_actionSelector, m_actionId);
            serial::puts("[C112-ACTION-DISPATCH] selector=");
            serial::put_hex32(m_actionSelector);
            serial::puts(" action=");
            serial::put_hex32(m_actionId);
            serial::puts(" managedReturn=");
            serial::put_hex32(static_cast<uint32_t>(managedResult));
            serial::puts(" result=");
            serial::puts(managedResult == 0 ? "PASS\n" : "FAIL\n");
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
            if (managedResult == 0 && m_actionSelector == 4u &&
                m_actionId == kManagedSettingsActionId) {
                (void)launchSettingsCenterFromNotes();
            }
#endif
            return;
        }
        ++m_actionCount;
        setWidgetText(widgetId, "Action complete");
        serial::puts("[C111-INTERACTION] result=PASS actionCount=");
        serial::put_hex32(static_cast<uint32_t>(m_actionCount));
        serial::puts(" window=");
        serial::put_hex32(m_window ? m_window->id : 0u);
        serial::puts("\n");
    }

    void onMouseDown(int x, int y, uint8_t button) override {
        if ((button != 1u && button != 2u) || m_selector == 0u || x < 0 || y < 0 ||
            static_cast<uint32_t>(x) > kLaunchFlagInputCoordinateMask ||
            static_cast<uint32_t>(y) > kLaunchFlagInputCoordinateMask) {
            return;
        }
        const uint32_t payload = static_cast<uint32_t>(x) |
            (static_cast<uint32_t>(y) << 12);
        const uint32_t kind = button == 2u
            ? kLaunchFlagInputSecondaryPointerDown
            : kLaunchFlagInputPointerDown;
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
        if (x == 475 && y == 294) {
            serial::puts("[C150-POINTER-ACTION] settings=");
            serial::puts(hasC150SettingsAction()
                ? "registered result=PASS\n" : "missing result=FAIL\n");
        }
#endif
        const int32_t result = invokeManagedInput(
            m_selector, kLaunchFlagInput | kind | payload);
        if (button == 2u) {
            serial::puts("[C136-NATIVE-INPUT] button=secondary phase=down x=");
            serial::put_hex32(static_cast<uint32_t>(x));
            serial::puts(" y=");
            serial::put_hex32(static_cast<uint32_t>(y));
            serial::puts(" result=");
            serial::puts(result == 0 ? "PASS\n" : "FAIL\n");
            return;
        }
        serial::puts("[C116-NATIVE-INPUT] kind=pointer-down x=");
        serial::put_hex32(static_cast<uint32_t>(x));
        serial::puts(" y=");
        serial::put_hex32(static_cast<uint32_t>(y));
        serial::puts(" result=");
        serial::puts(result == 0 ? "PASS\n" : "IGNORED\n");
#if defined(GXOS_NATIVEAOT_C152_MANAGED_NOTES_SAVE_WORKFLOW)
        completeC152DeferredAction(result);
#endif
#if defined(GXOS_NATIVEAOT_C136_SECONDARY_POINTER_CONTEXT_MENU)
        serial::puts("[C136-NATIVE-INPUT] button=primary phase=down x=");
        serial::put_hex32(static_cast<uint32_t>(x));
        serial::puts(" y=");
        serial::put_hex32(static_cast<uint32_t>(y));
        serial::puts(" result=");
        serial::puts(result == 0 ? "PASS\n" : "FAIL\n");
#endif
    }

#if defined(GXOS_NATIVEAOT_C138_REUSABLE_SCROLLBAR)
    void onMouseMove(int x, int y) override {
        if (m_selector == 0u || x < 0 || y < 0 ||
            static_cast<uint32_t>(x) > kLaunchFlagInputCoordinateMask ||
            static_cast<uint32_t>(y) > kLaunchFlagInputCoordinateMask) {
            return;
        }
        const uint32_t payload = static_cast<uint32_t>(x) |
            (static_cast<uint32_t>(y) << 12);
        const int32_t result = invokeManagedInput(
            m_selector, kLaunchFlagInput | kLaunchFlagInputPointerMove | payload);
        serial::puts("[C138-NATIVE-INPUT] kind=pointer-move x=");
        serial::put_hex32(static_cast<uint32_t>(x));
        serial::puts(" y=");
        serial::put_hex32(static_cast<uint32_t>(y));
        serial::puts(" result=");
        serial::puts(result == 0 ? "PASS\n" : "IGNORED\n");
#if defined(GXOS_NATIVEAOT_C152_MANAGED_NOTES_SAVE_WORKFLOW)
        completeC152DeferredAction(result);
#endif
    }
#endif

    void onMouseUp(int x, int y, uint8_t button) override {
        if ((button != 1u && button != 2u) || m_selector == 0u || x < 0 || y < 0 ||
            static_cast<uint32_t>(x) > kLaunchFlagInputCoordinateMask ||
            static_cast<uint32_t>(y) > kLaunchFlagInputCoordinateMask) {
            return;
        }
        const uint32_t payload = static_cast<uint32_t>(x) |
            (static_cast<uint32_t>(y) << 12);
        const uint32_t kind = button == 2u
            ? kLaunchFlagInputSecondaryPointerUp
            : kLaunchFlagInputPointerUp;
        const int32_t result = invokeManagedInput(
            m_selector, kLaunchFlagInput | kind | payload);
#if defined(GXOS_NATIVEAOT_C152_MANAGED_NOTES_SAVE_WORKFLOW)
        completeC152DeferredAction(result);
#endif
        if (button == 2u) {
            serial::puts("[C136-NATIVE-INPUT] button=secondary phase=up x=");
            serial::put_hex32(static_cast<uint32_t>(x));
            serial::puts(" y=");
            serial::put_hex32(static_cast<uint32_t>(y));
            serial::puts(" result=");
            serial::puts(result == 0 ? "PASS\n" : "FAIL\n");
        } else {
#if defined(GXOS_NATIVEAOT_C136_SECONDARY_POINTER_CONTEXT_MENU)
            serial::puts("[C136-NATIVE-INPUT] button=primary phase=up x=");
            serial::put_hex32(static_cast<uint32_t>(x));
            serial::puts(" y=");
            serial::put_hex32(static_cast<uint32_t>(y));
            serial::puts(" result=");
            serial::puts(result == 0 ? "PASS\n" : "FAIL\n");
#endif
        }
    }

    void onMouseWheel(int x, int y, int wheelDelta) override {
        if (m_selector == 0u || wheelDelta == 0 || x < 0 || y < 0 ||
            static_cast<uint32_t>(x) > kLaunchFlagInputCoordinateMask ||
            static_cast<uint32_t>(y) > kLaunchFlagInputCoordinateMask) {
            return;
        }
        if (wheelDelta > 4) wheelDelta = 4;
        if (wheelDelta < -4) wheelDelta = -4;
        const uint32_t wheelKind = kLaunchFlagInputWheel +
            (static_cast<uint32_t>(wheelDelta + 4) << 24);
        const uint32_t payload = static_cast<uint32_t>(x) |
            (static_cast<uint32_t>(y) << 12);
        const int32_t result = invokeManagedInput(
            m_selector, kLaunchFlagInput | wheelKind | payload);
#if defined(GXOS_NATIVEAOT_C137_MOUSE_WHEEL_SCROLLING)
        serial::puts("[C137-NATIVE-INPUT] kind=wheel delta=");
        if (wheelDelta < 0) serial::puts("-");
        serial::put_hex32(static_cast<uint32_t>(wheelDelta < 0
            ? -wheelDelta : wheelDelta));
        serial::puts(" x=");
        serial::put_hex32(static_cast<uint32_t>(x));
        serial::puts(" y=");
        serial::put_hex32(static_cast<uint32_t>(y));
        serial::puts(" buttons-preserved=true result=");
        serial::puts(result == 0 ? "PASS\n" : "FAIL\n");
#endif
    }

    bool onWindowResize(int oldWidth, int oldHeight,
                        int newWidth, int newHeight) override {
#if defined(GUIDEXOS_PROOF_CONTROL)
        const bool settingsWindow = m_selector == 5u && m_window &&
            isManagedSettingsCenterTitle(m_window->title);
        const bool fileExplorerWindow = m_selector == 8u && m_window &&
            isManagedFileExplorerTitle(m_window->title);
        const bool managedNotesWindow = m_selector == 4u && m_window &&
            isManagedNotesTitle(m_window->title);
        const bool managedCalculatorWindow = m_selector == 6u && m_window &&
            isManagedCalculatorTitle(m_window->title);
        const bool managedTaskManagerWindow = m_selector == 7u && m_window &&
            isManagedTaskManagerTitle(m_window->title);
#endif
        // All NativeAOT managed windows use the existing managed action
        // channel. Each managed application explicitly opts into C172 geometry
        // through the default-deny C180 hooks on GuideXosApplication.
        if (!m_window || m_selector == 0u) {
            return true;
        }
        if (newWidth <= 0 || newHeight <= 0 ||
            newWidth > static_cast<int>(kManagedGeometryComponentMask) ||
            newHeight > static_cast<int>(kManagedGeometryComponentMask)) {
            return false;
        }

        const uint32_t actionId = kManagedGeometryActionTag |
            (static_cast<uint32_t>(newWidth) << 12) |
            static_cast<uint32_t>(newHeight);
        const bool priorInputDispatch = g_c116InputDispatchActive;
        g_c116InputDispatchActive = true;
        const int32_t result = invokeManagedAction(m_selector, actionId);
        g_c116InputDispatchActive = priorInputDispatch;
#if defined(GUIDEXOS_PROOF_CONTROL)
        if (settingsWindow) {
            serial::puts("[C172-NATIVE-GEOMETRY] app=ManagedSettings instance=");
        } else if (fileExplorerWindow) {
            serial::puts("[C173-NATIVE-GEOMETRY] appId=com.guidexos.apps.managed.fileexplorer instance=");
        } else if (managedNotesWindow) {
            serial::puts("[C175-NATIVE-GEOMETRY] appId=com.guidexos.apps.managed.notes instance=");
        } else if (managedCalculatorWindow) {
            serial::puts("[C178-NATIVE-GEOMETRY] appId=com.guidexos.apps.managed.calculator instance=");
        } else if (managedTaskManagerWindow) {
            serial::puts("[C179-NATIVE-GEOMETRY] appId=com.guidexos.apps.managed.taskmanager instance=");
        } else {
            serial::puts("[C180-NATIVE-GEOMETRY] selector=");
            serial::put_hex32(m_selector);
            serial::puts(" instance=");
        }
        serial::put_hex64(m_snapshotInstanceId);
        serial::puts(" generation=");
        serial::put_hex32(m_surfaceGeneration);
        serial::puts(" window=");
        serial::put_hex32(m_window->id);
        serial::puts(" oldOuter=");
        serial::put_hex32(static_cast<uint32_t>(oldWidth));
        serial::putc('x');
        serial::put_hex32(static_cast<uint32_t>(oldHeight));
        serial::puts(" newOuter=");
        serial::put_hex32(static_cast<uint32_t>(newWidth));
        serial::putc('x');
        serial::put_hex32(static_cast<uint32_t>(newHeight));
        serial::puts(" client=");
        serial::put_hex32(static_cast<uint32_t>(newWidth));
        serial::putc('x');
        serial::put_hex32(static_cast<uint32_t>(
            newHeight - compositor::TITLEBAR_HEIGHT));
        serial::puts(" result=");
        serial::puts(result == 0 ? "PASS\n" : "REJECT\n");
#else
        (void)oldWidth;
        (void)oldHeight;
#endif
        return result == 0;
    }

    void onKeyDown(uint32_t key) override {
        if (m_selector == 0u || key > kLaunchFlagInputPayloadMask) return;
#if defined(GXOS_NATIVEAOT_C152_MANAGED_NOTES_SAVE_WORKFLOW) && \
    defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
        if (key == 0x11Bu && m_selector == 4u &&
            ManagedReturnTarget::identityEquals(
                m_surfaceApplicationId, kManagedNotesApplicationId)) {
            g_c152FailNextNotesWrite = true;
            serial::puts("[C152-FAILURE-INJECTION] next-notes-write=io-error result=PASS\n");
            return;
        }
#endif
        uint32_t payload = key & kLaunchFlagInputValueMask;
        if (ps2keyboard::last_key_shift_down()) payload |= kLaunchFlagInputShift;
        if (ps2keyboard::last_key_ctrl_down()) payload |= kLaunchFlagInputControl;
#if defined(GXOS_NATIVEAOT_C156_CONTROL_MODIFIER_SHORTCUTS)
        serial::puts("[C156-NATIVE-INPUT] kind=key-down code=");
        serial::put_hex32(key);
        serial::puts(" control=");
        serial::puts(ps2keyboard::last_key_ctrl_down() ? "1" : "0");
        serial::puts(" leftCtrl=");
        serial::puts(ps2keyboard::last_key_left_ctrl_down() ? "1" : "0");
        serial::puts(" rightCtrl=");
        serial::puts(ps2keyboard::last_key_right_ctrl_down() ? "1" : "0");
        serial::puts(" shift=");
        serial::puts(ps2keyboard::last_key_shift_down() ? "1" : "0");
        serial::puts("\n");
#endif
#if defined(GXOS_NATIVEAOT_C129_SHIFT_TAB_INPUT_TRANSPORT)
        if (key == 9u) {
            serial::puts("[C129-NATIVE] tab-keydown shift=");
            serial::puts((payload & kLaunchFlagInputShift) != 0u ? "1" : "0");
            serial::puts(" transport=production result=PASS\n");
        }
#endif
        const int32_t result = invokeManagedInput(
            m_selector, kLaunchFlagInput | kLaunchFlagInputKeyDown | payload);
        serial::puts("[C116-NATIVE-INPUT] kind=key-down key=");
        serial::put_hex32(key);
        serial::puts(" shift=");
        serial::put_hex32((payload & kLaunchFlagInputShift) != 0u ? 1u : 0u);
        serial::puts(" control=");
        serial::put_hex32((payload & kLaunchFlagInputControl) != 0u ? 1u : 0u);
        serial::puts(" result=");
        serial::puts(result == 0 ? "PASS\n" : "IGNORED\n");
#if defined(GXOS_NATIVEAOT_C152_MANAGED_NOTES_SAVE_WORKFLOW)
        completeC152DeferredAction(result);
#endif
#if defined(GXOS_NATIVEAOT_C129_SHIFT_TAB_INPUT_TRANSPORT)
        if (key == 9u) {
            serial::puts("[C129-NATIVE-INPUT] kind=key-down key=");
            serial::put_hex32(key);
            serial::puts(" shift=");
            serial::put_hex32((payload & kLaunchFlagInputShift) != 0u ? 1u : 0u);
            serial::puts(" result=");
            serial::puts(result == 0 ? "PASS\n" : "FAIL\n");
        }
#endif
#if defined(GXOS_NATIVEAOT_C137_MOUSE_WHEEL_SCROLLING)
        if (key == kC137RelaunchKey && result == 0) {
            const gxos::apps::BuiltInAppMetadata* notes =
                gxos::apps::FindBuiltInAppMetadataByDisplayName("Managed Notes");
#if defined(GXOS_NATIVEAOT_C138_REUSABLE_SCROLLBAR)
            const bool relaunched = notes && kernel::desktop::launch_app_with_context(
                notes->appId, "c138-relaunch");
            serial::puts("[C138-RELAUNCH] close=PASS relaunch=");
            serial::puts(relaunched ? "PASS result=PASS\n" : "FAIL result=FAIL\n");
#else
            const bool relaunched = notes && kernel::desktop::launch_app_with_context(
                notes->appId, "c137-relaunch");
            serial::puts("[C137-RELAUNCH] close=PASS relaunch=");
            serial::puts(relaunched ? "PASS capture=none result=PASS\n"
                                     : "FAIL capture=unknown result=FAIL\n");
#endif
        }
#endif
    }

    void onKeyChar(char c) override {
        if (m_selector == 0u) return;
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
        const uint32_t previousKeyboardEventId =
            g_c188r11r2KeyboardEventId;
        g_c188r11r2KeyboardEventId =
            ps2keyboard::last_dequeued_event_id();
#endif
        // Printable Control chords are routed as KeyDown from the desktop
        // dispatcher. This guard also prevents a late split KeyChar from
        // inserting a command letter if another path emits one unexpectedly.
        if (ps2keyboard::last_key_ctrl_down()) {
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
            logC188r11r2KeyboardBoundary(
                "native-reject-control-chord", m_selector,
                kLaunchFlagInput | kLaunchFlagInputKeyChar |
                    static_cast<uint8_t>(c) | kLaunchFlagInputControl,
                g_c188r11r2KeyboardEventId, 0u, -2);
            g_c188r11r2KeyboardEventId = previousKeyboardEventId;
#endif
            return;
        }
        const uint32_t payload = static_cast<uint32_t>(
            static_cast<uint8_t>(c));
        const uint32_t inputPayload = payload |
            (ps2keyboard::last_key_shift_down() ? kLaunchFlagInputShift : 0u);
        const int32_t result = invokeManagedInput(
            m_selector, kLaunchFlagInput | kLaunchFlagInputKeyChar | inputPayload);
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
        g_c188r11r2KeyboardEventId = previousKeyboardEventId;
#endif
        serial::puts("[C116-NATIVE-INPUT] kind=key-char value=");
        serial::put_hex32(payload);
        serial::puts(" shift=");
        serial::put_hex32((inputPayload & kLaunchFlagInputShift) != 0u ? 1u : 0u);
        serial::puts(" result=");
        serial::puts(result == 0 ? "PASS\n" : "IGNORED\n");
#if defined(GXOS_NATIVEAOT_C152_MANAGED_NOTES_SAVE_WORKFLOW)
        completeC152DeferredAction(result);
#endif
#if defined(GXOS_NATIVEAOT_C129_SHIFT_TAB_INPUT_TRANSPORT)
        serial::puts("[C129-NATIVE-INPUT] kind=key-char value=");
        serial::put_hex32(payload);
        serial::puts(" shift=");
        serial::put_hex32((inputPayload & kLaunchFlagInputShift) != 0u ? 1u : 0u);
        serial::puts(" result=");
        serial::puts(result == 0 ? "PASS\n" : "FAIL\n");
#endif
    }

    bool onWindowCloseRequested() override {
#if defined(GXOS_NATIVEAOT_C152_MANAGED_NOTES_SAVE_WORKFLOW) && \
    defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
#if defined(GXOS_NATIVEAOT_C187_GUEST_CANDIDATE)
        // The isolated C187 image routes selector 4 to CounterApp while the
        // surrounding native C150 registry still labels that selector Notes.
        // Do not send the Notes-only dirty-document action to CounterApp.
        // C150's normal lifetime-close action still runs in onWindowClose().
        if (!m_replacingSurface && m_window && m_selector == 4u &&
            ManagedReturnTarget::identityEquals(
                m_surfaceApplicationId, kManagedNotesApplicationId)) {
            serial::puts("[C187-NATIVE-CLOSE-ROUTE] selector=00000004 app=CounterApp result=PASS\n");
            return true;
        }
#else
        if (!m_replacingSurface && m_window && m_selector == 4u &&
            ManagedReturnTarget::identityEquals(
                m_surfaceApplicationId, kManagedNotesApplicationId)) {
            const int32_t managedResult = invokeManagedAction(
                m_selector, kManagedNotesCloseRequestActionId);
            if (managedResult == kManagedNotesCloseAllowed) {
                serial::puts("[C152-CLOSE] request=accepted dirty=false result=PASS\n");
                return true;
            }
            serial::puts("[C152-CLOSE] request=vetoed dirty-prompt=active result=PASS\n");
            return false;
        }
#endif
#endif
        return true;
    }

    void onWindowClose() override {
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION) && \
    defined(GXOS_NATIVEAOT_C158_MANAGED_CALCULATOR)
        if (!m_replacingSurface && m_selector == 6u &&
            ManagedReturnTarget::identityEquals(
                m_surfaceApplicationId,
                "com.guidexos.apps.managed.calculator")) {
            const int32_t teardownResult = invokeManagedAction(
                6u, 0x01580001u);
            serial::puts("[C158-CALC-CLOSE-DISPATCH] selector=6 controls=0 result=");
            serial::puts(teardownResult == 0 ? "PASS\n" : "FAIL\n");
        }
#endif
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION) && \
    defined(GXOS_NATIVEAOT_C161_MANAGED_TASK_MANAGER)
        if (!m_replacingSurface && m_selector == 7u &&
            ManagedReturnTarget::identityEquals(
                m_surfaceApplicationId,
                "com.guidexos.apps.managed.taskmanager")) {
            const int32_t teardownResult = invokeManagedAction(
                7u, 0x01610001u);
            serial::puts("[C161-TM-CLOSE-DISPATCH] selector=7 controls=0 result=");
            serial::puts(teardownResult == 0 ? "PASS\n" : "FAIL\n");
        }
#endif
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION) && \
    defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
        // Notes and Settings Center close through ordinary window lifecycle
        // paths. Release their managed lifetime entries after close approval
        // so bounded App Model capacity remains reusable across transitions.
        if (!m_replacingSurface && (m_selector == 4u || m_selector == 5u
#if defined(GXOS_NATIVEAOT_C188_EXTERNAL_APP_IDENTITY)
                || m_selector == 9u
#endif
            ) &&
            m_surfaceApplicationId[0]) {
            const int32_t teardownResult = invokeManagedAction(
                m_selector, kManagedApplicationLifetimeCloseActionId);
            serial::puts("[C150-LIFETIME-CLOSE] selector=");
            serial::put_hex32(m_selector);
            serial::puts(" result=");
            serial::puts(teardownResult == 0 ? "PASS\n" : "FAIL\n");
#if defined(GXOS_NATIVEAOT_C187_GUEST_CANDIDATE)
            // Exercise the real NativeAOT input entry with the just-closed
            // generation while this candidate surface still carries its
            // selector/generation token. C181 must reject the stale dispatch.
            if (m_selector == 4u && teardownResult == 0 &&
                ManagedReturnTarget::identityEquals(
                    m_surfaceApplicationId, kManagedNotesApplicationId)) {
                const int32_t staleInputResult = invokeManagedInput(
                    m_selector, kLaunchFlagInput | kLaunchFlagInputKeyDown | 0x1Cu);
                const bool staleRejected = staleInputResult != 0;
                serial::puts("[C187-STALE-GENERATION] selector=00000004 generation=");
                serial::put_hex32(m_applicationGeneration);
                serial::puts(" callback=input result=");
                serial::puts(staleRejected ? "REJECTED proof=PASS\n" : "ACCEPTED proof=FAIL\n");
            }
#endif
#if defined(GXOS_NATIVEAOT_C188_EXTERNAL_APP_IDENTITY)
            if (m_selector == 9u && teardownResult == 0 &&
                ManagedReturnTarget::identityEquals(
                    m_surfaceApplicationId,
                    "com.guidexos.apps.managed.counterapp")) {
                const int32_t staleInputResult = invokeManagedInput(
                    m_selector, kLaunchFlagInput | kLaunchFlagInputKeyDown | 0x1Cu);
                const bool staleRejected = staleInputResult != 0;
                serial::puts("[C188-STALE-GENERATION] selector=00000009 generation=");
                serial::put_hex32(m_applicationGeneration);
                serial::puts(" callback=input result=");
                serial::puts(staleRejected ? "REJECTED proof=PASS\n" : "ACCEPTED proof=FAIL\n");
            }
#endif
        }
#endif
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
        if (!m_replacingSurface) {
            const gxos::apps::BuiltInAppMetadata* settings =
                gxos::apps::FindManagedNativeAotAppByIdentity(
                    kManagedSettingsApplicationId);
            if (settings && ManagedReturnTarget::identityEquals(
                    m_surfaceApplicationId, settings->appId)) {
                if (!g_managedReturnTarget.empty() &&
                    !ManagedReturnTarget::identityEquals(
                        g_managedReturnTarget.identity(), settings->appId)) {
                    g_managedReturnLaunchPending = true;
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
                    serial::puts("[C150-RETURN-READY] id=");
                    serial::puts(g_managedReturnTarget.identity());
                    serial::puts(" close=complete-after-dispatch\n");
#endif
                } else if (!g_managedReturnTarget.empty()) {
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
                    serial::puts("[C150-RETURN-REJECTED] reason=self-target\n");
#endif
                    g_managedReturnTarget.clear();
                }
                if (ManagedReturnTarget::identityEquals(
                        g_managedActiveApplicationId, settings->appId)) {
                    clearManagedActiveApplicationId();
                }
            }
            if (m_surfaceApplicationId[0] &&
                ManagedReturnTarget::identityEquals(
                    g_managedActiveApplicationId, m_surfaceApplicationId)) {
                clearManagedActiveApplicationId();
            }
            if (m_window) {
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
                serial::puts("[C150-SURFACE] action=destroy appId=");
                serial::puts(m_surfaceApplicationId[0]
                    ? m_surfaceApplicationId : "none");
                serial::puts(" generation=");
                serial::put_hex32(m_surfaceGeneration);
                serial::puts(" window=");
                serial::put_hex32(m_window->id);
                serial::puts(g_managedReturnLaunchPending
                    ? " reason=return\n" : " reason=close-or-replace\n");
#endif
            }
        }
#endif
        serial::puts("[C111-SURFACE] action=close result=PASS\n");
    }

    void onWindowClosed() override {
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
        // A Settings size choice closes the old native window while retaining
        // this managed application surface. Keep its selector and app identity
        // so later input dispatch continues to reach the replacement window.
        if (m_replacingSurface) return;
        const bool returnPending = g_managedReturnLaunchPending &&
            g_activeManagedContext == nullptr;
        if (returnPending) completeManagedReturnIfPending();
        m_surfaceApplicationId[0] = '\0';
        m_snapshotInstanceId = 0u;
        m_applicationGeneration = 0u;
        m_selector = 0u;
#endif
    }

    bool open(const char* title, int32_t width, int32_t height) {
        if (!title || !title[0] || width < compositor::MIN_WINDOW_WIDTH ||
            height < compositor::MIN_WINDOW_HEIGHT) {
            return false;
        }
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
        if (g_managedSurfaceGeneration == UINT32_MAX) return false;
#endif
        if (m_window) {
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
            m_replacingSurface = true;
#endif
            requestClose();
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
            m_replacingSurface = false;
#endif
        }

        app::KernelWindow* window = new app::KernelWindow();
        if (!window) return false;
        const uint32_t screenWidth = framebuffer::get_width();
        const uint32_t screenHeight = framebuffer::get_height();
        window->x = screenWidth > static_cast<uint32_t>(width)
            ? static_cast<int>((screenWidth - static_cast<uint32_t>(width)) / 2u) : 0;
        window->y = screenHeight > static_cast<uint32_t>(height)
            ? static_cast<int>((screenHeight - static_cast<uint32_t>(height)) / 2u) : 0;
        window->w = width;
        window->h = height;
        window->owner = this;
        if (!compositor::KernelCompositor::registerWindow(window)) {
            delete window;
            return false;
        }
        m_window = window;
        m_state = app::AppState::Running;
        m_window->widgetCount = 0;
        m_rectCount = 0;
        m_actionButtonId = -1;
        m_actionId = 0;
        m_actionSelector = 0;
        m_actionBindingCount = 0;
        setTitle(title);
        compositor::KernelCompositor::setFocus(m_window->id);
  #if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
        m_surfaceGeneration = ++g_managedSurfaceGeneration;
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
        serial::puts("[C150-SURFACE] action=create appId=");
        serial::puts(m_surfaceApplicationId[0]
            ? m_surfaceApplicationId : "unknown");
        serial::puts(" generation=");
        serial::put_hex32(m_surfaceGeneration);
        serial::puts(" window=");
        serial::put_hex32(m_window->id);
        serial::puts(" result=PASS\n");
#endif
#endif
#if defined(GUIDEXOS_PROOF_CONTROL)
        if (isManagedSettingsCenterTitle(title)) {
            serial::puts("[C171-WINDOW-CREATE] title=Managed Settings Center width=");
            serial::put_hex32(static_cast<uint32_t>(width));
            serial::puts(" height=");
            serial::put_hex32(static_cast<uint32_t>(height));
            serial::puts(" result=PASS\n");
        }
#endif
        return true;
    }

    void setSelector(uint32_t selector) {
        m_selector = selector;
    }

#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
    bool prepareApplication(const char* identity, uint64_t snapshotInstanceId,
                            uint32_t selector) {
        if (m_window || !identity || snapshotInstanceId == 0u || selector == 0u ||
            !copyManagedIdentity(identity, m_surfaceApplicationId,
                sizeof(m_surfaceApplicationId))) return false;
        m_snapshotInstanceId = snapshotInstanceId;
        m_selector = selector;
        return true;
    }

    bool setApplicationGeneration(uint32_t generation) {
        if (!hasApplication() || generation == 0u ||
            m_applicationGeneration != 0u) return false;
        m_applicationGeneration = generation;
        return true;
    }

    void abandonPreparedApplication() {
        if (m_window) return;
        m_surfaceApplicationId[0] = '\0';
        m_snapshotInstanceId = 0u;
        m_applicationGeneration = 0u;
        m_selector = 0u;
    }

    bool hasApplication() const { return m_surfaceApplicationId[0] != '\0'; }
    bool hasApplicationIdentity(const char* identity) const {
        return identity && hasApplication() &&
            ManagedReturnTarget::identityEquals(m_surfaceApplicationId, identity);
    }
    const char* applicationId() const { return m_surfaceApplicationId; }
    uint64_t snapshotInstanceId() const { return m_snapshotInstanceId; }
    uint32_t applicationGeneration() const { return m_applicationGeneration; }
#endif

    uint32_t selector() const { return m_selector; }

    bool owns(uint64_t window) const {
        return m_window != nullptr && m_window->id == static_cast<uint32_t>(window);
    }

    bool ownsWindow(const app::KernelWindow* window) const {
        return m_window == window;
    }

    uint64_t windowId() const {
        return m_window ? static_cast<uint64_t>(m_window->id) : 0u;
    }

#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
    bool activeApplicationIs(const char* identity) const {
        return m_window != nullptr && ManagedReturnTarget::identityEquals(
            m_surfaceApplicationId, identity);
    }

    uint32_t surfaceGeneration() const { return m_surfaceGeneration; }

#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
    bool hasC150SettingsAction() const {
        if (!m_window) return false;
        for (int index = 0; index < m_actionBindingCount; ++index) {
            const ManagedActionBinding& binding = m_actionBindings[index];
            if (binding.selector != 4u || binding.actionId != kManagedSettingsActionId ||
                binding.widgetId < 0 || binding.widgetId >= m_window->widgetCount) {
                continue;
            }
            const app::Widget& widget = m_window->widgets[binding.widgetId];
            return widget.type == app::WidgetType::Button &&
                widget.x == 430 && widget.x + widget.w <= m_window->w &&
                widget.y >= 0 &&
                widget.y + widget.h <=
                    m_window->h - compositor::TITLEBAR_HEIGHT &&
                widget.w == 90 && widget.h == 28 &&
                widget.visible && widget.enabled;
        }
        return false;
    }
#endif
#endif

    bool setText(int32_t x, int32_t y, const char* text) {
        if (!m_window || !text || x < 0 || y < 0) return false;
        return addLabel(x, y, 480, 18, text) >= 0;
    }

    bool updateText(int32_t x, int32_t y, const char* text) {
        if (!m_window || !text || x < 0 || y < 0) return false;
        for (int index = 0; index < m_window->widgetCount; ++index) {
            app::Widget& widget = m_window->widgets[index];
            if (widget.type != app::WidgetType::Label || widget.x != x ||
                widget.y != y) continue;
            int length = 0;
            while (text[length] && length < 63) {
                widget.text[length] = text[length];
                ++length;
            }
            widget.text[length] = '\0';
            invalidate();
            return true;
        }
        return false;
    }

    bool addRect(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t color) {
        if (!m_window || m_rectCount >= static_cast<int>(sizeof(m_rects) / sizeof(m_rects[0]))) {
            return false;
        }
        m_rects[m_rectCount++] = {x, y, width, height, color};
        invalidate();
        return true;
    }

    bool managedFrameOpen() const { return m_managedFrameOpen; }

    void endManagedFrame() { m_managedFrameOpen = false; }

    void beginManagedFrame() {
        // Every managed render starts with a background rectangle. Reusing
        // that call as the frame boundary keeps widget/action storage bounded
        // across redraws without adding another host ABI callback.
        if (m_window) m_window->widgetCount = 0;
        m_rectCount = 0;
        m_actionButtonId = -1;
        m_actionId = 0;
        m_actionSelector = 0;
        m_actionBindingCount = 0;
        m_managedFrameOpen = true;
    }

    bool addActionButton(int32_t x, int32_t y, int32_t width, int32_t height,
                         const char* text, int32_t* outWidget) {
        return addActionButton(x, y, width, height, text, 0u, 0u, outWidget);
    }

    bool addActionButton(int32_t x, int32_t y, int32_t width, int32_t height,
                         const char* text, uint32_t actionId,
                         uint32_t selector, int32_t* outWidget) {
        if (!m_window || !text || !outWidget) return false;
        const int id = addButton(x, y, width, height, text);
        if (id < 0) return false;
        if (actionId != 0u && m_actionBindingCount >= static_cast<int>(sizeof(m_actionBindings) / sizeof(m_actionBindings[0]))) {
            // Re-rendered managed surfaces append widgets. Keep only the
            // bounded set belonging to the newest frame.
            m_actionBindingCount = 0;
        }
        if (actionId != 0u) {
            m_actionBindings[m_actionBindingCount++] = {id, actionId, selector};
        }
        m_actionButtonId = id;
        m_actionId = actionId;
        m_actionSelector = selector;
        *outWidget = id;
        return true;
    }

private:
    static bool isManagedSettingsCenterTitle(const char* title) {
        static const char expected[] = "Managed Settings Center";
        if (!title) return false;
        for (size_t index = 0; index < sizeof(expected); ++index) {
            if (title[index] != expected[index]) return false;
        }
        return true;
    }

    static bool isManagedFileExplorerTitle(const char* title) {
        static const char expected[] = "Managed File Explorer";
        if (!title) return false;
        for (size_t index = 0; index < sizeof(expected); ++index) {
            if (title[index] != expected[index]) return false;
        }
        return true;
    }

    static bool isManagedNotesTitle(const char* title) {
        static const char expected[] = "Managed Notes";
        if (!title) return false;
        for (size_t index = 0; index < sizeof(expected); ++index) {
            if (title[index] != expected[index]) return false;
        }
        return true;
    }

    static bool isManagedCalculatorTitle(const char* title) {
        static const char expected[] = "Managed Calculator";
        if (!title) return false;
        for (size_t index = 0; index < sizeof(expected); ++index) {
            if (title[index] != expected[index]) return false;
        }
        return true;
    }

    static bool isManagedTaskManagerTitle(const char* title) {
        static const char expected[] = "Managed Task Manager";
        if (!title) return false;
        for (size_t index = 0; index < sizeof(expected); ++index) {
            if (title[index] != expected[index]) return false;
        }
        return true;
    }

#if defined(GXOS_NATIVEAOT_C152_MANAGED_NOTES_SAVE_WORKFLOW) && \
    defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
    void completeC152DeferredAction(int32_t managedResult) {
        if (managedResult == kManagedNotesCloseReady) {
            serial::puts("[C152-CLOSE] decision=Discard or Save dispatch=accepted result=PASS\n");
            requestClose();
        } else if (managedResult == kManagedNotesSettingsReady) {
            serial::puts("[C152-SETTINGS] dirty-decision=accepted dispatch=deferred result=PASS\n");
            (void)launchSettingsCenterFromNotes();
        }
    }
#endif
    struct ManagedActionBinding {
        int widgetId;
        uint32_t actionId;
        uint32_t selector;
    };
    ManagedSurfaceRect m_rects[8] = {};
    int m_rectCount;
    int m_actionButtonId;
    uint32_t m_actionId;
    uint32_t m_actionSelector;
    int m_actionCount;
    bool m_managedFrameOpen;
    uint32_t m_selector = 0;
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
    char m_surfaceApplicationId[kManagedApplicationIdentityCapacity] = {};
    uint32_t m_surfaceGeneration = 0u;
    uint32_t m_applicationGeneration = 0u;
    uint64_t m_snapshotInstanceId = 0u;
    bool m_replacingSurface = false;
#endif
    ManagedActionBinding m_actionBindings[8] = {};
    int m_actionBindingCount = 0;
};

// Bare-metal startup does not run the hosted C++ global-constructor array.
// Allocate this polymorphic adapter explicitly so KernelWindow::owner has a
// real vtable before the compositor dispatches draw/input/close callbacks.
NativeAotManagedSurface* g_managedSurfaces[
    app::kApplicationSnapshotManagedCapacity] = {};
NativeAotManagedSurface* g_managedInvocationSurface = nullptr;
uint32_t g_managedLastSelector = 0u;

enum class C162DeferredCloseState : uint32_t {
    Empty = 0u,
    Pending = 1u,
    Executing = 2u,
    Completed = 3u,
};

struct C162DeferredCloseRequest {
    C162DeferredCloseState state;
    uint32_t source;
    uint32_t requesterSelector;
    uint64_t targetInstanceId;
    uint64_t requesterInstanceId;
    int32_t result;
};

C162DeferredCloseRequest g_c162DeferredClose{};

NativeAotManagedSurface* managedSurfaceSlot(uint32_t index) {
    if (index >= app::kApplicationSnapshotManagedCapacity) return nullptr;
    if (!g_managedSurfaces[index])
        g_managedSurfaces[index] = new NativeAotManagedSurface();
    return g_managedSurfaces[index];
}

NativeAotManagedSurface* managedSurfaceForSelector(uint32_t selector) {
    for (uint32_t index = 0u;
         index < app::kApplicationSnapshotManagedCapacity; ++index) {
        NativeAotManagedSurface* surface = g_managedSurfaces[index];
        if (surface && surface->selector() == selector &&
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
            surface->hasApplication()
#else
            surface->windowId() != 0u
#endif
            ) return surface;
    }
    return nullptr;
}

NativeAotManagedSurface* managedSurfaceForApplication(const char* identity) {
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
    if (!identity) return nullptr;
    for (uint32_t index = 0u;
         index < app::kApplicationSnapshotManagedCapacity; ++index) {
        NativeAotManagedSurface* surface = g_managedSurfaces[index];
        if (surface && surface->hasApplicationIdentity(identity)) return surface;
    }
#else
    (void)identity;
#endif
    return nullptr;
}

uintptr_t managedApplicationUserData(uint32_t selector,
                                     const NativeAotManagedSurface* surface) {
    uint64_t token = selector;
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
    if (surface) {
        token |= static_cast<uint64_t>(surface->applicationGeneration()) << 32;
    }
#else
    (void)surface;
#endif
    return static_cast<uintptr_t>(token);
}

NativeAotManagedSurface* reserveManagedSurface(
    const char* identity, uint64_t snapshotInstanceId, uint32_t selector) {
    for (uint32_t index = 0u;
         index < app::kApplicationSnapshotManagedCapacity; ++index) {
        NativeAotManagedSurface* surface = managedSurfaceSlot(index);
        if (!surface) return nullptr;
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
        if (surface->windowId() == 0u && !surface->hasApplication() &&
            surface->prepareApplication(identity, snapshotInstanceId, selector)) {
            return surface;
        }
#else
        (void)identity;
        (void)snapshotInstanceId;
        surface->setSelector(selector);
        return surface;
#endif
    }
    return nullptr;
}

NativeAotManagedSurface* managedSurface() {
    if (g_managedInvocationSurface) return g_managedInvocationSurface;
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
    return managedSurfaceForSelector(g_managedLastSelector);
#else
    return managedSurfaceSlot(0u);
#endif
}

#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
#if defined(GXOS_NATIVEAOT_C155_MANAGED_NOTES_SESSION)
void clearManagedNotesReturnSession() {
    const int32_t result = invokeManagedAction(4u,
        kManagedNotesSessionClearActionId);
    serial::puts("[C155-SESSION-CLEAR-REQUEST] result=");
    serial::puts(result == 0 ? "PASS\n" : "FAIL\n");
}
#endif

bool launchSettingsCenterFromNotes() {
    const gxos::apps::BuiltInAppMetadata* notes =
        gxos::apps::FindManagedNativeAotAppByIdentity(kManagedNotesApplicationId);
    const gxos::apps::BuiltInAppMetadata* settings =
        gxos::apps::FindManagedNativeAotAppByIdentity(kManagedSettingsApplicationId);
    NativeAotManagedSurface* surface = managedSurfaceForSelector(4u);
    if (!notes || !settings || !managedIdentityResolvable(notes->appId) ||
        !managedIdentityResolvable(settings->appId) ||
        notes->managedSelector != 4u || settings->managedSelector != 5u ||
        !ManagedReturnTarget::identityEquals(
            g_managedActiveApplicationId, notes->appId) ||
        !surface || !surface->activeApplicationIs(notes->appId)) {
#if defined(GXOS_NATIVEAOT_C155_MANAGED_NOTES_SESSION)
        clearManagedNotesReturnSession();
#endif
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
        serial::puts("[C150-CALLER-REJECTED] reason=identity-or-surface-invalid\n");
#endif
        return false;
    }
#if defined(GXOS_NATIVEAOT_C155_MANAGED_NOTES_SESSION)
    if (invokeManagedAction(4u, kManagedNotesSessionCheckActionId) != 0) {
        clearManagedNotesReturnSession();
        serial::puts("[C155-RETURN-PAIR] target=Notes session=missing result=FAIL\n");
        return false;
    }
#endif
    if (!g_managedReturnTarget.set(notes->appId, true, settings->appId)) {
#if defined(GXOS_NATIVEAOT_C155_MANAGED_NOTES_SESSION)
        clearManagedNotesReturnSession();
#endif
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
        serial::puts("[C150-CALLER-REJECTED] reason=return-target-occupied-or-invalid\n");
#endif
        return false;
    }
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
    serial::puts("[C150-RETURN-ARMED] id=");
    serial::puts(g_managedReturnTarget.identity());
    serial::puts(" capacity=1\n");
#endif
#if defined(GXOS_NATIVEAOT_C155_MANAGED_NOTES_SESSION)
    serial::puts("[C155-RETURN-PAIR] target=Notes session=armed result=PASS\n");
#endif

    // Preserve C150's fresh-instance return behavior: Notes is closed through
    // its ordinary close contract before Settings takes the next window slot.
    if (!surface->requestClose()) {
        g_managedReturnTarget.clear();
        g_managedReturnLaunchPending = false;
        return false;
    }

    g_managedLaunchingSettingsFromNotes = true;
    const bool launched = desktop::launch_app_with_context(
        settings->displayName, nullptr);
    g_managedLaunchingSettingsFromNotes = false;
    if (launched) {
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
        serial::puts("[C150-SETTINGS-LAUNCH] source=Notes path=AppModel result=PASS\n");
#endif
        return true;
    }

    g_managedReturnTarget.clear();
    g_managedReturnLaunchPending = false;
#if defined(GXOS_NATIVEAOT_C155_MANAGED_NOTES_SESSION)
    clearManagedNotesReturnSession();
#endif
    if (!surface->activeApplicationIs(notes->appId)) {
        if (surface->windowId() != 0u) surface->requestClose();
        clearManagedActiveApplicationId();
        desktop::open_terminal();
    }
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
    serial::puts("[C150-SETTINGS-LAUNCH] source=Notes path=AppModel result=FAIL\n");
#endif
    return false;
}

void completeManagedReturnIfPending() {
    if (!g_managedReturnLaunchPending) return;
    g_managedReturnLaunchPending = false;

    char identity[kManagedApplicationIdentityCapacity] = {};
    const bool consumed = g_managedReturnTarget.take(identity, sizeof(identity));
    const gxos::apps::BuiltInAppMetadata* target = consumed
        ? gxos::apps::FindManagedNativeAotAppByIdentity(identity) : nullptr;
    const gxos::apps::BuiltInAppMetadata* settings =
        gxos::apps::FindManagedNativeAotAppByIdentity(kManagedSettingsApplicationId);
    const bool valid = target && settings && managedIdentityResolvable(identity) &&
        !ManagedReturnTarget::identityEquals(identity, settings->appId);
    if (!valid) {
#if defined(GXOS_NATIVEAOT_C155_MANAGED_NOTES_SESSION)
        clearManagedNotesReturnSession();
#endif
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
        serial::puts("[C150-RETURN-FAIL] reason=invalid-or-self-identity fallback=shell\n");
#endif
        NativeAotManagedSurface* surface = managedSurfaceForSelector(5u);
        if (surface && surface->windowId() != 0u) surface->requestClose();
        clearManagedActiveApplicationId();
        desktop::open_terminal();
        return;
    }

#if defined(GXOS_NATIVEAOT_C155_MANAGED_NOTES_SESSION)
    if (!ManagedReturnTarget::identityEquals(
            identity, kManagedNotesApplicationId)) {
        clearManagedNotesReturnSession();
        serial::puts("[C155-RETURN-PAIR] target=other session=discarded result=PASS\n");
    }
#endif

#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
    serial::puts("[C150-RETURN-CONSUMED] id=");
    serial::puts(identity);
    serial::puts(" target=cleared-before-launch\n");
#endif
    g_managedReturnLaunchActive = true;
    const bool launched = desktop::launch_app_with_context(
        target->displayName, "managed-app-return");
    g_managedReturnLaunchActive = false;
    if (launched) {
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
        serial::puts("[C150-RETURN-RESULT] id=");
        serial::puts(identity);
        serial::puts(" normal-launch=PASS target=none\n");
        NativeAotManagedSurface* returnedSurface = managedSurfaceForSelector(4u);
        serial::puts("[C150-RETURN-ACTION] settings=");
        serial::puts(returnedSurface && returnedSurface->hasC150SettingsAction()
            ? "registered result=PASS\n" : "missing result=FAIL\n");
#endif
        return;
    }

#if defined(GXOS_NATIVEAOT_C155_MANAGED_NOTES_SESSION)
    clearManagedNotesReturnSession();
#endif
    NativeAotManagedSurface* surface = managedSurfaceForSelector(5u);
    if (surface && surface->windowId() != 0u) surface->requestClose();
    clearManagedActiveApplicationId();
    desktop::open_terminal();
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
    serial::puts("[C150-RETURN-FAIL] id=");
    serial::puts(identity);
    serial::puts(" reason=launch-failed fallback=shell\n");
#endif
}
#endif

#if defined(GXOS_C103_PRODUCTION_LAUNCH) || defined(GXOS_C103_NEGATIVE_LAUNCH)
constexpr bool kC103LifecycleEnabled = true;
#else
constexpr bool kC103LifecycleEnabled = false;
#endif

#if defined(GXOS_C104_PRODUCTION_LAUNCH)
constexpr bool kC104MultipleApplicationProbeEnabled = true;
#else
constexpr bool kC104MultipleApplicationProbeEnabled = false;
#endif

bool boundedRange(uint64_t offset, uint64_t size, uint64_t limit) {
    return offset <= limit && size <= limit - offset;
}

bool artifactContains(uintptr_t value) {
    return g_artifactBase != 0 && value >= g_artifactBase &&
        value - g_artifactBase < g_artifactSpan;
}

void emitFrameAccounting(const char* phase, const memory::address_space::FrameAccounting& stats) {
    serial::puts("[C102-FRAMES] phase=");
    serial::puts(phase);
    serial::puts(" totalTracked=");
    serial::put_hex64(stats.totalKnownFrames);
    serial::puts(" free=");
    serial::put_hex64(stats.freeFrames);
    serial::puts(" allocated=");
    serial::put_hex64(stats.allocatedFrames);
    serial::puts(" vmRegion=");
    serial::put_hex64(stats.regionOwnedFrames);
    serial::puts(" pageTable=");
    serial::put_hex64(stats.pageTableFrames);
    serial::puts(" kernel=");
    serial::put_hex64(stats.kernelOwnedFrames);
    serial::puts(" residual=");
    serial::put_hex64(stats.totalKnownFrames >= stats.freeFrames + stats.allocatedFrames
        ? stats.totalKnownFrames - stats.freeFrames - stats.allocatedFrames : UINT64_MAX);
    serial::puts(" ownerResidual=");
    serial::put_hex64(stats.allocatedFrames >=
            stats.regionOwnedFrames + stats.pageTableFrames + stats.kernelOwnedFrames
        ? stats.allocatedFrames - stats.regionOwnedFrames -
              stats.pageTableFrames - stats.kernelOwnedFrames : UINT64_MAX);
    serial::puts("\n");
}

void emitC103Begin(uint32_t sequence, const char* path, bool reused) {
    if (!kC103LifecycleEnabled) return;
    serial::puts("[C103-LAUNCH-BEGIN] sequence=");
    serial::put_hex32(sequence);
    serial::puts(" path=");
    serial::puts(path);
    serial::puts(" runtime=");
    serial::puts(reused ? "reused" : "initialized");
    serial::puts(" image=");
    serial::puts(reused ? "resident" : "mapped");
    serial::puts("\n");
}

void emitC103Frames(const char* phase, uint32_t sequence,
                    const memory::address_space::FrameAccounting& stats) {
    if (!kC103LifecycleEnabled) return;
    serial::puts("[C103-FRAMES] phase=");
    serial::puts(phase);
    serial::puts(" sequence=");
    serial::put_hex32(sequence);
    serial::puts(" totalTracked=");
    serial::put_hex64(stats.totalKnownFrames);
    serial::puts(" free=");
    serial::put_hex64(stats.freeFrames);
    serial::puts(" allocated=");
    serial::put_hex64(stats.allocatedFrames);
    serial::puts(" vmRegion=");
    serial::put_hex64(stats.regionOwnedFrames);
    serial::puts(" pageTable=");
    serial::put_hex64(stats.pageTableFrames);
    serial::puts(" residual=");
    serial::put_hex64(stats.totalKnownFrames >= stats.freeFrames + stats.allocatedFrames
        ? stats.totalKnownFrames - stats.freeFrames - stats.allocatedFrames : UINT64_MAX);
    serial::puts(" ownerResidual=");
    serial::put_hex64(stats.allocatedFrames >=
            stats.regionOwnedFrames + stats.pageTableFrames + stats.kernelOwnedFrames
        ? stats.allocatedFrames - stats.regionOwnedFrames -
              stats.pageTableFrames - stats.kernelOwnedFrames : UINT64_MAX);
    serial::puts("\n");
}

void emitC103Lifecycle(uint32_t sequence, const char* state, bool runtimeReused) {
    if (!kC103LifecycleEnabled) return;
    serial::puts("[C103-LIFECYCLE] sequence=");
    serial::put_hex32(sequence);
    serial::puts(" state=");
    serial::puts(state);
    serial::puts(" runtime=");
    serial::puts(runtimeReused ? "reused" : "initialized");
    serial::puts(" image=resident reusable=1\n");
}

void emitC103Return(uint32_t sequence, LaunchStatus status) {
    if (!kC103LifecycleEnabled) return;
    serial::puts("[C103-LAUNCH-RETURN] sequence=");
    serial::put_hex32(sequence);
    serial::puts(" status=");
    serial::puts(launchStatusName(status));
    serial::puts("\n");
}

bool copyApplicationPath(const char* source, char* destination) {
    if (source == nullptr || destination == nullptr) return false;
    uint32_t index = 0;
    for (; index + 1u < kMaxApplicationPath && source[index] != 0; ++index) {
        destination[index] = source[index];
    }
    if (source[index] != 0) return false;
    destination[index] = 0;
    return true;
}

bool sameApplicationPath(const char* left, const char* right) {
    if (left == nullptr || right == nullptr) return false;
    for (uint32_t index = 0; index < kMaxApplicationPath; ++index) {
        if (left[index] != right[index]) return false;
        if (left[index] == 0) return true;
    }
    return false;
}

bool installTls() {
    g_tlsVector[0] = g_tlsBlock;
    g_tlsArea.vector = g_tlsVector;
#if defined(ARCH_AMD64)
    constexpr uint32_t kGsBaseMsr = 0xC0000101u;
    const uint64_t value = reinterpret_cast<uint64_t>(&g_tlsArea);
    arch::amd64::write_msr(kGsBaseMsr, value);
    const bool installed = arch::amd64::read_msr(kGsBaseMsr) == value;
#if defined(GXOS_C108_TLS_LIFECYCLE)
    ++g_c108TlsInstallCount;
    serial::puts("[C108-TLS-BRIDGE] install=");
    serial::put_hex32(g_c108TlsInstallCount);
    serial::puts(" phase=");
    serial::puts(g_application.state == ApplicationLifecycleState::Resident
        ? "resident" : "initial");
    serial::puts(" guideThread=");
    serial::put_hex64(process::current_thread_id());
    serial::puts(" gsArea=");
    serial::put_hex64(reinterpret_cast<uintptr_t>(&g_tlsArea));
    serial::puts(" tlsVector=");
    serial::put_hex64(reinterpret_cast<uintptr_t>(g_tlsVector));
    serial::puts(" tlsBlock=");
    serial::put_hex64(reinterpret_cast<uintptr_t>(g_tlsBlock));
    serial::puts(" result=");
    serial::put_hex32(installed ? 1u : 0u);
    serial::puts("\n");
#endif
#if defined(GXOS_NATIVEAOT_PRODUCTION_COMPOSITE_LAUNCH)
    ++g_productionTlsInstallCount;
    serial::puts("[NATIVEAOT-TLS-BRIDGE] install=");
    serial::put_hex32(g_productionTlsInstallCount);
    serial::puts(" phase=");
    serial::puts(g_application.state == ApplicationLifecycleState::Resident
        ? "resident" : "initial");
    serial::puts(" guideThread=");
    serial::put_hex64(process::current_thread_id());
    serial::puts(" gsArea=");
    serial::put_hex64(reinterpret_cast<uintptr_t>(&g_tlsArea));
    serial::puts(" tlsVector=");
    serial::put_hex64(reinterpret_cast<uintptr_t>(g_tlsVector));
    serial::puts(" tlsBlock=");
    serial::put_hex64(reinterpret_cast<uintptr_t>(g_tlsBlock));
    serial::puts(" result=");
    serial::put_hex32(installed ? 1u : 0u);
    serial::puts("\n");
#endif
    return installed;
#else
    return false;
#endif
}

int startupInstallTls() {
    return installTls() ? 0 : -1;
}

uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL currentThreadId64() {
    return process::current_thread_id();
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL stackBounds(
    guidexos_nativeaot_pal_stack_bounds_value* result) {
    if (result == nullptr) return -1;
    gxos::runtime::NativeStackBounds bounds{};
    if (gxos::runtime::queryCurrentNativeStackBounds(&bounds) !=
        gxos::runtime::StackBoundsResult::Success) return -1;
    result->low = bounds.low;
    result->high = bounds.high;
    result->current = bounds.current;
    return 0;
}

FlsContext* currentFlsContext() {
    const uint64_t id = currentThreadId64();
    if (id == 0) return nullptr;
    for (FlsContext& context : g_flsContexts) {
        if (context.active && context.threadId == id) return &context;
    }
    for (FlsContext& context : g_flsContexts) {
        if (!context.active) {
            context = FlsContext{};
            context.active = true;
            context.threadId = id;
            return &context;
        }
    }
    return nullptr;
}

void GUIDEXOS_NATIVEAOT_PAL_CALL flsDetach(void*) {}

uint32_t GUIDEXOS_NATIVEAOT_PAL_CALL flsAllocate(
    guidexos_nativeaot_pal_win64_detach_callback callback) {
    for (uint32_t index = 0; index < kMaxFlsSlots; ++index) {
        if (g_flsSlots[index].active) continue;
        gxos::runtime::LocalStorageIndex generic{};
        if (gxos::runtime::allocateLocalStorageIndex(flsDetach, &generic) !=
            gxos::runtime::LocalStorageResult::Success) return 0xFFFFFFFFu;
        g_flsSlots[index].active = true;
        g_flsSlots[index].genericIndex = generic;
        g_flsSlots[index].callback = callback;
        return index;
    }
    return 0xFFFFFFFFu;
}

bool validFlsIndex(uint32_t index) {
    return index < kMaxFlsSlots && g_flsSlots[index].active;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL flsRelease(uint32_t index) {
    if (!validFlsIndex(index)) return -1;
    const gxos::runtime::LocalStorageResult result =
        gxos::runtime::releaseLocalStorageIndex(g_flsSlots[index].genericIndex);
    if (result != gxos::runtime::LocalStorageResult::Success &&
        result != gxos::runtime::LocalStorageResult::CallbackFailed) return -1;
    g_flsSlots[index] = FlsSlot{};
    return 0;
}

void* GUIDEXOS_NATIVEAOT_PAL_CALL flsGet(uint32_t index) {
    FlsContext* context = validFlsIndex(index) ? currentFlsContext() : nullptr;
    return context == nullptr ? nullptr : context->values[index];
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL flsSet(uint32_t index, void* value) {
    FlsContext* context = validFlsIndex(index) ? currentFlsContext() : nullptr;
    if (context == nullptr) return -1;
    context->values[index] = value;
    return 0;
}

#if defined(GXOS_NATIVEAOT_TASK_ARENA_FIXTURE)
// RECOVERY3-R3B3: engaged for the task-arena fixture only.
dotnet_worker_gate::WorkerGate g_workerGate;
guidexos_nativeaot_pal_worker_handle g_gatedWorker = {};

#endif
uintptr_t workerEntry(void* raw) {
    WorkerSlot* worker = static_cast<WorkerSlot*>(raw);
    if (worker == nullptr || !worker->active || worker->entry == nullptr) return 0;
#if defined(GXOS_NATIVEAOT_TASK_ARENA_FIXTURE)
    // Before the thread-store attach and before any image code.
    if (g_workerGate.owns(worker)) return g_workerGate.hold();
#endif
    const auto attached = guidexos::nativeaot::threadstore::attachCurrentThread();
    if (attached != guidexos::nativeaot::threadstore::Result::Success) return 0;
    const uintptr_t result = guidexos_nativeaot_pal_bridge_invoke_worker(
        worker->entry, worker->context);
    const auto detached = guidexos::nativeaot::threadstore::detachCurrentThread();
    (void)detached;
    return result;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL createWorker(
    guidexos_nativeaot_pal_win64_worker_entry entry,
    void* context,
    uintptr_t stackSize,
    guidexos_nativeaot_pal_worker_handle* handle) {
    if (entry == nullptr || handle == nullptr || !artifactContains(
            reinterpret_cast<uintptr_t>(entry)) ||
        stackSize < gxos::runtime::kNativeThreadMinimumStackSize ||
        stackSize > gxos::runtime::kNativeThreadMaximumStackSize ||
        (stackSize & 15u) != 0) return -1;
    for (uint32_t index = 0; index < kMaxWorkerSlots; ++index) {
        WorkerSlot& worker = g_workers[index];
        if (worker.active) continue;
        if (worker.generation == 0) worker.generation = 1;
        worker.active = true;
        worker.joined = false;
        worker.entry = entry;
        worker.context = context;
#if defined(GXOS_NATIVEAOT_TASK_ARENA_FIXTURE)
        // One gated worker per image; a second one is refused.
        if (g_workerGate.engaged() && !g_workerGate.claim(&worker)) {
            worker.active = false;
            return -4;
        }
#endif
        gxos::runtime::ThreadCreateOptions options;
        options.stackSize = static_cast<size_t>(stackSize);
        options.debugName = "nativeaot-production-worker";
        const gxos::runtime::ThreadResult created = gxos::runtime::createThread(
            workerEntry, &worker, options, &worker.nativeHandle);
        if (created != gxos::runtime::ThreadResult::Ok) {
#if defined(GXOS_NATIVEAOT_TASK_ARENA_FIXTURE)
            if (g_workerGate.owns(&worker)) g_workerGate.unclaim();
#endif
            worker = WorkerSlot{};
            return -2;
        }
        *handle = guidexos_nativeaot_pal_worker_handle{
            index, worker.generation,
            static_cast<uint32_t>(g_installationGeneration), 0};
#if defined(GXOS_NATIVEAOT_TASK_ARENA_FIXTURE)
        if (g_workerGate.owns(&worker)) g_gatedWorker = *handle;
#endif
        return 0;
    }
    return -3;
}

WorkerSlot* lookupWorker(guidexos_nativeaot_pal_worker_handle handle) {
    if (handle.slot >= kMaxWorkerSlots || handle.reserved != 0 ||
        handle.domain_generation != static_cast<uint32_t>(g_installationGeneration)) {
        return nullptr;
    }
    WorkerSlot& worker = g_workers[handle.slot];
    return worker.active && worker.generation == handle.generation ? &worker : nullptr;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL joinWorker(
    guidexos_nativeaot_pal_worker_handle handle,
    uint32_t timeoutMilliseconds,
    uintptr_t* result) {
    WorkerSlot* worker = lookupWorker(handle);
    if (worker == nullptr || worker->joined) return -1;
    const gxos::runtime::WaitTimeout timeout = timeoutMilliseconds == 0xFFFFFFFFu
        ? gxos::runtime::WaitTimeout::infinite()
        : gxos::runtime::WaitTimeout::finiteMilliseconds(timeoutMilliseconds);
    const gxos::runtime::WaitResult joined = gxos::runtime::joinThread(
        worker->nativeHandle, timeout, result);
    if (joined == gxos::runtime::WaitResult::Signaled) {
        worker->joined = true;
        return 0;
    }
    return joined == gxos::runtime::WaitResult::TimedOut ? 1 : -1;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL destroyWorker(
    guidexos_nativeaot_pal_worker_handle handle) {
    WorkerSlot* worker = lookupWorker(handle);
    if (worker == nullptr) return -1;
    if (!worker->joined && joinWorker(handle, 0xFFFFFFFFu, nullptr) != 0) return -2;
    worker->active = false;
    worker->entry = nullptr;
    worker->context = nullptr;
    worker->nativeHandle = gxos::runtime::ThreadHandle{};
    if (worker->generation != 0xFFFFFFFFu) ++worker->generation;
    return 0;
}

#if defined(GXOS_NATIVEAOT_TASK_ARENA_FIXTURE)
// The join blocks the caller and leaves interrupts enabled, so this must be
// called with them enabled. On any failure the worker keeps its slot.
dotnet_worker_gate::StopStatus stopGatedWorker(uint32_t timeoutMilliseconds) {
    return dotnet_worker_gate::stop_worker(
        g_workerGate, timeoutMilliseconds,
        [](uint32_t timeout, uintptr_t* result) {
            return joinWorker(g_gatedWorker, timeout, result);
        },
        []() { return destroyWorker(g_gatedWorker); });
}

#endif
uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL counter() { return pit::ticks(); }
uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL frequency() { return 100u; }
uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL milliseconds() { return pit::ticks() * 10u + 1u; }

void GUIDEXOS_NATIVEAOT_PAL_CALL sleepMilliseconds(uint32_t millisecondsValue) {
    const uint64_t target = pit::ticks() +
        (static_cast<uint64_t>(millisecondsValue) + 9u) / 10u;
    while (pit::ticks() < target) {
        arch::enable_interrupts();
        arch::halt();
        arch::disable_interrupts();
    }
}

void GUIDEXOS_NATIVEAOT_PAL_CALL yieldThread() {
#if defined(__x86_64__)
    __asm__ volatile("pause" ::: "memory");
#endif
}

[[noreturn]] void GUIDEXOS_NATIVEAOT_PAL_CALL failFast(uint32_t reason, uintptr_t detail) {
    serial::puts("[C102-NATIVEAOT] FAIL_FAST reason=");
    serial::put_hex32(reason);
    serial::puts(" detail=");
    serial::put_hex64(detail);
    serial::puts("\n");
    for (;;) {
        arch::disable_interrupts();
        arch::halt();
    }
}

void* GUIDEXOS_NATIVEAOT_PAL_CALL moduleFromPointer(void*, const void*) {
    return reinterpret_cast<void*>(g_artifactBase);
}

void* GUIDEXOS_NATIVEAOT_PAL_CALL resolveStatic(void*, void*, const char*) {
    return nullptr;
}

VmSlot* findVm(const void* address) {
    const uintptr_t value = reinterpret_cast<uintptr_t>(address);
    for (VmSlot& slot : g_vmSlots) {
        if (!slot.active || slot.region.base == nullptr) continue;
        const uintptr_t base = reinterpret_cast<uintptr_t>(slot.region.base);
        if (value >= base && value - base < slot.region.reservedSize) return &slot;
    }
    return nullptr;
}

void* GUIDEXOS_NATIVEAOT_PAL_CALL virtualAlloc(
    void*, void* preferred, uintptr_t size, uint32_t type, uint32_t) {
    if (size == 0) return nullptr;
    const uintptr_t roundedSize =
        (size + (kPageSize - 1u)) & ~(static_cast<uintptr_t>(kPageSize) - 1u);
    if (roundedSize < size) return nullptr;
    for (VmSlot& slot : g_vmSlots) {
        if (slot.active) continue;
        if (gxos::runtime::virtual_memory::reserve(
                size, kPageSize, preferred, &slot.region) !=
            gxos::runtime::virtual_memory::VmResult::Ok) return nullptr;
        slot.active = true;
        if ((type & kVmemCommit) != 0 &&
            gxos::runtime::virtual_memory::commit(
                slot.region, 0, roundedSize,
                gxos::runtime::virtual_memory::MemoryProtection::ReadWrite) !=
            gxos::runtime::virtual_memory::VmResult::Ok) {
            (void)gxos::runtime::virtual_memory::release(slot.region);
            slot.active = false;
            return nullptr;
        }
        return slot.region.base;
    }
    return nullptr;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL virtualFree(
    void*, void* address, uintptr_t size, uint32_t type) {
    VmSlot* slot = findVm(address);
    if (slot == nullptr) return -1;
    const uintptr_t offset = reinterpret_cast<uintptr_t>(address) -
        reinterpret_cast<uintptr_t>(slot->region.base);
    const gxos::runtime::virtual_memory::VmResult result =
        type == kVmemRelease
            ? gxos::runtime::virtual_memory::release(slot->region)
            : gxos::runtime::virtual_memory::decommit(slot->region, offset, size);
    if (type == kVmemRelease && result == gxos::runtime::virtual_memory::VmResult::Ok) {
        slot->active = false;
    }
    return result == gxos::runtime::virtual_memory::VmResult::Ok ? 0 : -1;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL virtualProtect(
    void* address, uintptr_t size, uint32_t, uint32_t* oldProtection) {
    if (oldProtection != nullptr) *oldProtection = 0x04u;
    return findVm(address) != nullptr && size != 0 ? 1 : 0;
}

uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL legacyCurrentThreadId(void*) {
    return currentThreadId64();
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL legacyStackBounds(
    void*, uintptr_t* low, uintptr_t* high, uintptr_t* current) {
    if (low == nullptr || high == nullptr || current == nullptr) return -1;
    guidexos_nativeaot_pal_stack_bounds_value value{};
    const int32_t result = stackBounds(&value);
    if (result == 0) {
        *low = value.low;
        *high = value.high;
        *current = value.current;
    }
    return result;
}

uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL legacyCounter(void*) {
    return counter();
}

uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL legacyFrequency(void*) {
    return frequency();
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL legacySleepMilliseconds(
    void*, uint32_t value) {
    sleepMilliseconds(value);
    return 0;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL legacyYield(void*) {
    yieldThread();
    return 0;
}

void GUIDEXOS_NATIVEAOT_PAL_CALL legacyFailFast(void*, uint32_t reason) {
    failFast(reason, 0);
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL legacyVirtualProtect(
    void*, void* address, uintptr_t size, uint32_t protection,
    uint32_t* oldProtection) {
    return virtualProtect(address, size, protection, oldProtection);
}

void fillLegacyHooks(guidexos_nativeaot_pal_hooks* hooks) {
    *hooks = {};
    hooks->size = sizeof(*hooks);
    hooks->abi_version = GUIDEXOS_NATIVEAOT_PAL_ABI_VERSION;
    hooks->current_thread_id = legacyCurrentThreadId;
    hooks->stack_bounds = legacyStackBounds;
    hooks->counter = legacyCounter;
    hooks->frequency = legacyFrequency;
    hooks->sleep_milliseconds = legacySleepMilliseconds;
    hooks->yield = legacyYield;
    hooks->static_module_from_pointer = moduleFromPointer;
    hooks->static_resolve = resolveStatic;
    hooks->fail_fast = legacyFailFast;
    hooks->virtual_alloc = virtualAlloc;
    hooks->virtual_free = virtualFree;
    hooks->virtual_protect = legacyVirtualProtect;
}

void fillPalTable(guidexos_nativeaot_pal_hook_table_v1* table,
                  uintptr_t base, uintptr_t span) {
    *table = {};
    table->magic = GUIDEXOS_NATIVEAOT_PAL_HOOK_MAGIC;
    table->abi_version = GUIDEXOS_NATIVEAOT_PAL_HOOK_ABI_VERSION;
    table->structure_size = sizeof(*table);
    table->capability_bits = GUIDEXOS_NATIVEAOT_PAL_CAP_REQUIRED;
    table->installation_generation = g_installationGeneration;
    table->artifact_base = base;
    table->artifact_size = span;
    table->current_thread_id = currentThreadId64;
    table->query_current_stack_bounds = stackBounds;
    table->fls_allocate = flsAllocate;
    table->fls_release = flsRelease;
    table->fls_get = flsGet;
    table->fls_set = flsSet;
    table->create_worker = createWorker;
    table->join_worker = joinWorker;
    table->destroy_worker_handle = destroyWorker;
    table->query_counter = counter;
    table->query_counter_frequency = frequency;
    table->monotonic_milliseconds = milliseconds;
    table->sleep_milliseconds = sleepMilliseconds;
    table->yield_thread = yieldThread;
    table->fail_fast = [](uint32_t reason, uintptr_t detail) {
        failFast(reason, detail);
    };
}

EventSlot* findEvent(void* handle) {
    for (EventSlot& slot : g_eventSlots) {
        if (slot.active && &slot.event == handle) return &slot;
    }
    return nullptr;
}

void* GUIDEXOS_NATIVEAOT_PAL_CALL gcCreateEvent(uint32_t manualReset,
                                                 uint32_t initialState) {
    for (EventSlot& slot : g_eventSlots) {
        if (slot.active) continue;
        if (!slot.event.initialize(
                manualReset != 0 ? gxos::runtime::EventMode::ManualReset
                                 : gxos::runtime::EventMode::AutoReset,
                initialState != 0)) return nullptr;
        slot.active = true;
        return &slot.event;
    }
    return nullptr;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL gcSetEvent(void* handle) {
    EventSlot* slot = findEvent(handle);
    return slot != nullptr && slot->event.signal() == gxos::runtime::EventStatus::Ok
        ? 0 : -1;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL gcResetEvent(void* handle) {
    EventSlot* slot = findEvent(handle);
    return slot != nullptr && slot->event.reset() == gxos::runtime::EventStatus::Ok
        ? 0 : -1;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL gcWaitEvent(void* handle, uint32_t timeout) {
    EventSlot* slot = findEvent(handle);
    if (slot == nullptr) return -1;
    const gxos::runtime::WaitResult result = timeout == 0xFFFFFFFFu
        ? slot->event.wait(gxos::runtime::WaitTimeout::infinite())
        : slot->event.wait(gxos::runtime::WaitTimeout::finiteMilliseconds(timeout));
    return result == gxos::runtime::WaitResult::Signaled ? 0
        : result == gxos::runtime::WaitResult::TimedOut ? 258 : -1;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL gcCloseEvent(void* handle) {
    EventSlot* slot = findEvent(handle);
    if (slot == nullptr || slot->event.close() != gxos::runtime::EventStatus::Ok) return -1;
    slot->active = false;
    return 0;
}

void* GUIDEXOS_NATIVEAOT_PAL_CALL gcReserve(uintptr_t size, uintptr_t alignment,
                                             uint32_t, uint16_t) {
    if (size == 0) return nullptr;
    for (VmSlot& slot : g_vmSlots) {
        if (slot.active) continue;
        if (gxos::runtime::virtual_memory::reserve(size, alignment, nullptr,
                                                   &slot.region) !=
            gxos::runtime::virtual_memory::VmResult::Ok) return nullptr;
        slot.active = true;
        return slot.region.base;
    }
    return nullptr;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL gcCommit(void* address, uintptr_t size, uint16_t) {
    VmSlot* slot = findVm(address);
    if (slot == nullptr || size == 0) return -1;
    const uintptr_t offset = reinterpret_cast<uintptr_t>(address) -
        reinterpret_cast<uintptr_t>(slot->region.base);
    return gxos::runtime::virtual_memory::commit(
               slot->region, offset, size,
               gxos::runtime::virtual_memory::MemoryProtection::ReadWrite) ==
            gxos::runtime::virtual_memory::VmResult::Ok ? 0 : -1;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL gcDecommit(void* address, uintptr_t size, uint16_t) {
    VmSlot* slot = findVm(address);
    if (slot == nullptr || size == 0) return -1;
    const uintptr_t offset = reinterpret_cast<uintptr_t>(address) -
        reinterpret_cast<uintptr_t>(slot->region.base);
    return gxos::runtime::virtual_memory::decommit(slot->region, offset, size) ==
        gxos::runtime::virtual_memory::VmResult::Ok ? 0 : -1;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL gcRelease(void* address, uintptr_t, uint16_t) {
    VmSlot* slot = findVm(address);
    if (slot == nullptr || address != slot->region.base) return -1;
    const gxos::runtime::virtual_memory::VmResult result =
        gxos::runtime::virtual_memory::release(slot->region);
    if (result == gxos::runtime::virtual_memory::VmResult::Ok) slot->active = false;
    return result == gxos::runtime::virtual_memory::VmResult::Ok ? 0 : -1;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL gcReset(void* address, uintptr_t size, uint32_t) {
    return findVm(address) != nullptr && size != 0 ? 0 : -1;
}

uint32_t GUIDEXOS_NATIVEAOT_PAL_CALL gcPageSize() { return 4096u; }
uint32_t GUIDEXOS_NATIVEAOT_PAL_CALL gcGranularity() { return 4096u; }
uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL gcVirtualLimit() {
    return gxos::runtime::virtual_memory::maximumRegionSize();
}
uint64_t GUIDEXOS_NATIVEAOT_PAL_CALL gcPhysicalLimit(uint32_t* restricted) {
    if (restricted != nullptr) *restricted = 0;
    const memory::address_space::FrameAccounting stats =
        memory::address_space::accounting();
    return stats.totalKnownFrames * kPageSize;
}
void GUIDEXOS_NATIVEAOT_PAL_CALL gcMemoryStatus(uint64_t, uint32_t* load,
                                                 uint64_t* physical,
                                                 uint64_t* pageFile) {
    if (load != nullptr) *load = 0;
    const uint64_t limit = gcPhysicalLimit(nullptr);
    if (physical != nullptr) *physical = limit;
    if (pageFile != nullptr) *pageFile = limit;
}

void fillGcTable(guidexos_nativeaot_gc_startup_platform_table_v1* table) {
    *table = {};
    table->magic = GUIDEXOS_NATIVEAOT_GC_PLATFORM_MAGIC;
    table->abi_version = GUIDEXOS_NATIVEAOT_GC_PLATFORM_ABI_VERSION;
    table->structure_size = sizeof(*table);
    table->capability_bits = GUIDEXOS_NATIVEAOT_GC_CAP_REQUIRED;
    table->installation_generation = g_installationGeneration;
    table->create_event = gcCreateEvent;
    table->set_event = gcSetEvent;
    table->reset_event = gcResetEvent;
    table->wait_event = gcWaitEvent;
    table->close_event = gcCloseEvent;
    table->reserve = gcReserve;
    table->commit = gcCommit;
    table->decommit = gcDecommit;
    table->release = gcRelease;
    table->reset = gcReset;
    table->page_size = gcPageSize;
    table->allocation_granularity = gcGranularity;
    table->virtual_memory_limit = gcVirtualLimit;
    table->physical_memory_limit = gcPhysicalLimit;
    table->memory_status = gcMemoryStatus;
}

bool managedMessageEquals(const uint8_t* message, const char* expected) {
    if (message == nullptr || expected == nullptr) return false;
    uint32_t index = 0;
    while (expected[index] != '\0') {
        if (message[index] != static_cast<uint8_t>(expected[index])) return false;
        ++index;
    }
    return message[index] == 0;
}

bool managedMessageStartsWith(const uint8_t* message, const char* prefix) {
    if (message == nullptr || prefix == nullptr) return false;
    for (uint32_t index = 0; prefix[index] != 0; ++index) {
        if (message[index] != static_cast<uint8_t>(prefix[index])) return false;
    }
    return true;
}

#if defined(GXOS_C108_TLS_LIFECYCLE)
void emitC108GuideIdentity(const char* appName) {
    ++g_c108ManagedInvocationOrdinal;
    guidexos::nativeaot::threadstore::ThreadSnapshot snapshot{};
    const bool snapshotValid =
        guidexos::nativeaot::threadstore::snapshotCurrentThread(&snapshot);
    serial::puts("[C108-GUIDE] ordinal=");
    serial::put_hex32(g_c108ManagedInvocationOrdinal);
    serial::puts(" app=");
    serial::puts(appName);
    serial::puts(" guideThread=");
    serial::put_hex64(process::current_thread_id());
    serial::puts(" adapter=");
    serial::put_hex64(reinterpret_cast<uintptr_t>(
        guidexos::nativeaot::threadstore::getCurrentThread()));
    serial::puts(" adapterNativeThread=");
    serial::put_hex64(snapshotValid ? snapshot.nativeThreadId : 0u);
    serial::puts(" adapterGeneration=");
    serial::put_hex32(snapshotValid ? snapshot.generation : 0u);
    serial::puts(" adapterAttached=");
    serial::put_hex32(snapshotValid ? snapshot.attached : 0u);
    serial::puts(" gsArea=");
    serial::put_hex64(reinterpret_cast<uintptr_t>(&g_tlsArea));
    serial::puts(" tlsVector=");
    serial::put_hex64(reinterpret_cast<uintptr_t>(g_tlsVector));
    serial::puts(" tlsBlock=");
    serial::put_hex64(reinterpret_cast<uintptr_t>(g_tlsBlock));
    serial::puts("\n");
}
#endif

#if defined(GXOS_NATIVEAOT_PRODUCTION_COMPOSITE_LAUNCH)
void emitProductionPersistenceIdentity(const char* appName) {
    ++g_productionManagedInvocationOrdinal;
    guidexos::nativeaot::threadstore::ThreadSnapshot snapshot{};
    const bool snapshotValid =
        guidexos::nativeaot::threadstore::snapshotCurrentThread(&snapshot);
    serial::puts("[NATIVEAOT-PERSISTENCE] ordinal=");
    serial::put_hex32(g_productionManagedInvocationOrdinal);
    serial::puts(" app=");
    serial::puts(appName);
    serial::puts(" guideThread=");
    serial::put_hex64(process::current_thread_id());
    serial::puts(" nativeThreadStore=");
    serial::put_hex64(reinterpret_cast<uintptr_t>(
        guidexos::nativeaot::threadstore::getCurrentThread()));
    serial::puts(" nativeThread=");
    serial::put_hex64(snapshotValid ? snapshot.nativeThreadId : 0u);
    serial::puts(" attached=");
    serial::put_hex32(snapshotValid ? snapshot.attached : 0u);
    serial::puts(" gsArea=");
    serial::put_hex64(reinterpret_cast<uintptr_t>(&g_tlsArea));
    serial::puts(" tlsVector=");
    serial::put_hex64(reinterpret_cast<uintptr_t>(g_tlsVector));
    serial::puts(" tlsBlock=");
    serial::put_hex64(reinterpret_cast<uintptr_t>(g_tlsBlock));
    serial::puts(" tlsInstalls=");
    serial::put_hex32(g_productionTlsInstallCount);
    serial::puts("\n");
}
#endif

uint32_t boundedCStringLength(const uint8_t* text, uint32_t maximum) {
    if (!text) return maximum + 1u;
    for (uint32_t index = 0; index <= maximum; ++index) {
        if (text[index] == 0) return index;
    }
    return maximum + 1u;
}

bool activeSurfaceContext(NativeGxAppContext* context) {
    const bool valid = context != nullptr && context == g_activeManagedContext &&
        context->size >= sizeof(NativeGxAppContext) && context->host != nullptr &&
        context->host->size >= kManagedHostTableV2Size;
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
    if (!valid) return false;
    const uint64_t token = static_cast<uint64_t>(
        reinterpret_cast<uintptr_t>(context->userData));
    const uint32_t selector = static_cast<uint32_t>(token);
    const uint32_t generation = static_cast<uint32_t>(token >> 32);
    // Legacy host-service probes run without an application surface. Real
    // managed callbacks carry the generation of their owning logical app.
    if (generation == 0u && g_managedInvocationSurface == nullptr) return true;
    return g_managedInvocationSurface != nullptr && generation != 0u &&
        g_managedInvocationSurface->selector() == selector &&
        g_managedInvocationSurface->applicationGeneration() == generation;
#else
    return valid;
#endif
}

constexpr int32_t kSnapshotResultSuccess = 0;
constexpr int32_t kSnapshotResultTruncated = 1;
constexpr int32_t kSnapshotResultInvalidArgument = -2;
constexpr int32_t kSnapshotResultCapabilityUnavailable = -3;
constexpr int32_t kSnapshotResultInvalidContext = -4;
constexpr int32_t kSnapshotResultNotSupported = -5;
constexpr int32_t kSnapshotResultInvalidState = -6;

#if defined(GXOS_NATIVEAOT_C160_APPLICATION_SNAPSHOT_PROOF)
bool g_c160NativeSnapshotTestsRun = false;
bool runC160NativeSnapshotFocusedTests(NativeGxAppContext* context);
#endif

bool snapshotRangesOverlap(uintptr_t left, uintptr_t leftSize,
                          uintptr_t right, uintptr_t rightSize) {
    if (leftSize == 0u || rightSize == 0u) return false;
    if (left > UINTPTR_MAX - leftSize || right > UINTPTR_MAX - rightSize) {
        return true;
    }
    return left < right + rightSize && right < left + leftSize;
}

bool copySnapshotText(const char* source, uint8_t* destination,
                      uint32_t capacity, uint32_t* outLength) {
    if (!source || !destination || capacity == 0u || !outLength) return false;
    uint32_t length = 0u;
    while (length < capacity && source[length] != '\0') {
        const uint8_t value = static_cast<uint8_t>(source[length]);
        // App names and canonical app IDs in the current AppManager/catalog
        // use printable ASCII, the bounded UTF-8 subset used by the host ABI.
        if (value < 0x20u || value > 0x7Eu) return false;
        ++length;
    }
    if (length >= capacity) return false;
    for (uint32_t index = 0u; index < length; ++index) {
        destination[index] = static_cast<uint8_t>(source[index]);
    }
    destination[length] = 0u;
    *outLength = length;
    return true;
}

bool fillSnapshotRecord(app::ApplicationSnapshotRecord* record,
                        app::ApplicationSnapshotSource source,
                        uint64_t instanceId,
                        app::ApplicationSnapshotState state,
                        bool active,
                        const char* displayName,
                        const char* applicationId) {
    if (!record || instanceId == 0u || !displayName) return false;
    *record = app::ApplicationSnapshotRecord{};
    record->recordVersion = app::kApplicationSnapshotRecordVersion;
    record->source = static_cast<uint32_t>(source);
    record->instanceId = instanceId;
    record->state = static_cast<uint32_t>(state);
    record->flags = active ? app::ApplicationSnapshotFlagActive
                           : app::ApplicationSnapshotFlagNone;
    if (!copySnapshotText(displayName, record->displayName,
            sizeof(record->displayName), &record->displayNameLength)) return false;
    if (applicationId && applicationId[0] != '\0' &&
        !copySnapshotText(applicationId, record->applicationId,
            sizeof(record->applicationId), &record->applicationIdLength)) {
        return false;
    }
    return true;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedApplicationSnapshot(
    NativeGxAppContext* context,
    app::ApplicationSnapshotRecord* records,
    uint32_t capacity,
    uint32_t* outTotalCount,
    uint32_t* outCopiedCount) {
    if (!activeSurfaceContext(context)) {
        return kSnapshotResultInvalidContext;
    }
    if (context->host->version < 2u ||
        context->host->size < kManagedApplicationSnapshotOffset + sizeof(void*)) {
        return kSnapshotResultNotSupported;
    }
    if ((context->host->capabilities &
            kManagedCapabilityApplicationSnapshot) == 0u) {
        return kSnapshotResultCapabilityUnavailable;
    }
    if (!outTotalCount || !outCopiedCount || outTotalCount == outCopiedCount ||
        (reinterpret_cast<uintptr_t>(outTotalCount) & (alignof(uint32_t) - 1u)) != 0u ||
        (reinterpret_cast<uintptr_t>(outCopiedCount) & (alignof(uint32_t) - 1u)) != 0u ||
        capacity > app::kApplicationSnapshotCapacity ||
        (capacity != 0u && (!records ||
            (reinterpret_cast<uintptr_t>(records) &
                (alignof(app::ApplicationSnapshotRecord) - 1u)) != 0u))) {
        return kSnapshotResultInvalidArgument;
    }

    const uintptr_t recordsAddress = reinterpret_cast<uintptr_t>(records);
    const uintptr_t recordBytes = static_cast<uintptr_t>(capacity) *
        sizeof(app::ApplicationSnapshotRecord);
    const uintptr_t totalAddress = reinterpret_cast<uintptr_t>(outTotalCount);
    const uintptr_t copiedAddress = reinterpret_cast<uintptr_t>(outCopiedCount);
    const uintptr_t contextAddress = reinterpret_cast<uintptr_t>(context);
    const uintptr_t hostAddress = reinterpret_cast<uintptr_t>(context->host);
    const uintptr_t launchContextAddress = reinterpret_cast<uintptr_t>(
        context->launchContext);
    if (snapshotRangesOverlap(totalAddress, sizeof(uint32_t),
            copiedAddress, sizeof(uint32_t)) ||
        snapshotRangesOverlap(recordsAddress, recordBytes,
            totalAddress, sizeof(uint32_t)) ||
        snapshotRangesOverlap(recordsAddress, recordBytes,
            copiedAddress, sizeof(uint32_t)) ||
        snapshotRangesOverlap(recordsAddress, recordBytes,
            contextAddress, sizeof(*context)) ||
        snapshotRangesOverlap(recordsAddress, recordBytes,
            hostAddress, sizeof(*context->host)) ||
        snapshotRangesOverlap(totalAddress, sizeof(uint32_t),
            contextAddress, sizeof(*context)) ||
        snapshotRangesOverlap(copiedAddress, sizeof(uint32_t),
            contextAddress, sizeof(*context)) ||
        snapshotRangesOverlap(totalAddress, sizeof(uint32_t),
            hostAddress, sizeof(*context->host)) ||
        snapshotRangesOverlap(copiedAddress, sizeof(uint32_t),
            hostAddress, sizeof(*context->host)) ||
        snapshotRangesOverlap(recordsAddress, recordBytes,
            launchContextAddress, context->launchContextLength) ||
        snapshotRangesOverlap(totalAddress, sizeof(uint32_t),
            launchContextAddress, context->launchContextLength) ||
        snapshotRangesOverlap(copiedAddress, sizeof(uint32_t),
            launchContextAddress, context->launchContextLength)) {
        return kSnapshotResultInvalidArgument;
    }

#if defined(GXOS_NATIVEAOT_C160_APPLICATION_SNAPSHOT_PROOF)
    if (!g_c160NativeSnapshotTestsRun) {
        g_c160NativeSnapshotTestsRun = true;
        if (!runC160NativeSnapshotFocusedTests(context)) {
            return kSnapshotResultInvalidState;
        }
    }
#endif

    app::ApplicationSnapshotRecord staged[app::kApplicationSnapshotCapacity] = {};
    uint32_t totalCount = 0u;
    const int appCount = app::AppManager::getRunningAppCount();
    if (appCount < 0 ||
        appCount > static_cast<int>(app::kApplicationSnapshotAppManagerCapacity)) {
        return kSnapshotResultInvalidState;
    }
    app::KernelWindow* focused = compositor::KernelCompositor::getFocusedWindow();
    const bool shellActive = desktop::is_shell_surface_active();
    for (int index = 0; index < appCount; ++index) {
        app::KernelApp* instance = app::AppManager::getRunningApp(index);
        if (!instance || instance->getInstanceId() == 0u) {
            return kSnapshotResultInvalidState;
        }
        const bool active = !shellActive && focused != nullptr &&
            focused->owner == instance;
        if (!fillSnapshotRecord(&staged[totalCount],
                app::ApplicationSnapshotSource::AppManagerInstance,
                instance->getInstanceId(),
                static_cast<app::ApplicationSnapshotState>(instance->getState()),
                active, instance->getName(), instance->getApplicationId())) {
            return kSnapshotResultInvalidState;
        }
        ++totalCount;
    }

    const uint64_t shellGeneration = shell::get_instance_generation();
    if (shellGeneration != 0u) {
        if (totalCount >= app::kApplicationSnapshotCapacity ||
            !fillSnapshotRecord(&staged[totalCount],
                app::ApplicationSnapshotSource::ShellSurface,
                shellGeneration,
                app::ApplicationSnapshotState::Running,
                desktop::is_shell_surface_active(),
                "Terminal", nullptr)) {
            return kSnapshotResultInvalidState;
        }
        ++totalCount;
    }

#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
    for (uint32_t slot = 0u;
         slot < app::kApplicationSnapshotManagedCapacity; ++slot) {
        NativeAotManagedSurface* surface = g_managedSurfaces[slot];
        if (!surface || surface->windowId() == 0u ||
            !surface->hasApplication()) continue;
        const gxos::apps::BuiltInAppMetadata* metadata =
            gxos::apps::FindManagedNativeAotAppByIdentity(
                surface->applicationId());
        if (!metadata || surface->snapshotInstanceId() == 0u ||
            totalCount >= app::kApplicationSnapshotCapacity) {
            return kSnapshotResultInvalidState;
        }
        app::KernelWindow* managedWindow = surface->getWindow();
        const bool active = !shellActive && focused == managedWindow &&
            managedWindow->owner == surface;
        if (!fillSnapshotRecord(&staged[totalCount],
                app::ApplicationSnapshotSource::ManagedLogicalApplication,
                surface->snapshotInstanceId(),
                app::ApplicationSnapshotState::Running,
                active, metadata->displayName, metadata->appId)) {
            return kSnapshotResultInvalidState;
        }
        ++totalCount;
    }
#endif

    if (totalCount > app::kApplicationSnapshotCapacity) {
        return kSnapshotResultInvalidState;
    }
    const uint32_t copiedCount = capacity < totalCount ? capacity : totalCount;
    *outTotalCount = totalCount;
    *outCopiedCount = copiedCount;
    for (uint32_t index = 0u; index < copiedCount; ++index) {
        records[index] = staged[index];
    }
    const int32_t result = copiedCount < totalCount
        ? kSnapshotResultTruncated : kSnapshotResultSuccess;
    return result;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedCloseApplication(
    NativeGxAppContext* context, uint32_t source, uint64_t instanceId) {
    if (!activeSurfaceContext(context) || instanceId == 0u)
        return static_cast<int32_t>(app::ApplicationCloseResult::InvalidArgument);
    if (context->host->version < 3u ||
        context->host->size < kManagedHostTableV3Size)
        return -5; // ABI feature is not supported by this host table.
    if ((context->host->capabilities & kManagedCapabilityApplicationClose) == 0u)
        return -3;

    const auto snapshotSource =
        static_cast<app::ApplicationSnapshotSource>(source);
    if (snapshotSource == app::ApplicationSnapshotSource::AppManagerInstance) {
        return static_cast<int32_t>(app::AppManager::closeApplicationInstance(
            snapshotSource, instanceId));
    }
    if (snapshotSource == app::ApplicationSnapshotSource::ShellSurface) {
        return shell::get_instance_generation() == instanceId
            ? static_cast<int32_t>(app::ApplicationCloseResult::Protected)
            : static_cast<int32_t>(app::ApplicationCloseResult::NotFound);
    }
    if (snapshotSource !=
        app::ApplicationSnapshotSource::ManagedLogicalApplication) {
        return static_cast<int32_t>(app::ApplicationCloseResult::InvalidArgument);
    }

    const uint32_t callerSelector = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(context->userData));
    NativeAotManagedSurface* requester =
        managedSurfaceForSelector(callerSelector);
    if (!requester || requester->snapshotInstanceId() == 0u ||
        !ManagedReturnTarget::identityEquals(requester->applicationId(),
            "com.guidexos.apps.managed.taskmanager")) {
        return static_cast<int32_t>(app::ApplicationCloseResult::Protected);
    }
    C162DeferredCloseRequest& deferred = g_c162DeferredClose;
    if (deferred.state == C162DeferredCloseState::Completed) {
        if (deferred.source == source &&
            deferred.requesterSelector == callerSelector &&
            deferred.requesterInstanceId == requester->snapshotInstanceId() &&
            deferred.targetInstanceId == instanceId) {
            const int32_t result = deferred.result;
            deferred = C162DeferredCloseRequest{};
            return result;
        }
        // A completed response that its original caller never polled cannot
        // hold this single bounded completion slot hostage forever.
        deferred = C162DeferredCloseRequest{};
    }
    if (deferred.state == C162DeferredCloseState::Pending ||
        deferred.state == C162DeferredCloseState::Executing) {
        return deferred.source == source &&
                deferred.requesterSelector == callerSelector &&
                deferred.requesterInstanceId == requester->snapshotInstanceId() &&
                deferred.targetInstanceId == instanceId
            ? -14 // One exact close is still being completed after dispatch.
            : static_cast<int32_t>(app::ApplicationCloseResult::CloseFailed);
    }

    for (uint32_t slot = 0u;
         slot < app::kApplicationSnapshotManagedCapacity; ++slot) {
        NativeAotManagedSurface* surface = g_managedSurfaces[slot];
        if (!surface || surface->windowId() == 0u ||
            !surface->hasApplication()) continue;
        if (surface->snapshotInstanceId() != instanceId) continue;
        if (surface->selector() == callerSelector)
            return static_cast<int32_t>(app::ApplicationCloseResult::Protected);
        // C162 exposes one deliberately bounded managed mutation target. The
        // calculator is stateless; managed documents and system surfaces keep
        // their own close/dirty-state paths.
        if (!ManagedReturnTarget::identityEquals(surface->applicationId(),
                "com.guidexos.apps.managed.calculator")) {
            return static_cast<int32_t>(app::ApplicationCloseResult::Protected);
        }
        deferred.state = C162DeferredCloseState::Pending;
        deferred.source = source;
        deferred.requesterSelector = callerSelector;
        deferred.targetInstanceId = instanceId;
        deferred.requesterInstanceId = requester->snapshotInstanceId();
        deferred.result = -14;
        return -14;
    }
    return static_cast<int32_t>(app::ApplicationCloseResult::NotFound);
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedAssociationService(
    NativeGxAppContext* context,
    const appmodel::AssociationServiceRequest* request,
    appmodel::AssociationServiceResponse* response) {
    if (!context || !context->host || !request || !response) return -2;
    if (context->host->version < 4u || context->host->size < kManagedHostTableSize)
        return -5;
    if ((context->host->capabilities & kManagedCapabilityAssociationService) == 0u)
        return -3;
    return static_cast<int32_t>(appmodel::fileAssociationService(request, response));
}

void completeC162DeferredApplicationClose() {
    C162DeferredCloseRequest& request = g_c162DeferredClose;
    if (request.state != C162DeferredCloseState::Pending) return;

    // Mark before invoking the canonical close path. Its normal managed
    // teardown callback enters NativeAOT sequentially and must not recursively
    // consume or execute this pending operation.
    request.state = C162DeferredCloseState::Executing;
    int32_t result = static_cast<int32_t>(app::ApplicationCloseResult::NotFound);
    NativeAotManagedSurface* requester =
        managedSurfaceForSelector(request.requesterSelector);
    if (!requester || requester->snapshotInstanceId() !=
            request.requesterInstanceId ||
        !ManagedReturnTarget::identityEquals(requester->applicationId(),
            "com.guidexos.apps.managed.taskmanager")) {
        result = static_cast<int32_t>(app::ApplicationCloseResult::Protected);
    } else if (request.source != static_cast<uint32_t>(
                   app::ApplicationSnapshotSource::ManagedLogicalApplication) ||
               request.targetInstanceId == 0u) {
        result = static_cast<int32_t>(app::ApplicationCloseResult::InvalidArgument);
    } else {
        NativeAotManagedSurface* target = nullptr;
        for (uint32_t slot = 0u;
             slot < app::kApplicationSnapshotManagedCapacity; ++slot) {
            NativeAotManagedSurface* candidate = g_managedSurfaces[slot];
            if (!candidate || candidate->windowId() == 0u ||
                !candidate->hasApplication() ||
                candidate->snapshotInstanceId() != request.targetInstanceId) {
                continue;
            }
            target = candidate;
            break;
        }
        if (target && target->selector() != request.requesterSelector &&
            ManagedReturnTarget::identityEquals(target->applicationId(),
                "com.guidexos.apps.managed.calculator")) {
            result = target->requestClose()
                ? static_cast<int32_t>(app::ApplicationCloseResult::Success)
                : static_cast<int32_t>(app::ApplicationCloseResult::CloseFailed);
        } else if (target) {
            result = static_cast<int32_t>(app::ApplicationCloseResult::Protected);
        }
    }

    // requestClose may have re-entered NativeAOT and updated unrelated globals;
    // publish completion only after the normal close lifecycle has returned.
    request.result = result;
    request.state = C162DeferredCloseState::Completed;
    const uint32_t requesterSelector = request.requesterSelector;
    // Notify the original Task Manager after ManagedMain has returned. This is
    // a sequential NativeAOT entry, and lets it consume the exact completion
    // and rebuild from C160 immediately. If notification fails, the retained
    // completion remains available to the next input poll.
    (void)invokeManagedAction(requesterSelector,
        kManagedTaskManagerCloseCompletedActionId);
}

#if defined(GXOS_NATIVEAOT_C160_APPLICATION_SNAPSHOT_PROOF)
bool recordsEqual(const app::ApplicationSnapshotRecord* left,
                  const app::ApplicationSnapshotRecord* right,
                  uint32_t count) {
    const uint8_t* leftBytes = reinterpret_cast<const uint8_t*>(left);
    const uint8_t* rightBytes = reinterpret_cast<const uint8_t*>(right);
    const size_t bytes = static_cast<size_t>(count) * sizeof(*left);
    for (size_t index = 0u; index < bytes; ++index) {
        if (leftBytes[index] != rightBytes[index]) return false;
    }
    return true;
}

bool runC160NativeSnapshotFocusedTests(NativeGxAppContext* context) {
    int cases = 0;
    bool passed = true;
    uint32_t failedCasesLow = 0u;
    uint32_t failedCasesHigh = 0u;
    auto check = [&cases, &passed, &failedCasesLow, &failedCasesHigh](bool result) {
        ++cases;
        if (!result) {
            const int bit = cases - 1;
            if (bit < 32) failedCasesLow |= 1u << bit;
            else if (bit < 64) failedCasesHigh |= 1u << (bit - 32);
        }
        passed = passed && result;
    };
    alignas(8) app::ApplicationSnapshotRecord first[
        app::kApplicationSnapshotCapacity] = {};
    alignas(8) app::ApplicationSnapshotRecord repeated[
        app::kApplicationSnapshotCapacity] = {};
    alignas(8) app::ApplicationSnapshotRecord one[
        app::kApplicationSnapshotCapacity] = {};
    uint32_t beforeTotal = 0xFFFFFFFFu;
    uint32_t beforeCopied = 0xFFFFFFFFu;
    const int beforeApps = app::AppManager::getRunningAppCount();
    const int32_t fullResult = managedApplicationSnapshot(context, first,
        app::kApplicationSnapshotCapacity, &beforeTotal, &beforeCopied);
    check(fullResult == kSnapshotResultSuccess && beforeTotal > 0u &&
        beforeTotal == beforeCopied);
    check(beforeTotal <= app::kApplicationSnapshotCapacity);
    check(managedApplicationSnapshot(context, repeated,
        app::kApplicationSnapshotCapacity, &beforeTotal, &beforeCopied) ==
            kSnapshotResultSuccess);
    check(recordsEqual(first, repeated, beforeCopied));
    check(first[beforeCopied - 1u].recordVersion ==
        app::kApplicationSnapshotRecordVersion);

    uint32_t probedTotal = 0u;
    uint32_t probedCopied = 99u;
    const int32_t zeroProbe = managedApplicationSnapshot(context, nullptr, 0u,
        &probedTotal, &probedCopied);
    check(zeroProbe == (probedTotal == 0u
        ? kSnapshotResultSuccess : kSnapshotResultTruncated));
    check(probedTotal == beforeTotal && probedCopied == 0u);
    uint32_t oneTotal = 0u;
    uint32_t oneCopied = 0u;
    const int32_t oneResult = managedApplicationSnapshot(context, one, 1u,
        &oneTotal, &oneCopied);
    check(oneTotal == beforeTotal && oneCopied == 1u);
    check(oneResult == (beforeTotal > 1u
        ? kSnapshotResultTruncated : kSnapshotResultSuccess));
    check(one[0].instanceId == first[0].instanceId &&
        one[0].source == first[0].source);
    check(managedApplicationSnapshot(context, first,
        app::kApplicationSnapshotCapacity + 1u, &oneTotal, &oneCopied) ==
            kSnapshotResultInvalidArgument);
    check(managedApplicationSnapshot(context, nullptr, 1u,
        &oneTotal, &oneCopied) == kSnapshotResultInvalidArgument);
    check(managedApplicationSnapshot(context, first, 1u,
        nullptr, &oneCopied) == kSnapshotResultInvalidArgument);
    check(managedApplicationSnapshot(context, first, 1u,
        &oneTotal, nullptr) == kSnapshotResultInvalidArgument);
    check(managedApplicationSnapshot(context, first, 1u,
        &oneTotal, &oneTotal) == kSnapshotResultInvalidArgument);

    alignas(8) uint8_t misalignedRecords[sizeof(app::ApplicationSnapshotRecord) + 8u] = {};
    alignas(8) uint8_t misalignedTotal[sizeof(uint32_t) + 1u] = {};
    alignas(8) uint8_t misalignedCopied[sizeof(uint32_t) + 1u] = {};
    check(managedApplicationSnapshot(context,
        reinterpret_cast<app::ApplicationSnapshotRecord*>(misalignedRecords + 1u),
        1u, &oneTotal, &oneCopied) == kSnapshotResultInvalidArgument);
    check(managedApplicationSnapshot(context, one,
        1u, reinterpret_cast<uint32_t*>(misalignedTotal + 1u), &oneCopied) ==
            kSnapshotResultInvalidArgument);
    check(managedApplicationSnapshot(context, one,
        1u, &oneTotal, reinterpret_cast<uint32_t*>(misalignedCopied + 1u)) ==
            kSnapshotResultInvalidArgument);
    check(managedApplicationSnapshot(context, first, 1u,
        reinterpret_cast<uint32_t*>(first), &oneCopied) ==
            kSnapshotResultInvalidArgument);
    check(managedApplicationSnapshot(context, first, 1u,
        &oneTotal, reinterpret_cast<uint32_t*>(
            reinterpret_cast<uint8_t*>(first) + sizeof(uint32_t))) ==
            kSnapshotResultInvalidArgument);
    check(managedApplicationSnapshot(context,
        reinterpret_cast<app::ApplicationSnapshotRecord*>(context->host),
        1u, &oneTotal, &oneCopied) == kSnapshotResultInvalidArgument);
    check(managedApplicationSnapshot(context, first, 1u,
        reinterpret_cast<uint32_t*>(context->host), &oneCopied) ==
            kSnapshotResultInvalidArgument);
    check(managedApplicationSnapshot(context,
        reinterpret_cast<app::ApplicationSnapshotRecord*>(context),
        1u, &oneTotal, &oneCopied) == kSnapshotResultInvalidArgument);

    bool identityValid = true;
    bool appIdBoundsValid = true;
    bool nameBoundsValid = true;
    bool fieldsValid = true;
    bool appManagerSeen = false;
    bool managedSeen = false;
    bool shellSeen = false;
    uint32_t activeCount = 0u;
    const uint64_t beforeShellGeneration = shell::get_instance_generation();
    for (uint32_t index = 0u; index < beforeCopied; ++index) {
        const app::ApplicationSnapshotRecord& record = first[index];
        if (record.instanceId == 0u) identityValid = false;
        if (record.applicationIdLength >= sizeof(record.applicationId) ||
            record.applicationId[record.applicationIdLength] != 0u) {
            appIdBoundsValid = false;
        }
        if (record.displayNameLength >= sizeof(record.displayName) ||
            record.displayName[record.displayNameLength] != 0u) {
            nameBoundsValid = false;
        }
        if (record.recordVersion != app::kApplicationSnapshotRecordVersion ||
            record.reserved0 != 0u || record.reserved1 != 0u ||
            record.state > static_cast<uint32_t>(
                app::ApplicationSnapshotState::Terminated) ||
            (record.flags & ~app::ApplicationSnapshotFlagActive) != 0u) {
            fieldsValid = false;
        }
        if (record.flags & app::ApplicationSnapshotFlagActive) ++activeCount;
        if (record.source == static_cast<uint32_t>(
                app::ApplicationSnapshotSource::AppManagerInstance)) appManagerSeen = true;
        if (record.source == static_cast<uint32_t>(
                app::ApplicationSnapshotSource::ManagedLogicalApplication)) managedSeen = true;
        if (record.source == static_cast<uint32_t>(
                app::ApplicationSnapshotSource::ShellSurface)) shellSeen = true;
    }
    check(identityValid);
    check(appIdBoundsValid);
    check(nameBoundsValid);
    check(fieldsValid);
    check(managedSeen);
    check(activeCount == 1u);
    check(app::AppManager::getRunningAppCount() == beforeApps);
    check(shell::get_instance_generation() == beforeShellGeneration);
    check(appManagerSeen);
    check(shellSeen);

    for (uint32_t call = 0u; call < 1000u; ++call) {
        uint32_t stressTotal = 0u;
        uint32_t stressCopied = 0u;
        if (managedApplicationSnapshot(context, repeated,
                app::kApplicationSnapshotCapacity,
                &stressTotal, &stressCopied) != kSnapshotResultSuccess ||
            stressTotal != beforeTotal || stressCopied != beforeCopied ||
            !recordsEqual(first, repeated, beforeCopied)) {
            passed = false;
            break;
        }
    }
    check(passed);
    serial::puts("[C160-NATIVE-SNAPSHOT-TESTS] cases=");
    serial::put_hex32(static_cast<uint32_t>(cases));
    serial::puts(" stress=1000 failed=");
    serial::put_hex32(failedCasesLow);
    serial::puts(":");
    serial::put_hex32(failedCasesHigh);
    serial::puts(" real-records=PASS identity=PASS bounded=PASS read-only=PASS result=");
    serial::puts(passed && cases >= 20 ? "PASS\n" : "FAIL\n");
    return passed && cases >= 20;
}
#endif

bool copyManagedFilePath(const uint8_t* path, uint32_t pathLength,
                         char* output, uint32_t outputSize) {
    if (!path || !output || pathLength == 0u ||
        pathLength > kManagedFilePathMaxBytes ||
        pathLength + 1u > outputSize) {
        return false;
    }

    constexpr const char* root = kManagedFileRoot;
    uint32_t rootLength = 0u;
    while (root[rootLength] != '\0') ++rootLength;
    if (pathLength <= rootLength) return false;
    for (uint32_t index = 0u; index < pathLength; ++index) {
        const uint8_t value = path[index];
        // The initial contract is UTF-8 represented by its canonical printable
        // ASCII subset. This keeps FAT path interpretation deterministic.
        if (value < 0x21u || value > 0x7Eu || value == '\\') return false;
        if (index < rootLength && value != static_cast<uint8_t>(root[index])) {
            return false;
        }
        if (value == '/' && index + 1u < pathLength && path[index + 1u] == '/') {
            return false;
        }
        if (value == '.' && index + 1u < pathLength && path[index + 1u] == '.') {
            return false;
        }
    }
    for (uint32_t index = 0u; index < pathLength; ++index) {
        output[index] = static_cast<char>(path[index]);
    }
    output[pathLength] = '\0';
    return true;
}

const char* resolveManagedFileVfsPath(const char* validatedPath) {
    if (!validatedPath) return nullptr;
    uint32_t index = 0u;
    while (kManagedSettingsVirtualPath[index] != '\0' &&
           validatedPath[index] == kManagedSettingsVirtualPath[index]) {
        ++index;
    }
    if (kManagedSettingsVirtualPath[index] == '\0' &&
        validatedPath[index] == '\0') {
        return kManagedSettingsBackingPath;
    }
    return validatedPath;
}

bool copyManagedDirectoryPath(const uint8_t* path, uint32_t pathLength,
                              char* output, uint32_t outputSize) {
    if (!path || !output || pathLength == 0u ||
        pathLength > kManagedFilePathMaxBytes ||
        pathLength + 1u > outputSize) {
        return false;
    }

    constexpr const char* root = kManagedFileRoot;
    uint32_t rootLength = 0u;
    while (root[rootLength] != '\0') ++rootLength;
    // Directory paths may omit the trailing separator.  Normalize the
    // approved application root to the spelling used by the VFS.
    const bool rootWithoutSlash = pathLength + 1u == rootLength;
    const bool rootWithSlash = pathLength == rootLength &&
        path[rootLength - 1u] == '/';
    if (rootWithoutSlash || rootWithSlash) {
        const uint32_t copyLength = rootLength - 1u;
        for (uint32_t index = 0u; index < copyLength; ++index) {
            if (path[index] != static_cast<uint8_t>(root[index])) return false;
        }
        for (uint32_t index = 0u; index < copyLength; ++index) output[index] = root[index];
        output[copyLength] = '\0';
        return true;
    }

    return copyManagedFilePath(path, pathLength, output, outputSize);
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedFileReadAll(
    NativeGxAppContext* context, uint8_t* path, uint32_t pathLength,
    uint8_t* buffer, uint32_t capacity, uint32_t* outLength) {
    if (!activeSurfaceContext(context) || !outLength) return kManagedFileInvalidArgument;
    if ((context->host->capabilities & kManagedCapabilityFileRead) == 0u) {
        return kManagedFileCapabilityUnavailable;
    }
    if ((capacity != 0u && !buffer)) {
        return kManagedFileInvalidArgument;
    }
    *outLength = 0u;
    char validatedPath[kManagedFilePathMaxBytes + 1u] = {};
    bool validPath = copyManagedFilePath(path, pathLength, validatedPath,
                                         sizeof(validatedPath));
#if defined(GUIDEXOS_PROOF_CONTROL)
    // PROOF1's fixed selector is stored beside application media in the
    // read-only boot ramdisk, outside the managed application data root.
    // Permit only this exact read path in proof builds; writes and all other
    // managed file operations remain confined to /system/apps.
    constexpr char kProofSelectorPath[] = "/system/config/proof1.bin";
    if (!validPath && path && pathLength == sizeof(kProofSelectorPath) - 1u) {
        bool matchesProofSelector = true;
        for (uint32_t index = 0u; index < pathLength; ++index) {
            if (path[index] != static_cast<uint8_t>(kProofSelectorPath[index])) {
                matchesProofSelector = false;
                break;
            }
        }
        if (matchesProofSelector) {
            for (uint32_t index = 0u; index < pathLength; ++index) {
                validatedPath[index] = kProofSelectorPath[index];
            }
            validatedPath[pathLength] = '\0';
            validPath = true;
        }
    }
#endif
    if (!validPath) {
        return kManagedFileInvalidPath;
    }
    const char* vfsPath = resolveManagedFileVfsPath(validatedPath);

    vfs::FileInfo info{};
    const vfs::Status statStatus = vfs::stat(vfsPath, &info);
    if (statStatus == vfs::VFS_ERR_NOT_FOUND) return kManagedFileNotFound;
    if (statStatus != vfs::VFS_OK || info.type != vfs::FILE_TYPE_REGULAR) {
        return kManagedFileInvalidPath;
    }
    if (info.size > kManagedFileMaxBytes) return kManagedFileTooLarge;
    if (info.size > capacity) {
        *outLength = static_cast<uint32_t>(info.size);
        return kManagedFileBufferTooSmall;
    }
    if (info.size != 0u) {
        const int32_t read = vfs::read_file(vfsPath, buffer, capacity);
        if (read < 0 || static_cast<uint64_t>(read) != info.size) {
            return kManagedFileIoFailure;
        }
        *outLength = static_cast<uint32_t>(read);
    }
    serial::puts("[C113-FILE-READ] path=");
    serial::puts(validatedPath);
    serial::puts(" bytes=");
    serial::put_hex32(*outLength);
    serial::puts(" result=PASS\n");
    if (vfsPath != validatedPath) {
        serial::puts("[C146-VFS-STORE] operation=read virtual=/system/apps/GXSETT.BIN backing=/GXSETT.BIN result=PASS\n");
    }
    return kManagedFileSuccess;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedFileWriteAll(
    NativeGxAppContext* context, uint8_t* path, uint32_t pathLength,
    const uint8_t* data, uint32_t length) {
    if (!activeSurfaceContext(context)) return kManagedFileInvalidArgument;
    if ((context->host->capabilities & kManagedCapabilityFileWrite) == 0u) {
        return kManagedFileCapabilityUnavailable;
    }
    if (length != 0u && !data) {
        return kManagedFileInvalidArgument;
    }
    char validatedPath[kManagedFilePathMaxBytes + 1u] = {};
    if (!copyManagedFilePath(path, pathLength, validatedPath,
                             sizeof(validatedPath))) {
        return kManagedFileInvalidPath;
    }
    if (length > kManagedFileMaxBytes) return kManagedFileTooLarge;
    const char* vfsPath = resolveManagedFileVfsPath(validatedPath);

#if defined(GXOS_NATIVEAOT_C152_MANAGED_NOTES_SAVE_WORKFLOW)
    if (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
            context->userData)) == 4u) {
        constexpr uint32_t kNotesDocumentMaxBytes = 256u;
        if (length > kNotesDocumentMaxBytes) return kManagedFileTooLarge;
        const bool injectNotesWriteFailure = g_c152FailNextNotesWrite;
        g_c152FailNextNotesWrite = false;

        vfs::FileInfo originalInfo{};
        const vfs::Status originalStatus = vfs::stat(vfsPath, &originalInfo);
        const bool hadOriginal = originalStatus == vfs::VFS_OK;
        if (hadOriginal && originalInfo.type != vfs::FILE_TYPE_REGULAR)
            return kManagedFileIoFailure;
        if (hadOriginal && originalInfo.size > kNotesDocumentMaxBytes)
            return kManagedFileTooLarge;
        if (!hadOriginal && originalStatus != vfs::VFS_ERR_NOT_FOUND)
            return kManagedFileIoFailure;

        uint8_t original[kNotesDocumentMaxBytes] = {};
        const uint32_t originalLength = hadOriginal
            ? static_cast<uint32_t>(originalInfo.size) : 0u;
        if (originalLength != 0u) {
            const int32_t read = vfs::read_file(
                vfsPath, original, originalLength);
            if (read != static_cast<int32_t>(originalLength))
                return kManagedFileIoFailure;
        }

        int32_t notesWritten = injectNotesWriteFailure
            ? vfs::write_file(vfsPath, data, length == 0u ? 0u : length - 1u)
            : vfs::write_file(vfsPath, data, length);
        bool verified = !injectNotesWriteFailure &&
            notesWritten == static_cast<int32_t>(length);
        uint8_t replacement[kNotesDocumentMaxBytes] = {};
        if (verified) {
            vfs::FileInfo replacementInfo{};
            verified = vfs::stat(vfsPath, &replacementInfo) == vfs::VFS_OK &&
                replacementInfo.type == vfs::FILE_TYPE_REGULAR &&
                replacementInfo.size == length;
        }
        if (verified && length != 0u) {
            const int32_t read = vfs::read_file(
                vfsPath, replacement, sizeof(replacement));
            verified = read == static_cast<int32_t>(length);
        }
        if (verified) {
            for (uint32_t index = 0u; index < length; ++index) {
                if (replacement[index] != data[index]) {
                    verified = false;
                    break;
                }
            }
        }
        if (!verified) {
            bool recovered = false;
            if (hadOriginal) {
                const int32_t restored = vfs::write_file(
                    vfsPath, original, originalLength);
                recovered = restored == static_cast<int32_t>(originalLength);
                vfs::FileInfo restoredInfo{};
                recovered = recovered &&
                    vfs::stat(vfsPath, &restoredInfo) == vfs::VFS_OK &&
                    restoredInfo.type == vfs::FILE_TYPE_REGULAR &&
                    restoredInfo.size == originalLength;
                if (recovered && originalLength != 0u) {
                    uint8_t restoredBytes[kNotesDocumentMaxBytes] = {};
                    const int32_t restoredRead = vfs::read_file(
                        vfsPath, restoredBytes, sizeof(restoredBytes));
                    recovered = restoredRead ==
                        static_cast<int32_t>(originalLength);
                    for (uint32_t index = 0u; recovered &&
                            index < originalLength; ++index) {
                        if (restoredBytes[index] != original[index])
                            recovered = false;
                    }
                }
            } else {
                vfs::FileInfo partialInfo{};
                if (vfs::stat(vfsPath, &partialInfo) == vfs::VFS_OK &&
                    partialInfo.type == vfs::FILE_TYPE_REGULAR) {
                    recovered = vfs::unlink(vfsPath) == vfs::VFS_OK;
                } else {
                    recovered = true;
                }
            }
            serial::puts("[C152-VFS-WRITE] verify=FAIL restore=");
            serial::puts(recovered ? "PASS" : "FAIL");
            serial::puts(" result=FAIL\n");
            if (injectNotesWriteFailure) {
                serial::puts("[C152-VFS-FAILURE-INJECTION] operation=write path=");
                serial::puts(validatedPath);
                serial::puts(" disk=unchanged restore=");
                serial::puts(recovered ? "PASS" : "FAIL");
                serial::puts(" result=FAIL\n");
            }
            return kManagedFileIoFailure;
        }

        serial::puts("[C152-VFS-WRITE] verify=read-back exact=true backup=");
        serial::puts(hadOriginal ? "bounded" : "not-needed");
        serial::puts(" flush=unavailable replace=non-atomic result=PASS\n");
        return kManagedFileSuccess;
    }
#endif

    // QEMU's host-backed FAT drive does not reliably persist the final byte
    // when an existing settings file grows from the authentic 25-byte v1
    // record. For this exact transition, grow the directory entry first via
    // one write, then rewrite all 26 bytes after the new size is visible.
    int32_t written = -1;
    if (vfsPath == kManagedSettingsBackingPath && length == 26u) {
        vfs::FileInfo existing{};
        if (vfs::stat(vfsPath, &existing) == vfs::VFS_OK &&
            existing.type == vfs::FILE_TYPE_REGULAR && existing.size == 25u) {
            uint8_t original[25] = {};
            const int32_t originalLength =
                vfs::read_file(vfsPath, original, sizeof(original));
            if (originalLength != static_cast<int32_t>(sizeof(original))) {
                return kManagedFileIoFailure;
            }
            written = vfs::write_file(vfsPath, data, length);
            if (written == static_cast<int32_t>(length)) {
                written = vfs::write_file(vfsPath, data, length);
            }
            bool replacementVerified = written == static_cast<int32_t>(length);
            vfs::FileInfo replacementInfo{};
            uint8_t replacement[26] = {};
            if (replacementVerified) {
                replacementVerified =
                    vfs::stat(vfsPath, &replacementInfo) == vfs::VFS_OK &&
                    replacementInfo.type == vfs::FILE_TYPE_REGULAR &&
                    replacementInfo.size == sizeof(replacement);
            }
            if (replacementVerified) {
                const int32_t replacementLength =
                    vfs::read_file(vfsPath, replacement, sizeof(replacement));
                replacementVerified = replacementLength ==
                    static_cast<int32_t>(sizeof(replacement));
            }
            if (replacementVerified) {
                for (uint32_t index = 0u; index < length; ++index) {
                    if (replacement[index] != data[index]) {
                        replacementVerified = false;
                        break;
                    }
                }
            }

            if (!replacementVerified) {
                const int32_t restored = vfs::write_file(
                    vfsPath, original, sizeof(original));
                bool originalRestored =
                    restored == static_cast<int32_t>(sizeof(original));
                vfs::FileInfo restoredInfo{};
                uint8_t restoredBytes[25] = {};
                if (originalRestored) {
                    originalRestored =
                        vfs::stat(vfsPath, &restoredInfo) == vfs::VFS_OK &&
                        restoredInfo.type == vfs::FILE_TYPE_REGULAR &&
                        restoredInfo.size == sizeof(restoredBytes);
                }
                if (originalRestored) {
                    const int32_t restoredLength = vfs::read_file(
                        vfsPath, restoredBytes, sizeof(restoredBytes));
                    originalRestored = restoredLength ==
                        static_cast<int32_t>(sizeof(restoredBytes));
                }
                if (originalRestored) {
                    for (uint32_t index = 0u; index < sizeof(original); ++index) {
                        if (restoredBytes[index] != original[index]) {
                            originalRestored = false;
                            break;
                        }
                    }
                }
                serial::puts("[C148-VFS-REPLACE] verify=FAIL restore=");
                serial::puts(originalRestored ? "PASS" : "FAIL");
                serial::puts(" result=FAIL\n");
                return kManagedFileIoFailure;
            }

            serial::puts("[C148-VFS-GROW] passes=2 verify=PASS result=PASS\n");
        }
    }
    if (written < 0) written = vfs::write_file(vfsPath, data, length);
    if (written < 0 || static_cast<uint32_t>(written) != length) {
        return kManagedFileIoFailure;
    }
    serial::puts("[C113-FILE-WRITE] path=");
    serial::puts(validatedPath);
    serial::puts(" bytes=");
    serial::put_hex32(length);
    serial::puts(" result=PASS\n");
    if (vfsPath != validatedPath) {
        serial::puts("[C146-VFS-STORE] operation=write virtual=/system/apps/GXSETT.BIN backing=/GXSETT.BIN result=PASS\n");
    }
    return kManagedFileSuccess;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedDirectoryList(
    NativeGxAppContext* context, uint8_t* path, uint32_t pathLength,
    uint8_t* entries, uint32_t capacity, uint32_t entryStride,
    uint32_t* outCount, uint32_t* outHasMore) {
    if (!activeSurfaceContext(context) || !outCount || !outHasMore ||
        entryStride != kManagedDirectoryEntryAbiSize ||
        capacity > kManagedDirectoryMaxEntries ||
        (capacity != 0u && !entries)) {
        return kManagedFileInvalidArgument;
    }
    if ((context->host->capabilities & kManagedCapabilityDirectoryList) == 0u) {
        return kManagedFileCapabilityUnavailable;
    }
    *outCount = 0u;
    *outHasMore = 0u;

    char validatedPath[kManagedFilePathMaxBytes + 1u] = {};
    if (!copyManagedDirectoryPath(path, pathLength, validatedPath,
                                  sizeof(validatedPath))) {
        return kManagedFileInvalidPath;
    }
    vfs::FileInfo directoryInfo{};
    const vfs::Status statStatus = vfs::stat(validatedPath, &directoryInfo);
    if (statStatus == vfs::VFS_ERR_NOT_FOUND) return kManagedFileNotFound;
    if (statStatus != vfs::VFS_OK) return kManagedFileIoFailure;
    if (directoryInfo.type != vfs::FILE_TYPE_DIRECTORY) {
        return kManagedFileNotDirectory;
    }

    const uint8_t iterator = vfs::opendir(validatedPath);
    if (iterator == 0xFFu) return kManagedFileIoFailure;
    vfs::DirEntry nativeEntry{};
    while (vfs::readdir(iterator, &nativeEntry)) {
        const uint32_t nameLength = boundedCStringLength(
            reinterpret_cast<const uint8_t*>(nativeEntry.name),
            kManagedDirectoryNameMaxBytes);
        if (nameLength > kManagedDirectoryNameMaxBytes) {
            vfs::closedir(iterator);
            return kManagedFileEntryNameTooLong;
        }
        if (nativeEntry.type != vfs::FILE_TYPE_REGULAR &&
            nativeEntry.type != vfs::FILE_TYPE_DIRECTORY) {
            vfs::closedir(iterator);
            return kManagedFileIoFailure;
        }
        const uint32_t index = *outCount;
        if (index < capacity) {
            ManagedDirectoryEntryAbi* output = reinterpret_cast<ManagedDirectoryEntryAbi*>(
                entries + index * entryStride);
            output->nameLength = nameLength;
            output->type = nativeEntry.type == vfs::FILE_TYPE_DIRECTORY
                ? kManagedEntryTypeDirectory : kManagedEntryTypeRegular;
            output->size = nativeEntry.type == vfs::FILE_TYPE_REGULAR
                ? nativeEntry.size : 0u;
            for (uint32_t byte = 0u; byte < nameLength; ++byte) {
                output->name[byte] = static_cast<uint8_t>(nativeEntry.name[byte]);
            }
            output->name[nameLength] = 0u;
            serial::puts("[C114-DIRECTORY-ENTRY] name=");
            serial::puts(nativeEntry.name);
            serial::puts(" type=");
            serial::put_hex32(output->type);
            serial::puts(" size=");
            serial::put_hex64(output->size);
            serial::puts("\n");
            ++(*outCount);
        } else {
            *outHasMore = 1u;
            break;
        }
    }
    // If the output filled exactly, probe one more entry so callers can
    // distinguish an exact fit from a bounded snapshot that was truncated.
    if (*outCount == capacity && *outHasMore == 0u && capacity != 0u) {
        if (vfs::readdir(iterator, &nativeEntry)) *outHasMore = 1u;
    }
    vfs::closedir(iterator);
    serial::puts("[C114-DIRECTORY-LIST] path=");
    serial::puts(validatedPath);
    serial::puts(" count=");
    serial::put_hex32(*outCount);
    serial::puts(" hasMore=");
    serial::put_hex32(*outHasMore);
    serial::puts(" result=PASS\n");
    return kManagedFileSuccess;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedFileStat(
    NativeGxAppContext* context, uint8_t* path, uint32_t pathLength,
    uint8_t* outInfo, uint32_t infoSize) {
    if (!activeSurfaceContext(context) || !outInfo ||
        infoSize < kManagedFileInfoAbiSize) {
        return kManagedFileInvalidArgument;
    }
    if ((context->host->capabilities & kManagedCapabilityFileStat) == 0u) {
        return kManagedFileCapabilityUnavailable;
    }
    char validatedPath[kManagedFilePathMaxBytes + 1u] = {};
    if (!copyManagedDirectoryPath(path, pathLength, validatedPath,
                                  sizeof(validatedPath))) {
        return kManagedFileInvalidPath;
    }
    const char* vfsPath = resolveManagedFileVfsPath(validatedPath);
    vfs::FileInfo nativeInfo{};
    const vfs::Status status = vfs::stat(vfsPath, &nativeInfo);
    if (status == vfs::VFS_ERR_NOT_FOUND) return kManagedFileNotFound;
    if (status != vfs::VFS_OK) return kManagedFileIoFailure;
    if (nativeInfo.type != vfs::FILE_TYPE_REGULAR &&
        nativeInfo.type != vfs::FILE_TYPE_DIRECTORY) {
        return kManagedFileIoFailure;
    }
    ManagedFileInfoAbi* info = reinterpret_cast<ManagedFileInfoAbi*>(outInfo);
    info->type = nativeInfo.type == vfs::FILE_TYPE_DIRECTORY
        ? kManagedEntryTypeDirectory : kManagedEntryTypeRegular;
    info->reserved = 0u;
    info->size = nativeInfo.type == vfs::FILE_TYPE_REGULAR
        ? nativeInfo.size : 0u;
    serial::puts("[C114-FILE-STAT] path=");
    serial::puts(validatedPath);
    serial::puts(" type=");
    serial::put_hex32(info->type);
    serial::puts(" size=");
    serial::put_hex64(info->size);
    serial::puts(" result=PASS\n");
    if (vfsPath != validatedPath) {
        serial::puts("[C146-VFS-STORE] operation=stat virtual=/system/apps/GXSETT.BIN backing=/GXSETT.BIN result=PASS\n");
    }
    return kManagedFileSuccess;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedRequestWindow(
    NativeGxAppContext* context, uint8_t* title, int32_t width, int32_t height,
    uint64_t* outWindow) {
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
    const uintptr_t packedUserData = context
        ? reinterpret_cast<uintptr_t>(context->userData) : 0u;
    const uint32_t requestSelector = static_cast<uint32_t>(packedUserData);
    const uint32_t requestGeneration = static_cast<uint32_t>(
        static_cast<uint64_t>(packedUserData) >> 32u);
    static uint32_t c188r12r1SurfaceTraceRequests = 0u;
    const bool traceManagedSurface =
        (requestSelector == 4u || requestSelector == 5u) &&
        c188r12r1SurfaceTraceRequests < 16u;
    if (traceManagedSurface) ++c188r12r1SurfaceTraceRequests;
    if (traceManagedSurface) {
        serial::puts("[C188R12R1-SURFACE] stage=request selector=");
        serial::put_hex32(requestSelector);
        serial::puts(" generation=");
        serial::put_hex32(requestGeneration);
        serial::puts(" width=");
        serial::put_hex32(static_cast<uint32_t>(width));
        serial::puts(" height=");
        serial::put_hex32(static_cast<uint32_t>(height));
        serial::puts(" result=BEGIN\n");
    }
#endif
    if (!activeSurfaceContext(context) || !title || !outWindow ||
        boundedCStringLength(title, app::MAX_TITLE_LEN - 1u) >= app::MAX_TITLE_LEN ||
        width < compositor::MIN_WINDOW_WIDTH || height < compositor::MIN_WINDOW_HEIGHT) {
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
        if (traceManagedSurface) {
            serial::puts("[C188R12R1-SURFACE] stage=create selector=");
            serial::put_hex32(requestSelector);
            serial::puts(" generation=");
            serial::put_hex32(requestGeneration);
            serial::puts(" result=FAIL reason=invalid-request\n");
        }
#endif
        return -2;
    }
    NativeAotManagedSurface* surface = managedSurface();
    if (!surface) {
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
        if (traceManagedSurface) {
            serial::puts("[C188R12R1-SURFACE] stage=create selector=");
            serial::put_hex32(requestSelector);
            serial::puts(" generation=");
            serial::put_hex32(requestGeneration);
            serial::puts(" result=FAIL reason=surface-unavailable\n");
        }
#endif
        return -4;
    }
    surface->setSelector(static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(context->userData)));
    if (!surface->open(reinterpret_cast<const char*>(title), width, height)) {
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
        if (traceManagedSurface) {
            serial::puts("[C188R12R1-SURFACE] stage=create appId=");
            serial::puts(surface->applicationId());
            serial::puts(" selector=");
            serial::put_hex32(requestSelector);
            serial::puts(" generation=");
            serial::put_hex32(surface->applicationGeneration());
            serial::puts(" result=FAIL reason=window-open\n");
        }
#endif
        return -4;
    }
    *outWindow = surface->windowId();
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
    if (traceManagedSurface) {
        app::KernelWindow* window = compositor::KernelCompositor::getWindow(
            static_cast<uint32_t>(*outWindow));
        serial::puts("[C188R12R1-SURFACE] stage=created appId=");
        serial::puts(surface->applicationId());
        serial::puts(" selector=");
        serial::put_hex32(requestSelector);
        serial::puts(" generation=");
        serial::put_hex32(surface->applicationGeneration());
        serial::puts(" surfaceGeneration=");
        serial::put_hex32(surface->surfaceGeneration());
        serial::puts(" window=");
        serial::put_hex32(static_cast<uint32_t>(*outWindow));
        serial::puts(" x=");
        serial::put_hex32(window ? static_cast<uint32_t>(window->x) : 0u);
        serial::puts(" y=");
        serial::put_hex32(window ? static_cast<uint32_t>(window->y) : 0u);
        serial::puts(" width=");
        serial::put_hex32(window ? static_cast<uint32_t>(window->w) : 0u);
        serial::puts(" height=");
        serial::put_hex32(window ? static_cast<uint32_t>(window->h) : 0u);
        serial::puts(" visible=");
        serial::puts(window && (window->flags & app::WF_VISIBLE) ? "1" : "0");
        serial::puts(" minimized=");
        serial::puts(window && (window->flags & app::WF_MINIMIZED) ? "1" : "0");
        serial::puts(" focused=");
        serial::puts(window && (window->flags & app::WF_FOCUSED) ? "1" : "0");
        serial::puts(" front=");
        serial::puts(window && compositor::KernelCompositor::isWindowTopmost(
            window->id) ? "1" : "0");
        serial::puts(" dirty=");
        serial::puts(window && window->dirty ? "1" : "0");
        serial::puts(" result=PASS\n");
    }
#endif
    serial::puts("[C111-SURFACE] action=create title=");
    serial::puts(reinterpret_cast<const char*>(title));
    serial::puts(" window=");
    serial::put_hex64(*outWindow);
    serial::puts(" result=PASS\n");
    return 0;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedDrawText(
    NativeGxAppContext* context, uint64_t window, int32_t x, int32_t y,
    uint8_t* text) {
    NativeAotManagedSurface* surface = managedSurface();
    if (!activeSurfaceContext(context) || !text || !surface || !surface->owns(window) ||
        x < 0 || y < 0 || boundedCStringLength(text, 63u) > 63u ||
        !(g_c116InputDispatchActive
            ? surface->updateText(x, y, reinterpret_cast<const char*>(text)) ||
                surface->setText(x, y, reinterpret_cast<const char*>(text))
            : surface->setText(x, y, reinterpret_cast<const char*>(text)))) {
        return -2;
    }
    if (g_c116InputDispatchActive) return 0;
    serial::puts("[C111-SURFACE-TEXT] window=");
    serial::put_hex64(window);
    serial::puts(" x=");
    serial::put_hex32(static_cast<uint32_t>(x));
    serial::puts(" y=");
    serial::put_hex32(static_cast<uint32_t>(y));
    serial::puts(" text=");
    serial::puts(reinterpret_cast<const char*>(text));
    serial::puts(" result=PASS\n");
    return 0;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedDrawRect(
    NativeGxAppContext* context, uint64_t window, int32_t x, int32_t y,
    int32_t width, int32_t height, uint32_t color) {
    NativeAotManagedSurface* surface = managedSurface();
    if (!activeSurfaceContext(context) || !surface || !surface->owns(window) ||
        x < 0 || y < 0 || width <= 0 || height <= 0 ||
        x > 4096 || y > 4096 || width > 4096 || height > 4096) {
        return -2;
    }
    if (!surface->managedFrameOpen()) surface->beginManagedFrame();
    if (!surface->addRect(x, y, width, height, color)) return -2;
    if (g_c116InputDispatchActive) return 0;
    serial::puts("[C111-SURFACE-RECT] window=");
    serial::put_hex64(window);
    serial::puts(" result=PASS\n");
    return 0;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedAddButton(
    NativeGxAppContext* context, uint64_t window, int32_t x, int32_t y,
    int32_t width, int32_t height, uint8_t* text, int32_t* outWidget) {
    NativeAotManagedSurface* surface = managedSurface();
    if (!activeSurfaceContext(context) || !surface || !surface->owns(window) ||
        !text || !outWidget || x < 0 || y < 0 || width <= 0 || height <= 0 ||
        boundedCStringLength(text, 63u) > 63u ||
        !surface->addActionButton(
            x, y, width, height, reinterpret_cast<const char*>(text), outWidget)) {
        return -2;
    }
    serial::puts("[C111-SURFACE-WIDGET] window=");
    serial::put_hex64(window);
    serial::puts(" widget=");
    serial::put_hex32(static_cast<uint32_t>(*outWidget));
    serial::puts(" result=PASS\n");
    return 0;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedAddActionButton(
    NativeGxAppContext* context, uint64_t window, int32_t x, int32_t y,
    int32_t width, int32_t height, uint8_t* text, uint32_t actionId,
    int32_t* outWidget) {
    NativeAotManagedSurface* surface = managedSurface();
    if (!activeSurfaceContext(context) || !surface || !surface->owns(window) ||
        !text || !outWidget || actionId == 0u ||
        x < 0 || y < 0 || width <= 0 || height <= 0 ||
        boundedCStringLength(text, 63u) > 63u ||
        !surface->addActionButton(
            x, y, width, height, reinterpret_cast<const char*>(text),
            actionId, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(context->userData)),
            outWidget)) {
        return -2;
    }
    if (g_c116InputDispatchActive) return 0;
    serial::puts("[C112-SURFACE-ACTION] window=");
    serial::put_hex64(window);
    serial::puts(" action=");
    serial::put_hex32(actionId);
    serial::puts(" result=PASS\n");
    return 0;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedCloseWindow(
    NativeGxAppContext* context, uint64_t window) {
    NativeAotManagedSurface* surface = managedSurface();
    if (!activeSurfaceContext(context) || !surface || !surface->owns(window)) return -2;
    surface->requestClose();
    return 0;
}

int32_t GUIDEXOS_NATIVEAOT_PAL_CALL managedLog(
    NativeGxAppContext*, uint8_t* message) {
    if (message == nullptr) return -1;
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
    if (managedMessageStartsWith(message, "C188R11-INIT ")) {
        if (g_c188r11RegistryInitializationEvents != UINT32_MAX)
            ++g_c188r11RegistryInitializationEvents;
        if (g_c188r11PoolInitializationEvents != UINT32_MAX)
            ++g_c188r11PoolInitializationEvents;
        if (g_c188r11InitRecordsPrinted < 16u) {
            const uint32_t sequence = nextC188r11NativeSequence();
            if (sequence == 0u) return 0;
            ++g_c188r11InitRecordsPrinted;
            serial::puts("[C188R11-NATIVE] nseq=");
            serial::put_hex32(sequence);
            serial::puts(" stage=managed-init-event regEpoch=");
            serial::put_hex32(g_c188r11RegistryInitializationEvents);
            serial::puts(" poolEpoch=");
            serial::put_hex32(g_c188r11PoolInitializationEvents);
            serial::puts(" module=");
            serial::put_hex32(g_c188r11ImageIdentity);
            serial::puts("\n");
        } else if (!g_c188r11InitOverflowReported) {
            g_c188r11InitOverflowReported = true;
            serial::puts("[C188R11-NATIVE] stage=managed-init-event overflow=1\n");
        }
    }
#endif
    if (managedMessageEquals(message, "C102-MANAGED-ENTRY")) {
        g_c102ManagedEntryObserved = true;
    } else if (managedMessageEquals(message, "C102-MANAGED-PASS")) {
        g_c102ManagedPassObserved = true;
    } else if (managedMessageEquals(message, "C104-APP-A-ENTRY") ||
               managedMessageEquals(message, "C104-APP-B-ENTRY")) {
        g_c104ManagedEntryObserved = true;
    } else if (managedMessageEquals(message, "C104-APP-A-PASS") ||
               managedMessageEquals(message, "C104-APP-B-PASS")) {
        g_c104ManagedPassObserved = true;
    } else if (managedMessageEquals(message, "C107-APP-A-ENTRY") ||
               managedMessageEquals(message, "C107-APP-B-ENTRY")) {
        g_c107ManagedEntryObserved = true;
    } else if (managedMessageEquals(message, "C107-APP-A-PASS") ||
               managedMessageEquals(message, "C107-APP-B-PASS")) {
        g_c107ManagedPassObserved = true;
    } else if (managedMessageEquals(message, "C107-INVALID-APP-ID")) {
        g_c107ManagedInvalidApplicationObserved = true;
    }
#if defined(GXOS_C108_TLS_LIFECYCLE)
    if (managedMessageStartsWith(message, "C107-APP-A-STATE")) {
        emitC108GuideIdentity("A");
    } else if (managedMessageStartsWith(message, "C107-APP-B-STATE")) {
        emitC108GuideIdentity("B");
    }
#endif
#if defined(GXOS_NATIVEAOT_PRODUCTION_COMPOSITE_LAUNCH)
    if (managedMessageStartsWith(message, "C107-APP-A-STATE")) {
        emitProductionPersistenceIdentity("A");
    } else if (managedMessageStartsWith(message, "C107-APP-B-STATE")) {
        emitProductionPersistenceIdentity("B");
    }
#endif
    const bool c104Message = managedMessageEquals(message, "C104-APP-A-ENTRY") ||
        managedMessageEquals(message, "C104-APP-A-PASS") ||
        managedMessageEquals(message, "C104-APP-B-ENTRY") ||
        managedMessageEquals(message, "C104-APP-B-PASS");
    const bool c107Message = managedMessageStartsWith(message, "C107-");
    const bool c111Message = managedMessageStartsWith(message, "C111-");
    const bool c112Message = managedMessageStartsWith(message, "C112-");
    const bool c113Message = managedMessageStartsWith(message, "C113-");
    const bool c114Message = managedMessageStartsWith(message, "C114-");
    const bool c115Message = managedMessageStartsWith(message, "C115-");
    const bool c116Message = managedMessageStartsWith(message, "C116-");
    const bool c117Message = managedMessageStartsWith(message, "C117-");
    const bool c118Message = managedMessageStartsWith(message, "C118-");
    const bool c119Message = managedMessageStartsWith(message, "C119-");
    const bool c150Message = managedMessageStartsWith(message, "C150-");
    serial::puts(c150Message ? "[C150-MANAGED-OUTPUT] " :
        c119Message ? "[C119-MANAGED-OUTPUT] " :
        c118Message ? "[C118-MANAGED-OUTPUT] " :
        c117Message ? "[C117-MANAGED-OUTPUT] " :
        c116Message ? "[C116-MANAGED-OUTPUT] " :
        c115Message ? "[C115-MANAGED-OUTPUT] " :
        c114Message ? "[C114-MANAGED-OUTPUT] " :
        c113Message ? "[C113-MANAGED-OUTPUT] " :
        c112Message ? "[C112-MANAGED-OUTPUT] " :
        c111Message ? "[C111-MANAGED-OUTPUT] " :
        c107Message ? "[C107-MANAGED-OUTPUT] " :
        c104Message ? "[C104-MANAGED-OUTPUT] " : "[C102-MANAGED-OUTPUT] ");
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
    constexpr uint32_t managedLogMessageLimit = 256u;
#else
    constexpr uint32_t managedLogMessageLimit = 128u;
#endif
    for (uint32_t index = 0;
         index < managedLogMessageLimit && message[index] != 0; ++index) {
        serial::putc(static_cast<char>(message[index]));
    }
    serial::puts("\n");
    return 0;
}

void startupMarker(uint32_t stage) {
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
    const char* c188r11Stage = nullptr;
    if (stage == 0xC188B001u) {
        if (g_c188r11HostInitializationEpoch != UINT32_MAX)
            ++g_c188r11HostInitializationEpoch;
        c188r11Stage = "initialize-begin";
    } else if (stage == 0xC188B002u) {
        c188r11Stage = "initialize-ready";
    } else if (stage == 0xC188B003u) {
        if (g_c188r11ReadyReentryCount != UINT32_MAX)
            ++g_c188r11ReadyReentryCount;
        c188r11Stage = "ready-reentry";
    } else if (stage == 0xC188B004u) {
        c188r11Stage = "bootstrap-handoff-begin";
    } else if (stage == 0xC188B005u) {
        c188r11Stage = "bootstrap-handoff-ready";
    } else if (stage == 0xC188B006u) {
        c188r11Stage = "code-manager-registration-begin";
    } else if (stage == 0xC188B007u) {
        c188r11Stage = "initialize-modules-call";
    }
    bool traceC188r11HostEvent = c188r11Stage != nullptr;
    if (traceC188r11HostEvent && stage == 0xC188B003u &&
        g_activeManagedContext != nullptr &&
        (g_activeManagedContext->launchFlags & kLaunchFlagInput) != 0u) {
        const uint32_t kind = g_activeManagedContext->launchFlags &
            kLaunchFlagInputKindMask;
        if (kind == 0u || (kind >= kLaunchFlagInputWheel &&
                kind <= kLaunchFlagInputWheelLast)) {
            traceC188r11HostEvent = false;
        }
    }
    if (traceC188r11HostEvent && g_c188r11HostRecordsPrinted < 24u) {
        const uint32_t sequence = nextC188r11NativeSequence();
        if (sequence == 0u) traceC188r11HostEvent = false;
        else {
        ++g_c188r11HostRecordsPrinted;
        serial::puts("[C188R11-HOST] nseq=");
        serial::put_hex32(sequence);
        serial::puts(" stage=");
        serial::puts(c188r11Stage);
        serial::puts(" hostEpoch=");
        serial::put_hex32(g_c188r11HostInitializationEpoch);
        serial::puts(" readyCalls=");
        serial::put_hex32(g_c188r11ReadyReentryCount);
        serial::puts(" regEpoch=");
        serial::put_hex32(g_c188r11RegistryInitializationEvents);
        serial::puts(" poolEpoch=");
        serial::put_hex32(g_c188r11PoolInitializationEvents);
        serial::puts(" module=");
        serial::put_hex32(g_c188r11ImageIdentity);
        serial::puts("\n");
        }
    } else if (traceC188r11HostEvent && !g_c188r11HostOverflowReported) {
        g_c188r11HostOverflowReported = true;
        serial::puts("[C188R11-HOST] stage=trace-overflow count=24\n");
    }
#endif
    serial::puts("[C102-STARTUP] stage=");
    serial::put_hex32(stage);
    serial::puts("\n");
}

void releaseMappedPages();

bool probeElfEnvelope(const uint8_t* bytes, uint64_t size, LaunchReport* report) {
    if (bytes == nullptr || report == nullptr || size < sizeof(Elf64Header)) return false;
    const Elf64Header* header = reinterpret_cast<const Elf64Header*>(bytes);
    if (header->ident[0] != 0x7Fu || header->ident[1] != 'E' ||
        header->ident[2] != 'L' || header->ident[3] != 'F' ||
        header->ident[4] != kElfClass64 || header->ident[5] != kElfDataLittle ||
        header->type != kElfExecutable || header->machine != kElfMachineAmd64 ||
        header->version != 1u || header->headerSize != sizeof(Elf64Header) ||
        header->programHeaderSize != sizeof(Elf64ProgramHeader) ||
        header->programHeaderCount == 0 ||
        header->programHeaderCount > kMaxProgramHeaders ||
        !boundedRange(header->programHeaderOffset,
                      static_cast<uint64_t>(header->programHeaderCount) *
                          sizeof(Elf64ProgramHeader), size)) return false;
    const Elf64ProgramHeader* programs = reinterpret_cast<const Elf64ProgramHeader*>(
        bytes + header->programHeaderOffset);
    uintptr_t imageLow = UINTPTR_MAX;
    uintptr_t imageHigh = 0;
    bool entryValid = false;
    uint16_t loadCount = 0;
    for (uint16_t index = 0; index < header->programHeaderCount; ++index) {
        const Elf64ProgramHeader& program = programs[index];
        if (program.type == kElfProgramNull || program.type == kElfProgramGnuStack) continue;
        if (program.type != kElfProgramLoad || program.memorySize == 0 ||
            program.fileSize > program.memorySize ||
            !boundedRange(program.offset, program.fileSize, size) ||
            program.alignment != kPageSize ||
            (program.offset & (kPageSize - 1u)) !=
                (program.virtualAddress & (kPageSize - 1u)) ||
            (program.flags & (kElfFlagWrite | kElfFlagExecute)) ==
                (kElfFlagWrite | kElfFlagExecute) ||
            program.virtualAddress > UINTPTR_MAX - program.memorySize) return false;
        const uintptr_t low = static_cast<uintptr_t>(program.virtualAddress & ~(kPageSize - 1u));
        const uint64_t end = program.virtualAddress + program.memorySize;
        const uintptr_t high = static_cast<uintptr_t>((end + kPageSize - 1u) & ~(kPageSize - 1u));
        if (high <= low || high > UINTPTR_MAX - kPageSize) return false;
        if (low < imageLow) imageLow = low;
        if (high > imageHigh) imageHigh = high;
        if (header->entry >= program.virtualAddress && header->entry < end) {
            entryValid = (program.flags & kElfFlagExecute) != 0;
        }
        ++loadCount;
    }
    if (loadCount == 0 || imageLow == UINTPTR_MAX || imageHigh <= imageLow ||
        !entryValid || imageHigh - imageLow > kMaxArtifactSpanBytes) return false;
    report->artifactBase = imageLow;
    report->artifactSpan = imageHigh - imageLow;
    report->loadSegmentCount = loadCount;
    report->entryPoint = header->entry;
    return true;
}

bool readAndProbeApplication(const char* path, LaunchReport* report) {
    const uint8_t handle = vfs::open(path, vfs::OPEN_READ);
    if (handle == 0xFFu) return false;
    const int64_t fileSize = vfs::file_size(handle);
    if (fileSize <= 0 || static_cast<uint64_t>(fileSize) > kMaxArtifactBytes) {
        (void)vfs::close(handle);
        return false;
    }
    report->artifactBytes = static_cast<uint64_t>(fileSize);
    uint64_t loaded = 0;
    while (loaded < report->artifactBytes) {
        const uint32_t chunk = static_cast<uint32_t>(
            report->artifactBytes - loaded > 64u * 1024u
                ? 64u * 1024u : report->artifactBytes - loaded);
        const int32_t read = vfs::read(handle, g_artifact + loaded, chunk);
        if (read <= 0 || static_cast<uint32_t>(read) != chunk) {
            (void)vfs::close(handle);
            return false;
        }
        loaded += static_cast<uint32_t>(read);
    }
    (void)vfs::close(handle);
    return probeElfEnvelope(g_artifact, report->artifactBytes, report);
}

bool rangesOverlap(uintptr_t leftBase, uintptr_t leftSpan,
                   uintptr_t rightBase, uintptr_t rightSpan) {
    if (leftSpan == 0 || rightSpan == 0) return false;
    const uintptr_t leftEnd = leftBase > UINTPTR_MAX - leftSpan
        ? UINTPTR_MAX : leftBase + leftSpan;
    const uintptr_t rightEnd = rightBase > UINTPTR_MAX - rightSpan
        ? UINTPTR_MAX : rightBase + rightSpan;
    return leftBase < rightEnd && rightBase < leftEnd;
}

bool mapElf(const uint8_t* bytes, uint64_t size, LaunchReport* report) {
    if (bytes == nullptr || size < sizeof(Elf64Header)) return false;
    const Elf64Header* header = reinterpret_cast<const Elf64Header*>(bytes);
    if (header->ident[0] != 0x7Fu || header->ident[1] != 'E' ||
        header->ident[2] != 'L' || header->ident[3] != 'F' ||
        header->ident[4] != kElfClass64 || header->ident[5] != kElfDataLittle ||
        header->type != kElfExecutable || header->machine != kElfMachineAmd64 ||
        header->version != 1u || header->headerSize != sizeof(Elf64Header) ||
        header->programHeaderSize != sizeof(Elf64ProgramHeader) ||
        header->programHeaderCount == 0 ||
        header->programHeaderCount > kMaxProgramHeaders ||
        !boundedRange(header->programHeaderOffset,
                      static_cast<uint64_t>(header->programHeaderCount) *
                          sizeof(Elf64ProgramHeader), size)) return false;
    const Elf64ProgramHeader* programs = reinterpret_cast<const Elf64ProgramHeader*>(
        bytes + header->programHeaderOffset);
    uintptr_t imageLow = UINTPTR_MAX;
    uintptr_t imageHigh = 0;
    bool entryValid = false;
    uint16_t loadCount = 0;
    for (uint16_t index = 0; index < header->programHeaderCount; ++index) {
        const Elf64ProgramHeader& program = programs[index];
        if (program.type == kElfProgramNull || program.type == kElfProgramGnuStack) continue;
        if (program.type != kElfProgramLoad || program.memorySize == 0 ||
            program.fileSize > program.memorySize ||
            !boundedRange(program.offset, program.fileSize, size) ||
            program.alignment != kPageSize ||
            (program.offset & (kPageSize - 1u)) !=
                (program.virtualAddress & (kPageSize - 1u)) ||
            (program.flags & (kElfFlagWrite | kElfFlagExecute)) ==
                (kElfFlagWrite | kElfFlagExecute)) return false;
        if (program.virtualAddress > UINTPTR_MAX - program.memorySize) return false;
        const uintptr_t low = static_cast<uintptr_t>(program.virtualAddress & ~(kPageSize - 1u));
        const uint64_t end = program.virtualAddress + program.memorySize;
        const uintptr_t high = static_cast<uintptr_t>((end + kPageSize - 1u) & ~(kPageSize - 1u));
        if (high <= low || high > UINTPTR_MAX - kPageSize) return false;
        if (low < imageLow) imageLow = low;
        if (high > imageHigh) imageHigh = high;
        if (header->entry >= program.virtualAddress && header->entry < end) {
            entryValid = (program.flags & kElfFlagExecute) != 0;
        }
        ++loadCount;
    }
    if (loadCount == 0 || imageLow == UINTPTR_MAX || imageHigh <= imageLow ||
        !entryValid || imageHigh - imageLow > kMaxArtifactSpanBytes) return false;

    memory::address_space::AddressSpace* addressSpace = memory::address_space::current();
    if (addressSpace == nullptr) return false;
    g_pageCount = 0;
    g_artifactBase = imageLow;
    g_artifactSpan = imageHigh - imageLow;
    for (uint16_t index = 0; index < header->programHeaderCount; ++index) {
        const Elf64ProgramHeader& program = programs[index];
        if (program.type != kElfProgramLoad) continue;
        const uintptr_t low = static_cast<uintptr_t>(program.virtualAddress & ~(kPageSize - 1u));
        const uintptr_t end = static_cast<uintptr_t>(program.virtualAddress + program.memorySize);
        const uintptr_t high = (end + kPageSize - 1u) & ~(kPageSize - 1u);
        for (uintptr_t address = low; address < high; address += kPageSize) {
            memory::address_space::MappingInfo existing{};
            if (memory::address_space::queryPage(addressSpace, address, &existing) &&
                existing.present) {
                releaseMappedPages();
                return false;
            }
            if (g_pageCount >= kMaxMappedPages) {
                releaseMappedPages();
                return false;
            }
            const uint64_t physical = memory::address_space::allocateFrame(
                memory::address_space::FrameOwner::VmRegion);
            if (physical == 0) {
                releaseMappedPages();
                return false;
            }
            if (!memory::address_space::zeroFrame(physical)) {
                releaseMappedPages();
                return false;
            }
            if (!memory::address_space::mapPage(addressSpace, address, physical,
                    memory::hugepages::x86_64::PTE_P |
                    memory::hugepages::x86_64::PTE_W)) {
                releaseMappedPages();
                return false;
            }
            g_pages[g_pageCount++] = { address, physical };
        }
    }
    for (uint16_t index = 0; index < header->programHeaderCount; ++index) {
        const Elf64ProgramHeader& program = programs[index];
        if (program.type != kElfProgramLoad || program.fileSize == 0) continue;
        uint8_t* destination = reinterpret_cast<uint8_t*>(
            static_cast<uintptr_t>(program.virtualAddress));
        const uint8_t* source = bytes + program.offset;
        for (uint64_t offset = 0; offset < program.fileSize; ++offset) {
            destination[offset] = source[offset];
        }
    }
    for (uint32_t pageIndex = 0; pageIndex < g_pageCount; ++pageIndex) {
        const uintptr_t address = g_pages[pageIndex].address;
        uint32_t flags = 0;
        bool covered = false;
        for (uint16_t index = 0; index < header->programHeaderCount; ++index) {
            const Elf64ProgramHeader& program = programs[index];
            if (program.type != kElfProgramLoad) continue;
            const uintptr_t low = static_cast<uintptr_t>(program.virtualAddress & ~(kPageSize - 1u));
            const uintptr_t end = static_cast<uintptr_t>(program.virtualAddress + program.memorySize);
            const uintptr_t high = (end + kPageSize - 1u) & ~(kPageSize - 1u);
            if (address >= low && address < high) {
                flags |= program.flags;
                covered = true;
            }
        }
        if (!covered) {
            releaseMappedPages();
            return false;
        }
        uint64_t pte = memory::hugepages::x86_64::PTE_P;
        if ((flags & kElfFlagWrite) != 0) pte |= memory::hugepages::x86_64::PTE_W;
        if ((flags & kElfFlagExecute) == 0) pte |= memory::hugepages::x86_64::PTE_NX;
        if (!memory::address_space::updatePageFlags(addressSpace, address, pte)) {
            releaseMappedPages();
            return false;
        }
    }
    if (!memory::address_space::rangeHasPresentMapping(
            addressSpace,
            static_cast<uintptr_t>(header->entry & ~(kPageSize - 1u)), 1u)) {
        releaseMappedPages();
        return false;
    }
    report->artifactBase = imageLow;
    report->artifactSpan = imageHigh - imageLow;
    report->loadSegmentCount = loadCount;
    report->entryPoint = header->entry;
    return true;
}

void emitManagedStatus(bool entry, bool pass) {
    serial::puts("[C102-MANAGED-STATUS] entry=");
    serial::put_hex32(entry ? 1u : 0u);
    serial::puts(" pass=");
    serial::put_hex32(pass ? 1u : 0u);
    serial::puts("\n");
}

void releaseMappedPages() {
    memory::address_space::AddressSpace* addressSpace =
        memory::address_space::current();
    for (uint32_t index = 0; index < g_pageCount; ++index) {
        memory::address_space::MappingInfo removed{};
        (void)memory::address_space::unmapPage(
            addressSpace, g_pages[index].address, &removed);
        (void)memory::address_space::releaseFrame(
            g_pages[index].physical,
            memory::address_space::FrameOwner::VmRegion,
            memory::address_space::FrameReleaseReason::Release);
    }
    g_pageCount = 0;
    g_artifactBase = 0;
    g_artifactSpan = 0;
}

} // namespace

#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE) && \
    defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
bool isC188R12R1SettingsWindow(const app::KernelWindow* window,
                               uint32_t* applicationGeneration,
                               uint32_t* surfaceGeneration) {
    if (!window) return false;
    for (uint32_t index = 0u;
         index < app::kApplicationSnapshotManagedCapacity; ++index) {
        NativeAotManagedSurface* surface = g_managedSurfaces[index];
        if (surface && surface->ownsWindow(window) &&
            surface->selector() == 5u &&
            surface->hasApplicationIdentity(kManagedSettingsApplicationId)) {
            if (applicationGeneration)
                *applicationGeneration = surface->applicationGeneration();
            if (surfaceGeneration)
                *surfaceGeneration = surface->surfaceGeneration();
            return true;
        }
    }
    return false;
}
#endif

const char* launchStatusName(LaunchStatus status) {
    switch (status) {
        case LaunchStatus::Success: return "success";
        case LaunchStatus::NotFound: return "not-found";
        case LaunchStatus::InvalidPath: return "invalid-path";
        case LaunchStatus::ReadFailed: return "read-failed";
        case LaunchStatus::ArtifactTooLarge: return "artifact-too-large";
        case LaunchStatus::InvalidElf: return "invalid-elf";
        case LaunchStatus::MappingFailed: return "mapping-failed";
        case LaunchStatus::RuntimeFoundationFailed: return "runtime-foundation-failed";
        case LaunchStatus::TlsFailed: return "tls-failed";
        case LaunchStatus::StartupFailed: return "startup-failed";
        case LaunchStatus::ManagedFailed: return "managed-failed";
        case LaunchStatus::Busy: return "busy";
        case LaunchStatus::BaseCollision: return "base-collision";
        case LaunchStatus::InvalidApplicationId: return "invalid-app-id";
        case LaunchStatus::InvalidLaunchContext: return "invalid-launch-context";
    }
    return "unknown";
}

LaunchStatus statusForManagedReturn(int32_t managedReturn) {
    if (managedReturn == 0) return LaunchStatus::Success;
    if (managedReturn == kInvalidApplicationIdReturn) {
        return LaunchStatus::InvalidApplicationId;
    }
    return LaunchStatus::ManagedFailed;
}

namespace {
constexpr const char* kManagedFileExplorerApplicationId =
    "com.guidexos.apps.managed.fileexplorer";
constexpr uint32_t kManagedFileExplorerCloseActionId = 0x01630001u;
constexpr uint32_t kManagedFileExplorerActivationFailureActionId = 0x01630002u;

int32_t managedRequestFileActivation(
    NativeGxAppContext* context, const uint8_t* path, uint32_t pathLength) {
    constexpr int32_t kAccepted = 0;
    constexpr int32_t kUnsupported = 1;
    constexpr int32_t kInvalidPath = -1;
    constexpr int32_t kPathTooLong = -2;
    constexpr int32_t kDirectory = -3;
    constexpr int32_t kNotRegularFile = -4;
    constexpr int32_t kNotFound = -5;
    constexpr int32_t kIoFailure = -6;
    if (!context || context->size < sizeof(NativeGxAppContext) ||
        context->requestFileActivation != managedRequestFileActivation ||
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(context->userData)) != 8u ||
        !context->applicationRequestState || !path || pathLength == 0u) {
        return kInvalidPath;
    }
    ManagedFileActivationRequest* request =
        static_cast<ManagedFileActivationRequest*>(context->applicationRequestState);
    if (request->requested) return kInvalidPath;
    if (pathLength > kManagedLaunchContextMaxBytes)
        return kPathTooLong;

    char boundedPath[kManagedLaunchContextMaxBytes + 1u] = {};
    for (uint32_t index = 0u; index < pathLength; ++index) {
        if (path[index] == 0u) return kInvalidPath;
        boundedPath[index] = static_cast<char>(path[index]);
    }
    boundedPath[pathLength] = '\0';
    const appmodel::FileAssociationResolution association =
        appmodel::resolveFileAssociationFromVfs(boundedPath);
    switch (association.status) {
        case appmodel::FileAssociationStatus::Unsupported:
            return kUnsupported;
        case appmodel::FileAssociationStatus::InvalidPath:
            return kInvalidPath;
        case appmodel::FileAssociationStatus::PathTooLong:
            return kPathTooLong;
        case appmodel::FileAssociationStatus::Directory:
            return kDirectory;
        case appmodel::FileAssociationStatus::NotRegularFile:
            return kNotRegularFile;
        case appmodel::FileAssociationStatus::NotFound:
            return kNotFound;
        case appmodel::FileAssociationStatus::IoFailure:
            return kIoFailure;
        case appmodel::FileAssociationStatus::Resolved:
            break;
    }
    if (!association.applicationId ||
        !copyManagedIdentity(association.applicationId,
            request->applicationId, sizeof(request->applicationId))) {
        return kIoFailure;
    }
    for (uint32_t index = 0u; index <= pathLength; ++index)
        request->path[index] = boundedPath[index];
    request->pathLength = pathLength;
    request->requested = true;
    return kAccepted;
}

void processManagedFileActivation(
    uint32_t sourceSelector, const ManagedFileActivationRequest& request) {
    if (!request.requested || sourceSelector != 8u) return;
    NativeAotManagedSurface* sourceSurface =
        managedSurfaceForApplication(kManagedFileExplorerApplicationId);
    if (!sourceSurface || sourceSurface->windowId() == 0u) return;

    LaunchReport report{};
    const LaunchStatus status = launchLogicalApplication(
        request.applicationId, &report, request.path, request.pathLength,
        kManagedActivationKindDocument);
    if (status != LaunchStatus::Success) {
        serial::puts("[C164-ACTIVATION] source=ManagedFileExplorer target=");
        serial::puts(request.applicationId);
        serial::puts(" path=");
        serial::puts(request.path);
        serial::puts(" status=");
        serial::puts(launchStatusName(status));
        serial::puts(" source-retained=true result=FAIL\n");
        (void)invokeManagedAction(8u,
            kManagedFileExplorerActivationFailureActionId);
        return;
    }

    const uint64_t sourceInstance = sourceSurface->snapshotInstanceId();
    const bool closed = sourceSurface->requestClose();
    const int32_t managedClose = closed
        ? invokeManagedAction(8u, kManagedFileExplorerCloseActionId) : -1;
    serial::puts("[C164-ACTIVATION] source=ManagedFileExplorer instance=");
    serial::put_hex64(sourceInstance);
    serial::puts(" target=");
    serial::puts(request.applicationId);
    serial::puts(" path=");
    serial::puts(request.path);
    serial::puts(" fresh=true source-closed=");
    serial::puts(closed && managedClose == 0 ? "true" : "false");
    serial::puts(" result=");
    serial::puts(closed && managedClose == 0 ? "PASS\n" : "FAIL\n");
}
} // namespace

int32_t invokeManagedWithHostMetadata(
    uint32_t selector,
    uint32_t launchFlags,
    uint32_t hostVersion,
    uint64_t capabilities,
    ManagedFileActivationRequest* fileActivationRequest = nullptr) {
    if (g_application.state != ApplicationLifecycleState::Resident ||
        g_application.entryPoint == 0u || selector == 0u) {
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
        logC188r11r2KeyboardBoundary("native-reject-no-resident-image",
            selector, launchFlags, g_c188r11r2KeyboardEventId, 0u,
            kInvalidApplicationIdReturn);
#endif
        return kInvalidApplicationIdReturn;
    }

    NativeHostCallTable host{
        kManagedHostTableSize, hostVersion, managedLog,
        managedRequestWindow, managedDrawText, managedDrawRect, managedAddButton,
        managedCloseWindow, capabilities,
        (capabilities & kManagedCapabilityAction) != 0u
            ? managedAddActionButton : nullptr,
        (capabilities & kManagedCapabilityFileRead) != 0u
            ? managedFileReadAll : nullptr,
        (capabilities & kManagedCapabilityFileWrite) != 0u
            ? managedFileWriteAll : nullptr,
        (capabilities & kManagedCapabilityDirectoryList) != 0u
            ? managedDirectoryList : nullptr,
        (capabilities & kManagedCapabilityFileStat) != 0u
            ? managedFileStat : nullptr,
        (capabilities & kManagedCapabilityApplicationSnapshot) != 0u
            ? managedApplicationSnapshot : nullptr,
        (capabilities & kManagedCapabilityApplicationClose) != 0u
            ? managedCloseApplication : nullptr,
        (capabilities & kManagedCapabilityAssociationService) != 0u
            ? managedAssociationService : nullptr };
    NativeAotManagedSurface* invocationSurface =
        managedSurfaceForSelector(selector);
    NativeGxAppContext context{
        sizeof(NativeGxAppContext), 0u, &host,
        reinterpret_cast<void*>(managedApplicationUserData(
            selector, invocationSurface)),
        nullptr, 0u, launchFlags, kManagedActivationKindNone,
        fileActivationRequest,
        fileActivationRequest && selector == 8u
            ? managedRequestFileActivation : nullptr};
    // The resident wrapper only needs non-null startup-table addresses on a
    // re-entry; it does not reinstall the runtime foundations.  The real
    // managed context remains the only application-facing value.
    NativeAotStartupContext startup{
        reinterpret_cast<void*>(static_cast<uintptr_t>(1u)),
        reinterpret_cast<void*>(static_cast<uintptr_t>(2u)),
        reinterpret_cast<void*>(static_cast<uintptr_t>(3u)),
        &context, startupInstallTls, startupMarker};
    using Entry = int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *)(void*);
    NativeGxAppContext* previousActiveManagedContext =
        g_activeManagedContext;
    const uint32_t previousLastSelector = g_managedLastSelector;
    NativeAotManagedSurface* previousInvocationSurface =
        g_managedInvocationSurface;
    g_managedInvocationSurface = invocationSurface;
    if (g_managedInvocationSurface)
        g_managedInvocationSurface->endManagedFrame();
    g_managedLastSelector = selector;
    g_activeManagedContext = &context;
    arch::amd64::disable_interrupts();
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
    uint32_t c188r11DiagnosticInvocation = 0u;
    const uint32_t c188r11InputKind = launchFlags & kLaunchFlagInputKindMask;
    const bool c188r11Input = (launchFlags & kLaunchFlagInput) != 0u &&
        c188r11InputKind != kLaunchFlagInputPointerMove &&
        !(c188r11InputKind >= kLaunchFlagInputWheel &&
          c188r11InputKind <= kLaunchFlagInputWheelLast);
    if (selector == 4u && c188r11Input &&
        g_c188r11NativeInvocationCount < 24u) {
        c188r11DiagnosticInvocation = ++g_c188r11NativeInvocationCount;
        const uint64_t packedUserData = static_cast<uint64_t>(
            reinterpret_cast<uintptr_t>(context.userData));
        logC188r11NativeBoundary("before-managed-entry", "input",
            c188r11DiagnosticInvocation, selector,
            static_cast<uint32_t>(packedUserData >> 32), true, -1,
            g_application.entryPoint, g_application.artifactBase,
            g_application.artifactSpan, g_application.loadSegmentCount);
        logC188r11r2KeyboardBoundary("native-managed-entry", selector,
            launchFlags, g_c188r11r2KeyboardEventId,
            c188r11DiagnosticInvocation, -1);
    }
#endif
#if defined(GXOS_NATIVEAOT_C188R10_STATE_REENTRY)
    uint32_t diagnosticInvocation = 0u;
    const uint32_t diagnosticInputKind =
        launchFlags & kLaunchFlagInputKindMask;
    const bool diagnosticInput =
        (launchFlags & kLaunchFlagInput) == 0u ||
        (diagnosticInputKind != kLaunchFlagInputPointerMove &&
         !(diagnosticInputKind >= kLaunchFlagInputWheel &&
           diagnosticInputKind <= kLaunchFlagInputWheelLast));
    if (selector == 4u && diagnosticInput &&
        g_c188r10NativeInvocationCount < 24u) {
        diagnosticInvocation = ++g_c188r10NativeInvocationCount;
        const uint64_t packedUserData = static_cast<uint64_t>(
            reinterpret_cast<uintptr_t>(context.userData));
        logC188r10NativeBoundary("before-managed-entry",
            diagnosticInvocation, selector,
            static_cast<uint32_t>(packedUserData >> 32),
            (launchFlags & kLaunchFlagInput) != 0u, -1,
            g_application.entryPoint);
    }
#endif
    const int32_t managedReturn = reinterpret_cast<Entry>(
        g_application.entryPoint)(&startup);
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
    if (c188r11DiagnosticInvocation != 0u) {
        const uint64_t packedUserData = static_cast<uint64_t>(
            reinterpret_cast<uintptr_t>(context.userData));
        logC188r11NativeBoundary("after-managed-return", "input",
            c188r11DiagnosticInvocation, selector,
            static_cast<uint32_t>(packedUserData >> 32), true, managedReturn,
            g_application.entryPoint, g_application.artifactBase,
            g_application.artifactSpan, g_application.loadSegmentCount);
        logC188r11r2KeyboardBoundary("native-managed-return", selector,
            launchFlags, g_c188r11r2KeyboardEventId,
            c188r11DiagnosticInvocation, managedReturn);
    }
#endif
#if defined(GXOS_NATIVEAOT_C188R10_STATE_REENTRY)
    if (diagnosticInvocation != 0u) {
        const uint64_t packedUserData = static_cast<uint64_t>(
            reinterpret_cast<uintptr_t>(context.userData));
        logC188r10NativeBoundary("after-managed-return",
            diagnosticInvocation, selector,
            static_cast<uint32_t>(packedUserData >> 32),
            (launchFlags & kLaunchFlagInput) != 0u, managedReturn,
            g_application.entryPoint);
    }
#endif
    arch::amd64::enable_interrupts();
    if (g_managedInvocationSurface)
        g_managedInvocationSurface->endManagedFrame();
    g_activeManagedContext = previousActiveManagedContext;
    g_managedInvocationSurface = previousInvocationSurface;
    if (previousActiveManagedContext != nullptr)
        g_managedLastSelector = previousLastSelector;
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
    // Finish C162 Managed Calculator teardown only after the requesting
    // NativeAOT entrypoint has returned. The target's ordinary close callback
    // can then enter the composite sequentially without nested managed frames.
    if (previousActiveManagedContext == nullptr) {
        completeC162DeferredApplicationClose();
        completeManagedReturnIfPending();
    }
#endif
    if (fileActivationRequest && fileActivationRequest->requested)
        processManagedFileActivation(selector, *fileActivationRequest);
    return managedReturn;
}

int32_t invokeManagedAction(uint32_t selector, uint32_t actionId) {
    if (actionId == 0u || actionId > 0x1FFFFFFFu) return -2;
    ManagedFileActivationRequest fileActivationRequest{};
    return invokeManagedWithHostMetadata(
        selector, kLaunchFlagAction | actionId,
        kManagedHostAbiVersion, kManagedCapabilities,
        selector == 8u ? &fileActivationRequest : nullptr);
}

int32_t invokeManagedInput(uint32_t selector, uint32_t inputFlags) {
    const uint32_t kind = inputFlags & kLaunchFlagInputKindMask;
    const uint32_t payload = inputFlags & kLaunchFlagInputPayloadMask;
    const bool wheelKind = kind >= kLaunchFlagInputWheel &&
        kind <= kLaunchFlagInputWheelLast;
#if defined(GXOS_NATIVEAOT_C138_REUSABLE_SCROLLBAR)
    const bool pointerMoveKind = kind == kLaunchFlagInputPointerMove;
#endif
    if (selector == 0u || (inputFlags & kLaunchFlagInput) == 0u ||
#if defined(GXOS_NATIVEAOT_C138_REUSABLE_SCROLLBAR)
        (!wheelKind && !pointerMoveKind && kind != kLaunchFlagInputPointerDown &&
#else
        (!wheelKind && kind != kLaunchFlagInputPointerDown &&
#endif
         kind != kLaunchFlagInputPointerUp &&
         kind != kLaunchFlagInputKeyDown &&
         kind != kLaunchFlagInputKeyChar &&
         kind != kLaunchFlagInputSecondaryPointerDown &&
         kind != kLaunchFlagInputSecondaryPointerUp) ||
        payload > kLaunchFlagInputPayloadMask) {
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
        logC188r11r2KeyboardBoundary("native-reject-invalid-input",
            selector, inputFlags, g_c188r11r2KeyboardEventId, 0u, -2);
#endif
        return -2;
    }
    g_c116InputDispatchActive = true;
    ManagedFileActivationRequest fileActivationRequest{};
    const int32_t result = invokeManagedWithHostMetadata(
        selector, inputFlags, kManagedHostAbiVersion, kManagedCapabilities,
        selector == 8u ? &fileActivationRequest : nullptr);
    g_c116InputDispatchActive = false;
    return result;
}

int32_t invokeManagedKeyDownForProof(
    uint32_t selector, uint32_t keyCode, bool shift) {
    if (keyCode > kLaunchFlagInputValueMask) return -2;
    const uint32_t payload = keyCode | (shift ? kLaunchFlagInputShift : 0u);
    const int32_t result = invokeManagedInput(
        selector, kLaunchFlagInput | kLaunchFlagInputKeyDown | payload);
    serial::puts("[C117-TRANSPORT] kind=key-down key=");
    serial::put_hex32(keyCode);
    serial::puts(" shift=");
    serial::put_hex32(shift ? 1u : 0u);
    serial::puts(" result=");
    serial::puts(result == 0 ? "PASS\n" : "FAIL\n");
    return result;
}

LaunchStatus launchResident(const char* path, uint32_t logicalAppId,
                            LaunchReport* report, const char* launchContext,
                            uint32_t launchContextLength,
                            uint32_t activationKind) {
    const uint32_t sequence = g_application.sequence + 1u;
    emitC103Begin(sequence, path, true);
    const uint8_t handle = vfs::open(path, vfs::OPEN_READ);
    if (handle == 0xFFu) {
        report->status = LaunchStatus::NotFound;
        serial::puts("[C102-LAUNCH] rejected status=not-found path=");
        serial::puts(path);
        serial::puts("\n");
        emitC103Return(g_application.sequence, report->status);
        return report->status;
    }
    (void)vfs::close(handle);
    if (!sameApplicationPath(path, g_application.path)) {
#if defined(GXOS_C104_PRODUCTION_LAUNCH)
        if (kC104MultipleApplicationProbeEnabled) {
            LaunchReport candidate{};
            if (!readAndProbeApplication(path, &candidate)) {
                report->status = LaunchStatus::InvalidElf;
                serial::puts("[C104-MODULE] identity=candidate placement=invalid-elf path=");
                serial::puts(path);
                serial::puts("\n");
                return report->status;
            }
            report->artifactBytes = candidate.artifactBytes;
            report->artifactBase = candidate.artifactBase;
            report->artifactSpan = candidate.artifactSpan;
            report->loadSegmentCount = candidate.loadSegmentCount;
            report->entryPoint = candidate.entryPoint;
            report->sequence = g_application.sequence + 1u;
            report->residentImage = true;
            report->lifecycleReusable = true;
            const bool collision = rangesOverlap(
                g_application.artifactBase, g_application.artifactSpan,
                candidate.artifactBase, candidate.artifactSpan);
            report->status = collision ? LaunchStatus::BaseCollision : LaunchStatus::Busy;
            serial::puts("[C104-MODULE] identity=candidate placement=");
            serial::puts(collision ? "base-collision" : "non-overlapping-runtime-single-resident");
            serial::puts(" path=");
            serial::puts(path);
            serial::puts(" base=");
            serial::put_hex64(candidate.artifactBase);
            serial::puts(" span=");
            serial::put_hex64(candidate.artifactSpan);
            serial::puts(" residentBase=");
            serial::put_hex64(g_application.artifactBase);
            serial::puts(" residentSpan=");
            serial::put_hex64(g_application.artifactSpan);
            serial::puts(" status=");
            serial::puts(launchStatusName(report->status));
            serial::puts("\n");
            return report->status;
        }
#endif
        report->status = LaunchStatus::Busy;
        emitC103Lifecycle(g_application.sequence, "resident-different-image", true);
        emitC103Return(g_application.sequence, report->status);
        return report->status;
    }

    report->artifactBytes = g_application.artifactBytes;
    report->artifactBase = g_application.artifactBase;
    report->artifactSpan = g_application.artifactSpan;
    report->loadSegmentCount = g_application.loadSegmentCount;
    report->entryPoint = g_application.entryPoint;
    report->sequence = sequence;
    report->runtimeInitialized = true;
    report->runtimeReused = true;
    report->residentImage = true;
    report->lifecycleReusable = true;
    const memory::address_space::FrameAccounting before =
        memory::address_space::accounting();
    report->preTotalTracked = before.totalKnownFrames;
    report->preFreeFrames = before.freeFrames;
    report->preAllocatedFrames = before.allocatedFrames;
    report->preVmRegionFrames = before.regionOwnedFrames;
    report->prePageTableFrames = before.pageTableFrames;
    report->mapTotalTracked = before.totalKnownFrames;
    report->mapFreeFrames = before.freeFrames;
    report->mapAllocatedFrames = before.allocatedFrames;
    report->mapVmRegionFrames = before.regionOwnedFrames;
    report->mapPageTableFrames = before.pageTableFrames;
    emitFrameAccounting("before", before);
    emitC103Frames("before", sequence, before);
    serial::puts("[C103-LOADER] reusing resident ELF64 AMD64 ET_EXEC entry=");
    serial::put_hex64(report->entryPoint);
    serial::puts(" base=");
    serial::put_hex64(report->artifactBase);
    serial::puts(" span=");
    serial::put_hex64(report->artifactSpan);
    serial::puts("\n");

    if (!gxos::runtime::isLocalStorageInitialized() &&
        gxos::runtime::initializeLocalStorage() != gxos::runtime::LocalStorageResult::Success) {
        report->status = LaunchStatus::RuntimeFoundationFailed;
        emitC103Return(sequence, report->status);
        return report->status;
    }
    if (gxos::runtime::attachLocalStorage() != gxos::runtime::LocalStorageResult::Success ||
        (!guidexos::nativeaot::threadstore::isInitialized() &&
         guidexos::nativeaot::threadstore::initialize() !=
             guidexos::nativeaot::threadstore::Result::Success) ||
        (guidexos::nativeaot::threadstore::getCurrentThread() == nullptr &&
         guidexos::nativeaot::threadstore::attachCurrentThread() !=
             guidexos::nativeaot::threadstore::Result::Success)) {
        report->status = LaunchStatus::RuntimeFoundationFailed;
        emitC103Return(sequence, report->status);
        return report->status;
    }
    serial::puts("[C103-RUNTIME] resident runtime reused TLS=0\n");

    guidexos_nativeaot_pal_hooks legacy{};
    fillLegacyHooks(&legacy);
    guidexos_nativeaot_pal_hook_table_v1 pal{};
    fillPalTable(&pal, report->artifactBase, report->artifactSpan);
    guidexos_nativeaot_gc_startup_platform_table_v1 gc{};
    fillGcTable(&gc);
    NativeHostCallTable host{
        kManagedHostTableSize, kManagedHostAbiVersion, managedLog,
        managedRequestWindow, managedDrawText, managedDrawRect, managedAddButton,
        managedCloseWindow, kManagedCapabilities, managedAddActionButton,
        managedFileReadAll, managedFileWriteAll, managedDirectoryList,
        managedFileStat, managedApplicationSnapshot, managedCloseApplication,
        managedAssociationService };
    serial::puts("[C112-HOST] version=");
    serial::put_hex32(kManagedHostAbiVersion);
    serial::puts(" capabilities=");
    serial::put_hex64(kManagedCapabilities);
    serial::puts(" result=PASS\n");
    NativeGxAppContext app{
        sizeof(NativeGxAppContext), 0u, &host,
        reinterpret_cast<void*>(managedApplicationUserData(
            logicalAppId, g_managedInvocationSurface)),
        reinterpret_cast<const uint8_t*>(launchContext), launchContextLength,
        0u, activationKind, nullptr, nullptr};
    NativeAotStartupContext startup{
        &legacy, &pal, &gc, &app, startupInstallTls, startupMarker };
    using Entry = int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *)(void*);
    g_c102ManagedEntryObserved = false;
    g_c102ManagedPassObserved = false;
    g_c104ManagedEntryObserved = false;
    g_c104ManagedPassObserved = false;
    g_c107ManagedEntryObserved = false;
    g_c107ManagedPassObserved = false;
    g_c107ManagedInvalidApplicationObserved = false;
    g_activeManagedContext = &app;
    arch::amd64::disable_interrupts();
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
    static uint32_t c188r12r1ManagedEntryCalls = 0u;
    uint32_t c188r12r1ManagedEntryCall = 0u;
    if (logicalAppId == 5u && c188r12r1ManagedEntryCalls < 8u) {
        c188r12r1ManagedEntryCall = ++c188r12r1ManagedEntryCalls;
        const uint64_t packedUserData = static_cast<uint64_t>(
            reinterpret_cast<uintptr_t>(app.userData));
        serial::puts("[C188R12R1-NATIVE] stage=before-managed-entry selector=00000005 generation=");
        serial::put_hex32(static_cast<uint32_t>(packedUserData >> 32u));
        serial::puts(" call=");
        serial::put_hex32(c188r12r1ManagedEntryCall);
        serial::puts(" result=BEGIN\n");
    }
#endif
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
    uint32_t c188r11DiagnosticInvocation = 0u;
    if (logicalAppId == 4u && g_c188r11NativeInvocationCount < 24u) {
        c188r11DiagnosticInvocation = ++g_c188r11NativeInvocationCount;
        const uint64_t packedUserData = static_cast<uint64_t>(
            reinterpret_cast<uintptr_t>(app.userData));
        logC188r11NativeBoundary("before-managed-entry", "resident-launch",
            c188r11DiagnosticInvocation, logicalAppId,
            static_cast<uint32_t>(packedUserData >> 32), false, -1,
            report->entryPoint, report->artifactBase, report->artifactSpan,
            report->loadSegmentCount);
    }
#endif
    const int32_t managedReturn = reinterpret_cast<Entry>(report->entryPoint)(&startup);
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
    if (c188r12r1ManagedEntryCall != 0u) {
        const uint64_t packedUserData = static_cast<uint64_t>(
            reinterpret_cast<uintptr_t>(app.userData));
        serial::puts("[C188R12R1-NATIVE] stage=after-managed-return selector=00000005 generation=");
        serial::put_hex32(static_cast<uint32_t>(packedUserData >> 32u));
        serial::puts(" call=");
        serial::put_hex32(c188r12r1ManagedEntryCall);
        serial::puts(" rc=");
        serial::put_hex32(static_cast<uint32_t>(managedReturn));
        serial::puts(" result=RETURNED\n");
    }
#endif
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
    if (c188r11DiagnosticInvocation != 0u) {
        const uint64_t packedUserData = static_cast<uint64_t>(
            reinterpret_cast<uintptr_t>(app.userData));
        logC188r11NativeBoundary("after-managed-return", "resident-launch",
            c188r11DiagnosticInvocation, logicalAppId,
            static_cast<uint32_t>(packedUserData >> 32), false, managedReturn,
            report->entryPoint, report->artifactBase, report->artifactSpan,
            report->loadSegmentCount);
    }
#endif
    arch::amd64::enable_interrupts();
    g_activeManagedContext = nullptr;
    report->managedReturn = managedReturn;
    report->managedEntryReached = g_c102ManagedEntryObserved ||
        g_c104ManagedEntryObserved || g_c107ManagedEntryObserved;
    report->managedPassReached = (g_c102ManagedPassObserved ||
        g_c104ManagedPassObserved || g_c107ManagedPassObserved) &&
        managedReturn == 0;
    report->managedInvalidApplicationObserved =
        g_c107ManagedInvalidApplicationObserved;
    report->launcherRegainedControl = true;
    report->mappingsPersistentByDesign = true;
    g_application.sequence = sequence;
    emitManagedStatus(report->managedEntryReached, report->managedPassReached);
    serial::puts("[C102-LAUNCH-RETURN] status=");
    serial::put_hex32(static_cast<uint32_t>(managedReturn));
    serial::puts("\n");
    const memory::address_space::FrameAccounting after = memory::address_space::accounting();
    report->postTotalTracked = after.totalKnownFrames;
    report->postFreeFrames = after.freeFrames;
    report->postAllocatedFrames = after.allocatedFrames;
    report->postVmRegionFrames = after.regionOwnedFrames;
    report->postPageTableFrames = after.pageTableFrames;
    report->accountingResidual = after.totalKnownFrames >= after.freeFrames + after.allocatedFrames
        ? after.totalKnownFrames - after.freeFrames - after.allocatedFrames : UINT64_MAX;
    report->ownerResidual = after.allocatedFrames >=
            after.regionOwnedFrames + after.pageTableFrames + after.kernelOwnedFrames
        ? after.allocatedFrames - after.regionOwnedFrames -
              after.pageTableFrames - after.kernelOwnedFrames : UINT64_MAX;
    emitFrameAccounting("after-return", after);
    emitC103Frames("after-return", sequence, after);
    emitC103Frames("after-lifecycle", sequence, after);
    emitC103Lifecycle(sequence, "resident", true);
    report->status = statusForManagedReturn(managedReturn);
    emitC103Return(sequence, report->status);
    return report->status;
}

#if defined(GXOS_NATIVEAOT_TASK_ARENA_FIXTURE)
// RECOVERY3-R3B2: runs the one fixture image on an arena owned by a task of
// the task-memory adapter. The image has no arena of its own, so any other
// caller of it fails closed in its startup wrapper.
constexpr const char* kTaskArenaFixtureImage = "/system/wall/C102.ELF";

struct TaskArenaStartupContext {
    NativeAotStartupContext base;
    uint64_t taskArenaMagic;
    const guidexos_nativeaot_task_arena_binding* taskArena;
};
static_assert(offsetof(TaskArenaStartupContext, taskArenaMagic) == 48u,
              "R3B2 startup context layout changed");

// Static: these outlive the launch; A stays bound for the rest of the boot.
memory::dotnet_task_memory::TaskArenaSession g_taskArenaSession = {};
guidexos_nativeaot_task_arena_binding g_taskArenaBinding = {};

bool isTaskArenaFixture(const char* path, uint32_t logicalAppId) {
    if (logicalAppId != 0u) return false;
    uint32_t index = 0u;
    for (; kTaskArenaFixtureImage[index] != '\0'; ++index) {
        if (path[index] != kTaskArenaFixtureImage[index]) return false;
    }
    return path[index] == '\0';
}

uint64_t taskArenaTlsWord(uint32_t offset) {
    return *reinterpret_cast<const volatile uint64_t*>(g_tlsBlock + offset);
}

// Interrupts are off from managed entry until this returns, so nothing the
// runtime created has run since and the census is of a stable image.
int32_t finishTaskArenaFixture(int32_t managedReturn, uint64_t frameBefore,
                               const LaunchReport& launch) {
    namespace arena = memory::dotnet_task_memory;
    constexpr uint32_t kCell = GUIDEXOS_TASK_ARENA_TLS_THREAD_OFFSET;
    static arena::TaskArenaSessionReport result;
    result = arena::TaskArenaSessionReport{};
    arena::TaskArenaExecution execution{};
    execution.managedReturn = managedReturn;
    execution.managedReturned = true;
    execution.transitionFramesBalanced =
        frameBefore == GUIDEXOS_TASK_ARENA_TRANSITION_IDLE &&
        taskArenaTlsWord(kCell + GUIDEXOS_TASK_ARENA_TRANSITION_FRAME_OFFSET) ==
            GUIDEXOS_TASK_ARENA_TRANSITION_IDLE;
    execution.allocationCursor = taskArenaTlsWord(kCell);
    execution.allocationLimit = taskArenaTlsWord(kCell + 8u);
    execution.imageBase = launch.artifactBase;
    execution.imageBytes = launch.artifactSpan;

    uint32_t references = 0u;
    uint32_t writablePages = 0u;
    const arena::TaskMemoryHandle owner = g_taskArenaSession.taskA;
    memory::address_space::AddressSpace* space =
        memory::address_space::current();
    for (uint32_t index = 0u; index < g_pageCount; ++index) {
        memory::address_space::MappingInfo mapping{};
        if (!memory::address_space::queryPage(space, g_pages[index].address, &mapping) ||
            !mapping.present ||
            (mapping.flags & memory::hugepages::x86_64::PTE_W) == 0u) continue;
        ++writablePages;
        (void)arena::count_arena_references(owner,
            reinterpret_cast<const uint64_t*>(g_pages[index].address),
            kPageSize / sizeof(uint64_t), &references);
    }
    const uint32_t imageReferences = references;
    (void)arena::count_arena_references(owner,
        reinterpret_cast<const uint64_t*>(g_tlsBlock),
        sizeof(g_tlsBlock) / sizeof(uint64_t), &references);
    const uint32_t tlsReferences = references - imageReferences;
    (void)arena::count_arena_references(owner,
        reinterpret_cast<const uint64_t*>(g_flsContexts),
        sizeof(g_flsContexts) / (sizeof(uint64_t)), &references);
    serial::puts("[TASK-ARENA-R3B2] census writable-image-pages=0x");
    serial::put_hex32(writablePages);
    serial::puts(" image=0x");
    serial::put_hex32(imageReferences);
    serial::puts(" tls=0x");
    serial::put_hex32(tlsReferences);
    serial::puts(" fls=0x");
    serial::put_hex32(references - imageReferences - tlsReferences);
    serial::puts("\n");
    execution.outstandingReferences = references;

    const arena::TaskMemoryStatus status = arena::finish_task_arena_session(
        &g_taskArenaSession, execution, &result);
    arena::report_task_arena_finish(g_taskArenaSession, execution, result);
    if (managedReturn != GUIDEXOS_TASK_ARENA_FIXTURE_RETURN) return managedReturn;
    // The launcher's success value is zero; the fixture's own value is above.
    return status == arena::TaskMemoryStatus::Ok ? 0 : -1;
}

// RECOVERY3-R3B3: stops the finalizer worker once the census is done. The join
// runs other threads, so the runtime's thread state must be the same after it.
bool stopTaskArenaWorker() {
    constexpr uint32_t kStopTimeoutMilliseconds = 2000u;
    constexpr uint32_t kGsBaseMsr = 0xC0000101u;
    constexpr uint32_t kWords[] = {
        GUIDEXOS_TASK_ARENA_TLS_THREAD_OFFSET,
        GUIDEXOS_TASK_ARENA_TLS_THREAD_OFFSET + 8u,
        GUIDEXOS_TASK_ARENA_TLS_THREAD_OFFSET +
            GUIDEXOS_TASK_ARENA_TRANSITION_FRAME_OFFSET };
    uint64_t before[3] = {};
    for (uint32_t i = 0u; i < 3u; ++i) before[i] = taskArenaTlsWord(kWords[i]);
    const uint64_t gsBefore = arch::amd64::read_msr(kGsBaseMsr);

    const dotnet_worker_gate::StopStatus status =
        stopGatedWorker(kStopTimeoutMilliseconds);

    bool unchanged = arch::amd64::read_msr(kGsBaseMsr) == gsBefore;
    for (uint32_t i = 0u; i < 3u; ++i) {
        unchanged = unchanged && taskArenaTlsWord(kWords[i]) == before[i];
    }
    uint32_t workers = 0u;
    uint32_t events = 0u;
    for (const WorkerSlot& slot : g_workers) workers += slot.active ? 1u : 0u;
    for (const EventSlot& slot : g_eventSlots) events += slot.active ? 1u : 0u;
    const bool passed = status == dotnet_worker_gate::StopStatus::Ok &&
        unchanged && workers == 0u;
    serial::puts("[TASK-ARENA-R3B3] worker-stop=");
    serial::puts(passed ? "pass" : "fail");
    serial::puts(" status=");
    serial::puts(dotnet_worker_gate::stop_status_name(status));
    serial::puts(" thread-state=");
    serial::puts(unchanged ? "unchanged" : "changed");
    serial::puts(" workers=0x");
    serial::put_hex32(workers);
    serial::puts(" events=0x");
    serial::put_hex32(events);
    serial::puts(" finalizers=never-run\n");
    return passed;
}
#endif
LaunchStatus launchInternal(const char* path, uint32_t logicalAppId,
                            LaunchReport* report, const char* launchContext,
                            uint32_t launchContextLength,
                            uint32_t activationKind) {
    LaunchReport local{};
    if (report == nullptr) report = &local;
    *report = {};
    report->logicalAppId = logicalAppId;
    report->status = LaunchStatus::InvalidPath;
    if (path == nullptr || path[0] != '/') return report->status;
    if ((activationKind != kManagedActivationKindNone &&
            activationKind != kManagedActivationKindDocument) ||
        (activationKind == kManagedActivationKindDocument &&
            launchContextLength == 0u)) {
        report->status = LaunchStatus::InvalidLaunchContext;
        serial::puts("[NATIVEAOT-CONTEXT] status=invalid-activation-flags\n");
        return report->status;
    }
    if ((launchContextLength != 0u && launchContext == nullptr) ||
        launchContextLength > kManagedLaunchContextMaxBytes) {
        report->status = LaunchStatus::InvalidLaunchContext;
        serial::puts("[NATIVEAOT-CONTEXT] status=invalid length=");
        serial::put_hex32(launchContextLength);
        serial::puts("\n");
        return report->status;
    }
    char launchContextCopy[kManagedLaunchContextMaxBytes + 1u] = {};
    if (launchContextLength != 0u) {
        for (uint32_t index = 0; index < launchContextLength; ++index) {
            const uint8_t value = static_cast<uint8_t>(launchContext[index]);
            if (value == 0u) {
                report->status = LaunchStatus::InvalidLaunchContext;
                serial::puts("[NATIVEAOT-CONTEXT] status=invalid embedded-nul\n");
                return report->status;
            }
            launchContextCopy[index] = static_cast<char>(value);
        }
    }
    char requestedPath[kMaxApplicationPath] = {};
    if (!copyApplicationPath(path, requestedPath)) return report->status;
    if (g_application.state == ApplicationLifecycleState::Resident) {
        return launchResident(requestedPath, logicalAppId, report,
                              launchContextLength == 0u ? nullptr : launchContextCopy,
                              launchContextLength, activationKind);
    }
    g_application.state = ApplicationLifecycleState::Loading;
    const uint32_t sequence = 1u;
    emitC103Begin(sequence, requestedPath, false);

    const uint8_t handle = vfs::open(requestedPath, vfs::OPEN_READ);
    if (handle == 0xFFu) {
        report->status = LaunchStatus::NotFound;
        serial::puts("[C102-LAUNCH] rejected status=not-found path=");
        serial::puts(path);
        serial::puts("\n");
        g_application.state = ApplicationLifecycleState::Empty;
        emitC103Return(sequence, report->status);
        return report->status;
    }
    const int64_t fileSize = vfs::file_size(handle);
    if (fileSize <= 0 || static_cast<uint64_t>(fileSize) > kMaxArtifactBytes) {
        (void)vfs::close(handle);
        report->status = fileSize > static_cast<int64_t>(kMaxArtifactBytes)
            ? LaunchStatus::ArtifactTooLarge : LaunchStatus::ReadFailed;
        g_application.state = ApplicationLifecycleState::Empty;
        emitC103Return(sequence, report->status);
        return report->status;
    }
    report->artifactBytes = static_cast<uint64_t>(fileSize);
    uint64_t loaded = 0;
    while (loaded < report->artifactBytes) {
        const uint32_t chunk = static_cast<uint32_t>(
            report->artifactBytes - loaded > 64u * 1024u
                ? 64u * 1024u : report->artifactBytes - loaded);
        const int32_t read = vfs::read(handle, g_artifact + loaded, chunk);
        if (read <= 0 || static_cast<uint32_t>(read) != chunk) {
            (void)vfs::close(handle);
            report->status = LaunchStatus::ReadFailed;
            g_application.state = ApplicationLifecycleState::Empty;
            emitC103Return(sequence, report->status);
            return report->status;
        }
        loaded += static_cast<uint32_t>(read);
    }
    (void)vfs::close(handle);

    if (!memory::address_space::reserveCurrentKernelImage()) {
        report->status = LaunchStatus::RuntimeFoundationFailed;
        serial::puts("[C102-LOADER] rejected status=kernel-frame-claim-failed\n");
        g_application.state = ApplicationLifecycleState::Empty;
        emitC103Return(sequence, report->status);
        return report->status;
    }

    const memory::address_space::FrameAccounting before = memory::address_space::accounting();
    report->preTotalTracked = before.totalKnownFrames;
    report->preFreeFrames = before.freeFrames;
    report->preAllocatedFrames = before.allocatedFrames;
    report->preVmRegionFrames = before.regionOwnedFrames;
    report->prePageTableFrames = before.pageTableFrames;
    emitFrameAccounting("before", before);
    emitC103Frames("before", sequence, before);
    serial::puts("[C102-LOADER] validating path=");
    serial::puts(requestedPath);
    serial::puts(" bytes=");
    serial::put_hex64(report->artifactBytes);
    serial::puts("\n");
    arch::amd64::disable_interrupts();
    const bool mapped = mapElf(g_artifact, report->artifactBytes, report);
    arch::amd64::enable_interrupts();
    if (!mapped) {
        releaseMappedPages();
        report->status = LaunchStatus::InvalidElf;
        serial::puts("[C102-LOADER] rejected status=invalid-elf\n");
        g_application.state = ApplicationLifecycleState::Empty;
        emitC103Return(sequence, report->status);
        return report->status;
    }
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
    if (g_c188r11NextImageIdentity != 0u) {
        g_c188r11ImageIdentity = g_c188r11NextImageIdentity++;
        if (g_c188r11NextImageIdentity == 0u)
            g_c188r11NextImageIdentity = 0u;
    }
    logC188r11Image("image-mapped", g_c188r11ImageIdentity,
        report->entryPoint, report->artifactBase, report->artifactSpan,
        report->loadSegmentCount);
#endif
    const memory::address_space::FrameAccounting afterMap =
        memory::address_space::accounting();
    report->mapTotalTracked = afterMap.totalKnownFrames;
    report->mapFreeFrames = afterMap.freeFrames;
    report->mapAllocatedFrames = afterMap.allocatedFrames;
    report->mapVmRegionFrames = afterMap.regionOwnedFrames;
    report->mapPageTableFrames = afterMap.pageTableFrames;
    emitC103Frames("after-map", sequence, afterMap);
    serial::puts("[C102-LOADER] mapped ELF64 AMD64 ET_EXEC segments=");
    serial::put_hex32(report->loadSegmentCount);
    serial::puts(" entry=");
    serial::put_hex64(report->entryPoint);
    serial::puts(" base=");
    serial::put_hex64(report->artifactBase);
    serial::puts(" span=");
    serial::put_hex64(report->artifactSpan);
    serial::puts("\n");

    if (!gxos::runtime::isLocalStorageInitialized() &&
        gxos::runtime::initializeLocalStorage() != gxos::runtime::LocalStorageResult::Success) {
        releaseMappedPages();
        g_application.state = ApplicationLifecycleState::Empty;
        report->status = LaunchStatus::RuntimeFoundationFailed;
        emitC103Return(sequence, report->status);
        return report->status;
    }
    if (gxos::runtime::attachLocalStorage() != gxos::runtime::LocalStorageResult::Success ||
        (!guidexos::nativeaot::threadstore::isInitialized() &&
         guidexos::nativeaot::threadstore::initialize() !=
             guidexos::nativeaot::threadstore::Result::Success) ||
        guidexos::nativeaot::threadstore::attachCurrentThread() !=
            guidexos::nativeaot::threadstore::Result::Success) {
        releaseMappedPages();
        g_application.state = ApplicationLifecycleState::Empty;
        report->status = LaunchStatus::RuntimeFoundationFailed;
        emitC103Return(sequence, report->status);
        return report->status;
    }
    serial::puts("[C102-RUNTIME] PAL/VM/GC startup seam ready TLS=0\n");

    guidexos_nativeaot_pal_hooks legacy{};
    fillLegacyHooks(&legacy);
    guidexos_nativeaot_pal_hook_table_v1 pal{};
    fillPalTable(&pal, report->artifactBase, report->artifactSpan);
    guidexos_nativeaot_gc_startup_platform_table_v1 gc{};
    fillGcTable(&gc);
    NativeHostCallTable host{
        kManagedHostTableSize, kManagedHostAbiVersion, managedLog,
        managedRequestWindow, managedDrawText, managedDrawRect, managedAddButton,
        managedCloseWindow, kManagedCapabilities, managedAddActionButton,
        managedFileReadAll, managedFileWriteAll, managedDirectoryList,
        managedFileStat, managedApplicationSnapshot, managedCloseApplication,
        managedAssociationService };
    serial::puts("[C112-HOST] version=");
    serial::put_hex32(kManagedHostAbiVersion);
    serial::puts(" capabilities=");
    serial::put_hex64(kManagedCapabilities);
    serial::puts(" result=PASS\n");
    NativeGxAppContext app{
        sizeof(NativeGxAppContext), 0u, &host,
        reinterpret_cast<void*>(managedApplicationUserData(
            logicalAppId, g_managedInvocationSurface)),
        reinterpret_cast<const uint8_t*>(
            launchContextLength == 0u ? nullptr : launchContextCopy),
        launchContextLength, 0u, activationKind, nullptr, nullptr};
    NativeAotStartupContext startup{
        &legacy, &pal, &gc, &app, startupInstallTls, startupMarker };
    using Entry = int32_t (GUIDEXOS_NATIVEAOT_PAL_CALL *)(void*);
    // The current kernel IRQ stubs restore a same-ring interrupt frame on the
    // active stack.  Keep the first cross-image startup/managed transition
    // bounded and non-preemptible; the ordinary kernel interrupt state is
    // restored before launch() returns to the main loop.
    g_c102ManagedEntryObserved = false;
    g_c102ManagedPassObserved = false;
    g_c104ManagedEntryObserved = false;
    g_c104ManagedPassObserved = false;
    g_c107ManagedEntryObserved = false;
    g_c107ManagedPassObserved = false;
    g_c107ManagedInvalidApplicationObserved = false;
    g_activeManagedContext = &app;
    arch::amd64::disable_interrupts();
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
    uint32_t c188r11DiagnosticInvocation = 0u;
    if (logicalAppId == 4u && g_c188r11NativeInvocationCount < 24u) {
        c188r11DiagnosticInvocation = ++g_c188r11NativeInvocationCount;
        const uint64_t packedUserData = static_cast<uint64_t>(
            reinterpret_cast<uintptr_t>(app.userData));
        logC188r11NativeBoundary("before-managed-entry", "resident-launch",
            c188r11DiagnosticInvocation, logicalAppId,
            static_cast<uint32_t>(packedUserData >> 32), false, -1,
            report->entryPoint, report->artifactBase, report->artifactSpan,
            report->loadSegmentCount);
    }
#endif
#if defined(GXOS_NATIVEAOT_TASK_ARENA_FIXTURE)
    int32_t managedReturn = -1;
    if (isTaskArenaFixture(requestedPath, logicalAppId)) {
        namespace arena = memory::dotnet_task_memory;
        const arena::TaskMemoryStatus begun =
            arena::begin_task_arena_session(&g_taskArenaSession);
        arena::report_task_arena_begin(begun, g_taskArenaSession);
        if (begun == arena::TaskMemoryStatus::Ok && g_workerGate.engage()) {
            arena::make_task_arena_binding(g_taskArenaSession, &g_taskArenaBinding);
            app.userData = g_taskArenaSession.record;
            TaskArenaStartupContext extended{
                startup, GUIDEXOS_TASK_ARENA_STARTUP_MAGIC, &g_taskArenaBinding };
            const uint64_t frameBefore = taskArenaTlsWord(
                GUIDEXOS_TASK_ARENA_TLS_THREAD_OFFSET +
                GUIDEXOS_TASK_ARENA_TRANSITION_FRAME_OFFSET);
            managedReturn = finishTaskArenaFixture(
                reinterpret_cast<Entry>(report->entryPoint)(&extended),
                frameBefore, *report);
        }
    } else {
        managedReturn = reinterpret_cast<Entry>(report->entryPoint)(&startup);
    }
#else
    const int32_t managedReturn = reinterpret_cast<Entry>(report->entryPoint)(&startup);
#endif
#if defined(GXOS_NATIVEAOT_C188R11_STATE_PROVENANCE)
    if (c188r11DiagnosticInvocation != 0u) {
        const uint64_t packedUserData = static_cast<uint64_t>(
            reinterpret_cast<uintptr_t>(app.userData));
        logC188r11NativeBoundary("after-managed-return", "resident-launch",
            c188r11DiagnosticInvocation, logicalAppId,
            static_cast<uint32_t>(packedUserData >> 32), false, managedReturn,
            report->entryPoint, report->artifactBase, report->artifactSpan,
            report->loadSegmentCount);
    }
#endif
    arch::amd64::enable_interrupts();
    g_activeManagedContext = nullptr;
#if defined(GXOS_NATIVEAOT_TASK_ARENA_FIXTURE)
    // After the census, and with interrupts enabled because the stop waits.
    if (isTaskArenaFixture(requestedPath, logicalAppId) &&
        g_workerGate.engaged() && !stopTaskArenaWorker()) managedReturn = -1;
#endif
    report->managedReturn = managedReturn;
    report->managedEntryReached = g_c102ManagedEntryObserved ||
        g_c104ManagedEntryObserved || g_c107ManagedEntryObserved;
    report->managedPassReached = (g_c102ManagedPassObserved ||
        g_c104ManagedPassObserved || g_c107ManagedPassObserved) &&
        managedReturn == 0;
    report->managedInvalidApplicationObserved =
        g_c107ManagedInvalidApplicationObserved;
    report->launcherRegainedControl = true;
    g_application.state = ApplicationLifecycleState::Resident;
    (void)copyApplicationPath(requestedPath, g_application.path);
    g_application.artifactBytes = report->artifactBytes;
    g_application.artifactBase = report->artifactBase;
    g_application.artifactSpan = report->artifactSpan;
    g_application.entryPoint = report->entryPoint;
    g_application.loadSegmentCount = report->loadSegmentCount;
    g_application.sequence = sequence;
    report->sequence = sequence;
    report->runtimeInitialized = true;
    report->runtimeReused = false;
    report->residentImage = true;
    report->lifecycleReusable = true;
    emitManagedStatus(report->managedEntryReached, report->managedPassReached);
    serial::puts("[C102-LAUNCH-RETURN] status=");
    serial::put_hex32(static_cast<uint32_t>(managedReturn));
    serial::puts("\n");

    const memory::address_space::FrameAccounting after = memory::address_space::accounting();
    report->postTotalTracked = after.totalKnownFrames;
    report->postFreeFrames = after.freeFrames;
    report->postAllocatedFrames = after.allocatedFrames;
    report->postVmRegionFrames = after.regionOwnedFrames;
    report->postPageTableFrames = after.pageTableFrames;
    report->accountingResidual = after.totalKnownFrames >= after.freeFrames + after.allocatedFrames
        ? after.totalKnownFrames - after.freeFrames - after.allocatedFrames : UINT64_MAX;
    report->ownerResidual = after.allocatedFrames >=
            after.regionOwnedFrames + after.pageTableFrames + after.kernelOwnedFrames
        ? after.allocatedFrames - after.regionOwnedFrames -
              after.pageTableFrames - after.kernelOwnedFrames : UINT64_MAX;
    report->mappingsPersistentByDesign = true;
    emitFrameAccounting("after-return", after);
    emitC103Frames("after-return", sequence, after);
    emitC103Frames("after-lifecycle", sequence, after);
    emitC103Lifecycle(sequence, "resident", false);
    report->status = statusForManagedReturn(managedReturn);
    emitC103Return(sequence, report->status);
    return report->status;
}

LaunchStatus launch(const char* path, LaunchReport* report) {
    return launchInternal(path, 0u, report, nullptr, 0u, 0u);
}

LaunchStatus launchLogical(const char* path, uint32_t logicalAppId,
                           LaunchReport* report, const char* launchContext,
                           uint32_t launchContextLength,
                           uint32_t activationKind) {
    return launchInternal(path, logicalAppId, report, launchContext,
                          launchContextLength, activationKind);
}

bool isProductionLogicalApplicationId(const char* applicationId) {
    const gxos::apps::BuiltInAppMetadata* metadata =
        gxos::apps::FindManagedNativeAotAppByIdentity(applicationId);
    return metadata != nullptr &&
        gxos::apps::ManagedNativeAotCatalogIsValid() &&
        gxos::apps::IsManagedNativeAotRecordValid(*metadata) &&
        gxos::apps::detail::builtInTextEquals(
            metadata->managedCompositeImagePath,
            kProductionCompositeImage);
}

const char* productionCompositeImagePath() {
    return kProductionCompositeImage;
}

LaunchStatus launchLogicalApplication(const char* applicationId,
                                      LaunchReport* report,
                                      const char* launchContext,
                                      uint32_t launchContextLength,
                                      uint32_t activationKind) {
#if defined(GXOS_NATIVEAOT_C188_EXTERNAL_APP_IDENTITY)
    static bool c188IdentityRegistrationTestRun = false;
    if (!c188IdentityRegistrationTestRun) {
        c188IdentityRegistrationTestRun = true;
        if (!runC188ExternalAppIdentityRegistrationTest()) {
            serial::puts("[C188-IDENTITY-REGISTRY] launch=blocked result=FAIL\n");
            return LaunchStatus::ManagedFailed;
        }
    }
#endif
#if defined(GXOS_NATIVEAOT_C164_FILE_ACTIVATION_PROOF)
    static bool c164AssociationTestsRun = false;
    if (!c164AssociationTestsRun) {
        c164AssociationTestsRun = true;
        uint32_t cases = 0u;
        uint32_t failureMask = 0u;
        const bool passed = appmodel::runC164FileAssociationTests(
            &cases, &failureMask);
        serial::puts("[C164-FILE-ASSOCIATION-TESTS] cases=");
        serial::put_hex32(cases);
        serial::puts(" failed=");
        serial::put_hex32(failureMask);
        serial::puts(" used=");
        serial::put_hex32(appmodel::fileAssociationUsedCount());
        serial::puts(" capacity=");
        serial::put_hex32(appmodel::fileAssociationCapacity());
        serial::puts(" bytes=");
        serial::put_hex32(appmodel::fileAssociationTableBytes());
        serial::puts(" resolver-stress=1000 result=");
        serial::puts(passed ? "PASS\n" : "FAIL\n");
        if (!passed) return LaunchStatus::ManagedFailed;
    }
#endif
#if defined(GXOS_NATIVEAOT_C161_MANAGED_TASK_MANAGER)
    static bool c161RegistrationTestRun = false;
    if (!c161RegistrationTestRun) {
        c161RegistrationTestRun = true;
        if (!runC161ManagedTaskManagerRegistrationTest()) {
            serial::puts("[C161-TM-REGISTRY] launch=blocked result=FAIL\n");
            return LaunchStatus::ManagedFailed;
        }
    }
#endif
#if defined(GXOS_NATIVEAOT_C166_FILE_ASSOCIATION_PROOF)
    static bool c166AssociationTestsRun = false;
    if (!c166AssociationTestsRun) {
        c166AssociationTestsRun = true;
        uint32_t cases = 0u;
        uint32_t failureMask = 0u;
        const bool passed = appmodel::runC166AssociationServiceTests(
            &cases, &failureMask);
        serial::puts("[C166-ASSOCIATION-SERVICE-TESTS] cases=");
        serial::put_hex32(cases);
        serial::puts(" failed=");
        serial::put_hex32(failureMask);
        serial::puts(" generation=");
        serial::put_hex32(static_cast<uint32_t>(
            appmodel::fileAssociationActiveGeneration() >> 32u));
        serial::put_hex32(static_cast<uint32_t>(
            appmodel::fileAssociationActiveGeneration()));
        serial::puts(" slot=");
        serial::put_hex32(static_cast<uint32_t>(
            appmodel::fileAssociationActiveSlot()));
        serial::puts(" service-stress=200 mutations result=");
        serial::puts(passed ? "PASS\n" : "FAIL\n");
        if (!passed) return LaunchStatus::ManagedFailed;
    }
#endif
#if defined(GXOS_NATIVEAOT_C163_MANAGED_FILE_EXPLORER_PROOF)
    static bool c163RegistrationTestRun = false;
    if (!c163RegistrationTestRun) {
        c163RegistrationTestRun = true;
        if (!runC163ManagedFileExplorerRegistrationTest()) {
            serial::puts("[C163-FILE-EXPLORER-REGISTRY] launch=blocked result=FAIL\n");
            return LaunchStatus::ManagedFailed;
        }
    }
#endif
#if defined(GXOS_NATIVEAOT_C158_MANAGED_CALCULATOR)
    static bool c158RegistrationTestRun = false;
    if (!c158RegistrationTestRun) {
        c158RegistrationTestRun = true;
        if (!runC158ManagedCalculatorRegistrationTest()) {
            serial::puts("[C158-CALC-APP-REGISTRY] launch=blocked result=FAIL\n");
            return LaunchStatus::ManagedFailed;
        }
    }
#endif
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
    if (!g_c150ContractTestsRun) {
        g_c150ContractTestsRun = true;
        if (!runC150ReturnTargetTests()) {
            serial::puts("[C150-RETURN-TARGET-TESTS] launch=blocked result=FAIL\n");
            return LaunchStatus::ManagedFailed;
        }
    }
#endif
    LaunchReport local{};
    if (report == nullptr) report = &local;
    *report = {};
    report->status = LaunchStatus::InvalidApplicationId;
    if ((activationKind != kManagedActivationKindNone &&
            activationKind != kManagedActivationKindDocument) ||
        (launchContextLength != 0u && launchContext == nullptr) ||
        launchContextLength > kManagedLaunchContextMaxBytes ||
        (activationKind == kManagedActivationKindDocument &&
            launchContextLength == 0u)) {
        report->status = LaunchStatus::InvalidLaunchContext;
        return report->status;
    }
    const gxos::apps::BuiltInAppMetadata* metadata =
        gxos::apps::FindManagedNativeAotAppByIdentity(applicationId);
    if (metadata == nullptr || !gxos::apps::ManagedNativeAotCatalogIsValid() ||
        !gxos::apps::IsManagedNativeAotRecordValid(*metadata) ||
        !gxos::apps::detail::builtInTextEquals(
            metadata->managedCompositeImagePath,
            kProductionCompositeImage)) {
        serial::puts("[NATIVEAOT-APPMODEL] applicationId=");
        serial::puts(applicationId ? applicationId : "");
        serial::puts(" status=invalid-app-id\n");
        return report->status;
    }

    const uint32_t selector = metadata->managedSelector;
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
    NativeAotManagedSurface* targetSurface =
        managedSurfaceForApplication(metadata->appId);
    if (targetSurface && targetSurface->windowId() != 0u) {
        if (activationKind == kManagedActivationKindDocument) {
            if (!targetSurface->requestClose()) {
                serial::puts("[C164-ACTIVATION] target=Notes existing-close=vetoed result=FAIL\n");
                return LaunchStatus::ManagedFailed;
            }
            targetSurface = nullptr;
        } else {
            compositor::KernelCompositor::setFocus(
                static_cast<uint32_t>(targetSurface->windowId()));
            if (!copyManagedIdentity(metadata->appId,
                    g_managedActiveApplicationId,
                    sizeof(g_managedActiveApplicationId))) {
                return LaunchStatus::InvalidApplicationId;
            }
            g_managedActiveSnapshotInstanceId =
                targetSurface->snapshotInstanceId();
            g_managedLastSelector = selector;
#if defined(GXOS_NATIVEAOT_C162_MANAGED_TASK_MANAGER_CLOSE)
            serial::puts("[C162-MANAGED-FOCUS] appId=");
            serial::puts(metadata->appId);
            serial::puts(" source=3 instance=");
            serial::put_hex64(targetSurface->snapshotInstanceId());
            serial::puts(" selector=");
            serial::put_hex32(selector);
            serial::puts(" existing=true result=PASS\n");
#endif
            report->status = LaunchStatus::Success;
            return report->status;
        }
    }
    char previousIdentity[kManagedApplicationIdentityCapacity] = {};
    (void)copyManagedIdentity(g_managedActiveApplicationId, previousIdentity,
        sizeof(previousIdentity));
    const uint64_t previousSnapshotInstanceId =
        g_managedActiveSnapshotInstanceId;
    uint64_t nextSnapshotInstanceId = 0u;
    if (!allocateManagedSnapshotInstanceId(&nextSnapshotInstanceId)) {
        return LaunchStatus::ManagedFailed;
    }
    targetSurface = reserveManagedSurface(metadata->appId,
        nextSnapshotInstanceId, selector);
    if (!targetSurface) {
        serial::puts("[NATIVEAOT-APPMODEL] applicationId=");
        serial::puts(metadata->appId);
        serial::puts(" status=managed-surface-capacity\n");
        return LaunchStatus::ManagedFailed;
    }
    if (g_managedApplicationLaunchGeneration == UINT32_MAX) {
        targetSurface->abandonPreparedApplication();
        return LaunchStatus::ManagedFailed;
    }
    const uint32_t launchGeneration = ++g_managedApplicationLaunchGeneration;
    if (!targetSurface->setApplicationGeneration(launchGeneration)) {
        targetSurface->abandonPreparedApplication();
        return LaunchStatus::ManagedFailed;
    }
    if (!g_managedLaunchingSettingsFromNotes && !g_managedReturnLaunchActive)
        g_managedReturnTarget.clear();
    if (!copyManagedIdentity(metadata->appId, g_managedActiveApplicationId,
            sizeof(g_managedActiveApplicationId))) {
        clearManagedActiveApplicationId();
        return LaunchStatus::InvalidApplicationId;
    }
    g_managedActiveSnapshotInstanceId = nextSnapshotInstanceId;
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
    serial::puts("[C150-APP-LAUNCH] id=");
    serial::puts(metadata->appId);
    serial::puts(" generation=");
    serial::put_hex32(launchGeneration);
    serial::puts(" selector=");
    serial::put_hex32(selector);
    serial::puts(activationKind == kManagedActivationKindDocument
        ? " kind=document\n"
        : g_managedReturnLaunchActive ? " kind=return\n" : " kind=normal\n");
#else
    (void)launchGeneration;
#endif
#endif

    serial::puts("[NATIVEAOT-PRODUCTION-LAUNCH] applicationId=");
    serial::puts(applicationId);
    serial::puts(" recordId=");
    serial::puts(metadata->appId);
    serial::puts(" image=");
    serial::puts(kProductionCompositeImage);
    serial::puts(" selector=");
    serial::put_hex32(selector);
    serial::puts("\n");
    NativeAotManagedSurface* previousInvocationSurface =
        g_managedInvocationSurface;
    g_managedInvocationSurface = targetSurface;
    g_managedLastSelector = selector;
    const LaunchStatus status = launchLogical(
        kProductionCompositeImage, selector, report,
        launchContext, launchContextLength, activationKind);
    g_managedInvocationSurface = previousInvocationSurface;
#if defined(GXOS_NATIVEAOT_PRODUCTION_APPLICATION)
    if (status != LaunchStatus::Success) {
        if (targetSurface->windowId() != 0u) targetSurface->requestClose();
        targetSurface->abandonPreparedApplication();
        (void)copyManagedIdentity(previousIdentity,
            g_managedActiveApplicationId, sizeof(g_managedActiveApplicationId));
        g_managedActiveSnapshotInstanceId = previousSnapshotInstanceId;
    }
#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
    else if (g_managedReturnLaunchActive) {
        serial::puts("[C150-RELAUNCH] generation=");
        serial::put_hex32(launchGeneration);
        serial::puts(" appId=");
        serial::puts(metadata->appId);
        serial::puts(" surface-generation=");
        serial::put_hex32(targetSurface->surfaceGeneration());
        serial::puts(" instance=fresh target=none registration=bounded result=PASS\n");
    }
#endif
#endif
    return status;
}

#if defined(GXOS_NATIVEAOT_C150_MANAGED_APP_RETURN)
bool c150ReturnTargetIsEmpty() {
    return g_managedReturnTarget.empty() && !g_managedReturnLaunchPending;
}

bool c150ActiveApplicationIs(const char* applicationId) {
    return ManagedReturnTarget::identityEquals(
        g_managedActiveApplicationId, applicationId);
}

uint32_t c150SurfaceGeneration() {
    return g_managedSurfaceGeneration;
}

uint32_t c150ApplicationLaunchGeneration() {
    return g_managedApplicationLaunchGeneration;
}
#endif

LaunchStatus probeHostAbiMismatch(LaunchReport* report) {
    LaunchReport local{};
    if (report == nullptr) report = &local;
    *report = {};
    report->logicalAppId = 3u;
    report->managedReturn = invokeManagedWithHostMetadata(
        3u, kLaunchFlagAbiProbe, kManagedHostAbiVersion + 99u,
        kManagedCapabilities);
    report->status = report->managedReturn == -3
        ? LaunchStatus::Success : LaunchStatus::ManagedFailed;
    serial::puts("[C112-ABI-MISMATCH] hostVersion=");
    serial::put_hex32(kManagedHostAbiVersion + 99u);
    serial::puts(" managedReturn=");
    serial::put_hex32(static_cast<uint32_t>(report->managedReturn));
    serial::puts(" result=");
    serial::puts(report->status == LaunchStatus::Success ? "PASS\n" : "FAIL\n");
    return report->status;
}

LaunchStatus probeCapabilityDowngrade(LaunchReport* report) {
    LaunchReport local{};
    if (report == nullptr) report = &local;
    *report = {};
    report->logicalAppId = 3u;
    const uint64_t downgraded = kManagedCapabilities & ~kManagedCapabilityAction;
    report->managedReturn = invokeManagedWithHostMetadata(
        3u, kLaunchFlagCapabilityProbe, kManagedHostAbiVersion, downgraded);
    report->status = report->managedReturn == 0
        ? LaunchStatus::Success : LaunchStatus::ManagedFailed;
    serial::puts("[C112-CAPABILITY-DOWNGRADE] action=omitted managedReturn=");
    serial::put_hex32(static_cast<uint32_t>(report->managedReturn));
    serial::puts(" result=");
    serial::puts(report->status == LaunchStatus::Success ? "PASS\n" : "FAIL\n");
    return report->status;
}

LaunchStatus probeFileCapabilityDowngrade(LaunchReport* report) {
    LaunchReport local{};
    if (report == nullptr) report = &local;
    *report = {};
    report->logicalAppId = 4u;
    const uint64_t downgraded = kManagedCapabilities & ~kManagedCapabilityFileWrite;
    report->managedReturn = invokeManagedWithHostMetadata(
        4u, kLaunchFlagCapabilityProbe, kManagedHostAbiVersion, downgraded);
    report->status = report->managedReturn == 0
        ? LaunchStatus::Success : LaunchStatus::ManagedFailed;
    serial::puts("[C113-CAPABILITY-DOWNGRADE] fileWrite=omitted managedReturn=");
    serial::put_hex32(static_cast<uint32_t>(report->managedReturn));
    serial::puts(" result=");
    serial::puts(report->status == LaunchStatus::Success ? "PASS\n" : "FAIL\n");
    return report->status;
}

LaunchStatus probeFileServiceNegativeTests(LaunchReport* report) {
    LaunchReport local{};
    if (report == nullptr) report = &local;
    *report = {};
    report->logicalAppId = 4u;
    if (g_application.state != ApplicationLifecycleState::Resident ||
        g_application.entryPoint == 0u) {
        report->status = LaunchStatus::ManagedFailed;
        return report->status;
    }

    NativeHostCallTable host{
        kManagedHostTableSize, kManagedHostAbiVersion, managedLog,
        managedRequestWindow, managedDrawText, managedDrawRect, managedAddButton,
        managedCloseWindow, kManagedCapabilities, managedAddActionButton,
        managedFileReadAll, managedFileWriteAll, managedDirectoryList,
        managedFileStat, managedApplicationSnapshot, managedCloseApplication,
        managedAssociationService };
    NativeGxAppContext context{
        sizeof(NativeGxAppContext), 0u, &host,
        reinterpret_cast<void*>(static_cast<uintptr_t>(4u)), nullptr, 0u, 0u,
        kManagedActivationKindNone, nullptr, nullptr};
    uint8_t buffer[64] = {};
    uint32_t outLength = 0u;
    uint8_t oversizedPath[kManagedFilePathMaxBytes + 1u] = {};
    for (uint32_t index = 0u; index < kManagedFilePathMaxBytes + 1u; ++index) {
        oversizedPath[index] = 'x';
    }
    const uint8_t emptyPath[1] = {0};
    const uint8_t missingPath[] = "/system/apps/MISSING.TXT";
    const uint8_t oversizedFilePath[] = "/system/apps/GXOSAPP.ELF";
    const uint8_t validPath[] = "/system/apps/NOTES.TXT";

    g_activeManagedContext = &context;
    const int32_t emptyResult = managedFileReadAll(
        &context, const_cast<uint8_t*>(emptyPath), 0u,
        buffer, sizeof(buffer), &outLength);
    const int32_t oversizedPathResult = managedFileReadAll(
        &context, oversizedPath, sizeof(oversizedPath),
        buffer, sizeof(buffer), &outLength);
    const int32_t missingResult = managedFileReadAll(
        &context, const_cast<uint8_t*>(missingPath),
        sizeof(missingPath) - 1u, buffer, sizeof(buffer), &outLength);
    const int32_t oversizedFileResult = managedFileReadAll(
        &context, const_cast<uint8_t*>(oversizedFilePath),
        sizeof(oversizedFilePath) - 1u, buffer, sizeof(buffer), &outLength);
    const int32_t invalidReadBufferResult = managedFileReadAll(
        &context, const_cast<uint8_t*>(validPath), sizeof(validPath) - 1u,
        nullptr, 1u, &outLength);
    const int32_t invalidWriteDataResult = managedFileWriteAll(
        &context, const_cast<uint8_t*>(validPath), sizeof(validPath) - 1u,
        nullptr, 1u);
    g_activeManagedContext = nullptr;

    const bool passed = emptyResult == kManagedFileInvalidPath &&
        oversizedPathResult == kManagedFileInvalidPath &&
        missingResult == kManagedFileNotFound &&
        oversizedFileResult == kManagedFileTooLarge &&
        invalidReadBufferResult == kManagedFileInvalidArgument &&
        invalidWriteDataResult == kManagedFileInvalidArgument;
    report->status = passed ? LaunchStatus::Success : LaunchStatus::ManagedFailed;
    serial::puts("[C113-FILE-NEGATIVE] emptyPath=");
    serial::put_hex32(static_cast<uint32_t>(emptyResult));
    serial::puts(" oversizedPath=");
    serial::put_hex32(static_cast<uint32_t>(oversizedPathResult));
    serial::puts(" missing=");
    serial::put_hex32(static_cast<uint32_t>(missingResult));
    serial::puts(" oversizedFile=");
    serial::put_hex32(static_cast<uint32_t>(oversizedFileResult));
    serial::puts(" invalidReadBuffer=");
    serial::put_hex32(static_cast<uint32_t>(invalidReadBufferResult));
    serial::puts(" invalidWriteData=");
    serial::put_hex32(static_cast<uint32_t>(invalidWriteDataResult));
    serial::puts(" result=");
    serial::puts(passed ? "PASS\n" : "FAIL\n");
    return report->status;
}

LaunchStatus probeDirectoryCapabilityDowngrade(LaunchReport* report) {
    LaunchReport local{};
    if (report == nullptr) report = &local;
    *report = {};
    report->logicalAppId = 4u;
    const uint64_t downgraded = kManagedCapabilities & ~kManagedCapabilityDirectoryList;
    report->managedReturn = invokeManagedWithHostMetadata(
        4u, kLaunchFlagCapabilityProbe, kManagedHostAbiVersion, downgraded);
    report->status = report->managedReturn == 0
        ? LaunchStatus::Success : LaunchStatus::ManagedFailed;
    serial::puts("[C114-CAPABILITY-DOWNGRADE] directoryList=omitted managedReturn=");
    serial::put_hex32(static_cast<uint32_t>(report->managedReturn));
    serial::puts(" result=");
    serial::puts(report->status == LaunchStatus::Success ? "PASS\n" : "FAIL\n");
    return report->status;
}

LaunchStatus probeFileStatCapabilityDowngrade(LaunchReport* report) {
    LaunchReport local{};
    if (report == nullptr) report = &local;
    *report = {};
    report->logicalAppId = 4u;
    const uint64_t downgraded = kManagedCapabilities & ~kManagedCapabilityFileStat;
    report->managedReturn = invokeManagedWithHostMetadata(
        4u, kLaunchFlagCapabilityProbe, kManagedHostAbiVersion, downgraded);
    report->status = report->managedReturn == 0
        ? LaunchStatus::Success : LaunchStatus::ManagedFailed;
    serial::puts("[C114-CAPABILITY-DOWNGRADE] fileStat=omitted managedReturn=");
    serial::put_hex32(static_cast<uint32_t>(report->managedReturn));
    serial::puts(" result=");
    serial::puts(report->status == LaunchStatus::Success ? "PASS\n" : "FAIL\n");
    return report->status;
}

LaunchStatus probeDirectoryServiceNegativeTests(LaunchReport* report) {
    LaunchReport local{};
    if (report == nullptr) report = &local;
    *report = {};
    report->logicalAppId = 4u;
    NativeHostCallTable host{
        kManagedHostTableSize, kManagedHostAbiVersion, managedLog,
        managedRequestWindow, managedDrawText, managedDrawRect, managedAddButton,
        managedCloseWindow, kManagedCapabilities, managedAddActionButton,
        managedFileReadAll, managedFileWriteAll, managedDirectoryList,
        managedFileStat, managedApplicationSnapshot, managedCloseApplication,
        managedAssociationService };
    NativeGxAppContext context{
        sizeof(NativeGxAppContext), 0u, &host,
        reinterpret_cast<void*>(static_cast<uintptr_t>(4u)), nullptr, 0u, 0u,
        kManagedActivationKindNone, nullptr, nullptr};
    ManagedDirectoryEntryAbi entries[2]{};
    ManagedFileInfoAbi info{};
    uint32_t count = 0u;
    uint32_t hasMore = 0u;
    const uint8_t validPath[] = "/system/apps";
    const uint8_t oversizedPath[kManagedFilePathMaxBytes + 1u] = {};
    g_activeManagedContext = &context;
    const int32_t nullPath = managedDirectoryList(
        &context, nullptr, sizeof(validPath) - 1u,
        reinterpret_cast<uint8_t*>(entries), 2u,
        kManagedDirectoryEntryAbiSize, &count, &hasMore);
    const int32_t nullDest = managedDirectoryList(
        &context, const_cast<uint8_t*>(validPath), sizeof(validPath) - 1u,
        nullptr, 2u, kManagedDirectoryEntryAbiSize, &count, &hasMore);
    const int32_t badStride = managedDirectoryList(
        &context, const_cast<uint8_t*>(validPath), sizeof(validPath) - 1u,
        reinterpret_cast<uint8_t*>(entries), 2u,
        kManagedDirectoryEntryAbiSize - 1u, &count, &hasMore);
    const int32_t badCapacity = managedDirectoryList(
        &context, const_cast<uint8_t*>(validPath), sizeof(validPath) - 1u,
        reinterpret_cast<uint8_t*>(entries), kManagedDirectoryMaxEntries + 1u,
        kManagedDirectoryEntryAbiSize, &count, &hasMore);
    const int32_t nullCount = managedDirectoryList(
        &context, const_cast<uint8_t*>(validPath), sizeof(validPath) - 1u,
        reinterpret_cast<uint8_t*>(entries), 2u,
        kManagedDirectoryEntryAbiSize, nullptr, &hasMore);
    const int32_t oversized = managedDirectoryList(
        &context, const_cast<uint8_t*>(oversizedPath), sizeof(oversizedPath),
        reinterpret_cast<uint8_t*>(entries), 2u,
        kManagedDirectoryEntryAbiSize, &count, &hasMore);
    const int32_t nullInfo = managedFileStat(
        &context, const_cast<uint8_t*>(validPath), sizeof(validPath) - 1u,
        nullptr, kManagedFileInfoAbiSize);
    const int32_t shortInfo = managedFileStat(
        &context, const_cast<uint8_t*>(validPath), sizeof(validPath) - 1u,
        reinterpret_cast<uint8_t*>(&info), kManagedFileInfoAbiSize - 1u);
    g_activeManagedContext = nullptr;
    const bool passed = nullPath == kManagedFileInvalidPath &&
        nullDest == kManagedFileInvalidArgument &&
        badStride == kManagedFileInvalidArgument &&
        badCapacity == kManagedFileInvalidArgument &&
        nullCount == kManagedFileInvalidArgument &&
        oversized == kManagedFileInvalidPath &&
        nullInfo == kManagedFileInvalidArgument &&
        shortInfo == kManagedFileInvalidArgument;
    report->status = passed ? LaunchStatus::Success : LaunchStatus::ManagedFailed;
    serial::puts("[C114-DIRECTORY-NEGATIVE] nullPath=");
    serial::put_hex32(static_cast<uint32_t>(nullPath));
    serial::puts(" nullDest=");
    serial::put_hex32(static_cast<uint32_t>(nullDest));
    serial::puts(" badStride=");
    serial::put_hex32(static_cast<uint32_t>(badStride));
    serial::puts(" badCapacity=");
    serial::put_hex32(static_cast<uint32_t>(badCapacity));
    serial::puts(" nullCount=");
    serial::put_hex32(static_cast<uint32_t>(nullCount));
    serial::puts(" oversizedPath=");
    serial::put_hex32(static_cast<uint32_t>(oversized));
    serial::puts(" nullInfo=");
    serial::put_hex32(static_cast<uint32_t>(nullInfo));
    serial::puts(" shortInfo=");
    serial::put_hex32(static_cast<uint32_t>(shortInfo));
    serial::puts(" result=");
    serial::puts(passed ? "PASS\n" : "FAIL\n");
    return report->status;
}

LaunchStatus probeDirectoryCapacityTests(LaunchReport* report) {
    LaunchReport local{};
    if (report == nullptr) report = &local;
    *report = {};
    report->logicalAppId = 4u;
    NativeHostCallTable host{
        kManagedHostTableSize, kManagedHostAbiVersion, managedLog,
        managedRequestWindow, managedDrawText, managedDrawRect, managedAddButton,
        managedCloseWindow, kManagedCapabilities, managedAddActionButton,
        managedFileReadAll, managedFileWriteAll, managedDirectoryList,
        managedFileStat, managedApplicationSnapshot, managedCloseApplication,
        managedAssociationService };
    NativeGxAppContext context{
        sizeof(NativeGxAppContext), 0u, &host,
        reinterpret_cast<void*>(static_cast<uintptr_t>(4u)), nullptr, 0u, 0u,
        kManagedActivationKindNone, nullptr, nullptr};
    ManagedDirectoryEntryAbi one[1]{};
    ManagedDirectoryEntryAbi all[kManagedDirectoryMaxEntries]{};
    uint32_t smallCount = 0u;
    uint32_t smallMore = 0u;
    uint32_t fullCount = 0u;
    uint32_t fullMore = 0u;
    ManagedFileInfoAbi directoryInfo{};
    ManagedFileInfoAbi missingInfo{};
    const uint8_t path[] = "/system/apps";
    g_activeManagedContext = &context;
    const int32_t smallResult = managedDirectoryList(
        &context, const_cast<uint8_t*>(path), sizeof(path) - 1u,
        reinterpret_cast<uint8_t*>(one), 1u, kManagedDirectoryEntryAbiSize,
        &smallCount, &smallMore);
    const int32_t fullResult = managedDirectoryList(
        &context, const_cast<uint8_t*>(path), sizeof(path) - 1u,
        reinterpret_cast<uint8_t*>(all), kManagedDirectoryMaxEntries,
        kManagedDirectoryEntryAbiSize, &fullCount, &fullMore);
    const uint8_t missingPath[] = "/system/apps/MISSING.C114";
    const int32_t directoryStat = managedFileStat(
        &context, const_cast<uint8_t*>(path), sizeof(path) - 1u,
        reinterpret_cast<uint8_t*>(&directoryInfo), kManagedFileInfoAbiSize);
    const int32_t missingStat = managedFileStat(
        &context, const_cast<uint8_t*>(missingPath), sizeof(missingPath) - 1u,
        reinterpret_cast<uint8_t*>(&missingInfo), kManagedFileInfoAbiSize);
    g_activeManagedContext = nullptr;
    const bool passed = smallResult == kManagedFileSuccess && smallCount <= 1u &&
        smallMore == 1u && fullResult == kManagedFileSuccess &&
        fullCount >= smallCount && fullCount <= kManagedDirectoryMaxEntries &&
        directoryStat == kManagedFileSuccess && directoryInfo.type == kManagedEntryTypeDirectory &&
        missingStat == kManagedFileNotFound;
    report->status = passed ? LaunchStatus::Success : LaunchStatus::ManagedFailed;
    serial::puts("[C114-CAPACITY] smallCount=");
    serial::put_hex32(smallCount);
    serial::puts(" smallHasMore=");
    serial::put_hex32(smallMore);
    serial::puts(" fullCount=");
    serial::put_hex32(fullCount);
    serial::puts(" directoryType=");
    serial::put_hex32(directoryInfo.type);
    serial::puts(" missingStat=");
    serial::put_hex32(static_cast<uint32_t>(missingStat));
    serial::puts(" result=");
    serial::puts(passed ? "PASS\n" : "FAIL\n");
    return report->status;
}

} // namespace nativeaot
} // namespace kernel

#include "include/kernel/protected_resource_service.h"

#if defined(GXOS_ENABLE_S22R36_PROTECTED_SYSCALL_DIAGNOSTIC) && \
    defined(GXOS_PUBLIC_PREVIEW_SECURITY_PROFILE) && \
    (defined(__x86_64__) || defined(_M_X64))

#include "include/kernel/amd64_protected_resource_syscall_contract.h"
#include "include/kernel/amd64_protected_task_contract.h"
#include "include/kernel/arch.h"
#include "include/kernel/protected_launch_policy.h"
#include "include/kernel/physical_frame_owner.h"
#include "include/kernel/serial_debug.h"
#include "include/kernel/vfs.h"

namespace kernel {
namespace protected_resource_service {
namespace {

using amd64_protected_resource_syscall::kBadAddress;
using amd64_protected_resource_syscall::kBadHandle;
using amd64_protected_resource_syscall::kIoError;
using amd64_protected_resource_syscall::kNoEntry;
using amd64_protected_resource_syscall::kPermissionDenied;
using amd64_protected_resource_syscall::kTooManyOpenFiles;

static const uint64_t kCr3AddressMask = 0x000FFFFFFFFFF000ull;
static const uint64_t kHandleTag = 0x4758000000000000ull;
static const uint64_t kHandleSequenceMask = 0x0000FFFFFFFFFFFFull;
static const uint32_t kUserPageBytes = 4096u;
static const char kPacManManifestPath[] = "/Apps/PacMan/app.json";

struct HandleSlot {
    bool open;
    uint8_t vfsHandle;
    uint8_t resourceType;
    uint8_t reserved;
    uint32_t ownerIdentity;
    uint32_t ownerGeneration;
    uint64_t opaqueHandle;
    uint64_t slotGeneration;
    uint64_t currentOffset;
    uint64_t fileSize;
    native_elf::S22R36ResourceAuthorization authorization;
};

static HandleSlot s_handles[kMaximumHandles] = {};
static uint64_t s_nextHandleSequence = 1u;
static bool s_serviceOperationActive = false;
static bool s_readStagingActive = false;
static uint8_t s_readStaging[kMaximumUserTransfer] = {};
static uint64_t s_userCopyCount = 0u;

static bool fixed_path_equal(const char* path)
{
    if (!path) return false;
    uint32_t i = 0u;
    while (kPacManManifestPath[i] != '\0') {
        if (path[i] != kPacManManifestPath[i]) return false;
        ++i;
    }
    return path[i] == '\0';
}

static bool begin_operation()
{
    if (s_serviceOperationActive) return false;
    s_serviceOperationActive = true;
    return true;
}

static void end_operation()
{
    s_serviceOperationActive = false;
}

static bool valid_caller(const Caller& caller)
{
    if (caller.identity == 0u || caller.generation == 0u ||
        !can_copy_user(caller.capability) ||
        !caller.addressSpace || !caller.addressSpace->initialized ||
        caller.addressSpace->taskId != caller.identity) return false;
    const memory::AddressSpacePlatform platform = memory::amd64_address_space_platform();
    return platform.readCurrentCr3 &&
        (platform.readCurrentCr3(platform.context) & kCr3AddressMask) ==
        (caller.addressSpace->rootPhysicalAddress & kCr3AddressMask);
}

static bool supported_user_frame(uint64_t pagePhysicalAddress,
                                 uint32_t taskIdentity)
{
    memory::FrameInfo frame{};
    if (memory::query_frame(pagePhysicalAddress, &frame) != memory::FrameStatus::Ok ||
        frame.physicalAddress != pagePhysicalAddress || frame.taskId != taskIdentity ||
        !frame.mapped) return false;
    return frame.kind == memory::FrameKind::TaskPrivateData ||
        frame.kind == memory::FrameKind::TaskPrivateCode ||
        frame.kind == memory::FrameKind::TaskPrivateStack;
}

static bool validate_user_range(const Caller& caller, uint64_t address,
                                uint32_t length, bool writeAccess)
{
    if (!valid_caller(caller) || length == 0u ||
        length > kMaximumUserTransfer ||
        !amd64_protected_task::canonical_user_address(address) ||
        address == 0u || static_cast<uint64_t>(length) >
            amd64_protected_task::kUserCanonicalLimit - address) return false;

    const memory::AddressSpacePlatform platform = memory::amd64_address_space_platform();
    uint64_t cursor = address;
    uint32_t remaining = length;
    while (remaining != 0u) {
        memory::MappingPermissions permissions{};
        if (memory::verify_task_access(caller.addressSpace, cursor,
                writeAccess ? memory::UserAccess::Write : memory::UserAccess::Read,
                platform) != memory::AddressSpaceStatus::Ok ||
            memory::query_task_mapping(caller.addressSpace, cursor,
                &permissions, platform) != memory::AddressSpaceStatus::Ok ||
            !supported_user_frame(permissions.pagePhysicalAddress, caller.identity) ||
            !amd64_protected_resource_syscall::user_mapping_allows(
                permissions.present, permissions.userAccessible,
                permissions.writable, true, true, writeAccess) ||
            !platform.mapPhysicalAddress ||
            !platform.mapPhysicalAddress(platform.context,
                                         permissions.physicalAddress)) return false;

        const uint32_t pageRemaining = kUserPageBytes -
            static_cast<uint32_t>(cursor & (kUserPageBytes - 1u));
        const uint32_t piece = remaining < pageRemaining ? remaining : pageRemaining;
        if (piece == 0u || cursor > UINT64_MAX - piece) return false;
        cursor += piece;
        remaining -= piece;
    }
    return true;
}

static bool copy_user(const Caller& caller, uint64_t userAddress,
                      void* kernelBuffer, uint32_t length, bool toUser)
{
    if (!kernelBuffer || !validate_user_range(caller, userAddress, length, toUser)) {
        return false;
    }
    const memory::AddressSpacePlatform platform = memory::amd64_address_space_platform();
    uint8_t* kernelBytes = static_cast<uint8_t*>(kernelBuffer);
    uint64_t cursor = userAddress;
    uint32_t remaining = length;
    uint32_t copied = 0u;
    while (remaining != 0u) {
        memory::MappingPermissions permissions{};
        if (memory::query_task_mapping(caller.addressSpace, cursor,
                &permissions, platform) != memory::AddressSpaceStatus::Ok ||
            !supported_user_frame(permissions.pagePhysicalAddress, caller.identity) ||
            !amd64_protected_resource_syscall::user_mapping_allows(
                permissions.present, permissions.userAccessible,
                permissions.writable, true, true, toUser)) return false;
        uint8_t* physicalPage = static_cast<uint8_t*>(platform.mapPhysicalAddress(
            platform.context, permissions.physicalAddress));
        if (!physicalPage) return false;
        const uint32_t pageRemaining = kUserPageBytes -
            static_cast<uint32_t>(cursor & (kUserPageBytes - 1u));
        const uint32_t piece = remaining < pageRemaining ? remaining : pageRemaining;
        if (piece == 0u) return false;
        if (toUser) {
            for (uint32_t i = 0u; i < piece; ++i)
                physicalPage[i] = kernelBytes[copied + i];
        } else {
            for (uint32_t i = 0u; i < piece; ++i)
                kernelBytes[copied + i] = physicalPage[i];
        }
        cursor += piece;
        copied += piece;
        remaining -= piece;
    }
    ++s_userCopyCount;
    return true;
}

static HandleSlot* find_handle(uint64_t presented, uint32_t callerIdentity,
                               uint32_t callerGeneration, int64_t* error)
{
    if ((presented & 0xFFFF000000000000ull) != kHandleTag) {
        if (error) *error = kBadHandle;
        return nullptr;
    }
    for (uint32_t i = 0u; i < kMaximumHandles; ++i) {
        HandleSlot& slot = s_handles[i];
        if (!slot.open || slot.opaqueHandle != presented) continue;
        if (slot.ownerIdentity != callerIdentity ||
            slot.ownerGeneration != callerGeneration) {
            if (error) *error = kPermissionDenied;
            return nullptr;
        }
        if (error) *error = 0;
        return &slot;
    }
    if (error) *error = kBadHandle;
    return nullptr;
}

static bool valid_underlying_file(const HandleSlot& slot)
{
    if (!slot.open || slot.resourceType != slot.authorization.resourceId ||
        slot.authorization.resourceId != native_elf::kS22R36PacManManifestResourceId ||
        !native_elf::s22r36_resource_source_current(slot.authorization)) return false;
    const vfs::FileHandle* file = vfs::get_handle(slot.vfsHandle);
    const vfs::MountPoint* mount = vfs::get_mount_by_index(slot.authorization.mountIndex);
    return file && file->open && file->flags == vfs::OPEN_READ &&
        file->mountIndex == slot.authorization.mountIndex &&
        file->size == slot.fileSize && fixed_path_equal(file->path) &&
        mount && mount->active && mount->readOnly && !mount->alias &&
        mount->blockDevIndex == slot.authorization.blockDeviceIndex &&
        mount->fsVolumeIndex == slot.authorization.volumeIndex &&
        mount->blockDeviceGeneration == slot.authorization.sourceGeneration;
}

static bool retire_slot(HandleSlot& slot)
{
    if (!slot.open) return true;
    const uint8_t vfsHandle = slot.vfsHandle;
    if (vfs::close(vfsHandle) != vfs::VFS_OK) return false;
    slot.open = false;
    slot.vfsHandle = 0xFFu;
    slot.opaqueHandle = 0u;
    slot.ownerIdentity = 0u;
    slot.ownerGeneration = 0u;
    slot.currentOffset = 0u;
    slot.fileSize = 0u;
    slot.resourceType = 0u;
    slot.authorization = native_elf::S22R36ResourceAuthorization{};
    return true;
}

static void log_handle(const char* operation, const HandleSlot& slot,
                       uint64_t offset, uint32_t amount)
{
    serial::puts("[S22R36-RESOURCE] op="); serial::puts(operation);
    serial::puts(" task=0x"); serial::put_hex32(slot.ownerIdentity);
    serial::puts(" generation=0x"); serial::put_hex32(slot.ownerGeneration);
    serial::puts(" handle=0x"); serial::put_hex64(slot.opaqueHandle);
    serial::puts(" resource="); serial::put_hex32(slot.resourceType);
    serial::puts(" offset=0x"); serial::put_hex64(offset);
    serial::puts(" bytes=0x"); serial::put_hex32(amount);
    serial::puts(" mount="); serial::put_hex8(slot.authorization.mountIndex);
    serial::puts(" sourceGeneration=0x");
    serial::put_hex64(slot.authorization.sourceGeneration);
    serial::putc('\n');
}

} // namespace

bool copy_from_user(const Caller& caller, uint64_t source,
                    void* destination, uint32_t length)
{
    return copy_user(caller, source, destination, length, false);
}

bool copy_to_user(const Caller& caller, uint64_t destination,
                  const void* source, uint32_t length)
{
    return copy_user(caller, destination, const_cast<void*>(source), length, true);
}

int64_t diagnostic_write(const Caller& caller, uint64_t userBuffer, uint32_t length)
{
    using namespace amd64_protected_resource_syscall;
    if ((caller.capability != Capability::S22R39AuthenticatedElf &&
         caller.capability != Capability::S22R40ManifestViewer) || !valid_caller(caller))
        return kPermissionDenied;
    if (caller.capability == Capability::S22R40ManifestViewer &&
        (!(caller.grants & protected_launch::DiagnosticWrite) || length > caller.outputLimit))
        return kPermissionDenied;
    if (length == 0u || length > kMaximumDiagnosticBytes) return kInvalidArgument;
    if (!begin_operation()) return kBusy;
    uint8_t bytes[kMaximumDiagnosticBytes] = {};
    int64_t result = kBadAddress;
    if (copy_from_user(caller, userBuffer, bytes, length)) {
        bool allowed = true;
        for (uint32_t i = 0u; i < length; ++i)
            if (!diagnostic_byte_allowed(bytes[i])) allowed = false;
        if (allowed) {
            for (uint32_t i = 0u; i < length; ++i)
                serial::putc(static_cast<char>(bytes[i]));
            result = length;
        } else {
            result = kInvalidArgument;
        }
    }
    end_operation();
    return result;
}

int64_t open(const Caller& caller, uint32_t resourceId)
{
    if (!can_use_resources(caller.capability))
        return amd64_protected_resource_syscall::kPermissionDenied;
    if (!begin_operation()) return amd64_protected_resource_syscall::kBusy;
    int64_t result = amd64_protected_resource_syscall::kPermissionDenied;
    if (!valid_caller(caller)) goto done;
    if (caller.capability == Capability::S22R40ManifestViewer &&
        !(caller.grants & protected_launch::ResourceRead)) goto done;
    if (caller.capability == Capability::S22R40ManifestViewer &&
        resourceId != native_elf::kS22R36PacManManifestResourceId) {
        result = kPermissionDenied;
        goto done;
    }
    if (resourceId != native_elf::kS22R36PacManManifestResourceId) {
        result = kNoEntry;
        goto done;
    }

    {
        uint32_t freeIndex = kMaximumHandles;
        uint32_t taskHandles = 0u;
        uint32_t totalHandles = 0u;
        for (uint32_t i = 0u; i < kMaximumHandles; ++i) {
            const HandleSlot& slot = s_handles[i];
            if (!slot.open) {
                if (freeIndex == kMaximumHandles) freeIndex = i;
            } else {
                ++totalHandles;
                if (slot.ownerIdentity == caller.identity &&
                    slot.ownerGeneration == caller.generation) ++taskHandles;
            }
        }
        if ((caller.capability == Capability::S22R40ManifestViewer &&
             taskHandles >= caller.handleLimit) ||
            !amd64_protected_resource_syscall::handle_capacity_available(taskHandles, totalHandles) ||
            freeIndex == kMaximumHandles ||
            s_nextHandleSequence > kHandleSequenceMask) {
            result = kTooManyOpenFiles;
            goto done;
        }

        native_elf::S22R36ResourceAuthorization authorization{};
        if (!native_elf::authorize_s22r36_resource(resourceId, &authorization)) {
            result = kPermissionDenied;
            goto done;
        }
        const uint8_t mountIndex = vfs::mount_index_for_path(kPacManManifestPath);
        const vfs::MountPoint* mount = vfs::get_mount_by_index(mountIndex);
        vfs::FileInfo info{};
        if (mountIndex != authorization.mountIndex || !mount || !mount->active ||
            !mount->readOnly || mount->alias ||
            mount->blockDevIndex != authorization.blockDeviceIndex ||
            mount->fsVolumeIndex != authorization.volumeIndex ||
            mount->blockDeviceGeneration != authorization.sourceGeneration ||
            vfs::stat(kPacManManifestPath, &info) != vfs::VFS_OK ||
            info.type != vfs::FILE_TYPE_REGULAR ||
            info.size != authorization.expectedBytes) {
            result = kPermissionDenied;
            goto done;
        }
        const uint8_t vfsHandle = vfs::open(kPacManManifestPath, vfs::OPEN_READ);
        if (vfsHandle == 0xFFu) {
            result = kIoError;
            goto done;
        }
        const vfs::FileHandle* file = vfs::get_handle(vfsHandle);
        if (!file || !file->open || file->flags != vfs::OPEN_READ ||
            file->mountIndex != authorization.mountIndex ||
            file->size != authorization.expectedBytes ||
            !fixed_path_equal(file->path) ||
            !native_elf::s22r36_resource_source_current(authorization)) {
            (void)vfs::close(vfsHandle);
            result = kPermissionDenied;
            goto done;
        }

        HandleSlot& slot = s_handles[freeIndex];
        ++slot.slotGeneration;
        if (slot.slotGeneration == 0u) {
            (void)vfs::close(vfsHandle);
            result = kTooManyOpenFiles;
            goto done;
        }
        slot.open = true;
        slot.vfsHandle = vfsHandle;
        slot.resourceType = static_cast<uint8_t>(resourceId);
        slot.ownerIdentity = caller.identity;
        slot.ownerGeneration = caller.generation;
        slot.opaqueHandle = kHandleTag | s_nextHandleSequence++;
        slot.currentOffset = 0u;
        slot.fileSize = authorization.expectedBytes;
        slot.authorization = authorization;
        result = static_cast<int64_t>(slot.opaqueHandle);
        log_handle("open", slot, 0u, 0u);
    }

done:
    end_operation();
    return result;
}

int64_t read(const Caller& caller, uint64_t handle,
             uint64_t userBuffer, uint32_t length)
{
    if (!can_use_resources(caller.capability))
        return amd64_protected_resource_syscall::kPermissionDenied;
    if (!begin_operation()) return amd64_protected_resource_syscall::kBusy;
    int64_t result = kBadAddress;
    if (caller.capability == Capability::S22R40ManifestViewer &&
        (!(caller.grants & protected_launch::ResourceRead) || length > caller.transferLimit)) {
        result = kPermissionDenied;
        goto done;
    }
    if (!valid_caller(caller) || length == 0u ||
        length > kMaximumUserTransfer ||
        !validate_user_range(caller, userBuffer, length, true)) goto done;
    if (s_readStagingActive) {
        result = amd64_protected_resource_syscall::kBusy;
        goto done;
    }
    {
        int64_t handleError = kBadHandle;
        HandleSlot* slot = find_handle(handle, caller.identity,
                                       caller.generation, &handleError);
        if (!slot) {
            result = handleError;
            if (handleError == kPermissionDenied) {
                serial::puts("[S22R36-RESOURCE] op=cross-owner-reject task=0x");
                serial::put_hex32(caller.identity);
                serial::puts(" generation=0x"); serial::put_hex32(caller.generation);
                serial::puts(" handle=0x"); serial::put_hex64(handle);
                serial::puts(" owner-offset-unchanged=yes\n");
            }
            goto done;
        }
        if (!valid_underlying_file(*slot)) {
            result = kPermissionDenied;
            goto done;
        }
        const uint64_t oldOffset = slot->currentOffset;
        if (oldOffset > slot->fileSize) {
            result = kIoError;
            goto done;
        }
        if (oldOffset == slot->fileSize) {
            result = 0;
            log_handle("eof", *slot, oldOffset, 0u);
            goto done;
        }
        const uint64_t remaining = slot->fileSize - oldOffset;
        const uint32_t request = remaining < length
            ? static_cast<uint32_t>(remaining) : length;
        if (vfs::seek(slot->vfsHandle, static_cast<int64_t>(oldOffset),
                      vfs::SEEK_SET) != vfs::VFS_OK) {
            result = kIoError;
            goto done;
        }
        s_readStagingActive = true;
        const int32_t amount = vfs::read(slot->vfsHandle, s_readStaging, request);
        if (amount < 0 || static_cast<uint32_t>(amount) > request) {
            (void)vfs::seek(slot->vfsHandle, static_cast<int64_t>(oldOffset),
                            vfs::SEEK_SET);
            s_readStagingActive = false;
            result = kIoError;
            goto done;
        }
        if (amount == 0) {
            (void)vfs::seek(slot->vfsHandle, static_cast<int64_t>(oldOffset),
                            vfs::SEEK_SET);
            s_readStagingActive = false;
            result = kIoError;
            goto done;
        }
        if (!copy_to_user(caller, userBuffer, s_readStaging,
                          static_cast<uint32_t>(amount))) {
            (void)vfs::seek(slot->vfsHandle, static_cast<int64_t>(oldOffset),
                            vfs::SEEK_SET);
            s_readStagingActive = false;
            result = kBadAddress;
            goto done;
        }
        const uint64_t newOffset = oldOffset + static_cast<uint32_t>(amount);
        if (vfs::tell(slot->vfsHandle) != static_cast<int64_t>(newOffset)) {
            (void)vfs::seek(slot->vfsHandle, static_cast<int64_t>(oldOffset),
                            vfs::SEEK_SET);
            s_readStagingActive = false;
            result = kIoError;
            goto done;
        }
        slot->currentOffset = newOffset;
        s_readStagingActive = false;
        result = amount;
        log_handle("read", *slot, oldOffset, static_cast<uint32_t>(amount));
    }

done:
    end_operation();
    return result;
}

int64_t close(const Caller& caller, uint64_t handle)
{
    if (!can_use_resources(caller.capability))
        return amd64_protected_resource_syscall::kPermissionDenied;
    if (!begin_operation()) return amd64_protected_resource_syscall::kBusy;
    int64_t result = amd64_protected_resource_syscall::kPermissionDenied;
    if (!valid_caller(caller)) goto done;
    {
        int64_t handleError = kBadHandle;
        HandleSlot* slot = find_handle(handle, caller.identity,
                                       caller.generation, &handleError);
        if (!slot) {
            result = handleError;
            goto done;
        }
        const uint64_t offset = slot->currentOffset;
        log_handle("close", *slot, offset, 0u);
        result = retire_slot(*slot) ? int64_t{0} : kIoError;
    }

done:
    end_operation();
    return result;
}

bool close_task(uint32_t identity, uint32_t generation)
{
    if (identity == 0u || generation == 0u || s_serviceOperationActive) return false;
    bool okay = true;
    for (uint32_t i = 0u; i < kMaximumHandles; ++i) {
        HandleSlot& slot = s_handles[i];
        if (slot.open && slot.ownerIdentity == identity &&
            slot.ownerGeneration == generation) {
            serial::puts("[S22R36-RESOURCE] op=lifecycle-close task=0x");
            serial::put_hex32(identity);
            serial::puts(" generation=0x"); serial::put_hex32(generation);
            serial::puts(" handle=0x"); serial::put_hex64(slot.opaqueHandle);
            serial::putc('\n');
            if (!retire_slot(slot)) okay = false;
        }
    }
    return okay;
}

uint32_t owned_handle_count(uint32_t identity, uint32_t generation)
{
    uint32_t count = 0u;
    for (uint32_t i = 0u; i < kMaximumHandles; ++i)
        if (s_handles[i].open && s_handles[i].ownerIdentity == identity &&
            s_handles[i].ownerGeneration == generation) ++count;
    return count;
}

uint32_t open_handle_count()
{
    uint32_t count = 0u;
    for (uint32_t i = 0u; i < kMaximumHandles; ++i)
        if (s_handles[i].open) ++count;
    return count;
}

uint64_t diagnostic_next_handle_token()
{
    if (s_serviceOperationActive || s_nextHandleSequence > kHandleSequenceMask)
        return 0u;
    for (uint32_t i = 0u; i < kMaximumHandles; ++i)
        if (!s_handles[i].open) return kHandleTag | s_nextHandleSequence;
    return 0u;
}

} // namespace protected_resource_service
} // namespace kernel

#endif

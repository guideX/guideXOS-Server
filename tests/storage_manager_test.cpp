// DM2 deterministic storage tests. Every sector comes from FakeDisk memory;
// no host disk device is opened or written.
#include "../kernel/core/include/kernel/block_device.h"
#include "../kernel/core/include/kernel/partition_table.h"
#include "../kernel/core/include/kernel/storage_manager.h"
#include "../kernel/core/include/kernel/storage_boot_policy.h"
#include "../kernel/core/include/kernel/disk_initialization.h"
#include "../kernel/core/include/kernel/partition_operations.h"
#include "../kernel/core/include/kernel/gpt_repair.h"
#include "../kernel/core/include/kernel/fat32_formatter.h"
#include "../kernel/core/include/kernel/partition_wipe.h"
#include "../kernel/core/include/kernel/whole_disk_erase.h"
#include "../kernel/core/include/kernel/surface_verification.h"
#include "../kernel/core/include/kernel/fat32_integrity.h"
#include "../kernel/core/include/kernel/disk_manager_wipe_ui.h"
#include "../kernel/core/include/kernel/disk_manager_whole_disk_erase_ui.h"
#include "../kernel/core/include/kernel/disk_manager_surface_verification_ui.h"
#include "../kernel/core/include/kernel/disk_manager_fat32_integrity_ui.h"
#include "../kernel/core/include/kernel/disk_manager_dismount_ui.h"
#include "../kernel/core/include/kernel/disk_manager_input_focus.h"
#include "../kernel/core/include/kernel/widget_activation.h"
#include "../kernel/core/include/kernel/fs_fat.h"
#include "../kernel/core/include/kernel/disk_manager_model.h"
#include "../kernel/core/include/kernel/ramdisk.h"
#include "../kernel/core/include/kernel/vfs.h"
#include "../kernel/core/include/kernel/ata.h"
#include "../kernel/core/include/kernel/ahci_logic.h"
#include "../kernel/core/include/kernel/nvme_logic.h"
#include "../kernel/core/include/kernel/usb_storage.h"
#include "../kernel/core/include/kernel/usb_bot_diagnostics.h"
#include "../kernel/arch/amd64/include/arch/amd64.h"
#include "../kernel/arch/amd64/include/arch/uhci_transfer_logic.h"
#include "../guideXOSBootLoader/guidexOSBootInfo.h"

#include <algorithm>
#include <condition_variable>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

using namespace kernel;

namespace kernel { namespace arch { namespace amd64 {
uint8_t inb(uint16_t) { return 0x20; }
void outb(uint16_t, uint8_t) { }
}}}

namespace {

struct FakeWriteRecord {
    uint64_t lba;
    uint32_t count;
    uint32_t ioOrdinal;
    uint32_t writesAtCall;
};

struct FakeDisk {
    uint32_t sectorSize;
    uint64_t sectorCount;
    uint8_t driverId;
    bool sparse;
    std::vector<uint8_t> sparseMbr;
    std::unordered_map<uint64_t, std::vector<uint8_t>> sparseSectors;
    std::vector<uint8_t> bytes;
    bool failReads;
    block::Status failReadStatus;
    uint64_t failLba;
    uint64_t failReadAtLba;
    uint32_t failReadAtLbaMinCount;
    uint64_t failReadOnceAtLba;
    uint64_t removeOnScanReadLba;
    uint32_t removeOnScanReadMinCount;
    bool duplicateRemovalResult;
    FakeDisk* replacementDuringScan;
    uint8_t replacementIndex;
    bool replacementRegisteredDuringScan;
    uint64_t mutatePartitionOnReadLba;
    uint64_t mutatePartitionStartTo;
    uint64_t failLbaAfterWrite;
    uint32_t failLbaAfterWriteAtCall;
    uint32_t failReadAtCall;
    uint32_t removeOnReadAtCall;
    bool failFlush;
    uint32_t failFlushAtCall;
    uint32_t failFlushAtCall2;
    block::Status failFlushStatus;
    uint32_t failWriteAtCall1;
    uint32_t failWriteAtCall2;
    block::Status failWriteStatus;
    uint32_t removeOnWriteAtCall;
    FakeDisk* replacementOnRemoval;
    bool replacementRegisteredDuringRemoval;
    uint64_t corruptWriteLbaOnce;
    uint32_t corruptWriteByteOffset;
    uint32_t corruptWriteAfterCall;
    bool corruptWritePending;
    uint32_t reads;
    uint32_t writes;
    uint32_t writeAttempts;
    std::vector<FakeWriteRecord> readLog;
    std::vector<FakeWriteRecord> writeLog;
    std::vector<size_t> flushWriteCounts;
    uint32_t flushes;
    uint8_t registryIndex;
    uint64_t registrationId;
    bool removeOnVerifyRead;
    bool removeOnFlush;
    uint32_t removeOnFlushAt;
    bool removed;
    bool attemptMountDuringScanRead;
    vfs::PartitionMountError mountAttemptError;
    bool attemptUnmountDuringRead;
    char unmountDuringReadPath[vfs::VFS_MAX_PATH];
    vfs::Status unmountDuringReadStatus;
    bool unmountDuringReadSnapshotCopied;
    vfs::MountPoint unmountDuringReadSnapshot;
    bool attemptUnmountDuringWrite;
    char unmountDuringWritePath[vfs::VFS_MAX_PATH];
    vfs::Status unmountDuringWriteStatus;
    bool unmountDuringWriteSnapshotCopied;
    vfs::MountPoint unmountDuringWriteSnapshot;
    uint32_t writeAttemptsBeforeUnmountDuringWrite;
    uint32_t writeAttemptsAtUnmountDuringWriteReturn;
    uint32_t flushesAtUnmountDuringWriteReturn;
    std::mutex blockedReadMutex;
    std::condition_variable blockedReadCondition;
    bool holdReadCallback;
    bool readCallbackBlocked;
    bool releaseReadCallback;
    bool readCallbackTimedOut;
    std::mutex blockedFlushMutex;
    std::condition_variable blockedFlushCondition;
    bool holdFlushCallback;
    bool flushCallbackBlocked;
    bool releaseFlushCallback;
    bool flushCallbackTimedOut;
    bool attemptOpenDuringFlush;
    char openDuringFlushPath[vfs::VFS_MAX_PATH];
    vfs::HandleToken openDuringFlushResult;
    bool attemptUnmountDuringFlush;
    char unmountDuringFlushPath[vfs::VFS_MAX_PATH];
    vfs::Status unmountDuringFlushStatus;
    bool attemptReplacementMountDuringFlush;
    uint16_t replacementMountDuringFlushPartition;
    vfs::PartitionMountError replacementMountDuringFlushError;
    storage::Fat32FormatJob* cancelFormatJobOnRead;
    uint64_t cancelFormatJobOnReadLba;
    storage::Fat32FormatJob* cancelFormatJobOnWrite;
    bool cancelOnWriteRejected;

    FakeDisk(uint32_t size, uint64_t count, bool allocate = true)
        : sectorSize(size), sectorCount(count), driverId(0), sparse(!allocate),
          sparseMbr(static_cast<size_t>(size), 0),
          bytes(allocate ? static_cast<size_t>(size) * static_cast<size_t>(count) : 0, 0),
          failReads(false), failReadStatus(block::BLOCK_ERR_IO),
          failLba(UINT64_MAX), failReadAtLba(UINT64_MAX),
          failReadAtLbaMinCount(0),
          failReadOnceAtLba(UINT64_MAX),
          removeOnScanReadLba(UINT64_MAX), removeOnScanReadMinCount(0),
          duplicateRemovalResult(false),
          replacementDuringScan(nullptr), replacementIndex(0xFF),
          replacementRegisteredDuringScan(false),
          mutatePartitionOnReadLba(UINT64_MAX), mutatePartitionStartTo(0),
          failLbaAfterWrite(UINT64_MAX), failLbaAfterWriteAtCall(0),
          failReadAtCall(0), removeOnReadAtCall(0), failFlush(false),
          failFlushAtCall(0), failFlushAtCall2(0),
          failFlushStatus(block::BLOCK_ERR_IO),
          failWriteAtCall1(0), failWriteAtCall2(0),
          failWriteStatus(block::BLOCK_ERR_IO), removeOnWriteAtCall(0),
          replacementOnRemoval(nullptr), replacementRegisteredDuringRemoval(false),
          corruptWriteLbaOnce(UINT64_MAX), corruptWriteByteOffset(16),
          corruptWriteAfterCall(0), corruptWritePending(false),
          reads(0), writes(0), writeAttempts(0), flushes(0),
          registryIndex(0xFF), registrationId(0), removeOnVerifyRead(false), removeOnFlush(false), removeOnFlushAt(0),
          removed(false), attemptMountDuringScanRead(false),
          mountAttemptError(vfs::PARTITION_MOUNT_INVALID_ARGUMENT),
          attemptUnmountDuringRead(false),
          unmountDuringReadStatus(vfs::VFS_ERR_INVALID),
          unmountDuringReadSnapshotCopied(false),
          attemptUnmountDuringWrite(false),
          unmountDuringWriteStatus(vfs::VFS_ERR_INVALID),
          unmountDuringWriteSnapshotCopied(false),
          writeAttemptsBeforeUnmountDuringWrite(0),
          writeAttemptsAtUnmountDuringWriteReturn(0),
          flushesAtUnmountDuringWriteReturn(0),
          holdReadCallback(false), readCallbackBlocked(false),
          releaseReadCallback(false), readCallbackTimedOut(false),
          holdFlushCallback(false), flushCallbackBlocked(false),
          releaseFlushCallback(false), flushCallbackTimedOut(false),
          attemptOpenDuringFlush(false),
          openDuringFlushResult(vfs::INVALID_HANDLE),
          attemptUnmountDuringFlush(false),
          unmountDuringFlushStatus(vfs::VFS_ERR_INVALID),
          attemptReplacementMountDuringFlush(false),
          replacementMountDuringFlushPartition(0),
          replacementMountDuringFlushError(
              vfs::PARTITION_MOUNT_INVALID_ARGUMENT),
          cancelFormatJobOnRead(nullptr), cancelFormatJobOnReadLba(UINT64_MAX),
          cancelFormatJobOnWrite(nullptr), cancelOnWriteRejected(false)
    {
        unmountDuringReadPath[0] = '\0';
        unmountDuringWritePath[0] = '\0';
        openDuringFlushPath[0] = '\0';
        unmountDuringFlushPath[0] = '\0';
    }
};

FakeDisk* g_fakeDisks[256] = {};
uint16_t g_nextDriverId = 1;
int g_checks = 0;
int g_failures = 0;

void register_fake_replacement_after_removal(FakeDisk* removed);
block::Status fake_write(uint8_t driverId, uint64_t lba, uint32_t count,
                         const void* buffer);
block::Status fake_flush(uint8_t driverId);

void check(bool condition, const char* label)
{
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", label);
    }
}

void run_storage_boot_profile_tests()
{
    const int checksBefore = g_checks;
    const int failuresBefore = g_failures;
    using guideXOS::StorageBootProfile;
    static const char normalProfile[] = "storage_profile=normal";
    static const char reconnaissanceProfile[] =
        "storage_profile=physical-reconnaissance\r\n";
    static const char unknownProfile[] = "storage_profile=surprise";
    check(guideXOS::guidexos_parse_storage_boot_profile(
              normalProfile, sizeof(normalProfile) - 1u) ==
              StorageBootProfile::Normal,
          "bootloader profile parser accepts the explicit normal profile");
    check(guideXOS::guidexos_parse_storage_boot_profile(
              reconnaissanceProfile, sizeof(reconnaissanceProfile) - 1u) ==
              StorageBootProfile::PhysicalReconnaissance,
          "bootloader profile parser accepts the explicit physical reconnaissance profile");
    check(guideXOS::guidexos_parse_storage_boot_profile(
              unknownProfile, sizeof(unknownProfile) - 1u) ==
              StorageBootProfile::Invalid,
          "unknown storage profile fails closed");
    check(guideXOS::guidexos_parse_storage_boot_profile("", 0u) ==
              StorageBootProfile::Invalid &&
          guideXOS::guidexos_parse_storage_boot_profile(nullptr, 0u) ==
              StorageBootProfile::Invalid,
          "empty or missing profile contents are not treated as normal");
    check(guideXOS::guidexos_parse_storage_boot_profile(
              " storage_profile=normal", 23u) == StorageBootProfile::Invalid &&
          guideXOS::guidexos_parse_storage_boot_profile(
              "storage_profile=normal\nextra", 28u) == StorageBootProfile::Invalid,
          "ambiguous profile whitespace and trailing content fail closed");
    check(guideXOS::guidexos_storage_profile_from_flags(
              guideXOS::guidexos_storage_profile_flag_bits(
                  StorageBootProfile::PhysicalReconnaissance)) ==
              StorageBootProfile::PhysicalReconnaissance &&
          guideXOS::guidexos_storage_profile_from_flags(
              guideXOS::BOOTINFO_STORAGE_PROFILE_MASK) ==
              StorageBootProfile::Invalid,
          "BootInfo profile encoding round-trips and rejects reserved values");

    struct StartupProbe {
        uint32_t ataInit;
        uint32_t ahciInit;
        uint32_t nvmeInit;
        uint32_t usbInit;
        uint32_t virtioBlockInit;
        uint32_t registrations;
        uint32_t partitionReads;
        uint32_t filesystemMounts;
        uint32_t writes;
        uint32_t flushes;
        uint32_t discards;
        uint32_t repairs;
        uint8_t registeredIndex;
    } probe = {};

    block::init();
    auto productionLinkedStartup = [&]() {
        ++probe.virtioBlockInit;
        ++probe.ataInit;
        ++probe.ahciInit;
        ++probe.nvmeInit;
        ++probe.usbInit;
        block::BlockDevice device = {};
        device.type = block::BDEV_AHCI;
        device.driverIndex = 0u;
        device.totalSectors = 64u;
        device.sectorSize = 512u;
        device.writeFn = fake_write;
        device.flushFn = fake_flush;
        std::strcpy(device.name, "test-ahci");
        probe.registeredIndex = block::register_device(device);
        if (probe.registeredIndex != 0xFFu) ++probe.registrations;
    };

    check(!storage_boot::initialize_controllers_if_allowed(
              StorageBootProfile::PhysicalReconnaissance,
              productionLinkedStartup) &&
          probe.ataInit == 0u && probe.ahciInit == 0u &&
          probe.nvmeInit == 0u && probe.usbInit == 0u &&
          probe.virtioBlockInit == 0u && probe.registrations == 0u &&
          block::device_count() == 0u,
          "physical reconnaissance admission skips every controller initializer and block registration");
    check(!storage_boot::initialize_controllers_if_allowed(
              StorageBootProfile::Invalid, productionLinkedStartup) &&
          probe.ataInit == 0u && probe.ahciInit == 0u &&
          probe.nvmeInit == 0u && probe.usbInit == 0u &&
          probe.virtioBlockInit == 0u && block::device_count() == 0u,
          "invalid profile never falls through to normal controller startup");
    bool implicitWritableGuiCapability = false;
    for (uint8_t i = 0u; i < block::MAX_BLOCK_DEVICES; ++i) {
        const block::BlockDevice* device = block::get_device(i);
        if (device && device->writeFn) implicitWritableGuiCapability = true;
    }
    check(!implicitWritableGuiCapability,
          "quarantined profile exposes no registered writable device to Disk Manager");

    uint32_t forbiddenDiscoveryActions = 0u;
    const bool reconnaissanceMountAttempted = storage_boot::mount_if_allowed(
        StorageBootProfile::PhysicalReconnaissance, [&]() {
            ++probe.partitionReads;
            ++probe.filesystemMounts;
            ++forbiddenDiscoveryActions;
        });
    check(!reconnaissanceMountAttempted && probe.partitionReads == 0u &&
          probe.filesystemMounts == 0u && forbiddenDiscoveryActions == 0u &&
          !storage_boot::automatic_mount_allowed(
              StorageBootProfile::PhysicalReconnaissance),
          "reconnaissance profile suppresses automatic partition and filesystem discovery");

    check(storage_boot::initialize_controllers_if_allowed(
              StorageBootProfile::Normal, productionLinkedStartup) &&
          probe.ataInit == 1u && probe.ahciInit == 1u &&
          probe.nvmeInit == 1u && probe.usbInit == 1u &&
          probe.virtioBlockInit == 1u && probe.registrations == 1u &&
          block::device_count() == 1u &&
          block::get_device(probe.registeredIndex) != nullptr &&
          block::get_device(probe.registeredIndex)->writeFn != nullptr,
          "ordinary profile still admits virtual storage and explicit test callback registration");
    check(probe.partitionReads == 0u && probe.filesystemMounts == 0u &&
          probe.writes == 0u && probe.flushes == 0u &&
          probe.discards == 0u && probe.repairs == 0u,
          "profile admission does not itself perform partition reads or mutation operations");

    // A profile is immutable after the loader-to-kernel handoff. Model a new
    // boot by resetting the registry before exercising the quarantined path.
    block::init();
    probe.registeredIndex = 0xFFu;
    check(block::device_count() == 0u &&
          !storage_boot::initialize_controllers_if_allowed(
              StorageBootProfile::PhysicalReconnaissance,
              productionLinkedStartup) &&
          block::device_count() == 0u && probe.registrations == 1u,
          "fresh reconnaissance boot contains no stale prior-profile device identity");
    std::printf("DM38 boot storage profile: %d checks, %d failures\n",
        g_checks - checksBefore, g_failures - failuresBefore);
}

block::Status fake_read(uint8_t driverId, uint64_t lba, uint32_t count, void* buffer)
{
    FakeDisk* disk = g_fakeDisks[driverId];
    if (!disk) return block::BLOCK_ERR_IO;
    disk->readLog.push_back({lba, count, disk->reads + 1u,
                             disk->writeAttempts});
    if (!buffer || count == 0 || lba > disk->sectorCount ||
        count > disk->sectorCount - lba)
        return block::BLOCK_ERR_IO;
    if (disk->removeOnReadAtCall != 0 &&
        disk->reads + 1u == disk->removeOnReadAtCall) {
        disk->removed = block::mark_device_offline(
            disk->registryIndex, disk->registrationId);
        register_fake_replacement_after_removal(disk);
        return block::BLOCK_ERR_NO_MEDIA;
    }
    if (disk->attemptMountDuringScanRead &&
        lba == disk->failReadAtLba &&
        count >= disk->failReadAtLbaMinCount) {
        disk->attemptMountDuringScanRead = false;
        disk->mountAttemptError = vfs::mount_partition_detailed(
            "/dm23-scan-race", disk->registryIndex, 1).error;
    }
    if (lba == disk->removeOnScanReadLba &&
        count >= disk->removeOnScanReadMinCount) {
        disk->removed = block::mark_device_offline(
            disk->registryIndex, disk->registrationId);
        disk->duplicateRemovalResult = block::mark_device_offline(
            disk->registryIndex, disk->registrationId);
        FakeDisk* replacement = disk->replacementDuringScan;
        if (replacement) {
            replacement->driverId = static_cast<uint8_t>(g_nextDriverId++);
            g_fakeDisks[replacement->driverId] = replacement;
            block::BlockDevice descriptor = {};
            descriptor.active = true;
            descriptor.type = block::BDEV_ATA_PIO;
            descriptor.driverIndex = replacement->driverId;
            descriptor.totalSectors = replacement->sectorCount;
            descriptor.sectorSize = replacement->sectorSize;
            descriptor.readFn = fake_read;
            descriptor.writeFn = fake_write;
            descriptor.flushFn = fake_flush;
            descriptor.flushSemanticsKnown = true;
            descriptor.bootProvenance =
                block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT;
            descriptor.maxTransferBytes = 128u * 1024u;
            std::strncpy(descriptor.name, "scan-replacement",
                         sizeof(descriptor.name) - 1);
            std::strncpy(descriptor.model, "replacement during scan",
                         sizeof(descriptor.model) - 1);
            std::strncpy(descriptor.serial, "FAKE-REPLACEMENT",
                         sizeof(descriptor.serial) - 1);
            disk->replacementIndex = block::register_device(descriptor);
            if (disk->replacementIndex != 0xFF) {
                replacement->registryIndex = disk->replacementIndex;
                block::BlockDevice registered = {};
                if (block::copy_device(disk->replacementIndex, registered)) {
                    replacement->registrationId = registered.registrationId;
                    disk->replacementRegisteredDuringScan = true;
                }
            } else {
                g_fakeDisks[replacement->driverId] = nullptr;
            }
        }
        return block::BLOCK_ERR_NO_MEDIA;
    }
    if (lba == disk->failReadOnceAtLba) {
        disk->failReadOnceAtLba = UINT64_MAX;
        return disk->failReadStatus;
    }
    if (disk->failReads || lba == disk->failLba ||
        (lba == disk->failReadAtLba &&
         count >= disk->failReadAtLbaMinCount) ||
        (disk->writeAttempts != 0 && lba == disk->failLbaAfterWrite &&
         (disk->failLbaAfterWriteAtCall == 0 ||
          disk->writeAttempts >= disk->failLbaAfterWriteAtCall)) ||
        (disk->failReadAtCall != 0 && disk->reads + 1 == disk->failReadAtCall))
        return disk->failReadStatus;
    ++disk->reads;
    if (disk->removeOnVerifyRead && lba == 1 &&
        disk->bytes.size() >= disk->sectorSize * 2 &&
        disk->bytes[disk->sectorSize] != 0) {
        disk->removed = block::mark_device_offline(
            disk->registryIndex, disk->registrationId);
        return block::BLOCK_ERR_NO_MEDIA;
    }
    if (disk->sparse) {
        std::memset(buffer, 0, static_cast<size_t>(count) * disk->sectorSize);
        uint8_t* output = static_cast<uint8_t*>(buffer);
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t sectorLba = lba + i;
            if (sectorLba == 0) {
                std::memcpy(output + static_cast<size_t>(i) * disk->sectorSize,
                            disk->sparseMbr.data(), disk->sectorSize);
                continue;
            }
            auto found = disk->sparseSectors.find(sectorLba);
            if (found != disk->sparseSectors.end())
                std::memcpy(output + static_cast<size_t>(i) * disk->sectorSize,
                            found->second.data(), disk->sectorSize);
        }
        if (disk->cancelFormatJobOnRead &&
            lba == disk->cancelFormatJobOnReadLba) {
            storage::Fat32FormatJob* job = disk->cancelFormatJobOnRead;
            disk->cancelFormatJobOnRead = nullptr;
            (void)storage::cancel_fat32_format_job(*job);
        }
        return block::BLOCK_OK;
    }
    const size_t offset = static_cast<size_t>(lba * disk->sectorSize);
    const size_t bytes = static_cast<size_t>(count) * disk->sectorSize;
    if (offset > disk->bytes.size() || bytes > disk->bytes.size() - offset)
        return block::BLOCK_ERR_IO;
    std::memcpy(buffer, disk->bytes.data() + offset, bytes);
    if (lba == disk->mutatePartitionOnReadLba &&
        disk->mutatePartitionStartTo != 0 && disk->bytes.size() >= 512) {
        const uint32_t start = static_cast<uint32_t>(
            disk->mutatePartitionStartTo);
        disk->bytes[446u + 8u] = static_cast<uint8_t>(start);
        disk->bytes[446u + 9u] = static_cast<uint8_t>(start >> 8);
        disk->bytes[446u + 10u] = static_cast<uint8_t>(start >> 16);
        disk->bytes[446u + 11u] = static_cast<uint8_t>(start >> 24);
    }
    if (disk->cancelFormatJobOnRead &&
        lba == disk->cancelFormatJobOnReadLba) {
        storage::Fat32FormatJob* job = disk->cancelFormatJobOnRead;
        disk->cancelFormatJobOnRead = nullptr;
        (void)storage::cancel_fat32_format_job(*job);
    }
    if (disk->attemptUnmountDuringRead) {
        disk->attemptUnmountDuringRead = false;
        const uint8_t mountIndex = vfs::mount_index_for_path(
            disk->unmountDuringReadPath);
        disk->unmountDuringReadSnapshotCopied =
            mountIndex != 0xFF && vfs::copy_mount_snapshot(
                mountIndex, disk->unmountDuringReadSnapshot);
        disk->unmountDuringReadStatus = vfs::unmount(
            disk->unmountDuringReadPath);
    }
    {
        std::unique_lock<std::mutex> lock(disk->blockedReadMutex);
        if (disk->holdReadCallback) {
            disk->readCallbackBlocked = true;
            disk->blockedReadCondition.notify_all();
            if (!disk->blockedReadCondition.wait_for(lock,
                    std::chrono::seconds(5), [&]() {
                        return disk->releaseReadCallback;
                    }))
                disk->readCallbackTimedOut = true;
        }
    }
    return block::BLOCK_OK;
}

block::Status fake_write(uint8_t driverId, uint64_t lba, uint32_t count,
                         const void* buffer)
{
    FakeDisk* disk = g_fakeDisks[driverId];
    if (!disk || !buffer || count == 0) return block::BLOCK_ERR_IO;
    disk->writeLog.push_back({lba, count, disk->writeAttempts + 1u,
                              disk->writeAttempts});
    if (lba > disk->sectorCount || count > disk->sectorCount - lba)
        return block::BLOCK_ERR_IO;
    ++disk->writeAttempts;
    if (disk->cancelFormatJobOnWrite) {
        storage::Fat32FormatJob* job = disk->cancelFormatJobOnWrite;
        disk->cancelFormatJobOnWrite = nullptr;
        disk->cancelOnWriteRejected =
            !storage::cancel_fat32_format_job(*job);
    }
    if (disk->removeOnWriteAtCall != 0 &&
        disk->writeAttempts == disk->removeOnWriteAtCall) {
        disk->removed = block::mark_device_offline(
            disk->registryIndex, disk->registrationId);
        disk->duplicateRemovalResult = block::mark_device_offline(
            disk->registryIndex, disk->registrationId);
        register_fake_replacement_after_removal(disk);
        return block::BLOCK_ERR_NO_MEDIA;
    }
    if (disk->writeAttempts == disk->failWriteAtCall1 ||
        disk->writeAttempts == disk->failWriteAtCall2)
        return disk->failWriteStatus;
    if (disk->attemptUnmountDuringWrite) {
        disk->attemptUnmountDuringWrite = false;
        const uint8_t mountIndex = vfs::mount_index_for_path(
            disk->unmountDuringWritePath);
        disk->unmountDuringWriteSnapshotCopied = mountIndex != 0xFF &&
            vfs::copy_mount_snapshot(mountIndex,
                                     disk->unmountDuringWriteSnapshot);
        disk->writeAttemptsBeforeUnmountDuringWrite = disk->writeAttempts;
        disk->unmountDuringWriteStatus = vfs::unmount(
            disk->unmountDuringWritePath);
        disk->writeAttemptsAtUnmountDuringWriteReturn = disk->writeAttempts;
        disk->flushesAtUnmountDuringWriteReturn = disk->flushes;
    }
    if (disk->sparse) {
        const uint8_t* input = static_cast<const uint8_t*>(buffer);
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t sectorLba = lba + i;
            const uint8_t* sectorBytes = input +
                static_cast<size_t>(i) * disk->sectorSize;
            if (sectorLba == 0) {
                std::memcpy(disk->sparseMbr.data(), sectorBytes,
                            disk->sectorSize);
            } else {
                std::vector<uint8_t>& stored =
                    disk->sparseSectors[sectorLba];
                stored.assign(sectorBytes, sectorBytes + disk->sectorSize);
                if (disk->corruptWritePending &&
                    sectorLba == disk->corruptWriteLbaOnce &&
                    (disk->corruptWriteAfterCall == 0 ||
                     disk->writeAttempts >= disk->corruptWriteAfterCall) &&
                    disk->corruptWriteByteOffset < disk->sectorSize) {
                    stored[disk->corruptWriteByteOffset] ^= 0x01;
                    disk->corruptWritePending = false;
                }
            }
        }
        ++disk->writes;
        return block::BLOCK_OK;
    }
    const size_t offset = static_cast<size_t>(lba * disk->sectorSize);
    const size_t bytes = static_cast<size_t>(count) * disk->sectorSize;
    if (offset > disk->bytes.size() || bytes > disk->bytes.size() - offset)
        return block::BLOCK_ERR_IO;
    std::memcpy(disk->bytes.data() + offset, buffer, bytes);
    ++disk->writes;
    if (disk->corruptWritePending && lba == disk->corruptWriteLbaOnce &&
        (disk->corruptWriteAfterCall == 0 ||
         disk->writeAttempts >= disk->corruptWriteAfterCall) &&
        disk->corruptWriteByteOffset < disk->sectorSize) {
        disk->bytes[offset + disk->corruptWriteByteOffset] ^= 0x01;
        disk->corruptWritePending = false;
    }
    return block::BLOCK_OK;
}

block::Status fake_flush(uint8_t driverId)
{
    FakeDisk* disk = g_fakeDisks[driverId];
    if (!disk) return block::BLOCK_ERR_INVALID;
    ++disk->flushes;
    disk->flushWriteCounts.push_back(disk->writeLog.size());
    if (disk->attemptOpenDuringFlush) {
        disk->attemptOpenDuringFlush = false;
        disk->openDuringFlushResult = vfs::open(
            disk->openDuringFlushPath, vfs::OPEN_READ);
    }
    if (disk->attemptUnmountDuringFlush) {
        disk->attemptUnmountDuringFlush = false;
        disk->unmountDuringFlushStatus = vfs::unmount(
            disk->unmountDuringFlushPath);
    }
    {
        std::unique_lock<std::mutex> lock(disk->blockedFlushMutex);
        if (disk->holdFlushCallback) {
            disk->flushCallbackBlocked = true;
            disk->blockedFlushCondition.notify_all();
            if (!disk->blockedFlushCondition.wait_for(lock,
                    std::chrono::seconds(5), [&]() {
                        return disk->releaseFlushCallback;
                    }))
                disk->flushCallbackTimedOut = true;
        }
    }
    if (disk->removeOnFlush &&
        (disk->removeOnFlushAt == 0 || disk->flushes == disk->removeOnFlushAt)) {
        disk->removed = block::mark_device_offline(
            disk->registryIndex, disk->registrationId);
        register_fake_replacement_after_removal(disk);
        if (disk->attemptReplacementMountDuringFlush) {
            disk->attemptReplacementMountDuringFlush = false;
            const vfs::PartitionMountResult replacementMount =
                vfs::mount_partition_detailed("/mnt/dm37-removal-race",
                    disk->replacementIndex,
                    disk->replacementMountDuringFlushPartition);
            disk->replacementMountDuringFlushError = replacementMount.error;
        }
        return block::BLOCK_ERR_NO_MEDIA;
    }
    return disk->failFlush ||
        (disk->failFlushAtCall != 0 && disk->flushes == disk->failFlushAtCall) ||
        (disk->failFlushAtCall2 != 0 &&
         disk->flushes == disk->failFlushAtCall2)
        ? disk->failFlushStatus : block::BLOCK_OK;
}

uint8_t register_fake(FakeDisk& disk, bool writable = false,
                      bool withFlush = false, bool flushKnown = false,
                      bool durableCompletion = false,
                      uint16_t requiredAlignment = 0,
                      uint32_t maxTransferBytes = 0,
                      block::BootProvenance boot = block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT,
                      block::DeviceType transport = block::BDEV_ATA_PIO,
                      bool pciLocationValid = false, uint32_t pciSegment = 0,
                      uint8_t pciBus = 0, uint8_t pciDevice = 0,
                      uint8_t pciFunction = 0, bool ataTargetValid = false,
                      uint8_t ataChannel = 0, uint8_t ataTarget = 0,
                      uint32_t namespaceId = 0,
                      bool usbIdentityValid = false,
                      uint16_t usbVendorId = 0, uint16_t usbProductId = 0,
                      uint8_t usbPort = 0, uint8_t usbInterface = 0,
                      uint8_t usbLun = 0, bool ahciPortValid = false,
                      uint8_t ahciPort = 0, uint8_t usbSyncCacheState = 0)
{
    disk.driverId = static_cast<uint8_t>(g_nextDriverId++);
    g_fakeDisks[disk.driverId] = &disk;
    block::BlockDevice descriptor = {};
    descriptor.active = true;
    descriptor.type = transport;
    descriptor.bootProvenance = boot;
    descriptor.driverIndex = disk.driverId;
    descriptor.totalSectors = disk.sectorCount;
    descriptor.sectorSize = disk.sectorSize;
    std::strncpy(descriptor.name, "fake-storage", sizeof(descriptor.name) - 1);
    std::strncpy(descriptor.model, "DM2 memory fixture", sizeof(descriptor.model) - 1);
    std::strncpy(descriptor.serial, "FAKE-ONLY", sizeof(descriptor.serial) - 1);
    descriptor.readFn = fake_read;
    descriptor.writeFn = writable ? fake_write : nullptr;
    descriptor.flushFn = withFlush ? fake_flush : nullptr;
    descriptor.flushSemanticsKnown = flushKnown;
    descriptor.writeCompletionDurable = durableCompletion;
    descriptor.requiredBufferAlignment = requiredAlignment;
    descriptor.maxTransferBytes = maxTransferBytes;
    descriptor.pciLocationValid = pciLocationValid;
    descriptor.pciSegment = pciSegment;
    descriptor.pciBus = pciBus;
    descriptor.pciDevice = pciDevice;
    descriptor.pciFunction = pciFunction;
    descriptor.ataTargetValid = ataTargetValid;
    descriptor.ataChannel = ataChannel;
    descriptor.ataTarget = ataTarget;
    descriptor.namespaceId = namespaceId;
    descriptor.usbIdentityValid = usbIdentityValid;
    descriptor.usbVendorId = usbVendorId;
    descriptor.usbProductId = usbProductId;
    descriptor.usbPort = usbPort;
    descriptor.usbInterface = usbInterface;
    descriptor.usbLun = usbLun;
    descriptor.usbSyncCacheState = usbSyncCacheState;
    descriptor.ahciPortValid = ahciPortValid;
    descriptor.ahciPort = ahciPort;
    const uint8_t index = block::register_device(descriptor);
    if (index != 0xFF) {
        disk.registryIndex = index;
        block::BlockDevice registered = {};
        if (block::copy_device(index, registered))
            disk.registrationId = registered.registrationId;
    }
    return index;
}

void register_fake_replacement_after_removal(FakeDisk* removed)
{
    if (!removed || !removed->replacementOnRemoval) return;
    FakeDisk* replacement = removed->replacementOnRemoval;
    const uint8_t replacementIndex = register_fake(*replacement, true, true,
        true, false, 0, 1024u * 1024u,
        block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT,
        block::BDEV_USB_MASS);
    if (replacementIndex != 0xFF) {
        removed->replacementIndex = replacementIndex;
        removed->replacementRegisteredDuringRemoval = true;
    }
}

bool unregister_fake(uint8_t index, FakeDisk& disk)
{
    if (!block::unregister_device(index)) return false;
    g_fakeDisks[disk.driverId] = nullptr;
    return true;
}

struct AtaFlushFakeIo {
    uint16_t ioBase;
    uint8_t statuses[16];
    size_t statusCount;
    size_t statusIndex;
    uint16_t writePorts[8];
    uint8_t writeValues[8];
    size_t writeCount;
    uint64_t tick;
};

struct FakeBot {
    FakeDisk* media;
    bool present;
    bool writeProtected;
    bool noSerial;
    bool syncCacheSupported;
    bool syncCacheFailure;
    bool syntheticLargeMedia;
    uint64_t capacitySectors;
    uint32_t blockSize;
    bool commandActive;
    bool commandFailed;
    bool dataStageStalled;
    bool dataIsMedia;
    bool dataOut;
    uint8_t command[16];
    uint8_t commandLength;
    uint8_t direction;
    uint32_t tag;
    uint32_t transferLength;
    uint32_t dataTransferred;
    uint64_t mediaOffset;
    uint8_t fixedData[96];
    uint32_t fixedDataLength;
    uint32_t fixedDataOffset;
    usb_storage::SCSISenseData pendingSense;
    uint8_t failOpcode;
    uint8_t failSenseKey;
    uint8_t failSenseAsc;
    uint8_t failSenseAscq;
    bool failNextCbw;
    bool failNextDataIn;
    bool failNextDataOut;
    bool failNextCsw;
    bool failRequestSense;
    bool disconnectDuringData;
    bool disconnectDuringDataOut;
    bool disconnectBeforeCsw;
    bool disconnectDuringSyncCache;
    bool failResetNext;
    uint8_t lastCbwFlags;
    uint32_t lastCbwTransferLength;
    uint8_t lastCbwCommandLength;
    uint8_t lastWriteCommand[16];
    uint8_t lastWriteCommandLength;
    uint8_t corruptNextCsw;
    bool noMedia;
    bool notReady;
    uint32_t read10Commands;
    uint32_t read16Commands;
    uint32_t write10Commands;
    uint32_t write16Commands;
    uint32_t resetCommands;
    uint32_t clearHaltCommands;
    uint8_t lastOpcode;

    FakeBot() : media(nullptr), present(false), writeProtected(false), noSerial(false),
        syncCacheSupported(true), syncCacheFailure(false),
        syntheticLargeMedia(false), capacitySectors(0), blockSize(0),
        commandActive(false), commandFailed(false), dataStageStalled(false),
        dataIsMedia(false),
        dataOut(false), command{}, commandLength(0), direction(0), tag(0),
        transferLength(0), dataTransferred(0), mediaOffset(0), fixedData{},
        fixedDataLength(0), fixedDataOffset(0), pendingSense{}, failOpcode(0),
        failSenseKey(0), failSenseAsc(0), failSenseAscq(0), failNextCbw(false),
        failNextDataIn(false), failNextDataOut(false), failNextCsw(false),
        failRequestSense(false), disconnectDuringData(false),
        disconnectDuringDataOut(false), disconnectBeforeCsw(false),
        disconnectDuringSyncCache(false), failResetNext(false),
        lastCbwFlags(0), lastCbwTransferLength(0), lastCbwCommandLength(0),
        lastWriteCommand{}, lastWriteCommandLength(0), corruptNextCsw(0),
        noMedia(false), notReady(false), read10Commands(0),
        read16Commands(0), write10Commands(0), write16Commands(0),
        resetCommands(0), clearHaltCommands(0), lastOpcode(0) {}
};

uint32_t g_usbChecks = 0;
FakeBot g_usbBot;
usb::Device g_usbDevice;
bool g_usbPortConnected = true;
bool g_usbConnectionChangePending = false;

struct AtaPioFakeIo {
    uint16_t ioBase;
    uint8_t statuses[32];
    size_t statusCount;
    size_t statusIndex;
    uint8_t error;
    uint16_t writePorts[64];
    uint8_t writeValues[64];
    size_t writeCount;
    uint32_t readWords;
    uint32_t writtenWords;
    uint16_t firstWrittenWord;
    uint32_t delayCount;
    uint64_t tick;
    uint64_t completionReadyAfterTick;
};

uint8_t fake_ata_pio_read8(void* context, uint16_t port)
{
    AtaPioFakeIo* io = static_cast<AtaPioFakeIo*>(context);
    if (port == static_cast<uint16_t>(io->ioBase + ata::ATA_REG_STATUS)) {
        if (io->statusIndex >= io->statusCount &&
            io->completionReadyAfterTick != 0 &&
            io->tick >= io->completionReadyAfterTick)
            return ata::ATA_SR_DRDY;
        const size_t index = io->statusIndex < io->statusCount
            ? io->statusIndex++ : io->statusCount - 1;
        return io->statuses[index];
    }
    if (port == static_cast<uint16_t>(io->ioBase + ata::ATA_REG_ERROR))
        return io->error;
    return 0;
}

uint64_t fake_ata_pio_ticks(void* context)
{
    return static_cast<AtaPioFakeIo*>(context)->tick++;
}

void fake_ata_pio_write8(void* context, uint16_t port, uint8_t value)
{
    AtaPioFakeIo* io = static_cast<AtaPioFakeIo*>(context);
    if (io->writeCount < 64) {
        io->writePorts[io->writeCount] = port;
        io->writeValues[io->writeCount] = value;
        ++io->writeCount;
    }
}

uint16_t fake_ata_pio_read16(void* context, uint16_t)
{
    AtaPioFakeIo* io = static_cast<AtaPioFakeIo*>(context);
    ++io->readWords;
    return 0xABCDu;
}

void fake_ata_pio_write16(void* context, uint16_t, uint16_t value)
{
    AtaPioFakeIo* io = static_cast<AtaPioFakeIo*>(context);
    if (io->writtenWords == 0) io->firstWrittenWord = value;
    ++io->writtenWords;
}

void fake_ata_pio_delay(void* context, uint16_t)
{
    ++static_cast<AtaPioFakeIo*>(context)->delayCount;
}

ata::AtaPioIoOps fake_ata_pio_ops(AtaPioFakeIo& io)
{
    ata::AtaPioIoOps ops = {
        &io, fake_ata_pio_read8, fake_ata_pio_write8,
        fake_ata_pio_read16, fake_ata_pio_write16, fake_ata_pio_delay,
        nullptr
    };
    return ops;
}

uint8_t fake_ata_read8(void* context, uint16_t port)
{
    AtaFlushFakeIo* io = static_cast<AtaFlushFakeIo*>(context);
    if (port == static_cast<uint16_t>(io->ioBase + ata::ATA_REG_STATUS)) {
        const size_t index = io->statusIndex < io->statusCount
            ? io->statusIndex++ : io->statusCount - 1;
        return io->statuses[index];
    }
    return 0;
}

uint64_t fake_ata_flush_ticks(void* context)
{
    return static_cast<AtaFlushFakeIo*>(context)->tick++;
}

void fake_ata_write8(void* context, uint16_t port, uint8_t value)
{
    AtaFlushFakeIo* io = static_cast<AtaFlushFakeIo*>(context);
    if (io->writeCount < 8) {
        io->writePorts[io->writeCount] = port;
        io->writeValues[io->writeCount] = value;
        ++io->writeCount;
    }
}

void write_u16(uint8_t* p, uint16_t v)
{
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}

void write_u32(uint8_t* p, uint32_t v)
{
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
    p[2] = static_cast<uint8_t>(v >> 16);
    p[3] = static_cast<uint8_t>(v >> 24);
}

void write_u64(uint8_t* p, uint64_t v)
{
    write_u32(p, static_cast<uint32_t>(v));
    write_u32(p + 4, static_cast<uint32_t>(v >> 32));
}

uint8_t* sector(FakeDisk& disk, uint64_t lba)
{
    if (disk.sparse) {
        if (lba == 0) return disk.sparseMbr.data();
        std::vector<uint8_t>& stored = disk.sparseSectors[lba];
        if (stored.empty()) stored.assign(disk.sectorSize, 0);
        return stored.data();
    }
    return disk.bytes.data() + static_cast<size_t>(lba * disk.sectorSize);
}

void set_mbr_signature(FakeDisk& disk)
{
    uint8_t* mbr = sector(disk, 0);
    mbr[510] = 0x55;
    mbr[511] = 0xAA;
}

void set_mbr_partition(FakeDisk& disk, uint8_t slot, uint8_t status,
                       uint8_t type, uint32_t start, uint32_t count)
{
    uint8_t* entry = sector(disk, 0) + 446 + static_cast<uint32_t>(slot) * 16;
    entry[0] = status;
    entry[4] = type;
    write_u32(entry + 8, start);
    write_u32(entry + 12, count);
}

enum class GptFixture {
    Valid,
    PrimaryHeaderCrcBad,
    BackupHeaderCrcBad,
    PrimaryArrayCrcBad,
    BothArrayCrcBad,
    OutOfUsableRange,
    OverlappingPartitions,
    CopiesDisagree,
    TooManyEntries,
};

void write_gpt_header(FakeDisk& disk, uint64_t lba, uint64_t backupLba,
                      uint64_t firstUsable, uint64_t lastUsable,
                      uint64_t entriesLba, uint32_t entryCount,
                      uint32_t arrayCrc)
{
    uint8_t* header = sector(disk, lba);
    std::memset(header, 0, disk.sectorSize);
    std::memcpy(header, "EFI PART", 8);
    write_u32(header + 8, 0x00010000u);
    write_u32(header + 12, 92);
    write_u64(header + 24, lba);
    write_u64(header + 32, backupLba);
    write_u64(header + 40, firstUsable);
    write_u64(header + 48, lastUsable);
    for (uint8_t i = 0; i < 16; ++i) header[56 + i] = static_cast<uint8_t>(i + 1);
    write_u64(header + 72, entriesLba);
    write_u32(header + 80, entryCount);
    write_u32(header + 84, 128);
    write_u32(header + 88, arrayCrc);
    write_u32(header + 16, 0);
    write_u32(header + 16, storage::crc32(header, 92));
}

void build_gpt(FakeDisk& disk, GptFixture fixture = GptFixture::Valid)
{
    std::fill(disk.bytes.begin(), disk.bytes.end(), 0);
    const uint32_t entryCount = fixture == GptFixture::TooManyEntries ? 129 : 128;
    const uint64_t arrayBytes = static_cast<uint64_t>(entryCount) * 128;
    const uint64_t arraySectors = (arrayBytes + disk.sectorSize - 1) / disk.sectorSize;
    const uint64_t primaryArrayLba = 2;
    const uint64_t backupHeaderLba = disk.sectorCount - 1;
    const uint64_t backupArrayLba = backupHeaderLba - arraySectors;
    const uint64_t firstUsable = primaryArrayLba + arraySectors;
    const uint64_t lastUsable = backupArrayLba - 1;
    std::vector<uint8_t> entries(static_cast<size_t>(arrayBytes), 0);

    uint8_t* first = entries.data();
    first[0] = 0x28;
    first[16] = 0x42;
    uint64_t firstStart = firstUsable + 4;
    uint64_t firstEnd = firstStart + 60;
    if (fixture == GptFixture::OutOfUsableRange) firstEnd = lastUsable + 1;
    write_u64(first + 32, firstStart);
    write_u64(first + 40, firstEnd);
    write_u64(first + 48, 0x1000000000000001ull);
    const char* name = "System";
    for (uint8_t i = 0; name[i]; ++i) write_u16(first + 56 + i * 2, name[i]);

    if (fixture == GptFixture::OverlappingPartitions) {
        uint8_t* second = entries.data() + 128;
        second[0] = 0x29;
        second[16] = 0x43;
        write_u64(second + 32, firstStart + 20);
        write_u64(second + 40, firstEnd + 20);
    }

    const uint32_t entriesCrc = storage::crc32(entries.data(), entries.size());
    for (uint64_t i = 0; i < arraySectors; ++i) {
        uint8_t* primary = sector(disk, primaryArrayLba + i);
        uint8_t* backup = sector(disk, backupArrayLba + i);
        const size_t offset = static_cast<size_t>(i * disk.sectorSize);
        const size_t amount = entries.size() - offset < disk.sectorSize
            ? entries.size() - offset : disk.sectorSize;
        std::memcpy(primary, entries.data() + offset, amount);
        std::memcpy(backup, entries.data() + offset, amount);
    }
    write_gpt_header(disk, 1, backupHeaderLba, firstUsable, lastUsable,
                     primaryArrayLba, entryCount, entriesCrc);
    write_gpt_header(disk, backupHeaderLba, 1, firstUsable, lastUsable,
                     backupArrayLba, entryCount, entriesCrc);
    if (fixture == GptFixture::CopiesDisagree) {
        write_gpt_header(disk, backupHeaderLba, 1, firstUsable + 1, lastUsable,
                         backupArrayLba, entryCount, entriesCrc);
    }

    set_mbr_signature(disk);
    const uint32_t protectiveCount = disk.sectorCount - 1 > 0xFFFFFFFFull
        ? 0xFFFFFFFFu : static_cast<uint32_t>(disk.sectorCount - 1);
    set_mbr_partition(disk, 0, 0, 0xEE, 1, protectiveCount);

    if (fixture == GptFixture::PrimaryHeaderCrcBad) sector(disk, 1)[16] ^= 0x80;
    if (fixture == GptFixture::BackupHeaderCrcBad) sector(disk, backupHeaderLba)[16] ^= 0x80;
    if (fixture == GptFixture::PrimaryArrayCrcBad ||
        fixture == GptFixture::BothArrayCrcBad) sector(disk, primaryArrayLba)[150] ^= 0x01;
    if (fixture == GptFixture::BothArrayCrcBad) sector(disk, backupArrayLba)[150] ^= 0x01;
}

uint16_t read_u16(const uint8_t* p);
uint32_t read_u32(const uint8_t* p);
uint64_t read_u64(const uint8_t* p);

void refresh_gpt_fixture_crcs(FakeDisk& disk)
{
    const uint64_t backupHeaderLba = disk.sectorCount - 1;
    const uint64_t backupArrayLba = read_u64(sector(disk, backupHeaderLba) + 72);
    const uint64_t primaryArrayLba = read_u64(sector(disk, 1) + 72);
    const uint32_t entryCount = read_u32(sector(disk, 1) + 80);
    const uint32_t entrySize = read_u32(sector(disk, 1) + 84);
    const size_t arrayBytes = static_cast<size_t>(entryCount) * entrySize;
    std::vector<uint8_t> primaryArray(arrayBytes);
    const uint64_t arraySectors = (arrayBytes + disk.sectorSize - 1) /
                                  disk.sectorSize;
    for (uint64_t i = 0; i < arraySectors; ++i) {
        const size_t offset = static_cast<size_t>(i * disk.sectorSize);
        const size_t amount = arrayBytes - offset < disk.sectorSize
            ? arrayBytes - offset : disk.sectorSize;
        std::memcpy(primaryArray.data() + offset,
                    sector(disk, primaryArrayLba + i), amount);
    }
    const uint32_t arrayCrc = storage::crc32(primaryArray.data(), arrayBytes);
    write_u32(sector(disk, 1) + 88, arrayCrc);
    write_u32(sector(disk, backupHeaderLba) + 88, arrayCrc);
    for (uint64_t lba : {uint64_t(1), backupHeaderLba}) {
        uint8_t* header = sector(disk, lba);
        write_u32(header + 16, 0);
        write_u32(header + 16, storage::crc32(header, read_u32(header + 12)));
    }
    (void)backupArrayLba;
}

void build_gpt_three_partitions(FakeDisk& disk)
{
    build_gpt(disk);
    const uint64_t firstUsable = read_u64(sector(disk, 1) + 40);
    const uint64_t firstStart = read_u64(sector(disk, 2) + 32);
    const uint64_t firstEnd = read_u64(sector(disk, 2) + 40);
    const uint64_t secondStart = firstEnd + 9;
    const uint64_t secondEnd = secondStart + 60;
    const uint64_t thirdStart = secondEnd + 9;
    const uint64_t thirdEnd = thirdStart + 60;
    uint8_t entries[16384];
    std::memcpy(entries, sector(disk, 2), sizeof(entries));
    uint8_t* second = entries + 128;
    uint8_t* third = entries + 256;
    std::memset(second, 0, 128);
    std::memset(third, 0, 128);
    second[0] = 0x28;
    third[0] = 0x28;
    for (uint8_t i = 0; i < 16; ++i) {
        second[16 + i] = static_cast<uint8_t>(0x50 + i);
        third[16 + i] = static_cast<uint8_t>(0x70 + i);
    }
    write_u64(second + 32, secondStart);
    write_u64(second + 40, secondEnd);
    write_u64(third + 32, thirdStart);
    write_u64(third + 40, thirdEnd);
    const char* middleName = "Middle";
    const char* lastName = "Last";
    for (uint8_t i = 0; middleName[i]; ++i)
        write_u16(second + 56 + i * 2, static_cast<uint16_t>(middleName[i]));
    for (uint8_t i = 0; lastName[i]; ++i)
        write_u16(third + 56 + i * 2, static_cast<uint16_t>(lastName[i]));
    const uint64_t primaryArrayLba = read_u64(sector(disk, 1) + 72);
    const uint64_t backupArrayLba = read_u64(sector(disk, disk.sectorCount - 1) + 72);
    const uint32_t arraySectors = static_cast<uint32_t>(
        (sizeof(entries) + disk.sectorSize - 1) / disk.sectorSize);
    for (uint32_t i = 0; i < arraySectors; ++i) {
        const size_t offset = static_cast<size_t>(i) * disk.sectorSize;
        const size_t amount = sizeof(entries) - offset < disk.sectorSize
            ? sizeof(entries) - offset : disk.sectorSize;
        std::memcpy(sector(disk, primaryArrayLba + i), entries + offset, amount);
        std::memcpy(sector(disk, backupArrayLba + i), entries + offset, amount);
    }
    refresh_gpt_fixture_crcs(disk);
    (void)firstUsable;
    (void)firstStart;
}

void build_mbr_three_partitions(FakeDisk& disk)
{
    std::fill(disk.bytes.begin(), disk.bytes.end(), 0);
    uint8_t* mbr = sector(disk, 0);
    for (uint32_t i = 0; i < disk.sectorSize; ++i)
        mbr[i] = static_cast<uint8_t>(i * 29u + 0x31u);
    std::memset(mbr + 446, 0, 64);
    write_u32(mbr + 440, 0xA1B2C3D4u);
    const uint32_t start = disk.sectorSize == 512 ? 2048u : 8u;
    const uint32_t count = disk.sectorSize == 512 ? 64u : 8u;
    set_mbr_partition(disk, 0, 0, 0x0C, start, count);
    set_mbr_partition(disk, 1, 0, 0x0C, start + count + 8, count);
    set_mbr_partition(disk, 2, 0, 0x0C, start + 2 * (count + 8), count);
    set_mbr_signature(disk);
    for (uint8_t slot = 0; slot < 3; ++slot) {
        const uint32_t partitionStart = start + slot * (count + 8);
        for (uint32_t sectorOffset = 0; sectorOffset < count; ++sectorOffset)
            std::memset(sector(disk, partitionStart + sectorOffset),
                static_cast<int>(0x31u + slot * 0x20u + sectorOffset),
                disk.sectorSize);
    }
}

bool verify_gpt_delete_independent(FakeDisk& disk,
                                   const std::vector<uint8_t>& before,
                                   const storage::PartitionEntry& deleted)
{
    const uint8_t* currentMbr = sector(disk, 0);
    const uint8_t* oldMbr = before.data();
    if (std::memcmp(currentMbr, oldMbr, disk.sectorSize) != 0 ||
        currentMbr[510] != 0x55 || currentMbr[511] != 0xAA ||
        currentMbr[450] != 0xEE) return false;
    const uint64_t headerLbas[2] = {1, disk.sectorCount - 1};
    const uint8_t* headers[2] = {sector(disk, headerLbas[0]),
                                 sector(disk, headerLbas[1])};
    uint64_t arrayLbas[2] = {0, 0};
    uint32_t entryCount = 0, entrySize = 0;
    size_t arrayBytes = 0;
    for (uint8_t copy = 0; copy < 2; ++copy) {
        const uint8_t* header = headers[copy];
        if (std::memcmp(header, "EFI PART", 8) != 0) return false;
        const uint32_t headerSize = read_u32(header + 12);
        std::vector<uint8_t> headerCopy(header, header + disk.sectorSize);
        const uint32_t expectedHeaderCrc = read_u32(header + 16);
        write_u32(headerCopy.data() + 16, 0);
        if (storage::crc32(headerCopy.data(), headerSize) != expectedHeaderCrc)
            return false;
        arrayLbas[copy] = read_u64(header + 72);
        if (copy == 0) {
            entryCount = read_u32(header + 80);
            entrySize = read_u32(header + 84);
            arrayBytes = static_cast<size_t>(entryCount) * entrySize;
        } else if (entryCount != read_u32(header + 80) ||
                   entrySize != read_u32(header + 84)) return false;
        std::vector<uint8_t> array(arrayBytes);
        for (size_t offset = 0; offset < arrayBytes; offset += disk.sectorSize) {
            const size_t amount = arrayBytes - offset < disk.sectorSize
                ? arrayBytes - offset : disk.sectorSize;
            std::memcpy(array.data() + offset,
                sector(disk, arrayLbas[copy] + offset / disk.sectorSize), amount);
        }
        if (storage::crc32(array.data(), array.size()) != read_u32(header + 88))
            return false;
        if (copy == 0) {
            const size_t slotOffset = static_cast<size_t>(deleted.partitionNumber - 1) * entrySize;
            if (slotOffset + entrySize > array.size() ||
                !std::all_of(array.begin() + slotOffset,
                    array.begin() + slotOffset + entrySize,
                    [](uint8_t value) { return value == 0; })) return false;
        }
        const uint8_t* oldHeader = before.data() +
            static_cast<size_t>(headerLbas[copy] * disk.sectorSize);
        const uint64_t oldArrayLba = read_u64(oldHeader + 72);
        std::vector<uint8_t> oldArray(arrayBytes);
        for (size_t offset = 0; offset < arrayBytes; offset += disk.sectorSize) {
            const size_t amount = arrayBytes - offset < disk.sectorSize
                ? arrayBytes - offset : disk.sectorSize;
            std::memcpy(oldArray.data() + offset,
                before.data() + static_cast<size_t>(oldArrayLba * disk.sectorSize) + offset,
                amount);
        }
        const size_t slotOffset = static_cast<size_t>(deleted.partitionNumber - 1) * entrySize;
        if (std::memcmp(array.data(), oldArray.data(), slotOffset) != 0 ||
            std::memcmp(array.data() + slotOffset + entrySize,
                oldArray.data() + slotOffset + entrySize,
                arrayBytes - slotOffset - entrySize) != 0) return false;
        std::vector<uint8_t> headerBefore(oldHeader, oldHeader + disk.sectorSize);
        for (uint32_t i = 0; i < disk.sectorSize; ++i) {
            if ((i >= 16 && i < 20) || (i >= 88 && i < 92)) continue;
            if (header[i] != headerBefore[i]) return false;
        }
    }
    return arrayLbas[0] != arrayLbas[1];
}

bool verify_mbr_delete_independent(FakeDisk& disk,
                                   const std::vector<uint8_t>& before,
                                   const storage::PartitionEntry& deleted)
{
    const uint32_t entryOffset = 446u +
        static_cast<uint32_t>(deleted.partitionNumber - 1) * 16u;
    for (uint32_t i = 0; i < disk.sectorSize; ++i) {
        const uint8_t expected = i >= entryOffset && i < entryOffset + 16u
            ? 0 : before[i];
        if (sector(disk, 0)[i] != expected) return false;
    }
    return sector(disk, 0)[510] == 0x55 && sector(disk, 0)[511] == 0xAA;
}

bool all_unwritten_sectors_unchanged(FakeDisk& disk,
                                     const std::vector<uint8_t>& before)
{
    for (uint64_t lba = 0; lba < disk.sectorCount; ++lba) {
        bool written = false;
        for (const FakeWriteRecord& write : disk.writeLog) {
            if (lba >= write.lba && lba - write.lba < write.count) {
                written = true;
                break;
            }
        }
        if (!written && std::memcmp(sector(disk, lba),
                before.data() + static_cast<size_t>(lba * disk.sectorSize),
                disk.sectorSize) != 0) return false;
    }
    return true;
}

bool find_partition_number(const storage::PartitionTableModel& table,
                           uint16_t number, storage::PartitionEntry& output)
{
    for (uint16_t i = 0; i < table.partitionCount; ++i) {
        if (table.partitions[i].partitionNumber == number) {
            output = table.partitions[i];
            return true;
        }
    }
    return false;
}

storage::DeletePartitionRequest make_delete_request(
    uint8_t index, storage::PartitionScheme scheme,
    const storage::PartitionEntry& partition)
{
    storage::DeletePartitionRequest request = {};
    storage::capture_target_identity(index, request.targetSnapshot);
    request.partitionScheme = scheme;
    request.partitionSnapshot = partition;
    request.expectedRegistryGeneration =
        request.targetSnapshot.registryGeneration;
    return request;
}

void build_empty_gpt(FakeDisk& disk)
{
    std::fill(disk.bytes.begin(), disk.bytes.end(), 0);
    const uint32_t entryCount = 128;
    const uint64_t arrayBytes = static_cast<uint64_t>(entryCount) * 128;
    const uint64_t arraySectors = (arrayBytes + disk.sectorSize - 1) / disk.sectorSize;
    const uint64_t backupHeaderLba = disk.sectorCount - 1;
    const uint64_t backupArrayLba = backupHeaderLba - arraySectors;
    const uint64_t firstUsable = 2 + arraySectors;
    const uint64_t lastUsable = backupArrayLba - 1;
    std::vector<uint8_t> entries(static_cast<size_t>(arrayBytes), 0);
    const uint32_t entriesCrc = storage::crc32(entries.data(), entries.size());
    for (uint64_t i = 0; i < arraySectors; ++i) {
        const size_t offset = static_cast<size_t>(i * disk.sectorSize);
        const size_t amount = entries.size() - offset < disk.sectorSize
            ? entries.size() - offset : disk.sectorSize;
        std::memcpy(sector(disk, 2 + i), entries.data() + offset, amount);
        std::memcpy(sector(disk, backupArrayLba + i), entries.data() + offset, amount);
    }
    write_gpt_header(disk, 1, backupHeaderLba, firstUsable, lastUsable,
                     2, entryCount, entriesCrc);
    write_gpt_header(disk, backupHeaderLba, 1, firstUsable, lastUsable,
                     backupArrayLba, entryCount, entriesCrc);
    set_mbr_signature(disk);
    set_mbr_partition(disk, 0, 0, 0xEE, 1,
        disk.sectorCount - 1 > 0xFFFFFFFFull
            ? 0xFFFFFFFFu : static_cast<uint32_t>(disk.sectorCount - 1));
}

uint16_t read_u16(const uint8_t* p);
uint32_t read_u32(const uint8_t* p);
uint64_t read_u64(const uint8_t* p);

void build_full_gpt(FakeDisk& disk)
{
    std::fill(disk.bytes.begin(), disk.bytes.end(), 0);
    const uint32_t entryCount = 128;
    const uint32_t entrySize = 128;
    const uint64_t arrayBytes = static_cast<uint64_t>(entryCount) * entrySize;
    const uint64_t arraySectors = arrayBytes / disk.sectorSize;
    const uint64_t backupHeaderLba = disk.sectorCount - 1;
    const uint64_t backupArrayLba = backupHeaderLba - arraySectors;
    const uint64_t firstUsable = 2 + arraySectors;
    const uint64_t lastUsable = backupArrayLba - 1;
    std::vector<uint8_t> entries(static_cast<size_t>(arrayBytes), 0);
    for (uint32_t i = 0; i < entryCount; ++i) {
        uint8_t* entry = entries.data() + static_cast<size_t>(i) * entrySize;
        entry[0] = 0x28;
        entry[16] = static_cast<uint8_t>(i + 1);
        entry[17] = 0x53;
        const uint64_t start = firstUsable + i * 2;
        write_u64(entry + 32, start);
        write_u64(entry + 40, start);
    }
    const uint32_t entriesCrc = storage::crc32(entries.data(), entries.size());
    for (uint64_t i = 0; i < arraySectors; ++i) {
        const size_t offset = static_cast<size_t>(i * disk.sectorSize);
        const size_t amount = entries.size() - offset < disk.sectorSize
            ? entries.size() - offset : disk.sectorSize;
        std::memcpy(sector(disk, 2 + i), entries.data() + offset, amount);
        std::memcpy(sector(disk, backupArrayLba + i), entries.data() + offset, amount);
    }
    write_gpt_header(disk, 1, backupHeaderLba, firstUsable, lastUsable,
                     2, entryCount, entriesCrc);
    write_gpt_header(disk, backupHeaderLba, 1, firstUsable, lastUsable,
                     backupArrayLba, entryCount, entriesCrc);
    set_mbr_signature(disk);
    set_mbr_partition(disk, 0, 0, 0xEE, 1,
        disk.sectorCount - 1 > 0xFFFFFFFFull
            ? 0xFFFFFFFFu : static_cast<uint32_t>(disk.sectorCount - 1));
}

bool current_regions(uint8_t index, FakeDisk& disk,
                     storage::UnallocatedRegion* regions,
                     uint16_t& count)
{
    storage::PartitionTableModel table = {};
    return storage::parse_partition_table(index, table) &&
        storage::compute_unallocated_regions(table, disk.sectorCount,
            disk.sectorSize, regions, storage::MAX_UNALLOCATED_REGIONS, count);
}

storage::CreatePartitionRequest make_create_request(
    uint8_t index, storage::PartitionScheme scheme,
    const storage::UnallocatedRegion& region, uint64_t sizeBytes,
    bool maximum, uint8_t guidSeed = 0x91)
{
    storage::CreatePartitionRequest request = {};
    storage::capture_target_identity(index, request.targetSnapshot);
    request.requestedScheme = scheme;
    request.selectedRegion = region;
    request.requestedSizeBytes = sizeBytes;
    request.useMaximumSize = maximum;
    request.partitionType = scheme == storage::PARTITION_SCHEME_GPT
        ? storage::CREATE_PARTITION_GPT_BASIC_DATA
        : storage::CREATE_PARTITION_MBR_FAT32_LBA;
    std::strncpy(request.gptName, "New Volume", sizeof(request.gptName) - 1);
    request.expectedRegistryGeneration = request.targetSnapshot.registryGeneration;
    request.testGuidProvided = true;
    for (uint8_t i = 0; i < 16; ++i)
        request.testUniqueGuid[i] = static_cast<uint8_t>(guidSeed + i * 3);
    return request;
}

storage::Fat32FormatRequest make_format_request(
    uint8_t index, const storage::PartitionEntry& partition,
    const char* label = "", uint32_t volumeId = 0x1234ABCDu)
{
    storage::Fat32FormatRequest request = {};
    storage::capture_target_identity(index, request.targetSnapshot);
    storage::PartitionTableModel table = {};
    storage::parse_partition_table(index, table);
    request.partitionScheme = table.scheme;
    request.partitionSnapshot = partition;
    std::memcpy(request.gptDiskGuid, table.primaryDiskGuid,
                sizeof(request.gptDiskGuid));
    request.mbrDiskSignature = table.mbrDiskSignature;
    if (label)
        std::strncpy(request.volumeLabel, label,
                     sizeof(request.volumeLabel) - 1);
    request.expectedRegistryGeneration =
        request.targetSnapshot.registryGeneration;
    request.testVolumeIdProvided = true;
    request.testVolumeId = volumeId;
    return request;
}

storage::PartitionWipeRequest make_partition_wipe_request(
    uint8_t index, const storage::PartitionEntry& partition)
{
    storage::PartitionWipeRequest request = {};
    storage::capture_target_identity(index, request.targetSnapshot);
    storage::PartitionTableModel table = {};
    storage::parse_partition_table(index, table);
    request.partitionScheme = table.scheme;
    request.partitionSnapshot = partition;
    std::memcpy(request.gptDiskGuid, table.primaryDiskGuid,
                sizeof(request.gptDiskGuid));
    request.mbrDiskSignature = table.mbrDiskSignature;
    request.expectedRegistryGeneration =
        request.targetSnapshot.registryGeneration;
    return request;
}

void prepare_wipe_mbr(FakeDisk& disk, uint32_t firstStart,
                      uint32_t firstCount, uint32_t secondStart,
                      uint32_t secondCount)
{
    std::fill(disk.bytes.begin(), disk.bytes.end(), 0xA7);
    uint8_t* mbr = sector(disk, 0);
    std::memset(mbr + 446, 0, 64);
    write_u32(mbr + 440, 0xD34A5EEDu);
    set_mbr_partition(disk, 0, 0, 0x0C, firstStart, firstCount);
    set_mbr_partition(disk, 1, 0, 0x07, secondStart, secondCount);
    set_mbr_signature(disk);
}

storage::WholeDiskEraseRequest make_whole_disk_erase_request(
    uint8_t index,
    storage::WholeDiskEraseScope scope =
        storage::WHOLE_DISK_ERASE_ALL_ADDRESSABLE_SECTORS)
{
    storage::WholeDiskEraseRequest request = {};
    storage::capture_target_identity(index, request.targetSnapshot);
    request.expectedRegistryGeneration =
        request.targetSnapshot.registryGeneration;
    request.scope = scope;
    return request;
}

void prepare_whole_disk_mbr(FakeDisk& disk, bool activeFirst = false,
                            uint8_t firstType = 0x0Cu,
                            uint32_t firstStart = 8,
                            uint32_t firstCount = 9,
                            uint32_t secondStart = 24,
                            uint32_t secondCount = 11)
{
    for (uint64_t lba = 0; lba < disk.sectorCount; ++lba)
        std::memset(sector(disk, lba),
            static_cast<int>((lba * 37u + 0x53u) & 0xFFu), disk.sectorSize);
    uint8_t* mbr = sector(disk, 0);
    std::memset(mbr + 446, 0, 64);
    write_u32(mbr + 440, 0xD34A5EEDu);
    set_mbr_partition(disk, 0, activeFirst ? 0x80 : 0, firstType,
                      firstStart, firstCount);
    set_mbr_partition(disk, 1, 0, 0x0Cu, secondStart, secondCount);
    set_mbr_signature(disk);
}

void prepare_whole_disk_gpt(FakeDisk& disk, bool efiSystem = false)
{
    build_gpt_three_partitions(disk);
    const uint64_t backupHeaderLba = disk.sectorCount - 1;
    const uint64_t primaryArrayLba = read_u64(sector(disk, 1) + 72);
    const uint64_t backupArrayLba =
        read_u64(sector(disk, backupHeaderLba) + 72);
    const uint64_t arraySectors = (128u * 128u + disk.sectorSize - 1u) /
        disk.sectorSize;
    const uint64_t primaryEnd = primaryArrayLba + arraySectors;
    const uint64_t backupStart = backupArrayLba;
    for (uint64_t lba = 0; lba < disk.sectorCount; ++lba) {
        const bool metadata = lba == 0 || lba == 1 ||
            (lba >= primaryArrayLba && lba < primaryEnd) ||
            (lba >= backupStart && lba < backupHeaderLba) ||
            lba == backupHeaderLba;
        if (!metadata)
            std::memset(sector(disk, lba),
                static_cast<int>((lba * 19u + 0x29u) & 0xFFu),
                disk.sectorSize);
    }
    static const uint8_t linuxHomeGuid[16] = {
        0xE1, 0xC7, 0x3A, 0x93, 0xB4, 0x2E, 0x13, 0x4F,
        0xB8, 0x44, 0x0E, 0x14, 0xE2, 0xAE, 0xF9, 0x15};
    static const uint8_t efiSystemGuid[16] = {
        0x28, 0x73, 0x2A, 0xC1, 0x1F, 0xF8, 0xD2, 0x11,
        0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B};
    const uint8_t* typeGuid = efiSystem ? efiSystemGuid : linuxHomeGuid;
    for (uint64_t arrayLba : {primaryArrayLba, backupArrayLba}) {
        for (uint8_t part = 0; part < 3; ++part) {
            uint8_t* entry = sector(disk, arrayLba) + part * 128u;
            std::memcpy(entry, typeGuid, 16);
            write_u64(entry + 48, 0);
            std::memset(entry + 56, 0, 72);
            const char* name = part == 0 ? "DataOne" :
                (part == 1 ? "DataTwo" : "DataThree");
            for (uint8_t i = 0; name[i]; ++i)
                write_u16(entry + 56 + i * 2,
                          static_cast<uint16_t>(name[i]));
        }
    }
    refresh_gpt_fixture_crcs(disk);
}

uint8_t register_wipe_usb_fake(FakeDisk& disk)
{
    return register_fake(disk, true, true, true, false, 0, 1024u,
        block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT, block::BDEV_USB_MASS,
        false, 0, 0, 0, 0, false, 0, 0, 0, true, 0x1234, 0x5678,
        1, 0, 0, false, 0, usb_storage::SYNC_CACHE_SUCCEEDED);
}

bool wipe_partition_is_zero(const FakeDisk& disk,
                            const storage::PartitionEntry& partition)
{
    for (uint64_t offset = 0; offset < partition.sectorCount; ++offset) {
        const uint8_t* bytes = disk.bytes.data() + static_cast<size_t>(
            (partition.startLba + offset) * disk.sectorSize);
        if (!std::all_of(bytes, bytes + disk.sectorSize,
                         [](uint8_t value) { return value == 0; })) return false;
    }
    return true;
}

bool bytes_outside_partition_unchanged(
    const FakeDisk& disk, const std::vector<uint8_t>& before,
    const storage::PartitionEntry& partition)
{
    for (uint64_t lba = 0; lba < disk.sectorCount; ++lba) {
        if (lba >= partition.startLba && lba <= partition.endLba) continue;
        const size_t offset = static_cast<size_t>(lba * disk.sectorSize);
        if (std::memcmp(disk.bytes.data() + offset,
                        before.data() + offset, disk.sectorSize) != 0)
            return false;
    }
    return true;
}

bool parse_first_partition(uint8_t index, storage::PartitionTableModel& table,
                           storage::PartitionEntry& partition)
{
    if (!storage::parse_partition_table(index, table) ||
        table.partitionCount == 0) return false;
    partition = table.partitions[0];
    return true;
}

void run_dm37_failure_tests()
{
    const int checksBefore = g_checks;
    const int failuresBefore = g_failures;
    block::init();
    vfs::test_clear_mounts();
    fs_fat::init();

    FakeDisk disk(512, 100000);
    set_mbr_signature(disk);
    set_mbr_partition(disk, 0, 0, 0x0C, 2048, 80000);
    const uint8_t index = register_fake(disk, true, true, true);
    storage::PartitionTableModel table = {};
    storage::PartitionEntry partition = {};
    const bool parsed = index != 0xFF &&
        parse_first_partition(index, table, partition);
    storage::Fat32FormatRequest formatRequest = parsed
        ? make_format_request(index, partition, "DM37GATEG", 0x37F10A11u)
        : storage::Fat32FormatRequest{};
    storage::Fat32FormatResult formatResult = {};
    const storage::Fat32FormatStatus formatStatus = parsed
        ? storage::format_fat32_partition(formatRequest, formatResult)
        : storage::FAT32_FORMAT_INVALID_REQUEST;
    block::BlockDevice parent = {};
    const bool parentCopied = index != 0xFF &&
        block::copy_device(index, parent);
    const char* const mountPath = "/mnt/dm37-gateg";
    const vfs::PartitionMountResult mounted = parsed && parentCopied
        ? vfs::mount_partition_detailed(mountPath, index,
            partition.partitionNumber, parent.registrationId, &partition)
        : vfs::PartitionMountResult{};
    const uint8_t mountIndex = vfs::mount_index_for_path(mountPath);
    const vfs::MountPoint* mount = vfs::get_mount_by_index(mountIndex);
    const fs_fat::FATVolume* volume = mount
        ? fs_fat::get_volume(mount->fsVolumeIndex) : nullptr;
    const uint32_t clusterBytes = volume
        ? volume->sectorsPerCluster * volume->bytesPerSector : 0;
    const bool fixtureReady = parsed && parentCopied &&
        formatStatus == storage::FAT32_FORMAT_SUCCESS &&
        mounted.error == vfs::PARTITION_MOUNT_OK && volume &&
        clusterBytes >= 512;
    check(fixtureReady,
          "DM37 Gate G fixture formats and mounts a disposable writable FAT32 image through production VFS");

    if (!fixtureReady) {
        if (mountIndex != 0xFF) (void)vfs::unmount(mountPath);
        if (index != 0xFF && block::get_device(index))
            (void)unregister_fake(index, disk);
        else if (index != 0xFF)
            g_fakeDisks[disk.driverId] = nullptr;
        vfs::test_clear_mounts();
        fs_fat::init();
        std::printf("DM37 Gate G failures: %d checks, %d failures\n",
            g_checks - checksBefore, g_failures - failuresBefore);
        return;
    }

    const std::string bigPath = std::string(mountPath) + "/BIG.BIN";
    std::vector<uint8_t> initial(clusterBytes * 2u + 37u);
    for (size_t i = 0; i < initial.size(); ++i)
        initial[i] = static_cast<uint8_t>((i * 23u + 0x39u) & 0xFFu);
    const int32_t created = vfs::create_file(bigPath.c_str(), initial.data(),
        static_cast<uint32_t>(initial.size()));
    const uint64_t rootDirectoryLba = partition.startLba +
        volume->firstDataSector +
        static_cast<uint64_t>(volume->rootCluster - 2u) *
            volume->sectorsPerCluster;
    uint32_t bigFirstCluster = 0;
    uint32_t tinyFirstCluster = 0;
    auto find_root_file_cluster = [&](const char shortName[11]) -> uint32_t {
        const size_t rootOffset = static_cast<size_t>(rootDirectoryLba) *
            disk.sectorSize;
        if (rootOffset > disk.bytes.size() ||
            disk.sectorSize > disk.bytes.size() - rootOffset) return 0;
        const uint8_t* root = disk.bytes.data() + rootOffset;
        for (uint32_t entry = 0; entry < disk.sectorSize / 32u; ++entry) {
            const uint8_t* raw = root + entry * 32u;
            if (raw[0] == 0) break;
            if (raw[0] == 0xE5 || std::memcmp(raw, shortName, 11) != 0)
                continue;
            return (static_cast<uint32_t>(read_u16(raw + 20)) << 16) |
                read_u16(raw + 26);
        }
        return 0;
    };
    bigFirstCluster = find_root_file_cluster("BIG     BIN");
    const uint64_t bigDataLba = bigFirstCluster >= 2
        ? partition.startLba + volume->firstDataSector +
            static_cast<uint64_t>(bigFirstCluster - 2u) *
                volume->sectorsPerCluster
        : UINT64_MAX;
    check(created == static_cast<int32_t>(initial.size()) &&
          bigFirstCluster >= 2 && bigDataLba <= partition.endLba,
          "DM37 Gate G baseline file has a known FAT32 data extent and expected bytes");

    // A failed directory metadata read is a real I/O error, not a false
    // not-found result. The next healthy lookup still sees the original file.
    disk.failLba = rootDirectoryLba;
    vfs::FileInfo failedMetadata = {};
    const vfs::Status metadataReadFailure = vfs::stat(
        bigPath.c_str(), &failedMetadata);
    disk.failLba = UINT64_MAX;
    vfs::FileInfo healthyMetadata = {};
    const vfs::Status metadataReadRecovery = vfs::stat(
        bigPath.c_str(), &healthyMetadata);
    check(metadataReadFailure == vfs::VFS_ERR_IO &&
          metadataReadRecovery == vfs::VFS_OK &&
          healthyMetadata.size == initial.size(),
          "DM37 G1 directory metadata read failure propagates as I/O and recovers after the fault clears");

    // File-data failure before the first returned byte preserves the caller's
    // buffer; a subsequent healthy read returns the exact fixture bytes.
    vfs::HandleToken readHandle = vfs::open(bigPath.c_str(), vfs::OPEN_READ);
    std::vector<uint8_t> failedReadBuffer(initial.size(), 0xC7);
    disk.failLba = bigDataLba;
    const int32_t fileReadFailure = readHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID
        : vfs::read(readHandle, failedReadBuffer.data(),
                    static_cast<uint32_t>(failedReadBuffer.size()));
    disk.failLba = UINT64_MAX;
    const bool failedBufferUntouched = std::all_of(
        failedReadBuffer.begin(), failedReadBuffer.end(),
        [](uint8_t value) { return value == 0xC7; });
    const vfs::Status fileReadSeek = readHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID : vfs::seek(readHandle, 0,
            static_cast<vfs::SeekOrigin>(0));
    std::vector<uint8_t> recoveredReadBuffer(initial.size(), 0);
    const int32_t recoveredFileRead = readHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID
        : vfs::read(readHandle, recoveredReadBuffer.data(),
                    static_cast<uint32_t>(recoveredReadBuffer.size()));
    const vfs::Status readClose = readHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID : vfs::close(readHandle);
    check(fileReadFailure == vfs::VFS_ERR_IO && failedBufferUntouched &&
          fileReadSeek == vfs::VFS_OK &&
          recoveredFileRead == static_cast<int32_t>(initial.size()) &&
          recoveredReadBuffer == initial && readClose == vfs::VFS_OK,
          "DM37 G1 failed file read reports I/O without touching the caller buffer and the same handle recovers after clearing the fault");

    // The VFS read contract returns a valid short count when earlier sectors
    // were copied before a later FAT-chain read fails.
    const uint64_t firstFatLba = partition.startLba + volume->reservedSectors;
    readHandle = vfs::open(bigPath.c_str(), vfs::OPEN_READ);
    std::vector<uint8_t> partialReadBuffer(initial.size(), 0xD8);
    disk.readLog.clear();
    disk.failLba = firstFatLba;
    const int32_t partialFatRead = readHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID
        : vfs::read(readHandle, partialReadBuffer.data(),
                    static_cast<uint32_t>(partialReadBuffer.size()));
    disk.failLba = UINT64_MAX;
    const bool fatFailureWasAttempted = std::any_of(
        disk.readLog.begin(), disk.readLog.end(),
        [&](const FakeWriteRecord& read) { return read.lba == firstFatLba; });
    const bool partialReadBufferValid = partialFatRead ==
            static_cast<int32_t>(clusterBytes) &&
        std::equal(initial.begin(), initial.begin() + clusterBytes,
                   partialReadBuffer.begin()) &&
        std::all_of(partialReadBuffer.begin() + clusterBytes,
                    partialReadBuffer.end(),
                    [](uint8_t value) { return value == 0xD8; });
    const vfs::Status partialReadClose = readHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID : vfs::close(readHandle);
    check(fatFailureWasAttempted && partialReadBufferValid &&
          partialReadClose == vfs::VFS_OK,
          "DM37 G1 FAT-chain read failure returns only the valid copied prefix and leaves the unread suffix untouched");

    // A one-shot final identity read fault is returned, then the production
    // dismount path retries identity only to decide whether rollback is safe.
    vfs::MountIdentity identity = {};
    const bool identityCaptured = vfs::capture_mount_identity(
        mountIndex, identity);
    const uint32_t flushesBeforeAdmissionFailure = disk.flushes;
    disk.failReadOnceAtLba = 0;
    const vfs::Status finalAdmissionReadFailure = identityCaptured
        ? vfs::dismount(identity) : vfs::VFS_ERR_INVALID;
    vfs::MountPoint afterAdmissionFailure = {};
    const bool admissionSnapshotCopied = vfs::copy_mount_snapshot(
        mountIndex, afterAdmissionFailure);
    check(identityCaptured &&
          finalAdmissionReadFailure == vfs::VFS_ERR_IO &&
          disk.failReadOnceAtLba == UINT64_MAX &&
          admissionSnapshotCopied && afterAdmissionFailure.active &&
          afterAdmissionFailure.lifecycleState == vfs::MOUNT_LIFECYCLE_MOUNTED &&
          afterAdmissionFailure.mountGeneration == identity.mountGeneration &&
          afterAdmissionFailure.activeOperations == 0 &&
          afterAdmissionFailure.openFileReferences == 0 &&
          afterAdmissionFailure.openDirectoryReferences == 0 &&
          disk.flushes == flushesBeforeAdmissionFailure &&
          !storage::storage_operation_active() &&
          apps::disk_manager_dismount_ui::identity_failure_reason(
              finalAdmissionReadFailure) ==
                  apps::disk_manager_dismount_ui::DISMOUNT_ADMISSION_IO_FAILURE &&
          std::strstr(apps::disk_manager_dismount_ui::admission_reason_text(
              apps::disk_manager_dismount_ui::identity_failure_reason(
                  finalAdmissionReadFailure)), "I/O failed") != nullptr,
          "DM37 G1 final-admission identity read failure preserves the exact valid mount, skips Flush, and releases quiescence and the operation lease");

    // Write failure before any sector is accepted returns an error. Closing
    // settles the handle but cannot change that operation result.
    vfs::HandleToken writeHandle = vfs::open(bigPath.c_str(), vfs::OPEN_WRITE);
    const vfs::Status beforeWriteSeek = writeHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID : vfs::seek(writeHandle, 0,
            static_cast<vfs::SeekOrigin>(0));
    const uint32_t writesBeforeImmediateFailure = disk.writes;
    const uint32_t attemptsBeforeImmediateFailure = disk.writeAttempts;
    std::vector<uint8_t> replacementBytes(1024, 0xB4);
    disk.failWriteAtCall1 = attemptsBeforeImmediateFailure + 1u;
    const int32_t immediateWriteFailure = writeHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID : vfs::write(writeHandle,
            replacementBytes.data(), 512);
    disk.failWriteAtCall1 = 0;
    const vfs::Status immediateWriteClose = writeHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID : vfs::close(writeHandle);
    check(beforeWriteSeek == vfs::VFS_OK &&
          immediateWriteFailure == vfs::VFS_ERR_IO &&
          disk.writes == writesBeforeImmediateFailure &&
          immediateWriteClose == vfs::VFS_OK,
          "DM37 G2 write failure before the first sector returns I/O, writes no sector, and settles the handle for recovery");

    // Fail the second sector callback to retain an exact record of the first
    // sector that reached the disposable backing image.
    std::vector<uint8_t> expectedAfterPartial = initial;
    std::copy(replacementBytes.begin(), replacementBytes.begin() + 512,
              expectedAfterPartial.begin());
    const size_t partialWriteLogStart = disk.writeLog.size();
    const uint32_t writesBeforePartialFailure = disk.writes;
    const uint32_t attemptsBeforePartialFailure = disk.writeAttempts;
    const size_t bigSectorOffset = static_cast<size_t>(bigDataLba) *
        disk.sectorSize;
    std::vector<uint8_t> bigSectorBefore(
        disk.bytes.begin() + bigSectorOffset,
        disk.bytes.begin() + bigSectorOffset + disk.sectorSize);
    writeHandle = vfs::open(bigPath.c_str(), vfs::OPEN_WRITE);
    const vfs::Status partialWriteSeek = writeHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID : vfs::seek(writeHandle, 0,
            static_cast<vfs::SeekOrigin>(0));
    disk.failWriteAtCall1 = attemptsBeforePartialFailure + 2u;
    const int32_t partialWriteResult = writeHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID : vfs::write(writeHandle,
            replacementBytes.data(), 1024);
    disk.failWriteAtCall1 = 0;
    const vfs::Status partialWriteClose = writeHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID : vfs::close(writeHandle);
    const bool firstSectorChanged = std::memcmp(
        disk.bytes.data() + bigSectorOffset, bigSectorBefore.data(),
        disk.sectorSize) != 0;
    const bool partialWriteTraceExact =
        disk.writeLog.size() == partialWriteLogStart + 2u &&
        disk.writeLog[partialWriteLogStart].lba == bigDataLba &&
        disk.writeLog[partialWriteLogStart].count == 1 &&
        disk.writeLog[partialWriteLogStart + 1].lba == bigDataLba + 1u &&
        disk.writeLog[partialWriteLogStart + 1].count == 1;
    check(partialWriteSeek == vfs::VFS_OK && partialWriteResult == 512 &&
          disk.writes == writesBeforePartialFailure + 1u &&
          firstSectorChanged && partialWriteTraceExact &&
          partialWriteClose == vfs::VFS_OK,
          "DM37 G2 partial VFS write reports the exact short count and records the one data sector accepted before the controlled second-sector failure");

    // Failure while publishing the increased FAT file size reports an error;
    // the earlier file-data sector remains visible and is not rolled back.
    const std::string tinyPath = std::string(mountPath) + "/TINY.BIN";
    const uint8_t tinyOriginal = 0x61;
    const int32_t tinyCreated = vfs::create_file(
        tinyPath.c_str(), &tinyOriginal, 1);
    tinyFirstCluster = find_root_file_cluster("TINY    BIN");
    const uint64_t tinyDataLba = tinyFirstCluster >= 2
        ? partition.startLba + volume->firstDataSector +
            static_cast<uint64_t>(tinyFirstCluster - 2u) *
                volume->sectorsPerCluster
        : UINT64_MAX;
    const size_t tinyOffset = tinyDataLba <= partition.endLba
        ? static_cast<size_t>(tinyDataLba) * disk.sectorSize : 0;
    std::vector<uint8_t> rootSectorBefore(
        disk.bytes.begin() + static_cast<size_t>(rootDirectoryLba) * disk.sectorSize,
        disk.bytes.begin() + (static_cast<size_t>(rootDirectoryLba) + 1u) *
            disk.sectorSize);
    std::vector<uint8_t> tinySectorBefore;
    if (tinyDataLba <= partition.endLba)
        tinySectorBefore.assign(disk.bytes.begin() + tinyOffset,
                                disk.bytes.begin() + tinyOffset + disk.sectorSize);
    writeHandle = vfs::open(tinyPath.c_str(), vfs::OPEN_WRITE);
    const vfs::Status tinySeekEnd = writeHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID : vfs::seek(writeHandle, 0,
            static_cast<vfs::SeekOrigin>(2));
    const uint32_t attemptsBeforeMetadataFailure = disk.writeAttempts;
    std::vector<uint8_t> extension(511, 0xE2);
    disk.failWriteAtCall1 = attemptsBeforeMetadataFailure + 2u;
    const int32_t metadataUpdateFailure = writeHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID : vfs::write(writeHandle,
            extension.data(), static_cast<uint32_t>(extension.size()));
    disk.failWriteAtCall1 = 0;
    const vfs::Status tinyClose = writeHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID : vfs::close(writeHandle);
    vfs::FileInfo tinyInfo = {};
    const vfs::Status tinyStat = vfs::stat(tinyPath.c_str(), &tinyInfo);
    const bool tinyMetadataSectorUnchanged = std::equal(
        rootSectorBefore.begin(), rootSectorBefore.end(),
        disk.bytes.begin() + static_cast<size_t>(rootDirectoryLba) *
            disk.sectorSize);
    const bool tinyDataSectorChanged = tinyDataLba <= partition.endLba &&
        !std::equal(tinySectorBefore.begin(), tinySectorBefore.end(),
            disk.bytes.begin() + tinyOffset);
    check(tinyCreated == 1 && tinyFirstCluster >= 2 &&
          tinySeekEnd == vfs::VFS_OK &&
          metadataUpdateFailure == vfs::VFS_ERR_IO && tinyClose == vfs::VFS_OK &&
          tinyStat == vfs::VFS_OK && tinyInfo.size == 1 &&
          tinyMetadataSectorUnchanged && tinyDataSectorChanged,
          "DM37 G2 file-size metadata write failure stays failed, leaves the old size authoritative, and preserves evidence of the earlier data-sector write");

    // The failed final Flush is the required Dismount boundary. Only the
    // transient error is reversed: prior on-media writes are not rolled back.
    identity = {};
    const bool finalIdentityCaptured = vfs::capture_mount_identity(
        mountIndex, identity);
    storage::TargetIdentity target = {};
    vfs::MountPoint beforeDismount = {};
    apps::disk_manager_dismount_ui::CapturedTarget guiTarget = {};
    const bool guiTargetCaptured = finalIdentityCaptured &&
        storage::capture_target_identity(index, target) &&
        vfs::copy_mount_snapshot(mountIndex, beforeDismount) &&
        apps::disk_manager_dismount_ui::capture_target(
            target, partition, identity, beforeDismount, guiTarget);
    const uint32_t flushesBeforeFinalFailure = disk.flushes;
    disk.failFlushAtCall = flushesBeforeFinalFailure + 1u;
    const vfs::Status finalFlushFailure = finalIdentityCaptured
        ? vfs::dismount(identity) : vfs::VFS_ERR_INVALID;
    disk.failFlushAtCall = 0;
    vfs::MountPoint afterFinalFailure = {};
    const bool finalFailureSnapshot = vfs::copy_mount_snapshot(
        mountIndex, afterFinalFailure);
    block::BlockDevice currentParent = {};
    storage::TargetIdentity currentTarget = {};
    const bool sameParent = block::copy_device(index, currentParent) &&
        storage::capture_target_identity(index, currentTarget) &&
        currentParent.registrationId == identity.registrationId &&
        currentTarget.registryGeneration == identity.registryGeneration;
    const vfs::Status failureBackingStatus =
        vfs::mount_backing_status(mountIndex);
    const char* failedFlushMessage =
        apps::disk_manager_dismount_ui::synchronization_failure_text();
    const char* missingFailureState =
        apps::disk_manager_dismount_ui::missing_mount_result_state(
            vfs::VFS_ERR_IO);
    check(guiTargetCaptured && finalFlushFailure == vfs::VFS_ERR_IO &&
          disk.flushes == flushesBeforeFinalFailure + 1u &&
          finalFailureSnapshot && afterFinalFailure.active &&
          afterFinalFailure.lifecycleState == vfs::MOUNT_LIFECYCLE_MOUNTED &&
          afterFinalFailure.mountGeneration == identity.mountGeneration &&
          afterFinalFailure.parentRegistrationId == identity.registrationId &&
          afterFinalFailure.activeOperations == 0 &&
          afterFinalFailure.openFileReferences == 0 &&
          afterFinalFailure.openDirectoryReferences == 0 && sameParent &&
          failureBackingStatus == vfs::VFS_OK &&
          !storage::storage_operation_active() &&
          std::strstr(failedFlushMessage, "Flush failed") != nullptr &&
          std::strcmp(missingFailureState, "Unmounted") != 0,
          "DM37 G3 required final Flush failure is visible, returns I/O, restores only the same valid Mounted identity, and releases lease/quiescence without claiming Unmounted");

    // The ordinary visible retry after clearing the single fault performs a
    // fresh final Flush; explicit remount then discovers the resulting bytes.
    const uint32_t flushesBeforeRetry = disk.flushes;
    const vfs::Status dismountRetry = finalIdentityCaptured
        ? vfs::dismount(identity) : vfs::VFS_ERR_INVALID;
    const bool unmountedAfterRetry = vfs::mount_count() == 0 &&
        vfs::get_mount_by_index(mountIndex) == nullptr;
    const vfs::PartitionMountResult remounted = vfs::mount_partition_detailed(
        mountPath, index, partition.partitionNumber,
        parent.registrationId, &partition);
    const vfs::HandleToken remountReadHandle = vfs::open(
        bigPath.c_str(), vfs::OPEN_READ);
    std::vector<uint8_t> remountBytes(expectedAfterPartial.size(), 0);
    const int32_t remountRead = remountReadHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID
        : vfs::read(remountReadHandle, remountBytes.data(),
            static_cast<uint32_t>(remountBytes.size()));
    const vfs::Status remountReadClose = remountReadHandle == vfs::INVALID_HANDLE
        ? vfs::VFS_ERR_INVALID : vfs::close(remountReadHandle);
    vfs::FileInfo tinyAfterRemount = {};
    const vfs::Status tinyAfterRemountStatus = vfs::stat(
        tinyPath.c_str(), &tinyAfterRemount);
    check(dismountRetry == vfs::VFS_OK && unmountedAfterRetry &&
          disk.flushes == flushesBeforeRetry + 1u &&
          !storage::storage_operation_active() &&
          remounted.error == vfs::PARTITION_MOUNT_OK &&
          remountRead == static_cast<int32_t>(expectedAfterPartial.size()) &&
          remountBytes == expectedAfterPartial &&
          remountReadClose == vfs::VFS_OK &&
          tinyAfterRemountStatus == vfs::VFS_OK && tinyAfterRemount.size == 1,
          "DM37 G4 normal retry succeeds after clearing the transient Flush fault, explicitly remounts, and reads back the accepted partial-sector result");

    const uint8_t remountIndex = vfs::mount_index_for_path(mountPath);
    vfs::MountIdentity remountIdentity = {};
    const bool remountIdentityCaptured = vfs::capture_mount_identity(
        remountIndex, remountIdentity);
    const vfs::Status cleanupDismount = remountIdentityCaptured
        ? vfs::dismount(remountIdentity) : vfs::VFS_ERR_INVALID;
    if (cleanupDismount != vfs::VFS_OK)
        (void)vfs::unmount(mountPath);
    if (index != 0xFF && block::get_device(index))
        (void)unregister_fake(index, disk);
    else if (index != 0xFF)
        g_fakeDisks[disk.driverId] = nullptr;
    vfs::test_clear_mounts();
    fs_fat::init();
    std::printf("DM37 Gate G failures: %d checks, %d failures\n",
        g_checks - checksBefore, g_failures - failuresBefore);
}

bool setup_4kn_mbr_fixture(FakeDisk& disk, uint8_t& index,
                           storage::PartitionTableModel& table,
                           storage::PartitionEntry& partition)
{
    static const uint32_t partitionStartLba = 256u;
    static const uint32_t partitionSectorCount = 70000u;
    if (disk.sectorSize != 4096 ||
        disk.sectorCount <= partitionStartLba + partitionSectorCount)
        return false;
    set_mbr_signature(disk);
    set_mbr_partition(disk, 0, 0, 0x0C, partitionStartLba,
                      partitionSectorCount);
    index = register_fake(disk, true, true, true, false, 0,
                          1024u * 1024u);
    return index != 0xFF && parse_first_partition(index, table, partition);
}

uint32_t usb_le32(const uint8_t* bytes)
{
    return static_cast<uint32_t>(bytes[0]) |
        (static_cast<uint32_t>(bytes[1]) << 8) |
        (static_cast<uint32_t>(bytes[2]) << 16) |
        (static_cast<uint32_t>(bytes[3]) << 24);
}

uint32_t usb_be32(const uint8_t* bytes)
{
    return (static_cast<uint32_t>(bytes[0]) << 24) |
        (static_cast<uint32_t>(bytes[1]) << 16) |
        (static_cast<uint32_t>(bytes[2]) << 8) |
        static_cast<uint32_t>(bytes[3]);
}

uint64_t usb_be64(const uint8_t* bytes)
{
    return (static_cast<uint64_t>(usb_be32(bytes)) << 32) |
        usb_be32(bytes + 4);
}

void usb_put_le32(uint8_t* bytes, uint32_t value)
{
    bytes[0] = static_cast<uint8_t>(value);
    bytes[1] = static_cast<uint8_t>(value >> 8);
    bytes[2] = static_cast<uint8_t>(value >> 16);
    bytes[3] = static_cast<uint8_t>(value >> 24);
}

void usb_put_be32(uint8_t* bytes, uint32_t value)
{
    bytes[0] = static_cast<uint8_t>(value >> 24);
    bytes[1] = static_cast<uint8_t>(value >> 16);
    bytes[2] = static_cast<uint8_t>(value >> 8);
    bytes[3] = static_cast<uint8_t>(value);
}

void usb_put_be64(uint8_t* bytes, uint64_t value)
{
    usb_put_be32(bytes, static_cast<uint32_t>(value >> 32));
    usb_put_be32(bytes + 4, static_cast<uint32_t>(value));
}

uint64_t fake_usb_capacity()
{
    if (g_usbBot.capacitySectors != 0) return g_usbBot.capacitySectors;
    return g_usbBot.media ? g_usbBot.media->sectorCount : 0;
}

uint32_t fake_usb_block_size()
{
    if (g_usbBot.blockSize != 0) return g_usbBot.blockSize;
    return g_usbBot.media ? g_usbBot.media->sectorSize : 512;
}

void fake_usb_set_sense(uint8_t key, uint8_t asc, uint8_t ascq)
{
    std::memset(&g_usbBot.pendingSense, 0, sizeof(g_usbBot.pendingSense));
    g_usbBot.pendingSense.responseCode = 0x70;
    g_usbBot.pendingSense.senseKey = key;
    g_usbBot.pendingSense.asc = asc;
    g_usbBot.pendingSense.ascq = ascq;
}

void fake_usb_prepare_command()
{
    FakeBot& bot = g_usbBot;
    bot.commandFailed = false;
    bot.dataStageStalled = false;
    bot.dataIsMedia = false;
    bot.dataOut = false;
    bot.fixedDataLength = 0;
    bot.fixedDataOffset = 0;
    bot.dataTransferred = 0;
    bot.lastOpcode = bot.command[0];
    const uint8_t opcode = bot.command[0];
    if (bot.failOpcode != 0 && bot.failOpcode == opcode) {
        bot.failOpcode = 0;
        bot.commandFailed = true;
        fake_usb_set_sense(bot.failSenseKey, bot.failSenseAsc,
                           bot.failSenseAscq);
        return;
    }
    if (opcode == usb_storage::SCSI_TEST_UNIT_READY) {
        if (bot.noMedia) {
            bot.commandFailed = true;
            fake_usb_set_sense(0x02, 0x3A, 0x00);
        } else if (bot.notReady) {
            bot.commandFailed = true;
            fake_usb_set_sense(0x02, 0x04, 0x01);
        }
        return;
    }
    if (opcode == usb_storage::SCSI_SYNCHRONIZE_CACHE_10) {
        if (!bot.syncCacheSupported) {
            bot.commandFailed = true;
            fake_usb_set_sense(0x05, 0x20, 0x00);
        } else if (bot.syncCacheFailure) {
            bot.commandFailed = true;
            fake_usb_set_sense(0x04, 0x44, 0x00);
        }
        return;
    }
    if (opcode == usb_storage::SCSI_INQUIRY) {
        if ((bot.command[1] & 0x01u) != 0 && bot.command[2] == 0x00) {
            if (bot.noSerial) {
                bot.fixedData[0] = 0;
                bot.fixedData[1] = 0;
                bot.fixedData[3] = 0;
                bot.fixedDataLength = 4;
                return;
            }
            bot.fixedData[0] = 0;
            bot.fixedData[1] = 0;
            bot.fixedData[3] = 1;
            bot.fixedData[4] = 0x80;
            bot.fixedDataLength = 5;
            return;
        }
        if ((bot.command[1] & 0x01u) != 0 && bot.command[2] == 0x80) {
            bot.fixedData[0] = 0;
            bot.fixedData[1] = 0x80;
            bot.fixedData[3] = 12;
            std::memcpy(bot.fixedData + 4, "USB-SERIAL01", 12);
            bot.fixedDataLength = 16;
            return;
        }
        bot.fixedDataLength = 36;
        bot.fixedData[0] = 0;
        bot.fixedData[1] = 0x80;
        bot.fixedData[2] = 5;
        bot.fixedData[3] = 2;
        bot.fixedData[4] = 31;
        bot.fixedData[7] = 0; // No VPD pages advertised by this fixture.
        std::memcpy(bot.fixedData + 8, "GUIDEX  ", 8);
        std::memcpy(bot.fixedData + 16, "DM11 FAKE USB    ", 16);
        std::memcpy(bot.fixedData + 32, "1.00", 4);
        return;
    }
    if (opcode == usb_storage::SCSI_REQUEST_SENSE) {
        if (bot.failRequestSense) {
            bot.failRequestSense = false;
            bot.commandFailed = true;
            fake_usb_set_sense(0x04, 0x44, 0x00);
            return;
        }
        std::memcpy(bot.fixedData, &bot.pendingSense,
                    sizeof(bot.pendingSense));
        bot.fixedDataLength = sizeof(bot.pendingSense);
        return;
    }
    if (opcode == usb_storage::SCSI_READ_CAPACITY_10) {
        const uint64_t sectors = fake_usb_capacity();
        if (sectors == 0) {
            bot.commandFailed = true;
            fake_usb_set_sense(0x02, 0x3A, 0x00);
            return;
        }
        const uint64_t last = sectors - 1;
        usb_put_be32(bot.fixedData,
            last > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(last));
        usb_put_be32(bot.fixedData + 4, fake_usb_block_size());
        bot.fixedDataLength = 8;
        return;
    }
    if (opcode == usb_storage::SCSI_SERVICE_ACTION_IN_16 &&
        (bot.command[1] & 0x1Fu) ==
            usb_storage::SCSI_SERVICE_ACTION_READ_CAPACITY_16) {
        const uint64_t sectors = fake_usb_capacity();
        if (sectors == 0) {
            bot.commandFailed = true;
            fake_usb_set_sense(0x02, 0x3A, 0x00);
            return;
        }
        usb_put_be64(bot.fixedData, sectors - 1);
        usb_put_be32(bot.fixedData + 8, fake_usb_block_size());
        bot.fixedDataLength = 32;
        return;
    }
    if (opcode == usb_storage::SCSI_MODE_SENSE_6) {
        bot.fixedData[0] = 3;
        bot.fixedData[2] = bot.writeProtected ? 0x80 : 0;
        bot.fixedDataLength = 4;
        return;
    }
    if (opcode == usb_storage::SCSI_READ_10 ||
        opcode == usb_storage::SCSI_READ_16 ||
        opcode == usb_storage::SCSI_WRITE_10 ||
        opcode == usb_storage::SCSI_WRITE_16) {
        const bool wide = opcode == usb_storage::SCSI_READ_16 ||
                          opcode == usb_storage::SCSI_WRITE_16;
        const uint64_t lba = wide ? usb_be64(bot.command + 2)
                                  : usb_be32(bot.command + 2);
        const uint32_t count = wide ? usb_be32(bot.command + 10)
            : static_cast<uint32_t>((bot.command[7] << 8) | bot.command[8]);
        if (opcode == usb_storage::SCSI_READ_10) ++bot.read10Commands;
        if (opcode == usb_storage::SCSI_READ_16) ++bot.read16Commands;
        if (opcode == usb_storage::SCSI_WRITE_10) ++bot.write10Commands;
        if (opcode == usb_storage::SCSI_WRITE_16) ++bot.write16Commands;
        if (opcode == usb_storage::SCSI_WRITE_10 ||
            opcode == usb_storage::SCSI_WRITE_16) {
            std::memcpy(bot.lastWriteCommand, bot.command,
                        bot.commandLength);
            bot.lastWriteCommandLength = bot.commandLength;
        }
        if (count == 0 || lba >= fake_usb_capacity() ||
            count > fake_usb_capacity() - lba) {
            bot.commandFailed = true;
            fake_usb_set_sense(0x05, 0x21, 0x00);
            return;
        }
        bot.mediaOffset = lba * fake_usb_block_size();
        bot.dataOut = opcode == usb_storage::SCSI_WRITE_10 ||
                      opcode == usb_storage::SCSI_WRITE_16;
        if (bot.dataOut && bot.writeProtected) {
            bot.commandFailed = true;
            fake_usb_set_sense(0x07, 0x27, 0x00);
            return;
        }
        if (bot.dataOut) return;
        bot.dataIsMedia = true;
        return;
    }
    bot.commandFailed = true;
    fake_usb_set_sense(0x05, 0x20, 0x00);
}

usb::TransferStatus fake_usb_bulk_transfer(uint8_t deviceAddress,
    uint8_t endpointAddress, void* data, uint16_t requested,
    uint16_t* transferred)
{
    FakeBot& bot = g_usbBot;
    if (transferred) *transferred = 0;
    if (!bot.present || deviceAddress != g_usbDevice.address)
        return usb::XFER_CANCELLED;
    if (endpointAddress == 0x02) {
        if (bot.failNextCbw && !bot.commandActive) {
            bot.failNextCbw = false;
            return usb::XFER_TIMEOUT;
        }
        if (!bot.commandActive) {
            if (requested != sizeof(usb_storage::CommandBlockWrapper))
                return usb::XFER_ERROR;
            const uint8_t* cbw = static_cast<const uint8_t*>(data);
            if (usb_le32(cbw) != usb_storage::CBW_SIGNATURE)
                return usb::XFER_ERROR;
            bot.commandActive = true;
            bot.tag = usb_le32(cbw + 4);
            bot.transferLength = usb_le32(cbw + 8);
            bot.lastCbwTransferLength = bot.transferLength;
            bot.direction = cbw[12];
            bot.lastCbwFlags = cbw[12];
            bot.commandLength = cbw[14] & 0x1Fu;
            bot.lastCbwCommandLength = bot.commandLength;
            if (bot.commandLength == 0 || bot.commandLength > 16)
                return usb::XFER_ERROR;
            std::memset(bot.command, 0, sizeof(bot.command));
            std::memcpy(bot.command, cbw + 15, bot.commandLength);
            fake_usb_prepare_command();
            if (transferred) *transferred = requested;
            return usb::XFER_SUCCESS;
        }
        if (!bot.dataOut || bot.commandFailed ||
            requested > bot.transferLength - bot.dataTransferred)
            return bot.commandFailed && !bot.dataStageStalled
                ? (bot.dataStageStalled = true, usb::XFER_STALL)
                : usb::XFER_ERROR;
        if (bot.disconnectDuringDataOut) {
            bot.disconnectDuringDataOut = false;
            bot.present = false;
            g_usbDevice.present = false;
            return usb::XFER_CANCELLED;
        }
        if (bot.failNextDataOut) {
            bot.failNextDataOut = false;
            return usb::XFER_TIMEOUT;
        }
        const size_t offset = static_cast<size_t>(bot.mediaOffset +
                                                  bot.dataTransferred);
        if (bot.syntheticLargeMedia && !bot.media) {
            bot.dataTransferred += requested;
        } else {
            if (!bot.media || offset > bot.media->bytes.size() ||
                requested > bot.media->bytes.size() - offset)
                return usb::XFER_ERROR;
            std::memcpy(bot.media->bytes.data() + offset, data, requested);
            bot.dataTransferred += requested;
        }
        if (transferred) *transferred = requested;
        return usb::XFER_SUCCESS;
    }
    if (endpointAddress != 0x81 || !bot.commandActive)
        return usb::XFER_ERROR;
    if (bot.commandFailed && bot.transferLength != 0 &&
        !bot.dataStageStalled) {
        bot.dataStageStalled = true;
        return usb::XFER_STALL;
    }
    if (!bot.commandFailed &&
        ((bot.dataIsMedia && bot.dataTransferred < bot.transferLength) ||
         bot.fixedDataOffset < bot.fixedDataLength)) {
        if (bot.disconnectDuringData) {
            bot.disconnectDuringData = false;
            bot.present = false;
            g_usbDevice.present = false;
            return usb::XFER_CANCELLED;
        }
        if (bot.failNextDataIn) {
            bot.failNextDataIn = false;
            return usb::XFER_TIMEOUT;
        }
        uint32_t remaining = bot.dataIsMedia
            ? bot.transferLength - bot.dataTransferred
            : bot.fixedDataLength - bot.fixedDataOffset;
        uint16_t amount = static_cast<uint16_t>(remaining < requested
            ? remaining : requested);
        if (bot.dataIsMedia) {
            const size_t offset = static_cast<size_t>(bot.mediaOffset +
                                                      bot.dataTransferred);
            if (bot.syntheticLargeMedia &&
                (!bot.media || offset > bot.media->bytes.size() ||
                 amount > bot.media->bytes.size() - offset)) {
                std::memset(data, 0, amount);
            } else {
                if (!bot.media || offset > bot.media->bytes.size() ||
                    amount > bot.media->bytes.size() - offset)
                    return usb::XFER_ERROR;
                std::memcpy(data, bot.media->bytes.data() + offset, amount);
            }
            bot.dataTransferred += amount;
        } else {
            std::memcpy(data, bot.fixedData + bot.fixedDataOffset, amount);
            bot.fixedDataOffset += amount;
            bot.dataTransferred += amount;
        }
        if (transferred) *transferred = amount;
        return usb::XFER_SUCCESS;
    }
    if (bot.disconnectDuringSyncCache &&
        bot.command[0] == usb_storage::SCSI_SYNCHRONIZE_CACHE_10) {
        bot.disconnectDuringSyncCache = false;
        bot.present = false;
        g_usbDevice.present = false;
        return usb::XFER_CANCELLED;
    }
    if (bot.disconnectBeforeCsw) {
        bot.disconnectBeforeCsw = false;
        bot.present = false;
        g_usbDevice.present = false;
        return usb::XFER_CANCELLED;
    }
    if (bot.failNextCsw) {
        bot.failNextCsw = false;
        return usb::XFER_TIMEOUT;
    }
    uint8_t csw[sizeof(usb_storage::CommandStatusWrapper)] = {};
    usb_put_le32(csw, usb_storage::CSW_SIGNATURE);
    usb_put_le32(csw + 4, bot.tag);
    usb_put_le32(csw + 8, bot.transferLength - bot.dataTransferred);
    csw[12] = bot.commandFailed ? usb_storage::CSW_STATUS_FAILED
                                : usb_storage::CSW_STATUS_PASSED;
    if (bot.corruptNextCsw == 1) csw[0] ^= 0x40;
    else if (bot.corruptNextCsw == 2) csw[4] ^= 0x10;
    bot.corruptNextCsw = 0;
    std::memcpy(data, csw, sizeof(csw));
    if (transferred) *transferred = sizeof(csw);
    bot.commandActive = false;
    return usb::XFER_SUCCESS;
}

bool fake_sector_copy(const FakeDisk& disk, uint64_t lba, uint8_t* output)
{
    if (!output || lba >= disk.sectorCount) return false;
    if (!disk.sparse) {
        const size_t offset = static_cast<size_t>(lba * disk.sectorSize);
        if (offset > disk.bytes.size() ||
            disk.sectorSize > disk.bytes.size() - offset) return false;
        std::memcpy(output, disk.bytes.data() + offset, disk.sectorSize);
        return true;
    }
    std::memset(output, 0, disk.sectorSize);
    if (lba == 0) {
        std::memcpy(output, disk.sparseMbr.data(), disk.sectorSize);
    } else {
        auto found = disk.sparseSectors.find(lba);
        if (found != disk.sparseSectors.end())
            std::memcpy(output, found->second.data(), disk.sectorSize);
    }
    return true;
}

bool independent_verify_fat32(const FakeDisk& disk,
                              const storage::PartitionEntry& partition,
                              const char* expectedLabel,
                              uint32_t expectedVolumeId)
{
    if (!storage::fat32_format_sector_size_supported(disk.sectorSize))
        return false;
    std::vector<uint8_t> boot(disk.sectorSize), backup(disk.sectorSize);
    std::vector<uint8_t> fsinfo(disk.sectorSize), backupFsinfo(disk.sectorSize);
    std::vector<uint8_t> firstFat(disk.sectorSize), secondFat(disk.sectorSize);
    std::vector<uint8_t> root(disk.sectorSize);
    if (!fake_sector_copy(disk, partition.startLba, boot.data())) return false;
    if (read_u16(boot.data() + 11) != disk.sectorSize || boot[13] == 0 ||
        boot[13] > storage::FAT32_FORMAT_MAX_CLUSTER_BYTES / disk.sectorSize ||
        read_u16(boot.data() + 14) != 32 || boot[16] != 2 ||
        read_u16(boot.data() + 17) != 0 || read_u16(boot.data() + 19) != 0 ||
        read_u16(boot.data() + 22) != 0 || read_u32(boot.data() + 36) == 0 ||
        read_u32(boot.data() + 44) != 2 || read_u16(boot.data() + 48) != 1 ||
        read_u16(boot.data() + 50) != 6 ||
        read_u32(boot.data() + 67) != expectedVolumeId ||
        read_u32(boot.data() + 28) != partition.startLba ||
        std::memcmp(boot.data() + 82, "FAT32   ", 8) != 0 ||
        boot[510] != 0x55 || boot[511] != 0xAA ||
        read_u32(boot.data() + 32) != partition.sectorCount ||
        !std::all_of(boot.begin() + 512, boot.end(),
                     [](uint8_t v) { return v == 0; })) return false;
    char normalized[11];
    if (storage::normalize_fat32_volume_label(expectedLabel, normalized) !=
            storage::FAT32_FORMAT_READY ||
        std::memcmp(boot.data() + 71, normalized, 11) != 0) return false;
    const uint32_t fatSize = read_u32(boot.data() + 36);
    const uint32_t firstData = 32 + 2 * fatSize;
    const uint32_t clusters =
        (read_u32(boot.data() + 32) - firstData) / boot[13];
    if (clusters < storage::FAT32_FORMAT_MIN_CLUSTERS ||
        clusters > storage::FAT32_FORMAT_MAX_CLUSTERS) return false;
    if (!fake_sector_copy(disk, partition.startLba + 6, backup.data()) ||
        !fake_sector_copy(disk, partition.startLba + 1, fsinfo.data()) ||
        !fake_sector_copy(disk, partition.startLba + 7, backupFsinfo.data()) ||
        boot != backup) return false;
    if (read_u32(fsinfo.data()) != 0x41615252u ||
        read_u32(fsinfo.data() + 484) != 0x61417272u ||
        read_u32(fsinfo.data() + 488) != clusters - 1 ||
        read_u32(fsinfo.data() + 492) != 3 ||
        read_u32(fsinfo.data() + 508) != 0xAA550000u ||
        fsinfo != backupFsinfo ||
        !std::all_of(fsinfo.begin() + 512, fsinfo.end(),
                     [](uint8_t v) { return v == 0; })) return false;
    if (!fake_sector_copy(disk, partition.startLba + 32, firstFat.data()) ||
        !fake_sector_copy(disk, partition.startLba + 32 + fatSize,
                          secondFat.data()) ||
        read_u32(firstFat.data()) != 0x0FFFFFF8u ||
        read_u32(firstFat.data() + 4) != 0x0FFFFFFFu ||
        read_u32(firstFat.data() + 8) != 0x0FFFFFFFu ||
        !std::all_of(firstFat.begin() + 12, firstFat.end(),
                     [](uint8_t v) { return v == 0; }) ||
        firstFat != secondFat ||
        !fake_sector_copy(disk, partition.startLba + firstData, root.data()))
        return false;
    if (normalized[0] == ' ') {
        if (root[0] != 0) return false;
    } else if (std::memcmp(root.data(), normalized, 11) != 0 || root[11] != 0x08 ||
               root[32] != 0) {
        return false;
    }
    return true;
}

uint32_t independent_crc32(const uint8_t* bytes, size_t length)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < length; ++i) {
        crc ^= bytes[i];
        for (uint8_t bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
    }
    return crc ^ 0xFFFFFFFFu;
}

bool independent_verify_gpt_4kn(const FakeDisk& disk,
                                const storage::PartitionEntry& partition)
{
    if (disk.sectorSize != 4096 || partition.partitionNumber == 0 ||
        partition.partitionNumber > 128) return false;
    std::vector<uint8_t> mbr(4096), primary(4096), backup(4096);
    if (!fake_sector_copy(disk, 0, mbr.data()) ||
        !fake_sector_copy(disk, 1, primary.data()) ||
        !fake_sector_copy(disk, disk.sectorCount - 1, backup.data())) return false;
    if (mbr[510] != 0x55 || mbr[511] != 0xAA || mbr[450] != 0xEE ||
        read_u32(mbr.data() + 454) != 1 ||
        read_u32(mbr.data() + 458) != disk.sectorCount - 1 ||
        !std::all_of(mbr.begin() + 512, mbr.end(),
                     [](uint8_t byte) { return byte == 0; })) return false;
    const uint64_t lastLba = disk.sectorCount - 1;
    if (std::memcmp(primary.data(), "EFI PART", 8) != 0 ||
        std::memcmp(backup.data(), "EFI PART", 8) != 0 ||
        read_u64(primary.data() + 24) != 1 ||
        read_u64(primary.data() + 32) != lastLba ||
        read_u64(backup.data() + 24) != lastLba ||
        read_u64(backup.data() + 32) != 1 ||
        read_u64(primary.data() + 72) != 2 ||
        read_u64(backup.data() + 72) != lastLba - 4 ||
        read_u32(primary.data() + 80) != 128 ||
        read_u32(primary.data() + 84) != 128 ||
        read_u32(backup.data() + 80) != 128 ||
        read_u32(backup.data() + 84) != 128) return false;
    uint8_t header[4096];
    std::memcpy(header, primary.data(), sizeof(header));
    uint32_t expectedCrc = read_u32(header + 16);
    write_u32(header + 16, 0);
    if (independent_crc32(header, 92) != expectedCrc) return false;
    std::memcpy(header, backup.data(), sizeof(header));
    expectedCrc = read_u32(header + 16);
    write_u32(header + 16, 0);
    if (independent_crc32(header, 92) != expectedCrc) return false;

    std::vector<uint8_t> primaryEntries(128u * 128u), backupEntries(128u * 128u);
    for (uint32_t i = 0; i < 4; ++i) {
        if (!fake_sector_copy(disk, 2 + i,
                primaryEntries.data() + i * 4096u) ||
            !fake_sector_copy(disk, lastLba - 4 + i,
                backupEntries.data() + i * 4096u)) return false;
    }
    if (primaryEntries != backupEntries ||
        independent_crc32(primaryEntries.data(), primaryEntries.size()) !=
            read_u32(primary.data() + 88) ||
        independent_crc32(backupEntries.data(), backupEntries.size()) !=
            read_u32(backup.data() + 88)) return false;
    const uint8_t* entry = primaryEntries.data() +
        static_cast<size_t>(partition.partitionNumber - 1u) * 128u;
    static const uint8_t basicDataType[16] = {
        0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
        0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7
    };
    return std::memcmp(entry, basicDataType, sizeof(basicDataType)) == 0 &&
        read_u64(entry + 32) == partition.startLba &&
        read_u64(entry + 40) == partition.endLba &&
        partition.startLba % 256u == 0 &&
        partition.endLba < lastLba - 4;
}

bool independent_verify_gpt_create(const FakeDisk& disk,
                                   const std::vector<uint8_t>& before,
                                   const storage::CreatePartitionResult& result,
                                   const char* expectedName)
{
    static const uint8_t expectedBasicDataGuid[16] = {
        0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
        0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7
    };
    const uint8_t* primary = disk.bytes.data() + disk.sectorSize;
    const uint8_t* backup = disk.bytes.data() +
        static_cast<size_t>((disk.sectorCount - 1) * disk.sectorSize);
    const uint32_t headerSize = read_u32(primary + 12);
    const uint32_t entryCount = read_u32(primary + 80);
    const uint32_t entrySize = read_u32(primary + 84);
    const size_t arrayBytes = static_cast<size_t>(entryCount) * entrySize;
    const uint64_t primaryLba = read_u64(primary + 72);
    const uint64_t backupLba = read_u64(backup + 72);
    const size_t arraySectors = (arrayBytes + disk.sectorSize - 1) /
        disk.sectorSize;
    const uint8_t* primaryArray = disk.bytes.data() +
        static_cast<size_t>(primaryLba * disk.sectorSize);
    const uint8_t* backupArray = disk.bytes.data() +
        static_cast<size_t>(backupLba * disk.sectorSize);
    if (headerSize < 92 || headerSize > disk.sectorSize ||
        arrayBytes == 0 || primaryLba == 0 || backupLba == 0 ||
        std::memcmp(primaryArray, backupArray,
                    arraySectors * disk.sectorSize) != 0 ||
        independent_crc32(primaryArray, arrayBytes) != read_u32(primary + 88) ||
        independent_crc32(backupArray, arrayBytes) != read_u32(backup + 88))
        return false;
    std::vector<uint8_t> header(primary, primary + headerSize);
    const uint32_t primaryHeaderCrc = read_u32(primary + 16);
    write_u32(header.data() + 16, 0);
    if (independent_crc32(header.data(), header.size()) != primaryHeaderCrc)
        return false;
    header.assign(backup, backup + read_u32(backup + 12));
    const uint32_t backupHeaderCrc = read_u32(backup + 16);
    write_u32(header.data() + 16, 0);
    if (independent_crc32(header.data(), header.size()) != backupHeaderCrc)
        return false;
    if (std::memcmp(primary + 56, backup + 56, 16) != 0 ||
        std::memcmp(primaryArray, backupArray, arrayBytes) != 0 ||
        result.partitionTableSlot >= entryCount) return false;

    const size_t slot = result.partitionTableSlot;
    const uint8_t* entry = primaryArray + slot * entrySize;
    if (std::memcmp(entry, expectedBasicDataGuid, 16) != 0 ||
        std::memcmp(entry + 16, result.createdPartition.uniqueGuid, 16) != 0 ||
        read_u64(entry + 32) != result.createdPartition.startLba ||
        read_u64(entry + 40) != result.createdPartition.endLba ||
        read_u64(entry + 48) != 0) return false;
    for (size_t byteInArray = 0; byteInArray < arrayBytes; ++byteInArray) {
        if (byteInArray >= slot * entrySize &&
            byteInArray < (slot + 1) * entrySize) continue;
        const uint64_t originalLba = primaryLba + byteInArray / disk.sectorSize;
        const size_t originalOffset = static_cast<size_t>(originalLba * disk.sectorSize) +
            byteInArray % disk.sectorSize;
        const size_t currentOffset = static_cast<size_t>(primaryLba * disk.sectorSize) + byteInArray;
        if (before[originalOffset] != disk.bytes[currentOffset]) return false;
    }
    if (expectedName) {
        for (size_t i = 0; expectedName[i] && i < 36; ++i)
            if (read_u16(entry + 56 + i * 2) !=
                static_cast<uint8_t>(expectedName[i])) return false;
        if (expectedName[std::min<size_t>(std::strlen(expectedName), 36)] != '\0' &&
            std::strlen(expectedName) > 36) return false;
    }
    return std::memcmp(disk.bytes.data(), before.data(), disk.sectorSize) == 0;
}

bool independent_verify_mbr_create(const FakeDisk& disk,
                                   const std::vector<uint8_t>& before,
                                   const storage::CreatePartitionResult& result)
{
    const uint8_t* now = disk.bytes.data();
    if (result.partitionTableSlot >= 4) return false;
    const uint32_t slotOffset = 446 +
        static_cast<uint32_t>(result.partitionTableSlot) * 16;
    for (uint32_t i = 0; i < disk.sectorSize; ++i)
        if (i < slotOffset || i >= slotOffset + 16)
            if (now[i] != before[i]) return false;
    const uint8_t* entry = now + slotOffset;
    return entry[0] == 0 && entry[4] == 0x0C &&
        read_u32(entry + 8) == result.createdPartition.startLba &&
        read_u32(entry + 12) == result.createdPartition.sectorCount &&
        now[510] == 0x55 && now[511] == 0xAA &&
        std::memcmp(now + 440, before.data() + 440, 4) == 0;
}

storage::PartitionTableModel parse_fixture(FakeDisk& disk, bool& parsed)
{
    const uint8_t index = register_fake(disk);
    storage::PartitionTableModel model;
    parsed = storage::parse_partition_table(index, model);
    unregister_fake(index, disk);
    return model;
}

storage::InitializeDiskRequest make_initialize_request(
    uint8_t index, storage::PartitionScheme scheme)
{
    storage::InitializeDiskRequest request = {};
    storage::capture_target_identity(index, request.targetSnapshot);
    request.requestedScheme = scheme;
    request.mbrSignaturePolicy = storage::MBR_SIGNATURE_RANDOM_NONZERO;
    request.diskGuidSource = storage::DISK_GUID_SECURE_RANDOM;
    request.expectedRegistryGeneration = request.targetSnapshot.registryGeneration;
    request.testGuidProvided = true;
    for (uint8_t i = 0; i < 16; ++i) request.testDiskGuid[i] = i + 1;
    request.testMbrSignatureProvided = true;
    request.testMbrSignature = 0xA1B2C3D4u;
    return request;
}

guideXOS::BootSourceDescriptor make_boot_source(bool nvmePath,
    uint32_t namespaceId = 1, uint8_t ataChannel = 0, uint8_t ataTarget = 0)
{
    guideXOS::BootSourceDescriptor source = {};
    source.Version = guideXOS::GUIDEXOS_BOOT_SOURCE_VERSION;
    source.Size = sizeof(source);
    source.Flags = guideXOS::BOOT_SOURCE_FLAG_VALID |
        guideXOS::BOOT_SOURCE_FLAG_DEVICE_PATH_VALID |
        guideXOS::BOOT_SOURCE_FLAG_PCI_LOCATION_VALID;
    source.PciSegment = 0;
    source.PciBus = 0;
    source.PciDevice = 5;
    source.PciFunction = 0;
    uint16_t offset = 0;
    uint8_t* p = source.DevicePath;
    p[offset++] = 0x02; p[offset++] = 0x01; write_u16(p + offset, 12); offset += 2;
    write_u32(p + offset, 0x0A0341D0u); offset += 4;
    write_u32(p + offset, 0); offset += 4;
    p[offset++] = 0x01; p[offset++] = 0x01; write_u16(p + offset, 6); offset += 2;
    p[offset++] = 0; p[offset++] = source.PciDevice;
    if (nvmePath) {
        p[offset++] = 0x03; p[offset++] = 0x17; write_u16(p + offset, 16); offset += 2;
        write_u32(p + offset, namespaceId); offset += 4;
        for (uint8_t i = 0; i < 8; ++i) p[offset++] = 0;
    } else {
        p[offset++] = 0x03; p[offset++] = 0x01; write_u16(p + offset, 8); offset += 2;
        p[offset++] = ataChannel; p[offset++] = ataTarget;
        write_u16(p + offset, 0); offset += 2;
    }
    p[offset++] = 0x04; p[offset++] = 0x01; write_u16(p + offset, 42); offset += 2;
    write_u32(p + offset, 1); offset += 4;
    write_u64(p + offset, 34); offset += 8;
    write_u64(p + offset, 60); offset += 8;
    for (uint8_t i = 0; i < 16; ++i) p[offset++] = static_cast<uint8_t>(i + 1);
    p[offset++] = 1; p[offset++] = 2;
    p[offset++] = 0x7F; p[offset++] = 0xFF; write_u16(p + offset, 4); offset += 2;
    source.DevicePathLength = offset;
    return source;
}

guideXOS::BootSourceDescriptor make_ahci_boot_source(uint16_t port,
    uint16_t multiplierPort = 0xFFFFu, uint16_t lun = 0)
{
    guideXOS::BootSourceDescriptor source = {};
    source.Version = guideXOS::GUIDEXOS_BOOT_SOURCE_VERSION;
    source.Size = sizeof(source);
    source.Flags = guideXOS::BOOT_SOURCE_FLAG_VALID |
        guideXOS::BOOT_SOURCE_FLAG_DEVICE_PATH_VALID |
        guideXOS::BOOT_SOURCE_FLAG_PCI_LOCATION_VALID;
    source.PciSegment = 0;
    source.PciBus = 0;
    source.PciDevice = 5;
    source.PciFunction = 0;
    uint16_t offset = 0;
    uint8_t* p = source.DevicePath;
    p[offset++] = 0x02; p[offset++] = 0x01; write_u16(p + offset, 12); offset += 2;
    write_u32(p + offset, 0x0A0341D0u); offset += 4;
    write_u32(p + offset, 0); offset += 4;
    p[offset++] = 0x01; p[offset++] = 0x01; write_u16(p + offset, 6); offset += 2;
    p[offset++] = 0; p[offset++] = source.PciDevice;
    p[offset++] = 0x03; p[offset++] = 0x12; write_u16(p + offset, 10); offset += 2;
    write_u16(p + offset, port); offset += 2;
    write_u16(p + offset, multiplierPort); offset += 2;
    write_u16(p + offset, lun); offset += 2;
    p[offset++] = 0x04; p[offset++] = 0x01; write_u16(p + offset, 42); offset += 2;
    write_u32(p + offset, 1); offset += 4;
    write_u64(p + offset, 34); offset += 8;
    write_u64(p + offset, 60); offset += 8;
    for (uint8_t i = 0; i < 16; ++i) p[offset++] = static_cast<uint8_t>(i + 1);
    p[offset++] = 1; p[offset++] = 2;
    p[offset++] = 0x7F; p[offset++] = 0xFF; write_u16(p + offset, 4); offset += 2;
    source.DevicePathLength = offset;
    return source;
}


guideXOS::BootSourceDescriptor make_usb_boot_source(uint8_t pciDevice = 3,
    uint8_t port = 1, uint8_t interfaceNumber = 3,
    uint16_t vendor = 0x1234, uint16_t product = 0x5678,
    uint8_t lun = 0)
{
    guideXOS::BootSourceDescriptor source = {};
    source.Version = guideXOS::GUIDEXOS_BOOT_SOURCE_VERSION;
    source.Size = sizeof(source);
    source.Flags = guideXOS::BOOT_SOURCE_FLAG_VALID |
        guideXOS::BOOT_SOURCE_FLAG_DEVICE_PATH_VALID |
        guideXOS::BOOT_SOURCE_FLAG_PCI_LOCATION_VALID;
    source.PciSegment = 0;
    source.PciBus = 0;
    source.PciDevice = pciDevice;
    source.PciFunction = 0;
    uint16_t offset = 0;
    uint8_t* p = source.DevicePath;
    p[offset++] = 0x02; p[offset++] = 0x01; write_u16(p + offset, 12); offset += 2;
    write_u32(p + offset, 0x0A0341D0u); offset += 4;
    write_u32(p + offset, 0); offset += 4;
    p[offset++] = 0x01; p[offset++] = 0x01; write_u16(p + offset, 6); offset += 2;
    p[offset++] = 0; p[offset++] = pciDevice;
    p[offset++] = 0x03; p[offset++] = 0x05; write_u16(p + offset, 6); offset += 2;
    p[offset++] = port; p[offset++] = interfaceNumber;
    p[offset++] = 0x03; p[offset++] = 0x0F; write_u16(p + offset, 11); offset += 2;
    write_u16(p + offset, vendor); offset += 2;
    write_u16(p + offset, product); offset += 2;
    p[offset++] = usb::CLASS_MASS_STORAGE;
    p[offset++] = usb::MSC_SUBCLASS_SCSI_TRANSPARENT;
    p[offset++] = usb::MSC_PROTOCOL_BULK_ONLY;
    p[offset++] = 0x03; p[offset++] = 0x11; write_u16(p + offset, 5); offset += 2;
    p[offset++] = lun;
    p[offset++] = 0x04; p[offset++] = 0x01; write_u16(p + offset, 42); offset += 2;
    write_u32(p + offset, 1); offset += 4;
    write_u64(p + offset, 34); offset += 8;
    write_u64(p + offset, 60); offset += 8;
    for (uint8_t i = 0; i < 16; ++i) p[offset++] = static_cast<uint8_t>(i + 1);
    p[offset++] = 1; p[offset++] = 2;
    p[offset++] = 0x7F; p[offset++] = 0xFF; write_u16(p + offset, 4); offset += 2;
    source.DevicePathLength = offset;
    return source;
}

void fix_bootinfo_checksum(guideXOS::BootInfo& info)
{
    info.HeaderChecksum = 0;
    const uint32_t* words = reinterpret_cast<const uint32_t*>(&info);
    uint32_t sum = 0;
    for (uint32_t i = 0; i < (info.Size / 4u); ++i) sum += words[i];
    info.HeaderChecksum = 0u - sum;
}

storage::InitializeDiskStatus probe_fake_initialize(
    FakeDisk& disk, storage::PartitionScheme scheme,
    bool writable = true, bool withFlush = true, bool flushKnown = true,
    block::BootProvenance boot = block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT)
{
    const uint8_t index = register_fake(disk, writable, withFlush, flushKnown,
                                        false, 0, 0, boot);
    storage::TargetIdentity target;
    storage::InitializeTargetValidation validation;
    const bool captured = storage::capture_target_identity(index, target);
    const storage::InitializeDiskStatus status = captured
        ? storage::probe_initialize_target(target, scheme, validation)
        : storage::INITIALIZE_DISK_DEVICE_MISSING;
    unregister_fake(index, disk);
    return status;
}

uint16_t read_u16(const uint8_t* p)
{
    return static_cast<uint16_t>(p[0]) |
        (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t read_u32(const uint8_t* p)
{
    return static_cast<uint32_t>(p[0]) |
        (static_cast<uint32_t>(p[1]) << 8) |
        (static_cast<uint32_t>(p[2]) << 16) |
        (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t read_u64(const uint8_t* p)
{
    return static_cast<uint64_t>(read_u32(p)) |
        (static_cast<uint64_t>(read_u32(p + 4)) << 32);
}

bool verify_gpt_bytes(FakeDisk& disk, const storage::InitializeDiskPlan& plan)
{
    const uint32_t sectorSize = disk.sectorSize;
    const uint64_t backupHeaderLba = disk.sectorCount - 1;
    const uint64_t arrayBytes = storage::INITIALIZE_GPT_ARRAY_BYTES;
    const uint64_t arraySectors = arrayBytes / sectorSize;
    const uint64_t backupArrayLba = backupHeaderLba - arraySectors;
    std::vector<uint8_t> mbr(sectorSize), primary(sectorSize),
        backup(sectorSize), primaryArray(static_cast<size_t>(arrayBytes)),
        backupArray(static_cast<size_t>(arrayBytes));
    if (!fake_sector_copy(disk, 0, mbr.data()) ||
        !fake_sector_copy(disk, 1, primary.data()) ||
        !fake_sector_copy(disk, backupHeaderLba, backup.data())) return false;
    for (uint64_t i = 0; i < arraySectors; ++i) {
        if (!fake_sector_copy(disk, 2 + i,
                primaryArray.data() + static_cast<size_t>(i * sectorSize)) ||
            !fake_sector_copy(disk, backupArrayLba + i,
                backupArray.data() + static_cast<size_t>(i * sectorSize)))
            return false;
    }
    if (mbr[510] != 0x55 || mbr[511] != 0xAA || mbr[450] != 0xEE ||
        read_u32(mbr.data() + 454) != 1 ||
        read_u32(mbr.data() + 458) != disk.sectorCount - 1)
        return false;
    if (sectorSize == 4096 &&
        (mbr[4094] == 0x55 || mbr[4095] == 0xAA ||
         !std::all_of(mbr.begin() + 512, mbr.end(),
                      [](uint8_t byte) { return byte == 0; }))) return false;
    if (std::memcmp(primary.data(), "EFI PART", 8) != 0 ||
        std::memcmp(backup.data(), "EFI PART", 8) != 0) return false;
    if (read_u64(primary.data() + 24) != 1 ||
        read_u64(primary.data() + 32) != backupHeaderLba ||
        read_u64(backup.data() + 24) != backupHeaderLba ||
        read_u64(backup.data() + 32) != 1)
        return false;
    if (read_u64(primary.data() + 40) != plan.firstUsableLba ||
        read_u64(primary.data() + 48) != plan.lastUsableLba ||
        read_u64(backup.data() + 40) != plan.firstUsableLba ||
        read_u64(backup.data() + 48) != plan.lastUsableLba) return false;
    if (read_u64(primary.data() + 72) != 2 ||
        read_u64(backup.data() + 72) != backupArrayLba ||
        read_u32(primary.data() + 80) != storage::INITIALIZE_GPT_ENTRY_COUNT ||
        read_u32(primary.data() + 84) != storage::INITIALIZE_GPT_ENTRY_SIZE)
        return false;
    if (std::memcmp(primary.data() + 56, plan.diskGuid, 16) != 0 ||
        std::memcmp(backup.data() + 56, plan.diskGuid, 16) != 0) return false;
    if (!std::all_of(primaryArray.begin(), primaryArray.end(),
                     [](uint8_t byte) { return byte == 0; }) ||
        !std::all_of(backupArray.begin(), backupArray.end(),
                     [](uint8_t byte) { return byte == 0; })) return false;
    if (read_u32(primary.data() + 88) != storage::crc32(
            primaryArray.data(), arrayBytes) ||
        read_u32(backup.data() + 88) != storage::crc32(
            backupArray.data(), arrayBytes)) return false;
    uint8_t headerCopy[4096];
    std::memcpy(headerCopy, primary.data(), sectorSize);
    const uint32_t primaryHeaderCrc = read_u32(headerCopy + 16);
    write_u32(headerCopy + 16, 0);
    if (primaryHeaderCrc != storage::crc32(headerCopy, 92)) return false;
    std::memcpy(headerCopy, backup.data(), sectorSize);
    const uint32_t backupHeaderCrc = read_u32(headerCopy + 16);
    write_u32(headerCopy + 16, 0);
    return backupHeaderCrc == storage::crc32(headerCopy, 92);
}

void usb_check(bool condition, const char* label)
{
    ++g_usbChecks;
    check(condition, label);
}

void setup_fake_usb_device(FakeDisk* media, uint16_t vendor = 0x1234,
                           uint16_t product = 0x5678)
{
    g_usbPortConnected = true;
    g_usbConnectionChangePending = false;
    g_usbBot = FakeBot();
    g_usbBot.media = media;
    g_usbBot.present = true;
    g_usbBot.syncCacheSupported = true;
    std::memset(&g_usbDevice, 0, sizeof(g_usbDevice));
    g_usbDevice.present = true;
    g_usbDevice.address = 7;
    g_usbDevice.hubPort = 1;
    g_usbDevice.controllerPciLocationValid = true;
    g_usbDevice.controllerPciSegment = 0;
    g_usbDevice.controllerPciBus = 0;
    g_usbDevice.controllerPciDevice = 3;
    g_usbDevice.controllerPciFunction = 0;
    g_usbDevice.devDesc.idVendor = vendor;
    g_usbDevice.devDesc.idProduct = product;
    g_usbDevice.numInterfaces = 1;
    g_usbDevice.interfaceNumber[0] = 3;
    g_usbDevice.interfaceClass[0] = usb::CLASS_MASS_STORAGE;
    g_usbDevice.interfaceSubClass[0] = usb::MSC_SUBCLASS_SCSI_TRANSPARENT;
    g_usbDevice.interfaceProtocol[0] = usb::MSC_PROTOCOL_BULK_ONLY;
    g_usbDevice.endpoints[2].address = 0x02;
    g_usbDevice.endpoints[2].interfaceNumber = 3;
    g_usbDevice.endpoints[2].type = usb::TRANSFER_BULK;
    g_usbDevice.endpoints[2].dir = usb::DIR_HOST_TO_DEVICE;
    g_usbDevice.endpoints[2].maxPacketSize = 64;
    g_usbDevice.endpoints[2].active = true;
    g_usbDevice.endpoints[3].address = 0x81;
    g_usbDevice.endpoints[3].interfaceNumber = 3;
    g_usbDevice.endpoints[3].type = usb::TRANSFER_BULK;
    g_usbDevice.endpoints[3].dir = usb::DIR_DEVICE_TO_HOST;
    g_usbDevice.endpoints[3].maxPacketSize = 64;
    g_usbDevice.endpoints[3].active = true;
    // Same endpoint numbers exist on an unrelated interface. A valid probe
    // must use only the exact Mass Storage interface's endpoint pair.
    g_usbDevice.endpoints[8].address = 0x04;
    g_usbDevice.endpoints[8].interfaceNumber = 2;
    g_usbDevice.endpoints[8].type = usb::TRANSFER_BULK;
    g_usbDevice.endpoints[8].dir = usb::DIR_HOST_TO_DEVICE;
    g_usbDevice.endpoints[8].maxPacketSize = 64;
    g_usbDevice.endpoints[8].active = true;
    g_usbDevice.endpoints[9].address = 0x83;
    g_usbDevice.endpoints[9].interfaceNumber = 2;
    g_usbDevice.endpoints[9].type = usb::TRANSFER_BULK;
    g_usbDevice.endpoints[9].dir = usb::DIR_DEVICE_TO_HOST;
    g_usbDevice.endpoints[9].maxPacketSize = 64;
    g_usbDevice.endpoints[9].active = true;
}

uint8_t usb_registered_block_index()
{
    for (uint8_t i = 0; i < block::MAX_BLOCK_DEVICES; ++i) {
        const block::BlockDevice* device = block::get_device(i);
        if (device && device->type == block::BDEV_USB_MASS) return i;
    }
    return 0xFF;
}


void run_usb_write_failure_tests()
{
    block::init();
    vfs::test_clear_mounts();
    fs_fat::init();
    FakeDisk media(512, 4096);
    auto attach = [&]() -> uint8_t {
        setup_fake_usb_device(&media);
        usb_storage::init();
        return usb_storage::probe(7) ? usb_registered_block_index() : 0xFF;
    };
    alignas(4096) uint8_t original[2 * 512] = {};
    alignas(4096) uint8_t input[2 * 512] = {};
    alignas(4096) uint8_t readback[2 * 512] = {};
    for (size_t i = 0; i < sizeof(input); ++i)
        input[i] = static_cast<uint8_t>((i * 31u + 0xA3u) & 0xFFu);

    uint8_t index = attach();
    block::BlockDevice device = {};
    const bool copied = index != 0xFF && block::copy_device(index, device);
    const block::Status saved = copied
        ? block::read_sectors_checked(index, 20, 2, original, sizeof(original))
        : block::BLOCK_ERR_NO_MEDIA;
    const uint32_t writesBefore = g_usbBot.write10Commands;
    const block::Status zeroWrite = block::write_sectors_checked(
        index, 20, 0, input, sizeof(input));
    const usb::TransferStatus privateZeroWrite = usb_storage::write_sectors(
        device.driverIndex, 20, 0, input);
    usb_check(copied && device.writeFn && saved == block::BLOCK_OK &&
              zeroWrite == block::BLOCK_ERR_INVALID &&
              privateZeroWrite == usb::XFER_ERROR &&
              g_usbBot.write10Commands == writesBefore,
              "zero-count USB writes are rejected before a CBW through private and common entry points");

    const block::Status success = block::write_sectors_checked(
        index, 20, 1, input, 512);
    const bool write10Encoding = success == block::BLOCK_OK &&
        g_usbBot.lastWriteCommand[0] == usb_storage::SCSI_WRITE_10 &&
        g_usbBot.lastWriteCommandLength == 10 &&
        usb_be32(g_usbBot.lastWriteCommand + 2) == 20 &&
        g_usbBot.lastWriteCommand[7] == 0 &&
        g_usbBot.lastWriteCommand[8] == 1 &&
        g_usbBot.lastCbwFlags == 0x00 &&
        g_usbBot.lastCbwTransferLength == 512 &&
        g_usbBot.lastCbwCommandLength == 10;
    const block::Status successFlush = block::flush(index);
    const block::Status successRead = block::read_sectors_checked(
        index, 20, 1, readback, 512);
    const bool exactReadback = successRead == block::BLOCK_OK &&
        std::memcmp(input, readback, 512) == 0;
    const block::Status restore = block::write_sectors_checked(
        index, 20, 2, original, sizeof(original));
    const block::Status restoreFlush = block::flush(index);
    usb_check(write10Encoding && successFlush == block::BLOCK_OK &&
              exactReadback && restore == block::BLOCK_OK &&
              restoreFlush == block::BLOCK_OK,
              "WRITE(10) uses big-endian CDB fields, 10-byte CDB, OUT CBW length/flag, Sync Cache, and exact read-back");

    const block::Status pendingForFlushFailure = block::write_sectors_checked(
        index, 20, 1, input, 512);
    g_usbBot.syncCacheFailure = true;
    const block::Status syncFailure = block::flush(index);
    storage::DeviceCapabilities syncFailureCapabilities = {};
    const bool failureStateVisible = storage::query_device_capabilities(
        index, syncFailureCapabilities) &&
        syncFailureCapabilities.usbSyncCacheState == usb_storage::SYNC_CACHE_FAILED &&
        syncFailureCapabilities.persistence == storage::PERSISTENCE_UNKNOWN &&
        syncFailureCapabilities.flushSupported &&
        !syncFailureCapabilities.flushSemanticsKnown;
    g_usbBot.syncCacheFailure = false;
    const block::Status syncRetry = block::flush(index);
    storage::DeviceCapabilities syncRetryCapabilities = {};
    const bool retryStateVisible = storage::query_device_capabilities(
        index, syncRetryCapabilities) &&
        syncRetryCapabilities.usbSyncCacheState == usb_storage::SYNC_CACHE_SUCCEEDED &&
        syncRetryCapabilities.persistence == storage::PERSISTENCE_FLUSH_REQUIRED &&
        syncRetryCapabilities.flushSemanticsKnown;
    std::memcpy(media.bytes.data() + 20 * 512, original, sizeof(original));
    usb_check(pendingForFlushFailure == block::BLOCK_OK &&
              syncFailure == block::BLOCK_ERR_DURABILITY_UNVERIFIED &&
              failureStateVisible && syncRetry == block::BLOCK_OK &&
              retryStateVisible,
              "failed Sync Cache after a completed write reports unverified durability and a later good flush clears it");
    usb_check(syncFailure == block::BLOCK_ERR_DURABILITY_UNVERIFIED &&
              std::strcmp(vfs::status_name(vfs::VFS_ERR_DURABILITY_UNVERIFIED),
                  "USB write completed but durability could not be verified") == 0,
              "durability failure has a distinct user-facing VFS status");

    const uint32_t beforeCbwFailure = g_usbBot.write10Commands;
    g_usbBot.failNextCbw = true;
    const block::Status cbwFailure = block::write_sectors_checked(
        index, 20, 1, input, 512);
    block::OperationDiagnostic diagnostic = {};
    const bool cbwDiagnostic = block::last_operation_diagnostic(diagnostic) &&
        diagnostic.transportDiagnostic.valid &&
        diagnostic.transportDiagnostic.usbWriteOutcome ==
            block::USB_WRITE_NOT_SUBMITTED;
    usb_check(cbwFailure == block::BLOCK_ERR_TIMEOUT && cbwDiagnostic &&
              g_usbBot.write10Commands == beforeCbwFailure,
              "CBW timeout is reported as definitely not submitted without retry");

    g_usbBot.failNextDataOut = true;
    const block::Status dataTimeout = block::write_sectors_checked(
        index, 20, 1, input, 512);
    const bool dataTimeoutDiagnostic = block::last_operation_diagnostic(diagnostic) &&
        diagnostic.transportDiagnostic.usbWriteOutcome ==
            block::USB_WRITE_SUBMITTED_UNKNOWN;
    usb_check(dataTimeout == block::BLOCK_ERR_WRITE_UNCERTAIN &&
              dataTimeoutDiagnostic,
              "data-OUT timeout after a submitted CBW returns structured write uncertainty");

    g_usbBot.failNextCsw = true;
    const block::Status cswTimeout = block::write_sectors_checked(
        index, 20, 1, input, 512);
    const bool cswTimeoutDiagnostic = block::last_operation_diagnostic(diagnostic) &&
        diagnostic.transportDiagnostic.usbWriteOutcome ==
            block::USB_WRITE_SUBMITTED_UNKNOWN;
    usb_check(cswTimeout == block::BLOCK_ERR_WRITE_UNCERTAIN &&
              cswTimeoutDiagnostic,
              "CSW timeout after USB data-OUT reports uncertain completion, not success");
    std::memcpy(media.bytes.data() + 20 * 512, original, sizeof(original));

    g_usbBot.corruptNextCsw = 2;
    const block::Status wrongTag = block::write_sectors_checked(
        index, 20, 1, input, 512);
    const bool wrongTagDiagnostic = block::last_operation_diagnostic(diagnostic) &&
        diagnostic.transportDiagnostic.usbWriteOutcome ==
            block::USB_WRITE_SUBMITTED_UNKNOWN;
    usb_check(wrongTag == block::BLOCK_ERR_WRITE_UNCERTAIN &&
              wrongTagDiagnostic,
              "CSW tag mismatch makes a data-OUT completion uncertain");
    std::memcpy(media.bytes.data() + 20 * 512, original, sizeof(original));
    (void)block::flush(index);

    g_usbBot.failOpcode = usb_storage::SCSI_WRITE_10;
    g_usbBot.failSenseKey = 0x07;
    g_usbBot.failSenseAsc = 0x27;
    const block::Status dataProtect = block::write_sectors_checked(
        index, 20, 1, input, 512);
    block::BlockDevice protectedDescriptor = {};
    const bool becameReadOnly = block::copy_device(index, protectedDescriptor) &&
        protectedDescriptor.writeFn == nullptr;
    const uint32_t protectedCommandCount = g_usbBot.write10Commands;
    const block::Status noRetry = block::write_sectors_checked(
        index, 20, 1, input, 512);
    const uint32_t senseReadCount = g_usbBot.read10Commands;
    const block::Status clearStaleSense = block::read_sectors_checked(
        index, 20, 1, readback, 512);
    const bool senseCleared = block::last_operation_diagnostic(diagnostic) &&
        diagnostic.transportDiagnostic.senseKey == 0xFF;
    usb_check(dataProtect == block::BLOCK_ERR_READ_ONLY && becameReadOnly &&
              noRetry == block::BLOCK_ERR_UNSUPPORTED &&
              g_usbBot.write10Commands == protectedCommandCount &&
              senseReadCount != 0 && clearStaleSense == block::BLOCK_OK &&
              senseCleared,
              "DATA PROTECT overrides MODE SENSE, removes the shared writer, prevents retry, and clears stale sense");
    (void)usb_storage::release(7);

    index = attach();
    const uint64_t removedBeforeWriteRegistration =
        index == 0xFF ? 0 : block::get_device(index)->registrationId;
    const uint32_t beforeDisconnectWrite = g_usbBot.write10Commands;
    g_usbDevice.present = false;
    g_usbBot.present = false;
    const block::Status removedBeforeWrite = block::write_sectors_checked(
        index, 20, 1, input, 512);
    usb_check(index != 0xFF && removedBeforeWrite == block::BLOCK_ERR_NO_MEDIA &&
              block::get_device(index) == nullptr &&
              g_usbBot.write10Commands == beforeDisconnectWrite &&
              removedBeforeWriteRegistration != 0,
              "disconnect before CBW submission invalidates the exact registration without issuing WRITE");
    (void)usb_storage::release(7);

    index = attach();
    const uint64_t dataDisconnectRegistration =
        index == 0xFF ? 0 : block::get_device(index)->registrationId;
    g_usbBot.disconnectDuringDataOut = true;
    const block::Status removedDuringData = block::write_sectors_checked(
        index, 20, 2, input, sizeof(input));
    const bool dataDisconnectDiagnostic = block::last_operation_diagnostic(diagnostic) &&
        diagnostic.transportDiagnostic.usbWriteOutcome ==
            block::USB_WRITE_REMOVED_UNKNOWN;
    usb_check(index != 0xFF && removedDuringData ==
                  block::BLOCK_ERR_WRITE_UNCERTAIN && dataDisconnectDiagnostic &&
              block::get_device(index) == nullptr &&
              dataDisconnectRegistration != 0,
              "disconnect during multi-sector data-OUT reports uncertainty and offlines the stale registration");
    (void)usb_storage::release(7);

    index = attach();
    const uint64_t cswDisconnectRegistration =
        index == 0xFF ? 0 : block::get_device(index)->registrationId;
    const uint32_t beforeCswDisconnect = g_usbBot.write10Commands;
    g_usbBot.disconnectBeforeCsw = true;
    const block::Status removedBeforeCsw = block::write_sectors_checked(
        index, 20, 1, input, 512);
    const bool cswDisconnectDiagnostic = block::last_operation_diagnostic(diagnostic) &&
        diagnostic.transportDiagnostic.usbWriteOutcome ==
            block::USB_WRITE_REMOVED_UNKNOWN;
    usb_check(index != 0xFF && removedBeforeCsw ==
                  block::BLOCK_ERR_WRITE_UNCERTAIN && cswDisconnectDiagnostic &&
              block::get_device(index) == nullptr &&
              g_usbBot.write10Commands == beforeCswDisconnect + 1 &&
              cswDisconnectRegistration != 0,
              "disconnect after data-OUT and before CSW reports uncertain completion without a second write");
    (void)usb_storage::release(7);

    index = attach();
    const uint64_t syncDisconnectRegistration =
        index == 0xFF ? 0 : block::get_device(index)->registrationId;
    const block::Status pendingWrite = block::write_sectors_checked(
        index, 20, 1, input, 512);
    g_usbBot.disconnectDuringSyncCache = true;
    const block::Status syncDisconnect = block::flush(index);
    usb_check(index != 0xFF && pendingWrite == block::BLOCK_OK &&
              syncDisconnect == block::BLOCK_ERR_DURABILITY_UNVERIFIED &&
              block::get_device(index) == nullptr &&
              syncDisconnectRegistration != 0,
              "disconnect during Sync Cache never reports a completed write as durable");
    (void)usb_storage::release(7);

    index = attach();
    const block::Status pendingUnsupportedWrite =
        block::write_sectors_checked(index, 20, 1, input, 512);
    g_usbBot.syncCacheSupported = false;
    const block::Status unsupportedAfterWrite = block::flush(index);
    storage::DeviceCapabilities runtimeUnsupportedCapabilities = {};
    const bool runtimeUnsupportedStateVisible =
        storage::query_device_capabilities(index,
            runtimeUnsupportedCapabilities) &&
        runtimeUnsupportedCapabilities.usbSyncCacheState ==
            usb_storage::SYNC_CACHE_UNSUPPORTED &&
        runtimeUnsupportedCapabilities.persistence ==
            storage::PERSISTENCE_UNKNOWN &&
        !runtimeUnsupportedCapabilities.flushSupported &&
        !runtimeUnsupportedCapabilities.flushSemanticsKnown;
    usb_check(index != 0xFF && pendingUnsupportedWrite == block::BLOCK_OK &&
              unsupportedAfterWrite ==
                  block::BLOCK_ERR_DURABILITY_UNVERIFIED &&
              runtimeUnsupportedStateVisible,
              "runtime unsupported Sync Cache after a completed USB write revokes trusted persistence and reports unverified durability");
    (void)usb_storage::release(7);
}

void run_usb_hotplug_identity_tests()
{
    block::init();
    vfs::test_clear_mounts();
    fs_fat::init();
    FakeDisk mediaA(512, 4096);
    FakeDisk mediaB(512, 4096);
    uint8_t patternA[512] = {};
    uint8_t patternB[512] = {};
    for (size_t i = 0; i < sizeof(patternA); ++i) {
        patternA[i] = static_cast<uint8_t>((i * 13u + 0x31u) & 0xFFu);
        patternB[i] = static_cast<uint8_t>((i * 29u + 0xA7u) & 0xFFu);
    }
    std::memcpy(mediaA.bytes.data() + 128u * 512u, patternA, sizeof(patternA));
    std::memcpy(mediaB.bytes.data() + 128u * 512u, patternB, sizeof(patternB));
    alignas(4096) uint8_t sector[512] = {};
    bool cyclesPassed = true;

    for (uint8_t cycle = 0; cycle < 25; ++cycle) {
        block::init();
        setup_fake_usb_device(&mediaA);
        g_usbBot.noSerial = true;
        usb_storage::init();
        const bool oldProbed = usb_storage::probe(7);
        const uint8_t oldIndex = usb_registered_block_index();
        block::BlockDevice oldDevice = {};
        storage::TargetIdentity oldTarget = {};
        block::BlockEndpoint oldEndpoint = {};
        const bool oldCaptured = oldIndex != 0xFF &&
            block::copy_device(oldIndex, oldDevice) &&
            storage::capture_target_identity(oldIndex, oldTarget) &&
            block::make_device_endpoint(oldIndex, oldEndpoint);
        const uint64_t oldRegistration = oldCaptured
            ? oldDevice.registrationId : 0;
        const uint32_t writesBeforeRemoval = g_usbBot.write10Commands;
        g_usbConnectionChangePending = true;
        const block::Status blockedWrite = block::write_sectors_checked(
            oldIndex, 128, 1, patternB, sizeof(patternB));
        const bool noCommandSubmitted = g_usbBot.write10Commands ==
            writesBeforeRemoval;
        usb_check(oldProbed && oldCaptured && oldRegistration != 0 &&
                  oldDevice.totalSectors == 4096 &&
                  oldDevice.serial[0] == '\0',
                  "no-serial USB registration captures geometry and a unique incarnation");
        usb_check(g_usbDevice.present && g_usbPortConnected &&
                  g_usbConnectionChangePending &&
                  blockedWrite == block::BLOCK_ERR_NO_MEDIA && noCommandSubmitted &&
                  block::get_device(oldIndex) == nullptr,
                  "pending root-port change blocks I/O and offlines the exact old registration before another BOT command");

        (void)usb_storage::release(7);
        setup_fake_usb_device(&mediaB);
        g_usbBot.noSerial = true;
        usb_storage::init();
        const bool newProbed = usb_storage::probe(7);
        const uint8_t newIndex = usb_registered_block_index();
        block::BlockDevice newDevice = {};
        storage::TargetIdentity newTarget = {};
        const bool newCaptured = newIndex != 0xFF &&
            block::copy_device(newIndex, newDevice) &&
            storage::capture_target_identity(newIndex, newTarget);
        const uint32_t replacementReadsBeforeStale = g_usbBot.read10Commands;
        const block::Status staleEndpointRead = block::read_endpoint(
            oldEndpoint, 128, 1, sector);
        const bool staleDidNotReadReplacement =
            g_usbBot.read10Commands == replacementReadsBeforeStale;
        const storage::RevalidationStatus oldTargetStatus = oldCaptured
            ? storage::revalidate_target_identity(oldTarget)
            : storage::TARGET_DEVICE_MISSING;
        usb_check(newProbed && newCaptured && newDevice.totalSectors ==
                  oldDevice.totalSectors && newDevice.sectorSize ==
                  oldDevice.sectorSize && newDevice.usbVendorId ==
                  oldDevice.usbVendorId && newDevice.usbProductId ==
                  oldDevice.usbProductId && newDevice.usbPort == oldDevice.usbPort &&
                  newDevice.serial[0] == '\0' &&
                  newDevice.registrationId != oldRegistration,
                  "same-capacity same-VID/PID no-serial replacement on the same port receives a fresh registration");
        usb_check(staleEndpointRead == block::BLOCK_ERR_NO_MEDIA &&
                  staleDidNotReadReplacement && oldTargetStatus != storage::TARGET_VALID,
                  "old endpoint and target snapshot cannot reach replacement media after same-slot reuse");
        const block::Status freshRead = block::read_sectors_checked(
            newIndex, 128, 1, sector, sizeof(sector));
        const bool freshContentsMatch = freshRead == block::BLOCK_OK &&
            std::memcmp(sector, patternB, sizeof(patternB)) == 0;
        usb_check(freshContentsMatch && newTarget.registrationId ==
                  newDevice.registrationId && block::device_count() == 1,
                  "fresh registration alone reads the different replacement contents with no registry leak");
        cyclesPassed = cyclesPassed && oldProbed && oldCaptured && newProbed &&
            newCaptured && blockedWrite == block::BLOCK_ERR_NO_MEDIA &&
            staleEndpointRead == block::BLOCK_ERR_NO_MEDIA && freshContentsMatch;
        (void)usb_storage::release(7);
        g_usbDevice.present = false;
        g_usbBot.present = false;
        g_usbPortConnected = false;
        g_usbConnectionChangePending = false;
        usb_check(block::device_count() == 0 &&
                  usb_storage::device_count() == 0,
                  "detach cleanup releases reusable block and USB registration slots");
    }
    usb_check(cyclesPassed && block::device_count() == 0 &&
              usb_storage::device_count() == 0 && vfs::mount_count() == 0,
              "25 repeated same-port replacement cycles leave no block, transport, or VFS registrations");
}
void run_usb_mass_storage_tests()
{
    FakeDisk fixture(512, 90000);
    set_mbr_signature(fixture);
    set_mbr_partition(fixture, 0, 0, 0x0C, 2048, 80000);
    uint8_t fixtureIndex = register_fake(fixture, true, true, true, false, 0, 0,
        block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT);
    storage::PartitionTableModel fixtureTable = {};
    storage::PartitionEntry fixturePartition = {};
    bool formattedFixture = fixtureIndex != 0xFF &&
        parse_first_partition(fixtureIndex, fixtureTable, fixturePartition);
    storage::Fat32FormatRequest formatRequest = {};
    storage::Fat32FormatResult formatResult = {};
    if (formattedFixture) {
        formatRequest = make_format_request(fixtureIndex, fixturePartition,
                                            "USBTEST", 0x11223344u);
        formattedFixture = storage::format_fat32_partition(formatRequest,
            formatResult) == storage::FAT32_FORMAT_SUCCESS;
    }
    const std::vector<uint8_t> fileBytes = []() {
        std::vector<uint8_t> result(701);
        for (size_t i = 0; i < result.size(); ++i)
            result[i] = static_cast<uint8_t>((i * 29u + 7u) & 0xFFu);
        return result;
    }();
    uint64_t fixtureRegistration = 0;
    if (fixtureIndex != 0xFF) {
        block::BlockDevice registered = {};
        if (block::copy_device(fixtureIndex, registered))
            fixtureRegistration = registered.registrationId;
    }
    const vfs::PartitionMountResult fixtureMount = formattedFixture
        ? vfs::mount_partition_detailed("/usb-fixture", fixtureIndex,
            fixturePartition.partitionNumber, fixtureRegistration,
            &fixturePartition)
        : vfs::PartitionMountResult{0xFF, vfs::PARTITION_MOUNT_DEVICE_UNAVAILABLE};
    const int32_t fixtureFileWrite = fixtureMount.error == vfs::PARTITION_MOUNT_OK
        ? vfs::create_file("/usb-fixture/readme.bin", fileBytes.data(),
                           static_cast<uint32_t>(fileBytes.size()))
        : vfs::VFS_ERR_IO;
    const vfs::Status fixtureUnmount = fixtureMount.error == vfs::PARTITION_MOUNT_OK
        ? vfs::unmount("/usb-fixture") : vfs::VFS_ERR_INVALID;
    usb_check(formattedFixture && fixtureMount.error == vfs::PARTITION_MOUNT_OK &&
              fixtureFileWrite == static_cast<int32_t>(fileBytes.size()) &&
              fixtureUnmount == vfs::VFS_OK,
              "create a disposable in-memory FAT32 USB fixture through the normal formatter and VFS");
    if (fixtureIndex != 0xFF) (void)unregister_fake(fixtureIndex, fixture);

    block::init();
    vfs::test_clear_mounts();
    fs_fat::init();
    setup_fake_usb_device(&fixture);
    usb_storage::init();
    const bool probed = usb_storage::probe(7);
    const uint8_t blockIndex = usb_registered_block_index();
    block::BlockDevice device = {};
    const bool descriptorValid = blockIndex != 0xFF &&
        block::copy_device(blockIndex, device);
    storage::DeviceCapabilities capabilities = {};
    const bool capabilitiesValid = descriptorValid &&
        storage::query_device_capabilities(blockIndex, capabilities);
    storage::TargetIdentity target = {};
    const bool identityCaptured = descriptorValid &&
        storage::capture_target_identity(blockIndex, target);
    usb_check(probed && descriptorValid && block::device_count() == 1 &&
              device.type == block::BDEV_USB_MASS && device.totalSectors == 90000 &&
              device.sectorSize == 512 && device.readFn && device.writeFn,
              "QEMU-proven USB writes are exposed through the common block callback");
    usb_check(probed && g_usbBot.lastOpcode ==
                  usb_storage::SCSI_SYNCHRONIZE_CACHE_10,
              "only a BOT/SCSI LUN 0 Mass Storage interface is probed and cache sync is issued");
    const usb_storage::StorageDevice* diagnosticTransport = descriptorValid
        ? usb_storage::get_device(device.driverIndex) : nullptr;
    usb_check(diagnosticTransport && diagnosticTransport->commandSequence != 0 &&
              diagnosticTransport->botDiagnostic.commandSequence ==
                  diagnosticTransport->commandSequence &&
              diagnosticTransport->botDiagnostic.opcode ==
                  usb_storage::SCSI_SYNCHRONIZE_CACHE_10 &&
              diagnosticTransport->botDiagnostic.cdbLength == 10 &&
              diagnosticTransport->botDiagnostic.direction == 0 &&
              diagnosticTransport->botDiagnostic.requestedBytes == 0 &&
              diagnosticTransport->botDiagnostic.cbwTag ==
                  diagnosticTransport->botDiagnostic.expectedCswTag &&
              diagnosticTransport->botDiagnostic.phase ==
                  usb::BOT_DIAG_PHASE_COMPLETE,
              "BOT command diagnostic records sequence, CDB, direction, length, tags, and completion phase");
    const uint64_t sequenceBeforeTUR = diagnosticTransport
        ? diagnosticTransport->commandSequence : 0;
    const usb::TransferStatus turStatus = diagnosticTransport
        ? usb_storage::test_unit_ready(device.driverIndex) : usb::XFER_ERROR;
    usb_check(turStatus == usb::XFER_SUCCESS && diagnosticTransport &&
              diagnosticTransport->commandSequence == sequenceBeforeTUR + 1,
              "BOT diagnostic command sequence advances independently for the next command");
    usb_check(descriptorValid && device.type == block::BDEV_USB_MASS &&
              device.name[0] == 'u',
              "shared registry classifies the transport as USB Mass Storage");
    usb_check(descriptorValid && device.totalSectors == 90000 &&
              device.sectorSize == 512,
              "READ CAPACITY(10) populates exact sector count and logical block size");
    usb_check(capabilitiesValid && capabilities.readable &&
              capabilities.writable && capabilities.removableKnown &&
              capabilities.removable && capabilities.usbIdentityValid &&
              capabilities.usbVendorId == 0x1234 &&
              capabilities.usbProductId == 0x5678 &&
              capabilities.usbPort == 1 && capabilities.usbInterface == 3 &&
              capabilities.usbLun == 0 && capabilities.controllerPciLocationValid &&
              capabilities.controllerPciDevice == 3 &&
              capabilities.logicalSectorSize == 512 &&
              capabilities.totalLogicalSectors == 90000 &&
              std::strstr(capabilities.model, "GUIDEX") != nullptr &&
              std::strcmp(capabilities.serial, "USB-SERIAL01") == 0,
              "SCSI identity, VID/PID, topology, LUN 0, geometry, and removable state are exposed");
    usb_check(capabilitiesValid && capabilities.removableKnown &&
              capabilities.removable,
              "SCSI INQUIRY RMB bit authoritatively identifies removable media");
    usb_check(capabilitiesValid &&
              std::strcmp(capabilities.serial, "USB-SERIAL01") == 0,
              "supported SCSI VPD page 0x80 contributes the media serial to shared identity");
    usb_check(capabilitiesValid && capabilities.usbIdentityValid &&
              capabilities.usbVendorId == 0x1234 &&
              capabilities.usbProductId == 0x5678,
              "VID and PID are retained as transport identity fields");
    usb_check(capabilitiesValid && capabilities.logicalSectorSize == 512 &&
              capabilities.totalLogicalSectors == 90000,
              "USB logical geometry is exposed through shared storage capabilities");
    usb_check(identityCaptured && target.registrationId != 0 &&
              target.usbIdentityValid && target.usbVendorId == 0x1234 &&
              target.usbProductId == 0x5678 && target.usbPort == 1 &&
              target.usbInterface == 3 && target.usbLun == 0,
              "USB target snapshots carry the exact registration incarnation and transport identity");

    alignas(4096) uint8_t sectorBuffer[4096] = {};
    const uint32_t reads10Before = g_usbBot.read10Commands;
    const block::Status mbrRead = block::read_sectors_checked(blockIndex, 0, 1,
        sectorBuffer, sizeof(sectorBuffer));
    const bool mbrSignatureRead = sectorBuffer[510] == 0x55 &&
                                  sectorBuffer[511] == 0xAA;
    const block::Status multiRead = block::read_sectors_checked(blockIndex, 0, 2,
        sectorBuffer, sizeof(sectorBuffer));
    const block::Status pastEnd = block::read_sectors_checked(blockIndex,
        device.totalSectors, 1, sectorBuffer, sizeof(sectorBuffer));
    const block::Status finalSectorRead = block::read_sectors_checked(blockIndex,
        device.totalSectors - 1, 1, sectorBuffer, sizeof(sectorBuffer));
    usb_check(mbrRead == block::BLOCK_OK && mbrSignatureRead &&
              multiRead == block::BLOCK_OK &&
              g_usbBot.read10Commands >= reads10Before + 2 &&
              pastEnd == block::BLOCK_ERR_INVALID,
              "READ(10) handles single and multi-sector requests and rejects the capacity boundary");
    usb_check(mbrRead == block::BLOCK_OK && multiRead == block::BLOCK_OK,
              "shared reads successfully execute single and multi-sector READ(10)");
    usb_check(g_usbBot.read10Commands >= reads10Before + 2,
              "multi-sector requests are sent through the READ(10) command path");
    usb_check(pastEnd == block::BLOCK_ERR_INVALID,
              "read beginning at total-sector count is rejected before transport I/O");
    usb_check(finalSectorRead == block::BLOCK_OK,
              "single-sector READ(10) at the final valid LBA succeeds");
    const uint32_t readCommandsBeforeInvalid = g_usbBot.read10Commands;
    const block::Status zeroCountRead = block::read_sectors_checked(blockIndex,
        0, 0, sectorBuffer, sizeof(sectorBuffer));
    const block::Status crossingEndRead = block::read_sectors_checked(blockIndex,
        device.totalSectors - 1, 2, sectorBuffer, sizeof(sectorBuffer));
    usb_check(zeroCountRead == block::BLOCK_ERR_INVALID &&
              crossingEndRead == block::BLOCK_ERR_INVALID &&
              readCommandsBeforeInvalid == g_usbBot.read10Commands,
              "zero-sector and capacity-crossing reads are rejected without USB commands");
    uint8_t finalSectorOriginal[512] = {};
    uint8_t sharedWritePattern[512] = {};
    uint8_t sharedWriteReadback[512] = {};
    std::memcpy(finalSectorOriginal, sectorBuffer, sizeof(finalSectorOriginal));
    for (size_t i = 0; i < sizeof(sharedWritePattern); ++i)
        sharedWritePattern[i] = static_cast<uint8_t>((i * 17u + 0x5Du) & 0xFFu);
    const uint32_t sharedWritesBefore = g_usbBot.write10Commands;
    const block::Status blockWriteStatus = block::write_sectors_checked(
        blockIndex, device.totalSectors - 1, 1, sharedWritePattern,
        sizeof(sharedWritePattern));
    const block::Status sharedWriteFlush = block::flush(blockIndex);
    const block::Status sharedWriteRead = block::read_sectors_checked(
        blockIndex, device.totalSectors - 1, 1, sharedWriteReadback,
        sizeof(sharedWriteReadback));
    const bool sharedWriteMatched = sharedWriteRead == block::BLOCK_OK &&
        std::memcmp(sharedWritePattern, sharedWriteReadback,
                    sizeof(sharedWritePattern)) == 0;
    const block::Status restoreSectorWrite = block::write_sectors_checked(
        blockIndex, device.totalSectors - 1, 1, finalSectorOriginal,
        sizeof(finalSectorOriginal));
    const block::Status restoreSectorFlush = block::flush(blockIndex);
    const block::Status restoreSectorRead = block::read_sectors_checked(
        blockIndex, device.totalSectors - 1, 1, sharedWriteReadback,
        sizeof(sharedWriteReadback));
    const bool restoredSector = restoreSectorRead == block::BLOCK_OK &&
        std::memcmp(finalSectorOriginal, sharedWriteReadback,
                    sizeof(finalSectorOriginal)) == 0;
    usb_check(device.writeFn && blockWriteStatus == block::BLOCK_OK &&
              sharedWriteFlush == block::BLOCK_OK && sharedWriteMatched &&
              restoreSectorWrite == block::BLOCK_OK &&
              restoreSectorFlush == block::BLOCK_OK && restoredSector &&
              g_usbBot.write10Commands >= sharedWritesBefore + 2,
              "common USB block writes complete, flush, read back, and restore an isolated final sector");

    storage::PartitionTableModel usbTable = {};
    const bool mbrParsed = storage::parse_partition_table(blockIndex, usbTable) &&
        usbTable.state == storage::DISK_STATE_VALID_MBR &&
        usbTable.partitionCount == 1;
    storage::PartitionEntry usbPartition = mbrParsed
        ? usbTable.partitions[0] : storage::PartitionEntry{};
    block::PartitionViewHandle externalView = {};
    block::BlockEndpoint externalEndpoint = {};
    block::PartitionIdentity externalIdentity = {};
    storage::SafetyRequest usbEligibilityRequest = { true, true, true, false };
    storage::SafetyValidation usbEligibility = {};
    const bool usbEligibleBeforeMount = identityCaptured &&
        storage::validate_destructive_target(target, usbEligibilityRequest,
                                             usbEligibility);
    usb_check(usbEligibleBeforeMount && usbEligibility.issues ==
                  storage::SAFETY_ISSUE_NONE &&
              usbEligibility.bootSafety ==
                  storage::BOOT_DEVICE_DEFINITELY_NOT_TARGET,
              "USB with proven non-boot PCI path, trusted flush, writable callback, valid table, and no mount is eligible through shared safety gates");
    const bool viewCreated = mbrParsed && block::create_partition_view(blockIndex,
        storage::PARTITION_SCHEME_MBR, usbPartition, externalView,
        externalEndpoint, &externalIdentity);
    const block::Status viewRead = viewCreated
        ? block::read_endpoint(externalEndpoint, 0, 1, sectorBuffer)
        : block::BLOCK_ERR_NO_MEDIA;
    const vfs::PartitionMountResult mountResult = mbrParsed
        ? vfs::mount_partition_detailed("/usb", blockIndex,
            usbPartition.partitionNumber, device.registrationId, &usbPartition)
        : vfs::PartitionMountResult{0xFF, vfs::PARTITION_MOUNT_TABLE_INVALID};
    uint8_t mountIndex = vfs::mount_index_for_path("/usb");
    const vfs::MountPoint* mount = vfs::get_mount_by_index(mountIndex);
    const vfs::HandleToken directory = vfs::opendir("/usb");
    bool rootEntryFound = false;
    if (directory != 0xFF) {
        vfs::DirEntry entry = {};
        while (vfs::readdir(directory, &entry))
            if (std::strcmp(entry.name, "README.BIN") == 0 ||
                std::strcmp(entry.name, "readme.bin") == 0)
                rootEntryFound = true;
        (void)vfs::closedir(directory);
    }
    const vfs::HandleToken fileHandle = vfs::open("/usb/readme.bin", vfs::OPEN_READ);
    std::vector<uint8_t> fileReadback(fileBytes.size());
    const int32_t fileRead = fileHandle == 0xFF ? vfs::VFS_ERR_IO
        : vfs::read(fileHandle, fileReadback.data(),
                    static_cast<uint32_t>(fileReadback.size()));
    const bool fileMatched = fileRead == static_cast<int32_t>(fileBytes.size()) &&
                             fileReadback == fileBytes;
    if (fileHandle != 0xFF) (void)vfs::close(fileHandle);
    const int32_t writableFileCreate = vfs::create_file("/usb/writable.bin",
        fileBytes.data(), static_cast<uint32_t>(fileBytes.size()));
    const vfs::HandleToken writableHandle = vfs::open("/usb/writable.bin", vfs::OPEN_READ);
    std::vector<uint8_t> writableReadback(fileBytes.size());
    const int32_t writableRead = writableHandle == 0xFF ? vfs::VFS_ERR_IO
        : vfs::read(writableHandle, writableReadback.data(),
                    static_cast<uint32_t>(writableReadback.size()));
    const vfs::Status explicitFileFlush = writableHandle == 0xFF
        ? vfs::VFS_ERR_INVALID : vfs::flush(writableHandle);
    const vfs::Status writableClose = writableHandle == 0xFF
        ? vfs::VFS_ERR_INVALID : vfs::close(writableHandle);
    const bool writableFileMatched =
        writableRead == static_cast<int32_t>(fileBytes.size()) &&
        writableReadback == fileBytes;
    const vfs::Status cleanUnmount = vfs::unmount("/usb");
    const vfs::PartitionMountResult cleanRemount =
        vfs::mount_partition_detailed("/usb-remounted", blockIndex,
            usbPartition.partitionNumber, device.registrationId, &usbPartition);
    const vfs::HandleToken remountedWritableHandle =
        cleanRemount.error == vfs::PARTITION_MOUNT_OK
            ? vfs::open("/usb-remounted/writable.bin", vfs::OPEN_READ) : 0xFF;
    std::vector<uint8_t> remountedWritableBytes(fileBytes.size());
    const int32_t remountedWritableRead = remountedWritableHandle == 0xFF
        ? vfs::VFS_ERR_IO
        : vfs::read(remountedWritableHandle, remountedWritableBytes.data(),
                    static_cast<uint32_t>(remountedWritableBytes.size()));
    if (remountedWritableHandle != 0xFF)
        (void)vfs::close(remountedWritableHandle);
    mountIndex = vfs::mount_index_for_path("/usb-remounted");
    mount = vfs::get_mount_by_index(mountIndex);
    usb_check(mbrParsed && viewCreated && viewRead == block::BLOCK_OK &&
              mountResult.error == vfs::PARTITION_MOUNT_OK && mount &&
              !mount->readOnly && rootEntryFound && fileMatched &&
              writableFileCreate == static_cast<int32_t>(fileBytes.size()) &&
              writableFileMatched && explicitFileFlush == vfs::VFS_OK &&
              writableClose == vfs::VFS_OK && cleanUnmount == vfs::VFS_OK &&
              cleanRemount.error == vfs::PARTITION_MOUNT_OK &&
              remountedWritableRead == static_cast<int32_t>(fileBytes.size()) &&
              remountedWritableBytes == fileBytes,
              "USB FAT32 mounts read/write, writes and reads a file, flushes, unmounts, remounts, and reads it again");
    usb_check(mbrParsed && usbTable.scheme == storage::PARTITION_SCHEME_MBR &&
              usbTable.partitionCount == 1,
              "shared MBR partition parsing succeeds over USB READ(10)");
    usb_check(viewCreated && externalIdentity.valid &&
              viewRead == block::BLOCK_OK,
              "shared partition view translates reads to the selected USB extent");
    usb_check(mountResult.error == vfs::PARTITION_MOUNT_OK && mount &&
              !mount->readOnly,
              "known USB write and Sync Cache contracts permit a normal read/write FAT32 mount");
    usb_check(directory != 0xFF && rootEntryFound,
              "VFS root enumeration finds the persisted USB FAT32 file");
    usb_check(fileMatched,
              "VFS reads deterministic file bytes from the USB FAT32 image");
    usb_check(writableFileCreate == static_cast<int32_t>(fileBytes.size()) &&
              writableFileMatched,
              "normal VFS creates a deterministic USB file and reads its exact bytes");
    usb_check(explicitFileFlush == vfs::VFS_OK &&
              cleanUnmount == vfs::VFS_OK &&
              cleanRemount.error == vfs::PARTITION_MOUNT_OK &&
              remountedWritableBytes == fileBytes,
              "USB file bytes survive a clean flush, unmount, and remount");
    const uint8_t* partitionTableBefore = fixture.bytes.data();
    const bool tableUnchanged = partitionTableBefore[446 + 4] == 0x0C &&
        partitionTableBefore[510] == 0x55 && partitionTableBefore[511] == 0xAA;
    usb_check(tableUnchanged,
              "read-only USB mount and file reads leave the MBR partition table unchanged");
    usb_check(tableUnchanged,
              "USB file reads preserve the parent partition-table signature and entry");

    usb_check(capabilities.persistence == storage::PERSISTENCE_FLUSH_REQUIRED &&
              capabilities.flushSupported && capabilities.flushSemanticsKnown &&
              capabilities.usbSyncCacheState == usb_storage::SYNC_CACHE_SUCCEEDED &&
              block::flush(blockIndex) == block::BLOCK_OK,
              "successful SYNCHRONIZE CACHE is recorded as supported and the shared flush succeeds");
    usb_check(capabilities.usbSyncCacheState ==
                  usb_storage::SYNC_CACHE_SUCCEEDED &&
              capabilities.flushSupported && capabilities.flushSemanticsKnown,
              "successful SCSI cache synchronization is distinguished from unknown durability");
    usb_check(block::flush(blockIndex) == block::BLOCK_OK,
              "shared block flush submits SYNCHRONIZE CACHE(10) successfully");
    storage::SafetyRequest destructiveRequest = {};
    destructiveRequest.requireWritable = true;
    destructiveRequest.requireDurableWrites = true;
    destructiveRequest.requireKnownPartitionState = true;
    storage::SafetyValidation destructiveValidation = {};
    const bool destructiveAllowed = identityCaptured &&
        storage::validate_destructive_target(target, destructiveRequest,
                                              destructiveValidation);
    usb_check(!destructiveAllowed &&
              (destructiveValidation.issues & storage::SAFETY_ISSUE_MOUNTED) != 0,
              "mounted USB volumes remain blocked from destructive Disk Manager operations");

    const uint64_t oldRegistration = device.registrationId;
    const block::Status disconnectedIo = block::read_endpoint(externalEndpoint,
        0, 1, sectorBuffer);
    const vfs::HandleToken openAtRemoval = vfs::open("/usb-remounted/readme.bin", vfs::OPEN_READ);
    (void)usb_storage::release(7);
    const block::Status afterReleaseIo = block::read_endpoint(externalEndpoint,
        0, 1, sectorBuffer);
    const size_t writesBeforeStaleView = fixture.writeLog.size();
    const block::Status afterReleaseWrite = block::write_endpoint(
        externalEndpoint, 0, 1, sharedWritePattern);
    const vfs::Status staleBacking = vfs::mount_backing_status(mountIndex);
    const bool oldIdentityStale = storage::revalidate_target_identity(target) !=
                                  storage::TARGET_VALID;
    const int32_t readAfterRemoval = openAtRemoval == 0xFF
        ? vfs::VFS_ERR_IO
        : vfs::read(openAtRemoval, sectorBuffer, sizeof(sectorBuffer));
    const vfs::Status busyStaleUnmount = vfs::unmount("/usb-remounted");
    const vfs::Status closeOpenAtRemoval = openAtRemoval == 0xFF
        ? vfs::VFS_ERR_INVALID : vfs::close(openAtRemoval);
    const vfs::Status staleUnmount = vfs::unmount("/usb-remounted");
    block::release_partition_view(externalView);
    usb_check(disconnectedIo == block::BLOCK_OK &&
              afterReleaseIo == block::BLOCK_ERR_NO_MEDIA &&
              afterReleaseWrite == block::BLOCK_ERR_NO_MEDIA &&
              fixture.writeLog.size() == writesBeforeStaleView && oldIdentityStale &&
              openAtRemoval != 0xFF &&
              readAfterRemoval == vfs::VFS_ERR_DEVICE_REMOVED &&
              busyStaleUnmount == vfs::VFS_ERR_BUSY &&
              closeOpenAtRemoval == vfs::VFS_ERR_DEVICE_REMOVED &&
              staleBacking == vfs::VFS_ERR_DEVICE_REMOVED &&
              staleUnmount == vfs::VFS_ERR_DEVICE_REMOVED &&
              block::device_count() == 0,
              "disconnect makes mounted and external views stale, fails old I/O, and allows safe cleanup");
    usb_check(afterReleaseIo == block::BLOCK_ERR_NO_MEDIA &&
              oldIdentityStale && block::device_count() == 0,
              "USB removal unregisters the exact shared registration and invalidates its target snapshot");
    usb_check(readAfterRemoval == vfs::VFS_ERR_DEVICE_REMOVED &&
              closeOpenAtRemoval == vfs::VFS_ERR_DEVICE_REMOVED,
              "open FAT file reads and close fail safely after physical removal");
    usb_check(busyStaleUnmount == vfs::VFS_ERR_BUSY &&
              staleUnmount == vfs::VFS_ERR_DEVICE_REMOVED &&
              vfs::mount_count() == 0,
              "stale mount remains protected by the open handle, then cleans up after close");

    setup_fake_usb_device(&fixture);
    usb_storage::init();
    const bool sameDeviceProbed = usb_storage::probe(7);
    const uint8_t sameDeviceIndex = usb_registered_block_index();
    block::BlockDevice sameDevice = {};
    const bool sameCopied = sameDeviceIndex != 0xFF &&
        block::copy_device(sameDeviceIndex, sameDevice);
    storage::TargetIdentity sameIdentity = {};
    const bool sameIdentityCaptured = sameCopied &&
        storage::capture_target_identity(sameDeviceIndex, sameIdentity);
    fixture.readLog.clear();
    const block::Status staleViewAfterReinsert = block::read_endpoint(
        externalEndpoint, 0, 1, sectorBuffer);
    const size_t writesBeforeReinsertedStaleView = fixture.writeLog.size();
    const block::Status staleWriteAfterReinsert = block::write_endpoint(
        externalEndpoint, 0, 1, sharedWritePattern);
    const size_t replacementWritesThroughOldView = fixture.writeLog.size() -
        writesBeforeReinsertedStaleView;
    const size_t replacementReadsThroughOldView = fixture.readLog.size();
    const vfs::PartitionMountResult remount = sameCopied
        ? vfs::mount_partition_detailed("/usb-reinserted", sameDeviceIndex,
            usbPartition.partitionNumber, sameDevice.registrationId,
            &usbPartition)
        : vfs::PartitionMountResult{0xFF, vfs::PARTITION_MOUNT_DEVICE_UNAVAILABLE};
    const vfs::HandleToken reinsertedHandle = remount.error == vfs::PARTITION_MOUNT_OK
        ? vfs::open("/usb-reinserted/readme.bin", vfs::OPEN_READ) : 0xFF;
    std::vector<uint8_t> reinsertedBytes(fileBytes.size());
    const int32_t reinsertedRead = reinsertedHandle == 0xFF ? vfs::VFS_ERR_IO
        : vfs::read(reinsertedHandle, reinsertedBytes.data(),
                    static_cast<uint32_t>(reinsertedBytes.size()));
    if (reinsertedHandle != 0xFF) (void)vfs::close(reinsertedHandle);
    const vfs::HandleToken reinsertedWritableHandle =
        remount.error == vfs::PARTITION_MOUNT_OK
            ? vfs::open("/usb-reinserted/writable.bin", vfs::OPEN_READ) : 0xFF;
    std::vector<uint8_t> reinsertedWritableBytes(fileBytes.size());
    const int32_t reinsertedWritableRead = reinsertedWritableHandle == 0xFF
        ? vfs::VFS_ERR_IO
        : vfs::read(reinsertedWritableHandle, reinsertedWritableBytes.data(),
                    static_cast<uint32_t>(reinsertedWritableBytes.size()));
    if (reinsertedWritableHandle != 0xFF)
        (void)vfs::close(reinsertedWritableHandle);
    const vfs::Status reinsertUnmount = remount.error == vfs::PARTITION_MOUNT_OK
        ? vfs::unmount("/usb-reinserted") : vfs::VFS_ERR_INVALID;
    usb_check(sameDeviceProbed && sameIdentityCaptured &&
              sameDevice.registrationId != oldRegistration &&
              storage::revalidate_target_identity(target) != storage::TARGET_VALID &&
              staleViewAfterReinsert == block::BLOCK_ERR_NO_MEDIA &&
              staleWriteAfterReinsert == block::BLOCK_ERR_NO_MEDIA &&
              replacementWritesThroughOldView == 0 &&
              replacementReadsThroughOldView == 0 &&
              remount.error == vfs::PARTITION_MOUNT_OK &&
              reinsertedRead == static_cast<int32_t>(fileBytes.size()) &&
              reinsertedBytes == fileBytes &&
              reinsertedWritableRead == static_cast<int32_t>(fileBytes.size()) &&
              reinsertedWritableBytes == fileBytes &&
              reinsertUnmount == vfs::VFS_OK,
              "same-media reinsertion receives a new registration and a fresh FAT mount reads persisted data");
    usb_check(sameDevice.registrationId != oldRegistration &&
              storage::revalidate_target_identity(target) != storage::TARGET_VALID &&
              staleViewAfterReinsert == block::BLOCK_ERR_NO_MEDIA &&
              staleWriteAfterReinsert == block::BLOCK_ERR_NO_MEDIA &&
              replacementWritesThroughOldView == 0 &&
              replacementReadsThroughOldView == 0,
              "same-port reinsertion gets a fresh incarnation without reviving old identity");
    usb_check(reinsertedRead == static_cast<int32_t>(fileBytes.size()) &&
              reinsertedBytes == fileBytes && reinsertUnmount == vfs::VFS_OK,
              "fresh mount after reinsertion reads the existing FAT32 file and unmounts cleanly");
    (void)usb_storage::release(7);

    FakeDisk replacement(512, 90000);
    replacement.bytes.assign(fixture.bytes.begin(), fixture.bytes.end());
    setup_fake_usb_device(&replacement, 0xABCD, 0x1020);
    const bool replacementProbed = usb_storage::probe(7);
    const uint8_t replacementIndex = usb_registered_block_index();
    block::BlockDevice replacementDevice = {};
    const bool replacementCopied = replacementIndex != 0xFF &&
        block::copy_device(replacementIndex, replacementDevice);
    storage::TargetIdentity replacementIdentity = {};
    const bool replacementIdentityCaptured = replacementCopied &&
        storage::capture_target_identity(replacementIndex, replacementIdentity);
    usb_check(replacementProbed && replacementIdentityCaptured &&
              replacementIndex == sameDeviceIndex &&
              replacementDevice.registrationId != sameDevice.registrationId &&
              replacementIdentity.usbVendorId == 0xABCD &&
              replacementIdentity.usbProductId == 0x1020 &&
              storage::revalidate_target_identity(sameIdentity) !=
                  storage::TARGET_VALID,
              "different media in the same USB port receives independent identity and cannot inherit a stale target");
    usb_check(replacementIdentity.usbVendorId == 0xABCD &&
              replacementIdentity.usbProductId == 0x1020 &&
              replacementIndex == sameDeviceIndex &&
              replacementDevice.registrationId != sameDevice.registrationId,
              "replacement media in the reused USB address/port gets independent VID/PID and generation");
    (void)usb_storage::release(7);

    // Unsupported and failed cache flushes remain distinct diagnostics and
    // never turn the read-only device into a destructive-operation target.
    setup_fake_usb_device(&fixture);
    g_usbBot.syncCacheSupported = false;
    usb_storage::init();
    const bool unsupportedProbed = usb_storage::probe(7);
    uint8_t unsupportedIndex = usb_registered_block_index();
    storage::DeviceCapabilities unsupportedCaps = {};
    storage::TargetIdentity unsupportedTarget = {};
    const bool unsupportedRead = unsupportedIndex != 0xFF &&
        storage::query_device_capabilities(unsupportedIndex, unsupportedCaps) &&
        storage::capture_target_identity(unsupportedIndex, unsupportedTarget);
    block::TransportIoDiagnostic unsupportedDiagnostic = {};
    block::BlockDevice unsupportedBlock = {};
    const bool unsupportedCopied = unsupportedIndex != 0xFF &&
        block::copy_device(unsupportedIndex, unsupportedBlock);
    if (unsupportedCopied && unsupportedBlock.getIoDiagnosticFn)
        (void)unsupportedBlock.getIoDiagnosticFn(unsupportedBlock.driverIndex,
                                                unsupportedDiagnostic);
    destructiveValidation = {};
    const bool unsupportedEligible = unsupportedRead &&
        storage::validate_destructive_target(unsupportedTarget,
            destructiveRequest, destructiveValidation);
    usb_check(unsupportedProbed && unsupportedRead &&
              unsupportedCaps.persistence == storage::PERSISTENCE_UNKNOWN &&
              unsupportedCaps.writable && unsupportedBlock.writeFn &&
              !unsupportedCaps.flushSupported &&
              unsupportedCaps.usbSyncCacheState ==
                  usb_storage::SYNC_CACHE_UNSUPPORTED &&
              unsupportedDiagnostic.usbSyncCacheState ==
                  usb_storage::SYNC_CACHE_UNSUPPORTED &&
              !unsupportedEligible &&
              (destructiveValidation.issues &
                  storage::SAFETY_ISSUE_DURABILITY_UNKNOWN) != 0,
              "illegal-request SYNCHRONIZE CACHE is distinct from success and blocks durability eligibility");
    usb_check(unsupportedCaps.usbSyncCacheState ==
                  usb_storage::SYNC_CACHE_UNSUPPORTED &&
              unsupportedCaps.persistence == storage::PERSISTENCE_UNKNOWN,
              "unsupported SYNCHRONIZE CACHE never promotes unknown persistence to durable");
    usb_check(!unsupportedEligible &&
              (destructiveValidation.issues &
                  storage::SAFETY_ISSUE_DURABILITY_UNKNOWN) != 0,
              "unknown USB durability blocks shared destructive-operation preflight");
    storage::PartitionTableModel unsupportedTable = {};
    const bool unsupportedParsed = storage::parse_partition_table(
        unsupportedIndex, unsupportedTable) &&
        unsupportedTable.state == storage::DISK_STATE_VALID_MBR;
    const vfs::PartitionMountResult unsupportedMount = unsupportedParsed
        ? vfs::mount_partition_detailed("/usb-unknown-flush", unsupportedIndex,
            unsupportedTable.partitions[0].partitionNumber)
        : vfs::PartitionMountResult{0xFF, vfs::PARTITION_MOUNT_TABLE_INVALID};
    const vfs::MountPoint* unsupportedMountPoint =
        vfs::get_mount_by_index(unsupportedMount.mountIndex);
    const bool unsupportedMountReadOnly =
        unsupportedMountPoint && unsupportedMountPoint->readOnly;
    const int32_t unsupportedMountWrite =
        unsupportedMount.error == vfs::PARTITION_MOUNT_OK
            ? vfs::create_file("/usb-unknown-flush/blocked.bin",
                fileBytes.data(), static_cast<uint32_t>(fileBytes.size()))
            : vfs::VFS_ERR_IO;
    const vfs::Status unsupportedUnmount =
        unsupportedMount.error == vfs::PARTITION_MOUNT_OK
            ? vfs::unmount("/usb-unknown-flush") : vfs::VFS_ERR_INVALID;
    usb_check(unsupportedCaps.writable && unsupportedBlock.writeFn &&
              unsupportedMount.error == vfs::PARTITION_MOUNT_OK &&
              unsupportedMountReadOnly &&
              unsupportedMountWrite == vfs::VFS_ERR_READ_ONLY &&
              unsupportedUnmount == vfs::VFS_OK,
              "unknown USB cache persistence leaves block writes available but VFS read-only and destructive work blocked");
    (void)usb_storage::release(7);

    setup_fake_usb_device(&fixture);
    g_usbBot.syncCacheFailure = true;
    usb_storage::init();
    const bool failedFlushProbed = usb_storage::probe(7);
    const uint8_t failedFlushIndex = usb_registered_block_index();
    storage::DeviceCapabilities failedFlushCaps = {};
    const bool failedFlushCapsValid = failedFlushIndex != 0xFF &&
        storage::query_device_capabilities(failedFlushIndex, failedFlushCaps);
    usb_check(failedFlushProbed && failedFlushCapsValid &&
              failedFlushCaps.usbSyncCacheState == usb_storage::SYNC_CACHE_FAILED &&
              failedFlushCaps.persistence == storage::PERSISTENCE_UNKNOWN &&
              !failedFlushCaps.flushSupported,
              "SYNCHRONIZE CACHE transport/device failure remains distinct from unsupported");
    usb_check(failedFlushCapsValid &&
              failedFlushCaps.usbSyncCacheState == usb_storage::SYNC_CACHE_FAILED &&
              failedFlushCaps.persistence == storage::PERSISTENCE_UNKNOWN,
              "failed cache synchronization remains distinct from both success and unsupported");
    (void)usb_storage::release(7);

    // Sense translation and BOT failures exercise the common block status
    // path without any physical USB device or host disk access.
    setup_fake_usb_device(&fixture);
    usb_storage::init();
    (void)usb_storage::probe(7);
    uint8_t errorIndex = usb_registered_block_index();
    g_usbBot.failOpcode = usb_storage::SCSI_READ_10;
    g_usbBot.failSenseKey = 0x02; g_usbBot.failSenseAsc = 0x3A;
    block::Status noMediaStatus = block::read_sectors(errorIndex, 50, 1,
                                                       sectorBuffer);
    setup_fake_usb_device(&fixture);
    usb_storage::init();
    const bool reattachedForNotReady = usb_storage::probe(7);
    errorIndex = usb_registered_block_index();
    g_usbBot.failOpcode = usb_storage::SCSI_READ_10;
    g_usbBot.failSenseKey = 0x02; g_usbBot.failSenseAsc = 0x04;
    block::Status notReadyStatus = block::read_sectors(errorIndex, 50, 1,
                                                        sectorBuffer);
    setup_fake_usb_device(&fixture);
    usb_storage::init();
    const bool reattachedForUnsupported = usb_storage::probe(7);
    errorIndex = usb_registered_block_index();
    g_usbBot.failOpcode = usb_storage::SCSI_READ_10;
    g_usbBot.failSenseKey = 0x05; g_usbBot.failSenseAsc = 0x20;
    block::Status unsupportedStatus = block::read_sectors(errorIndex, 50, 1,
                                                           sectorBuffer);
    usb_check(noMediaStatus == block::BLOCK_ERR_NO_MEDIA &&
              reattachedForNotReady && reattachedForUnsupported &&
              notReadyStatus == block::BLOCK_ERR_NOT_READY &&
              unsupportedStatus == block::BLOCK_ERR_UNSUPPORTED,
              "REQUEST SENSE maps no-media, not-ready, and illegal-request conditions into shared statuses");
    usb_check(noMediaStatus == block::BLOCK_ERR_NO_MEDIA,
              "sense key NOT READY with ASC medium-not-present maps to NO_MEDIA");
    usb_check(notReadyStatus == block::BLOCK_ERR_NOT_READY,
              "sense key NOT READY maps to NOT_READY when media is present but unready");
    usb_check(unsupportedStatus == block::BLOCK_ERR_UNSUPPORTED,
              "sense key ILLEGAL REQUEST maps to UNSUPPORTED");

    const uint32_t recoveryBefore = g_usbBot.resetCommands;
    g_usbBot.failNextCbw = true;
    const block::Status cbwFailure = block::read_sectors(errorIndex, 50, 1,
                                                          sectorBuffer);
    const bool cbwRecovered = g_usbBot.resetCommands > recoveryBefore &&
                              g_usbBot.clearHaltCommands >= 2;
    g_usbBot.failNextDataIn = true;
    const block::Status dataInFailure = block::read_sectors(errorIndex, 50, 1,
                                                             sectorBuffer);
    g_usbBot.failNextCsw = true;
    const block::Status cswReadFailure = block::read_sectors(errorIndex, 50, 1,
                                                              sectorBuffer);
    g_usbBot.corruptNextCsw = 1;
    const block::Status badSignature = block::read_sectors(errorIndex, 50, 1,
                                                            sectorBuffer);
    g_usbBot.corruptNextCsw = 2;
    const block::Status wrongTag = block::read_sectors(errorIndex, 50, 1,
                                                        sectorBuffer);
    usb_check(cbwFailure == block::BLOCK_ERR_TIMEOUT && cbwRecovered &&
              dataInFailure == block::BLOCK_ERR_TIMEOUT &&
              cswReadFailure == block::BLOCK_ERR_TIMEOUT &&
              badSignature == block::BLOCK_ERR_IO &&
              wrongTag == block::BLOCK_ERR_IO,
              "CBW, data IN, CSW, invalid signature, and wrong-tag faults recover or fail with bounded status");
    usb_check(cbwFailure == block::BLOCK_ERR_TIMEOUT && cbwRecovered,
              "failed CBW submission runs BOT reset and clears both bulk endpoint halts");
    usb_check(dataInFailure == block::BLOCK_ERR_TIMEOUT,
              "bulk data IN timeout propagates through the shared block status");
    usb_check(cswReadFailure == block::BLOCK_ERR_TIMEOUT,
              "CSW read timeout propagates through the shared block status");
    usb_check(badSignature == block::BLOCK_ERR_IO &&
              wrongTag == block::BLOCK_ERR_IO,
              "invalid CSW signature and command tag are rejected");

    g_usbBot.failNextDataOut = true;
    const usb::TransferStatus dataOutFailure = usb_storage::write_sectors(
        device.driverIndex, fixture.sectorCount - 1, 1, sectorBuffer);
    g_usbBot.failNextDataOut = false;
    const usb::TransferStatus privateWriteSuccess = usb_storage::write_sectors(
        device.driverIndex, fixture.sectorCount - 1, 1, sectorBuffer);
    const uint32_t writeCommandsBeforeInvalid = g_usbBot.write10Commands;
    const usb::TransferStatus writePastEnd = usb_storage::write_sectors(
        device.driverIndex, fixture.sectorCount, 1, sectorBuffer);
    const usb::TransferStatus zeroCountWrite = usb_storage::write_sectors(
        device.driverIndex, 10, 0, sectorBuffer);
    const bool write10Encoded =
        g_usbBot.lastWriteCommand[0] == usb_storage::SCSI_WRITE_10 &&
        g_usbBot.lastWriteCommandLength == 10 &&
        usb_be32(g_usbBot.lastWriteCommand + 2) == fixture.sectorCount - 1 &&
        g_usbBot.lastWriteCommand[7] == 0 &&
        g_usbBot.lastWriteCommand[8] == 1 &&
        g_usbBot.lastCbwFlags == 0x00 &&
        g_usbBot.lastCbwTransferLength == 512 &&
        g_usbBot.lastCbwCommandLength == 10;
    usb_check(dataOutFailure == usb::XFER_TIMEOUT &&
              privateWriteSuccess == usb::XFER_SUCCESS &&
              writePastEnd == usb::XFER_ERROR &&
              zeroCountWrite == usb::XFER_ERROR &&
              g_usbBot.write10Commands == writeCommandsBeforeInvalid,
              "private BOT WRITE(10) rejects zero and capacity-crossing requests before another CBW");
    usb_check(write10Encoded,
              "WRITE(10) encodes LBA/count big-endian with a ten-byte CDB and DATA-OUT CBW");
    usb_check(dataOutFailure == usb::XFER_TIMEOUT,
              "bulk data OUT timeout is propagated without claiming write success");
    usb_check(privateWriteSuccess == usb::XFER_SUCCESS &&
              g_usbBot.write10Commands >= 2,
              "private command seam verifies a bounded WRITE(10) after the shared gate is enabled");
    usb_check(writePastEnd == usb::XFER_ERROR,
              "WRITE(10) request beyond capacity is rejected before transport submission");
    g_usbBot.failOpcode = usb_storage::SCSI_WRITE_10;
    g_usbBot.failSenseKey = 0x03;
    g_usbBot.failSenseAsc = 0x11;
    const usb::TransferStatus writeCommandFailure = usb_storage::write_sectors(
        device.driverIndex, fixture.sectorCount - 1, 1, sectorBuffer);
    const usb_storage::StorageDevice* afterWriteFailure =
        usb_storage::get_device(device.driverIndex);
    usb_check(writeCommandFailure == usb::XFER_STALL && afterWriteFailure &&
              afterWriteFailure->lastSenseValid &&
              (afterWriteFailure->lastSense.senseKey & 0x0F) == 0x03,
              "failed WRITE(10) captures SCSI medium-error sense without reporting success");
    (void)usb_storage::synchronize_cache(device.driverIndex);

    // A write-protected mode page is recognized before any WRITE(10) is sent.
    (void)usb_storage::release(7);
    setup_fake_usb_device(&fixture);
    g_usbBot.writeProtected = true;
    usb_storage::init();
    (void)usb_storage::probe(7);
    const usb_storage::StorageDevice* protectedDevice = nullptr;
    for (uint8_t i = 0; i < usb_storage::MAX_STORAGE_DEVICES; ++i)
        if ((protectedDevice = usb_storage::get_device(i)) != nullptr) break;
    const uint32_t protectedWriteCount = g_usbBot.write10Commands;
    // Storage slot is the driver's index; for a fresh registry it is zero.
    const usb::TransferStatus protectedWriteBySlot = usb_storage::write_sectors(
        0, 10, 1, sectorBuffer);
    const uint8_t protectedBlockIndex = usb_registered_block_index();
    block::BlockDevice protectedBlock = {};
    const bool protectedBlockCopied = protectedBlockIndex != 0xFF &&
        block::copy_device(protectedBlockIndex, protectedBlock);
    const block::Status protectedSharedWrite = protectedBlockCopied
        ? block::write_sectors_checked(protectedBlockIndex, 10, 1,
              sectorBuffer, 512) : block::BLOCK_ERR_NO_MEDIA;
    usb_check(protectedDevice && protectedWriteBySlot == usb::XFER_READ_ONLY &&
              protectedBlockCopied && !protectedBlock.writeFn &&
              protectedSharedWrite == block::BLOCK_ERR_UNSUPPORTED &&
              g_usbBot.write10Commands == protectedWriteCount,
              "SCSI MODE SENSE write protection withholds the shared callback and issues no WRITE(10)");
    usb_check(protectedDevice && protectedWriteBySlot == usb::XFER_READ_ONLY &&
              g_usbBot.write10Commands == protectedWriteCount,
              "write-protected media issues no WRITE(10) command");
    (void)protectedDevice;
    (void)usb_storage::release(7);

    // USB GPT capacity and wide-LBA paths use READ CAPACITY(16)/READ(16).
    FakeDisk gptDisk(512, 10000);
    build_empty_gpt(gptDisk);
    setup_fake_usb_device(&gptDisk);
    usb_storage::init();
    const bool gptProbed = usb_storage::probe(7);
    const uint8_t gptIndex = usb_registered_block_index();
    storage::PartitionTableModel gptTable = {};
    const bool gptParsed = gptIndex != 0xFF &&
        storage::parse_partition_table(gptIndex, gptTable) &&
        gptTable.state == storage::DISK_STATE_VALID_GPT &&
        gptTable.partitionCount == 0;
    usb_check(gptProbed && gptParsed,
              "shared GPT primary and backup parsing works over USB READ(10)");
    usb_check(gptParsed && gptTable.primaryGptValid && gptTable.backupGptValid &&
              gptTable.gptCopiesAgree,
              "USB-backed GPT validates both primary and backup metadata copies");
    (void)usb_storage::release(7);

    setup_fake_usb_device(nullptr);
    g_usbBot.capacitySectors = 0x100000002ull;
    g_usbBot.blockSize = 512;
    g_usbBot.syntheticLargeMedia = true;
    usb_storage::init();
    const bool largeProbed = usb_storage::probe(7);
    const uint8_t largeIndex = usb_registered_block_index();
    const uint32_t read16Before = g_usbBot.read16Commands;
    const usb::TransferStatus highRead = largeProbed
        ? usb_storage::read_sectors(
            block::get_device(largeIndex)->driverIndex,
            0x100000000ull, 1, sectorBuffer)
        : usb::XFER_ERROR;
    const uint32_t write16Before = g_usbBot.write16Commands;
    const usb::TransferStatus highWrite = largeProbed
        ? usb_storage::write_sectors(
            block::get_device(largeIndex)->driverIndex,
            0x100000000ull, 1, sectorBuffer)
        : usb::XFER_ERROR;
    const bool write16Encoded = highWrite == usb::XFER_SUCCESS &&
        g_usbBot.write16Commands == write16Before + 1 &&
        g_usbBot.lastWriteCommand[0] == usb_storage::SCSI_WRITE_16 &&
        g_usbBot.lastWriteCommandLength == 16 &&
        usb_be64(g_usbBot.lastWriteCommand + 2) == 0x100000000ull &&
        usb_be32(g_usbBot.lastWriteCommand + 10) == 1 &&
        g_usbBot.lastCbwFlags == 0x00 &&
        g_usbBot.lastCbwTransferLength == 512 &&
        g_usbBot.lastCbwCommandLength == 16;
    usb_check(largeProbed && largeIndex != 0xFF &&
              block::get_device(largeIndex)->totalSectors == 0x100000002ull &&
              highRead == usb::XFER_SUCCESS && highWrite == usb::XFER_SUCCESS &&
              g_usbBot.read16Commands > read16Before && write16Encoded,
              "READ/WRITE(16) encode high LBAs and transfer lengths without truncation on synthetic media");
    usb_check(largeProbed && largeIndex != 0xFF &&
              block::get_device(largeIndex)->totalSectors == 0x100000002ull,
              "READ CAPACITY(16) exposes a truthful multi-terabyte sector count");
    usb_check(highRead == usb::XFER_SUCCESS &&
              g_usbBot.read16Commands > read16Before,
              "high LBA is transferred with READ(16) rather than truncated READ(10)");
    (void)usb_storage::release(7);

    FakeDisk badGeometry(512, 10);
    setup_fake_usb_device(&badGeometry);
    g_usbBot.blockSize = 8192;
    usb_storage::init();
    const bool invalidSectorSizeRejected = !usb_storage::probe(7) &&
        usb_registered_block_index() == 0xFF;
    setup_fake_usb_device(&badGeometry);
    g_usbBot.capacitySectors = UINT64_MAX;
    g_usbBot.blockSize = 512;
    usb_storage::init();
    const bool capacityOverflowRejected = !usb_storage::probe(7) &&
        usb_registered_block_index() == 0xFF;
    usb_check(invalidSectorSizeRejected && capacityOverflowRejected,
              "invalid sector size and total-capacity multiplication overflow prevent registration");
    usb_check(invalidSectorSizeRejected,
              "zero/out-of-range logical block size cannot register a USB disk");
    usb_check(capacityOverflowRejected,
              "capacity byte multiplication overflow cannot register a USB disk");
    (void)usb_storage::release(7);

    FakeDisk fourKnDisk(4096, 64);
    setup_fake_usb_device(&fourKnDisk);
    usb_storage::init();
    const bool fourKnProbed = usb_storage::probe(7);
    const uint8_t fourKnIndex = usb_registered_block_index();
    block::BlockDevice fourKnDevice = {};
    const bool fourKnCopied = fourKnIndex != 0xFF &&
        block::copy_device(fourKnIndex, fourKnDevice);
    const block::Status fourKnRead = fourKnCopied
        ? block::read_sectors_checked(fourKnIndex, 0, 1, sectorBuffer, 4096)
        : block::BLOCK_ERR_NO_MEDIA;
    usb_check(fourKnProbed && fourKnCopied &&
              fourKnDevice.sectorSize == 4096 &&
              fourKnDevice.totalSectors == 64 &&
              fourKnRead == block::BLOCK_OK,
              "USB READ CAPACITY(10) preserves 4Kn logical geometry and reads one full logical block");
    usb_check(fourKnCopied && fourKnDevice.sectorSize == 4096 &&
              fourKnDevice.totalSectors == 64,
              "USB geometry does not assume 512-byte sectors");
    (void)usb_storage::release(7);

    FakeDisk capacityFailureDisk(512, 1000);
    setup_fake_usb_device(&capacityFailureDisk);
    g_usbBot.failOpcode = usb_storage::SCSI_READ_CAPACITY_10;
    g_usbBot.failSenseKey = 0x05;
    g_usbBot.failSenseAsc = 0x20;
    usb_storage::init();
    const bool capacityFailureRejected = !usb_storage::probe(7) &&
        usb_registered_block_index() == 0xFF;
    usb_check(capacityFailureRejected,
              "failed READ CAPACITY(10) prevents block registration");
    (void)usb_storage::release(7);

    setup_fake_usb_device(&fixture);
    usb_storage::init();
    const bool senseFailureProbed = usb_storage::probe(7);
    const uint8_t senseFailureIndex = usb_registered_block_index();
    g_usbBot.failOpcode = usb_storage::SCSI_READ_10;
    g_usbBot.failSenseKey = 0x03;
    g_usbBot.failSenseAsc = 0x11;
    g_usbBot.failRequestSense = true;
    const block::Status senseFailureStatus = senseFailureProbed
        ? block::read_sectors(senseFailureIndex, 50, 1, sectorBuffer)
        : block::BLOCK_ERR_NO_MEDIA;
    usb_check(senseFailureProbed && senseFailureStatus == block::BLOCK_ERR_IO,
              "REQUEST SENSE failure degrades to IO without stale sense translation");
    (void)usb_storage::release(7);

    setup_fake_usb_device(&fixture);
    usb_storage::init();
    const bool unplugProbed = usb_storage::probe(7);
    const uint8_t unplugIndex = usb_registered_block_index();
    g_usbBot.disconnectDuringData = true;
    const block::Status unplugStatus = unplugProbed
        ? block::read_sectors(unplugIndex, 50, 1, sectorBuffer)
        : block::BLOCK_ERR_NO_MEDIA;
    usb_check(unplugProbed && unplugStatus == block::BLOCK_ERR_NO_MEDIA &&
              !g_usbDevice.present && block::get_device(unplugIndex) == nullptr,
              "device disappearance mid-data command fails safely and unregisters the shared incarnation");
    (void)usb_storage::release(7);

    setup_fake_usb_device(&fixture);
    usb_storage::init();
    const bool resetFailureProbed = usb_storage::probe(7);
    const uint8_t resetFailureIndex = usb_registered_block_index();
    g_usbBot.failNextCbw = true;
    g_usbBot.failResetNext = true;
    const block::Status resetFailureStatus = resetFailureProbed
        ? block::read_sectors(resetFailureIndex, 50, 1, sectorBuffer)
        : block::BLOCK_ERR_NO_MEDIA;
    usb_check(resetFailureProbed && resetFailureStatus == block::BLOCK_ERR_TIMEOUT &&
              usb_storage::get_device(0) &&
              usb_storage::get_device(0)->transportFaulted &&
              block::get_device(resetFailureIndex) == nullptr,
              "failed BOT reset recovery faults and unregisters the USB transport");
    (void)usb_storage::release(7);

    // Full attach/parse/mount/read/unmount/remove churn is isolated to the
    // in-memory BOT fake and exercises slot and mount lifetime repeatedly.
    bool stressPassed = true;
    uint64_t previousRegistration = 0;
    for (uint32_t cycle = 0; cycle < 100; ++cycle) {
        setup_fake_usb_device(&fixture);
        usb_storage::init();
        if (!usb_storage::probe(7)) { stressPassed = false; break; }
        const uint8_t index = usb_registered_block_index();
        block::BlockDevice current = {};
        storage::PartitionTableModel table = {};
        if (index == 0xFF || !block::copy_device(index, current) ||
            current.registrationId <= previousRegistration ||
            !storage::parse_partition_table(index, table) ||
            table.partitionCount != 1) {
            stressPassed = false;
            break;
        }
        previousRegistration = current.registrationId;
        const vfs::PartitionMountResult stressMount =
            vfs::mount_partition_detailed("/usb-stress", index,
                table.partitions[0].partitionNumber, current.registrationId,
                &table.partitions[0]);
        vfs::HandleToken handle = stressMount.error == vfs::PARTITION_MOUNT_OK
            ? vfs::open("/usb-stress/readme.bin", vfs::OPEN_READ) : 0xFF;
        std::vector<uint8_t> readback(fileBytes.size());
        const int32_t amount = handle == 0xFF ? vfs::VFS_ERR_IO
            : vfs::read(handle, readback.data(),
                        static_cast<uint32_t>(readback.size()));
        const vfs::Status closeStatus = handle == 0xFF ? vfs::VFS_ERR_INVALID
                                                       : vfs::close(handle);
        const vfs::Status unmountStatus = vfs::unmount("/usb-stress");
        if (stressMount.error != vfs::PARTITION_MOUNT_OK ||
            amount != static_cast<int32_t>(fileBytes.size()) ||
            readback != fileBytes || closeStatus != vfs::VFS_OK ||
            unmountStatus != vfs::VFS_OK || vfs::mount_count() != 0) {
            stressPassed = false;
            break;
        }
        usb_storage::release(7);
        if (block::device_count() != 0) { stressPassed = false; break; }
    }
    usb_check(stressPassed && block::device_count() == 0 &&
              usb_storage::device_count() == 0,
              "100 fake USB attach/register/parse/mount/read/unmount/remove cycles leak no storage registrations");
    usb_check(stressPassed && block::device_count() == 0 &&
              usb_storage::device_count() == 0 && vfs::mount_count() == 0,
              "100-cycle fake USB lifecycle leaves no block, transport, or mount registrations");
    usb_check(stressPassed,
              "all automated USB media came from the in-memory BOT fixture; no physical device was accessed");
    run_usb_write_failure_tests();
    run_usb_hotplug_identity_tests();
    (void)usb_storage::release(7);
    g_usbBot.present = false;
    g_usbDevice.present = false;
    vfs::test_clear_mounts();
    block::init();
}

} // namespace

namespace kernel { namespace usb {
static BotDiagnosticContext g_botDiagnosticContext = {};
static bool g_botDiagnosticActive = false;

void set_bot_diagnostic_context(const BotDiagnosticContext* context)
{
    g_botDiagnosticActive = context != nullptr;
    g_botDiagnosticContext = context ? *context : BotDiagnosticContext{};
}

bool get_bot_diagnostic_context(BotDiagnosticContext* context)
{
    if (!context || !g_botDiagnosticActive) return false;
    *context = g_botDiagnosticContext;
    return true;
}

const Device* get_device(uint8_t address)
{
    return g_usbDevice.present && g_usbDevice.address == address
        ? &g_usbDevice : nullptr;
}

bool device_online(uint8_t address)
{
    return get_device(address) != nullptr && g_usbPortConnected &&
        !g_usbConnectionChangePending;
}
TransferStatus control_transfer(uint8_t address, const SetupPacket* setup,
                                void*, uint16_t)
{
    if (!get_device(address) || !setup) return XFER_CANCELLED;
    if (setup->bmRequestType == 0x21 && setup->bRequest == 0xFF) {
        ++g_usbBot.resetCommands;
        if (g_usbBot.failResetNext) {
            g_usbBot.failResetNext = false;
            return XFER_TIMEOUT;
        }
        g_usbBot.commandActive = false;
        return XFER_SUCCESS;
    }
    if (setup->bmRequestType == 0x02 && setup->bRequest == REQ_CLEAR_FEATURE) {
        ++g_usbBot.clearHaltCommands;
        return XFER_SUCCESS;
    }
    return XFER_NOT_SUPPORTED;
}

namespace hci {
TransferStatus bulk_transfer(uint8_t address, uint8_t endpoint, void* data,
                             uint16_t length, uint16_t* transferred)
{
    return fake_usb_bulk_transfer(address, endpoint, data, length, transferred);
}
} // namespace hci
}} // namespace kernel::usb

static void run_ahci_logic_tests()
{
    using namespace kernel::ahci::logic;

    check(is_ahci_pci(0x01u, 0x06u, 0x01u),
          "AHCI PCI class tuple is recognized");
    check(!is_ahci_pci(0x01u, 0x01u, 0x8Au) &&
          !is_ahci_pci(0x01u, 0x06u, 0x00u),
          "IDE and vendor-specific SATA PCI functions are not claimed as AHCI");
    uint64_t abar = 0;
    check(parse_abar_bar5(0xFEBF0000u, abar) && abar == 0xFEBF0000ULL,
          "AHCI BAR5 32-bit memory address is decoded");
    check(!parse_abar_bar5(0x00000001u, abar) && abar == 0,
          "AHCI BAR5 rejects I/O BARs");
    check(!parse_abar_bar5(0x00000004u, abar),
          "AHCI BAR5 rejects unsupported 64-bit BAR encoding");
    check(!parse_abar_bar5(0x00000008u, abar),
          "AHCI BAR5 rejects below-1-MiB memory encoding");
    check(!parse_abar_bar5(0xFFFFFFFFu, abar),
          "AHCI BAR5 rejects an all-ones unassigned value");

    check(classify_port(false, 0x103u, 0x101u) == PORT_NOT_IMPLEMENTED,
          "AHCI port PI bit gates port classification");
    check(classify_port(true, 0, 0x101u) == PORT_NO_DEVICE,
          "AHCI DET zero reports no device");
    check(classify_port(true, 1u, 0x101u) == PORT_LINK_ERROR,
          "AHCI DET one reports an incomplete link");
    check(classify_port(true, 0x103u, 0x101u) == PORT_SATA_DISK,
          "AHCI active IPM and ATA signature select SATA disk");
    check(classify_port(true, 0x103u, 0xEB140101u) == PORT_SATAPI,
          "AHCI ATAPI signature remains outside the SATA block profile");
    check(classify_port(true, 0x103u, 0xC33C0101u) == PORT_SEMB &&
          classify_port(true, 0x103u, 0x96690101u) == PORT_MULTIPLIER,
          "AHCI enclosure and multiplier signatures are excluded");
    check(classify_port(true, 0x203u, 0x101u) == PORT_POWERED_DOWN,
          "AHCI non-active IPM is rejected");
    check(classify_port(true, 2u, 0x101u) == PORT_LINK_INACTIVE,
          "AHCI unsupported DET state is inactive");
    check(classify_port(true, 0x103u, 0x12345678u) == PORT_UNSUPPORTED_SIGNATURE,
          "AHCI unknown signature is not treated as a disk");

    uint32_t bit = 0;
    check(slot_bit(0, 1, bit) && bit == 1u,
          "AHCI slot zero maps to command issue bit zero");
    check(slot_bit(31, 32, bit) && bit == 0x80000000u,
          "AHCI last command slot avoids signed shift overflow");
    check(!slot_bit(32, 33, bit) && bit == 0,
          "AHCI slot numbers outside the CI bitmap are rejected");
    check(slot_is_free(0, 0, 32, 31) &&
          !slot_is_free(0x80000000u, 0, 32, 31) &&
          !slot_is_free(0, 0x80000000u, 32, 31),
          "AHCI slot availability checks both CI and SACT");
    check(command_header_flags(false) == 5u &&
          command_header_flags(true) == 0x45u,
          "AHCI command header encodes CFL and write direction");

    Fis fis = {};
    check(build_identify_fis(fis) && fis.bytes[0] == 0x27u &&
          fis.bytes[1] == 0x80u && fis.bytes[2] == 0xECu,
          "AHCI IDENTIFY uses a register host-to-device FIS");
    check(build_flush_fis(fis, true, false) && fis.bytes[2] == 0xE7u &&
          fis.bytes[7] == 0x40u,
          "AHCI cache flush command uses FLUSH CACHE when only that is supported");
    check(build_flush_fis(fis, false, true) && fis.bytes[2] == 0xEAu,
          "AHCI cache flush command prefers FLUSH CACHE EXT");
    check(!build_flush_fis(fis, false, false),
          "AHCI cache flush is unavailable when IDENTIFY advertises neither command");
    check(build_data_fis(fis, 0x123456789ABCu, 0x1234u,
                         0x200000000000ULL, true, false) &&
          fis.bytes[2] == 0x25u && fis.bytes[4] == 0xBCu &&
          fis.bytes[5] == 0x9Au && fis.bytes[6] == 0x78u &&
          fis.bytes[7] == 0x40u && fis.bytes[8] == 0x56u &&
          fis.bytes[9] == 0x34u && fis.bytes[10] == 0x12u &&
          fis.bytes[12] == 0x34u && fis.bytes[13] == 0x12u,
          "AHCI LBA48 read FIS encodes six LBA bytes and sector count");
    check(build_data_fis(fis, 0x0A0BCDEFu, 256u, 0x10000000ULL,
                         false, true) && fis.bytes[2] == 0xCAu &&
          fis.bytes[7] == 0x4Au && fis.bytes[12] == 0,
          "AHCI LBA28 write FIS encodes high nibble and 256-sector sentinel");
    check(!build_data_fis(fis, 0, 0, 1000, true, false) &&
          !build_data_fis(fis, 99, 2, 100, true, false) &&
          !build_data_fis(fis, 1ULL << 48, 1, UINT64_MAX, true, false),
          "AHCI data FIS rejects empty, out-of-range, and over-width requests");
    check(!build_data_fis(fis, 1ULL << 28, 1, UINT64_MAX, false, false) &&
          !build_data_fis(fis, 0, 257, 1000, false, false),
          "AHCI LBA28 requests enforce address and count limits");

    Prdt prdt = {};
    check(build_prdt(0x123456789ULL, 512u, true, prdt) &&
          prdt.addressLow == 0x23456789u && prdt.addressHigh == 1u &&
          prdt.reserved == 0 && prdt.byteCountAndInterrupt == 0x800001FFu,
          "AHCI PRDT encodes 64-bit address, DBC-minus-one, and IOC");
    check(build_prdt(0xFFFFFF00ULL, 512u, false, prdt) == false,
          "AHCI PRDT rejects a 32-bit DMA range crossing 4 GiB");
    check(!build_prdt(0x1000u, 0, true, prdt) &&
          !build_prdt(0x1000u, 0x400001u, true, prdt),
          "AHCI PRDT rejects empty and over-4-MiB entries");
    check(!build_prdt(UINT64_MAX - 1u, 4u, true, prdt),
          "AHCI PRDT rejects address arithmetic overflow");

    check(!has_fatal_port_error(0, 0, 0) &&
          has_fatal_port_error(1u << 30, 0, 0) &&
          has_fatal_port_error(0, 1u, 0) &&
          has_fatal_port_error(0, 0, 1u),
          "AHCI fatal interrupt, SATA error, and task-file error are detected");
    check(command_result(false, false, 0, 0, 0, 0, 0, false, false) ==
              block::BLOCK_ERR_NOT_READY,
          "AHCI command result rejects commands that were not issued");
    check(command_result(true, true, 0, 0, 0, 0, 512, false, false) ==
              block::BLOCK_ERR_TIMEOUT &&
          command_result(true, true, 0, 0, 0, 0, 512, true, false) ==
              block::BLOCK_ERR_WRITE_UNCERTAIN,
          "AHCI busy command maps reads to timeout and writes to uncertain");
    check(command_result(true, false, 0, 0, 1u, 0, 512, false, false) ==
              block::BLOCK_ERR_IO &&
          command_result(true, false, 0, 0, 1u, 0, 512, true, false) ==
              block::BLOCK_ERR_WRITE_UNCERTAIN,
          "AHCI task-file errors preserve write uncertainty");
    check(command_result(true, false, 0, 0, 0, 0, 0, false, true) ==
              block::BLOCK_OK &&
          command_result(true, false, 0, 0, 1u, 0, 0, false, true) ==
              block::BLOCK_ERR_DURABILITY_UNVERIFIED &&
          command_result(true, false, 0, 0, 0, 0, 0, false, false) ==
              block::BLOCK_OK,
          "AHCI flush success and uncertain durability are distinguished");
    check(command_result(true, false, 0, 0, 0, 511, 512, false, false) ==
              block::BLOCK_ERR_IO &&
          command_result(true, false, 0, 0, 0, 511, 512, true, false) ==
              block::BLOCK_ERR_WRITE_UNCERTAIN,
          "AHCI short PRDBC is a read error or uncertain write");
}

static void run_uhci_transfer_logic_tests()
{
    using namespace kernel::arch::amd64::uhci;
    using namespace kernel::usb;

    check(sizeof(TransferDescriptor) == 16, "UHCI TD occupies four dwords");
    check(alignof(TransferDescriptor) == 16, "UHCI TD alignment is 16 bytes");
    check(offsetof(TransferDescriptor, status) == 4, "UHCI TD status offset");
    check(offsetof(TransferDescriptor, token) == 8, "UHCI TD token offset");
    check(offsetof(TransferDescriptor, buffer) == 12, "UHCI TD buffer offset");
    check(sizeof(QueueHead) == 16, "UHCI QH occupies four dwords");
    check(alignof(QueueHead) == 16, "UHCI QH alignment is 16 bytes");

    uint32_t dma = 0;
    check(virtual_to_dma(0x100000ULL, 0xFFFFFULL, dma) && dma == 0xFFFFFu,
          "UHCI DMA preserves low identity addresses");
    check(virtual_to_dma(0x220000ULL, 0x100000ULL, dma) && dma == 0x220000u,
          "UHCI DMA maps the kernel load base");
    check(virtual_to_dma(0x220000ULL, 0x123456ULL, dma) && dma == 0x243456u,
          "UHCI DMA applies the kernel physical offset");
    check(!virtual_to_dma(UINT64_MAX - 0x100ULL, 0x100101ULL, dma),
          "UHCI DMA rejects physical addition overflow");
    check(!virtual_to_dma(0x100000000ULL, 0x100000ULL, dma),
          "UHCI DMA rejects addresses above 32 bits");

    check(frame_list_qh_link(0x12345000u) == 0x12345002u,
          "UHCI frame-list QH link sets the QH type bit");
    check(td_depth_link(0x12345010u) == 0x12345014u,
          "UHCI TD link selects depth-first traversal");
    const uint32_t setupToken = make_token(0x2D, 5, 0, 0, 8);
    check((setupToken & 0xFFu) == 0x2Du, "UHCI token encodes PID");
    check(((setupToken >> 8) & 0x7Fu) == 5u, "UHCI token encodes device address");
    check(((setupToken >> 15) & 0x0Fu) == 0u, "UHCI token encodes endpoint");
    check(((setupToken >> 19) & 1u) == 0u, "UHCI token encodes DATA0 toggle");
    check(((setupToken >> 21) & 0x7FFu) == 7u,
          "UHCI token encodes maximum length minus one");
    const uint32_t inToken = make_token(0x69, 127, 15, 1, 64);
    check((inToken & 0xFFu) == 0x69u && ((inToken >> 8) & 0x7Fu) == 127u,
          "UHCI IN token encodes PID and masked device address");
    check(((inToken >> 15) & 0x0Fu) == 15u && ((inToken >> 19) & 1u) == 1u,
          "UHCI token encodes endpoint and DATA1 toggle");
    check(((inToken >> 21) & 0x7FFu) == 63u,
          "UHCI token encodes a 64-byte packet length");
    const uint32_t cswInToken = make_token(0x69, 2, 1, 1, 13);
    check((cswInToken & 0xFFu) == 0x69u &&
          ((cswInToken >> 15) & 0x0Fu) == 1u &&
          ((cswInToken >> 19) & 1u) == 1u &&
          ((cswInToken >> 21) & 0x7FFu) == 12u,
          "UHCI CSW IN TD carries endpoint, current toggle, and exact 13-byte length");
    check(((make_token(0xE1, 1, 2, 0, 0) >> 21) & 0x7FFu) == 0x7FFu,
          "UHCI zero-length token uses the no-data length encoding");

    check((initial_active_status() & TD_ACTIVE) != 0,
          "UHCI initialized TD is active");
    check((initial_active_status() & TD_ERROR_COUNT) == TD_ERROR_COUNT,
          "UHCI initialized TD has three hardware retries");
    check((initial_active_status() & TD_INITIAL_ACTUAL_LENGTH) == 0x7FFu,
          "UHCI initialized TD has the required actual-length sentinel");
    check((initial_active_status(true) & TD_SHORT_PACKET_DETECT) != 0,
          "UHCI IN TD enables short-packet termination");
    check((initial_active_status(false) & TD_SHORT_PACKET_DETECT) == 0,
          "UHCI OUT TD leaves short-packet detection disabled");
    volatile TransferDescriptor descriptor = {};
    prepare_descriptor(&descriptor, 0x1004u, setupToken, 0x2000u);
    check(descriptor.status == 0,
          "UHCI descriptor preparation keeps controller status inactive");
    check(descriptor.link == 0x1004u && descriptor.token == setupToken &&
          descriptor.buffer == 0x2000u,
          "UHCI descriptor preparation publishes link token and buffer");
    descriptor.status = initial_active_status();
    check((descriptor.status & TD_ACTIVE) != 0,
          "UHCI TD is activated after descriptor fields are prepared");
    prepare_descriptor(&descriptor, 0x3004u, inToken, 0x4000u);
    check(descriptor.status == 0 && descriptor.link == 0x3004u,
          "UHCI descriptor reuse clears the previous completion status");
    check(descriptor.token == inToken && descriptor.buffer == 0x4000u,
          "UHCI descriptor reuse replaces token and DMA buffer");

    check(decode_actual_length(0x7FFu) == 0,
          "UHCI actual-length sentinel decodes to zero bytes");
    check(decode_actual_length(0u) == 1,
          "UHCI actual-length field decodes a one-byte transfer");
    check(decode_actual_length(7u) == 8,
          "UHCI actual-length field decodes an eight-byte transfer");
    check(decode_actual_length(12u) == 13,
          "UHCI actual-length field decodes the exact 13-byte BOT CSW");
    check(decode_actual_length(63u) == 64,
          "UHCI actual-length field decodes a full packet");
    check(decode_actual_length(2046u) == 2047,
          "UHCI actual-length field decodes its maximum byte count");

    const uint32_t cswStatus = TD_SHORT_PACKET_DETECT | 12u;
    check(decode_max_length(cswInToken) == 13u &&
          decode_actual_length(cswStatus) == 13u &&
          !short_packet(cswStatus, 13u) && 64u > decode_max_length(cswInToken),
          "13-byte successful CSW is complete when endpoint max packet is larger");

    uint8_t cswBuffer[13];
    std::fill(cswBuffer, cswBuffer + sizeof(cswBuffer), CSW_DMA_SENTINEL);
    check(classify_csw_buffer(cswBuffer, sizeof(cswBuffer), 0u,
              CSW_DMA_SENTINEL, 0x12345678u) ==
              CSW_BUFFER_UNTOUCHED_SENTINEL,
          "CSW DMA classifier recognizes an untouched sentinel buffer");
    cswBuffer[0] = 0x55u;
    check(classify_csw_buffer(cswBuffer, sizeof(cswBuffer), 1u,
              CSW_DMA_SENTINEL, 0x12345678u) ==
              CSW_BUFFER_PARTIALLY_CHANGED,
          "CSW DMA classifier recognizes partial buffer changes");
    const uint32_t cswSignature = 0x53425355u;
    for (uint8_t i = 0; i < 4; ++i) {
        cswBuffer[i] = static_cast<uint8_t>(cswSignature >> (i * 8));
        cswBuffer[4 + i] = static_cast<uint8_t>(0x12345678u >> (i * 8));
    }
    check(classify_csw_buffer(cswBuffer, sizeof(cswBuffer), 8u,
              CSW_DMA_SENTINEL, 0x12345678u) ==
              CSW_BUFFER_PARTIALLY_CHANGED,
          "expected signature and tag remain partial without all 13 bytes");
    for (uint8_t i = 8; i < 12; ++i) cswBuffer[i] = 0;
    cswBuffer[12] = 0;
    check(classify_csw_buffer(cswBuffer, sizeof(cswBuffer), 13u,
              CSW_DMA_SENTINEL, 0x12345678u) ==
              CSW_BUFFER_COMPLETE_EXPECTED_CSW,
          "CSW DMA classifier recognizes a complete expected CSW");
    std::fill(cswBuffer, cswBuffer + sizeof(cswBuffer), 0x5Au);
    check(classify_csw_buffer(cswBuffer, sizeof(cswBuffer), 13u,
              CSW_DMA_SENTINEL, 0x12345678u) ==
              CSW_BUFFER_UNRELATED_BYTES,
          "CSW DMA classifier separates unrelated bytes from a valid CSW");

    SampleHistory history = {};
    clear_history(history);
    record_distinct(history, 1u);
    record_distinct(history, 1u);
    for (uint32_t i = 2; i <= 20; ++i) record_distinct(history, i);
    check(history.count == 16u && history_value(history, 0) == 5u &&
          history_value(history, 15) == 20u,
          "UHCI diagnostic ring retains the last 16 distinct samples");

    check(elapsed_frames(10, 10) == 0,
          "UHCI frame counter has zero elapsed frames at the start");
    check(elapsed_frames(10, 17) == 7,
          "UHCI frame counter measures ordinary progress");
    check(elapsed_frames(2046, 3) == 5,
          "UHCI frame counter handles 11-bit wraparound");
    check(!frame_deadline_expired(2046, 3, 6),
          "UHCI frame deadline stays open before the threshold across wrap");
    check(frame_deadline_expired(2046, 4, 6),
          "UHCI frame deadline expires at the threshold across wrap");

    check(observe(TD_ACTIVE, 0x1000u, 0x1000u, 0x1004u, 0) ==
          OBSERVATION_PENDING, "UHCI active TD with unchanged QH is pending");
    check(observe(0, 0x1004u, 0x1000u, 0x1004u, 0) ==
          OBSERVATION_SUCCESS, "UHCI inactive TD with no error succeeded");
    check(observe(TD_SHORT_PACKET_DETECT | 12u, 0, 0, 0, 0) ==
          OBSERVATION_SUCCESS,
          "UHCI completed 13-byte short CSW remains a successful TD");
    check(observe(TD_STALLED, 0, 0, 0, 0) == OBSERVATION_STALL,
          "UHCI stalled condition is classified");
    check(observe(TD_DATA_BUFFER_ERROR, 0, 0, 0, 0) ==
          OBSERVATION_DATA_BUFFER_ERROR, "UHCI data-buffer error is classified");
    check(observe(TD_BABBLE, 0, 0, 0, 0) == OBSERVATION_BABBLE,
          "UHCI babble condition is classified");
    check(observe(TD_NAK, 0, 0, 0, 0) == OBSERVATION_NAK,
          "UHCI NAK condition is classified");
    check(observe(TD_CRC_TIMEOUT, 0, 0, 0, 0) == OBSERVATION_CRC_TIMEOUT,
          "UHCI CRC timeout is classified");
    check(observe(TD_BITSTUFF, 0, 0, 0, 0) == OBSERVATION_BITSTUFF,
          "UHCI bit-stuff condition is classified");
    check(observe(TD_ACTIVE, 0x2004u, 0x1000u, 0x2004u, 0) ==
          OBSERVATION_QH_ADVANCED_ACTIVE,
          "UHCI QH advance with an active TD is detected as inconsistent");
    check(observe(TD_ACTIVE, 0x1000u, 0x1000u, 0x1004u,
                  STS_HOST_SYSTEM_ERROR) == OBSERVATION_CONTROLLER_ERROR,
          "UHCI host system error is classified");
    check(observe(TD_ACTIVE, 0x1000u, 0x1000u, 0x1004u,
                  STS_HOST_PROCESS_ERROR) == OBSERVATION_CONTROLLER_ERROR,
          "UHCI host process error is classified");
    check(observe(TD_ACTIVE, 0x1000u, 0x1000u, 0x1004u, STS_HALTED) ==
          OBSERVATION_CONTROLLER_ERROR, "UHCI halted controller is classified");

    uint8_t write10[10] = {0x2A, 0, 0x12, 0x34, 0x56, 0x78,
                           0, 0, 7, 0};
    BotWriteCommandContext writeContext = {};
    check(decode_write_command(write10, sizeof(write10), writeContext),
          "BOT diagnostic metadata recognizes WRITE(10)");
    check(writeContext.lba == 0x12345678u,
          "WRITE(10) diagnostic decodes the exact big-endian LBA");
    check(writeContext.blockCount == 7u,
          "WRITE(10) diagnostic decodes the exact block count");
    uint32_t expectedBytes = 0;
    check(expected_block_bytes(writeContext.blockCount, 512u, expectedBytes),
          "BOT diagnostic computes expected WRITE(10) bytes");
    check(expectedBytes == 7u * 512u,
          "WRITE(10) expected bytes equal block count times sector size");
    uint8_t read10[10] = {0x28, 0, 0x12, 0x34, 0x56, 0x78,
                          0, 0, 7, 0};
    BotWriteCommandContext readContext = {};
    check(decode_read_command(read10, sizeof(read10), readContext) &&
          readContext.lba == 0x12345678u && readContext.blockCount == 7u,
          "BOT diagnostic decodes READ(10) LBA and block count");
    check(exact_block_data_phase(3584u, 3584u, 0u) &&
          !exact_block_data_phase(3584u, 3072u, 512u) &&
          !exact_block_data_phase(3584u, 3584u, 1u),
          "BOT full-block reads reject short data or nonzero residue");
    check(expectedBytes == 3584u && bulk_td_count(expectedBytes, 64u) == 56u,
          "seven-sector WRITE(10) accounts for every 64-byte TD");
    check(bulk_td_count(64u, 64u) == 1u,
          "single-packet OUT stage uses one TD");
    check(bulk_td_count(512u, 64u) == 8u,
          "one-sector OUT stage uses eight 64-byte TDs");
    check(bulk_td_count(2u * 512u, 64u) == 16u,
          "two-sector OUT stage accounts for sixteen TDs");
    check(bulk_td_count(128u * 512u, 64u) == 1024u,
          "128-sector OUT stage accounts for 1024 TD packets");
    uint32_t packetBytes = 0;
    bool packetAccounting = true;
    for (uint8_t packet = 0; packet < 8u; ++packet) {
        uint32_t nextBytes = 0;
        packetAccounting = packetAccounting &&
            accumulate_completed_packet_bytes(packetBytes, 64u, 64u,
                                               nextBytes);
        packetBytes = nextBytes;
    }
    check(packetAccounting && packetBytes == 512u,
          "multi-TD OUT byte accumulation sums all eight actual packets");
    uint32_t shortPacketBytes = 0;
    check(accumulate_completed_packet_bytes(64u, 64u, 17u,
              shortPacketBytes) && shortPacketBytes == 81u,
          "multi-TD accounting sums an actual short packet exactly once");
    check(!accumulate_completed_packet_bytes(0u, 64u, 65u, packetBytes),
          "multi-TD accounting rejects actual bytes beyond the TD request");
    check(bulk_td_count(0u, 64u) == 0u && bulk_td_count(512u, 0u) == 0u,
          "BOT TD accounting rejects empty transfers and zero max packet");
    check(!expected_block_bytes(0u, 512u, expectedBytes),
          "BOT byte accounting rejects a zero block count");
    check(!expected_block_bytes(UINT32_MAX, 4096u, expectedBytes),
          "BOT byte accounting rejects multiplication overflow");
    check(expected_block_bytes(128u, 512u, expectedBytes) &&
          expectedBytes == 65536u,
          "128-sector WRITE(10) accounts for the exact 64 KiB data phase");
    check(decode_write_command(write10, 9u, writeContext) == false,
          "BOT diagnostic rejects a truncated WRITE(10) CDB");
    uint8_t emptyWrite10[10] = {0x2A, 0, 0, 0, 0, 1, 0, 0, 0, 0};
    check(!decode_write_command(emptyWrite10, sizeof(emptyWrite10), writeContext),
          "BOT diagnostic rejects zero-block WRITE(10)");
    uint8_t write16[16] = {0x8A, 0, 0, 0, 0, 0, 0, 0, 0, 9,
                           0, 0, 0, 2, 0, 0};
    check(decode_write_command(write16, sizeof(write16), writeContext),
          "BOT diagnostic metadata recognizes WRITE(16)");
    check(writeContext.lba == 9u && writeContext.blockCount == 2u,
          "WRITE(16) diagnostic decodes LBA and block count");
    check(!decode_write_command(write16, 15u, writeContext),
          "BOT diagnostic rejects a truncated WRITE(16) CDB");
    check(toggle_after_completed_packets(0u, 1u) == 1u &&
          toggle_after_completed_packets(1u, 1u) == 0u,
          "USB endpoint toggle advances only for one completed packet");
    check(toggle_after_completed_packets(1u, 8u) == 1u,
          "eight successful OUT packets preserve DATA1 parity");
    check(toggle_after_completed_packets(0u, 56u) == 0u,
          "seven-sector OUT toggle follows actual completed packet parity");
    check(toggle_after_completed_packets(0u, 1024u) == 0u,
          "128-sector OUT toggle follows all completed packet parity");
    check(toggle_after_completed_packets(1u, 0u) == 1u,
          "NAK or error without a completed packet leaves toggle unchanged");

    BotDiagnosticRing diagnosticRing = {};
    clear_bot_diagnostic_ring(diagnosticRing);
    BotDiagnosticRecord diagnostic = {};
    diagnostic.commandSequence = 0x1BCu;
    diagnostic.incarnation = 7u;
    diagnostic.lba = 0x12345678u;
    diagnostic.cbwTag = 0x1BCu;
    diagnostic.blockCount = 1u;
    diagnostic.transferLength = 512u;
    diagnostic.qhPhysical = 0x3BF60690u;
    diagnostic.qhElement = 0x3BF606A0u;
    diagnostic.tdPhysical = 0x3BF606A0u;
    diagnostic.tdStatus = TD_ACTIVE;
    diagnostic.tdToken = cswInToken;
    diagnostic.tdLink = 1u;
    diagnostic.tdBufferPhysical = 0x3BF60000u;
    diagnostic.frameNumber = 0x123u;
    diagnostic.opcode = 0x2Au;
    diagnostic.phase = BOT_DIAG_PHASE_CSW;
    diagnostic.endpoint = 0x81u;
    diagnostic.direction = 0u;
    diagnostic.toggle = 1u;
    const uint64_t firstDiagnosticSequence =
        record_bot_diagnostic(diagnosticRing, diagnostic);
    check(firstDiagnosticSequence == 1u,
          "BOT diagnostic ring starts with sequence one");
    check(record_bot_diagnostic(diagnosticRing, diagnostic) == 2u,
          "BOT diagnostic sequence increases monotonically");
    check(diagnosticRing.count == 2u,
          "BOT diagnostic ring records each state transition");
    const BotDiagnosticRecord& diagnosticRead =
        bot_diagnostic_at(diagnosticRing, 0u);
    check(diagnosticRead.commandSequence == 0x1BCu &&
          diagnosticRead.incarnation == 7u &&
          diagnosticRead.cbwTag == 0x1BCu,
          "BOT diagnostic ring retains command identity and incarnation");
    check(diagnosticRead.opcode == 0x2Au && diagnosticRead.lba == 0x12345678u &&
          diagnosticRead.blockCount == 1u,
          "BOT diagnostic ring retains WRITE(10) parameters");
    check(diagnosticRead.phase == BOT_DIAG_PHASE_CSW &&
          diagnosticRead.endpoint == 0x81u && diagnosticRead.direction == 0u,
          "BOT diagnostic ring retains phase, endpoint, and direction");
    check(diagnosticRead.transferLength == 512u &&
          diagnosticRead.toggle == 1u && diagnosticRead.frameNumber == 0x123u,
          "BOT diagnostic ring retains transfer length, toggle, and FRNUM");
    check(diagnosticRead.qhPhysical == 0x3BF60690u &&
          diagnosticRead.qhElement == 0x3BF606A0u,
          "BOT diagnostic ring retains QH identity and element");
    check(diagnosticRead.tdPhysical == 0x3BF606A0u &&
          diagnosticRead.tdStatus == TD_ACTIVE &&
          diagnosticRead.tdToken == cswInToken &&
          diagnosticRead.tdLink == 1u &&
          diagnosticRead.tdBufferPhysical == 0x3BF60000u,
          "BOT diagnostic ring retains complete TD state");
    for (uint32_t i = 0; i < BOT_DIAGNOSTIC_RING_CAPACITY + 5u; ++i) {
        diagnostic.commandSequence = i;
        record_bot_diagnostic(diagnosticRing, diagnostic);
    }
    check(diagnosticRing.count == BOT_DIAGNOSTIC_RING_CAPACITY,
          "BOT diagnostic ring remains bounded at 64 transitions");
    check(bot_diagnostic_at(diagnosticRing, 0u).diagnosticSequence == 8u &&
          bot_diagnostic_at(diagnosticRing,
              BOT_DIAGNOSTIC_RING_CAPACITY - 1u).diagnosticSequence == 71u,
          "BOT diagnostic ring wrap retains newest transitions in order");

    BotCommandHistory commandHistory = {};
    clear_bot_command_history(commandHistory);
    BotCommandHistoryRecord commandRecord = {};
    commandRecord.commandSequence = 0x1BCu;
    commandRecord.incarnation = 7u;
    commandRecord.lba = 0x12345678u;
    commandRecord.blockRegistrationId = 0xABCDEFu;
    commandRecord.cbwTag = 0x1BCu;
    commandRecord.expectedCswTag = 0x1BCu;
    commandRecord.blockCount = 1u;
    commandRecord.logicalBlockSize = 512u;
    commandRecord.expectedBytes = 512u;
    commandRecord.actualBytes = 512u;
    commandRecord.dataOutTdCount = 8u;
    commandRecord.firstDataOutTd = 0x1000u;
    commandRecord.lastDataOutTd = 0x1070u;
    commandRecord.cswTd = 0x2000u;
    commandRecord.opcode = 0x2Au;
    commandRecord.cdbLength = 10u;
    commandRecord.direction = 0u;
    commandRecord.result = BOT_COMMAND_PENDING;
    commandRecord.dataOutStartToggle = 1u;
    commandRecord.dataOutFinalToggle = 1u;
    commandRecord.expectedCswToggle = 1u;
    BotCommandHistoryRecord* storedCommand =
        record_bot_command(commandHistory, commandRecord);
    check(commandHistory.count == 1u && storedCommand != nullptr,
          "BOT command history accepts the active command");
    check(find_bot_command(commandHistory, 0x1BCu) == storedCommand,
          "BOT command history locates an entry by diagnostic sequence");
    check(storedCommand->lba == 0x12345678u &&
          storedCommand->blockCount == 1u &&
          storedCommand->logicalBlockSize == 512u,
          "BOT command history retains exact WRITE(10) LBA and geometry");
    check(storedCommand->cbwTag == 0x1BCu &&
          storedCommand->expectedCswTag == 0x1BCu &&
          storedCommand->blockRegistrationId == 0xABCDEFu,
          "BOT command history retains tag and registration identity");
    check(storedCommand->expectedBytes == storedCommand->actualBytes &&
          storedCommand->actualBytes == 512u,
          "BOT command history distinguishes expected and actual data bytes");
    check(storedCommand->dataOutTdCount == 8u &&
          storedCommand->firstDataOutTd == 0x1000u &&
          storedCommand->lastDataOutTd == 0x1070u,
          "BOT command history retains the first and last data TD");
    check(storedCommand->dataOutStartToggle == 1u &&
          storedCommand->dataOutFinalToggle == 1u &&
          storedCommand->expectedCswToggle == 1u,
          "BOT command history retains OUT and expected CSW toggles");
    check(storedCommand->result == BOT_COMMAND_PENDING,
          "BOT command history records an in-flight command state");
    storedCommand->result = BOT_COMMAND_CSW_TIMEOUT;
    storedCommand->cswTd = 0x3BF606A0u;
    storedCommand->cswSubmitFrame = 0x18Eu;
    check(find_bot_command(commandHistory, 0x1BCu)->result ==
              BOT_COMMAND_CSW_TIMEOUT,
          "BOT command history updates failure classification in place");
    check(find_bot_command(commandHistory, 0x1BCu)->cswTd == 0x3BF606A0u &&
          find_bot_command(commandHistory, 0x1BCu)->cswSubmitFrame == 0x18Eu,
          "BOT command history retains CSW descriptor and frame timing");
    for (uint64_t i = 0; i < BOT_COMMAND_HISTORY_CAPACITY + 4u; ++i) {
        commandRecord.commandSequence = 0x200u + i;
        record_bot_command(commandHistory, commandRecord);
    }
    check(commandHistory.count == BOT_COMMAND_HISTORY_CAPACITY,
          "BOT command history is bounded to the last 16 commands");
    check(bot_command_history_at(commandHistory, 0u).commandSequence == 0x204u &&
          bot_command_history_at(commandHistory,
              BOT_COMMAND_HISTORY_CAPACITY - 1u).commandSequence == 0x213u,
          "BOT command-history wrap retains the newest commands in order");
    check(find_bot_command(commandHistory, 0x1BCu) == nullptr,
          "overwritten BOT command history entries cannot leak into later commands");
    clear_bot_command_history(commandHistory);
    check(commandHistory.count == 0u &&
          find_bot_command(commandHistory, 0x1BCu) == nullptr,
          "BOT command-history reset removes all prior incarnation state");
}

static void run_nvme_logic_tests()
{
    using namespace nvme;
    using namespace nvme::logic;

    SubmissionEntry flush = {};
    build_flush_command(flush, 7u, 0x1234u);
    check(flush.opcode == NVME_IO_FLUSH, "NVMe Flush uses opcode 00h");
    check(flush.nsid == 7u, "NVMe Flush names the exact namespace");
    check(flush.commandId == 0x1234u, "NVMe Flush retains its allocated CID");
    check(flush.flags == 0u && flush.reserved1 == 0u && flush.mptr == 0u,
          "NVMe Flush reserved command fields are zero");
    check(flush.prp1 == 0u && flush.prp2 == 0u,
          "NVMe Flush carries no fake data buffer");
    check(flush.cdw10 == 0u && flush.cdw11 == 0u && flush.cdw12 == 0u &&
          flush.cdw13 == 0u && flush.cdw14 == 0u && flush.cdw15 == 0u,
          "NVMe Flush command-specific dwords are deterministic zeroes");

    SubmissionEntry read = {};
    check(build_rw_command(read, NVME_IO_READ, 2u, 9u,
          0x123456789ABCDEF0ULL, 8u, 0x2000u, 4096u),
          "NVMe read command accepts one aligned page");
    check(read.opcode == NVME_IO_READ && read.nsid == 2u &&
          read.commandId == 9u, "NVMe read command records opcode, NSID, and CID");
    check(read.cdw10 == 0x9ABCDEF0u && read.cdw11 == 0x12345678u &&
          read.cdw12 == 7u && (read.cdw12 & (1u << 30)) == 0u,
          "NVMe read encodes 64-bit LBA, zero-based count, and no FUA");
    check(read.prp1 == 0x2000u && read.prp2 == 0u,
          "NVMe bounce-page PRP uses PRP1 without a PRP list");
    SubmissionEntry oneBlockWrite = {};
    check(build_rw_command(oneBlockWrite, NVME_IO_WRITE, 1u, 0x2Au,
          0x12BFFFu, 1u, 0x3A990000u, 512u) &&
          oneBlockWrite.opcode == NVME_IO_WRITE &&
          oneBlockWrite.nsid == 1u && oneBlockWrite.commandId == 0x2Au &&
          oneBlockWrite.cdw10 == 0x12BFFFu && oneBlockWrite.cdw11 == 0u &&
          oneBlockWrite.cdw12 == 0u && oneBlockWrite.prp1 == 0x3A990000u &&
          oneBlockWrite.prp2 == 0u && oneBlockWrite.flags == 0u &&
          oneBlockWrite.reserved1 == 0u && oneBlockWrite.mptr == 0u,
          "NVMe one-block write encodes NSID, SLBA, zero-based NLB, and PRP1");
    SubmissionEntry twoBlockWrite = {};
    check(build_rw_command(twoBlockWrite, NVME_IO_WRITE, 1u, 0x2Bu,
          0xFFFFFFFFull, 2u, 0x3A990000u, 1024u) &&
          twoBlockWrite.cdw10 == 0xFFFFFFFFu &&
          twoBlockWrite.cdw11 == 0u && twoBlockWrite.cdw12 == 1u,
          "NVMe two-block write encodes NLB minus one across a 32-bit LBA edge");
    SubmissionEntry highLbaWrite = {};
    check(build_rw_command(highLbaWrite, NVME_IO_WRITE, 1u, 0x2Cu,
          0x100000000ull, 1u, 0x3A990000u, 512u) &&
          highLbaWrite.cdw10 == 0u && highLbaWrite.cdw11 == 1u &&
          highLbaWrite.cdw12 == 0u,
          "NVMe write encodes the high half of a 64-bit SLBA");
    SubmissionEntry eightBlockWrite = {};
    check(build_rw_command(eightBlockWrite, NVME_IO_WRITE, 1u, 0x2Du,
          0x4001u, 8u, 0x3A990000u, 4096u) &&
          eightBlockWrite.cdw12 == 7u && eightBlockWrite.prp2 == 0u,
          "NVMe maximum one-page write encodes eight 512-byte blocks");
    check(!build_rw_command(read, NVME_IO_READ, 0u, 1u, 0u, 1u,
          0x2000u, 512u), "NVMe data command rejects an unspecified NSID");
    check(!build_rw_command(read, NVME_IO_WRITE, 1u, 1u, 0u, 8u,
          0x2000u, 3584u),
          "NVMe data command rejects byte counts inconsistent with block count");
    check(!build_rw_command(read, NVME_IO_WRITE, 1u, 1u, 0u, 9u,
          0x2000u, 4608u),
          "NVMe data command rejects a transfer that exceeds one PRP page");
    check(!build_rw_command(read, NVME_IO_WRITE, 1u, 1u, 0u, 0u,
          0x2000u, 512u), "NVMe rejects a zero-length data command");
    check(!build_rw_command(read, NVME_IO_FLUSH, 1u, 1u, 0u, 1u,
          0x2000u, 512u), "NVMe data builder rejects non-data opcode");

    uint64_t prp1 = 0u;
    uint64_t prp2 = 0u;
    check(build_prp(0x3000u, 4096u, prp1, prp2) &&
          prp1 == 0x3000u && prp2 == 0u,
          "NVMe PRP bounds accept a page-aligned one-page transfer");
    check(!build_prp(0x3FF0u, 512u, prp1, prp2),
          "NVMe PRP bounds reject a buffer that could cross a page");
    check(!build_prp(0x3001u, 512u, prp1, prp2),
          "NVMe PRP1 rejects an unaligned DMA page base");
    check(!build_prp(0x4000u, 4097u, prp1, prp2),
          "NVMe PRP bounds reject transfers beyond the bounce page");
    check(!build_prp(0x4000u, 0u, prp1, prp2),
          "NVMe PRP bounds reject zero-byte data transfers");
    check(transfer_chunk(256u, 512u) == 8u &&
          transfer_chunk(2u, 512u) == 2u,
          "NVMe 512-byte transfers split at the one-page PRP bound");
    check(transfer_chunk(8u, 4096u) == 1u,
          "NVMe 4Kn transfers split to one logical block");
    check(transfer_chunk(1u, 1024u) == 1u &&
          transfer_chunk(1u, 256u) == 0u,
          "NVMe transfer planner accepts represented geometry only");

    uint64_t capacityBytes = 0u;
    uint32_t logicalBlockSize = 0u;
    check(valid_namespace_geometry(1024u, 1024u, 0u, 0u, 9u, 0u,
          capacityBytes, logicalBlockSize) && capacityBytes == 512u * 1024u &&
          logicalBlockSize == 512u,
          "NVMe namespace geometry validates 512-byte LBAs");
    check(valid_namespace_geometry(1024u, 1000u, 0u, 0u, 12u, 0u,
          capacityBytes, logicalBlockSize) && logicalBlockSize == 4096u,
          "NVMe transport geometry classifies 4Kn independently");
    check(!valid_namespace_geometry(1024u, 1024u, 0u, 0u, 9u, 8u,
          capacityBytes, logicalBlockSize),
          "NVMe rejects active LBA formats with unsupported metadata");
    check(!valid_namespace_geometry(UINT64_MAX, UINT64_MAX, 0u, 0u, 12u, 0u,
          capacityBytes, logicalBlockSize),
          "NVMe rejects capacity multiplication overflow");
    check(!valid_namespace_geometry(16u, 17u, 0u, 0u, 9u, 0u,
          capacityBytes, logicalBlockSize),
          "NVMe rejects namespace capacity larger than namespace size");
    check(checked_lba_range(100u, 99u, 1u) &&
          !checked_lba_range(100u, 99u, 2u) &&
          !checked_lba_range(100u, 100u, 1u) &&
          !checked_lba_range(100u, 1u, 0u),
          "NVMe namespace capacity bounds prevent end-of-device overflow");

    check(command_fits_mdts(0u, 0u, 4096u) &&
          command_fits_mdts(1u, 0u, 4096u) &&
          !command_fits_mdts(1u, 1u, 4096u) &&
          !command_fits_mdts(0u, 0u, 8192u),
          "NVMe MDTS and 4 KiB page constraints bound each command");
    const uint8_t noIdentifier[16] = {};
    const uint8_t nguid[16] = { 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
                                 0u, 0u, 0u, 0u, 0u, 0u, 0u, 1u };
    check(!is_nonzero_identifier(noIdentifier, sizeof(noIdentifier)) &&
          is_nonzero_identifier(nguid, sizeof(nguid)),
          "NVMe namespace identifiers are treated as optional fingerprints");

    QueueOwnership queue = {};
    reset_queue(queue);
    uint16_t cid = 0u, slot = 0u, tail = 0u;
    check(begin_command(queue, 4u, cid, slot, tail) == QUEUE_BEGIN_OK &&
          cid == 0u && slot == 0u && tail == 1u && queue.outstanding,
          "NVMe queue reserves one unambiguous command owner");
    uint16_t blockedCid = 99u, blockedSlot = 99u, blockedTail = 99u;
    check(begin_command(queue, 4u, blockedCid, blockedSlot, blockedTail) ==
          QUEUE_BEGIN_BUSY && blockedCid == 99u && queue.expectedCommandId == 0u,
          "NVMe serialized queue prevents duplicate CID and queue-slot reuse");

    CompletionEntry cqe = {};
    cqe.sqHead = 1u;
    cqe.sqId = 1u;
    cqe.commandId = 0u;
    cqe.status = 1u; // phase 1, SC=0, SCT=0.
    CompletionResult completion = consume_completion(queue, cqe, 1u, 4u);
    check(completion.kind == COMPLETION_SUCCESS && !queue.outstanding &&
          queue.completionHead == 1u && queue.completionPhase == 1u,
          "NVMe CQ success consumes the exact CID and advances CQ head");
    check(read_result(completion, true) == block::BLOCK_OK &&
          write_result(completion, true) == block::BLOCK_OK &&
          flush_result(completion, true) == block::BLOCK_OK,
          "NVMe exact success maps to shared read, write, and flush results");

    check(begin_command(queue, 4u, cid, slot, tail) == QUEUE_BEGIN_OK &&
          cid == 1u && slot == 1u && tail == 2u,
          "NVMe CID allocation advances only after prior CQ ownership ends");
    cqe = {};
    cqe.sqHead = 1u; cqe.sqId = 1u; cqe.commandId = 1u; cqe.status = 0u;
    completion = consume_completion(queue, cqe, 1u, 4u);
    check(completion.kind == COMPLETION_NOT_READY && queue.outstanding &&
          queue.completionHead == 1u,
          "NVMe stale CQ phase is not consumed as the outstanding completion");
    cqe.sqHead = 2u;
    cqe.status = 1u;
    completion = consume_completion(queue, cqe, 1u, 4u);
    check(completion.kind == COMPLETION_SUCCESS && queue.completionHead == 2u,
          "NVMe matching CQ phase consumes the command after stale phase data");

    QueueOwnership badCidQueue = {};
    reset_queue(badCidQueue);
    begin_command(badCidQueue, 4u, cid, slot, tail);
    cqe = {};
    cqe.sqHead = 1u; cqe.sqId = 1u; cqe.commandId = 77u; cqe.status = 1u;
    check(consume_completion(badCidQueue, cqe, 1u, 4u).kind ==
          COMPLETION_CORRUPT && badCidQueue.poisoned,
          "NVMe wrong command ID poisons ownership instead of succeeding");
    check(begin_command(badCidQueue, 4u, blockedCid, blockedSlot, blockedTail) ==
          QUEUE_BEGIN_POISONED,
          "NVMe stale completion cannot be reused after ownership corruption");

    QueueOwnership badQueueId = {};
    reset_queue(badQueueId);
    begin_command(badQueueId, 4u, cid, slot, tail);
    cqe = {};
    cqe.sqHead = 1u; cqe.sqId = 0u; cqe.commandId = 0u; cqe.status = 1u;
    check(consume_completion(badQueueId, cqe, 1u, 4u).kind ==
          COMPLETION_CORRUPT && badQueueId.poisoned,
          "NVMe wrong SQID cannot satisfy an I/O queue command");
    QueueOwnership badHead = {};
    reset_queue(badHead);
    begin_command(badHead, 4u, cid, slot, tail);
    cqe.sqHead = 2u; cqe.sqId = 1u; cqe.commandId = 0u; cqe.status = 1u;
    check(consume_completion(badHead, cqe, 1u, 4u).kind ==
          COMPLETION_CORRUPT && badHead.poisoned,
          "NVMe impossible SQ head is rejected");

    QueueOwnership timeoutQueue = {};
    reset_queue(timeoutQueue);
    begin_command(timeoutQueue, 4u, cid, slot, tail);
    poison_queue(timeoutQueue); // Terminal timeout or controller loss.
    check(timeoutQueue.outstanding && timeoutQueue.poisoned &&
          begin_command(timeoutQueue, 4u, blockedCid, blockedSlot,
                         blockedTail) == QUEUE_BEGIN_POISONED,
          "NVMe timed-out command retains ownership and cannot reuse its CID");
    reset_queue(timeoutQueue);
    check(!timeoutQueue.outstanding && !timeoutQueue.poisoned &&
          timeoutQueue.completionPhase == 1u,
          "NVMe controller queue reset clears old completion ownership");

    QueueOwnership wrapQueue = {};
    reset_queue(wrapQueue);
    begin_command(wrapQueue, 2u, cid, slot, tail);
    cqe = {};
    cqe.sqHead = 1u; cqe.sqId = 1u; cqe.commandId = 0u; cqe.status = 1u;
    completion = consume_completion(wrapQueue, cqe, 1u, 2u);
    begin_command(wrapQueue, 2u, cid, slot, tail);
    cqe.sqHead = 0u; cqe.sqId = 1u; cqe.commandId = 1u; cqe.status = 1u;
    completion = consume_completion(wrapQueue, cqe, 1u, 2u);
    check(completion.kind == COMPLETION_SUCCESS && wrapQueue.completionHead == 0u &&
          wrapQueue.completionPhase == 0u,
          "NVMe CQ head wrap toggles its phase bit");

    QueueOwnership readWriteReadQueue = {};
    reset_queue(readWriteReadQueue);
    const uint8_t readWriteReadOpcodes[3] = {
        NVME_IO_READ, NVME_IO_WRITE, NVME_IO_READ
    };
    bool readWriteReadOwned = true;
    for (uint16_t i = 0u; i < 3u; ++i) {
        SubmissionEntry sequenceCommand = {};
        const uint8_t opcode = readWriteReadOpcodes[i];
        if (!build_rw_command(sequenceCommand, opcode, 1u, 0u,
                0x5000u + i, 1u, 0x3000u, 512u))
            readWriteReadOwned = false;
        uint16_t sequenceCid = 0u, sequenceSlot = 0u, sequenceTail = 0u;
        if (begin_command(readWriteReadQueue, 2u, sequenceCid,
                sequenceSlot, sequenceTail) != QUEUE_BEGIN_OK ||
            sequenceCid != i || sequenceSlot != (i % 2u) ||
            sequenceTail != ((i + 1u) % 2u)) {
            readWriteReadOwned = false;
            break;
        }
        sequenceCommand.commandId = sequenceCid;
        CompletionEntry sequenceCqe = {};
        sequenceCqe.sqHead = sequenceTail;
        sequenceCqe.sqId = 1u;
        sequenceCqe.commandId = sequenceCid;
        sequenceCqe.status = readWriteReadQueue.completionPhase;
        const CompletionResult sequenceResult = consume_completion(
            readWriteReadQueue, sequenceCqe, 1u, 2u);
        if (sequenceResult.kind != COMPLETION_SUCCESS ||
            readWriteReadQueue.outstanding || readWriteReadQueue.poisoned)
            readWriteReadOwned = false;
    }
    check(readWriteReadOwned && readWriteReadQueue.nextCommandId == 3u &&
          readWriteReadQueue.completionHead == 1u &&
          readWriteReadQueue.completionPhase == 0u,
          "NVMe READ-WRITE-READ retains distinct CQ ownership through queue wrap");

    QueueOwnership errorQueue = {};
    reset_queue(errorQueue);
    begin_command(errorQueue, 4u, cid, slot, tail);
    cqe = {};
    cqe.sqHead = 1u; cqe.sqId = 1u; cqe.commandId = 0u;
    cqe.status = static_cast<uint16_t>((1u << 1) | (2u << 9) | 1u | 0x8000u);
    completion = consume_completion(errorQueue, cqe, 1u, 4u);
    check(completion.kind == COMPLETION_ERROR && completion.statusCode == 1u &&
          completion.statusCodeType == 2u && completion.doNotRetry,
          "NVMe completion decodes raw SCT, SC, and DNR fields");
    check(classify_status(0u, 0x01u) == COMPLETION_ERROR_INVALID_OPCODE &&
          classify_status(0u, 0x02u) == COMPLETION_ERROR_INVALID_FIELD &&
          classify_status(0u, 0x03u) == COMPLETION_ERROR_COMMAND_ID_CONFLICT,
          "NVMe decoder distinguishes invalid opcode, field, and CID conflict");
    check(classify_status(0u, 0x04u) == COMPLETION_ERROR_DATA_TRANSFER &&
          classify_status(0u, 0x06u) == COMPLETION_ERROR_INTERNAL,
          "NVMe decoder distinguishes transfer and controller internal errors");
    check(classify_status(0u, 0x0Bu) == COMPLETION_ERROR_NAMESPACE &&
          classify_status(0u, 0x82u) == COMPLETION_ERROR_NAMESPACE,
          "NVMe decoder distinguishes namespace errors");
    check(classify_status(0u, 0x07u) == COMPLETION_ERROR_ABORTED &&
          classify_status(0u, 0x08u) == COMPLETION_ERROR_ABORTED &&
          classify_status(2u, 0x81u) == COMPLETION_ERROR_OTHER,
          "NVMe decoder distinguishes aborted and other SCT completions");
    check(read_result(completion, true) == block::BLOCK_ERR_IO &&
          write_result(completion, true) == block::BLOCK_ERR_WRITE_UNCERTAIN &&
          flush_result(completion, true) == block::BLOCK_ERR_DURABILITY_UNVERIFIED,
          "NVMe non-success completion never reports durable write success");
    check(write_result(completion, true, false) == block::BLOCK_ERR_NOT_READY &&
          write_result(completion, false, false) == block::BLOCK_ERR_NO_MEDIA,
          "NVMe writes rejected before SQ submission remain definitely unwritten");
    check(!flush_proves_durable(true, false) &&
          !flush_proves_durable(false, true) &&
          flush_proves_durable(true, true),
          "NVMe persistence requires a supported, successful Flush completion");
    check(classify_vwc_state(false, false, false) == block::NVME_VWC_NOT_PRESENT &&
          classify_vwc_state(true, false, false) == block::NVME_VWC_UNKNOWN &&
          classify_vwc_state(true, true, false) ==
              block::NVME_VWC_PRESENT_DISABLED &&
          classify_vwc_state(true, true, true) ==
              block::NVME_VWC_PRESENT_ENABLED,
          "NVMe VWC policy distinguishes absent, unknown, disabled, and enabled");
    check(read_result(completion, false) == block::BLOCK_ERR_NO_MEDIA &&
          flush_result(completion, false) ==
              block::BLOCK_ERR_DURABILITY_UNVERIFIED,
          "NVMe controller loss maps to no-media and unverified durability");
}

void run_delete_partition_tests()
{
    for (uint32_t sectorSize : {512u, 4096u}) {
        FakeDisk disk(sectorSize, 4096);
        build_gpt_three_partitions(disk);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::TargetIdentity target = {};
        storage::PartitionTableModel beforeTable = {};
        storage::PartitionEntry selected = {};
        storage::capture_target_identity(index, target);
        const bool parsed = storage::parse_partition_table(index, beforeTable) &&
            find_partition_number(beforeTable, 2, selected);
        storage::UnallocatedRegion beforeGaps[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t beforeGapCount = 0;
        const bool gapScan = parsed && storage::compute_unallocated_regions(
            beforeTable, disk.sectorCount, sectorSize, beforeGaps,
            storage::MAX_UNALLOCATED_REGIONS, beforeGapCount);
        const std::vector<uint8_t> original = disk.bytes;
        storage::DeletePartitionRequest request = make_delete_request(index,
            storage::PARTITION_SCHEME_GPT, selected);
        storage::DeletePartitionPlan plan = {};
        storage::DeletePartitionResult result = {};
        const storage::DeletePartitionStatus prepared = parsed
            ? storage::prepare_delete_partition(request, plan, result)
            : storage::DELETE_PARTITION_INVALID_REQUEST;
        const bool noEarlyWrite = prepared ==
                storage::DELETE_PARTITION_READY_FOR_CONFIRMATION &&
            plan.confirmationReady && disk.writeAttempts == 0 &&
            disk.writeLog.empty() && storage::storage_operation_active();
        storage::DeletePartitionResult busyResult = {};
        const storage::DeletePartitionStatus busy = storage::probe_delete_partition(
            target, storage::PARTITION_SCHEME_GPT, selected, busyResult);
        const bool cancelled = storage::cancel_delete_partition(plan) &&
            disk.writeAttempts == 0 && !storage::storage_operation_active();
        storage::DeletePartitionPlan confirmedPlan = {};
        const storage::DeletePartitionStatus preparedAgain =
            storage::prepare_delete_partition(request, confirmedPlan, result);
        const storage::DeletePartitionStatus deleted = preparedAgain ==
                storage::DELETE_PARTITION_READY_FOR_CONFIRMATION
            ? storage::execute_delete_partition(confirmedPlan, result)
            : preparedAgain;
        storage::PartitionTableModel afterTable = {};
        const bool reparsed = storage::parse_partition_table(index, afterTable);
        storage::UnallocatedRegion afterGaps[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t afterGapCount = 0;
        const bool afterGapScan = reparsed && storage::compute_unallocated_regions(
            afterTable, disk.sectorCount, sectorSize, afterGaps,
            storage::MAX_UNALLOCATED_REGIONS, afterGapCount);
        const uint64_t offset = static_cast<uint64_t>(
            selected.partitionNumber - 1) * beforeTable.gptEntrySize / sectorSize;
        const uint64_t expected[4] = {
            beforeTable.backupGptEntryArrayLba + offset,
            disk.sectorCount - 1,
            beforeTable.primaryGptEntryArrayLba + offset,
            1,
        };
        bool exactWrites = disk.writeLog.size() == 4 &&
            result.logicalSectorsWritten == 4 && result.writeRangeCount == 4;
        for (uint8_t i = 0; exactWrites && i < 4; ++i)
            exactWrites = disk.writeLog[i].lba == expected[i] &&
                disk.writeLog[i].count == 1 &&
                result.writeRanges[i].startLba == expected[i] &&
                result.writeRanges[i].sectorCount == 1;
        const bool success = deleted == storage::DELETE_PARTITION_SUCCESS &&
            result.verificationPassed && reparsed && afterGapScan && gapScan &&
            afterTable.state == storage::DISK_STATE_VALID_GPT &&
            afterTable.partitionCount == 2 && afterGapCount + 1 == beforeGapCount &&
            result.finalUnallocatedRegionCount + 1 == beforeGapCount && exactWrites &&
            verify_gpt_delete_independent(disk, original, selected) &&
            all_unwritten_sectors_unchanged(disk, original) &&
            !storage::storage_operation_active();
        check(noEarlyWrite && busy == storage::DELETE_PARTITION_OPERATION_BUSY &&
              cancelled && preparedAgain ==
                  storage::DELETE_PARTITION_READY_FOR_CONFIRMATION && success,
              sectorSize == 512
                ? "DM25 GPT512 requires confirmation, cancels safely, verifies both copies, exact writes and merged gaps"
                : "DM25 GPT4Kn preserves neighboring entries in shared sectors and verifies bounded writes");
        unregister_fake(index, disk);
        const uint8_t restartedIndex = register_fake(disk, true, true, true);
        storage::PartitionTableModel restarted = {};
        check(storage::parse_partition_table(restartedIndex, restarted) &&
              restarted.state == storage::DISK_STATE_VALID_GPT &&
              restarted.partitionCount == 2,
              sectorSize == 512
                ? "DM25 GPT512 deletion persists after device-registration restart"
                : "DM25 GPT4Kn deletion persists after device-registration restart");
        unregister_fake(restartedIndex, disk);
    }

    for (uint32_t sectorSize : {512u, 4096u}) {
        FakeDisk disk(sectorSize, 4096);
        build_mbr_three_partitions(disk);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::PartitionTableModel beforeTable = {};
        storage::PartitionEntry selected = {};
        const bool parsed = storage::parse_partition_table(index, beforeTable) &&
            find_partition_number(beforeTable, 2, selected);
        storage::UnallocatedRegion beforeGaps[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t beforeGapCount = 0;
        const bool gapScan = parsed && storage::compute_unallocated_regions(
            beforeTable, disk.sectorCount, sectorSize, beforeGaps,
            storage::MAX_UNALLOCATED_REGIONS, beforeGapCount);
        const std::vector<uint8_t> original = disk.bytes;
        storage::DeletePartitionRequest request = make_delete_request(index,
            storage::PARTITION_SCHEME_MBR, selected);
        storage::DeletePartitionPlan plan = {};
        storage::DeletePartitionResult result = {};
        const storage::DeletePartitionStatus prepared = parsed
            ? storage::prepare_delete_partition(request, plan, result)
            : storage::DELETE_PARTITION_INVALID_REQUEST;
        const bool noEarlyWrite = prepared ==
                storage::DELETE_PARTITION_READY_FOR_CONFIRMATION &&
            disk.writeAttempts == 0;
        const storage::DeletePartitionStatus deleted =
            storage::execute_delete_partition(plan, result);
        storage::PartitionTableModel afterTable = {};
        const bool reparsed = storage::parse_partition_table(index, afterTable);
        storage::UnallocatedRegion afterGaps[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t afterGapCount = 0;
        const bool afterGapScan = reparsed && storage::compute_unallocated_regions(
            afterTable, disk.sectorCount, sectorSize, afterGaps,
            storage::MAX_UNALLOCATED_REGIONS, afterGapCount);
        check(noEarlyWrite && deleted == storage::DELETE_PARTITION_SUCCESS &&
              result.verificationPassed && gapScan && afterGapScan &&
              afterTable.state == storage::DISK_STATE_VALID_MBR &&
              afterTable.partitionCount == 2 && afterGapCount + 1 == beforeGapCount &&
              disk.writeLog.size() == 1 && disk.writeLog[0].lba == 0 &&
              disk.writeLog[0].count == 1 && result.writeRangeCount == 1 &&
              result.writeRanges[0].startLba == 0 &&
              verify_mbr_delete_independent(disk, original, selected) &&
              all_unwritten_sectors_unchanged(disk, original) &&
              !storage::storage_operation_active(),
              sectorSize == 512
                ? "DM25 MBR512 clears one record and preserves signature, disk ID, data and gap accounting"
                : "DM25 MBR4Kn preserves the full logical sector beyond the legacy 512-byte table");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 4096);
        build_gpt_three_partitions(disk);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::PartitionTableModel table = {};
        storage::parse_partition_table(index, table);
        storage::PartitionEntry selected = {};
        find_partition_number(table, 2, selected);
        storage::DeletePartitionRequest request = make_delete_request(index,
            storage::PARTITION_SCHEME_GPT, selected);
        storage::DeletePartitionPlan plan = {};
        storage::DeletePartitionResult result = {};
        const storage::DeletePartitionStatus prepared =
            storage::prepare_delete_partition(request, plan, result);
        const uint64_t primary = read_u64(sector(disk, 1) + 72);
        const uint64_t backup = read_u64(sector(disk, disk.sectorCount - 1) + 72);
        const uint64_t changedStart = selected.startLba + 500;
        write_u64(sector(disk, primary) + 128 + 32, changedStart);
        write_u64(sector(disk, primary) + 128 + 40, selected.endLba + 500);
        write_u64(sector(disk, backup) + 128 + 32, changedStart);
        write_u64(sector(disk, backup) + 128 + 40, selected.endLba + 500);
        refresh_gpt_fixture_crcs(disk);
        const storage::DeletePartitionStatus status =
            storage::execute_delete_partition(plan, result);
        check(prepared == storage::DELETE_PARTITION_READY_FOR_CONFIRMATION &&
              status == storage::DELETE_PARTITION_STALE_SELECTION &&
              disk.writeAttempts == 0 && result.failedBeforeWrite &&
              !storage::storage_operation_active(),
              "DM25 GPT reparse refuses a changed selection before writing metadata");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 4096);
        build_mbr_three_partitions(disk);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::PartitionTableModel table = {};
        storage::parse_partition_table(index, table);
        storage::PartitionEntry selected = {};
        find_partition_number(table, 2, selected);
        storage::DeletePartitionRequest request = make_delete_request(index,
            storage::PARTITION_SCHEME_MBR, selected);
        storage::DeletePartitionPlan plan = {};
        storage::DeletePartitionResult result = {};
        const storage::DeletePartitionStatus prepared =
            storage::prepare_delete_partition(request, plan, result);
        set_mbr_partition(disk, 1, 0, 0x0C,
            static_cast<uint32_t>(selected.startLba + 500),
            static_cast<uint32_t>(selected.sectorCount));
        const storage::DeletePartitionStatus status =
            storage::execute_delete_partition(plan, result);
        check(prepared == storage::DELETE_PARTITION_READY_FOR_CONFIRMATION &&
              status == storage::DELETE_PARTITION_STALE_SELECTION &&
              disk.writeAttempts == 0 && result.failedBeforeWrite,
              "DM25 MBR fingerprint refuses changed table bytes before writing");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 200000);
        build_gpt_three_partitions(disk);
        const uint64_t primary = read_u64(sector(disk, 1) + 72);
        const uint64_t backup = read_u64(sector(disk, disk.sectorCount - 1) + 72);
        const uint64_t starts[3] = {2048, 4096, 80000};
        const uint64_t counts[3] = {2048, 72000, 2048};
        for (uint8_t slot = 0; slot < 3; ++slot) {
            write_u64(sector(disk, primary) + slot * 128 + 32, starts[slot]);
            write_u64(sector(disk, primary) + slot * 128 + 40,
                      starts[slot] + counts[slot] - 1);
            write_u64(sector(disk, backup) + slot * 128 + 32, starts[slot]);
            write_u64(sector(disk, backup) + slot * 128 + 40,
                      starts[slot] + counts[slot] - 1);
        }
        refresh_gpt_fixture_crcs(disk);
        std::memset(sector(disk, starts[1]), 0xA5, disk.sectorSize);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::PartitionTableModel table = {};
        storage::parse_partition_table(index, table);
        storage::PartitionEntry oldPartition = {};
        const bool foundOld = find_partition_number(table, 2, oldPartition);
        uint8_t oldData[512];
        std::memcpy(oldData, sector(disk, starts[1]), sizeof(oldData));
        storage::DeletePartitionRequest deleteRequest = make_delete_request(index,
            storage::PARTITION_SCHEME_GPT, oldPartition);
        storage::DeletePartitionPlan deletePlan = {};
        storage::DeletePartitionResult deleteResult = {};
        const storage::DeletePartitionStatus prepared = foundOld
            ? storage::prepare_delete_partition(deleteRequest, deletePlan,
                                                deleteResult)
            : storage::DELETE_PARTITION_INVALID_REQUEST;
        const storage::DeletePartitionStatus deleted = prepared ==
                storage::DELETE_PARTITION_READY_FOR_CONFIRMATION
            ? storage::execute_delete_partition(deletePlan, deleteResult)
            : prepared;
        storage::PartitionTableModel afterDelete = {};
        storage::parse_partition_table(index, afterDelete);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        const bool regionsReady = storage::compute_unallocated_regions(
            afterDelete, disk.sectorCount, disk.sectorSize, regions,
            storage::MAX_UNALLOCATED_REGIONS, regionCount);
        int reusedGap = -1;
        for (uint16_t i = 0; regionsReady && i < regionCount; ++i) {
            if (regions[i].startLba <= oldPartition.startLba &&
                regions[i].endLba >= oldPartition.endLba) {
                reusedGap = i;
                break;
            }
        }
        storage::CreatePartitionRequest createRequest = make_create_request(
            index, storage::PARTITION_SCHEME_GPT,
            reusedGap >= 0 ? regions[reusedGap] : regions[0],
            0, true, 0xD1);
        storage::CreatePartitionResult createResult = {};
        const storage::CreatePartitionStatus created = reusedGap >= 0
            ? storage::create_partition(createRequest, createResult)
            : storage::CREATE_PARTITION_INVALID_REQUEST;
        const uint32_t writeAttemptsBeforeFormat = disk.writeAttempts;
        const std::vector<uint8_t> beforeFormat = disk.bytes;
        storage::Fat32FormatRequest formatRequest = make_format_request(index,
            createResult.createdPartition, "DM25REFORMAT", 0xD1250001u);
        storage::Fat32FormatResult formatResult = {};
        const storage::Fat32FormatStatus formatted = created ==
                storage::CREATE_PARTITION_SUCCESS
            ? storage::format_fat32_partition(formatRequest, formatResult)
            : storage::FAT32_FORMAT_INVALID_REQUEST;
        storage::PartitionTableModel afterCreate = {};
        const bool createParsed = storage::parse_partition_table(index,
            afterCreate);
        bool freshGuid = false;
        for (uint16_t i = 0; i < afterCreate.partitionCount; ++i) {
            if (afterCreate.partitions[i].partitionNumber ==
                    createResult.createdPartition.partitionNumber &&
                afterCreate.partitions[i].startLba == oldPartition.startLba &&
                !std::equal(afterCreate.partitions[i].uniqueGuid,
                    afterCreate.partitions[i].uniqueGuid + 16,
                    oldPartition.uniqueGuid))
                freshGuid = true;
        }
        check(deleted == storage::DELETE_PARTITION_SUCCESS && regionsReady &&
              reusedGap >= 0 && created == storage::CREATE_PARTITION_SUCCESS &&
              createParsed && freshGuid &&
              createResult.createdPartition.startLba == oldPartition.startLba &&
              std::memcmp(sector(disk, starts[1]), oldData, sizeof(oldData)) == 0 &&
              formatted == storage::FAT32_FORMAT_AMBIGUOUS_EXISTING_DATA &&
              disk.writeAttempts == writeAttemptsBeforeFormat &&
              disk.bytes == beforeFormat,
              "DM25 delete/recreate at the old LBA has a fresh GPT GUID, preserves old data, and KnownZero FAT32 formatting refuses it without writes");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 4096);
        build_gpt_three_partitions(disk);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::TargetIdentity target = {};
        storage::PartitionTableModel table = {};
        storage::capture_target_identity(index, target);
        storage::parse_partition_table(index, table);
        storage::PartitionEntry selected = {};
        find_partition_number(table, 2, selected);
        storage::DeletePartitionResult result = {};
        vfs::test_set_mount(0, true, index, "/data");
        const storage::DeletePartitionStatus mounted = storage::probe_delete_partition(
            target, storage::PARTITION_SCHEME_GPT, selected, result);
        vfs::test_clear_mounts();
        vfs::test_set_mount(0, true, index, "/");
        const storage::DeletePartitionStatus root = storage::probe_delete_partition(
            target, storage::PARTITION_SCHEME_GPT, selected, result);
        vfs::test_clear_mounts();
        const storage::DeletePartitionStatus clear = storage::probe_delete_partition(
            target, storage::PARTITION_SCHEME_GPT, selected, result);
        check(mounted == storage::DELETE_PARTITION_MOUNTED &&
              root == storage::DELETE_PARTITION_ROOT_BACKING &&
              clear == storage::DELETE_PARTITION_READY_FOR_CONFIRMATION &&
              disk.writeAttempts == 0,
              "DM25 blocks active and root mounts and allows an unmounted target");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 4096);
        build_gpt_three_partitions(disk);
        bool parsed = false;
        storage::PartitionTableModel table = parse_fixture(disk, parsed);
        storage::PartitionEntry bootPartition = {}, peer = {};
        find_partition_number(table, 1, bootPartition);
        find_partition_number(table, 2, peer);
        guideXOS::BootSourceDescriptor source = make_ahci_boot_source(1u);
        uint8_t* hardDrive = source.DevicePath + 28;
        write_u32(hardDrive + 4, bootPartition.partitionNumber);
        write_u64(hardDrive + 8, bootPartition.startLba);
        write_u64(hardDrive + 16, bootPartition.sectorCount);
        std::memcpy(hardDrive + 24, bootPartition.uniqueGuid, 16);
        hardDrive[41] = 2;
        const bool sourceSet = storage::set_boot_source_descriptor(&source);
        const uint8_t index = register_fake(disk, true, true, true, false, 0, 0,
            block::BOOT_PROVENANCE_UNKNOWN, block::BDEV_AHCI, true, 0, 0, 5, 0,
            false, 0, 0, 0, false, 0, 0, 0, 0, 0, true, 1);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::DeletePartitionResult result = {};
        const storage::DeletePartitionStatus boot = storage::probe_delete_partition(
            target, storage::PARTITION_SCHEME_GPT, bootPartition, result);
        const storage::DeletePartitionStatus peerStatus =
            storage::probe_delete_partition(target,
                storage::PARTITION_SCHEME_GPT, peer, result);
        guideXOS::BootSourceDescriptor noMedia = make_ahci_boot_source(1u);
        noMedia.DevicePath[28] = 0x7F;
        noMedia.DevicePath[29] = 0xFF;
        write_u16(noMedia.DevicePath + 30, 4);
        noMedia.DevicePathLength = 32;
        const bool noMediaAccepted = storage::set_boot_source_descriptor(&noMedia);
        const storage::DeletePartitionStatus unknown = storage::probe_delete_partition(
            target, storage::PARTITION_SCHEME_GPT, peer, result);
        check(parsed && sourceSet && noMediaAccepted &&
              boot == storage::DELETE_PARTITION_BOOT_BACKING &&
              peerStatus == storage::DELETE_PARTITION_READY_FOR_CONFIRMATION &&
              unknown == storage::DELETE_PARTITION_BOOT_IDENTITY_UNKNOWN &&
              disk.writeAttempts == 0,
              "DM25 scopes matching AHCI boot protection to the firmware partition and fails closed without media identity");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 4096);
        build_gpt_three_partitions(disk);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::PartitionTableModel table = {};
        storage::parse_partition_table(index, table);
        storage::PartitionEntry selected = {};
        find_partition_number(table, 2, selected);
        const std::vector<uint8_t> original = disk.bytes;
        storage::DeletePartitionRequest request = make_delete_request(index,
            storage::PARTITION_SCHEME_GPT, selected);
        storage::DeletePartitionPlan plan = {};
        storage::DeletePartitionResult result = {};
        const storage::DeletePartitionStatus prepared =
            storage::prepare_delete_partition(request, plan, result);
        disk.failWriteAtCall1 = 3;
        const storage::DeletePartitionStatus status =
            storage::execute_delete_partition(plan, result);
        check(prepared == storage::DELETE_PARTITION_READY_FOR_CONFIRMATION &&
              status == storage::DELETE_PARTITION_IO_FAILED &&
              result.rollbackAttempted && result.rollbackSucceeded &&
              !result.finalStateUncertain && disk.bytes == original,
              "DM25 GPT write failure restores and verifies original metadata");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 4096);
        build_gpt_three_partitions(disk);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::PartitionTableModel table = {};
        storage::parse_partition_table(index, table);
        storage::PartitionEntry selected = {};
        find_partition_number(table, 2, selected);
        const std::vector<uint8_t> original = disk.bytes;
        storage::DeletePartitionRequest request = make_delete_request(index,
            storage::PARTITION_SCHEME_GPT, selected);
        storage::DeletePartitionPlan plan = {};
        storage::DeletePartitionResult result = {};
        const storage::DeletePartitionStatus prepared =
            storage::prepare_delete_partition(request, plan, result);
        disk.failFlushAtCall = 2;
        const storage::DeletePartitionStatus status =
            storage::execute_delete_partition(plan, result);
        check(prepared == storage::DELETE_PARTITION_READY_FOR_CONFIRMATION &&
              status == storage::DELETE_PARTITION_FLUSH_FAILED &&
              result.rollbackAttempted && result.rollbackSucceeded &&
              disk.bytes == original,
              "DM25 GPT flush failure rolls back and verifies the original metadata");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 4096);
        build_gpt_three_partitions(disk);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::PartitionTableModel table = {};
        storage::parse_partition_table(index, table);
        storage::PartitionEntry selected = {};
        find_partition_number(table, 2, selected);
        const std::vector<uint8_t> original = disk.bytes;
        storage::DeletePartitionRequest request = make_delete_request(index,
            storage::PARTITION_SCHEME_GPT, selected);
        storage::DeletePartitionPlan plan = {};
        storage::DeletePartitionResult result = {};
        const storage::DeletePartitionStatus prepared =
            storage::prepare_delete_partition(request, plan, result);
        disk.corruptWriteLbaOnce = table.backupGptEntryArrayLba;
        disk.corruptWritePending = true;
        const storage::DeletePartitionStatus status =
            storage::execute_delete_partition(plan, result);
        check(prepared == storage::DELETE_PARTITION_READY_FOR_CONFIRMATION &&
              status == storage::DELETE_PARTITION_VERIFICATION_FAILED &&
              result.rollbackAttempted && result.rollbackSucceeded &&
              disk.bytes == original,
              "DM25 corrupt GPT read-back triggers verified restoration");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 4096);
        build_gpt_three_partitions(disk);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::PartitionTableModel table = {};
        storage::parse_partition_table(index, table);
        storage::PartitionEntry selected = {};
        find_partition_number(table, 2, selected);
        storage::DeletePartitionRequest request = make_delete_request(index,
            storage::PARTITION_SCHEME_GPT, selected);
        storage::DeletePartitionPlan plan = {};
        storage::DeletePartitionResult result = {};
        const storage::DeletePartitionStatus prepared =
            storage::prepare_delete_partition(request, plan, result);
        disk.removeOnWriteAtCall = 2;
        const storage::DeletePartitionStatus status =
            storage::execute_delete_partition(plan, result);
        check(prepared == storage::DELETE_PARTITION_READY_FOR_CONFIRMATION &&
              status == storage::DELETE_PARTITION_ROLLBACK_FAILED &&
              disk.removed && disk.writeAttempts == 2 &&
              result.finalStateUncertain && !result.rollbackSucceeded &&
              !storage::storage_operation_active() && block::get_device(index) == nullptr,
              "DM25 removal during GPT writes stops on the pinned device and reports uncertain metadata");
        g_fakeDisks[disk.driverId] = nullptr;
    }
}

bool gpt_repair_diff_is_limited_to_damaged_copy(
    const FakeDisk& disk, const std::vector<uint8_t>& before,
    uint64_t damagedArrayLba, uint32_t arraySectors,
    uint64_t damagedHeaderLba)
{
    for (uint64_t lba = 0; lba < disk.sectorCount; ++lba) {
        const bool allowed =
            (lba >= damagedArrayLba && lba < damagedArrayLba + arraySectors) ||
            lba == damagedHeaderLba;
        if (allowed) continue;
        const size_t offset = static_cast<size_t>(lba * disk.sectorSize);
        if (!std::equal(disk.bytes.begin() + offset,
                        disk.bytes.begin() + offset + disk.sectorSize,
                        before.begin() + offset)) return false;
    }
    return true;
}

void run_gpt_repair_success_case(uint32_t sectorSize, uint64_t sectorCount,
                                 GptFixture fixture,
                                 bool repairBackup, bool backupArrayBad,
                                 const char* label,
                                 bool primaryHeaderMissing = false,
                                 bool backupHeaderMissing = false,
                                 bool activeArrayBad = false,
                                 bool damagedArrayCrcFieldOnly = false)
{
    FakeDisk disk(sectorSize, sectorCount);
    build_gpt(disk, fixture);
    const uint64_t arraySectors = (128u * 128u + sectorSize - 1) / sectorSize;
    const uint64_t backupHeaderLba = sectorCount - 1;
    const uint64_t backupArrayLba = backupHeaderLba - arraySectors;
    if (backupArrayBad) sector(disk, backupArrayLba)[150] ^= 0x01;
    if (activeArrayBad) sector(disk, repairBackup ? backupArrayLba : 2)[0] ^= 0x01;
    if (primaryHeaderMissing) std::memset(sector(disk, 1), 0, 8);
    if (backupHeaderMissing) std::memset(sector(disk, backupHeaderLba), 0, 8);
    if (damagedArrayCrcFieldOnly) {
        uint8_t* damagedHeader = sector(disk,
            repairBackup ? backupHeaderLba : 1);
        write_u32(damagedHeader + 88, read_u32(damagedHeader + 88) ^ 1u);
        write_u32(damagedHeader + 16, 0);
        write_u32(damagedHeader + 16,
            storage::crc32(damagedHeader, read_u32(damagedHeader + 12)));
    }

    storage::PartitionTableModel beforeTable = {};
    const uint8_t index = register_fake(disk, true, true, true, false,
        0, 1024u * 1024u);
    const bool capturedTable = storage::parse_partition_table(index, beforeTable);
    storage::TargetIdentity target = {};
    const bool capturedTarget = storage::capture_target_identity(index, target);
    std::vector<uint8_t> before = disk.bytes;

    storage::GptRepairResult probe = {};
    const storage::GptRepairStatus probed = capturedTarget
        ? storage::probe_gpt_repair(target, probe)
        : storage::GPT_REPAIR_DEVICE_MISSING;
    const storage::GptRepairDirection direction = repairBackup
        ? storage::GPT_REPAIR_BACKUP_FROM_PRIMARY
        : storage::GPT_REPAIR_PRIMARY_FROM_BACKUP;
    check(capturedTable && capturedTarget && probed == storage::GPT_REPAIR_SUCCESS &&
          probe.direction == direction,
          label);

    storage::GptRepairRequest request = {};
    request.targetSnapshot = target;
    request.expectedRegistryGeneration = target.registryGeneration;
    storage::GptRepairPlan plan = {};
    storage::GptRepairResult preparedResult = {};
    const storage::GptRepairStatus prepared = storage::prepare_gpt_repair(
        request, plan, preparedResult);
    check(prepared == storage::GPT_REPAIR_READY_FOR_CONFIRMATION &&
          plan.confirmationReady && disk.writeAttempts == 0 &&
          storage::storage_operation_active(),
          "DM29 repair diagnosis holds a pinned confirmation lease and performs no writes");

    storage::GptRepairResult result = {};
    const storage::GptRepairStatus executed = prepared ==
            storage::GPT_REPAIR_READY_FOR_CONFIRMATION
        ? storage::execute_gpt_repair(plan, result) : prepared;
    const uint64_t damagedArrayLba = repairBackup ? backupArrayLba : 2;
    const uint64_t damagedHeaderLba = repairBackup ? backupHeaderLba : 1;
    storage::PartitionTableModel afterTable = {};
    const bool afterParsed = storage::parse_partition_table(index, afterTable);
    const bool orderedWrites = disk.writeLog.size() == 2 &&
        disk.writeLog[0].lba == damagedArrayLba &&
        disk.writeLog[0].count == arraySectors &&
        disk.writeLog[1].lba == damagedHeaderLba &&
        disk.writeLog[1].count == 1;
    check(executed == storage::GPT_REPAIR_SUCCESS && orderedWrites &&
          result.logicalSectorsWritten == arraySectors + 1 &&
          result.bytesWritten == (arraySectors + 1) * sectorSize &&
          result.flushAttempts == 2 && disk.flushWriteCounts.size() == 2 &&
          disk.flushWriteCounts[0] == 0 && disk.flushWriteCounts[1] == 2,
          "DM29 repair writes the damaged array first, header last, and Flushes before and after publication");
    bool partitionsPreserved = beforeTable.partitionCount == afterTable.partitionCount;
    for (uint16_t i = 0; partitionsPreserved && i < beforeTable.partitionCount; ++i)
        partitionsPreserved = storage::disk_manager_same_partition(
            beforeTable.partitions[i], afterTable.partitions[i]);
    check(afterParsed && afterTable.state == storage::DISK_STATE_VALID_GPT &&
          afterTable.primaryGptValid && afterTable.backupGptValid &&
          afterTable.gptCopiesAgree && !afterTable.gptCopiesConflict &&
          partitionsPreserved &&
          result.authoritativeCopyPreserved &&
          result.partitionIdentitiesPreserved &&
          result.protectiveMbrPreserved && result.partitionDataUntouched &&
          result.finalVerificationPassed,
          "DM29 repair preserves the authoritative copy, partition identity, protective MBR, and partition data");
    check(gpt_repair_diff_is_limited_to_damaged_copy(disk, before,
              damagedArrayLba, static_cast<uint32_t>(arraySectors),
              damagedHeaderLba) &&
          !storage::storage_operation_active(),
          "DM29 byte diff shows that only the damaged GPT metadata ranges changed");
    unregister_fake(index, disk);
}

void run_gpt_repair_tests()
{
    {
        FakeDisk healthy(512, 4096);
        build_gpt(healthy);
        const uint8_t index = register_fake(healthy, true, true, true);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairResult result = {};
        check(storage::probe_gpt_repair(target, result) ==
                  storage::GPT_REPAIR_GPT_HEALTHY && healthy.writeAttempts == 0,
              "DM29 healthy matching GPT pair has no repair action and no writes");
        unregister_fake(index, healthy);
    }

    {
        FakeDisk cancelled(512, 4096);
        build_gpt(cancelled);
        const uint64_t backupHeaderLba = cancelled.sectorCount - 1;
        const uint64_t backupArrayLba = read_u64(
            sector(cancelled, backupHeaderLba) + 72);
        sector(cancelled, backupArrayLba)[56] ^= 0x01;
        const uint8_t index = register_fake(cancelled, true, true, true);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairRequest request = {target,
            target.registryGeneration};
        storage::GptRepairPlan plan = {};
        storage::GptRepairResult result = {};
        const storage::GptRepairStatus prepared = storage::prepare_gpt_repair(
            request, plan, result);
        const bool cancelledPlan = prepared ==
                storage::GPT_REPAIR_READY_FOR_CONFIRMATION &&
            storage::cancel_gpt_repair(plan);
        storage::PartitionTableModel afterCancel = {};
        const bool parsed = storage::parse_partition_table(index, afterCancel);
        check(cancelledPlan && parsed &&
              afterCancel.state == storage::DISK_STATE_GPT_DEGRADED &&
              afterCancel.primaryGptValid && !afterCancel.backupGptValid &&
              cancelled.writeAttempts == 0 && cancelled.flushes == 0 &&
              !storage::storage_operation_active(),
              "DM30 cancelling GPT repair confirmation releases its lease with zero writes or Flushes and leaves degraded state intact");
        unregister_fake(index, cancelled);
    }

    {
        FakeDisk degraded(512, 4096);
        build_gpt(degraded, GptFixture::PrimaryHeaderCrcBad);
        const uint8_t index = register_fake(degraded, true, true, true);
        storage::PartitionTableModel table = {};
        const bool parsed = storage::parse_partition_table(index, table);
        storage::PartitionEntry partition = {};
        const bool havePartition = parsed && find_partition_number(
            table, 1, partition);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::DeletePartitionResult deleteResult = {};
        const storage::DeletePartitionStatus deleteStatus = havePartition
            ? storage::probe_delete_partition(target,
                storage::PARTITION_SCHEME_GPT, partition, deleteResult)
            : storage::DELETE_PARTITION_INVALID_TABLE;
        storage::Fat32FormatRequest formatRequest = make_format_request(
            index, partition, "DM29", 0xD2902900u);
        storage::Fat32FormatResult formatResult = {};
        const storage::Fat32FormatStatus formatStatus = havePartition
            ? storage::probe_fat32_format_partition(formatRequest, formatResult)
            : storage::FAT32_FORMAT_INVALID_TABLE;
        storage::Fat32FormatResult reformatResult = {};
        const storage::Fat32FormatStatus reformatStatus = havePartition
            ? storage::probe_fat32_quick_reformat_partition(formatRequest,
                reformatResult)
            : storage::FAT32_FORMAT_INVALID_TABLE;
        check(havePartition && deleteStatus ==
                  storage::DELETE_PARTITION_GPT_DEGRADED &&
              formatStatus == storage::FAT32_FORMAT_INVALID_TABLE &&
              reformatStatus == storage::FAT32_FORMAT_INVALID_TABLE &&
              degraded.writeAttempts == 0,
              "DM29 degraded GPT requires repair before Delete, Format, or Quick Reformat");
        unregister_fake(index, degraded);
    }

    run_gpt_repair_success_case(512, 4096, GptFixture::BackupHeaderCrcBad,
        true, false,
        "DM29 primary-valid / backup-header-CRC-invalid selects primary authority");
    run_gpt_repair_success_case(512, 4096, GptFixture::PrimaryHeaderCrcBad,
        false, false,
        "DM29 backup-valid / primary-header-CRC-invalid selects backup authority");
    run_gpt_repair_success_case(512, 4096, GptFixture::PrimaryArrayCrcBad,
        false, false,
        "DM29 repairs one invalid primary array CRC from the complete backup copy");
    run_gpt_repair_success_case(512, 4096, GptFixture::Valid,
        true, true,
        "DM29 repairs one invalid backup array CRC from the complete primary copy");
    run_gpt_repair_success_case(4096, 256, GptFixture::BackupHeaderCrcBad,
        true, false,
        "DM29 4Kn backup repair writes whole logical sectors and verifies both copies");
    run_gpt_repair_success_case(4096, 256, GptFixture::PrimaryHeaderCrcBad,
        false, false,
        "DM29 4Kn primary repair writes whole logical sectors and verifies both copies");
    run_gpt_repair_success_case(512, 4096, GptFixture::Valid,
        true, false,
        "DM29 valid primary reconstructs a missing backup header signature",
        false, true);
    run_gpt_repair_success_case(512, 4096, GptFixture::Valid,
        false, false,
        "DM29 valid backup reconstructs a missing primary header signature",
        true, false);
    run_gpt_repair_success_case(512, 4096, GptFixture::Valid,
        true, false,
        "DM29 active partition-entry corruption is reconstructed from authority",
        false, false, true);
    run_gpt_repair_success_case(512, 4096, GptFixture::Valid,
        true, false,
        "DM29 entry-array CRC field corruption reconstructs the complete backup copy",
        false, false, false, true);

    {
        const uint64_t largeSectors = 10ull * 1024u * 1024u * 1024u / 512u;
        FakeDisk large(512, largeSectors, false);
        build_gpt(large);
        const uint64_t primaryArrayLba = read_u64(sector(large, 1) + 72);
        const uint64_t backupHeaderLba = large.sectorCount - 1;
        const uint64_t backupArrayLba = read_u64(
            sector(large, backupHeaderLba) + 72);
        const uint32_t arrayBytes = read_u32(sector(large, 1) + 80) *
                                    read_u32(sector(large, 1) + 84);
        const uint32_t arraySectors = (arrayBytes + large.sectorSize - 1) /
                                      large.sectorSize;
        std::vector<uint8_t> entries(arrayBytes);
        for (uint32_t i = 0; i < arraySectors; ++i) {
            const size_t offset = static_cast<size_t>(i) * large.sectorSize;
            const size_t amount = arrayBytes - offset < large.sectorSize
                ? arrayBytes - offset : large.sectorSize;
            std::memcpy(entries.data() + offset,
                        sector(large, primaryArrayLba + i), amount);
        }
        const uint64_t middleStart = largeSectors / 2;
        const uint64_t finalStart = read_u64(sector(large, 1) + 48) - 1024;
        for (uint16_t slot = 1; slot < 3; ++slot) {
            uint8_t* entry = entries.data() + static_cast<size_t>(slot) * 128;
            std::memset(entry, 0, 128);
            entry[0] = 0x28;
            for (uint8_t i = 0; i < 16; ++i)
                entry[16 + i] = static_cast<uint8_t>(0x40 + slot * 16 + i);
            const uint64_t start = slot == 1 ? middleStart : finalStart;
            write_u64(entry + 32, start);
            write_u64(entry + 40, start + 63);
        }
        for (uint32_t i = 0; i < arraySectors; ++i) {
            const size_t offset = static_cast<size_t>(i) * large.sectorSize;
            const size_t amount = arrayBytes - offset < large.sectorSize
                ? arrayBytes - offset : large.sectorSize;
            std::memcpy(sector(large, primaryArrayLba + i),
                        entries.data() + offset, amount);
            std::memcpy(sector(large, backupArrayLba + i),
                        entries.data() + offset, amount);
        }
        refresh_gpt_fixture_crcs(large);
        sector(large, backupHeaderLba)[16] ^= 0x80;

        storage::PartitionTableModel beforeTable = {};
        const uint8_t index = register_fake(large, true, true, true,
            false, 0, 1024u * 1024u);
        const bool beforeParsed = storage::parse_partition_table(index, beforeTable);
        const uint64_t firstStart = beforeTable.partitionCount
            ? beforeTable.partitions[0].startLba : 0;
        for (uint32_t i = 0; i < large.sectorSize; ++i) {
            sector(large, firstStart)[i] = 0xA7;
            sector(large, middleStart)[i] = 0xB6;
            sector(large, finalStart)[i] = 0xC5;
        }
        const std::vector<uint8_t> mbrBefore = large.sparseMbr;
        const std::vector<uint8_t> firstCanary =
            std::vector<uint8_t>(sector(large, firstStart),
                                 sector(large, firstStart) + large.sectorSize);
        const std::vector<uint8_t> middleCanary =
            std::vector<uint8_t>(sector(large, middleStart),
                                 sector(large, middleStart) + large.sectorSize);
        const std::vector<uint8_t> finalCanary =
            std::vector<uint8_t>(sector(large, finalStart),
                                 sector(large, finalStart) + large.sectorSize);
        const std::unordered_map<uint64_t, std::vector<uint8_t>> beforeSparse =
            large.sparseSectors;
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairRequest request = {target, target.registryGeneration};
        storage::GptRepairPlan plan = {};
        storage::GptRepairResult result = {};
        const uint32_t readsBeforeRepair = large.reads;
        const storage::GptRepairStatus prepared = storage::prepare_gpt_repair(
            request, plan, result);
        const storage::GptRepairStatus repaired = prepared ==
                storage::GPT_REPAIR_READY_FOR_CONFIRMATION
            ? storage::execute_gpt_repair(plan, result) : prepared;
        const uint32_t operationReadSectors = large.reads - readsBeforeRepair;
        bool onlyBackupMetadataChanged = true;
        for (const auto& oldSector : beforeSparse) {
            auto current = large.sparseSectors.find(oldSector.first);
            const bool same = current != large.sparseSectors.end() &&
                              current->second == oldSector.second;
            const bool allowed =
                (oldSector.first >= backupArrayLba &&
                 oldSector.first < backupArrayLba + arraySectors) ||
                oldSector.first == backupHeaderLba;
            if (!same && !allowed) onlyBackupMetadataChanged = false;
        }
        for (const auto& current : large.sparseSectors) {
            if (beforeSparse.find(current.first) != beforeSparse.end()) continue;
            const bool allowed =
                (current.first >= backupArrayLba &&
                 current.first < backupArrayLba + arraySectors) ||
                current.first == backupHeaderLba;
            if (allowed && !current.second.empty()) {
                // A previously implicit zero sector may only be materialized
                // inside the exact damaged metadata range.
            } else if (!allowed) {
                onlyBackupMetadataChanged = false;
            }
        }
        storage::PartitionTableModel afterTable = {};
        const bool afterParsed = storage::parse_partition_table(index, afterTable);
        bool samePartitions = beforeTable.partitionCount == 3 &&
            afterTable.partitionCount == beforeTable.partitionCount;
        for (uint16_t i = 0; samePartitions && i < beforeTable.partitionCount; ++i)
            samePartitions = storage::disk_manager_same_partition(
                beforeTable.partitions[i], afterTable.partitions[i]);
        check(beforeParsed && repaired == storage::GPT_REPAIR_SUCCESS &&
              operationReadSectors < 2048 && large.writeLog.size() == 2 &&
              large.writeLog[0].lba == backupArrayLba &&
              large.writeLog[0].count == arraySectors &&
              large.writeLog[1].lba == backupHeaderLba &&
              result.logicalSectorsWritten == arraySectors + 1 &&
              result.bytesWritten == (arraySectors + 1) * large.sectorSize &&
              afterParsed && afterTable.gptCopiesAgree && samePartitions &&
              onlyBackupMetadataChanged && large.sparseMbr == mbrBefore &&
              std::equal(firstCanary.begin(), firstCanary.end(),
                  sector(large, firstStart)) &&
              std::equal(middleCanary.begin(), middleCanary.end(),
                  sector(large, middleStart)) &&
              std::equal(finalCanary.begin(), finalCanary.end(),
                  sector(large, finalStart)),
              "DM29 10 GiB sparse repair is metadata-bounded, writes 33 GPT sectors, and preserves first/middle/final partition canaries");
        std::printf("DM29 GPT repair 10 GiB sparse proof: read_sectors=%u write_sectors=%u bytes_written=%llu flushes=%u\n",
            operationReadSectors, result.logicalSectorsWritten,
            static_cast<unsigned long long>(result.bytesWritten),
            result.flushAttempts);
        unregister_fake(index, large);
    }

    {
        FakeDisk three(512, 8192);
        build_gpt_three_partitions(three);
        std::memset(sector(three, three.sectorCount - 1), 0, 8);
        const uint8_t index = register_fake(three, true, true, true, false,
            0, 1024u * 1024u);
        storage::PartitionTableModel beforeTable = {};
        storage::parse_partition_table(index, beforeTable);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairRequest request = {target, target.registryGeneration};
        storage::GptRepairPlan plan = {};
        storage::GptRepairResult result = {};
        const storage::GptRepairStatus prepared = storage::prepare_gpt_repair(
            request, plan, result);
        const storage::GptRepairStatus repaired = prepared ==
                storage::GPT_REPAIR_READY_FOR_CONFIRMATION
            ? storage::execute_gpt_repair(plan, result) : prepared;
        storage::PartitionTableModel afterTable = {};
        const bool parsed = storage::parse_partition_table(index, afterTable);
        bool same = beforeTable.partitionCount == 3 &&
            afterTable.partitionCount == beforeTable.partitionCount;
        for (uint16_t i = 0; same && i < beforeTable.partitionCount; ++i)
            same = storage::disk_manager_same_partition(
                beforeTable.partitions[i], afterTable.partitions[i]);
        check(repaired == storage::GPT_REPAIR_SUCCESS && parsed && same &&
              afterTable.gptCopiesAgree && result.partitionIdentitiesPreserved,
              "DM29 three-partition repair preserves every entry identity and ordering");
        unregister_fake(index, three);
    }

    {
        FakeDisk damaged(512, 4096);
        build_gpt(damaged);
        std::memset(sector(damaged, damaged.sectorCount - 1), 0, 8);
        const uint8_t index = register_fake(damaged, true, true, true);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairResult result = {};
        check(storage::probe_gpt_repair(target, result) ==
                  storage::GPT_REPAIR_SUCCESS &&
              result.damagedCopyState == storage::GPT_COPY_NOT_PRESENT,
              "DM29 missing backup signature is a repairable damaged-copy state when primary is valid");
        unregister_fake(index, damaged);
    }

    {
        FakeDisk bothBad(512, 4096);
        build_gpt(bothBad, GptFixture::BothArrayCrcBad);
        const uint8_t index = register_fake(bothBad, true, true, true);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairResult result = {};
        check(storage::probe_gpt_repair(target, result) ==
                  storage::GPT_REPAIR_NO_AUTHORITATIVE_COPY &&
              bothBad.writeAttempts == 0,
              "DM29 both-invalid GPT has no automatic repair source");
        unregister_fake(index, bothBad);
    }

    {
        FakeDisk conflict(512, 4096);
        build_gpt(conflict, GptFixture::CopiesDisagree);
        storage::PartitionTableModel model = {};
        const uint8_t index = register_fake(conflict, true, true, true);
        const bool parsed = storage::parse_partition_table(index, model);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairResult result = {};
        check(parsed && model.gptCopiesConflict && model.partitionCount == 0 &&
              storage::probe_gpt_repair(target, result) ==
                  storage::GPT_REPAIR_CONFLICT && conflict.writeAttempts == 0,
              "DM29 valid but conflicting copies withhold partitions and require manual recovery");
        unregister_fake(index, conflict);
    }

    {
        FakeDisk arrayConflict(512, 4096);
        build_gpt(arrayConflict);
        const uint64_t backupHeaderLba = arrayConflict.sectorCount - 1;
        const uint64_t backupArrayLba = read_u64(
            sector(arrayConflict, backupHeaderLba) + 72);
        uint8_t* backupArray = sector(arrayConflict, backupArrayLba);
        backupArray[16] ^= 0x40; // A different, still nonzero unique partition GUID.
        const uint32_t entryCount = read_u32(
            sector(arrayConflict, backupHeaderLba) + 80);
        const uint32_t entrySize = read_u32(
            sector(arrayConflict, backupHeaderLba) + 84);
        write_u32(sector(arrayConflict, backupHeaderLba) + 88,
            storage::crc32(backupArray,
                static_cast<size_t>(entryCount) * entrySize));
        write_u32(sector(arrayConflict, backupHeaderLba) + 16, 0);
        write_u32(sector(arrayConflict, backupHeaderLba) + 16,
            storage::crc32(sector(arrayConflict, backupHeaderLba), 92));
        const uint8_t index = register_fake(arrayConflict, true, true, true);
        storage::PartitionTableModel model = {};
        const bool parsed = storage::parse_partition_table(index, model);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairResult result = {};
        check(parsed && model.primaryGptValid && model.backupGptValid &&
              model.primaryGptCopyState == storage::GPT_COPY_VALID &&
              model.backupGptCopyState == storage::GPT_COPY_VALID &&
              model.gptCopiesConflict && model.partitionCount == 0 &&
              storage::probe_gpt_repair(target, result) ==
                  storage::GPT_REPAIR_CONFLICT && arrayConflict.writeAttempts == 0,
              "DM29 CRC-valid split-brain partition arrays are a conflict with no authority");
        unregister_fake(index, arrayConflict);
    }

    {
        FakeDisk readOnly(512, 4096);
        build_gpt(readOnly, GptFixture::BackupHeaderCrcBad);
        const uint8_t index = register_fake(readOnly, false, false, false);
        storage::PartitionTableModel readable = {};
        const bool parsed = storage::parse_partition_table(index, readable);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairResult result = {};
        check(parsed && readable.state == storage::DISK_STATE_GPT_DEGRADED &&
              readable.primaryGptValid && readable.partitionCount == 1 &&
              storage::probe_gpt_repair(target, result) ==
                  storage::GPT_REPAIR_READ_ONLY && readOnly.writeAttempts == 0,
              "DM29 degraded read-only layout remains readable while repair is blocked");
        unregister_fake(index, readOnly);
    }

    {
        FakeDisk mounted(512, 4096);
        build_gpt(mounted, GptFixture::BackupHeaderCrcBad);
        const uint8_t index = register_fake(mounted, true, true, true);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairRequest request = {target, target.registryGeneration};
        storage::GptRepairPlan plan = {};
        storage::GptRepairResult result = {};
        const storage::GptRepairStatus prepared = storage::prepare_gpt_repair(
            request, plan, result);
        vfs::test_set_mount(7, true, index, "/data");
        const storage::GptRepairStatus executed = prepared ==
                storage::GPT_REPAIR_READY_FOR_CONFIRMATION
            ? storage::execute_gpt_repair(plan, result) : prepared;
        check(prepared == storage::GPT_REPAIR_READY_FOR_CONFIRMATION &&
              executed == storage::GPT_REPAIR_MOUNTED && mounted.writeAttempts == 0,
              "DM29 mounted-volume change after diagnosis blocks repair before any write");
        vfs::test_clear_mounts();
        unregister_fake(index, mounted);
    }

    {
        FakeDisk bootDisk(512, 4096), unknownBoot(512, 4096), nvme(512, 4096);
        build_gpt(bootDisk, GptFixture::BackupHeaderCrcBad);
        build_gpt(unknownBoot, GptFixture::BackupHeaderCrcBad);
        build_gpt(nvme, GptFixture::BackupHeaderCrcBad);
        const uint8_t bootIndex = register_fake(bootDisk, true, true, true,
            false, 0, 0, block::BOOT_PROVENANCE_BOOT_BACKING);
        const uint8_t unknownIndex = register_fake(unknownBoot, true, true, true,
            false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN);
        const uint8_t nvmeIndex = register_fake(nvme, false, false, false,
            false, 0, 0, block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT,
            block::BDEV_NVME);
        storage::TargetIdentity bootTarget = {}, unknownTarget = {}, nvmeTarget = {};
        storage::capture_target_identity(bootIndex, bootTarget);
        storage::capture_target_identity(unknownIndex, unknownTarget);
        storage::capture_target_identity(nvmeIndex, nvmeTarget);
        storage::GptRepairResult bootResult = {}, unknownResult = {}, nvmeResult = {};
        storage::DeviceCapabilities nvmeCapabilities = {};
        const bool nvmeReadOnly = storage::query_device_capabilities(
            nvmeIndex, nvmeCapabilities) && nvmeCapabilities.readable &&
            !nvmeCapabilities.writable;
        check(storage::probe_gpt_repair(bootTarget, bootResult) ==
                  storage::GPT_REPAIR_BOOT_BACKING &&
              storage::probe_gpt_repair(unknownTarget, unknownResult) ==
                  storage::GPT_REPAIR_BOOT_IDENTITY_UNKNOWN && nvmeReadOnly &&
              storage::probe_gpt_repair(nvmeTarget, nvmeResult) ==
                  storage::GPT_REPAIR_READ_ONLY && bootDisk.writeAttempts == 0 &&
              unknownBoot.writeAttempts == 0 && nvme.writeAttempts == 0,
              "DM29 boot, unknown boot provenance, and read-only NVMe gates never issue repair writes");
        unregister_fake(bootIndex, bootDisk);
        unregister_fake(unknownIndex, unknownBoot);
        unregister_fake(nvmeIndex, nvme);
    }

    {
        FakeDisk geometry(512, 4096);
        build_gpt(geometry);
        write_u64(sector(geometry, 1) + 32, geometry.sectorCount - 2);
        refresh_gpt_fixture_crcs(geometry);
        const uint8_t index = register_fake(geometry, true, true, true);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairResult result = {};
        check(storage::probe_gpt_repair(target, result) ==
                  storage::GPT_REPAIR_GEOMETRY_MISMATCH &&
              geometry.writeAttempts == 0,
              "DM29 device-size/peer-LBA mismatch is reported and never relocated automatically");
        unregister_fake(index, geometry);
    }

    {
        FakeDisk stale(512, 4096);
        build_gpt(stale, GptFixture::BackupHeaderCrcBad);
        const uint8_t index = register_fake(stale, true, true, true);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairRequest request = {target, target.registryGeneration};
        storage::GptRepairPlan plan = {};
        storage::GptRepairResult result = {};
        const storage::GptRepairStatus prepared = storage::prepare_gpt_repair(
            request, plan, result);
        sector(stale, 2)[128 + 16] ^= 0x02;
        refresh_gpt_fixture_crcs(stale);
        const storage::GptRepairStatus executed = prepared ==
                storage::GPT_REPAIR_READY_FOR_CONFIRMATION
            ? storage::execute_gpt_repair(plan, result) : prepared;
        check(executed == storage::GPT_REPAIR_STALE_SNAPSHOT &&
              stale.writeAttempts == 0 && !storage::storage_operation_active(),
              "DM29 changed authoritative fingerprint after confirmation aborts without writes");
        unregister_fake(index, stale);
    }

    {
        FakeDisk interrupted(512, 4096);
        build_gpt(interrupted, GptFixture::BackupHeaderCrcBad);
        const std::vector<uint8_t> original = interrupted.bytes;
        const uint8_t index = register_fake(interrupted, true, true, true,
            false, 0, 1024u * 1024u);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairRequest request = {target, target.registryGeneration};
        storage::GptRepairPlan plan = {};
        storage::GptRepairResult result = {};
        const storage::GptRepairStatus prepared = storage::prepare_gpt_repair(
            request, plan, result);
        interrupted.failWriteAtCall1 = interrupted.writeAttempts + 2;
        const storage::GptRepairStatus failed = prepared ==
                storage::GPT_REPAIR_READY_FOR_CONFIRMATION
            ? storage::execute_gpt_repair(plan, result) : prepared;
        storage::PartitionTableModel afterFailure = {};
        const bool stillDegraded = storage::parse_partition_table(
            index, afterFailure) &&
            afterFailure.state == storage::DISK_STATE_GPT_DEGRADED &&
            afterFailure.primaryGptValid && !afterFailure.backupGptValid;
        const uint64_t backupHeaderLba = interrupted.sectorCount - 1;
        const uint64_t backupArrayLba = read_u64(
            sector(interrupted, backupHeaderLba) + 72);
        check(prepared == storage::GPT_REPAIR_READY_FOR_CONFIRMATION &&
              failed == storage::GPT_REPAIR_IO_FAILED && stillDegraded &&
              result.finalStateUncertain &&
              interrupted.writeLog.size() == 2 &&
              interrupted.writeLog[0].lba == backupArrayLba &&
              interrupted.writeLog[1].lba == backupHeaderLba &&
              std::equal(interrupted.bytes.begin() + interrupted.sectorSize,
                  interrupted.bytes.begin() + 34u * interrupted.sectorSize,
                  original.begin() + interrupted.sectorSize),
              "DM29 interruption at backup-header publication preserves primary authority and remains degraded");

        interrupted.failWriteAtCall1 = 0;
        storage::TargetIdentity retryTarget = {};
        storage::capture_target_identity(index, retryTarget);
        storage::GptRepairRequest retryRequest = {
            retryTarget, retryTarget.registryGeneration};
        storage::GptRepairPlan retryPlan = {};
        storage::GptRepairResult retryResult = {};
        const storage::GptRepairStatus retryPrepared = storage::prepare_gpt_repair(
            retryRequest, retryPlan, retryResult);
        const storage::GptRepairStatus retried = retryPrepared ==
                storage::GPT_REPAIR_READY_FOR_CONFIRMATION
            ? storage::execute_gpt_repair(retryPlan, retryResult) : retryPrepared;
        check(retried == storage::GPT_REPAIR_SUCCESS &&
              retryResult.finalVerificationPassed,
              "DM29 retry after header-write interruption succeeds from unchanged authority");
        unregister_fake(index, interrupted);
    }

    {
        FakeDisk corruptVerification(512, 4096);
        build_gpt(corruptVerification, GptFixture::BackupHeaderCrcBad);
        const uint8_t index = register_fake(corruptVerification, true, true, true,
            false, 0, 1024u * 1024u);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairRequest request = {target, target.registryGeneration};
        storage::GptRepairPlan plan = {};
        storage::GptRepairResult result = {};
        const storage::GptRepairStatus prepared = storage::prepare_gpt_repair(
            request, plan, result);
        corruptVerification.corruptWriteLbaOnce = plan.damagedEntryArrayLba;
        corruptVerification.corruptWritePending = true;
        const storage::GptRepairStatus failed = prepared ==
                storage::GPT_REPAIR_READY_FOR_CONFIRMATION
            ? storage::execute_gpt_repair(plan, result) : prepared;
        storage::PartitionTableModel afterFailure = {};
        const bool degraded = storage::parse_partition_table(
            index, afterFailure) &&
            afterFailure.state == storage::DISK_STATE_GPT_DEGRADED &&
            afterFailure.primaryGptValid && !afterFailure.backupGptValid;
        check(failed == storage::GPT_REPAIR_VERIFICATION_FAILED && degraded &&
              corruptVerification.writeLog.size() == 1 &&
              corruptVerification.writeLog[0].lba == plan.damagedEntryArrayLba &&
              result.finalStateUncertain && !result.finalVerificationPassed,
              "DM29 corrupted array read-back stops before header publication and never reports Healthy");
        corruptVerification.corruptWritePending = false;
        storage::TargetIdentity retryTarget = {};
        storage::capture_target_identity(index, retryTarget);
        storage::GptRepairRequest retryRequest = {
            retryTarget, retryTarget.registryGeneration};
        storage::GptRepairPlan retryPlan = {};
        storage::GptRepairResult retryResult = {};
        const storage::GptRepairStatus retryPrepared = storage::prepare_gpt_repair(
            retryRequest, retryPlan, retryResult);
        const storage::GptRepairStatus retried = retryPrepared ==
                storage::GPT_REPAIR_READY_FOR_CONFIRMATION
            ? storage::execute_gpt_repair(retryPlan, retryResult) : retryPrepared;
        check(retried == storage::GPT_REPAIR_SUCCESS &&
              retryResult.finalVerificationPassed,
              "DM29 array-verification failure is recoverable by a fresh confirmed retry");
        unregister_fake(index, corruptVerification);
    }

    {
        FakeDisk flushFailure(512, 4096);
        build_gpt(flushFailure, GptFixture::BackupHeaderCrcBad);
        const uint8_t index = register_fake(flushFailure, true, true, true,
            false, 0, 1024u * 1024u);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairRequest request = {target, target.registryGeneration};
        storage::GptRepairPlan plan = {};
        storage::GptRepairResult result = {};
        const storage::GptRepairStatus prepared = storage::prepare_gpt_repair(
            request, plan, result);
        flushFailure.failFlushAtCall = flushFailure.flushes + 2;
        const storage::GptRepairStatus failed = prepared ==
                storage::GPT_REPAIR_READY_FOR_CONFIRMATION
            ? storage::execute_gpt_repair(plan, result) : prepared;
        check(failed == storage::GPT_REPAIR_FLUSH_FAILED &&
              result.flushAttempts == 2 && result.writeMayHaveReachedMedia &&
              !result.finalVerificationPassed && flushFailure.writeLog.size() == 2 &&
              !storage::storage_operation_active(),
              "DM29 failed post-publication Flush prevents a durable-success claim");
        unregister_fake(index, flushFailure);
    }

    {
        FakeDisk diskA(512, 4096), diskB(512, 4096);
        build_gpt(diskA, GptFixture::BackupHeaderCrcBad);
        build_gpt(diskB, GptFixture::BackupHeaderCrcBad);
        const uint8_t indexA = register_fake(diskA, true, true, true);
        storage::TargetIdentity targetA = {};
        storage::capture_target_identity(indexA, targetA);
        storage::GptRepairRequest request = {targetA, targetA.registryGeneration};
        storage::GptRepairPlan plan = {};
        storage::GptRepairResult result = {};
        const storage::GptRepairStatus prepared = storage::prepare_gpt_repair(
            request, plan, result);
        block::mark_device_offline(indexA, diskA.registrationId);
        const uint8_t indexB = register_fake(diskB, true, true, true);
        const storage::GptRepairStatus executed = prepared ==
                storage::GPT_REPAIR_READY_FOR_CONFIRMATION
            ? storage::execute_gpt_repair(plan, result) : prepared;
        check(executed == storage::GPT_REPAIR_IDENTITY_CHANGED &&
              diskB.writeAttempts == 0 &&
              !storage::storage_operation_active(),
              "DM29 replacement disk with the same capacity cannot receive a stale repair request");
        unregister_fake(indexB, diskB);
        g_fakeDisks[diskA.driverId] = nullptr;
    }

    {
        FakeDisk disk(512, 4096), replacement(512, 4096);
        build_gpt(disk, GptFixture::BackupHeaderCrcBad);
        build_gpt(replacement);
        const std::vector<uint8_t> before = disk.bytes;
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 512);
        disk.replacementOnRemoval = &replacement;
        disk.removeOnWriteAtCall = 2;
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::GptRepairRequest request = {target, target.registryGeneration};
        storage::GptRepairPlan plan = {};
        storage::GptRepairResult interrupted = {};
        const storage::GptRepairStatus prepared = storage::prepare_gpt_repair(
            request, plan, interrupted);
        const storage::GptRepairStatus failed = prepared ==
                storage::GPT_REPAIR_READY_FOR_CONFIRMATION
            ? storage::execute_gpt_repair(plan, interrupted) : prepared;
        const bool interruptedSafely = failed == storage::GPT_REPAIR_IO_FAILED &&
            interrupted.writeMayHaveReachedMedia && interrupted.finalStateUncertain &&
            disk.replacementRegisteredDuringRemoval && replacement.writeAttempts == 0 &&
            std::equal(disk.bytes.begin() + disk.sectorSize,
                disk.bytes.begin() + 34u * disk.sectorSize,
                before.begin() + disk.sectorSize);
        check(interruptedSafely,
              "DM29 interrupted backup-array repair keeps authoritative primary and protects replacement media");
        if (disk.replacementIndex != 0xFF) {
            unregister_fake(disk.replacementIndex, replacement);
            disk.replacementIndex = 0xFF;
        }
        disk.removeOnWriteAtCall = 0;
        disk.replacementOnRemoval = nullptr;
        const uint8_t retryIndex = register_fake(disk, true, true, true,
            false, 0, 1024u * 1024u);
        storage::TargetIdentity retryTarget = {};
        storage::capture_target_identity(retryIndex, retryTarget);
        storage::GptRepairRequest retryRequest = {
            retryTarget, retryTarget.registryGeneration};
        storage::GptRepairPlan retryPlan = {};
        storage::GptRepairResult retryResult = {};
        const storage::GptRepairStatus retryPrepared = storage::prepare_gpt_repair(
            retryRequest, retryPlan, retryResult);
        const storage::GptRepairStatus retried = retryPrepared ==
                storage::GPT_REPAIR_READY_FOR_CONFIRMATION
            ? storage::execute_gpt_repair(retryPlan, retryResult) : retryPrepared;
        check(retried == storage::GPT_REPAIR_SUCCESS &&
              retryResult.finalVerificationPassed && replacement.writeAttempts == 0,
              "DM29 repair retry succeeds from the untouched authoritative GPT copy");
        unregister_fake(retryIndex, disk);
        g_fakeDisks[disk.driverId] = nullptr;
    }
}

void run_partition_wipe_tests()
{
    const int checksBefore = g_checks;
    const int failuresBefore = g_failures;

    {
        FakeDisk disk(512, 128);
        prepare_wipe_mbr(disk, 8, 5, 24, 7);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry selected = {};
        const bool parsed = parse_first_partition(index, table, selected);
        const std::vector<uint8_t> before = disk.bytes;
        storage::PartitionWipeRequest request =
            make_partition_wipe_request(index, selected);
        storage::PartitionWipeJob job = {};
        const storage::PartitionWipeState admitted =
            storage::begin_partition_wipe_job(job, request);
        storage::PartitionWipeRequest changedSelection = request;
        changedSelection.targetSnapshot.globalIndex = 0xFE;
        changedSelection.partitionSnapshot.startLba += 1;
        const storage::PartitionWipeState duplicateBegin =
            storage::begin_partition_wipe_job(job, changedSelection);
        const storage::PartitionWipeState firstStep =
            storage::step_partition_wipe_job(job);
        const bool boundedFirstBatch = firstStep == storage::PARTITION_WIPE_RUNNING &&
            job.result.sectorsWritten == 2 && job.result.progressPercent == 40 &&
            disk.writeLog.size() == 1 && disk.writeLog[0].lba == 8 &&
            disk.writeLog[0].count == 2;
        storage::PartitionWipeState terminal = firstStep;
        while (terminal == storage::PARTITION_WIPE_RUNNING)
            terminal = storage::step_partition_wipe_job(job);
        storage::PartitionTableModel afterTable = {};
        const bool tableStillValid = storage::parse_partition_table(index,
            afterTable) && afterTable.state == storage::DISK_STATE_VALID_MBR &&
            afterTable.partitionCount == 2;
        check(parsed && admitted == storage::PARTITION_WIPE_RUNNING &&
              duplicateBegin == storage::PARTITION_WIPE_RUNNING &&
              job.request.targetSnapshot.globalIndex == index &&
              job.request.partitionSnapshot.startLba == selected.startLba &&
              boundedFirstBatch && terminal == storage::PARTITION_WIPE_COMPLETED &&
              job.result.progressPercent == 100 && job.result.sectorsWritten == 5 &&
              job.result.bytesWritten == 5u * 512u && job.result.flushAttempted &&
              job.result.durabilityConfirmed && job.result.ownershipReleased &&
              job.lease.ownerToken == 0 && wipe_partition_is_zero(disk, selected) &&
              bytes_outside_partition_unchanged(disk, before, selected) &&
              tableStillValid && !storage::storage_operation_active(),
              "DM34 valid 512-byte MBR wipe uses an immutable target, a 2/2/1 final batch, durable completion, and preserves the full MBR, neighbor, and guard ranges");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 1024);
        build_gpt_three_partitions(disk);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 12u * 512u);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry selected = {};
        const bool parsed = parse_first_partition(index, table, selected);
        for (uint64_t offset = 0; offset < selected.sectorCount; ++offset)
            std::memset(sector(disk, selected.startLba + offset), 0x5B,
                        disk.sectorSize);
        const std::vector<uint8_t> before = disk.bytes;
        storage::PartitionWipeJob job = {};
        const storage::PartitionWipeState admitted =
            storage::begin_partition_wipe_job(job,
                make_partition_wipe_request(index, selected));
        storage::PartitionWipeState terminal = admitted;
        while (terminal == storage::PARTITION_WIPE_RUNNING)
            terminal = storage::step_partition_wipe_job(job);
        const bool allWritesInside = std::all_of(disk.writeLog.begin(),
            disk.writeLog.end(), [&](const FakeWriteRecord& write) {
                return write.lba >= selected.startLba &&
                    write.lba + write.count - 1 <= selected.endLba;
            });
        check(parsed && table.state == storage::DISK_STATE_VALID_GPT &&
              admitted == storage::PARTITION_WIPE_RUNNING &&
              terminal == storage::PARTITION_WIPE_COMPLETED &&
              job.result.sectorsWritten == selected.sectorCount &&
              job.result.progressPercent == 100 && allWritesInside &&
              wipe_partition_is_zero(disk, selected) &&
              bytes_outside_partition_unchanged(disk, before, selected) &&
              disk.writeLog.back().count < disk.writeLog.front().count,
              "DM34 GPT wipe zeroes the complete selected extent with a short last batch and leaves both GPT copies, the protective MBR, peers, and guards byte-identical");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(4096, 96);
        prepare_wipe_mbr(disk, 4, 7, 20, 5);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 4096, 8192u);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry selected = {};
        const bool parsed = parse_first_partition(index, table, selected);
        const std::vector<uint8_t> before = disk.bytes;
        storage::PartitionWipeJob job = {};
        const storage::PartitionWipeState admitted =
            storage::begin_partition_wipe_job(job,
                make_partition_wipe_request(index, selected));
        storage::PartitionWipeState terminal = admitted;
        while (terminal == storage::PARTITION_WIPE_RUNNING)
            terminal = storage::step_partition_wipe_job(job);
        check(parsed && admitted == storage::PARTITION_WIPE_RUNNING &&
              terminal == storage::PARTITION_WIPE_COMPLETED &&
              job.result.logicalSectorSize == 4096 &&
              job.result.totalBytes == 7u * 4096u &&
              job.result.bytesWritten == job.result.totalBytes &&
              job.result.sectorsWritten == 7 && disk.writeLog.size() == 4 &&
              disk.writeLog.back().count == 1 &&
              wipe_partition_is_zero(disk, selected) &&
              bytes_outside_partition_unchanged(disk, before, selected),
              "DM34 4Kn wipe honors 4096-byte alignment and byte counts across 2/2/2/1 sector batches");
        unregister_fake(index, disk);
    }

    {
        FakeDisk readOnly(512, 64);
        prepare_wipe_mbr(readOnly, 8, 5, 24, 7);
        const uint8_t index = register_fake(readOnly, false, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        const bool parsed = parse_first_partition(index, table, partition);
        storage::PartitionWipeJob job = {};
        const storage::PartitionWipeState state = storage::begin_partition_wipe_job(
            job, make_partition_wipe_request(index, partition));
        check(parsed && state == storage::PARTITION_WIPE_NOT_ADMITTED &&
              job.result.reason == storage::PARTITION_WIPE_REASON_READ_ONLY &&
              readOnly.writeAttempts == 0 && readOnly.flushes == 0 &&
              job.result.ownershipReleased && !storage::storage_operation_active(),
              "DM34 read-only media is rejected before writes and releases its acquired ownership");
        unregister_fake(index, readOnly);
    }

    {
        FakeDisk nvme(512, 64);
        prepare_wipe_mbr(nvme, 8, 5, 24, 7);
        const uint8_t index = register_fake(nvme, true, true, true,
            false, 0, 0, block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT,
            block::BDEV_NVME);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        const bool parsed = parse_first_partition(index, table, partition);
        storage::PartitionWipeJob job = {};
        const storage::PartitionWipeState state = storage::begin_partition_wipe_job(
            job, make_partition_wipe_request(index, partition));
        check(parsed && state == storage::PARTITION_WIPE_NOT_ADMITTED &&
              job.result.reason == storage::PARTITION_WIPE_REASON_UNSUPPORTED_TRANSPORT &&
              nvme.writeAttempts == 0 && nvme.flushes == 0 &&
              job.result.ownershipReleased,
              "DM34 refuses NVMe even when a fixture supplies write and Flush callbacks");
        unregister_fake(index, nvme);
    }

    {
        FakeDisk ahci(512, 64), usb(512, 64);
        prepare_wipe_mbr(ahci, 8, 5, 24, 7);
        prepare_wipe_mbr(usb, 8, 5, 24, 7);
        const uint8_t ahciIndex = register_fake(ahci, true, true, true,
            false, 0, 1024u, block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT,
            block::BDEV_AHCI);
        const uint8_t usbIndex = register_wipe_usb_fake(usb);
        storage::PartitionTableModel ahciTable = {}, usbTable = {};
        storage::PartitionEntry ahciPartition = {}, usbPartition = {};
        const bool parsed = parse_first_partition(ahciIndex, ahciTable,
            ahciPartition) && parse_first_partition(usbIndex, usbTable,
            usbPartition);
        storage::PartitionWipeJob ahciJob = {}, usbJob = {};
        const storage::PartitionWipeState ahciState =
            storage::begin_partition_wipe_job(ahciJob,
                make_partition_wipe_request(ahciIndex, ahciPartition));
        storage::request_partition_wipe_stop(ahciJob);
        const storage::PartitionWipeState ahciStopped =
            storage::step_partition_wipe_job(ahciJob);
        const storage::PartitionWipeState usbState =
            storage::begin_partition_wipe_job(usbJob,
                make_partition_wipe_request(usbIndex, usbPartition));
        storage::request_partition_wipe_stop(usbJob);
        const storage::PartitionWipeState usbStopped =
            storage::step_partition_wipe_job(usbJob);
        check(parsed && ahciState == storage::PARTITION_WIPE_RUNNING &&
              usbState == storage::PARTITION_WIPE_RUNNING &&
              ahciStopped == storage::PARTITION_WIPE_STOPPED &&
              usbStopped == storage::PARTITION_WIPE_STOPPED &&
              usb.flushes == 0 && usb.writeAttempts == 0 &&
              ahci.writeAttempts == 0,
              "DM34 admits AHCI and USB only with write support and a successful known USB Synchronize Cache contract");
        unregister_fake(ahciIndex, ahci);
        unregister_fake(usbIndex, usb);
    }

    {
        FakeDisk disk(512, 64);
        prepare_wipe_mbr(disk, 8, 5, 24, 7);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        const bool parsed = parse_first_partition(index, table, partition);
        storage::PartitionWipeRequest zeroLength =
            make_partition_wipe_request(index, partition);
        zeroLength.partitionSnapshot.sectorCount = 0;
        storage::PartitionWipeJob zeroJob = {};
        const storage::PartitionWipeState zeroState =
            storage::begin_partition_wipe_job(zeroJob, zeroLength);
        storage::PartitionWipeRequest outOfBounds =
            make_partition_wipe_request(index, partition);
        outOfBounds.partitionSnapshot.endLba = disk.sectorCount;
        outOfBounds.partitionSnapshot.sectorCount =
            outOfBounds.partitionSnapshot.endLba -
            outOfBounds.partitionSnapshot.startLba + 1u;
        storage::PartitionWipeJob boundsJob = {};
        const storage::PartitionWipeState boundsState =
            storage::begin_partition_wipe_job(boundsJob, outOfBounds);
        check(parsed && zeroState == storage::PARTITION_WIPE_NOT_ADMITTED &&
              zeroJob.result.reason == storage::PARTITION_WIPE_REASON_INVALID_GEOMETRY &&
              boundsState == storage::PARTITION_WIPE_NOT_ADMITTED &&
              boundsJob.result.reason == storage::PARTITION_WIPE_REASON_INVALID_GEOMETRY &&
              disk.writeAttempts == 0,
              "DM34 rejects zero-length and out-of-bounds partition requests");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 64);
        prepare_wipe_mbr(disk, 8, 5, 24, 7);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        const bool parsed = parse_first_partition(index, table, partition);
        vfs::test_set_mount(0, true, index, "/wipe-busy");
        storage::PartitionWipeJob job = {};
        const storage::PartitionWipeState state = storage::begin_partition_wipe_job(
            job, make_partition_wipe_request(index, partition));
        vfs::test_clear_mounts();
        check(parsed && state == storage::PARTITION_WIPE_NOT_ADMITTED &&
              job.result.reason == storage::PARTITION_WIPE_REASON_MOUNTED &&
              disk.writeAttempts == 0 && job.result.ownershipReleased,
              "DM34 rejects a mounted or ambiguous whole-device VFS view without detaching it");
        unregister_fake(index, disk);
    }

    {
        FakeDisk bootDisk(512, 64), unknownDisk(512, 64);
        prepare_wipe_mbr(bootDisk, 8, 5, 24, 7);
        prepare_wipe_mbr(unknownDisk, 8, 5, 24, 7);
        const uint8_t bootIndex = register_fake(bootDisk, true, true, true,
            false, 0, 0, block::BOOT_PROVENANCE_BOOT_BACKING);
        const uint8_t unknownIndex = register_fake(unknownDisk, true, true, true,
            false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN);
        storage::PartitionTableModel bootTable = {}, unknownTable = {};
        storage::PartitionEntry bootPartition = {}, unknownPartition = {};
        const bool parsed = parse_first_partition(bootIndex, bootTable,
            bootPartition) && parse_first_partition(unknownIndex, unknownTable,
            unknownPartition);
        storage::PartitionWipeJob bootJob = {}, unknownJob = {};
        const storage::PartitionWipeState bootState =
            storage::begin_partition_wipe_job(bootJob,
                make_partition_wipe_request(bootIndex, bootPartition));
        const storage::PartitionWipeState unknownState =
            storage::begin_partition_wipe_job(unknownJob,
                make_partition_wipe_request(unknownIndex, unknownPartition));
        check(parsed && bootState == storage::PARTITION_WIPE_NOT_ADMITTED &&
              bootJob.result.reason == storage::PARTITION_WIPE_REASON_BOOT_BACKING &&
              unknownState == storage::PARTITION_WIPE_NOT_ADMITTED &&
              unknownJob.result.reason ==
                  storage::PARTITION_WIPE_REASON_BOOT_IDENTITY_UNKNOWN &&
              bootDisk.writeAttempts == 0 && unknownDisk.writeAttempts == 0,
              "DM34 rejects known boot backing and ambiguous boot provenance");
        unregister_fake(bootIndex, bootDisk);
        unregister_fake(unknownIndex, unknownDisk);
    }

    {
        FakeDisk disk(512, 1024);
        build_gpt(disk);
        static const uint8_t efiTypeGuid[16] = {
            0x28, 0x73, 0x2A, 0xC1, 0x1F, 0xF8, 0xD2, 0x11,
            0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B};
        const uint64_t backupArrayLba = read_u64(
            sector(disk, disk.sectorCount - 1) + 72);
        std::memcpy(sector(disk, 2), efiTypeGuid, sizeof(efiTypeGuid));
        std::memcpy(sector(disk, backupArrayLba), efiTypeGuid,
                    sizeof(efiTypeGuid));
        refresh_gpt_fixture_crcs(disk);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        const bool parsed = parse_first_partition(index, table, partition);
        storage::PartitionWipeJob job = {};
        const storage::PartitionWipeState state = storage::begin_partition_wipe_job(
            job, make_partition_wipe_request(index, partition));
        check(parsed && state == storage::PARTITION_WIPE_NOT_ADMITTED &&
              job.result.reason ==
                  storage::PARTITION_WIPE_REASON_PROTECTED_SYSTEM_PARTITION &&
              disk.writeAttempts == 0,
              "DM34 refuses a GPT EFI System partition identified by its validated type GUID");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 64);
        prepare_wipe_mbr(disk, 8, 5, 24, 7);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        parse_first_partition(index, table, partition);
        const storage::PartitionWipeRequest request =
            make_partition_wipe_request(index, partition);
        storage::PartitionWipeJob job = {}, competing = {};
        const storage::PartitionWipeState active =
            storage::begin_partition_wipe_job(job, request);
        const storage::PartitionWipeState rejected =
            storage::begin_partition_wipe_job(competing, request);
        request_partition_wipe_stop(job);
        const storage::PartitionWipeState stopped =
            storage::step_partition_wipe_job(job);
        check(active == storage::PARTITION_WIPE_RUNNING &&
              rejected == storage::PARTITION_WIPE_NOT_ADMITTED &&
              competing.result.reason == storage::PARTITION_WIPE_REASON_OPERATION_BUSY &&
              stopped == storage::PARTITION_WIPE_STOPPED &&
              !job.result.mediaMayHaveChanged && job.result.sectorsWritten == 0 &&
              !job.result.flushAttempted && disk.writeAttempts == 0 &&
              job.result.ownershipReleased && !storage::storage_operation_active(),
              "DM34 duplicate destructive admission is rejected and Stop before the first write makes no media change");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 64);
        prepare_wipe_mbr(disk, 8, 5, 24, 7);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        parse_first_partition(index, table, partition);
        storage::PartitionWipeJob job = {};
        const storage::PartitionWipeState active = storage::begin_partition_wipe_job(
            job, make_partition_wipe_request(index, partition));
        const storage::PartitionWipeState oneBatch = storage::step_partition_wipe_job(job);
        const bool stopAccepted = storage::request_partition_wipe_stop(job);
        const uint32_t attemptsAtStop = disk.writeAttempts;
        const storage::PartitionWipeState terminal = storage::step_partition_wipe_job(job);
        check(active == storage::PARTITION_WIPE_RUNNING &&
              oneBatch == storage::PARTITION_WIPE_RUNNING && stopAccepted &&
              terminal == storage::PARTITION_WIPE_STOPPED &&
              job.result.mediaMayHaveChanged && job.result.stopRequested &&
              job.result.sectorsWritten == 2 && job.result.completedRangeStartLba == 8 &&
              job.result.completedRangeSectors == 2 &&
              job.result.progressPercent == 40 && disk.writeAttempts == attemptsAtStop &&
              job.result.flushAttempted && job.result.durabilityConfirmed &&
              !storage::storage_operation_active(),
              "DM34 Stop after a bounded batch flushes and reports the exact durable partial range without another write");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 64);
        prepare_wipe_mbr(disk, 8, 5, 24, 7);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        disk.failWriteAtCall2 = 2;
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        parse_first_partition(index, table, partition);
        storage::PartitionWipeJob job = {};
        storage::begin_partition_wipe_job(job,
            make_partition_wipe_request(index, partition));
        storage::step_partition_wipe_job(job);
        const storage::PartitionWipeState failed =
            storage::step_partition_wipe_job(job);
        const uint32_t attempts = disk.writeAttempts;
        const storage::PartitionWipeState terminalAgain =
            storage::step_partition_wipe_job(job);
        check(failed == storage::PARTITION_WIPE_FAILED &&
              terminalAgain == storage::PARTITION_WIPE_FAILED &&
              job.result.reason == storage::PARTITION_WIPE_REASON_WRITE_FAILED &&
              job.result.blockStatusValid && job.result.blockStatus == block::BLOCK_ERR_IO &&
              job.result.mediaMayHaveChanged && job.result.sectorsWritten == 2 &&
              job.result.failedLba == partition.startLba + 2 &&
              job.result.failedSectorCount == 2 && job.result.progressPercent == 40 &&
              job.result.flushAttempted && job.result.durabilityConfirmed &&
              disk.writeAttempts == attempts && job.result.ownershipReleased &&
              !storage::storage_operation_active(),
              "DM34 write failure records the exact partial range and block error, settles Flush, and never retries or claims completion");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 64);
        prepare_wipe_mbr(disk, 8, 3, 24, 7);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        disk.failFlush = true;
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        parse_first_partition(index, table, partition);
        storage::PartitionWipeJob job = {};
        storage::begin_partition_wipe_job(job,
            make_partition_wipe_request(index, partition));
        storage::PartitionWipeState terminal = storage::PARTITION_WIPE_RUNNING;
        while (terminal == storage::PARTITION_WIPE_RUNNING)
            terminal = storage::step_partition_wipe_job(job);
        check(terminal == storage::PARTITION_WIPE_FAILED &&
              job.result.reason == storage::PARTITION_WIPE_REASON_FLUSH_FAILED &&
              job.result.sectorsWritten == partition.sectorCount &&
              job.result.progressPercent == 99 && !job.result.durabilityConfirmed &&
              job.result.flushAttempted && job.result.flushStatus == block::BLOCK_ERR_IO &&
              wipe_partition_is_zero(disk, partition) &&
              job.result.ownershipReleased,
              "DM34 failed required Flush leaves completion below 100 percent despite zeroed contents");
        unregister_fake(index, disk);
    }

    {
        FakeDisk disk(512, 4096), replacement(512, 4096);
        prepare_wipe_mbr(disk, 8, 8, 32, 8);
        prepare_wipe_mbr(replacement, 8, 8, 32, 8);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        disk.replacementOnRemoval = &replacement;
        disk.removeOnWriteAtCall = 2;
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        parse_first_partition(index, table, partition);
        storage::PartitionWipeJob job = {};
        storage::begin_partition_wipe_job(job,
            make_partition_wipe_request(index, partition));
        storage::step_partition_wipe_job(job);
        const storage::PartitionWipeState terminal =
            storage::step_partition_wipe_job(job);
        const uint32_t oldAttemptsAtTerminal = disk.writeAttempts;
        const uint32_t replacementAttempts = replacement.writeAttempts;
        const uint64_t replacementRegistration = replacement.registrationId;
        const storage::PartitionWipeState terminalAgain =
            storage::step_partition_wipe_job(job);
        check(terminal == storage::PARTITION_WIPE_FAILED &&
              terminalAgain == storage::PARTITION_WIPE_FAILED && disk.removed &&
              disk.duplicateRemovalResult && disk.replacementRegisteredDuringRemoval &&
              replacementRegistration != 0 && replacement.sectorCount == disk.sectorCount &&
              replacement.sectorSize == disk.sectorSize && replacementAttempts == 0 &&
              replacement.writeAttempts == 0 && oldAttemptsAtTerminal == 2 &&
              disk.writeAttempts == oldAttemptsAtTerminal &&
              job.result.reason == storage::PARTITION_WIPE_REASON_WRITE_FAILED &&
              job.result.blockStatus == block::BLOCK_ERR_NO_MEDIA &&
              job.result.sectorsWritten == 2 && job.result.mediaMayHaveChanged &&
              !job.result.flushAttempted && job.result.ownershipReleased &&
              !storage::storage_operation_active(),
              "DM34 removal, duplicate notification, and same-capacity replacement terminate the pinned job without replacement I/O");
        g_fakeDisks[disk.driverId] = nullptr;
        if (disk.replacementIndex != 0xFF)
            unregister_fake(disk.replacementIndex, replacement);
    }

    {
        FakeDisk disk(512, 64);
        prepare_wipe_mbr(disk, 8, 5, 24, 7);
        const uint8_t index = register_fake(disk, true, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        parse_first_partition(index, table, partition);
        storage::PartitionWipeRequest request =
            make_partition_wipe_request(index, partition);
        request.partitionSnapshot.startLba = UINT64_MAX - 2u;
        request.partitionSnapshot.endLba = UINT64_MAX;
        request.partitionSnapshot.sectorCount = 3;
        storage::PartitionWipeJob job = {};
        const storage::PartitionWipeState state =
            storage::begin_partition_wipe_job(job, request);
        check(state == storage::PARTITION_WIPE_NOT_ADMITTED &&
              job.result.reason == storage::PARTITION_WIPE_REASON_INVALID_GEOMETRY &&
              disk.writeAttempts == 0,
              "DM34 rejects overflowing and out-of-device LBA arithmetic before writes");
        unregister_fake(index, disk);
    }

    {
        FakeDisk sparse(512, UINT64_MAX / 512u + 1u, false);
        set_mbr_signature(sparse);
        write_u32(sector(sparse, 0) + 440, 0xD34A5EEDu);
        set_mbr_partition(sparse, 0, 0, 0x0C, 8, 16);
        const uint8_t index = register_fake(sparse, true, true, true);
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::PartitionWipeRequest request = {};
        request.targetSnapshot = target;
        request.partitionScheme = storage::PARTITION_SCHEME_MBR;
        request.partitionSnapshot.partitionNumber = 1;
        request.partitionSnapshot.mbrType = 0x0C;
        request.partitionSnapshot.startLba = 8;
        request.partitionSnapshot.endLba = 23;
        request.partitionSnapshot.sectorCount = 16;
        request.mbrDiskSignature = 0xD34A5EEDu;
        request.expectedRegistryGeneration = target.registryGeneration;
        storage::PartitionWipeJob job = {};
        const storage::PartitionWipeState state =
            storage::begin_partition_wipe_job(job, request);
        check(state == storage::PARTITION_WIPE_NOT_ADMITTED &&
              job.result.reason == storage::PARTITION_WIPE_REASON_INVALID_GEOMETRY &&
              sparse.writeAttempts == 0 && job.result.ownershipReleased,
              "DM34 rejects a device whose sector-to-byte capacity multiplication overflows");
        unregister_fake(index, sparse);
    }

    std::printf("DM34 partition wipe tests: %d checks, %d failures\n",
        g_checks - checksBefore, g_failures - failuresBefore);
}

void run_whole_disk_erase_tests()
{
    const int checksBefore = g_checks;
    const int failuresBefore = g_failures;
    auto finish_job = [](storage::WholeDiskEraseJob& job) {
        storage::WholeDiskEraseState state = job.result.state;
        uint32_t steps = 0;
        while (state == storage::WHOLE_DISK_ERASE_RUNNING && steps++ < 10000)
            state = storage::step_whole_disk_erase_job(job);
        return state;
    };
    auto is_zero = [](const FakeDisk& disk) {
        return !disk.sparse && std::all_of(disk.bytes.begin(), disk.bytes.end(),
            [](uint8_t value) { return value == 0; });
    };

    // Explicit scope and a current disk registration are mandatory.
    {
        FakeDisk disk(512, 131);
        prepare_whole_disk_mbr(disk);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob job = {};
        storage::WholeDiskEraseRequest request =
            make_whole_disk_erase_request(index,
                storage::WHOLE_DISK_ERASE_SCOPE_UNSPECIFIED);
        const auto partitionOnly = storage::begin_whole_disk_erase_job(job,
                                                                       request);
        request = {};
        request.scope = storage::WHOLE_DISK_ERASE_ALL_ADDRESSABLE_SECTORS;
        const auto missingSelection = storage::begin_whole_disk_erase_job(job,
                                                                           request);
        check(partitionOnly == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
              job.result.reason == storage::WHOLE_DISK_ERASE_REASON_INVALID_REQUEST &&
              missingSelection == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
              job.result.reason == storage::WHOLE_DISK_ERASE_REASON_INVALID_REQUEST &&
              disk.writeAttempts == 0,
              "whole-device API rejects partition-only scope and missing disk selection");
        unregister_fake(index, disk);
    }

    // The same target/transport capability checks used by production admission
    // reject unwritable, NVMe, and non-durable transports before any write.
    auto denied_capability = [&](block::DeviceType transport,
                                 block::BootProvenance boot,
                                 bool writable, bool withFlush,
                                 bool flushKnown, uint32_t maxTransfer,
                                 storage::WholeDiskEraseReason expected,
                                 const char* label) {
        FakeDisk disk(512, 131);
        prepare_whole_disk_mbr(disk);
        const uint8_t index = register_fake(disk, writable, withFlush,
            flushKnown, false, 0, maxTransfer, boot, transport);
        storage::WholeDiskEraseJob job = {};
        const auto state = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        check(state == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
              job.result.reason == expected && disk.writeAttempts == 0 &&
              job.result.ownershipReleased && !storage::storage_operation_active(),
              label);
        unregister_fake(index, disk);
    };
    denied_capability(block::BDEV_ATA_PIO,
        block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT, false, true, true, 1024u,
        storage::WHOLE_DISK_ERASE_REASON_READ_ONLY,
        "read-only device is rejected before whole-device writes");
    denied_capability(block::BDEV_NVME,
        block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT, true, true, true, 1024u,
        storage::WHOLE_DISK_ERASE_REASON_UNSUPPORTED_TRANSPORT,
        "NVMe remains explicitly denied even when a fake proof registration has write and Flush callbacks");
    denied_capability(block::BDEV_ATA_PIO,
        block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT, true, false, false, 1024u,
        storage::WHOLE_DISK_ERASE_REASON_FLUSH_UNAVAILABLE,
        "device without a real Flush callback is rejected");
    denied_capability(block::BDEV_USB_MASS,
        block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT, true, true, true, 1024u,
        storage::WHOLE_DISK_ERASE_REASON_DURABILITY_UNKNOWN,
        "USB Mass Storage without proven Synchronize Cache remains ineligible");
    denied_capability(block::BDEV_ATA_PIO,
        block::BOOT_PROVENANCE_UNKNOWN, true, true, true, 1024u,
        storage::WHOLE_DISK_ERASE_REASON_BOOT_IDENTITY_UNKNOWN,
        "ambiguous boot provenance is fail-closed");
    denied_capability(block::BDEV_ATA_PIO,
        block::BOOT_PROVENANCE_BOOT_BACKING, true, true, true, 1024u,
        storage::WHOLE_DISK_ERASE_REASON_BOOT_BACKING,
        "the current boot device is rejected by the production boot-provenance check");

    // ATA PIO, AHCI and Sync-Cache-qualified USB use the same production path.
    for (block::DeviceType transport : {block::BDEV_ATA_PIO,
                                        block::BDEV_AHCI,
                                        block::BDEV_USB_MASS}) {
        FakeDisk disk(512, 131);
        prepare_whole_disk_mbr(disk);
        const uint8_t index = transport == block::BDEV_USB_MASS
            ? register_wipe_usb_fake(disk)
            : register_fake(disk, true, true, true, false, 0, 1024u,
                block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT, transport);
        storage::WholeDiskEraseJob job = {};
        const auto admitted = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        const bool accepted = admitted == storage::WHOLE_DISK_ERASE_RUNNING &&
            job.result.totalSectors == disk.sectorCount &&
            job.result.targetIdentity.registrationId == disk.registrationId;
        storage::request_whole_disk_erase_stop(job);
        const auto stopped = storage::step_whole_disk_erase_job(job);
        check(accepted && stopped == storage::WHOLE_DISK_ERASE_STOPPED &&
              disk.writeAttempts == 0 && !job.result.flushAttempted &&
              job.result.ownershipReleased,
              "qualified ATA/AHCI/USB whole-device admission binds the exact capacity and supports pre-write Stop");
        unregister_fake(index, disk);
    }

    // Protection covers every mount on the parent device, root backing, and
    // metadata that looks bootable or whose role is not known by policy.
    {
        FakeDisk disk(512, 131);
        prepare_whole_disk_mbr(disk);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob job = {};
        vfs::test_clear_mounts();
        vfs::test_set_mount(0, true, index, "/mnt/child-partition");
        const auto mounted = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        const bool mountedRejected = mounted ==
                storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
            job.result.reason == storage::WHOLE_DISK_ERASE_REASON_MOUNTED_CHILD &&
            disk.writeAttempts == 0;
        vfs::test_clear_mounts();
        vfs::test_set_mount(0, true, index, "/");
        const auto root = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        const bool rootRejected = root == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
            job.result.reason == storage::WHOLE_DISK_ERASE_REASON_ROOT_BACKING &&
            disk.writeAttempts == 0;
        vfs::test_clear_mounts();
        check(mountedRejected && rootRejected,
              "any mounted child and the running root volume reject parent-device erase");
        unregister_fake(index, disk);
    }
    {
        FakeDisk disk(512, 131);
        prepare_whole_disk_mbr(disk, true);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob job = {};
        const auto state = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        check(state == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
              job.result.reason ==
                  storage::WHOLE_DISK_ERASE_REASON_BOOTABLE_MEDIA_PROTECTED &&
              job.result.mediaClassification ==
                  storage::WHOLE_DISK_MEDIA_CLASS_PROTECTED_BOOTABLE &&
              disk.writeAttempts == 0,
              "inactive MBR media carrying an active partition flag is classified protected and rejected");
        unregister_fake(index, disk);
    }
    {
        FakeDisk disk(512, 1024);
        prepare_whole_disk_gpt(disk, true);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 4096u);
        storage::WholeDiskEraseJob job = {};
        const auto state = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        check(state == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
              job.result.reason ==
                  storage::WHOLE_DISK_ERASE_REASON_BOOTABLE_MEDIA_PROTECTED &&
              disk.writeAttempts == 0,
              "inactive GPT media carrying an EFI System Partition is protected");
        unregister_fake(index, disk);
    }
    {
        FakeDisk disk(512, 131);
        prepare_whole_disk_mbr(disk, false, 0x07u);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob job = {};
        const auto state = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        check(state == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
              job.result.reason ==
                  storage::WHOLE_DISK_ERASE_REASON_BOOT_MEDIA_AMBIGUOUS &&
              job.result.mediaClassification ==
                  storage::WHOLE_DISK_MEDIA_CLASS_AMBIGUOUS &&
              disk.writeAttempts == 0,
              "NTFS/Windows-like inactive MBR media remains ambiguous and is denied by the initial policy");
        unregister_fake(index, disk);
    }
    {
        FakeDisk disk(512, 1024);
        prepare_whole_disk_gpt(disk, false);
        uint8_t* name = sector(disk, 2) + 56;
        std::memset(name, 0, 72);
        const uint64_t backupArrayLba =
            read_u64(sector(disk, disk.sectorCount - 1) + 72);
        uint8_t* backupName = sector(disk, backupArrayLba) + 56;
        std::memset(backupName, 0, 72);
        const char* systemName = "System";
        for (uint8_t i = 0; systemName[i]; ++i) {
            const uint16_t character = static_cast<uint16_t>(systemName[i]);
            write_u16(name + i * 2, character);
            write_u16(backupName + i * 2, character);
        }
        refresh_gpt_fixture_crcs(disk);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 4096u);
        storage::WholeDiskEraseJob job = {};
        const auto state = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        check(state == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
              job.result.reason ==
                  storage::WHOLE_DISK_ERASE_REASON_BOOT_MEDIA_AMBIGUOUS &&
              disk.writeAttempts == 0,
              "historical system-labelled GPT media is classified ambiguous and denied");
        unregister_fake(index, disk);
    }
    {
        FakeDisk disk(512, 1024);
        prepare_whole_disk_gpt(disk, false);
        static const uint8_t microsoftBasicDataGuid[16] = {
            0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
            0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7};
        const uint64_t backupArrayLba =
            read_u64(sector(disk, disk.sectorCount - 1) + 72);
        for (uint64_t arrayLba : {uint64_t(2), backupArrayLba})
            for (uint8_t part = 0; part < 3; ++part)
                std::memcpy(sector(disk, arrayLba) + part * 128u,
                    microsoftBasicDataGuid, sizeof(microsoftBasicDataGuid));
        refresh_gpt_fixture_crcs(disk);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 4096u);
        storage::WholeDiskEraseJob job = {};
        const auto state = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        check(state == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
              job.result.reason ==
                  storage::WHOLE_DISK_ERASE_REASON_BOOT_MEDIA_AMBIGUOUS &&
              job.result.mediaClassification ==
                  storage::WHOLE_DISK_MEDIA_CLASS_AMBIGUOUS &&
              disk.writeAttempts == 0,
              "generic GPT Basic Data is ambiguous because it may contain an inactive Windows system image");
        unregister_fake(index, disk);
    }

    // Invalid logical geometry, overflowing byte capacity, and unsupported
    // raw/ambiguous maps are rejected before destructive I/O.
    {
        FakeDisk disk(256, 131);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob job = {};
        const auto state = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        check(state == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
              job.result.reason ==
                  storage::WHOLE_DISK_ERASE_REASON_INVALID_GEOMETRY &&
              disk.writeAttempts == 0,
              "unsupported sector geometry is rejected before map reads or writes");
        unregister_fake(index, disk);
    }
    {
        FakeDisk disk(512, UINT64_MAX / 512u + 1u, false);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob job = {};
        const auto state = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        check(state == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
              job.result.reason ==
                  storage::WHOLE_DISK_ERASE_REASON_INVALID_GEOMETRY &&
              disk.writeAttempts == 0,
              "capacity-to-byte multiplication overflow is denied before writes");
        unregister_fake(index, disk);
    }
    {
        FakeDisk disk(512, 131);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob job = {};
        const auto state = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        check(state == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
              job.result.reason ==
                  storage::WHOLE_DISK_ERASE_REASON_PARTITION_MAP_INVALID &&
              disk.writeAttempts == 0,
              "raw or uninitialized media with no authoritative partition map is denied as ambiguous");
        unregister_fake(index, disk);
    }
    {
        FakeDisk disk(512, 131), replacement(512, 131);
        prepare_whole_disk_mbr(disk);
        prepare_whole_disk_mbr(replacement);
        disk.removeOnScanReadLba = 0;
        disk.removeOnScanReadMinCount = 1;
        disk.replacementDuringScan = &replacement;
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob job = {};
        const auto state = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        check(state == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
              job.result.reason ==
                  storage::WHOLE_DISK_ERASE_REASON_IDENTITY_CHANGED &&
              disk.removed && disk.replacementRegisteredDuringScan &&
              replacement.registrationId != disk.registrationId &&
              replacement.sectorCount == disk.sectorCount &&
              replacement.writeAttempts == 0 && disk.writeAttempts == 0 &&
              job.result.ownershipReleased,
              "registration changes during admission fail closed and a same-capacity replacement does not inherit the request");
        g_fakeDisks[disk.driverId] = nullptr;
        if (disk.replacementIndex != 0xFF)
            unregister_fake(disk.replacementIndex, replacement);
    }

    // Complete MBR coverage includes LBA 0, free space, the last addressable
    // sector, and durability. The final short batch is checked independently.
    {
        FakeDisk disk(512, 131);
        prepare_whole_disk_mbr(disk);
        const std::vector<uint8_t> before = disk.bytes;
        const bool firstAndLastNonzero =
            std::any_of(sector(disk, 0), sector(disk, 0) + disk.sectorSize,
                [](uint8_t value) { return value != 0; }) &&
            std::any_of(sector(disk, disk.sectorCount - 1),
                sector(disk, disk.sectorCount - 1) + disk.sectorSize,
                [](uint8_t value) { return value != 0; });
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseRequest request =
            make_whole_disk_erase_request(index);
        storage::WholeDiskEraseJob job = {};
        const auto admitted = storage::begin_whole_disk_erase_job(job, request);
        request.targetSnapshot.globalIndex = 0xFE;
        request.scope = storage::WHOLE_DISK_ERASE_SCOPE_UNSPECIFIED;
        bool fullCoverageBeforeFlush = false;
        auto terminal = admitted;
        while (terminal == storage::WHOLE_DISK_ERASE_RUNNING) {
            terminal = storage::step_whole_disk_erase_job(job);
            if (terminal == storage::WHOLE_DISK_ERASE_RUNNING &&
                job.result.sectorsWritten == disk.sectorCount)
                fullCoverageBeforeFlush =
                    job.result.progressPercent == 99 && disk.flushes == 0;
        }
        const bool bounded = !disk.writeLog.empty() &&
            disk.writeLog.front().lba == 0 &&
            disk.writeLog.back().lba + disk.writeLog.back().count ==
                disk.sectorCount &&
            std::all_of(disk.writeLog.begin(), disk.writeLog.end(),
                [&](const FakeWriteRecord& write) {
                    return write.count != 0 && write.lba < disk.sectorCount &&
                        write.count <= disk.sectorCount - write.lba;
                });
        const bool noEarlySuccess = fullCoverageBeforeFlush &&
            job.result.durabilityConfirmed && job.result.flushAttempted &&
            job.result.flushOutcome == block::FLUSH_OUTCOME_SUPPORTED_SUCCEEDED;
        check(admitted == storage::WHOLE_DISK_ERASE_RUNNING &&
              terminal == storage::WHOLE_DISK_ERASE_COMPLETED && firstAndLastNonzero &&
              before.size() == disk.bytes.size() && is_zero(disk) && bounded &&
              job.result.totalSectors == 131 && job.result.startLba == 0 &&
              job.result.sectorsWritten == 131 && job.result.totalBytes ==
                  131u * 512u && job.result.bytesWritten == job.result.totalBytes &&
              job.result.progressPercent == 100 && job.request.targetSnapshot.globalIndex == index &&
              job.result.partitionMapMayBeDestroyed && noEarlySuccess &&
              disk.writeLog.back().lba == 130 && disk.writeLog.back().count == 1 &&
              job.result.ownershipReleased,
              "512-byte MBR erase zeroes and bounds every addressable byte including LBA 0 and a one-sector final batch, independent of later caller selection changes");
        storage::PartitionTableModel after = {};
        check(storage::parse_partition_table(index, after) &&
              after.state == storage::DISK_STATE_NOT_INITIALIZED &&
              !storage::storage_operation_active(),
              "successful MBR erase destroys the table and leaves the disk uninitialized after releasing ownership");
        unregister_fake(index, disk);
    }

    // Independent GPT checks include the protective MBR, both arrays, both
    // headers, partition data, free space and the final addressable sector.
    {
        FakeDisk disk(512, 1024);
        prepare_whole_disk_gpt(disk);
        const uint64_t backupArrayLba =
            read_u64(sector(disk, disk.sectorCount - 1) + 72);
        const bool gptBefore = std::memcmp(sector(disk, 1), "EFI PART", 8) == 0 &&
            std::memcmp(sector(disk, disk.sectorCount - 1), "EFI PART", 8) == 0 &&
            sector(disk, 0)[450] == 0xEE;
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 4096u);
        storage::WholeDiskEraseJob job = {};
        const auto admitted = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        const auto terminal = finish_job(job);
        check(gptBefore && admitted == storage::WHOLE_DISK_ERASE_RUNNING &&
              terminal == storage::WHOLE_DISK_ERASE_COMPLETED && is_zero(disk) &&
              sector(disk, 0)[450] == 0 &&
              std::memcmp(sector(disk, 1), "EFI PART", 8) != 0 &&
              std::all_of(sector(disk, 2), sector(disk, 2) + 32u * 512u,
                  [](uint8_t value) { return value == 0; }) &&
              std::all_of(sector(disk, backupArrayLba),
                  sector(disk, disk.sectorCount - 1),
                  [](uint8_t value) { return value == 0; }) &&
              job.result.sectorsWritten == disk.sectorCount &&
              job.result.flushStatus == block::BLOCK_OK &&
              job.result.durabilityConfirmed,
              "512-byte GPT erase independently zeroes the protective MBR, primary GPT, all partitions/free space, backup array/header and final sector");
        storage::PartitionTableModel after = {};
        check(storage::parse_partition_table(index, after) &&
              after.state == storage::DISK_STATE_NOT_INITIALIZED,
              "successful GPT erase removes both metadata copies without automatic reinitialization");
        unregister_fake(index, disk);
    }

    // 4Kn alignment and a shortened final batch use the same exact full-device
    // bound. Stop near the end leaves truthful partial-destruction state.
    {
        FakeDisk disk(4096, 17);
        prepare_whole_disk_mbr(disk, false, 0x0Cu, 2, 3, 8, 2);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 3u * 4096u);
        storage::WholeDiskEraseJob job = {};
        const auto admitted = storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        const auto terminal = finish_job(job);
        const bool alignedBatches = disk.writeLog.size() == 6 &&
            std::all_of(disk.writeLog.begin(), disk.writeLog.end(),
                [](const FakeWriteRecord& write) {
                    return write.count != 0 && write.count <= 3 &&
                        (write.count * 4096u) % 4096u == 0;
                });
        check(admitted == storage::WHOLE_DISK_ERASE_RUNNING &&
              terminal == storage::WHOLE_DISK_ERASE_COMPLETED && is_zero(disk) &&
              alignedBatches && disk.writeLog.front().lba == 0 &&
              disk.writeLog.back().lba == 15 && disk.writeLog.back().count == 2 &&
              job.result.logicalSectorSize == 4096 &&
              job.result.totalBytes == 17u * 4096u &&
              job.result.bytesWritten == job.result.totalBytes &&
              job.result.progressPercent == 100,
              "4Kn whole-device erase stays sector-aligned and shortens the final batch to include LBA 16");
        unregister_fake(index, disk);
    }

    // Stop semantics distinguish no-write Stop, metadata destruction, and
    // stopping close to completion.
    {
        FakeDisk disk(512, 131);
        prepare_whole_disk_mbr(disk);
        const std::vector<uint8_t> before = disk.bytes;
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob job = {};
        storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        const bool requested = storage::request_whole_disk_erase_stop(job);
        const auto terminal = storage::step_whole_disk_erase_job(job);
        check(requested && terminal == storage::WHOLE_DISK_ERASE_STOPPED &&
              job.result.sectorsWritten == 0 && !job.result.writeAttempted &&
              !job.result.mediaMayHaveChanged && !job.result.flushAttempted &&
              job.result.ownershipReleased && disk.writeAttempts == 0 &&
              disk.bytes == before &&
              std::strstr(job.result.diagnostic, "before any overwrite") != nullptr,
              "Stop before the first batch makes no media changes and reports zero writes");
        unregister_fake(index, disk);
    }
    {
        FakeDisk disk(512, 1024);
        prepare_whole_disk_gpt(disk);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob job = {};
        storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        const auto firstBatch = storage::step_whole_disk_erase_job(job);
        const bool stopRequested = storage::request_whole_disk_erase_stop(job);
        const auto terminal = storage::step_whole_disk_erase_job(job);
        check(firstBatch == storage::WHOLE_DISK_ERASE_RUNNING && stopRequested &&
              terminal == storage::WHOLE_DISK_ERASE_STOPPED &&
              job.result.sectorsWritten == 2 && job.result.bytesWritten == 1024 &&
              job.result.partitionMapMayBeDestroyed &&
              std::all_of(sector(disk, 0), sector(disk, 0) + 1024,
                  [](uint8_t value) { return value == 0; }) &&
              disk.writeAttempts == 1 && job.result.flushAttempted &&
              job.result.durabilityConfirmed && job.result.progressPercent < 100 &&
              std::strstr(job.result.diagnostic, "unusable") != nullptr &&
              job.result.ownershipReleased,
              "Stop after the first GPT batch reports possible table destruction, partial data loss and successful settling Flush");
        unregister_fake(index, disk);
    }
    {
        FakeDisk disk(4096, 17);
        prepare_whole_disk_mbr(disk, false, 0x0Cu, 2, 3, 8, 2);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 3u * 4096u);
        storage::WholeDiskEraseJob job = {};
        storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        for (uint8_t i = 0; i < 5; ++i)
            storage::step_whole_disk_erase_job(job);
        const bool requested = storage::request_whole_disk_erase_stop(job);
        const auto terminal = storage::step_whole_disk_erase_job(job);
        check(requested && terminal == storage::WHOLE_DISK_ERASE_STOPPED &&
              job.result.sectorsWritten == 15 && job.result.progressPercent < 100 &&
              disk.writeLog.size() == 5 && job.result.flushAttempted &&
              job.result.durabilityConfirmed && job.result.ownershipReleased,
              "Stop near the final 4Kn batch stops only at a bounded batch boundary and does not claim completion");
        unregister_fake(index, disk);
    }

    // Write, Flush, removal and replacement failures retain truthful progress
    // and never issue subsequent batches to a different registration.
    {
        FakeDisk disk(512, 131);
        prepare_whole_disk_mbr(disk);
        disk.failWriteAtCall1 = 1;
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob job = {};
        storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        const auto terminal = finish_job(job);
        const auto callsAtTerminal = disk.writeAttempts;
        const auto repeated = storage::step_whole_disk_erase_job(job);
        check(terminal == storage::WHOLE_DISK_ERASE_FAILED &&
              repeated == storage::WHOLE_DISK_ERASE_FAILED &&
              job.result.reason == storage::WHOLE_DISK_ERASE_REASON_WRITE_FAILED &&
              job.result.failedLba == 0 && job.result.mediaMayHaveChanged &&
              job.result.sectorsWritten == 0 && job.result.flushAttempted &&
              job.result.durabilityConfirmed && disk.writeAttempts == callsAtTerminal &&
              job.result.ownershipReleased && !storage::storage_operation_active(),
              "early write failure reports possible media change, failed LBA and exactly-once terminal release without false progress");
        unregister_fake(index, disk);
    }
    {
        FakeDisk disk(512, 131);
        prepare_whole_disk_mbr(disk);
        disk.failWriteAtCall1 = 2;
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob job = {};
        storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        const auto terminal = finish_job(job);
        check(terminal == storage::WHOLE_DISK_ERASE_FAILED &&
              job.result.reason == storage::WHOLE_DISK_ERASE_REASON_WRITE_FAILED &&
              job.result.sectorsWritten == 2 && job.result.failedLba == 2 &&
              job.result.failedSectorCount == 2 && job.result.progressPercent < 100 &&
              job.result.flushAttempted && job.result.ownershipReleased,
              "later write failure preserves the completed prefix, failed range and partial-destruction semantics");
        unregister_fake(index, disk);
    }
    {
        FakeDisk disk(512, 131);
        prepare_whole_disk_mbr(disk);
        disk.failFlush = true;
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 8192u);
        storage::WholeDiskEraseJob job = {};
        storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        const auto terminal = finish_job(job);
        check(terminal == storage::WHOLE_DISK_ERASE_FAILED &&
              job.result.reason == storage::WHOLE_DISK_ERASE_REASON_FLUSH_FAILED &&
              job.result.sectorsWritten == disk.sectorCount &&
              job.result.progressPercent == 99 && !job.result.durabilityConfirmed &&
              job.result.flushAttempted && job.result.flushStatus == block::BLOCK_ERR_IO &&
              is_zero(disk) && job.result.ownershipReleased,
              "required Flush failure leaves full logical writes at 99 percent and never reports durable completion");
        unregister_fake(index, disk);
    }
    {
        FakeDisk disk(512, 131), replacement(512, 131);
        prepare_whole_disk_mbr(disk);
        prepare_whole_disk_mbr(replacement);
        disk.replacementOnRemoval = &replacement;
        disk.removeOnWriteAtCall = 2;
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob job = {};
        storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        storage::step_whole_disk_erase_job(job);
        const auto terminal = storage::step_whole_disk_erase_job(job);
        const uint32_t oldWritesAtTerminal = disk.writeAttempts;
        const uint32_t replacementWritesAtTerminal = replacement.writeAttempts;
        const auto repeated = storage::step_whole_disk_erase_job(job);
        check(terminal == storage::WHOLE_DISK_ERASE_FAILED &&
              repeated == storage::WHOLE_DISK_ERASE_FAILED && disk.removed &&
              disk.duplicateRemovalResult && disk.replacementRegisteredDuringRemoval &&
              oldWritesAtTerminal == 2 && disk.writeAttempts == oldWritesAtTerminal &&
              replacementWritesAtTerminal == 0 && replacement.writeAttempts == 0 &&
              job.result.reason == storage::WHOLE_DISK_ERASE_REASON_DEVICE_MISSING &&
              job.result.sectorsWritten == 2 && !job.result.flushAttempted &&
              job.result.ownershipReleased && !storage::storage_operation_active(),
              "removal during write, duplicate notification and same-capacity replacement cannot resume or inherit the old job");
        g_fakeDisks[disk.driverId] = nullptr;
        if (disk.replacementIndex != 0xFF)
            unregister_fake(disk.replacementIndex, replacement);
    }
    {
        FakeDisk disk(512, 5), replacement(512, 5);
        prepare_whole_disk_mbr(disk, false, 0x0Cu, 1, 1, 3, 1);
        prepare_whole_disk_mbr(replacement, false, 0x0Cu, 1, 1, 3, 1);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob job = {};
        storage::begin_whole_disk_erase_job(job,
            make_whole_disk_erase_request(index));
        while (job.result.state == storage::WHOLE_DISK_ERASE_RUNNING &&
               job.result.sectorsWritten < disk.sectorCount)
            storage::step_whole_disk_erase_job(job);
        const uint32_t oldWritesBeforeRemoval = disk.writeAttempts;
        const bool removed = block::mark_device_offline(index,
                                                        disk.registrationId);
        const uint8_t replacementIndex = register_fake(replacement, true,
            true, true, false, 0, 1024u);
        const auto terminal = storage::step_whole_disk_erase_job(job);
        check(removed && replacementIndex != 0xFF && oldWritesBeforeRemoval == 3 &&
              terminal == storage::WHOLE_DISK_ERASE_FAILED &&
              job.result.sectorsWritten == disk.sectorCount &&
              job.result.progressPercent == 99 && !job.result.flushAttempted &&
              replacement.writeAttempts == 0 && disk.writeAttempts == oldWritesBeforeRemoval &&
              job.result.ownershipReleased,
              "removal after full write coverage but before Flush prevents durability access to a same-capacity replacement");
        g_fakeDisks[disk.driverId] = nullptr;
        if (replacementIndex != 0xFF) unregister_fake(replacementIndex, replacement);
    }

    // The one shared lease conflicts with every existing destructive storage
    // path and blocks new mounts while the whole parent device is owned.
    {
        FakeDisk disk(512, 131);
        prepare_whole_disk_mbr(disk);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        const bool parsed = storage::parse_partition_table(index, table) &&
            find_partition_number(table, 1, partition);
        storage::WholeDiskEraseJob whole = {};
        const auto admitted = storage::begin_whole_disk_erase_job(whole,
            make_whole_disk_erase_request(index));
        storage::PartitionWipeJob wipe = {};
        const auto wipeState = storage::begin_partition_wipe_job(wipe,
            make_partition_wipe_request(index, partition));
        storage::Fat32FormatJob format = {};
        const auto formatState = storage::begin_fat32_format_job(format,
            make_format_request(index, partition));
        storage::Fat32FormatResult quickResult = {};
        const auto quick = storage::quick_reformat_fat32_partition(
            make_format_request(index, partition), quickResult);
        storage::GptRepairRequest repairRequest = {};
        storage::capture_target_identity(index, repairRequest.targetSnapshot);
        repairRequest.expectedRegistryGeneration =
            repairRequest.targetSnapshot.registryGeneration;
        storage::GptRepairPlan repairPlan = {};
        storage::GptRepairResult repairResult = {};
        const auto repair = storage::prepare_gpt_repair(repairRequest,
            repairPlan, repairResult);
        storage::DeletePartitionPlan deletePlan = {};
        storage::DeletePartitionResult deleteResult = {};
        const auto deleted = storage::prepare_delete_partition(
            make_delete_request(index, table.scheme, partition), deletePlan,
            deleteResult);
        storage::WholeDiskEraseJob duplicateJob = {};
        const auto duplicate = storage::begin_whole_disk_erase_job(
            duplicateJob,
            make_whole_disk_erase_request(index));
        const auto mount = vfs::mount_partition_detailed(
            "/dm34-whole-erase-lock", index, partition.partitionNumber);
        storage::StorageOperationLease competingLease = {};
        const auto lease = storage::try_acquire_storage_operation(competingLease);
        storage::request_whole_disk_erase_stop(whole);
        storage::step_whole_disk_erase_job(whole);
        check(parsed && admitted == storage::WHOLE_DISK_ERASE_RUNNING &&
              wipeState == storage::PARTITION_WIPE_NOT_ADMITTED &&
              wipe.result.reason == storage::PARTITION_WIPE_REASON_OPERATION_BUSY &&
              formatState == storage::FAT32_FORMAT_JOB_FAILED &&
              format.result.status == storage::FAT32_FORMAT_OPERATION_BUSY &&
              quick == storage::FAT32_FORMAT_OPERATION_BUSY &&
              repair == storage::GPT_REPAIR_OPERATION_BUSY &&
              deleted == storage::DELETE_PARTITION_OPERATION_BUSY &&
              duplicate == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
              mount.error == vfs::PARTITION_MOUNT_OPERATION_BUSY &&
              lease == storage::STORAGE_OPERATION_LOCK_BUSY &&
              whole.result.ownershipReleased,
              "whole-device ownership conflicts with Partition Wipe, Format, Quick Reformat, Delete, GPT Repair, duplicate erase, new mounts and direct lease acquisition");
        unregister_fake(index, disk);
    }

    std::printf("DM34 whole-device erase tests: %d checks, %d failures\n",
        g_checks - checksBefore, g_failures - failuresBefore);
}

void run_surface_verification_tests()
{
    const int checksBefore = g_checks;
    const int failuresBefore = g_failures;
    block::init();
    vfs::test_clear_mounts();

    const auto registerReadFixture = [](
        FakeDisk& disk, block::DeviceType transport, uint32_t maxTransferBytes,
        bool writable) {
        return register_fake(disk, writable, false, false, false, 0,
            maxTransferBytes,
            block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT, transport);
    };
    const auto makeRequest = [](uint8_t index, uint64_t startLba,
                               uint64_t sectorCount) {
        storage::SurfaceVerificationRequest request = {};
        (void)storage::capture_target_identity(index, request.targetSnapshot);
        request.startLba = startLba;
        request.sectorCount = sectorCount;
        return request;
    };
    const auto runToTerminal = [](storage::SurfaceVerificationJob& job) {
        uint32_t steps = 0;
        while (job.result.state == storage::SURFACE_VERIFICATION_RUNNING &&
               steps < 20000u) {
            (void)storage::step_surface_verification_job(job);
            ++steps;
        }
        return steps < 20000u;
    };
    const auto checkUnchanged = [](FakeDisk& disk,
                                   const std::vector<uint8_t>& original,
                                   const char* label) {
        check(disk.bytes == original && disk.writeAttempts == 0 &&
              disk.writes == 0 && disk.flushes == 0, label);
    };

    // Full 512-byte media through the real read-only block path. ATA PIO is
    // deliberately stepped one sector at a time by the production engine.
    {
        FakeDisk disk(512, 13);
        for (size_t i = 0; i < disk.bytes.size(); ++i)
            disk.bytes[i] = static_cast<uint8_t>((i * 29u + 7u) & 0xFFu);
        const std::vector<uint8_t> original = disk.bytes;
        const uint8_t index = registerReadFixture(disk,
            block::BDEV_ATA_PIO, 0, false);
        storage::SurfaceVerificationRequest request = makeRequest(
            index, 0, disk.sectorCount);
        storage::SurfaceVerificationJob job = {};
        const auto admitted = storage::begin_surface_verification_job(
            job, request);
        const bool settled = runToTerminal(job);
        block::OperationCounters counters = {};
        block::operation_counters(counters);
        check(index != 0xFF && admitted ==
                  storage::SURFACE_VERIFICATION_RUNNING && settled &&
              job.result.state == storage::SURFACE_VERIFICATION_COMPLETED &&
              job.result.allSelectedSectorsReadable &&
              job.result.readableSectors == 13 &&
              job.result.bytesRead == original.size() &&
              job.result.lastSuccessfulLba == 12 &&
              job.result.progressPercent == 100 &&
              job.result.unverifiedSectors == 0 &&
              disk.readLog.size() == 13 && disk.readLog.front().lba == 0 &&
              disk.readLog.back().lba == 12 &&
              disk.readLog.front().count == 1 &&
              job.result.ownershipReleased && !storage::storage_operation_active(),
              "read-only 512-byte full-disk scan covers first and final sectors and completes accurately");
        check(counters.readOperations == 13 && counters.writeOperations == 0 &&
              counters.sectorsWritten == 0 && counters.flushAttempts == 0,
              "512-byte surface scan issues reads only, with no writes or Flush");
        checkUnchanged(disk, original,
            "512-byte full-disk scan preserves every fixture byte");
        check(unregister_fake(index, disk),
              "512-byte surface scan releases its registration pin");
    }

    // NVMe read capability is independent of the default-disabled write and
    // Flush callbacks. The last 4Kn request is an exact one-sector remainder.
    {
        FakeDisk disk(4096, 7);
        for (size_t i = 0; i < disk.bytes.size(); ++i)
            disk.bytes[i] = static_cast<uint8_t>((i * 11u + 3u) & 0xFFu);
        const std::vector<uint8_t> original = disk.bytes;
        const uint8_t index = registerReadFixture(disk, block::BDEV_NVME,
            3u * 4096u, false);
        const auto request = makeRequest(index, 0, disk.sectorCount);
        storage::SurfaceVerificationJob job = {};
        const auto admitted = storage::begin_surface_verification_job(job,
            request);
        const bool settled = runToTerminal(job);
        check(index != 0xFF && admitted == storage::SURFACE_VERIFICATION_RUNNING &&
              settled && job.result.state ==
                  storage::SURFACE_VERIFICATION_COMPLETED &&
              job.result.logicalSectorSize == 4096 &&
              job.result.readableSectors == 7 &&
              job.result.bytesRead == original.size() &&
              job.result.lastSuccessfulLba == 6 &&
              disk.readLog.size() == 3 && disk.readLog[0].count == 3 &&
              disk.readLog[1].lba == 3 && disk.readLog[1].count == 3 &&
              disk.readLog[2].lba == 6 && disk.readLog[2].count == 1 &&
              job.result.allSelectedSectorsReadable,
              "read-only NVMe 4Kn scan succeeds with a non-round final batch");
        checkUnchanged(disk, original,
            "4Kn NVMe surface scan preserves every fixture byte");
        check(unregister_fake(index, disk),
              "4Kn surface scan releases its registration pin");
    }

    // The common engine accepts an explicit partition-sized extent and never
    // widens it to the whole device.
    {
        FakeDisk disk(512, 20);
        const std::vector<uint8_t> original = disk.bytes;
        const uint8_t index = registerReadFixture(disk, block::BDEV_AHCI,
            4u * 512u, false);
        const auto request = makeRequest(index, 3, 10);
        storage::SurfaceVerificationJob job = {};
        const auto admitted = storage::begin_surface_verification_job(job,
            request);
        const bool settled = runToTerminal(job);
        check(admitted == storage::SURFACE_VERIFICATION_RUNNING && settled &&
              job.result.state == storage::SURFACE_VERIFICATION_COMPLETED &&
              job.result.startLba == 3 && job.result.totalSectors == 10 &&
              job.result.readableSectors == 10 &&
              job.result.lastSuccessfulLba == 12 &&
              disk.readLog.size() == 3 && disk.readLog[0].lba == 3 &&
              disk.readLog[0].count == 4 && disk.readLog[1].lba == 7 &&
              disk.readLog[1].count == 4 && disk.readLog[2].lba == 11 &&
              disk.readLog[2].count == 2,
              "partition-bounded scan reads exactly the selected extent and final partial batch");
        checkUnchanged(disk, original,
            "partition-bounded surface scan preserves every fixture byte");
        check(unregister_fake(index, disk),
              "partition-bounded scan releases its registration pin");
    }

    // Empty, out-of-range, and overflowing caller extents fail before any
    // ownership acquisition or read callback.
    {
        FakeDisk disk(512, 16);
        const uint8_t index = registerReadFixture(disk, block::BDEV_AHCI,
            4096, false);
        storage::SurfaceVerificationJob job = {};
        auto request = makeRequest(index, 0, 0);
        const auto empty = storage::begin_surface_verification_job(job,
            request);
        request.startLba = 16;
        request.sectorCount = 1;
        const auto beyond = storage::begin_surface_verification_job(job,
            request);
        request.startLba = UINT64_MAX - 1u;
        request.sectorCount = 4;
        const auto overflow = storage::begin_surface_verification_job(job,
            request);
        check(empty == storage::SURFACE_VERIFICATION_NOT_ADMITTED &&
              beyond == storage::SURFACE_VERIFICATION_NOT_ADMITTED &&
              overflow == storage::SURFACE_VERIFICATION_NOT_ADMITTED &&
              job.result.reason ==
                  storage::SURFACE_VERIFICATION_REASON_INVALID_REQUEST &&
              !job.result.ownershipAcquired && disk.readLog.empty() &&
              !storage::storage_operation_active(),
              "empty, out-of-range, and overflowing surface scan ranges are rejected without I/O");
        check(unregister_fake(index, disk),
              "invalid surface scan requests retain no device pin");
    }

    // Geometry validation rejects unsupported sector size and capacity
    // multiplication overflow before entering the scan.
    {
        FakeDisk unsupported(256, 8);
        const uint8_t unsupportedIndex = registerReadFixture(unsupported,
            block::BDEV_AHCI, 0, false);
        auto request = makeRequest(unsupportedIndex, 0, 1);
        storage::SurfaceVerificationJob job = {};
        const auto state = storage::begin_surface_verification_job(job,
            request);
        check(state == storage::SURFACE_VERIFICATION_NOT_ADMITTED &&
              job.result.reason ==
                  storage::SURFACE_VERIFICATION_REASON_UNSUPPORTED_GEOMETRY &&
              !job.result.ownershipAcquired && unsupported.readLog.empty(),
              "unsupported logical-sector geometry is rejected");
        check(unregister_fake(unsupportedIndex, unsupported),
              "unsupported geometry retains no device pin");

        FakeDisk overflowing(512, UINT64_MAX / 512u + 1u, false);
        const uint8_t overflowIndex = registerReadFixture(overflowing,
            block::BDEV_AHCI, 0, false);
        request = makeRequest(overflowIndex, 0, 1);
        storage::SurfaceVerificationJob overflowJob = {};
        const auto overflowState = storage::begin_surface_verification_job(
            overflowJob, request);
        check(overflowState == storage::SURFACE_VERIFICATION_NOT_ADMITTED &&
              overflowJob.result.reason ==
                  storage::SURFACE_VERIFICATION_REASON_UNSUPPORTED_GEOMETRY &&
              overflowJob.result.ownershipReleased &&
              !storage::storage_operation_active() &&
              overflowing.readLog.empty(),
              "capacity-byte overflow is rejected and the acquired lease is released");
        check(unregister_fake(overflowIndex, overflowing),
              "overflowing capacity retains no device pin");
    }

    // A live registration with no read callback is not admitted, even when
    // its sector geometry is otherwise valid.
    {
        block::BlockDevice descriptor = {};
        descriptor.active = true;
        descriptor.type = block::BDEV_AHCI;
        descriptor.totalSectors = 8;
        descriptor.sectorSize = 512;
        descriptor.bootProvenance =
            block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT;
        std::strncpy(descriptor.name, "no-read-fixture",
                     sizeof(descriptor.name) - 1);
        const uint8_t index = block::register_device(descriptor);
        auto request = makeRequest(index, 0, 8);
        storage::SurfaceVerificationJob job = {};
        const auto state = storage::begin_surface_verification_job(job,
            request);
        check(state == storage::SURFACE_VERIFICATION_NOT_ADMITTED &&
              job.result.reason ==
                  storage::SURFACE_VERIFICATION_REASON_READ_UNAVAILABLE &&
              job.result.ownershipAcquired && job.result.ownershipReleased &&
              !storage::storage_operation_active(),
              "device without a read callback is rejected and its lease is released");
        check(block::unregister_device(index),
              "unsupported read operation retains no registration pin");
    }

    // First-error policy is bounded and explicit: the failed request is
    // recorded as a range, but no individual sector in that batch is called
    // bad and later batches are not issued.
    const auto runReadFailure = [&](uint64_t failingLba,
                                    uint64_t expectedReadable,
                                    uint32_t expectedFailedCount,
                                    uint64_t expectedUnattempted,
                                    block::Status transportStatus,
                                    uint64_t expectedRequests,
                                    const char* label) {
        FakeDisk disk(512, 10);
        const std::vector<uint8_t> original = disk.bytes;
        disk.failReadAtLba = failingLba;
        disk.failReadAtLbaMinCount = 1;
        disk.failReadStatus = transportStatus;
        const uint8_t index = registerReadFixture(disk, block::BDEV_AHCI,
            4u * 512u, false);
        const auto request = makeRequest(index, 0, 10);
        storage::SurfaceVerificationJob job = {};
        const auto admitted = storage::begin_surface_verification_job(job,
            request);
        const bool settled = runToTerminal(job);
        check(admitted == storage::SURFACE_VERIFICATION_RUNNING && settled &&
              job.result.state == storage::SURFACE_VERIFICATION_FAILED &&
              job.result.reason ==
                  storage::SURFACE_VERIFICATION_REASON_READ_FAILURE &&
              job.result.blockStatusValid &&
              job.result.blockStatus == transportStatus &&
              job.result.failureRangeValid &&
              job.result.failedLba == failingLba &&
              job.result.failedSectorCount == expectedFailedCount &&
              job.result.readableSectors == expectedReadable &&
              job.result.unattemptedSectors == expectedUnattempted &&
              !job.result.allSelectedSectorsReadable &&
              job.result.progressPercent < 100 &&
              job.result.ownershipReleased,
              label);
        check(job.result.readRequests == expectedRequests &&
              disk.readLog.size() == expectedRequests,
              "failed read range is not retried and no later batch begins");
        checkUnchanged(disk, original,
            "failed surface scan preserves every fixture byte and issues no writes or Flush");
        check(unregister_fake(index, disk),
              "failed surface scan releases its registration pin");
    };
    runReadFailure(0, 0, 4, 6, block::BLOCK_ERR_IO, 1,
        "first-batch read failure reports its transport status and exact request range");
    runReadFailure(4, 4, 4, 2, block::BLOCK_ERR_TIMEOUT, 2,
        "middle-batch timeout preserves prior readable coverage and exact failed range");
    runReadFailure(8, 8, 2, 0, block::BLOCK_ERR_IO, 3,
        "near-final read failure reports the two-sector tail range without false completion");

    // Stop before I/O and after one successful bounded batch. Stop is a
    // distinct incomplete result, not a read failure.
    {
        FakeDisk disk(512, 10);
        const std::vector<uint8_t> original = disk.bytes;
        const uint8_t index = registerReadFixture(disk, block::BDEV_AHCI,
            4u * 512u, false);
        const auto request = makeRequest(index, 0, 10);
        storage::SurfaceVerificationJob job = {};
        const auto admitted = storage::begin_surface_verification_job(job,
            request);
        const bool stopAccepted =
            storage::request_surface_verification_stop(job);
        const auto state = storage::step_surface_verification_job(job);
        check(admitted == storage::SURFACE_VERIFICATION_RUNNING &&
              stopAccepted && state == storage::SURFACE_VERIFICATION_STOPPED &&
              job.result.reason ==
                  storage::SURFACE_VERIFICATION_REASON_STOP_REQUESTED &&
              job.result.readRequests == 0 && disk.readLog.empty() &&
              job.result.readableSectors == 0 &&
              job.result.unverifiedSectors == 10 &&
              !job.result.allSelectedSectorsReadable &&
              !job.result.blockStatusValid && job.result.ownershipReleased,
              "Stop before the first read releases ownership and leaves the full range unverified");
        checkUnchanged(disk, original,
            "pre-read Stop leaves the complete fixture byte-identical");
        check(unregister_fake(index, disk),
              "pre-read Stop releases its device pin");
    }
    {
        FakeDisk disk(512, 10);
        const std::vector<uint8_t> original = disk.bytes;
        const uint8_t index = registerReadFixture(disk, block::BDEV_AHCI,
            4u * 512u, false);
        const auto request = makeRequest(index, 0, 10);
        storage::SurfaceVerificationJob job = {};
        const auto admitted = storage::begin_surface_verification_job(job,
            request);
        const auto firstStep = storage::step_surface_verification_job(job);
        const bool stopAccepted =
            storage::request_surface_verification_stop(job);
        const auto stopped = storage::step_surface_verification_job(job);
        const uint64_t readsAtStop = job.result.readRequests;
        (void)storage::step_surface_verification_job(job);
        check(admitted == storage::SURFACE_VERIFICATION_RUNNING &&
              firstStep == storage::SURFACE_VERIFICATION_RUNNING &&
              stopAccepted && stopped == storage::SURFACE_VERIFICATION_STOPPED &&
              job.result.readableSectors == 4 &&
              job.result.unverifiedSectors == 6 &&
              job.result.unattemptedSectors == 6 &&
              !job.result.failureRangeValid &&
              !job.result.allSelectedSectorsReadable &&
              job.result.reason ==
                  storage::SURFACE_VERIFICATION_REASON_STOP_REQUESTED &&
              readsAtStop == 1 && job.result.readRequests == readsAtStop &&
              disk.readLog.size() == 1 && job.result.ownershipReleased &&
              !storage::storage_operation_active(),
              "Stop after partial progress starts no additional batch and never reports complete");
        checkUnchanged(disk, original,
            "partial read-only Stop preserves every fixture byte");
        check(unregister_fake(index, disk),
              "partial Stop releases its device pin");
    }

    // The immutable request snapshot and shared operation owner prevent a
    // GUI selection change, duplicate scan, Format, Wipe, or erase from
    // redirecting or competing with the running job.
    {
        FakeDisk disk(512, 131);
        prepare_whole_disk_mbr(disk);
        const uint8_t index = registerReadFixture(disk, block::BDEV_AHCI,
            4u * 512u, false);
        storage::PartitionTableModel conflictTable = {};
        storage::PartitionEntry conflictPartition = {};
        const bool conflictTableParsed =
            storage::parse_partition_table(index, conflictTable) &&
            find_partition_number(conflictTable, 1, conflictPartition);
        storage::Fat32FormatRequest formatRequest = conflictTableParsed
            ? make_format_request(index, conflictPartition)
            : storage::Fat32FormatRequest{};
        storage::PartitionWipeRequest wipeRequest = conflictTableParsed
            ? make_partition_wipe_request(index, conflictPartition)
            : storage::PartitionWipeRequest{};
        storage::WholeDiskEraseRequest eraseRequest = {};
        eraseRequest.targetSnapshot = makeRequest(index, 2, 6).targetSnapshot;
        eraseRequest.expectedRegistryGeneration =
            eraseRequest.targetSnapshot.registryGeneration;
        eraseRequest.scope =
            storage::WHOLE_DISK_ERASE_ALL_ADDRESSABLE_SECTORS;
        storage::GptRepairRequest repairRequest = {};
        repairRequest.targetSnapshot = eraseRequest.targetSnapshot;
        repairRequest.expectedRegistryGeneration =
            repairRequest.targetSnapshot.registryGeneration;
        storage::DeletePartitionRequest deleteRequest = conflictTableParsed
            ? make_delete_request(index, conflictTable.scheme,
                conflictPartition)
            : storage::DeletePartitionRequest{};
        disk.readLog.clear();
        auto request = makeRequest(index, 2, 6);
        storage::SurfaceVerificationJob job = {};
        const auto admitted = storage::begin_surface_verification_job(job,
            request);
        const uint64_t operationId = job.result.operationId;
        const auto duplicateSameJob = storage::begin_surface_verification_job(
            job, request);
        request.startLba = 0;
        request.sectorCount = 10;
        storage::SurfaceVerificationJob duplicateJob = {};
        const auto duplicateOtherJob = storage::begin_surface_verification_job(
            duplicateJob, request);
        storage::Fat32FormatJob format = {};
        const auto formatState = storage::begin_fat32_format_job(format, {});
        storage::PartitionWipeJob wipe = {};
        const auto wipeState = storage::begin_partition_wipe_job(wipe,
            wipeRequest);
        storage::WholeDiskEraseJob erase = {};
        const auto eraseState = storage::begin_whole_disk_erase_job(erase,
            eraseRequest);
        storage::Fat32FormatResult quickResult = {};
        const auto quickState = storage::quick_reformat_fat32_partition(
            formatRequest, quickResult);
        storage::GptRepairPlan repairPlan = {};
        storage::GptRepairResult repairResult = {};
        const auto repairState = storage::prepare_gpt_repair(repairRequest,
            repairPlan, repairResult);
        storage::DeletePartitionPlan deletePlan = {};
        storage::DeletePartitionResult deleteResult = {};
        const auto deleteState = conflictTableParsed
            ? storage::prepare_delete_partition(deleteRequest, deletePlan,
                deleteResult)
            : storage::DELETE_PARTITION_INVALID_REQUEST;
        const auto mountResult = conflictTableParsed
            ? vfs::mount_partition_detailed("/dm35-surface-scan-conflict",
                index, conflictPartition.partitionNumber)
            : vfs::PartitionMountResult{0xFF,
                vfs::PARTITION_MOUNT_INVALID_ARGUMENT};
        const bool unregisterBlocked = !block::unregister_device(index);
        const auto firstStep = storage::step_surface_verification_job(job);
        const bool stopAccepted =
            storage::request_surface_verification_stop(job);
        const auto terminal = storage::step_surface_verification_job(job);
        const uint64_t requestsAtTerminal = job.result.readRequests;
        (void)storage::step_surface_verification_job(job);
        check(admitted == storage::SURFACE_VERIFICATION_RUNNING &&
              duplicateSameJob == storage::SURFACE_VERIFICATION_RUNNING &&
              duplicateOtherJob ==
                  storage::SURFACE_VERIFICATION_NOT_ADMITTED &&
              duplicateJob.result.reason ==
                  storage::SURFACE_VERIFICATION_REASON_OPERATION_BUSY &&
              job.result.operationId == operationId &&
              job.result.startLba == 2 && job.result.totalSectors == 6 &&
              formatState == storage::FAT32_FORMAT_JOB_FAILED &&
              format.result.status == storage::FAT32_FORMAT_OPERATION_BUSY &&
              wipeState == storage::PARTITION_WIPE_NOT_ADMITTED &&
              wipe.result.reason == storage::PARTITION_WIPE_REASON_OPERATION_BUSY &&
              eraseState == storage::WHOLE_DISK_ERASE_NOT_ADMITTED &&
              erase.result.reason ==
                  storage::WHOLE_DISK_ERASE_REASON_OPERATION_BUSY &&
              quickState == storage::FAT32_FORMAT_OPERATION_BUSY &&
              repairState == storage::GPT_REPAIR_OPERATION_BUSY &&
              deleteState == storage::DELETE_PARTITION_OPERATION_BUSY &&
              mountResult.error == vfs::PARTITION_MOUNT_OPERATION_BUSY &&
              conflictTableParsed &&
              unregisterBlocked &&
              firstStep == storage::SURFACE_VERIFICATION_RUNNING && stopAccepted &&
              terminal == storage::SURFACE_VERIFICATION_STOPPED &&
              disk.readLog.size() == 1 && disk.readLog.front().lba == 2 &&
              disk.readLog.front().count == 4 &&
              job.result.readableSectors == 4 &&
              job.result.unverifiedSectors == 2 &&
              job.result.ownershipReleased && job.ownershipReleaseAttempted &&
              !storage::storage_operation_active() &&
              job.result.readRequests == requestsAtTerminal,
              "scan ownership blocks duplicates, Format, Quick Reformat, Wipe, Erase, Delete, GPT Repair, mounts, then releases exactly once");
        check(disk.readLog.size() == 1 && disk.readLog.front().lba == 2 &&
              job.result.readableSectors == 4 &&
              job.result.unverifiedSectors == 2,
              "changed caller selection cannot redirect a queued scan request");
        check(unregister_fake(index, disk),
              "completed ownership release permits device unregister");
    }

    // The reverse conflict direction is also required: an active destructive
    // engine owns the same global lease and prevents a read scan from entering.
    {
        FakeDisk disk(512, 131);
        prepare_whole_disk_mbr(disk);
        const uint8_t index = register_fake(disk, true, true, true,
            false, 0, 1024u);
        storage::WholeDiskEraseJob erase = {};
        const auto eraseBegin = storage::begin_whole_disk_erase_job(erase,
            make_whole_disk_erase_request(index));
        const size_t readsBeforeScan = disk.readLog.size();
        const auto request = makeRequest(index, 0, disk.sectorCount);
        storage::SurfaceVerificationJob scan = {};
        const auto scanBegin = storage::begin_surface_verification_job(scan,
            request);
        const bool stopAccepted =
            storage::request_whole_disk_erase_stop(erase);
        const auto eraseStopped = storage::step_whole_disk_erase_job(erase);
        check(eraseBegin == storage::WHOLE_DISK_ERASE_RUNNING &&
              scanBegin == storage::SURFACE_VERIFICATION_NOT_ADMITTED &&
              scan.result.reason ==
                  storage::SURFACE_VERIFICATION_REASON_OPERATION_BUSY &&
              !scan.result.ownershipAcquired &&
              disk.readLog.size() == readsBeforeScan && stopAccepted &&
              eraseStopped == storage::WHOLE_DISK_ERASE_STOPPED &&
              erase.result.ownershipReleased &&
              !storage::storage_operation_active(),
              "active whole-disk erase excludes scan admission without issuing scan reads");
        check(disk.writeAttempts == 0 && disk.writes == 0,
              "destructive-operation conflict fixture is stopped before its first write");
        check(unregister_fake(index, disk),
              "conflicting whole-disk operation releases its device pin");
    }

    // An unrelated registry generation change is fail-closed, and the old
    // operation never follows a same-capacity replacement registration.
    {
        FakeDisk disk(512, 12);
        FakeDisk unrelated(512, 4);
        const uint8_t index = registerReadFixture(disk, block::BDEV_AHCI,
            4u * 512u, false);
        const auto request = makeRequest(index, 0, 12);
        storage::SurfaceVerificationJob job = {};
        (void)storage::begin_surface_verification_job(job, request);
        (void)storage::step_surface_verification_job(job);
        const uint8_t unrelatedIndex = registerReadFixture(unrelated,
            block::BDEV_AHCI, 0, false);
        const auto invalidated = storage::step_surface_verification_job(job);
        check(invalidated == storage::SURFACE_VERIFICATION_FAILED &&
              job.result.reason ==
                  storage::SURFACE_VERIFICATION_REASON_REGISTRATION_INVALIDATED &&
              job.result.readableSectors == 4 && disk.readLog.size() == 1 &&
              job.result.unattemptedSectors == 8 &&
              job.result.ownershipReleased,
              "registry-generation invalidation stops before another read");
        check(unregister_fake(index, disk) &&
              unregister_fake(unrelatedIndex, unrelated),
              "registry invalidation releases ownership and the exact target pin");
    }
    {
        FakeDisk disk(512, 16);
        FakeDisk replacement(512, 16);
        const std::vector<uint8_t> original = disk.bytes;
        const std::vector<uint8_t> replacementOriginal = replacement.bytes;
        disk.removeOnScanReadLba = 1;
        disk.removeOnScanReadMinCount = 1;
        disk.replacementDuringScan = &replacement;
        const uint8_t index = registerReadFixture(disk, block::BDEV_ATA_PIO,
            0, false);
        const auto request = makeRequest(index, 0, 16);
        storage::SurfaceVerificationJob job = {};
        (void)storage::begin_surface_verification_job(job, request);
        (void)storage::step_surface_verification_job(job);
        const auto removed = storage::step_surface_verification_job(job);
        const uint64_t oldRegistration = job.result.targetIdentity.registrationId;
        const bool replacementUntouched = replacement.readLog.empty();
        const bool oldStopped = disk.readLog.size() == 2 &&
            disk.readLog.back().lba == 1;
        storage::TargetIdentity freshIdentity = {};
        const bool freshCaptured = disk.replacementRegisteredDuringScan &&
            storage::capture_target_identity(replacement.registryIndex,
                                             freshIdentity);
        const bool distinctRegistration = freshCaptured &&
            freshIdentity.registrationId != oldRegistration;
        storage::SurfaceVerificationJob freshJob = {};
        storage::SurfaceVerificationRequest freshRequest = {};
        freshRequest.targetSnapshot = freshIdentity;
        freshRequest.startLba = 0;
        freshRequest.sectorCount = 16;
        const auto freshBegin = storage::begin_surface_verification_job(
            freshJob, freshRequest);
        const bool freshSettled = runToTerminal(freshJob);
        check(removed == storage::SURFACE_VERIFICATION_FAILED &&
              job.result.reason ==
                  storage::SURFACE_VERIFICATION_REASON_DEVICE_REMOVED &&
              job.result.failureRangeValid && job.result.failedLba == 1 &&
              job.result.failedSectorCount == 1 &&
              job.result.readableSectors == 1 && oldStopped &&
              replacementUntouched && distinctRegistration &&
              job.result.ownershipReleased,
              "removal during scan terminates the old registration without reading its same-capacity replacement");
        check(freshBegin == storage::SURFACE_VERIFICATION_RUNNING &&
              freshSettled && freshJob.result.state ==
                  storage::SURFACE_VERIFICATION_COMPLETED &&
              freshJob.result.targetIdentity.registrationId != oldRegistration &&
              freshJob.result.readableSectors == 16,
              "replacement media is readable only through a fresh explicitly admitted scan");
        checkUnchanged(disk, original,
            "removed old-media fixture remains byte-identical");
        checkUnchanged(replacement, replacementOriginal,
            "same-capacity replacement remains byte-identical");
        if (replacement.registryIndex != 0xFF)
            (void)unregister_fake(replacement.registryIndex, replacement);
        g_fakeDisks[disk.driverId] = nullptr;
    }

    std::printf("DM35 read-only surface verification tests: %d checks, %d failures\n",
        g_checks - checksBefore, g_failures - failuresBefore);
}

void run_disk_manager_wipe_ui_tests()
{
    const int checksBefore = g_checks;
    const int failuresBefore = g_failures;
    namespace wipeUi = apps::disk_manager_wipe_ui;

    wipeUi::WipeActionEligibility eligible = {};
    eligible.partitionSelected = true;
    eligible.identityValid = true;
    eligible.stableMediaIdentity = true;
    eligible.validPartitionTable = true;
    eligible.validPartitionGeometry = true;
    eligible.transport = block::BDEV_ATA_PIO;
    eligible.deviceOnline = true;
    eligible.readable = true;
    eligible.writable = true;
    eligible.durabilityQualified = true;
    eligible.unmounted = true;
    eligible.bootSafe = true;
    eligible.operationIdle = true;
    wipeUi::WipeActionEligibility blocked = eligible;
    check(wipeUi::wipe_action_block_reason(eligible) ==
              wipeUi::WIPE_ACTION_READY,
          "Disk Manager exposes wipe only when the selected partition is eligible");

    blocked = eligible;
    blocked.stableMediaIdentity = false;
    check(wipeUi::wipe_action_block_reason(blocked) ==
              wipeUi::WIPE_ACTION_IDENTITY_UNCERTAIN,
          "Disk Manager disables wipe when the selected media has no stable identifier");

    blocked.partitionSelected = false;
    check(wipeUi::wipe_action_block_reason(blocked) ==
              wipeUi::WIPE_ACTION_PARTITION_NOT_SELECTED,
          "a device row or unselected extent cannot become a wipe target");
    blocked = eligible;
    blocked.validPartitionGeometry = false;
    check(wipeUi::wipe_action_block_reason(blocked) ==
              wipeUi::WIPE_ACTION_GEOMETRY_INVALID,
          "whole-device and malformed extents are ineligible");
    blocked = eligible;
    blocked.validPartitionTable = false;
    check(wipeUi::wipe_action_block_reason(blocked) ==
              wipeUi::WIPE_ACTION_TABLE_INVALID,
          "invalid or unsupported partition tables are ineligible");
    blocked = eligible;
    blocked.identityValid = false;
    check(wipeUi::wipe_action_block_reason(blocked) ==
              wipeUi::WIPE_ACTION_IDENTITY_INVALID,
          "a missing or replaced registration is ineligible");
    blocked = eligible;
    blocked.bootSafe = false;
    check(wipeUi::wipe_action_block_reason(blocked) ==
              wipeUi::WIPE_ACTION_PROTECTED,
          "boot, root, and protected partition targets are ineligible");
    blocked = eligible;
    blocked.unmounted = false;
    check(wipeUi::wipe_action_block_reason(blocked) ==
              wipeUi::WIPE_ACTION_MOUNTED,
          "mounted targets are ineligible");
    blocked = eligible;
    blocked.writable = false;
    check(wipeUi::wipe_action_block_reason(blocked) ==
              wipeUi::WIPE_ACTION_READ_ONLY,
          "read-only targets are ineligible");
    blocked = eligible;
    blocked.transport = block::BDEV_NVME;
    check(wipeUi::wipe_action_block_reason(blocked) ==
              wipeUi::WIPE_ACTION_NVME_UNQUALIFIED,
          "NVMe stays denied by the GUI eligibility policy");
    blocked = eligible;
    blocked.transport = block::BDEV_RAMDISK;
    check(wipeUi::wipe_action_block_reason(blocked) ==
              wipeUi::WIPE_ACTION_TRANSPORT_UNSUPPORTED,
          "unqualified transports cannot enable the wipe action");
    blocked = eligible;
    blocked.durabilityQualified = false;
    check(wipeUi::wipe_action_block_reason(blocked) ==
              wipeUi::WIPE_ACTION_DURABILITY_UNKNOWN,
          "unknown write durability keeps the wipe action disabled");
    blocked = eligible;
    blocked.operationIdle = false;
    check(wipeUi::wipe_action_block_reason(blocked) ==
              wipeUi::WIPE_ACTION_OPERATION_BUSY,
          "a conflicting Format or destructive operation blocks wiping");

    storage::TargetIdentity captured = {};
    captured.registryGeneration = 12;
    captured.registrationId = 34;
    captured.globalIndex = 2;
    captured.transport = block::BDEV_ATA_PIO;
    captured.totalLogicalSectors = 128;
    captured.logicalSectorSize = 512;
    std::strcpy(captured.name, "Disposable test disk");
    storage::PartitionEntry partition = {};
    partition.partitionNumber = 1;
    partition.mbrType = 0x83;
    partition.startLba = 8;
    partition.endLba = 15;
    partition.sectorCount = 8;
    storage::PartitionWipeRequest request = {};
    wipeUi::bind_wipe_request(request, captured,
        storage::PARTITION_SCHEME_MBR, partition, nullptr, 0xD34A5EEDu);
    const storage::PartitionEntry differentPartition = partition;
    storage::TargetIdentity changedIdentity = captured;
    changedIdentity.registrationId += 1;
    check(request.targetSnapshot.registrationId == captured.registrationId &&
          request.partitionSnapshot.startLba == partition.startLba &&
          request.mbrDiskSignature == 0xD34A5EEDu &&
          request.expectedRegistryGeneration == captured.registryGeneration,
          "confirmation captures immutable device, table, and partition identity");
    check(wipeUi::wipe_confirmation_binding_matches(request, captured,
              storage::PARTITION_SCHEME_MBR, partition),
          "the captured registration and exact partition pass confirmation revalidation");
    check(!wipeUi::wipe_confirmation_binding_matches(request, changedIdentity,
              storage::PARTITION_SCHEME_MBR, partition),
          "device registration replacement invalidates the confirmation");
    changedIdentity = captured;
    changedIdentity.registryGeneration += 1;
    check(!wipeUi::wipe_confirmation_binding_matches(request, changedIdentity,
              storage::PARTITION_SCHEME_MBR, partition),
          "registry generation change invalidates the confirmation");
    check(!wipeUi::wipe_confirmation_binding_matches(request, captured,
              storage::PARTITION_SCHEME_GPT, partition),
          "partition-table scheme change invalidates the confirmation");
    storage::PartitionEntry movedPartition = partition;
    movedPartition.startLba += 1;
    check(!wipeUi::wipe_confirmation_binding_matches(request, captured,
              storage::PARTITION_SCHEME_MBR, movedPartition),
          "changed selection or geometry cannot retarget the captured wipe");
    storage::PartitionWipeRequest immutableRequest = request;
    storage::PartitionEntry changedSelection = partition;
    changedSelection.startLba = 32;
    check(immutableRequest.partitionSnapshot.startLba == 8 &&
          immutableRequest.targetSnapshot.registrationId == 34,
          "changing the current row leaves the operation request bound to its original target");
    check(!wipeUi::wipe_partition_snapshot_matches(changedSelection,
              differentPartition),
          "selection changes do not match the captured partition tuple");

    check(!wipeUi::wipe_confirmation_can_start(true,
              wipeUi::WIPE_ACTION_READY, ""),
          "confirmation starts disabled with an empty field");
    check(!wipeUi::wipe_confirmation_can_start(true,
              wipeUi::WIPE_ACTION_READY, "WIPX"),
          "wrong deliberate confirmation is rejected");
    check(!wipeUi::wipe_confirmation_can_start(false,
              wipeUi::WIPE_ACTION_READY, "WIPE"),
          "confirmation cannot start after target revalidation fails");
    check(wipeUi::wipe_confirmation_can_start(true,
              wipeUi::WIPE_ACTION_READY, "WIPE"),
          "the exact deliberate confirmation can start an eligible target");

    storage::PartitionWipeResult progress = {};
    progress.progressPercent = 37;
    progress.bytesWritten = 4096;
    progress.totalBytes = 16384;
    check(wipeUi::wipe_progress_value(progress) == 37,
          "the GUI progress bar uses the engine counter directly");
    storage::PartitionWipeJob closeJob = {};
    closeJob.result.state = storage::PARTITION_WIPE_RUNNING;
    check(!wipeUi::request_wipe_stop_before_close(closeJob) &&
          closeJob.result.stopRequested &&
          wipeUi::wipe_job_running(closeJob),
          "an active wipe keeps the Disk Manager close request from destroying ownership");
    closeJob.result.state = storage::PARTITION_WIPE_STOPPED;
    check(wipeUi::request_wipe_stop_before_close(closeJob),
          "close becomes available after the wipe reaches a terminal state");
    check(std::strstr(wipeUi::wipe_terminal_message(
              storage::PARTITION_WIPE_STOPPED, 0), "No sectors were written") != nullptr,
          "Stop before the first write reports no overwrite");
    check(std::strstr(wipeUi::wipe_terminal_message(
              storage::PARTITION_WIPE_STOPPED, 1), "data may be lost") != nullptr,
          "partial Stop reports possible data loss");
    check(std::strstr(wipeUi::wipe_terminal_message(
              storage::PARTITION_WIPE_FAILED, 1), "may be partially overwritten") != nullptr,
          "write or Flush failure cannot use the completion message");
    check(std::strstr(wipeUi::wipe_terminal_message(
              storage::PARTITION_WIPE_COMPLETED, 8), "overwritten with zeros") != nullptr,
          "completion wording is reserved for the engine Completed state");

    std::printf("DM34 Disk Manager wipe UI policy: %d checks, %d failures\n",
        g_checks - checksBefore, g_failures - failuresBefore);
}

void run_disk_manager_whole_erase_ui_tests()
{
    const int checksBefore = g_checks;
    const int failuresBefore = g_failures;
    namespace eraseUi = apps::disk_manager_whole_disk_erase_ui;

    check(eraseUi::stop_button_background(false) !=
              eraseUi::stop_button_background(true),
          "focused whole-disk Stop Erase has a distinct visible button state");
    check(eraseUi::running_tab_navigation_enabled(false, true) &&
              !eraseUi::running_tab_navigation_enabled(false, false) &&
              eraseUi::running_tab_focuses_stop_button(false, true, false) &&
              !eraseUi::running_tab_focuses_stop_button(false, false, false),
          "the separate whole-disk Running state accepts Tab and focuses its Stop button");

    FakeDisk disk(512, 131);
    prepare_whole_disk_mbr(disk);
    const uint8_t index = register_fake(disk, true, true, true,
        false, 0, 1024u);
    storage::TargetIdentity target = {};
    storage::capture_target_identity(index, target);
    storage::WholeDiskEraseProbe captured = {};
    const auto probeState = storage::probe_whole_disk_erase_target(
        target, captured);
    check(probeState == storage::WHOLE_DISK_ERASE_REASON_NONE &&
          captured.reason == storage::WHOLE_DISK_ERASE_REASON_NONE &&
          captured.partitionScheme == storage::PARTITION_SCHEME_MBR &&
          captured.partitionCount == 2 &&
          captured.layoutFingerprint[0] != 0 &&
          captured.capabilities.totalLogicalSectors == disk.sectorCount &&
          captured.capabilities.logicalSectorSize == disk.sectorSize,
          "whole-disk GUI uses the production engine probe and captures eligible disk properties");
    check(eraseUi::whole_erase_action_block_reason(true, captured, true) ==
              eraseUi::WHOLE_ERASE_UI_READY,
          "only a disk-row selection with an eligible engine probe and unique serial enables the action");
    check(eraseUi::whole_erase_action_block_reason(false, captured, true) ==
              eraseUi::WHOLE_ERASE_UI_DISK_ROW_REQUIRED &&
          eraseUi::whole_erase_action_block_reason(true, captured, false) ==
              eraseUi::WHOLE_ERASE_UI_DUPLICATE_SERIAL,
          "partition and unallocated selections and duplicate serials fail closed");
    storage::WholeDiskEraseProbe noSerial = captured;
    noSerial.targetIdentity.serial[0] = '\0';
    check(eraseUi::whole_erase_action_block_reason(true, noSerial, true) ==
              eraseUi::WHOLE_ERASE_UI_STABLE_SERIAL_REQUIRED &&
          eraseUi::whole_erase_action_block_reason(true, captured, true) ==
              eraseUi::WHOLE_ERASE_UI_READY,
          "missing serial identity fails closed while unique stable identity is accepted");

    char phrase[64] = {};
    check(eraseUi::build_confirmation_phrase(target.serial, phrase,
              sizeof(phrase)) && std::strcmp(phrase, "ERASE FAKE-ONLY") == 0,
          "confirmation phrase is built from the captured stable device serial");
    check(!eraseUi::confirmation_phrase_matches("", phrase) &&
          !eraseUi::confirmation_phrase_matches("ERASE FAKE-OTHER", phrase) &&
          !eraseUi::confirmation_phrase_matches("ERASE", phrase) &&
          eraseUi::confirmation_phrase_matches("ERASE FAKE-ONLY", phrase),
          "empty and wrong phrases fail while the exact target phrase succeeds");
    check(!eraseUi::stable_serial_is_usable("") &&
          !eraseUi::stable_serial_is_usable("dsk") &&
          !eraseUi::build_confirmation_phrase("", phrase, sizeof(phrase)),
          "missing or too-short serial identity prevents whole-disk confirmation");
    eraseUi::build_confirmation_phrase(target.serial, phrase, sizeof(phrase));

    storage::WholeDiskEraseProbe current = {};
    storage::probe_whole_disk_erase_target(target, current);
    check(current.reason == storage::WHOLE_DISK_ERASE_REASON_NONE &&
          captured.reason == storage::WHOLE_DISK_ERASE_REASON_NONE,
          "both captured and current whole-disk engine probes are eligible");
    check(eraseUi::confirmation_snapshot_matches(captured, current),
          "exact engine probe snapshot matches the captured confirmation target");
    check(eraseUi::confirmation_phrase_matches("ERASE FAKE-ONLY", phrase) &&
          eraseUi::confirmation_can_start(true, captured, current,
              "ERASE FAKE-ONLY", phrase),
          "confirmed input is bound to the captured disk and full current engine snapshot");
    check(!eraseUi::confirmation_can_start(false, captured, current,
              "ERASE FAKE-ONLY", phrase),
          "changing from the selected disk row invalidates confirmation");
    storage::WholeDiskEraseProbe changed = current;
    changed.targetIdentity.registrationId += 1;
    check(!eraseUi::confirmation_snapshot_matches(captured, changed),
          "device replacement invalidates target-bound confirmation");
    changed = current;
    changed.targetIdentity.registryGeneration += 1;
    check(!eraseUi::confirmation_snapshot_matches(captured, changed),
          "registry generation changes invalidate confirmation");
    changed = current;
    changed.targetIdentity.totalLogicalSectors += 1;
    check(!eraseUi::confirmation_snapshot_matches(captured, changed),
          "capacity changes invalidate confirmation");
    changed = current;
    changed.targetIdentity.logicalSectorSize *= 2;
    check(!eraseUi::confirmation_snapshot_matches(captured, changed),
          "logical-sector geometry changes invalidate confirmation");
    changed = current;
    changed.capabilities.flushSemanticsKnown = false;
    check(!eraseUi::confirmation_snapshot_matches(captured, changed),
          "required durability capability changes invalidate confirmation");
    changed = current;
    changed.layoutFingerprint[0] ^= 1u;
    check(!eraseUi::confirmation_snapshot_matches(captured, changed),
          "partition-layout changes invalidate confirmation");
    changed = current;
    changed.reason = storage::WHOLE_DISK_ERASE_REASON_MOUNTED_CHILD;
    check(!eraseUi::confirmation_snapshot_matches(captured, changed),
          "new mount protection invalidates confirmation and admission");

    // The production engine probe rejects the same boot, mount, capability,
    // and operation-ownership cases used by begin admission.
    vfs::test_clear_mounts();
    storage::StorageOperationLease busyLease = {};
    const auto lockState = storage::try_acquire_storage_operation(busyLease);
    check(lockState == storage::STORAGE_OPERATION_LOCK_ACQUIRED &&
          storage::probe_whole_disk_erase_target(target, current) ==
              storage::WHOLE_DISK_ERASE_REASON_OPERATION_BUSY,
          "a conflicting production storage-operation owner disables the action");
    check(storage::release_storage_operation(busyLease),
          "the probe conflict check leaves operation ownership releasable");
    vfs::test_set_mount(0, true, index, "/data");
    check(storage::probe_whole_disk_erase_target(target, current) ==
              storage::WHOLE_DISK_ERASE_REASON_MOUNTED_CHILD,
          "an active mounted child is rejected by the production engine probe");
    vfs::test_clear_mounts();
    vfs::test_set_mount(0, true, index, "/");
    check(storage::probe_whole_disk_erase_target(target, current) ==
              storage::WHOLE_DISK_ERASE_REASON_ROOT_BACKING,
          "root-backed storage is rejected by the production engine probe");
    vfs::test_clear_mounts();
    unregister_fake(index, disk);

    FakeDisk bootDisk(512, 131);
    prepare_whole_disk_mbr(bootDisk);
    const uint8_t bootIndex = register_fake(bootDisk, true, true, true,
        false, 0, 1024u, block::BOOT_PROVENANCE_BOOT_BACKING);
    storage::capture_target_identity(bootIndex, target);
    check(storage::probe_whole_disk_erase_target(target, current) ==
              storage::WHOLE_DISK_ERASE_REASON_BOOT_BACKING,
          "running boot media is rejected by the production engine probe");
    unregister_fake(bootIndex, bootDisk);

    FakeDisk unknownBoot(512, 131);
    prepare_whole_disk_mbr(unknownBoot);
    const uint8_t unknownIndex = register_fake(unknownBoot, true, true, true,
        false, 0, 1024u, block::BOOT_PROVENANCE_UNKNOWN);
    storage::capture_target_identity(unknownIndex, target);
    check(storage::probe_whole_disk_erase_target(target, current) ==
              storage::WHOLE_DISK_ERASE_REASON_BOOT_IDENTITY_UNKNOWN,
          "ambiguous boot provenance stays fail-closed in the GUI probe");
    unregister_fake(unknownIndex, unknownBoot);

    FakeDisk readOnlyDisk(512, 131);
    prepare_whole_disk_mbr(readOnlyDisk);
    const uint8_t readOnlyIndex = register_fake(readOnlyDisk, false, true, true,
        false, 0, 1024u);
    storage::capture_target_identity(readOnlyIndex, target);
    check(storage::probe_whole_disk_erase_target(target, current) ==
              storage::WHOLE_DISK_ERASE_REASON_READ_ONLY,
          "read-only media remains visible but is rejected by engine eligibility");
    unregister_fake(readOnlyIndex, readOnlyDisk);

    FakeDisk nvmeDisk(512, 131);
    prepare_whole_disk_mbr(nvmeDisk);
    const uint8_t nvmeIndex = register_fake(nvmeDisk, true, true, true,
        false, 0, 1024u,
        block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT, block::BDEV_NVME);
    storage::capture_target_identity(nvmeIndex, target);
    check(storage::probe_whole_disk_erase_target(target, current) ==
              storage::WHOLE_DISK_ERASE_REASON_UNSUPPORTED_TRANSPORT,
          "NVMe remains disabled regardless of GUI selection or typed phrase");
    unregister_fake(nvmeIndex, nvmeDisk);

    // Same-capacity re-registration and a changed valid partition map cannot
    // reuse the first confirmation snapshot.
    FakeDisk replacement(512, 131);
    prepare_whole_disk_mbr(replacement);
    const uint8_t replacementIndex = register_fake(replacement, true, true,
        true, false, 0, 1024u);
    storage::capture_target_identity(replacementIndex, target);
    storage::WholeDiskEraseProbe replacementProbe = {};
    storage::probe_whole_disk_erase_target(target, replacementProbe);
    check(!eraseUi::confirmation_snapshot_matches(captured, replacementProbe),
          "a new same-capacity registration cannot satisfy the old confirmation");
    set_mbr_partition(replacement, 0, 0, 0x0C, 9, 8);
    storage::WholeDiskEraseProbe changedLayout = {};
    storage::probe_whole_disk_erase_target(target, changedLayout);
    check(changedLayout.reason == storage::WHOLE_DISK_ERASE_REASON_NONE &&
          !eraseUi::confirmation_snapshot_matches(replacementProbe,
                                                   changedLayout),
          "a changed but otherwise eligible partition layout requires fresh confirmation");
    unregister_fake(replacementIndex, replacement);

    // Run the actual cooperative engine through full write and Flush states;
    // UI progress reads the engine counter and cannot claim 100% early.
    FakeDisk completeDisk(512, 131);
    prepare_whole_disk_mbr(completeDisk);
    const uint8_t completeIndex = register_fake(completeDisk, true, true,
        true, false, 0, 1024u * 1024u);
    storage::WholeDiskEraseJob completeJob = {};
    storage::begin_whole_disk_erase_job(completeJob,
        make_whole_disk_erase_request(completeIndex));
    const auto writingState = storage::step_whole_disk_erase_job(completeJob);
    check(writingState == storage::WHOLE_DISK_ERASE_RUNNING &&
          completeJob.result.sectorsWritten == completeDisk.sectorCount &&
          eraseUi::progress_value(completeJob.result) == 99,
          "progress follows actual written sectors and stays below 100 before Flush");
    const auto completedState = storage::step_whole_disk_erase_job(completeJob);
    check(completedState == storage::WHOLE_DISK_ERASE_COMPLETED &&
          completeJob.result.durabilityConfirmed &&
          eraseUi::progress_value(completeJob.result) == 100 &&
          std::strstr(eraseUi::terminal_message(completedState, true),
              "All addressable logical sectors were overwritten with zeros") != nullptr,
          "100% and completion wording require the production engine's successful Flush");
    storage::PartitionTableModel erasedTable = {};
    check(storage::parse_partition_table(completeIndex, erasedTable) &&
          erasedTable.state == storage::DISK_STATE_NOT_INITIALIZED,
          "inventory parsing after LBA 0 destruction reports uninitialized media without recreating a table");
    check(!storage::storage_operation_active() &&
          completeJob.result.ownershipReleased,
          "terminal completion releases the exact operation lease before inventory refresh");
    unregister_fake(completeIndex, completeDisk);

    FakeDisk stopDisk(512, 131);
    prepare_whole_disk_mbr(stopDisk);
    const uint8_t stopIndex = register_fake(stopDisk, true, true, true,
        false, 0, 1024u);
    storage::WholeDiskEraseJob stopJob = {};
    storage::begin_whole_disk_erase_job(stopJob,
        make_whole_disk_erase_request(stopIndex));
    check(!eraseUi::request_stop_before_close(stopJob) &&
          stopJob.result.stopRequested &&
          storage::step_whole_disk_erase_job(stopJob) ==
              storage::WHOLE_DISK_ERASE_STOPPED &&
          !stopJob.result.writeAttempted && stopDisk.writeAttempts == 0 &&
          std::strstr(eraseUi::terminal_message(stopJob.result.state,
              stopJob.result.writeAttempted), "No sectors were changed") != nullptr,
          "application Close before the first write requests Stop and reports no media change");
    check(stopJob.result.ownershipReleased && !storage::storage_operation_active() &&
          eraseUi::request_stop_before_close(stopJob),
          "close becomes safe only after pre-write Stop settlement releases ownership");
    unregister_fake(stopIndex, stopDisk);

    FakeDisk partialDisk(512, 131);
    prepare_whole_disk_mbr(partialDisk);
    const uint8_t partialIndex = register_fake(partialDisk, true, true, true,
        false, 0, 1024u);
    storage::WholeDiskEraseJob partialJob = {};
    storage::begin_whole_disk_erase_job(partialJob,
        make_whole_disk_erase_request(partialIndex));
    storage::step_whole_disk_erase_job(partialJob);
    check(partialJob.result.sectorsWritten != 0 &&
          !eraseUi::request_stop_before_close(partialJob) &&
          storage::step_whole_disk_erase_job(partialJob) ==
              storage::WHOLE_DISK_ERASE_STOPPED &&
          std::strstr(eraseUi::terminal_message(partialJob.result.state,
              partialJob.result.writeAttempted),
              "may be partially overwritten") != nullptr &&
          partialJob.result.flushAttempted &&
          partialJob.result.durabilityConfirmed &&
          partialJob.result.ownershipReleased,
          "Close during partial erase requests Stop, Flushes, reports data loss, and releases ownership");
    check(eraseUi::request_stop_before_close(partialJob),
          "window teardown becomes allowed after partial erase settlement");
    unregister_fake(partialIndex, partialDisk);

    check(std::strstr(eraseUi::terminal_message(
              storage::WHOLE_DISK_ERASE_FAILED, true),
              "may be partially overwritten") != nullptr &&
          std::strstr(eraseUi::terminal_message(
              storage::WHOLE_DISK_ERASE_STOPPED, true),
              "may no longer contain a usable partition table") != nullptr,
          "write and Flush failures and partial Stop retain truthful destructive-result wording");

    std::printf("DM34 Disk Manager whole-disk erase UI/operation: %d checks, %d failures\n",
        g_checks - checksBefore, g_failures - failuresBefore);
}

void run_disk_manager_surface_verification_ui_tests()
{
    const int checksBefore = g_checks;
    const int failuresBefore = g_failures;
    namespace verifyUi = apps::disk_manager_surface_verification_ui;

    FakeDisk disk(512, 131);
    prepare_whole_disk_mbr(disk);
    const std::vector<uint8_t> pristine = disk.bytes;
    const uint8_t index = register_fake(disk, false, true, false,
        false, 0, 1024u);
    storage::TargetIdentity target = {};
    storage::DeviceCapabilities capabilities = {};
    storage::PartitionTableModel table = {};
    const bool captured = storage::capture_target_identity(index, target) &&
        storage::query_device_capabilities(index, capabilities) &&
        storage::parse_partition_table(index, table);
    check(captured && !capabilities.writable && capabilities.readable &&
          verifyUi::valid_partition_table(table),
          "production target and validated MBR map support a read-only GUI target");

    verifyUi::VerificationTarget whole = {};
    check(verifyUi::build_entire_disk_target(true, true, true, target,
              capabilities, whole) == verifyUi::ADMISSION_READY &&
          whole.scope == verifyUi::VERIFY_ENTIRE_DISK &&
          whole.request.startLba == 0 &&
          whole.request.sectorCount == capabilities.totalLogicalSectors &&
          whole.request.sectorCount == disk.sectorCount,
          "Verify Entire Disk binds only LBA zero through captured capacity");
    verifyUi::VerificationTarget rejectedWhole = {};
    check(verifyUi::build_entire_disk_target(false, true, true, target,
              capabilities, rejectedWhole) ==
              verifyUi::ADMISSION_SELECTION_REQUIRED,
          "partition, unallocated, and absent selections cannot authorize whole-disk scope");
    check(verifyUi::build_entire_disk_target(true, false, true, target,
              capabilities, rejectedWhole) == verifyUi::ADMISSION_IDENTITY_INVALID,
          "stale parent registration disables whole-disk verification");
    storage::DeviceCapabilities badGeometry = capabilities;
    badGeometry.geometryValid = false;
    check(verifyUi::build_entire_disk_target(true, true, true, target,
              badGeometry, rejectedWhole) == verifyUi::ADMISSION_GEOMETRY_INVALID,
          "invalid device geometry disables whole-disk verification");
    badGeometry = capabilities;
    badGeometry.readable = false;
    check(verifyUi::build_entire_disk_target(true, true, true, target,
              badGeometry, rejectedWhole) == verifyUi::ADMISSION_READ_UNAVAILABLE,
          "unsupported read capability disables whole-disk verification");
    check(verifyUi::build_entire_disk_target(true, true, false, target,
              capabilities, rejectedWhole) == verifyUi::ADMISSION_OPERATION_BUSY,
          "an active shared storage operation blocks a new scan");

    const storage::PartitionEntry partition = table.partitions[0];
    verifyUi::VerificationTarget partitionTarget = {};
    check(verifyUi::build_partition_target(true, true, true, target,
              capabilities, table, partition, partitionTarget) ==
              verifyUi::ADMISSION_READY &&
          partitionTarget.scope == verifyUi::VERIFY_PARTITION &&
          partitionTarget.request.startLba == partition.startLba &&
          partitionTarget.request.sectorCount == partition.sectorCount &&
          partitionTarget.request.startLba != 0 &&
          partitionTarget.request.startLba +
              partitionTarget.request.sectorCount <= disk.sectorCount &&
          partitionTarget.partitionTableCaptured,
          "Verify Partition binds the exact validated table entry extent");
    check(whole.scope != partitionTarget.scope &&
          whole.request.startLba != partitionTarget.request.startLba,
          "disk and partition actions have distinct scopes and requests");
    verifyUi::VerificationTarget rejectedPartition = {};
    check(verifyUi::build_partition_target(false, true, true, target,
              capabilities, table, partition, rejectedPartition) ==
              verifyUi::ADMISSION_SELECTION_REQUIRED,
          "disk and unallocated rows cannot authorize Verify Partition");
    storage::PartitionEntry changedPartition = partition;
    ++changedPartition.startLba;
    check(verifyUi::build_partition_target(true, true, true, target,
              capabilities, table, changedPartition, rejectedPartition) ==
              verifyUi::ADMISSION_PARTITION_INVALID,
          "changed selected partition identity is rejected before Start");
    storage::PartitionTableModel changedTable = table;
    ++changedTable.mbrDiskSignature;
    check(!verifyUi::partition_tables_equal(table, changedTable),
          "a changed partition-table identity invalidates the captured map");
    changedTable = table;
    changedTable.partitions[0].endLba += 1;
    check(!verifyUi::partition_tables_equal(table, changedTable),
          "a changed entry extent invalidates the captured partition target");
    storage::PartitionTableModel invalidTable = table;
    invalidTable.state = storage::DISK_STATE_INVALID_PARTITION_TABLE;
    check(verifyUi::build_partition_target(true, true, true, target,
              capabilities, invalidTable, partition, rejectedPartition) ==
              verifyUi::ADMISSION_PARTITION_TABLE_INVALID,
          "invalid partition maps do not expose a scan target");
    check(verifyUi::build_partition_target(true, false, true, target,
              capabilities, table, partition, rejectedPartition) ==
              verifyUi::ADMISSION_IDENTITY_INVALID &&
          verifyUi::build_partition_target(true, true, false, target,
              capabilities, table, partition, rejectedPartition) ==
              verifyUi::ADMISSION_OPERATION_BUSY,
          "stale registrations and duplicate or conflicting operations block partition scans");

    check(verifyUi::target_binding_matches_selection(whole, true, false,
              target, nullptr) &&
          !verifyUi::target_binding_matches_selection(whole, false, true,
              target, &partition) &&
          verifyUi::target_binding_matches_selection(partitionTarget, false,
              true, target, &partition) &&
          !verifyUi::target_binding_matches_selection(partitionTarget, false,
              true, target, &changedPartition),
          "captured target cannot follow later selection or partition changes");

    // Building/displaying a target is passive. Only the final normal widget
    // activation dispatch starts a job; repeat delivery is ignored.
    app::KernelWindow window;
    window.widgetCount = 2;
    window.widgets[0].id = 11;
    window.widgets[0].type = app::WidgetType::Button;
    window.widgets[0].visible = true;
    window.widgets[0].enabled = true;
    window.widgets[1].id = verifyUi::STOP_SCAN_WIDGET_ID;
    window.widgets[1].type = app::WidgetType::Button;
    window.widgets[1].visible = true;
    window.widgets[1].enabled = true;
    int starts = 0;
    const auto startClick = [&window, &starts](int id) {
        if (id != 11) return;
        ++starts;
        window.widgets[0].enabled = false;
    };
    check(starts == 0 && verifyUi::STOP_SCAN_WIDGET_ID == 12,
          "selection and target display alone do not start; Stop Scan uses widget ID 12");
    const int startFocusedId = app::focused_button_widget_id_for_index(3, 3, 11);
    check(app::dispatch_focused_button_activation(&window, 11,
              startFocusedId, '\n', startClick) && starts == 1 &&
          !app::dispatch_focused_button_activation(&window, 11,
              startFocusedId, '\n', startClick) && starts == 1,
          "normal final Enter Start activation begins one job and blocks duplicates");
    window.widgets[0].enabled = true;
    check(app::dispatch_focused_button_activation(&window, 11,
              startFocusedId, 32, startClick) && starts == 2,
          "Space starts verification through the normal widget dispatcher");
    window.widgets[0].enabled = true;
    check(app::dispatch_widget_activation(&window, 11, startClick) &&
          starts == 3,
          "pointer Start activation uses the same production widget dispatcher");

    const bool tabReachesStop =
        verifyUi::running_tab_navigation_enabled(false, false, true) &&
        verifyUi::running_tab_focuses_stop_button(false, false, false, true);
    const int stopFocus = tabReachesStop ? 2 : 0;
    int stops = 0;
    const auto stopClick = [&stops](int id) {
        if (id == verifyUi::STOP_SCAN_WIDGET_ID) ++stops;
    };
    check(tabReachesStop && stopFocus == 2 &&
          verifyUi::stop_button_background(true) !=
              verifyUi::stop_button_background(false) &&
          app::dispatch_focused_button_activation(&window,
              verifyUi::STOP_SCAN_WIDGET_ID,
              app::focused_button_widget_id_for_index(stopFocus, 2,
                  verifyUi::STOP_SCAN_WIDGET_ID), '\r', stopClick) &&
          stops == 1,
          "running verification Tab visibly focuses Stop Scan and Enter dispatches ID 12");
    check(app::dispatch_focused_button_activation(&window,
              verifyUi::STOP_SCAN_WIDGET_ID,
              app::focused_button_widget_id_for_index(stopFocus, 2,
                  verifyUi::STOP_SCAN_WIDGET_ID), 32, stopClick) &&
          stops == 2 && app::dispatch_widget_activation(&window,
              verifyUi::STOP_SCAN_WIDGET_ID, stopClick) && stops == 3,
          "Space and pointer Stop Scan use normal widget dispatch");
    window.widgets[1].enabled = false;
    check(!app::dispatch_focused_button_activation(&window,
              verifyUi::STOP_SCAN_WIDGET_ID,
              app::focused_button_widget_id_for_index(stopFocus, 2,
                  verifyUi::STOP_SCAN_WIDGET_ID), '\n', stopClick) &&
          !app::dispatch_widget_activation(&window,
              verifyUi::STOP_SCAN_WIDGET_ID, stopClick) && stops == 3,
          "disabled terminal Stop Scan cannot be activated by stale keyboard or pointer input");

    const int candidateIds[] = {18, 19, 20};
    window.widgetCount = 3;
    window.widgets[0] = {};
    window.widgets[0].id = 18;
    window.widgets[0].type = app::WidgetType::Button;
    window.widgets[0].visible = true;
    window.widgets[0].enabled = false;
    window.widgets[1] = {};
    window.widgets[1].id = 19;
    window.widgets[1].type = app::WidgetType::Button;
    window.widgets[1].visible = false;
    window.widgets[1].enabled = true;
    window.widgets[2] = {};
    window.widgets[2].id = 20;
    window.widgets[2].type = app::WidgetType::Button;
    window.widgets[2].visible = true;
    window.widgets[2].enabled = true;
    check(verifyUi::active_action_count(&window, candidateIds, 3) == 1 &&
          verifyUi::active_action_widget_id(&window, candidateIds, 3, 0) == 20 &&
          verifyUi::active_action_widget_id(&window, candidateIds, 3, 1) == -1,
          "keyboard action focus excludes disabled, hidden, and stale widget IDs");

    storage::SurfaceVerificationResult progress = {};
    progress.state = storage::SURFACE_VERIFICATION_RUNNING;
    progress.totalSectors = 100;
    progress.readableSectors = 99;
    progress.progressPercent = 99;
    check(verifyUi::progress_value(progress) == 99,
          "progress percentage reflects successfully examined sectors");
    progress.progressPercent = 100;
    check(verifyUi::progress_value(progress) == 99,
          "running or failed results cannot present successful 100 percent");
    progress.state = storage::SURFACE_VERIFICATION_COMPLETED;
    progress.allSelectedSectorsReadable = true;
    check(verifyUi::progress_value(progress) == 100 &&
          std::strstr(verifyUi::terminal_message(progress),
              "All selected sectors were readable during this scan") != nullptr,
          "100 percent and success wording require successful terminal completion");
    progress.state = storage::SURFACE_VERIFICATION_STOPPED;
    progress.unverifiedSectors = 1;
    check(std::strstr(verifyUi::terminal_message(progress),
              "remaining sectors were not checked") != nullptr,
          "Stop result says remaining sectors were not checked");
    progress.state = storage::SURFACE_VERIFICATION_FAILED;
    progress.reason = storage::SURFACE_VERIFICATION_REASON_READ_FAILURE;
    progress.failureRangeValid = true;
    progress.failedLba = 50;
    progress.failedSectorCount = 4;
    progress.blockStatusValid = true;
    progress.blockStatus = block::BLOCK_ERR_TIMEOUT;
    check(std::strstr(verifyUi::terminal_message(progress),
              "encountered a read error") != nullptr &&
          progress.failedLba == 50 && progress.failedSectorCount == 4 &&
          progress.blockStatus == block::BLOCK_ERR_TIMEOUT,
          "read failure retains the actual requested range and transport status");
    progress.reason = storage::SURFACE_VERIFICATION_REASON_DEVICE_REMOVED;
    check(std::strstr(verifyUi::terminal_message(progress),
              "device is no longer available") != nullptr,
          "device removal has a distinct terminal message");
    progress.reason = storage::SURFACE_VERIFICATION_REASON_REGISTRATION_INVALIDATED;
    check(std::strstr(verifyUi::terminal_message(progress),
              "original device identity changed") != nullptr,
          "replacement or generation change has a distinct terminal message");

    storage::SurfaceVerificationJob closeJob = {};
    const size_t closeReadsBefore = disk.readLog.size();
    const auto closeAdmitted = storage::begin_surface_verification_job(
        closeJob, whole.request);
    check(!verifyUi::request_stop_before_close(closeJob) &&
          closeJob.result.stopRequested &&
          closeAdmitted == storage::SURFACE_VERIFICATION_RUNNING &&
          verifyUi::verification_job_running(closeJob),
          "active application Close requests Stop and retains the admitted job");
    const auto closeSettled =
        storage::step_surface_verification_job(closeJob);
    check(closeSettled == storage::SURFACE_VERIFICATION_STOPPED &&
          closeJob.result.ownershipReleased &&
          !storage::storage_operation_active() &&
          disk.readLog.size() == closeReadsBefore &&
          verifyUi::request_stop_before_close(closeJob),
          "Close waits for safe terminal settlement, releases ownership, and then permits destruction");

    check(disk.bytes == pristine && disk.writeAttempts == 0 &&
          disk.writes == 0 && disk.flushes == 0,
          "GUI target admission and dispatch introduce no media writes or Flush");
    unregister_fake(index, disk);
    std::printf("DM35 Disk Manager surface-verification GUI: %d checks, %d failures\n",
        g_checks - checksBefore, g_failures - failuresBefore);
}

void run_fat32_integrity_tests()
{
    const int checksBefore = g_checks;
    const int failuresBefore = g_failures;
    vfs::test_clear_mounts();

    auto prepareFormattedFixture = [](FakeDisk& disk, uint32_t startLba,
                                      uint32_t partitionSectors,
                                      uint8_t& index,
                                      storage::PartitionEntry& partition,
                                      storage::Fat32IntegrityRequest& request) {
        index = 0xFF;
        std::memset(sector(disk, 0) + 446, 0, 64);
        write_u32(sector(disk, 0) + 440, 0xD36FA732u);
        set_mbr_partition(disk, 0, 0, 0x0C, startLba,
                          partitionSectors);
        set_mbr_signature(disk);
        index = register_fake(disk, true, true, true, false, 0,
            128u * 1024u, block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT,
            block::BDEV_AHCI);
        if (index == 0xFF) return false;
        storage::PartitionTableModel table = {};
        if (!parse_first_partition(index, table, partition)) return false;
        storage::Fat32FormatRequest formatRequest = make_format_request(
            index, partition, "DM36", 0x36A03211u);
        storage::Fat32FormatResult formatResult = {};
        if (storage::format_fat32_partition(formatRequest, formatResult) !=
                storage::FAT32_FORMAT_SUCCESS ||
            !storage::parse_partition_table(index, table) ||
            !parse_first_partition(index, table, partition)) return false;
        storage::TargetIdentity target = {};
        return storage::capture_target_identity(index, target) &&
            storage::capture_fat32_integrity_request(target, table,
                partition, request);
    };

    auto runAndCheckReadOnly = [](FakeDisk& disk,
                                  const storage::Fat32IntegrityRequest& request,
                                  storage::Fat32IntegrityJob& job) {
        const std::vector<uint8_t> mbrBefore = disk.sparseMbr;
        const auto sectorsBefore = disk.sparseSectors;
        const uint32_t writeAttemptsBefore = disk.writeAttempts;
        const uint32_t writesBefore = disk.writes;
        const uint32_t flushesBefore = disk.flushes;
        disk.readLog.clear();
        storage::Fat32IntegrityState state =
            storage::begin_fat32_integrity_job(job, request);
        uint32_t steps = 0;
        bool boundedSteps = true;
        while (state == storage::FAT32_INTEGRITY_RUNNING && steps++ < 20000) {
            const size_t readsBeforeStep = disk.readLog.size();
            state = storage::step_fat32_integrity_job(job);
            if (disk.readLog.size() - readsBeforeStep > 1)
                boundedSteps = false;
        }
        bool rangesBounded = true;
        for (const FakeWriteRecord& read : disk.readLog) {
            const uint64_t bytes = static_cast<uint64_t>(read.count) *
                disk.sectorSize;
            rangesBounded = rangesBounded &&
                read.lba >= request.partitionSnapshot.startLba &&
                read.lba <= request.partitionSnapshot.endLba &&
                read.count <= request.partitionSnapshot.endLba - read.lba + 1 &&
                bytes <= storage::FAT32_INTEGRITY_COMPARE_BUFFER_BYTES;
        }
        check(state != storage::FAT32_INTEGRITY_RUNNING && steps < 20000,
              "metadata checker reaches a terminal result through bounded cooperative steps");
        check(boundedSteps && rangesBounded,
              "each update issues at most one bounded read wholly inside the captured partition");
        check(disk.sparseMbr == mbrBefore && disk.sparseSectors == sectorsBefore &&
              disk.writeAttempts == writeAttemptsBefore &&
              disk.writes == writesBefore && disk.flushes == flushesBefore,
              "metadata verification does not change fixture contents or issue writes/Flushes");
        return state;
    };

    FakeDisk disk512(512, 90000, false);
    uint8_t index512 = 0xFF;
    storage::PartitionEntry partition512 = {};
    storage::Fat32IntegrityRequest request512 = {};
    const bool formatted512 = prepareFormattedFixture(disk512, 2048, 80000,
        index512, partition512, request512);
    check(formatted512,
          "512-byte FAT32 checker fixture is created by the production formatter and bound to a valid MBR table");
    if (!formatted512) {
        if (index512 != 0xFF) (void)unregister_fake(index512, disk512);
        std::printf("DM36 FAT32 integrity metadata: %d checks, %d failures\n",
            g_checks - checksBefore, g_failures - failuresBefore);
        return;
    }

    storage::Fat32IntegrityJob clean512 = {};
    const auto clean512State = runAndCheckReadOnly(disk512, request512,
                                                    clean512);
    check(clean512State == storage::FAT32_INTEGRITY_PASSED &&
          clean512.result.findingCount == 0 &&
          clean512.result.geometry.bytesPerSector == 512 &&
          clean512.result.fatBytesCompared ==
              clean512.result.geometry.fatBytes &&
          clean512.result.ownershipReleased &&
          !storage::storage_operation_active(),
          "formatted 512-byte FAT32 primary/backup BPB, FSInfo, reserved FAT entries, and mirrored FAT compare pass");
    uint64_t mappedRoot = 0;
    check(storage::fat32_integrity_cluster_sector(clean512.result.geometry,
              clean512.result.geometry.rootCluster, mappedRoot) &&
          mappedRoot == clean512.result.geometry.rootDirectorySector &&
          !storage::fat32_integrity_cluster_sector(clean512.result.geometry,
              clean512.result.geometry.clusterCount + 2u, mappedRoot),
          "checked cluster-to-sector mapping accepts root and rejects the first out-of-range cluster");
    check(storage::step_fat32_integrity_job(clean512) == clean512State &&
          clean512.result.ownershipReleased,
          "terminal re-entry cannot repeat ownership release or issue another read");

    (void)unregister_fake(index512, disk512);

    FakeDisk disk4Kn(4096, 67000, false);
    uint8_t index4Kn = 0xFF;
    storage::PartitionEntry partition4Kn = {};
    storage::Fat32IntegrityRequest request4Kn = {};
    const bool formatted4Kn = prepareFormattedFixture(disk4Kn, 8, 66000,
        index4Kn, partition4Kn, request4Kn);
    check(formatted4Kn,
          "4Kn FAT32 checker fixture is created by the production formatter");
    if (formatted4Kn) {
        storage::Fat32IntegrityJob clean4Kn = {};
        const auto clean4KnState = runAndCheckReadOnly(disk4Kn, request4Kn,
                                                        clean4Kn);
        check(clean4KnState == storage::FAT32_INTEGRITY_PASSED &&
              clean4Kn.result.geometry.bytesPerSector == 4096 &&
              clean4Kn.result.findingCount == 0 &&
              clean4Kn.result.fatBytesCompared ==
                  clean4Kn.result.geometry.fatBytes &&
              clean4Kn.result.ownershipReleased,
              "4Kn BPB, FSInfo signatures, FAT offsets, and bounded mirror comparison pass");
        const storage::Fat32IntegrityGeometry g =
            clean4Kn.result.geometry;
        static const uint8_t fourKnName[11] = {
            'F','O','U','R','K','N',' ',' ','B','I','N'
        };
        const uint64_t rootLba = partition4Kn.startLba +
            g.rootDirectorySector;
        uint8_t* entry = sector(disk4Kn, rootLba) + 32u;
        std::memset(entry, 0, 32);
        std::memcpy(entry, fourKnName, 11);
        entry[11] = 0x20;
        write_u16(entry + 26, 3);
        write_u32(entry + 28, 17);
        for (uint32_t fat = 0; fat < g.fatCount; ++fat) {
            const uint64_t fatEntryLba = partition4Kn.startLba +
                g.firstFatSector +
                static_cast<uint64_t>(fat) * g.fatSizeSectors;
            write_u32(sector(disk4Kn, fatEntryLba) + 12u,
                      0x0FFFFFFFu);
        }
        storage::Fat32IntegrityJob fourKnFile = {};
        const auto fourKnFileState = runAndCheckReadOnly(
            disk4Kn, request4Kn, fourKnFile);
        check(fourKnFileState == storage::FAT32_INTEGRITY_PASSED &&
              fourKnFile.result.structuralAnalysisComplete &&
              fourKnFile.result.chainClustersVisited == 2 &&
              fourKnFile.result.orphanClusters == 0,
              "4Kn directory parsing and a single-cluster file allocation pass");
        (void)unregister_fake(index4Kn, disk4Kn);
    } else if (index4Kn != 0xFF) {
        (void)unregister_fake(index4Kn, disk4Kn);
    }

    // Re-register the completed 512-byte formatter image read-only. The
    // integrity engine must not require writable or Flush capability.
    index512 = register_fake(disk512, false, false, false, false, 0,
        128u * 1024u, block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT,
        block::BDEV_AHCI);
    storage::PartitionTableModel table512 = {};
    storage::TargetIdentity target512 = {};
    const bool readonlyBound = index512 != 0xFF &&
        parse_first_partition(index512, table512, partition512) &&
        storage::capture_target_identity(index512, target512) &&
        storage::capture_fat32_integrity_request(target512, table512,
            partition512, request512);
    check(readonlyBound,
          "read-only registration retains a fresh target, partition, and table identity");
    if (!readonlyBound) {
        if (index512 != 0xFF) (void)unregister_fake(index512, disk512);
        std::printf("DM36 FAT32 integrity metadata: %d checks, %d failures\n",
            g_checks - checksBefore, g_failures - failuresBefore);
        return;
    }

    const std::vector<uint8_t> pristineMbr = disk512.sparseMbr;
    const auto pristineSectors = disk512.sparseSectors;
    const uint32_t readonlyBaselineWriteAttempts = disk512.writeAttempts;
    const uint32_t readonlyBaselineWrites = disk512.writes;
    const uint32_t readonlyBaselineFlushes = disk512.flushes;
    const uint64_t bootLba = partition512.startLba;
    uint8_t* boot = sector(disk512, bootLba);
    const uint32_t reserved = read_u16(boot + 14);
    const uint32_t fatSize = read_u32(boot + 36);
    const uint64_t fsInfoLba = bootLba + read_u16(boot + 48);
    const uint64_t backupBootLba = bootLba + read_u16(boot + 50);

    // Stop before the first filesystem metadata read.
    {
        storage::Fat32IntegrityJob stopped = {};
        disk512.readLog.clear();
        const auto admitted = storage::begin_fat32_integrity_job(stopped,
            request512);
        const bool stopAccepted =
            storage::request_fat32_integrity_stop(stopped);
        const auto stoppedState =
            storage::step_fat32_integrity_job(stopped);
        check(admitted == storage::FAT32_INTEGRITY_RUNNING && stopAccepted &&
              stoppedState == storage::FAT32_INTEGRITY_STOPPED &&
              disk512.readLog.empty() && stopped.result.ownershipReleased &&
              stopped.result.metadataReadRequests == 0,
              "Stop before the first metadata read settles and releases ownership without I/O");
    }

    // A completed operation lease blocks admission without touching media.
    {
        storage::StorageOperationLease conflict = {};
        const auto lock = storage::try_acquire_storage_operation(conflict);
        storage::Fat32IntegrityJob busy = {};
        disk512.readLog.clear();
        const auto state = storage::begin_fat32_integrity_job(busy, request512);
        const bool released = storage::release_storage_operation(conflict);
        check(lock == storage::STORAGE_OPERATION_LOCK_ACQUIRED &&
              state == storage::FAT32_INTEGRITY_NOT_ADMITTED &&
              busy.result.reason ==
                  storage::FAT32_INTEGRITY_REASON_OPERATION_BUSY &&
              disk512.readLog.empty() && released,
              "conflicting storage operation prevents checker admission before a read");
    }

    // The target device must have no active VFS mount while checks run.
    {
        vfs::test_set_mount(0, true, index512, "/dm36-mounted");
        disk512.readLog.clear();
        storage::Fat32IntegrityJob mounted = {};
        const auto state = storage::begin_fat32_integrity_job(mounted,
            request512);
        vfs::test_clear_mounts();
        check(state == storage::FAT32_INTEGRITY_NOT_ADMITTED &&
              mounted.result.reason ==
                  storage::FAT32_INTEGRITY_REASON_MOUNTED_TARGET &&
              mounted.result.ownershipReleased && disk512.readLog.empty(),
              "mounted parent device is rejected to avoid diagnosing concurrent filesystem changes");
    }

    // Caller selection changes after admission cannot retarget the copied job.
    {
        storage::Fat32IntegrityRequest laterSelection = request512;
        storage::Fat32IntegrityJob bound = {};
        const auto admitted = storage::begin_fat32_integrity_job(bound,
            request512);
        laterSelection.partitionSnapshot.startLba += 1;
        const auto completed = runAndCheckReadOnly(disk512, bound.request,
                                                    bound);
        check(admitted == storage::FAT32_INTEGRITY_RUNNING &&
              completed == storage::FAT32_INTEGRITY_PASSED &&
              bound.result.partitionStartLba == partition512.startLba &&
              laterSelection.partitionSnapshot.startLba !=
                  bound.result.partitionStartLba,
              "captured immutable target is independent of later selection changes");
    }

    // Short stop after primary/backup/FSInfo work has made progress.
    {
        storage::Fat32IntegrityJob partial = {};
        disk512.readLog.clear();
        const auto admitted = storage::begin_fat32_integrity_job(partial,
            request512);
        (void)storage::step_fat32_integrity_job(partial); // validate capture
        (void)storage::step_fat32_integrity_job(partial); // primary boot
        (void)storage::step_fat32_integrity_job(partial); // backup boot
        (void)storage::step_fat32_integrity_job(partial); // FSInfo
        const size_t readsAtStop = disk512.readLog.size();
        const bool stopAccepted =
            storage::request_fat32_integrity_stop(partial);
        const auto stopped = storage::step_fat32_integrity_job(partial);
        check(admitted == storage::FAT32_INTEGRITY_RUNNING &&
              readsAtStop == 3 && stopAccepted &&
              stopped == storage::FAT32_INTEGRITY_STOPPED &&
              disk512.readLog.size() == readsAtStop &&
              partial.result.findingCount == 0 &&
              partial.result.ownershipReleased,
              "Stop after partial metadata progress prevents later reads and releases once");
    }

    auto runMutation = [&](uint64_t lba, uint32_t offset, uint8_t value,
                           storage::Fat32IntegrityState expectedState,
                           storage::Fat32IntegrityFindingCategory category,
                           const char* label) {
        uint8_t* changed = sector(disk512, lba);
        const uint8_t original = changed[offset];
        changed[offset] = value;
        storage::Fat32IntegrityJob job = {};
        const auto state = runAndCheckReadOnly(disk512, request512, job);
        bool found = false;
        for (uint8_t i = 0; i < job.result.findingCount; ++i)
            if (job.result.findings[i].category == category) found = true;
        check(state == expectedState && found, label);
        changed = sector(disk512, lba);
        changed[offset] = original;
    };

    runMutation(bootLba, 510, 0x00,
        storage::FAT32_INTEGRITY_INCONSISTENCY,
        storage::FAT32_INTEGRITY_FINDING_BOOT_SIGNATURE,
        "bad primary boot signature is reported as a structural finding");

    runMutation(bootLba, 13, 0,
        storage::FAT32_INTEGRITY_INVALID_GEOMETRY,
        storage::FAT32_INTEGRITY_FINDING_MALFORMED_BPB,
        "zero sectors-per-cluster is rejected as malformed BPB geometry");

    runMutation(bootLba, 39, 0xFF,
        storage::FAT32_INTEGRITY_INVALID_GEOMETRY,
        storage::FAT32_INTEGRITY_FINDING_MALFORMED_BPB,
        "FAT size extending beyond the volume is rejected before FAT reads");

    runMutation(bootLba, 44, 1,
        storage::FAT32_INTEGRITY_INVALID_GEOMETRY,
        storage::FAT32_INTEGRITY_FINDING_MALFORMED_BPB,
        "invalid root cluster is rejected by the checked data-region bounds");

    runMutation(bootLba, 32,
        static_cast<uint8_t>((partition512.sectorCount + 1u) & 0xFFu),
        storage::FAT32_INTEGRITY_INVALID_GEOMETRY,
        storage::FAT32_INTEGRITY_FINDING_MALFORMED_BPB,
        "truncated partition cannot contain the BPB-advertised volume size");

    runMutation(backupBootLba, 44,
        static_cast<uint8_t>(read_u32(sector(disk512, backupBootLba) + 44) ^ 1u),
        storage::FAT32_INTEGRITY_INCONSISTENCY,
        storage::FAT32_INTEGRITY_FINDING_BACKUP_BOOT_MISMATCH,
        "primary/backup boot-sector BPB mismatch is reported without repair");

    runMutation(fsInfoLba, 0, 0,
        storage::FAT32_INTEGRITY_INCONSISTENCY,
        storage::FAT32_INTEGRITY_FINDING_FSINFO_SIGNATURE,
        "invalid FSInfo signatures are reported as structural findings");

    runMutation(bootLba + reserved, 0,
        static_cast<uint8_t>(sector(disk512, bootLba + reserved)[0] ^ 1u),
        storage::FAT32_INTEGRITY_INCONSISTENCY,
        storage::FAT32_INTEGRITY_FINDING_FAT_RESERVED_ENTRY,
        "implausible FAT32 reserved entry is reported");

    // A stale FSInfo hint is advisory: it must not become proof of damage.
    {
        uint8_t* fsinfo = sector(disk512, fsInfoLba);
        const uint32_t oldFree = read_u32(fsinfo + 488);
        const uint32_t oldNext = read_u32(fsinfo + 492);
        write_u32(fsinfo + 488, clean512.result.geometry.clusterCount + 3u);
        write_u32(fsinfo + 492, 1u);
        storage::Fat32IntegrityJob stale = {};
        const auto state = runAndCheckReadOnly(disk512, request512, stale);
        bool advisoryOnly = stale.result.findingCount == 2;
        for (uint8_t i = 0; i < stale.result.findingCount; ++i)
            advisoryOnly = advisoryOnly && stale.result.findings[i].severity ==
                storage::FAT32_INTEGRITY_ADVISORY;
        check(state == storage::FAT32_INTEGRITY_PASSED && advisoryOnly &&
              !stale.result.structuralInconsistencyFound,
              "stale/out-of-range FSInfo hints are reported conservatively as advisory findings");
        write_u32(fsinfo + 488, oldFree);
        write_u32(fsinfo + 492, oldNext);
    }

    // Unknown hints are explicitly accepted without a corruption finding.
    {
        uint8_t* fsinfo = sector(disk512, fsInfoLba);
        const uint32_t oldFree = read_u32(fsinfo + 488);
        const uint32_t oldNext = read_u32(fsinfo + 492);
        write_u32(fsinfo + 488, UINT32_MAX);
        write_u32(fsinfo + 492, UINT32_MAX);
        storage::Fat32IntegrityJob unknown = {};
        const auto state = runAndCheckReadOnly(disk512, request512, unknown);
        check(state == storage::FAT32_INTEGRITY_PASSED &&
              unknown.result.findingCount == 0,
              "unknown FSInfo free-count and next-free hints remain non-errors");
        write_u32(fsinfo + 488, oldFree);
        write_u32(fsinfo + 492, oldNext);
    }

    const uint64_t fat2Lba = bootLba + reserved + fatSize;
    runMutation(fat2Lba, 100,
        static_cast<uint8_t>(sector(disk512, fat2Lba)[100] ^ 1u),
        storage::FAT32_INTEGRITY_INCONSISTENCY,
        storage::FAT32_INTEGRITY_FINDING_FAT_COPY_MISMATCH,
        "mirrored FAT copy mismatch is reported and neither copy is repaired");

    // When BPB_ExtFlags disables mirroring, the active FAT is defined by the
    // BPB and other copies may be stale. Compare them, but report differences
    // as advisory instead of claiming filesystem corruption.
    {
        uint8_t* primary = sector(disk512, bootLba);
        uint8_t* backup = sector(disk512, backupBootLba);
        const uint16_t primaryFlags = read_u16(primary + 40);
        const uint16_t backupFlags = read_u16(backup + 40);
        uint8_t* staleFatByte = sector(disk512, fat2Lba) + 100;
        const uint8_t originalFatByte = *staleFatByte;
        write_u16(primary + 40, 0x0080u);
        write_u16(backup + 40, 0x0080u);
        *staleFatByte ^= 1u;
        storage::Fat32IntegrityJob disabledMirroring = {};
        const auto state = runAndCheckReadOnly(disk512, request512,
                                               disabledMirroring);
        bool advisoryMismatch = false;
        for (uint8_t i = 0;
             i < disabledMirroring.result.findingCount; ++i) {
            const storage::Fat32IntegrityFinding& finding =
                disabledMirroring.result.findings[i];
            if (finding.category ==
                    storage::FAT32_INTEGRITY_FINDING_FAT_COPY_MISMATCH &&
                finding.severity == storage::FAT32_INTEGRITY_ADVISORY)
                advisoryMismatch = true;
        }
        check(state == storage::FAT32_INTEGRITY_PASSED &&
              advisoryMismatch &&
              !disabledMirroring.result.structuralInconsistencyFound,
              "disabled FAT mirroring still compares copies but reports divergence conservatively as advisory");
        write_u16(primary + 40, primaryFlags);
        write_u16(backup + 40, backupFlags);
        *staleFatByte = originalFatByte;
    }

    // Overflow/escape geometry is denied before admission; no media is read.
    {
        storage::Fat32IntegrityRequest overflow = request512;
        overflow.partitionSnapshot.startLba = UINT64_MAX - 7u;
        overflow.partitionSnapshot.endLba = UINT64_MAX;
        overflow.partitionSnapshot.sectorCount = 16;
        storage::Fat32IntegrityJob rejected = {};
        disk512.readLog.clear();
        const auto state = storage::begin_fat32_integrity_job(rejected,
            overflow);
        check(state == storage::FAT32_INTEGRITY_NOT_ADMITTED &&
              rejected.result.reason ==
                  storage::FAT32_INTEGRITY_REASON_INVALID_REQUEST &&
              disk512.readLog.empty(),
              "overflowing partition extent is rejected without a metadata read");
    }

    // Fail the first metadata read and preserve the exact failed request.
    {
        disk512.failLba = bootLba;
        disk512.failReadStatus = block::BLOCK_ERR_IO;
        storage::Fat32IntegrityJob failed = {};
        const auto state = runAndCheckReadOnly(disk512, request512, failed);
        check(state == storage::FAT32_INTEGRITY_READ_ERROR &&
              failed.result.reason ==
                  storage::FAT32_INTEGRITY_REASON_READ_FAILURE &&
              failed.result.blockStatusValid &&
              failed.result.blockStatus == block::BLOCK_ERR_IO &&
              failed.result.failedLba == bootLba &&
              failed.result.failedSectorCount == 1 &&
              failed.result.ownershipReleased,
              "read failure retains its actual LBA/status and releases ownership");
        disk512.failLba = UINT64_MAX;
    }

    // The operation copies the exact selected request; caller memory may be
    // reused for a later selection without changing this job.
    // Exercise a real media removal and same-capacity replacement last,
    // since registry-generation invalidation is terminal for this request.
    {
        FakeDisk replacement(512, disk512.sectorCount, false);
        disk512.removeOnReadAtCall = disk512.reads + 1u;
        disk512.replacementOnRemoval = &replacement;
        storage::Fat32IntegrityJob removed = {};
        disk512.readLog.clear();
        const auto admitted = storage::begin_fat32_integrity_job(removed,
            request512);
        (void)storage::step_fat32_integrity_job(removed); // capture check
        const auto state = storage::step_fat32_integrity_job(removed);
        check(admitted == storage::FAT32_INTEGRITY_RUNNING &&
              state == storage::FAT32_INTEGRITY_TARGET_INVALIDATED &&
              removed.result.reason ==
                  storage::FAT32_INTEGRITY_REASON_DEVICE_REMOVED &&
              removed.result.ownershipReleased &&
              disk512.replacementRegisteredDuringRemoval &&
              replacement.readLog.empty() && disk512.readLog.size() == 1,
              "device removal settles the old job without redirecting its read to same-capacity replacement media");
        if (replacement.registryIndex != 0xFF)
            (void)unregister_fake(replacement.registryIndex, replacement);
        g_fakeDisks[disk512.driverId] = nullptr;
        disk512.removeOnReadAtCall = 0;
        disk512.replacementOnRemoval = nullptr;
    }

    // A synthetic sparse FAT32 fixture makes the mirror larger than the
    // finding cap. The checking engine remains the production checker; only
    // this test-only media image is populated directly.
    {
        FakeDisk large(512, 303000, false);
        const uint32_t partitionStart = 2048;
        const uint32_t partitionSectors = 300000;
        const uint32_t volumeSectors = 135000;
        std::memset(sector(large, 0) + 446, 0, 64);
        write_u32(sector(large, 0) + 440, 0xD36B0A1Du);
        set_mbr_partition(large, 0, 0, 0x0C, partitionStart,
                          partitionSectors);
        set_mbr_signature(large);
        const uint32_t fatSectors = 2340;
        auto writeBoot = [&](uint64_t lba) {
            uint8_t* b = sector(large, lba);
            std::memset(b, 0, large.sectorSize);
            b[0] = 0xEB; b[1] = 0x58; b[2] = 0x90;
            std::memcpy(b + 3, "DM36TEST", 8);
            write_u16(b + 11, 512);
            b[13] = 1;
            write_u16(b + 14, 32);
            b[16] = 2;
            write_u16(b + 17, 0);
            write_u16(b + 19, 0);
            b[21] = 0xF8;
            write_u16(b + 22, 0);
            write_u32(b + 28, partitionStart);
            write_u32(b + 32, volumeSectors);
            write_u32(b + 36, fatSectors);
            write_u16(b + 40, 0);
            write_u16(b + 42, 0);
            write_u32(b + 44, 2);
            write_u16(b + 48, 1);
            write_u16(b + 50, 6);
            b[66] = 0x29;
            write_u32(b + 67, 0xD36A1234u);
            std::memcpy(b + 71, "DM36VOL    ", 11);
            std::memcpy(b + 82, "FAT32   ", 8);
            b[510] = 0x55;
            b[511] = 0xAA;
        };
        writeBoot(partitionStart);
        writeBoot(partitionStart + 6);
        uint8_t* fsinfo = sector(large, partitionStart + 1);
        write_u32(fsinfo, 0x41615252u);
        write_u32(fsinfo + 484, 0x61417272u);
        const uint32_t clusterCount = volumeSectors - 32u -
            2u * fatSectors;
        write_u32(fsinfo + 488, clusterCount - 1u);
        write_u32(fsinfo + 492, 3u);
        write_u32(fsinfo + 508, 0xAA550000u);
        const uint64_t fat1Lba = partitionStart + 32u;
        const uint64_t fat2Lba = fat1Lba + fatSectors;
        for (uint64_t fatLba : {fat1Lba, fat2Lba}) {
            write_u32(sector(large, fatLba), 0x0FFFFFF8u);
            write_u32(sector(large, fatLba) + 4, 0x0FFFFFFFu);
            write_u32(sector(large, fatLba) + 8, 0x0FFFFFFFu);
        }
        const uint8_t largeIndex = register_fake(large, false, false, false,
            false, 0, 128u * 1024u,
            block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT,
            block::BDEV_AHCI);
        storage::PartitionTableModel largeTable = {};
        storage::PartitionEntry largePartition = {};
        storage::TargetIdentity largeTarget = {};
        storage::Fat32IntegrityRequest largeRequest = {};
        const bool largeBound = largeIndex != 0xFF &&
            parse_first_partition(largeIndex, largeTable, largePartition) &&
            storage::capture_target_identity(largeIndex, largeTarget) &&
            storage::capture_fat32_integrity_request(largeTarget, largeTable,
                largePartition, largeRequest);
        bool capVerified = false;
        if (largeBound) {
            const uint64_t totalFatBytes =
                static_cast<uint64_t>(fatSectors) * 512u;
            for (uint64_t byteOffset = 0;
                 byteOffset < totalFatBytes;
                 byteOffset += storage::FAT32_INTEGRITY_COMPARE_BUFFER_BYTES) {
                const uint64_t lba = fat2Lba + byteOffset / 512u;
                const uint32_t offset = static_cast<uint32_t>(byteOffset % 512u) + 100u;
                sector(large, lba)[offset] ^= 1u;
            }
            storage::Fat32IntegrityJob bounded = {};
            const auto state = runAndCheckReadOnly(large, largeRequest,
                                                    bounded);
            capVerified = state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                bounded.result.findingCount ==
                    storage::FAT32_INTEGRITY_MAX_FINDINGS &&
                bounded.result.additionalFindingsMayExist &&
                bounded.result.fatBytesCompared == totalFatBytes;
        }
        check(largeBound && capVerified,
              "finding storage stops at its fixed cap, reports possible additional findings, and finishes bounded FAT comparison");
        if (largeBound) {
            write_u32(sector(large, partitionStart) + 32, 200000u);
            write_u32(sector(large, partitionStart + 6) + 32, 200000u);
            storage::Fat32IntegrityJob unsupported = {};
            const auto unsupportedState = runAndCheckReadOnly(
                large, largeRequest, unsupported);
            check(unsupportedState == storage::FAT32_INTEGRITY_INCOMPLETE &&
                  unsupported.result.reason ==
                      storage::FAT32_INTEGRITY_REASON_UNSUPPORTED_SCALE &&
                  !unsupported.result.structuralAnalysisComplete &&
                  !unsupported.result.orphanAnalysisComplete,
                  "valid FAT32 geometry beyond the fixed owner map reports incomplete coverage instead of a clean result");
        }
        if (largeIndex != 0xFF) (void)unregister_fake(largeIndex, large);
    }

    // The prior lifecycle case intentionally invalidated the original
    // registration. Bind a fresh immutable target before structural fixtures.
    index512 = register_fake(disk512, false, false, false, false, 0,
        128u * 1024u, block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT,
        block::BDEV_AHCI);
    storage::PartitionTableModel structuralTable = {};
    storage::TargetIdentity structuralTarget = {};
    const bool structuralTargetCaptured = index512 != 0xFF &&
        parse_first_partition(index512, structuralTable, partition512) &&
        storage::capture_target_identity(index512, structuralTarget) &&
        storage::capture_fat32_integrity_request(structuralTarget,
            structuralTable, partition512, request512);
    check(structuralTargetCaptured,
          "structural tests bind a fresh registration after the removal fixture");

    const auto& integrityGeometry = clean512.result.geometry;
    const uint64_t rootDirectoryLba = bootLba +
        integrityGeometry.rootDirectorySector;
    const uint64_t clusterBytes =
        static_cast<uint64_t>(integrityGeometry.bytesPerSector) *
        integrityGeometry.sectorsPerCluster;
    auto resetStructuralFixture = [&]() {
        disk512.sparseMbr = pristineMbr;
        disk512.sparseSectors = pristineSectors;
        disk512.failLba = UINT64_MAX;
        disk512.failReadStatus = block::BLOCK_ERR_IO;
    };
    auto writeFatEntryBoth = [&](uint32_t cluster, uint32_t value) {
        const uint64_t byteOffset = static_cast<uint64_t>(cluster) * 4u;
        const uint32_t sectorOffset = static_cast<uint32_t>(
            byteOffset / integrityGeometry.bytesPerSector);
        const uint32_t byteInSector = static_cast<uint32_t>(
            byteOffset % integrityGeometry.bytesPerSector);
        for (uint32_t fat = 0; fat < integrityGeometry.fatCount; ++fat) {
            const uint64_t lba = bootLba +
                integrityGeometry.firstFatSector +
                static_cast<uint64_t>(fat) *
                    integrityGeometry.fatSizeSectors + sectorOffset;
            write_u32(sector(disk512, lba) + byteInSector, value);
        }
    };
    auto clusterDataLba = [&](uint32_t cluster) {
        return bootLba + integrityGeometry.firstDataSector +
            static_cast<uint64_t>(cluster - 2u) *
                integrityGeometry.sectorsPerCluster;
    };
    auto setDirectoryEntry = [&](uint64_t lba, uint32_t slot,
                                 const uint8_t name[11], uint8_t attr,
                                 uint32_t cluster, uint32_t size) {
        uint8_t* entry = sector(disk512, lba) + slot * 32u;
        std::memset(entry, 0, 32);
        std::memcpy(entry, name, 11);
        entry[11] = attr;
        write_u16(entry + 20,
            static_cast<uint16_t>((cluster >> 16) & 0xFFFFu));
        write_u16(entry + 26, static_cast<uint16_t>(cluster & 0xFFFFu));
        write_u32(entry + 28, size);
    };
    auto setRootEntry = [&](uint32_t slot, const uint8_t name[11],
                            uint8_t attr, uint32_t cluster,
                            uint32_t size) {
        setDirectoryEntry(rootDirectoryLba, slot, name, attr, cluster, size);
    };
    auto hasFinding = [](const storage::Fat32IntegrityJob& job,
                         storage::Fat32IntegrityFindingCategory category) {
        for (uint8_t i = 0; i < job.result.findingCount; ++i)
            if (job.result.findings[i].category == category) return true;
        return false;
    };
    auto runStructuralCase = [&](const char* label, auto setup,
                                 auto verify) {
        resetStructuralFixture();
        setup();
        storage::Fat32IntegrityJob job = {};
        const auto state = runAndCheckReadOnly(disk512, request512, job);
        verify(job, state, label);
        using namespace apps::disk_manager_fat32_integrity_ui;
        const char* resultText = terminal_message(job.result);
        const char* stageText = stage_name(job);
        check(resultText && resultText[0] && stageText && stageText[0],
              "production structural fixture reaches a presentable checker result and engine stage");
        for (uint8_t findingIndex = 0;
             findingIndex < job.result.findingCount; ++findingIndex) {
            const storage::Fat32IntegrityFinding& finding =
                job.result.findings[findingIndex];
            check(finding_category_name(finding.category)[0] &&
                  structure_name(finding.structure)[0] &&
                  severity_name(finding.severity)[0],
                  "production finding retains a displayable category, structure, and engine severity");
        }
        if (job.result.additionalFindingsMayExist)
            check(findings_overflow_message(true)[0],
                  "production finding overflow has visible truncation wording");
        resetStructuralFixture();
    };
    static const uint8_t fileA[11] = {
        'F','I','L','E','A',' ',' ',' ','T','X','T'
    };
    static const uint8_t fileB[11] = {
        'F','I','L','E','B',' ',' ',' ','T','X','T'
    };
    static const uint8_t subdirName[11] = {
        'S','U','B','D','I','R',' ',' ',' ',' ',' '
    };
    static const uint8_t loopName[11] = {
        'L','O','O','P',' ',' ',' ',' ',' ',' ',' '
    };
    static const uint8_t shortAlias[11] = {
        'F','I','L','E',' ',' ',' ',' ','T','X','T'
    };

    runStructuralCase(
        "valid single-cluster files and zero-byte files pass structural verification",
        [&]() {
            writeFatEntryBoth(3, 0x0FFFFFFFu);
            setRootEntry(1, fileA, 0x20, 3, 1);
            setRootEntry(2, fileB, 0x20, 0, 0);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_PASSED &&
                  job.result.findingCount == 0 &&
                  job.result.structuralAnalysisComplete &&
                  job.result.orphanAnalysisComplete, label);
        });

    runStructuralCase(
        "valid multi-cluster file chains match the declared size",
        [&]() {
            writeFatEntryBoth(3, 4);
            writeFatEntryBoth(4, 0x0FFFFFFFu);
            setRootEntry(1, fileA, 0x20, 3,
                static_cast<uint32_t>(clusterBytes + 1u));
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_PASSED &&
                  job.result.chainClustersVisited == 3 &&
                  job.result.orphanClusters == 0, label);
        });

    runStructuralCase(
        "nested directories and their ordinary dot references pass without cross-link findings",
        [&]() {
            writeFatEntryBoth(3, 0x0FFFFFFFu);
            setRootEntry(1, subdirName, 0x10, 3, 0);
            static const uint8_t dot[11] = {
                '.',' ',' ',' ',' ',' ',' ',' ',' ',' ',' '
            };
            static const uint8_t dotdot[11] = {
                '.','.',' ',' ',' ',' ',' ',' ',' ',' ',' '
            };
            setDirectoryEntry(clusterDataLba(3), 0, dot, 0x10, 3, 0);
            setDirectoryEntry(clusterDataLba(3), 1, dotdot, 0x10, 2, 0);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_PASSED &&
                  job.result.directoriesVisited == 2 &&
                  !hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_CROSS_LINKED_CLUSTER),
                  label);
        });
    runStructuralCase(
        "a child directory may encode its root parent as cluster zero",
        [&]() {
            writeFatEntryBoth(3, 0x0FFFFFFFu);
            setRootEntry(1, subdirName, 0x10, 3, 0);
            static const uint8_t dot[11] = {
                '.',' ',' ',' ',' ',' ',' ',' ',' ',' ',' '
            };
            static const uint8_t dotdot[11] = {
                '.','.',' ',' ',' ',' ',' ',' ',' ',' ',' '
            };
            setDirectoryEntry(clusterDataLba(3), 0, dot, 0x10, 3, 0);
            setDirectoryEntry(clusterDataLba(3), 1, dotdot, 0x10, 0, 0);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_PASSED &&
                  job.result.directoriesVisited == 2, label);
        });

    auto installSingleLfn = [&](bool checksumValid, uint8_t order) {
        uint8_t* lfn = sector(disk512, rootDirectoryLba) + 32u;
        std::memset(lfn, 0xFF, 32);
        lfn[0] = order;
        lfn[11] = 0x0F;
        lfn[12] = 0;
        uint8_t checksum = 0;
        for (uint32_t i = 0; i < 11; ++i)
            checksum = static_cast<uint8_t>(
                ((checksum & 1u) ? 0x80u : 0u) + (checksum >> 1) +
                shortAlias[i]);
        lfn[13] = static_cast<uint8_t>(checksum ^
            (checksumValid ? 0u : 1u));
        write_u16(lfn + 26, 0);
        const uint16_t units[13] = {
            0x03A9u, 0x0000u, 0xFFFFu, 0xFFFFu, 0xFFFFu,
            0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu,
            0xFFFFu, 0xFFFFu, 0xFFFFu
        };
        const uint8_t unitOffsets[13] = {
            1,3,5,7,9, 14,16,18,20,22,24, 28,30
        };
        for (uint32_t i = 0; i < 13; ++i)
            write_u16(lfn + unitOffsets[i], units[i]);
        setRootEntry(2, shortAlias, 0x20, 0, 0);
    };

    runStructuralCase(
        "valid UTF-16 long filenames with non-ASCII code units pass checksum and sequence checks",
        [&]() { installSingleLfn(true, 0x41u); },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_PASSED &&
                  !hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_LFN_CHECKSUM) &&
                  !hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_LFN_SEQUENCE), label);
        });

    runStructuralCase(
        "multi-entry VFAT sequence numbers are consumed in descending on-disk order",
        [&]() {
            uint8_t checksum = 0;
            for (uint32_t i = 0; i < 11; ++i)
                checksum = static_cast<uint8_t>(
                    ((checksum & 1u) ? 0x80u : 0u) + (checksum >> 1) +
                    shortAlias[i]);
            const uint8_t offsets[13] = {
                1,3,5,7,9, 14,16,18,20,22,24, 28,30
            };
            auto writeLfn = [&](uint32_t slot, uint8_t order,
                                const uint16_t units[13]) {
                uint8_t* lfn = sector(disk512, rootDirectoryLba) +
                    slot * 32u;
                std::memset(lfn, 0xFF, 32);
                lfn[0] = order;
                lfn[11] = 0x0F;
                lfn[12] = 0;
                lfn[13] = checksum;
                write_u16(lfn + 26, 0);
                for (uint32_t i = 0; i < 13; ++i)
                    write_u16(lfn + offsets[i], units[i]);
            };
            uint16_t tail[13];
            uint16_t head[13];
            for (uint32_t i = 0; i < 13; ++i) {
                tail[i] = 0xFFFFu;
                head[i] = static_cast<uint16_t>('A' + i);
            }
            tail[0] = 'N';
            tail[1] = 0;
            writeLfn(1, 0x42u, tail);
            writeLfn(2, 0x01u, head);
            setRootEntry(3, shortAlias, 0x20, 0, 0);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_PASSED &&
                  !hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_LFN_SEQUENCE) &&
                  !hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_LFN_CHECKSUM), label);
        });

    runStructuralCase(
        "invalid LFN checksum is reported against its directory entry",
        [&]() { installSingleLfn(false, 0x41u); },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_LFN_CHECKSUM), label);
        });

    runStructuralCase(
        "LFN sequence without a valid last-entry marker is reported",
        [&]() { installSingleLfn(true, 0x01u); },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_LFN_SEQUENCE), label);
        });

    runStructuralCase(
        "orphaned LFN fragments are reported without rejecting deleted entries",
        [&]() {
            installSingleLfn(true, 0x41u);
            std::memset(sector(disk512, rootDirectoryLba) + 64u, 0, 32);
            sector(disk512, rootDirectoryLba)[64] = 0;
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_ORPHANED_LFN), label);
        });

    runStructuralCase(
        "deleted short and LFN slots are ignored safely",
        [&]() {
            uint8_t* deleted = sector(disk512, rootDirectoryLba) + 32u;
            std::memset(deleted, 0, 32);
            deleted[0] = 0xE5;
            deleted[11] = 0x0F;
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_PASSED &&
                  job.result.findingCount == 0, label);
        });

    runStructuralCase(
        "file chains detect self-references and multi-cluster cycles",
        [&]() {
            writeFatEntryBoth(3, 4);
            writeFatEntryBoth(4, 3);
            setRootEntry(1, fileA, 0x20, 3,
                static_cast<uint32_t>(clusterBytes * 2u));
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_CHAIN_CYCLE), label);
        });
    runStructuralCase(
        "a file chain that points to itself is detected directly",
        [&]() {
            writeFatEntryBoth(3, 3);
            setRootEntry(1, fileA, 0x20, 3, 1);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_CHAIN_CYCLE), label);
        });

    runStructuralCase(
        "a file entry with a reserved starting cluster is reported",
        [&]() { setRootEntry(1, fileA, 0x20, 1, 1); },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_INVALID_CLUSTER_REFERENCE),
                  label);
        });

    runStructuralCase(
        "out-of-range FAT links and bad-cluster links are distinguished",
        [&]() {
            writeFatEntryBoth(3,
                integrityGeometry.clusterCount + 2u);
            setRootEntry(1, fileA, 0x20, 3, 1);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_INVALID_CLUSTER_REFERENCE),
                  label);
        });
    runStructuralCase(
        "a recognized bad-cluster marker is not accepted as a live chain link",
        [&]() {
            writeFatEntryBoth(3, 0x0FFFFFF7u);
            setRootEntry(1, fileA, 0x20, 3, 1);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_BAD_CLUSTER_IN_CHAIN),
                  label);
        });

    runStructuralCase(
        "two files sharing allocation and distinct chains merging into a tail are detected",
        [&]() {
            writeFatEntryBoth(3, 5);
            writeFatEntryBoth(4, 5);
            writeFatEntryBoth(5, 0x0FFFFFFFu);
            setRootEntry(1, fileA, 0x20, 3, 1);
            setRootEntry(2, fileB, 0x20, 4, 1);
            setRootEntry(3, subdirName, 0x20, 3, 1);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_CROSS_LINKED_CLUSTER),
                  label);
        });

    runStructuralCase(
        "file and directory ownership conflicts are reported",
        [&]() {
            writeFatEntryBoth(3, 0x0FFFFFFFu);
            setRootEntry(1, subdirName, 0x10, 3, 0);
            setRootEntry(2, fileA, 0x20, 3, 1);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_CROSS_LINKED_CLUSTER),
                  label);
        });

    runStructuralCase(
        "file size shorter than required allocation and overallocated chains are reported",
        [&]() {
            writeFatEntryBoth(3, 4);
            writeFatEntryBoth(4, 0x0FFFFFFFu);
            setRootEntry(1, fileA, 0x20, 3,
                static_cast<uint32_t>(clusterBytes * 2u + 1u));
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_FILE_SIZE_MISMATCH),
                  label);
        });
    runStructuralCase(
        "an allocated tail beyond a file's declared size is reported",
        [&]() {
            writeFatEntryBoth(3, 4);
            writeFatEntryBoth(4, 0x0FFFFFFFu);
            setRootEntry(1, fileA, 0x20, 3, 1);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_FILE_SIZE_MISMATCH),
                  label);
        });

    runStructuralCase(
        "orphan chains are grouped while free clusters and explicit bad clusters are excluded",
        [&]() {
            writeFatEntryBoth(5, 6);
            writeFatEntryBoth(6, 0x0FFFFFFFu);
            writeFatEntryBoth(7, 0x0FFFFFF7u);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            const storage::Fat32IntegrityFinding* orphanFinding = nullptr;
            for (uint8_t i = 0; i < job.result.findingCount; ++i) {
                if (job.result.findings[i].category ==
                    storage::FAT32_INTEGRITY_FINDING_ORPHANED_ALLOCATION) {
                    orphanFinding = &job.result.findings[i];
                    break;
                }
            }
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  job.result.orphanAnalysisComplete &&
                  job.result.orphanClusters == 2 &&
                  job.result.firstOrphanCluster == 5 &&
                  orphanFinding && orphanFinding->expectedObservedValid &&
                  orphanFinding->expected == 0 &&
                  orphanFinding->observed == 2 &&
                  apps::disk_manager_fat32_integrity_ui::
                      finding_observed_value(*orphanFinding, job.result) == 5,
                  label);
        });

    runStructuralCase(
        "reserved FAT markers are not counted as orphan allocation",
        [&]() { writeFatEntryBoth(5, 0x0FFFFFF1u); },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  job.result.orphanAnalysisComplete &&
                  job.result.orphanClusters == 0 &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_INVALID_CLUSTER_REFERENCE) &&
                  !hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_ORPHANED_ALLOCATION),
                  label);
        });

    runStructuralCase(
        "directory self-cycles and invalid parent/self references are detected",
        [&]() {
            writeFatEntryBoth(3, 0x0FFFFFFFu);
            setRootEntry(1, subdirName, 0x10, 3, 0);
            setDirectoryEntry(clusterDataLba(3), 0, loopName, 0x10, 3, 0);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_DIRECTORY_LOOP), label);
        });
    runStructuralCase(
        "the FAT32 root-directory allocation chain detects a cluster loop",
        [&]() {
            writeFatEntryBoth(2, 3);
            writeFatEntryBoth(3, 2);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_CHAIN_CYCLE) &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_DIRECTORY_LOOP), label);
        });
    runStructuralCase(
        "corrupted directory dot and dotdot cluster references are reported",
        [&]() {
            writeFatEntryBoth(3, 0x0FFFFFFFu);
            setRootEntry(1, subdirName, 0x10, 3, 0);
            static const uint8_t dot[11] = {
                '.',' ',' ',' ',' ',' ',' ',' ',' ',' ',' '
            };
            static const uint8_t dotdot[11] = {
                '.','.',' ',' ',' ',' ',' ',' ',' ',' ',' '
            };
            setDirectoryEntry(clusterDataLba(3), 0, dot, 0x10, 4, 0);
            setDirectoryEntry(clusterDataLba(3), 1, dotdot, 0x10, 4, 0);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCONSISTENCY &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_INVALID_DIRECTORY_REFERENCE),
                  label);
        });

    runStructuralCase(
        "invalid directory start clusters stop orphan analysis as incomplete",
        [&]() { setRootEntry(1, subdirName, 0x10, 1, 0); },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCOMPLETE &&
                  !job.result.orphanAnalysisComplete &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_INVALID_DIRECTORY_REFERENCE),
                  label);
        });

    runStructuralCase(
        "valid active-FAT selection controls allocation checks when mirroring is disabled",
        [&]() {
            write_u16(sector(disk512, bootLba) + 40, 0x0081u);
            write_u16(sector(disk512, backupBootLba) + 40, 0x0081u);
            write_u32(sector(disk512,
                bootLba + integrityGeometry.firstFatSector), 0);
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            bool advisoryCopyMismatch = false;
            for (uint8_t i = 0; i < job.result.findingCount; ++i)
                if (job.result.findings[i].category ==
                        storage::FAT32_INTEGRITY_FINDING_FAT_COPY_MISMATCH &&
                    job.result.findings[i].severity ==
                        storage::FAT32_INTEGRITY_ADVISORY)
                    advisoryCopyMismatch = true;
            check(state == storage::FAT32_INTEGRITY_PASSED &&
                  job.result.geometry.activeFat == 1 &&
                  advisoryCopyMismatch &&
                  !hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_FAT_RESERVED_ENTRY),
                  label);
        });

    // The root chain spans enough sectors to enqueue 257 valid directory
    // references before traversal begins, exercising the fixed pending queue.
    runStructuralCase(
        "pending-directory queue exhaustion is explicitly incomplete",
        [&]() {
            const uint32_t entriesPerSector =
                integrityGeometry.bytesPerSector / 32u;
            const uint32_t entriesPerCluster = entriesPerSector *
                integrityGeometry.sectorsPerCluster;
            const uint32_t rootClusters = (258u + entriesPerCluster - 1u) /
                entriesPerCluster;
            for (uint32_t i = 0; i < rootClusters; ++i)
                writeFatEntryBoth(2u + i,
                    i + 1u == rootClusters ? 0x0FFFFFFFu : 3u + i);
            for (uint32_t i = 0; i < 257u; ++i) {
                const uint32_t sectorIndex = i / entriesPerSector;
                const uint32_t slot = i % entriesPerSector;
                const uint32_t clusterIndex =
                    sectorIndex / integrityGeometry.sectorsPerCluster;
                const uint32_t sectorInCluster =
                    sectorIndex % integrityGeometry.sectorsPerCluster;
                const uint64_t lba = clusterDataLba(2u + clusterIndex) +
                    sectorInCluster;
                uint8_t name[11] = {
                    'D','I','R','0','0','0','0','0',' ',' ',' '
                };
                uint32_t number = i;
                for (int digit = 7; digit >= 3; --digit) {
                    name[digit] = static_cast<uint8_t>('0' + number % 10u);
                    number /= 10u;
                }
                setDirectoryEntry(lba, slot, name, 0x10,
                    1000u + i, 0);
                writeFatEntryBoth(1000u + i, 0x0FFFFFFFu);
            }
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_INCOMPLETE &&
                  job.result.reason ==
                      storage::FAT32_INTEGRITY_REASON_RESOURCE_LIMIT &&
                  !job.result.orphanAnalysisComplete &&
                  job.directoryQueueCount ==
                      storage::FAT32_INTEGRITY_MAX_PENDING_DIRECTORIES,
                  label);
        });

    // Stop only after a file-chain FAT read has completed; the next step must
    // honor Stop before issuing another block request.
    resetStructuralFixture();
    writeFatEntryBoth(3, 4);
    writeFatEntryBoth(4, 0x0FFFFFFFu);
    setRootEntry(1, fileA, 0x20, 3, 1);
    {
        storage::Fat32IntegrityJob stoppedChain = {};
        const auto admitted = storage::begin_fat32_integrity_job(
            stoppedChain, request512);
        auto state = admitted;
        uint32_t steps = 0;
        while (state == storage::FAT32_INTEGRITY_RUNNING && steps++ < 500) {
            state = storage::step_fat32_integrity_job(stoppedChain);
            if (!stoppedChain.chainIsDirectory &&
                stoppedChain.chainLength != 0 &&
                stoppedChain.result.structuralReadRequests != 0)
                break;
        }
        const size_t readsBeforeStop = disk512.readLog.size();
        const uint32_t structuralReadsBeforeStop =
            stoppedChain.result.structuralReadRequests;
        const bool stopAccepted =
            storage::request_fat32_integrity_stop(stoppedChain);
        const auto stopped =
            storage::step_fat32_integrity_job(stoppedChain);
        check(admitted == storage::FAT32_INTEGRITY_RUNNING && stopAccepted &&
              stopped == storage::FAT32_INTEGRITY_STOPPED &&
              disk512.readLog.size() == readsBeforeStop &&
              stoppedChain.result.structuralReadRequests ==
                  structuralReadsBeforeStop &&
              !stoppedChain.result.orphanAnalysisComplete &&
              stoppedChain.result.ownershipReleased,
              "Stop during a file-chain walk prevents the next read and leaves coverage incomplete");
    }

    runStructuralCase(
        "a directory read failure is reported with incomplete coverage",
        [&]() {
            writeFatEntryBoth(3, 0x0FFFFFFFu);
            setRootEntry(1, subdirName, 0x10, 3, 0);
            disk512.failLba = clusterDataLba(3);
            disk512.failReadStatus = block::BLOCK_ERR_IO;
        },
        [&](const storage::Fat32IntegrityJob& job,
            storage::Fat32IntegrityState state, const char* label) {
            check(state == storage::FAT32_INTEGRITY_READ_ERROR &&
                  job.result.failedLba == clusterDataLba(3) &&
                  !job.result.orphanAnalysisComplete &&
                  hasFinding(job,
                      storage::FAT32_INTEGRITY_FINDING_READ_FAILURE), label);
        });
    if (index512 != 0xFF) {
        (void)unregister_fake(index512, disk512);
        index512 = 0xFF;
    }

    // Restore only the deliberate test-fixture edits after verifying each
    // checker run was read-only. This fixture is disposable in-memory media.
    disk512.sparseMbr = pristineMbr;
    disk512.sparseSectors = pristineSectors;
    check(disk512.writeAttempts == readonlyBaselineWriteAttempts &&
          disk512.writes == readonlyBaselineWrites &&
          disk512.flushes == readonlyBaselineFlushes,
          "the metadata engine never issues writes or Flush on the test fixture");

    std::printf("DM36 FAT32 integrity metadata: %d checks, %d failures\n",
        g_checks - checksBefore, g_failures - failuresBefore);
}

void run_disk_manager_fat32_integrity_ui_tests()
{
    const int checksBefore = g_checks;
    const int failuresBefore = g_failures;
    using namespace apps::disk_manager_fat32_integrity_ui;
    using namespace app;
    vfs::test_clear_mounts();

    FakeDisk disk(512, 90000, false);
    set_mbr_partition(disk, 0, 0, 0x0C, 2048, 80000);
    set_mbr_signature(disk);
    uint8_t index = register_fake(disk, true, true, true, false, 0,
        128u * 1024u);
    storage::PartitionTableModel table = {};
    storage::PartitionEntry partition = {};
    bool ready = index != 0xFF &&
        parse_first_partition(index, table, partition);
    if (ready) {
        storage::Fat32FormatRequest formatRequest = make_format_request(
            index, partition, "DM36GUI", 0x36A03601u);
        storage::Fat32FormatResult formatResult = {};
        ready = storage::format_fat32_partition(formatRequest, formatResult) ==
            storage::FAT32_FORMAT_SUCCESS;
    }
    if (index != 0xFF) (void)unregister_fake(index, disk);
    index = ready ? register_fake(disk, false, false, false, false, 0,
        128u * 1024u) : 0xFF;
    ready = ready && index != 0xFF &&
        parse_first_partition(index, table, partition);
    storage::TargetIdentity target = {};
    storage::DeviceCapabilities capabilities = {};
    ready = ready && storage::capture_target_identity(index, target) &&
        storage::query_device_capabilities(index, capabilities);
    check(ready,
          "DM36 GUI fixture is a production-formatted read-only FAT32 candidate");
    if (!ready) {
        if (index != 0xFF) (void)unregister_fake(index, disk);
        std::printf("DM36 FAT32 integrity GUI: %d checks, %d failures\n",
            g_checks - checksBefore, g_failures - failuresBefore);
        return;
    }
    const uint32_t guiWriteBaseline = disk.writes;
    const uint32_t guiWriteAttemptBaseline = disk.writeAttempts;
    const uint32_t guiFlushBaseline = disk.flushes;

    CapturedTarget captured = {};
    check(is_supported_partition_identity(partition) &&
          build_target(true, true, true, true, target, capabilities,
              table, partition, captured) == ADMISSION_READY &&
          captured.partitionTableCaptured &&
          captured.request.partitionSnapshot.startLba == partition.startLba &&
          captured.request.partitionSnapshot.sectorCount == partition.sectorCount,
          "eligible partition captures exact MBR identity and extent for read-only checking");
    check(!capabilities.writable && !capabilities.flushSupported &&
          build_target(true, true, true, true, target, capabilities,
              table, partition, captured) == ADMISSION_READY,
          "read-only admission requires neither write nor Flush capability");

    CapturedTarget rejected = {};
    check(build_target(false, true, true, true, target, capabilities,
              table, partition, rejected) == ADMISSION_SELECTION_REQUIRED,
          "disk, unallocated, and absent rows cannot authorize a partition check");
    storage::PartitionEntry unsupported = partition;
    unsupported.mbrType = 0x07;
    check(build_target(true, true, true, true, target, capabilities,
              table, unsupported, rejected) == ADMISSION_UNSUPPORTED_PARTITION,
          "unsupported partition identities are rejected independently of the boot sector");
    check(build_target(true, false, true, true, target, capabilities,
              table, partition, rejected) == ADMISSION_IDENTITY_INVALID,
          "stale registration is rejected before Start");
    CapturedTarget absentCapture = {};
    check(!captured_target_matches_live(captured, absentCapture),
          "captured target comparison rejects an absent confirmation binding");
    check(build_target(true, true, true, false, target, capabilities,
              table, partition, rejected) == ADMISSION_MOUNTED_TARGET,
          "mounted-volume status blocks Start and leaves explicit unmount to the user");
    check(build_target(true, true, false, true, target, capabilities,
              table, partition, rejected) == ADMISSION_OPERATION_BUSY,
          "a conflicting shared storage lease blocks Start");
    storage::PartitionTableModel invalidTable = table;
    invalidTable.state = storage::DISK_STATE_INVALID_PARTITION_TABLE;
    check(build_target(true, true, true, true, target, capabilities,
              invalidTable, partition, rejected) ==
              ADMISSION_PARTITION_TABLE_INVALID,
          "invalid partition-table identity cannot create a checker request");
    storage::PartitionEntry changedPartition = partition;
    ++changedPartition.startLba;
    check(build_target(true, true, true, true, target, capabilities,
              table, changedPartition, rejected) == ADMISSION_PARTITION_INVALID,
          "changed partition bounds are rejected before Start");

    storage::PartitionTableModel sameLiveTable = {};
    check(storage::parse_partition_table(index, sameLiveTable) &&
          build_target(true, true, true, true, target, capabilities,
              sameLiveTable, partition, rejected) == ADMISSION_READY &&
          captured_target_matches_live(captured, rejected),
          "freshly parsed table and registration match the immutable confirmation target");
    storage::PartitionTableModel changedTable = sameLiveTable;
    ++changedTable.mbrDiskSignature;
    CapturedTarget changedCapture = {};
    check(build_target(true, true, true, true, target, capabilities,
              changedTable, partition, changedCapture) == ADMISSION_READY &&
          !captured_target_matches_live(captured, changedCapture),
          "a changed MBR table signature invalidates the captured confirmation");

    const uint8_t originalBootSignature0 =
        sector(disk, partition.startLba)[510];
    const uint8_t originalBootSignature1 =
        sector(disk, partition.startLba)[511];
    const uint16_t fsInfoSector = read_u16(
        sector(disk, partition.startLba) + 48);
    const uint64_t fsInfoLba = partition.startLba + fsInfoSector;
    const uint8_t originalFsInfoSignature = sector(disk, fsInfoLba)[0];
    sector(disk, partition.startLba)[510] = 0;
    sector(disk, fsInfoLba)[0] = 0;
    check(is_supported_partition_identity(partition) &&
          build_target(true, true, true, true, target, capabilities,
              table, partition, captured) == ADMISSION_READY,
          "damaged FAT32 metadata remains diagnosable from valid partition identity and bounds");

    const std::vector<uint8_t> damagedBeforeCheck = disk.bytes;
    const uint32_t writesBeforeCheck = disk.writes;
    const uint32_t writeAttemptsBeforeCheck = disk.writeAttempts;
    const uint32_t flushesBeforeCheck = disk.flushes;
    storage::Fat32IntegrityJob damagedJob = {};
    storage::Fat32IntegrityState state =
        storage::begin_fat32_integrity_job(damagedJob, captured.request);
    uint32_t steps = 0;
    bool oneReadPerStep = true;
    while (state == storage::FAT32_INTEGRITY_RUNNING && steps++ < 20000) {
        const size_t readsBeforeStep = disk.readLog.size();
        state = storage::step_fat32_integrity_job(damagedJob);
        if (disk.readLog.size() - readsBeforeStep > 1)
            oneReadPerStep = false;
    }
    bool bootFinding = false;
    bool fsInfoFinding = false;
    for (uint8_t i = 0; i < damagedJob.result.findingCount; ++i) {
        bootFinding = bootFinding || damagedJob.result.findings[i].category ==
            storage::FAT32_INTEGRITY_FINDING_BOOT_SIGNATURE;
        fsInfoFinding = fsInfoFinding || damagedJob.result.findings[i].category ==
            storage::FAT32_INTEGRITY_FINDING_FSINFO_SIGNATURE;
    }
    check(state == storage::FAT32_INTEGRITY_INCONSISTENCY && bootFinding &&
          fsInfoFinding && damagedJob.result.findingCount >= 2 &&
          terminal_message(damagedJob.result) ==
              std::string("Inconsistencies were found. No repairs were performed.") &&
          finding_category_name(damagedJob.result.findings[0].category)[0],
          "normal checker activation path returns actual damaged-volume findings and result wording");
    check(oneReadPerStep && damagedJob.result.ownershipReleased &&
          damagedJob.result.structuralInconsistencyFound &&
          disk.bytes == damagedBeforeCheck && disk.writes == writesBeforeCheck &&
          disk.writeAttempts == writeAttemptsBeforeCheck &&
          disk.flushes == flushesBeforeCheck,
          "GUI-bound checker remains cooperative, releases ownership, and leaves media unchanged");

    sector(disk, partition.startLba)[510] = originalBootSignature0;
    sector(disk, partition.startLba)[511] = originalBootSignature1;
    sector(disk, fsInfoLba)[0] = originalFsInfoSignature;

    // These IDs are the actual zero-based IDs created in DiskManagerApp::init.
    KernelWindow window;
    window.widgetCount = 5;
    const int widgetIds[] = {START_CHECK_WIDGET_ID, STOP_CHECK_WIDGET_ID,
        CHECK_FAT32_FILESYSTEM_WIDGET_ID, PREVIOUS_FINDING_WIDGET_ID,
        NEXT_FINDING_WIDGET_ID};
    for (int i = 0; i < window.widgetCount; ++i) {
        window.widgets[i] = {};
        window.widgets[i].id = widgetIds[i];
        window.widgets[i].type = WidgetType::Button;
        window.widgets[i].visible = true;
        window.widgets[i].enabled = true;
    }
    check(widget_ids_match(CHECK_FAT32_FILESYSTEM_WIDGET_ID,
              START_CHECK_WIDGET_ID, STOP_CHECK_WIDGET_ID,
              PREVIOUS_FINDING_WIDGET_ID, NEXT_FINDING_WIDGET_ID,
              CLOSE_DIALOG_WIDGET_ID),
          "Check, Start, Stop, findings navigation, and Close IDs match production widget creation order");

    int opens = 0;
    int starts = 0;
    const auto openDialog = [&opens, &starts](int id) {
        if (id == CHECK_FAT32_FILESYSTEM_WIDGET_ID) ++opens;
        (void)starts;
    };
    check(dispatch_button_activation(&window,
              CHECK_FAT32_FILESYSTEM_WIDGET_ID, openDialog) &&
          opens == 1 && starts == 0,
          "selection and opening the read-only confirmation do not start verification");

    storage::Fat32IntegrityJob cleanJob = {};
    const auto startClean = [&window, &starts, &cleanJob,
                             &captured](int id) {
        if (id != START_CHECK_WIDGET_ID) return;
        ++starts;
        const auto result = storage::begin_fat32_integrity_job(
            cleanJob, captured.request);
        if (result == storage::FAT32_INTEGRITY_RUNNING)
            for (int i = 0; i < window.widgetCount; ++i)
                if (window.widgets[i].id == START_CHECK_WIDGET_ID)
                    window.widgets[i].enabled = false;
    };
    const int startFocus = focused_button_widget_id_for_index(
        3, 3, START_CHECK_WIDGET_ID);
    check(dispatch_focused_button_activation(&window, START_CHECK_WIDGET_ID,
              startFocus, '\n', startClean) && starts == 1 &&
          cleanJob.result.state == storage::FAT32_INTEGRITY_RUNNING &&
          !dispatch_focused_button_activation(&window, START_CHECK_WIDGET_ID,
              startFocus, '\n', startClean) && starts == 1,
          "explicit focused Enter starts exactly one production FAT32 job");
    state = cleanJob.result.state;
    steps = 0;
    while (state == storage::FAT32_INTEGRITY_RUNNING && steps++ < 20000)
        state = storage::step_fat32_integrity_job(cleanJob);
    check(state == storage::FAT32_INTEGRITY_PASSED &&
          terminal_message(cleanJob.result) == std::string(
              "No FAT32 structural inconsistencies were detected in the checks completed.") &&
          cleanJob.result.structuralAnalysisComplete &&
          cleanJob.result.orphanAnalysisComplete,
          "the valid empty production fixture renders a completed clean result only after all walks finish");

    storage::StorageOperationLease conflict = {};
    const bool leaseAcquired = storage::try_acquire_storage_operation(conflict) ==
        storage::STORAGE_OPERATION_LOCK_ACQUIRED;
    CapturedTarget busyTarget = {};
    const auto busyAdmission = build_target(true, true, false, true,
        target, capabilities, table, partition, busyTarget);
    storage::Fat32IntegrityJob busyJob = {};
    const auto busyState = storage::begin_fat32_integrity_job(
        busyJob, captured.request);
    const bool releasedConflict = !leaseAcquired ||
        storage::release_storage_operation(conflict);
    check(leaseAcquired && busyAdmission == ADMISSION_OPERATION_BUSY &&
          busyState == storage::FAT32_INTEGRITY_NOT_ADMITTED &&
          busyJob.result.reason == storage::FAT32_INTEGRITY_REASON_OPERATION_BUSY &&
          releasedConflict,
          "a conflicting production lease prevents GUI checker initiation");

    storage::Fat32IntegrityJob stopJob = {};
    const auto stopStart = storage::begin_fat32_integrity_job(
        stopJob, captured.request);
    state = stopStart;
    if (state == storage::FAT32_INTEGRITY_RUNNING)
        state = storage::step_fat32_integrity_job(stopJob);
    int stopRequests = 0;
    const auto stopThroughWidget = [&stopJob, &stopRequests](int id) {
        if (id == STOP_CHECK_WIDGET_ID) {
            ++stopRequests;
            (void)storage::request_fat32_integrity_stop(stopJob);
        }
    };
    const int stopFocus = focused_button_widget_id_for_index(
        2, 2, STOP_CHECK_WIDGET_ID);
    const bool stopDispatched = state == storage::FAT32_INTEGRITY_RUNNING &&
        dispatch_focused_button_activation(&window, STOP_CHECK_WIDGET_ID,
            stopFocus, 32, stopThroughWidget);
    const size_t readsBeforeStopSettlement = disk.readLog.size();
    check(stopDispatched && stopRequests == 1 &&
          stopJob.result.stopRequested,
          "focused Space dispatches Stop Check to the active checker job");
    const bool closeDeferred = !request_stop_before_close(stopJob);
    state = storage::step_fat32_integrity_job(stopJob);
    const bool closeAllowedAfterSettlement = request_stop_before_close(stopJob);
    check(closeDeferred,
          "active application Close requests Stop without closing immediately");
    check(state == storage::FAT32_INTEGRITY_STOPPED &&
          closeAllowedAfterSettlement && stopJob.result.ownershipReleased,
          "application Close becomes safe after the stopped job releases ownership");
    check(disk.readLog.size() == readsBeforeStopSettlement,
          "Stop settlement begins no additional checker read");

    int findingIndex = 0;
    int previousClicks = 0;
    int nextClicks = 0;
    int closeClicks = 0;
    window.widgets[0].visible = true; // Start control is no longer focused.
    for (int i = 0; i < window.widgetCount; ++i) {
        if (window.widgets[i].id == START_CHECK_WIDGET_ID)
            window.widgets[i].enabled = false;
        if (window.widgets[i].id == STOP_CHECK_WIDGET_ID)
            window.widgets[i].enabled = true;
        if (window.widgets[i].id == PREVIOUS_FINDING_WIDGET_ID)
            window.widgets[i].enabled = false;
        if (window.widgets[i].id == NEXT_FINDING_WIDGET_ID)
            window.widgets[i].enabled = true;
    }
    const int findingCandidates[] = {CLOSE_DIALOG_WIDGET_ID,
        PREVIOUS_FINDING_WIDGET_ID, NEXT_FINDING_WIDGET_ID};
    check(apps::disk_manager_surface_verification_ui::active_action_count(
              &window, findingCandidates, 3) == 2 &&
          apps::disk_manager_surface_verification_ui::active_action_widget_id(
              &window, findingCandidates, 3, 0) ==
              CLOSE_DIALOG_WIDGET_ID &&
          apps::disk_manager_surface_verification_ui::active_action_widget_id(
              &window, findingCandidates, 3, 1) ==
              NEXT_FINDING_WIDGET_ID,
          "terminal Tab traversal skips disabled finding navigation controls");
    const auto navigate = [&findingIndex, &previousClicks, &nextClicks,
                           &closeClicks, &damagedJob](int id) {
        if (id == PREVIOUS_FINDING_WIDGET_ID && findingIndex > 0) {
            ++previousClicks;
            --findingIndex;
        } else if (id == NEXT_FINDING_WIDGET_ID &&
                   static_cast<uint8_t>(findingIndex + 1) <
                       damagedJob.result.findingCount) {
            ++nextClicks;
            ++findingIndex;
        } else if (id == CLOSE_DIALOG_WIDGET_ID) ++closeClicks;
    };
    check(dispatch_widget_activation(&window, NEXT_FINDING_WIDGET_ID, navigate) &&
          findingIndex == 1 && nextClicks == 1,
          "pointer activation navigates to the next stored finding");
    for (int i = 0; i < window.widgetCount; ++i)
        if (window.widgets[i].id == PREVIOUS_FINDING_WIDGET_ID)
            window.widgets[i].enabled = true;
    check(dispatch_widget_activation(&window, PREVIOUS_FINDING_WIDGET_ID,
              navigate) && findingIndex == 0 && previousClicks == 1,
          "pointer activation returns to the previous stored finding");
    check(dispatch_widget_activation(&window, CLOSE_DIALOG_WIDGET_ID, navigate) &&
          closeClicks == 1,
          "the normal Close widget dismisses the findings view without repair");
    for (int i = 0; i < window.widgetCount; ++i)
        if (window.widgets[i].id == NEXT_FINDING_WIDGET_ID)
            window.widgets[i].enabled = false;
    check(!dispatch_widget_activation(&window, NEXT_FINDING_WIDGET_ID, navigate) &&
          nextClicks == 1,
          "disabled or stale findings navigation cannot activate");

    const uint32_t writesAfter = disk.writes;
    const uint32_t attemptsAfter = disk.writeAttempts;
    const uint32_t flushesAfter = disk.flushes;
    check(writesAfter == guiWriteBaseline &&
          attemptsAfter == guiWriteAttemptBaseline &&
          flushesAfter == guiFlushBaseline,
          "read-only GUI checker fixtures issue no writes or Flush");
    if (index != 0xFF) (void)unregister_fake(index, disk);
    vfs::test_clear_mounts();
    std::printf("DM36 FAT32 integrity GUI: %d checks, %d failures\n",
        g_checks - checksBefore, g_failures - failuresBefore);
}

int main()
{
    run_storage_boot_profile_tests();
    run_nvme_logic_tests();
    using namespace kernel;
    run_ahci_logic_tests();
    run_uhci_transfer_logic_tests();
    block::init();
    vfs::test_clear_mounts();
    run_gpt_repair_tests();
    run_delete_partition_tests();
    run_partition_wipe_tests();
    run_whole_disk_erase_tests();
    run_surface_verification_tests();
    run_fat32_integrity_tests();
    run_disk_manager_fat32_integrity_ui_tests();
    run_disk_manager_wipe_ui_tests();
    run_disk_manager_whole_erase_ui_tests();
    run_disk_manager_surface_verification_ui_tests();
    run_dm37_failure_tests();

    check(storage::crc32("123456789", 9) == 0xCBF43926u, "CRC32 standard test vector");
    check(storage::valid_geometry(10, 512), "512-byte geometry accepted");
    check(storage::valid_geometry(10, 4096), "4096-byte geometry accepted");
    check(!storage::valid_geometry(10, 0), "zero sector size rejected");
    check(!storage::valid_geometry(10, 8192), "sector size above bound rejected");
    check(!storage::valid_geometry(UINT64_MAX, 4096), "capacity multiplication overflow rejected");
    check(!storage::checked_lba_range(100, 99, 2), "LBA range beyond capacity rejected");

    bool parsed = false;
    FakeDisk raw(512, 128);
    storage::PartitionTableModel model = parse_fixture(raw, parsed);
    check(parsed && model.state == storage::DISK_STATE_NOT_INITIALIZED,
          "zero-filled raw disk classified not initialized");

    FakeDisk emptyMbr(512, 128);
    set_mbr_signature(emptyMbr);
    model = parse_fixture(emptyMbr, parsed);
    check(parsed && model.state == storage::DISK_STATE_VALID_MBR && model.partitionCount == 0,
          "valid empty MBR distinguished from raw");

    FakeDisk protectiveMbr(512, 128);
    set_mbr_signature(protectiveMbr);
    set_mbr_partition(protectiveMbr, 0, 0, 0xEE, 1, 127);
    model = parse_fixture(protectiveMbr, parsed);
    check(parsed && model.protectiveMbr &&
          model.state == storage::DISK_STATE_INVALID_PARTITION_TABLE,
          "protective MBR without a valid GPT is not misclassified as ordinary MBR or raw");

    FakeDisk oneMbr(512, 128);
    set_mbr_signature(oneMbr);
    set_mbr_partition(oneMbr, 0, 0, 0x83, 8, 10);
    model = parse_fixture(oneMbr, parsed);
    check(parsed && model.state == storage::DISK_STATE_VALID_MBR &&
          model.partitionCount == 1 && model.partitions[0].startLba == 8 &&
          model.partitions[0].sectorCount == 10, "populated MBR partition parsed");

    FakeDisk outOfRangeMbr(512, 128);
    set_mbr_signature(outOfRangeMbr);
    set_mbr_partition(outOfRangeMbr, 0, 0, 0x83, 120, 20);
    model = parse_fixture(outOfRangeMbr, parsed);
    check(parsed && model.state == storage::DISK_STATE_INVALID_PARTITION_TABLE,
          "MBR partition beyond disk rejected");

    FakeDisk malformedMbr(512, 128);
    set_mbr_signature(malformedMbr);
    set_mbr_partition(malformedMbr, 0, 0x7F, 0x83, 8, 10);
    model = parse_fixture(malformedMbr, parsed);
    check(parsed && model.state == storage::DISK_STATE_INVALID_PARTITION_TABLE,
          "invalid MBR status byte rejected");

    FakeDisk overlapMbr(512, 128);
    set_mbr_signature(overlapMbr);
    set_mbr_partition(overlapMbr, 0, 0, 0x83, 8, 20);
    set_mbr_partition(overlapMbr, 1, 0, 0x07, 20, 20);
    model = parse_fixture(overlapMbr, parsed);
    check(parsed && model.state == storage::DISK_STATE_INVALID_PARTITION_TABLE,
          "overlapping primary MBR partitions rejected");

    FakeDisk extendedMbr(512, 128);
    set_mbr_signature(extendedMbr);
    set_mbr_partition(extendedMbr, 0, 0, 0x0F, 8, 100);
    model = parse_fixture(extendedMbr, parsed);
    check(parsed && model.state == storage::DISK_STATE_UNSUPPORTED_PARTITION_SCHEME &&
          model.extendedPartitionsPresent, "extended MBR partition explicitly unsupported");

    FakeDisk validGpt(512, 4096);
    build_gpt(validGpt);
    model = parse_fixture(validGpt, parsed);
    check(parsed && model.state == storage::DISK_STATE_VALID_GPT &&
          model.primaryGptValid && model.backupGptValid && model.partitionCount == 1 &&
          std::strcmp(model.partitions[0].name, "System") == 0,
          "valid primary and backup GPT with UTF-8 name parsed");

    FakeDisk badHeader(512, 4096);
    build_gpt(badHeader, GptFixture::PrimaryHeaderCrcBad);
    model = parse_fixture(badHeader, parsed);
    check(parsed && model.state == storage::DISK_STATE_GPT_DEGRADED &&
          !model.primaryGptValid && model.backupGptValid,
          "bad primary GPT header CRC falls back to valid backup");

    FakeDisk badArray(512, 4096);
    build_gpt(badArray, GptFixture::BothArrayCrcBad);
    model = parse_fixture(badArray, parsed);
    check(parsed && model.state == storage::DISK_STATE_INVALID_PARTITION_TABLE,
          "bad primary and backup partition-array CRCs rejected");

    FakeDisk primaryBadBackupValid(512, 4096);
    build_gpt(primaryBadBackupValid, GptFixture::PrimaryHeaderCrcBad);
    model = parse_fixture(primaryBadBackupValid, parsed);
    check(parsed && !model.primaryGptValid && model.backupGptValid &&
          model.partitionCount == 1, "primary-invalid backup-valid GPT fixture");

    FakeDisk primaryValidBackupBad(512, 4096);
    build_gpt(primaryValidBackupBad, GptFixture::BackupHeaderCrcBad);
    model = parse_fixture(primaryValidBackupBad, parsed);
    check(parsed && model.primaryGptValid && !model.backupGptValid &&
          model.state == storage::DISK_STATE_GPT_DEGRADED,
          "primary-valid backup-invalid GPT fixture");

    FakeDisk arrayOneBad(512, 4096);
    build_gpt(arrayOneBad, GptFixture::PrimaryArrayCrcBad);
    model = parse_fixture(arrayOneBad, parsed);
    check(parsed && !model.primaryGptValid && model.backupGptValid &&
          model.state == storage::DISK_STATE_GPT_DEGRADED,
          "single GPT partition-array CRC failure is degraded");

    FakeDisk outOfRangeGpt(512, 4096);
    build_gpt(outOfRangeGpt, GptFixture::OutOfUsableRange);
    model = parse_fixture(outOfRangeGpt, parsed);
    check(parsed && model.state == storage::DISK_STATE_INVALID_PARTITION_TABLE,
          "GPT partition outside usable range rejected");

    FakeDisk overlapGpt(512, 4096);
    build_gpt(overlapGpt, GptFixture::OverlappingPartitions);
    model = parse_fixture(overlapGpt, parsed);
    check(parsed && model.state == storage::DISK_STATE_INVALID_PARTITION_TABLE,
          "overlapping GPT partitions rejected");

    FakeDisk tooManyGpt(512, 4096);
    build_gpt(tooManyGpt, GptFixture::TooManyEntries);
    model = parse_fixture(tooManyGpt, parsed);
    check(parsed && model.state == storage::DISK_STATE_UNSUPPORTED_PARTITION_SCHEME,
          "GPT entry count above the bounded maximum rejected as unsupported");

    FakeDisk fourKnMbr(4096, 64);
    set_mbr_signature(fourKnMbr);
    set_mbr_partition(fourKnMbr, 0, 0, 0x83, 4, 8);
    model = parse_fixture(fourKnMbr, parsed);
    check(parsed && model.state == storage::DISK_STATE_VALID_MBR &&
          model.partitions[0].startLba == 4,
          "4096-byte logical sector MBR parsed without a 512-byte read buffer");
    storage::UnallocatedRegion fourKnGaps[storage::MAX_UNALLOCATED_REGIONS] = {};
    uint16_t fourKnGapCount = 0;
    check(storage::compute_unallocated_regions(model, fourKnMbr.sectorCount,
              fourKnMbr.sectorSize, fourKnGaps,
              storage::MAX_UNALLOCATED_REGIONS, fourKnGapCount) &&
          fourKnGapCount == 2 && fourKnGaps[0].startLba == 1 &&
          fourKnGaps[0].endLba == 3 && fourKnGaps[0].capacityBytes == 3u * 4096u &&
          fourKnGaps[0].alignmentSectors == 256 &&
          !fourKnGaps[0].startAlignedTo1MiB,
          "4Kn MBR gaps report correct byte size and 1 MiB alignment");

    FakeDisk fourKnGpt(4096, 256);
    build_gpt(fourKnGpt);
    model = parse_fixture(fourKnGpt, parsed);
    check(parsed && model.state == storage::DISK_STATE_VALID_GPT &&
          model.primaryGptValid && model.backupGptValid,
          "4096-byte logical sector GPT parsed with both copies");

    FakeDisk disagreeingGpt(512, 4096);
    build_gpt(disagreeingGpt, GptFixture::CopiesDisagree);
    model = parse_fixture(disagreeingGpt, parsed);
    storage::UnallocatedRegion disagreeingGaps[storage::MAX_UNALLOCATED_REGIONS] = {};
    uint16_t disagreeingGapCount = 0;
    check(parsed && model.state == storage::DISK_STATE_GPT_DEGRADED &&
          model.primaryGptValid && model.backupGptValid && !model.gptCopiesAgree &&
          !storage::compute_unallocated_regions(model, disagreeingGpt.sectorCount,
              disagreeingGpt.sectorSize, disagreeingGaps,
              storage::MAX_UNALLOCATED_REGIONS, disagreeingGapCount) &&
          disagreeingGapCount == 0,
          "disagreeing valid GPT copies do not produce unallocated-space claims");

    storage::UnallocatedRegion gaps[storage::MAX_UNALLOCATED_REGIONS] = {};
    uint16_t gapCount = 0;
    check(!storage::compute_unallocated_regions(
              parse_fixture(raw, parsed), raw.sectorCount, raw.sectorSize,
              gaps, storage::MAX_UNALLOCATED_REGIONS, gapCount) && gapCount == 0,
          "raw media does not invent validated unallocated regions");

    model = parse_fixture(emptyMbr, parsed);
    check(storage::compute_unallocated_regions(model, emptyMbr.sectorCount,
              emptyMbr.sectorSize, gaps, storage::MAX_UNALLOCATED_REGIONS,
              gapCount) && gapCount == 1 && gaps[0].startLba == 1 &&
          gaps[0].endLba == 127 && gaps[0].sectorCount == 127 &&
          gaps[0].capacityBytes == 127u * 512u,
          "empty valid MBR exposes only sectors after the partition-table sector");

    model = parse_fixture(oneMbr, parsed);
    check(storage::compute_unallocated_regions(model, oneMbr.sectorCount,
              oneMbr.sectorSize, gaps, storage::MAX_UNALLOCATED_REGIONS,
              gapCount) && gapCount == 2 && gaps[0].startLba == 1 &&
          gaps[0].endLba == 7 && gaps[1].startLba == 18 &&
          gaps[1].endLba == 127,
          "MBR gap calculation bounds both sides of the validated partition");

    FakeDisk emptyGpt(512, 4096);
    build_empty_gpt(emptyGpt);
    model = parse_fixture(emptyGpt, parsed);
    check(parsed && model.state == storage::DISK_STATE_VALID_GPT &&
          model.partitionCount == 0 &&
          storage::compute_unallocated_regions(model, emptyGpt.sectorCount,
              emptyGpt.sectorSize, gaps, storage::MAX_UNALLOCATED_REGIONS,
              gapCount) && gapCount == 1 && gaps[0].startLba == 34 &&
          gaps[0].endLba == 4062 && gaps[0].insideUsableRange,
          "empty GPT free extent is clipped to its validated usable LBA range");

    model = parse_fixture(validGpt, parsed);
    check(storage::compute_unallocated_regions(model, validGpt.sectorCount,
              validGpt.sectorSize, gaps, storage::MAX_UNALLOCATED_REGIONS,
              gapCount) && gapCount == 2 && gaps[0].startLba == 34 &&
          gaps[0].endLba == 37 && gaps[1].startLba == 99 &&
          gaps[1].endLba == 4062,
          "populated GPT extents leave metadata outside the usable map");

    model = parse_fixture(badHeader, parsed);
    check(model.state == storage::DISK_STATE_GPT_DEGRADED &&
          storage::compute_unallocated_regions(model, badHeader.sectorCount,
              badHeader.sectorSize, gaps, storage::MAX_UNALLOCATED_REGIONS,
              gapCount) && gapCount == 2,
          "degraded GPT read-only extent model uses its valid backup copy");

    model = parse_fixture(overlapMbr, parsed);
    check(model.state == storage::DISK_STATE_INVALID_PARTITION_TABLE &&
          !storage::compute_unallocated_regions(model, overlapMbr.sectorCount,
              overlapMbr.sectorSize, gaps, storage::MAX_UNALLOCATED_REGIONS,
              gapCount) && gapCount == 0,
          "overlapping MBR entries cannot create false free-space gaps");

    storage::UnallocatedRegion clipped[1] = {};
    model = parse_fixture(validGpt, parsed);
    check(!storage::compute_unallocated_regions(model, validGpt.sectorCount,
              validGpt.sectorSize, clipped, 1, gapCount) && gapCount == 0,
          "unallocated extent output bound fails closed without truncation");

    check(std::strcmp(storage::disk_manager_state_summary(
              storage::DISK_STATE_NOT_INITIALIZED, false, false),
              "Not Initialized") == 0 &&
          std::strcmp(storage::disk_manager_state_summary(
              storage::DISK_STATE_INVALID_PARTITION_TABLE, false, false),
              "Invalid Partition Table") == 0 &&
          std::strcmp(storage::disk_manager_state_summary(
              storage::DISK_STATE_INVALID_PARTITION_TABLE, false, false,
              false, true), "GPT damaged | No authoritative copy") == 0 &&
          std::strcmp(storage::disk_manager_state_summary(
              storage::DISK_STATE_GPT_DEGRADED, true, false),
              "GPT | Primary valid, backup invalid") == 0 &&
          std::strcmp(storage::disk_manager_state_summary(
              storage::DISK_STATE_GPT_DEGRADED, false, true),
              "GPT | Primary invalid, backup valid") == 0 &&
          std::strcmp(storage::disk_manager_state_summary(
              storage::DISK_STATE_UNREADABLE, false, false), "Unreadable") == 0 &&
          std::strcmp(storage::disk_manager_state_summary(
              storage::DISK_STATE_VALID_MBR, false, false), "Online | MBR") == 0 &&
          std::strcmp(storage::disk_manager_state_summary(
              storage::DISK_STATE_VALID_GPT, true, true), "Online | GPT") == 0,
          "state summary separates raw, invalid, and both GPT degraded directions");

    check(std::strcmp(storage::disk_manager_boot_summary(
              storage::BOOT_DEVICE_IS_TARGET), "Boot device; protected") == 0 &&
          std::strcmp(storage::disk_manager_boot_summary(
              storage::BOOT_DEVICE_DEFINITELY_NOT_TARGET),
              "Definitely not boot device") == 0 &&
          std::strcmp(storage::disk_manager_boot_summary(
              storage::BOOT_DEVICE_IDENTITY_UNKNOWN),
              "Boot identity unknown") == 0,
          "boot presentation distinguishes protected, definitely-not-boot, and unknown");

    int dm5WriteActions = 0;
    for (uint8_t action = 0; action < storage::DISK_MANAGER_ACTION_COUNT; ++action)
        if (storage::disk_manager_action_is_write(
                static_cast<storage::DiskManagerAction>(action))) ++dm5WriteActions;
    check(dm5WriteActions == 2 && storage::disk_manager_action_is_write(
              storage::DISK_MANAGER_ACTION_INITIALIZE) &&
          storage::disk_manager_action_is_write(
              storage::DISK_MANAGER_ACTION_CREATE_PARTITION),
          "Initialize Disk and contextual Create Partition are the only storage write actions");
    check(storage::disk_manager_create_partition_action_enabled(
              true, true, true, true, true) &&
          !storage::disk_manager_create_partition_action_enabled(
              true, false, true, true, true) &&
          !storage::disk_manager_create_partition_action_enabled(
              true, true, false, true, true) &&
          !storage::disk_manager_create_partition_action_enabled(
              true, true, true, false, true) &&
          !storage::disk_manager_create_partition_action_enabled(
              true, true, true, true, false),
          "Create Partition is contextual to a selected validated gap and storage preflight");
    check(storage::disk_manager_action_enabled(
              storage::DISK_MANAGER_ACTION_INITIALIZE, true,
              storage::DISK_STATE_NOT_INITIALIZED, true, true) &&
          !storage::disk_manager_action_enabled(
              storage::DISK_MANAGER_ACTION_INITIALIZE, true,
              storage::DISK_STATE_NOT_INITIALIZED, false, true) &&
          !storage::disk_manager_action_enabled(
              storage::DISK_MANAGER_ACTION_INITIALIZE, true,
              storage::DISK_STATE_INVALID_PARTITION_TABLE, true, true) &&
          !storage::disk_manager_action_enabled(
              storage::DISK_MANAGER_ACTION_INITIALIZE, true,
              storage::DISK_STATE_VALID_GPT, true, true),
          "Initialize Disk action is enabled only for storage-approved raw state");
    check(!storage::disk_manager_action_enabled(
              storage::DISK_MANAGER_ACTION_PROPERTIES, false,
              storage::DISK_STATE_UNREADABLE, false, true) &&
          storage::disk_manager_action_enabled(
              storage::DISK_MANAGER_ACTION_REFRESH, false,
              storage::DISK_STATE_UNREADABLE, false, true) &&
          !storage::disk_manager_action_enabled(
              storage::DISK_MANAGER_ACTION_REFRESH, true,
              storage::DISK_STATE_VALID_GPT, false, false),
          "contextual read-only actions require selection and closed dialogs as appropriate");

    const bool healthyRepairHidden =
        !storage::disk_manager_gpt_repair_action_visible(true, true,
            storage::DISK_STATE_VALID_GPT, true, true, false, true, true);
    const bool primaryDegradedRepairVisible =
        storage::disk_manager_gpt_repair_action_visible(true, true,
            storage::DISK_STATE_GPT_DEGRADED, true, false, false, true, true);
    const bool backupDegradedRepairVisible =
        storage::disk_manager_gpt_repair_action_visible(true, true,
            storage::DISK_STATE_GPT_DEGRADED, false, true, false, true, true);
    const bool conflictRepairHidden =
        !storage::disk_manager_gpt_repair_action_visible(true, true,
            storage::DISK_STATE_GPT_DEGRADED, true, true, true, true, true);
    const bool unrecoverableRepairHidden =
        !storage::disk_manager_gpt_repair_action_visible(true, true,
            storage::DISK_STATE_INVALID_PARTITION_TABLE, false, false,
            false, true, true);
    check(healthyRepairHidden && primaryDegradedRepairVisible &&
          backupDegradedRepairVisible && conflictRepairHidden &&
          unrecoverableRepairHidden,
          "DM30 Disk Manager exposes Repair GPT only for one-authority degraded GPT and hides it for healthy, conflicting, or unrecoverable copies");
    const bool readOnlyActionVisibleButBlocked =
        storage::disk_manager_gpt_repair_action_visible(true, true,
            storage::DISK_STATE_GPT_DEGRADED, true, false, false, true, true) &&
        !storage::disk_manager_gpt_repair_action_enabled(true, false);
    const bool mountedActionVisibleButBlocked =
        storage::disk_manager_gpt_repair_action_visible(true, true,
            storage::DISK_STATE_GPT_DEGRADED, false, true, false, true, true) &&
        !storage::disk_manager_gpt_repair_action_enabled(true, false);
    const bool closedDialogRequired =
        !storage::disk_manager_gpt_repair_action_visible(true, true,
            storage::DISK_STATE_GPT_DEGRADED, true, false, false, true, false) &&
        !storage::disk_manager_gpt_repair_action_visible(true, false,
            storage::DISK_STATE_GPT_DEGRADED, true, false, false, true, true);
    check(readOnlyActionVisibleButBlocked && mountedActionVisibleButBlocked &&
          closedDialogRequired,
          "DM30 Repair GPT shows a blocked preflight state, stays disabled for read-only or mounted media, and requires disk selection with closed dialogs");

    check(std::strcmp(storage::disk_manager_mount_summary(
              storage::DEVICE_ROOT_BACKING), "Root backing device") == 0 &&
          std::strcmp(storage::disk_manager_mount_summary(
              storage::DEVICE_MOUNTED), "Mounted on device") == 0 &&
          std::strcmp(storage::disk_manager_mount_summary(
              storage::DEVICE_IDENTITY_UNKNOWN),
              "Mount relationship unknown") == 0,
          "mount presentation stays at device level when partition identity is unknown");

    uint16_t visibleFirst = 0, visibleCount = 0;
    storage::disk_manager_visible_range(0, 0, 5, visibleFirst, visibleCount);
    check(visibleFirst == 0 && visibleCount == 0,
          "bounded list displays a truthful empty state for zero entries");
    storage::disk_manager_visible_range(1, 0, 5, visibleFirst, visibleCount);
    check(visibleFirst == 0 && visibleCount == 1,
          "bounded list displays one item without fabricating rows");
    storage::disk_manager_visible_range(4, 0, 4, visibleFirst, visibleCount);
    check(visibleFirst == 0 && visibleCount == 4,
          "bounded list includes all four entries when they fit");
    storage::disk_manager_visible_range(16, 7, 5, visibleFirst, visibleCount);
    check(visibleFirst == 7 && visibleCount == 5,
          "16-entry device list pages from a stable offset");
    storage::disk_manager_visible_range(42, 30, 8, visibleFirst, visibleCount);
    check(visibleFirst == 30 && visibleCount == 8,
          "32-plus partition pages show bounded rows without dropping the total");
    storage::disk_manager_visible_range(128, 120, 16, visibleFirst, visibleCount);
    check(visibleFirst == 120 && visibleCount == 8,
          "maximum parser partition count remains navigable at the final page");

    storage::PartitionEntry guidBefore = {};
    guidBefore.isGpt = true;
    guidBefore.uniqueGuid[0] = 0x42;
    guidBefore.startLba = 100;
    guidBefore.endLba = 199;
    storage::PartitionEntry guidAfter = guidBefore;
    guidAfter.startLba = 120;
    guidAfter.endLba = 219;
    check(storage::disk_manager_same_partition(guidBefore, guidAfter),
          "GPT selection follows its unique GUID across a moved table row");
    guidAfter.uniqueGuid[0] = 0x43;
    check(!storage::disk_manager_same_partition(guidBefore, guidAfter),
          "GPT selection clears when the unique GUID changes");
    storage::PartitionEntry mbrBefore = {};
    mbrBefore.mbrType = 0x83;
    mbrBefore.startLba = 8;
    mbrBefore.endLba = 17;
    storage::PartitionEntry mbrAfter = mbrBefore;
    check(storage::disk_manager_same_partition(mbrBefore, mbrAfter),
          "MBR selection matches validated location and type identity");
    mbrAfter.bootable = !mbrBefore.bootable;
    check(storage::disk_manager_same_partition(mbrBefore, mbrAfter),
          "MBR selection survives an active-flag change to the same location/type");
    mbrAfter = mbrBefore;
    ++mbrAfter.startLba;
    check(!storage::disk_manager_same_partition(mbrBefore, mbrAfter),
          "MBR selection clears when partition bounds change");
    mbrAfter = mbrBefore;
    mbrAfter.partitionNumber = 2;
    check(!storage::disk_manager_same_partition(mbrBefore, mbrAfter),
          "MBR selection clears when the primary table slot changes");

    storage::UnallocatedRegion regionBefore = {};
    regionBefore.startLba = 1000;
    regionBefore.endLba = 1999;
    storage::UnallocatedRegion regionAfter = regionBefore;
    check(storage::disk_manager_same_region(regionBefore, regionAfter),
          "unallocated-space selection follows exact LBA bounds on refresh");
    ++regionAfter.endLba;
    check(!storage::disk_manager_same_region(regionBefore, regionAfter),
          "unallocated-space selection clears when its bounds change");

    FakeDisk dm5IdentityDisk(512, 128);
    FakeDisk dm5UnrelatedDisk(512, 128);
    const uint8_t dm5IdentityIndex = register_fake(dm5IdentityDisk);
    storage::TargetIdentity oldIdentity = {};
    storage::TargetIdentity refreshedIdentity = {};
    storage::capture_target_identity(dm5IdentityIndex, oldIdentity);
    const uint8_t dm5UnrelatedIndex = register_fake(dm5UnrelatedDisk);
    storage::capture_target_identity(dm5IdentityIndex, refreshedIdentity);
    check(oldIdentity.registryGeneration != refreshedIdentity.registryGeneration &&
          oldIdentity.registrationId == refreshedIdentity.registrationId &&
          storage::disk_manager_same_disk_incarnation(oldIdentity, refreshedIdentity),
          "disk selection survives safe refresh after an unrelated registry change");
    check(unregister_fake(dm5IdentityIndex, dm5IdentityDisk),
          "selection fixture unregisters its original target");
    FakeDisk dm5SlotReplacement(512, 128);
    const uint8_t dm5ReplacementIndex = register_fake(dm5SlotReplacement);
    storage::TargetIdentity dm5ReplacementIdentity = {};
    storage::capture_target_identity(dm5ReplacementIndex, dm5ReplacementIdentity);
    check(dm5ReplacementIndex == dm5IdentityIndex &&
          !storage::disk_manager_same_disk_incarnation(oldIdentity,
                                                        dm5ReplacementIdentity),
          "slot reuse cannot retain stale disk selection");
    check(unregister_fake(dm5ReplacementIndex, dm5SlotReplacement) &&
          unregister_fake(dm5UnrelatedIndex, dm5UnrelatedDisk),
          "identity fixtures release all registered devices");

    FakeDisk unreadable(512, 128);
    unreadable.failReads = true;
    model = parse_fixture(unreadable, parsed);
    check(!parsed && model.state == storage::DISK_STATE_UNREADABLE,
          "sector-zero read failure classified unreadable");

    FakeDisk unreadableRawProbe(512, 128);
    unreadableRawProbe.failLba = 1;
    model = parse_fixture(unreadableRawProbe, parsed);
    check(parsed && model.state == storage::DISK_STATE_UNREADABLE &&
          model.error == storage::PARTITION_ERROR_READ_FAILED,
          "failed bounded raw probe is unreadable rather than invalid or raw");

    FakeDisk smallBuffer(4096, 32);
    uint8_t guarded[520];
    std::memset(guarded, 0xA5, sizeof(guarded));
    uint8_t index = register_fake(smallBuffer);
    const block::Status shortRead = storage::read_logical_sector(index, 0, guarded + 4, 512);
    unregister_fake(index, smallBuffer);
    check(shortRead == block::BLOCK_ERR_INVALID && guarded[0] == 0xA5 &&
          guarded[3] == 0xA5 && guarded[516] == 0xA5 && guarded[519] == 0xA5,
          "geometry-safe helper rejects a short 4Kn buffer before dispatch");

    FakeDisk constrained(512, 128);
    index = register_fake(constrained, true, false, false, false, 4096, 4096);
    alignas(4096) uint8_t alignedTransfer[8192] = {};
    uint8_t unalignedTransfer[8193] = {};
    check(storage::read_logical_sector(index, 0, alignedTransfer,
                                       sizeof(alignedTransfer)) == block::BLOCK_OK,
          "aligned single-sector transfer respects declared DMA constraints");
    check(block::read_sectors(index, 0, 1, unalignedTransfer + 1) ==
              block::BLOCK_ERR_INVALID,
          "raw block I/O enforces declared DMA alignment");
    check(storage::read_sectors_safe(index, 0, 9, alignedTransfer,
                                     sizeof(alignedTransfer)) == block::BLOCK_ERR_UNSUPPORTED,
          "safe reads reject transfers above the declared transport limit");
    check(storage::write_sectors_safe(index, 0, 1, alignedTransfer,
                                      sizeof(alignedTransfer)) == block::BLOCK_OK &&
          constrained.writes == 1,
          "safe writes validate geometry, alignment, and buffer capacity");
    check(storage::write_sectors_safe(index, 0, 1, unalignedTransfer + 1,
                                      sizeof(unalignedTransfer) - 1) == block::BLOCK_ERR_INVALID,
          "safe writes reject misaligned DMA buffers");
    check(storage::write_sectors_safe(index, 0, 9, alignedTransfer,
                                      sizeof(alignedTransfer)) == block::BLOCK_ERR_UNSUPPORTED,
          "safe writes reject transfers above the declared transport limit");
    unregister_fake(index, constrained);

    FakeDisk operationDiagnostics(512, 128);
    index = register_fake(operationDiagnostics, true, true, true);
    block::OperationCounters countersBefore = {};
    block::operation_counters(countersBefore);
    uint8_t diagnosticSector[512] = {};
    check(block::read_sectors(index, 2, 1, diagnosticSector) == block::BLOCK_OK &&
          block::write_sectors(index, 3, 1, diagnosticSector) == block::BLOCK_OK,
          "block diagnostic fixture completes one read and one write callback");
    block::OperationDiagnostic operationDiagnostic = {};
    const bool haveWriteDiagnostic =
        block::last_operation_diagnostic(operationDiagnostic);
    block::OperationCounters countersAfter = {};
    block::operation_counters(countersAfter);
    check(haveWriteDiagnostic && operationDiagnostic.deviceRegistered &&
          operationDiagnostic.callbackInvoked && operationDiagnostic.globalIndex == index &&
          operationDiagnostic.driverIndex == operationDiagnostics.driverId &&
          operationDiagnostic.registrationId == operationDiagnostics.registrationId &&
          operationDiagnostic.transport == block::BDEV_ATA_PIO &&
          operationDiagnostic.logicalSectorSize == 512 &&
          operationDiagnostic.requestedLba == 3 &&
          operationDiagnostic.requestedSectors == 1 &&
          operationDiagnostic.operation == block::OPERATION_WRITE &&
          operationDiagnostic.status == block::BLOCK_OK &&
          countersAfter.readOperations - countersBefore.readOperations == 1 &&
          countersAfter.writeOperations - countersBefore.writeOperations == 1 &&
          countersAfter.sectorsWritten - countersBefore.sectorsWritten == 1,
          "block diagnostic retains device identity, request, status, and bounded operation counters");
    operationDiagnostics.failWriteAtCall1 = operationDiagnostics.writeAttempts + 1;
    check(block::write_sectors(index, 4, 1, diagnosticSector) == block::BLOCK_ERR_IO &&
          block::last_operation_diagnostic(operationDiagnostic) &&
          operationDiagnostic.callbackInvoked &&
          operationDiagnostic.operation == block::OPERATION_WRITE &&
          operationDiagnostic.requestedLba == 4 &&
          operationDiagnostic.status == block::BLOCK_ERR_IO,
          "failed block callback retains its raw status and exact request");
    (void)block::flush_with_result(index);
    block::operation_counters(countersAfter);
    check(countersAfter.flushAttempts - countersBefore.flushAttempts == 1 &&
          countersAfter.writeOperations - countersBefore.writeOperations == 2 &&
          countersAfter.sectorsWritten - countersBefore.sectorsWritten == 1,
          "block counters distinguish callback attempts, successful sectors, and flush attempts");
    unregister_fake(index, operationDiagnostics);

    FakeDisk readOnly(512, 128);
    index = register_fake(readOnly);
    storage::DeviceCapabilities capabilities;
    check(storage::query_device_capabilities(index, capabilities) &&
          capabilities.readable && !capabilities.writable &&
          capabilities.logicalSectorSize == 512 && capabilities.totalCapacityBytes == 65536,
          "capability query reports read-only device geometry and capacity");
    storage::TargetIdentity snapshot;
    check(storage::capture_target_identity(index, snapshot) &&
          storage::revalidate_target_identity(snapshot) == storage::TARGET_VALID,
          "target identity captures and revalidates while registry is stable");
    storage::SafetyRequest request = {};
    request.requireWritable = true;
    request.requireDurableWrites = false;
    request.requireKnownPartitionState = false;
    request.allowNotInitialized = true;
    storage::SafetyValidation validation;
    check(!storage::validate_destructive_target(snapshot, request, validation) &&
          (validation.issues & storage::SAFETY_ISSUE_READ_ONLY) != 0,
          "safety validator rejects a read-only device");

    FakeDisk extra(512, 128);
    const uint8_t extraIndex = register_fake(extra);
    check(storage::revalidate_target_identity(snapshot) == storage::TARGET_REGISTRY_CHANGED,
          "registry generation invalidates a previously captured target");
    unregister_fake(extraIndex, extra);
    unregister_fake(index, readOnly);

    FakeDisk missingSerial(512, 4096);
    index = register_fake(missingSerial, true, true, true);
    block::BlockDevice* missingSerialDevice = const_cast<block::BlockDevice*>(
        block::get_device(index));
    if (missingSerialDevice) missingSerialDevice->serial[0] = '\0';
    storage::TargetIdentity uncertainTarget = {};
    storage::DeviceCapabilities uncertainCapabilities = {};
    const bool uncertainCaptured = storage::capture_target_identity(
        index, uncertainTarget);
    const bool uncertainCapabilitiesRead = storage::query_device_capabilities(
        index, uncertainCapabilities);
    storage::InitializeTargetValidation uncertainInitialization = {};
    const uint32_t uncertainWritesBefore = missingSerial.writeAttempts;
    const uint32_t uncertainFlushesBefore = missingSerial.flushes;
    const storage::InitializeDiskStatus uncertainInitializationStatus =
        storage::probe_initialize_target(uncertainTarget,
            storage::PARTITION_SCHEME_GPT, uncertainInitialization);
    request.requireWritable = true;
    request.requireDurableWrites = false;
    request.requireKnownPartitionState = false;
    request.allowNotInitialized = true;
    check(uncertainCaptured && uncertainCapabilitiesRead &&
          uncertainCapabilities.identityConfidence ==
              storage::IDENTITY_CONFIDENCE_UNCERTAIN &&
          uncertainInitializationStatus ==
              storage::INITIALIZE_DISK_IDENTITY_UNCERTAIN &&
          !storage::validate_destructive_target(uncertainTarget, request,
                                                 validation) &&
          (validation.issues & storage::SAFETY_ISSUE_IDENTITY_UNCERTAIN) != 0 &&
          missingSerial.writeAttempts == uncertainWritesBefore &&
          missingSerial.flushes == uncertainFlushesBefore,
          "missing media serial remains inspectable but blocks destructive preflight without writes or flushes");
    unregister_fake(index, missingSerial);

    FakeDisk rootDevice(512, 128);
    set_mbr_signature(rootDevice);
    index = register_fake(rootDevice, true, true, true);
    check(storage::capture_target_identity(index, snapshot), "root test target captured");
    vfs::test_set_mount(0, true, index, "/");
    storage::MountProtection mount = storage::query_mount_protection(snapshot);
    check(mount.safety == storage::DEVICE_ROOT_BACKING && !mount.partitionIdentityKnown,
          "root mount protects the whole backing block device");
    request.requireWritable = true;
    request.requireDurableWrites = true;
    request.requireKnownPartitionState = true;
    request.allowNotInitialized = true;
    check(!storage::validate_destructive_target(snapshot, request, validation) &&
          (validation.issues & storage::SAFETY_ISSUE_ROOT_BACKING) != 0,
          "destructive validator rejects the root backing device");
    vfs::test_clear_mounts();
    vfs::test_set_mount(1, true, index, "/data");
    check(storage::query_mount_protection(snapshot).safety == storage::DEVICE_MOUNTED,
          "active non-root mount protects the whole backing device");
    vfs::test_clear_mounts();
    unregister_fake(index, rootDevice);

    FakeDisk flushDevice(512, 128);
    index = register_fake(flushDevice, true, true, true);
    block::FlushReport flush = block::flush_with_result(index);
    check(flush.outcome == block::FLUSH_OUTCOME_SUPPORTED_SUCCEEDED &&
          flush.semanticsKnown && flush.status == block::BLOCK_OK,
          "supported flush reports success and known semantics");
    flushDevice.failFlush = true;
    flush = block::flush_with_result(index);
    check(flush.outcome == block::FLUSH_OUTCOME_FAILED &&
          flush.status == block::BLOCK_ERR_IO,
          "failed flush is distinguishable from unsupported flush");
    flushDevice.failFlush = false;
    flushDevice.failFlushAtCall = flushDevice.flushes + 1;
    flushDevice.failFlushStatus = block::BLOCK_ERR_TIMEOUT;
    flush = block::flush_with_result(index);
    check(flush.outcome == block::FLUSH_OUTCOME_FAILED &&
          flush.status == block::BLOCK_ERR_TIMEOUT,
          "transport flush timeout is preserved as a distinct status");
    unregister_fake(index, flushDevice);

    FakeDisk unknownFlushSemantics(512, 128);
    index = register_fake(unknownFlushSemantics, true, true, false);
    storage::DeviceCapabilities mismatchCapabilities;
    flush = block::flush_with_result(index);
    check(storage::query_device_capabilities(index, mismatchCapabilities) &&
          mismatchCapabilities.flushSupported &&
          mismatchCapabilities.persistence == storage::PERSISTENCE_UNKNOWN &&
          flush.outcome == block::FLUSH_OUTCOME_SUPPORTED_SUCCEEDED &&
          !flush.semanticsKnown,
          "a working callback without trusted semantics stays durability-unknown");
    unregister_fake(index, unknownFlushSemantics);
    FakeDisk staleFlushCapability(512, 128);
    index = register_fake(staleFlushCapability, true, false, true);
    flush = block::flush_with_result(index);
    check(storage::query_device_capabilities(index, mismatchCapabilities) &&
          !mismatchCapabilities.flushSupported &&
          mismatchCapabilities.persistence == storage::PERSISTENCE_UNKNOWN &&
          flush.outcome == block::FLUSH_OUTCOME_UNSUPPORTED_UNKNOWN,
          "flush semantics metadata without a callback cannot claim flush support");
    unregister_fake(index, staleFlushCapability);
    FakeDisk contradictoryDurability(512, 128);
    index = register_fake(contradictoryDurability, true, true, true, true);
    flush = block::flush_with_result(index);
    check(storage::query_device_capabilities(index, mismatchCapabilities) &&
          mismatchCapabilities.persistence == storage::PERSISTENCE_UNKNOWN &&
          flush.outcome == block::FLUSH_OUTCOME_SUPPORTED_SUCCEEDED &&
          !flush.semanticsKnown,
          "durable-write and explicit-flush metadata cannot contradict each other into eligibility");
    unregister_fake(index, contradictoryDurability);

    FakeDisk defaultNvmeFallback(512, 4096);
    index = register_fake(defaultNvmeFallback, false, false, false, false, 0, 0,
        block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT, block::BDEV_NVME);
    block::BlockDevice defaultNvmeDescriptor = {};
    storage::TargetIdentity defaultNvmeIdentity = {};
    storage::DeviceCapabilities defaultNvmeCapabilities = {};
    storage::InitializeTargetValidation defaultNvmeInitializeValidation = {};
    storage::SafetyRequest defaultNvmeSafetyRequest = {};
    defaultNvmeSafetyRequest.requireWritable = true;
    defaultNvmeSafetyRequest.requireDurableWrites = true;
    defaultNvmeSafetyRequest.requireKnownPartitionState = true;
    defaultNvmeSafetyRequest.allowNotInitialized = true;
    storage::SafetyValidation defaultNvmeSafetyValidation = {};
    const bool defaultNvmeReadOnlyFallback =
        block::copy_device(index, defaultNvmeDescriptor) &&
        defaultNvmeDescriptor.type == block::BDEV_NVME &&
        defaultNvmeDescriptor.readFn && !defaultNvmeDescriptor.writeFn &&
        !defaultNvmeDescriptor.flushFn &&
        !defaultNvmeDescriptor.flushSemanticsKnown &&
        storage::capture_target_identity(index, defaultNvmeIdentity) &&
        storage::query_device_capabilities(index, defaultNvmeCapabilities) &&
        defaultNvmeCapabilities.readable && !defaultNvmeCapabilities.writable &&
        defaultNvmeCapabilities.persistence == storage::PERSISTENCE_UNKNOWN &&
        !storage::validate_destructive_target(defaultNvmeIdentity,
            defaultNvmeSafetyRequest, defaultNvmeSafetyValidation) &&
        (defaultNvmeSafetyValidation.issues & storage::SAFETY_ISSUE_READ_ONLY) != 0 &&
        storage::probe_initialize_target(defaultNvmeIdentity,
            storage::PARTITION_SCHEME_GPT, defaultNvmeInitializeValidation) ==
            storage::INITIALIZE_DISK_READ_ONLY;
    check(defaultNvmeReadOnlyFallback,
          "NVMe with no proven write or Flush callbacks remains read-only and is rejected by destructive preflight");
    unregister_fake(index, defaultNvmeFallback);

    FakeDisk nvmeNoFlush(512, 4096);
    index = register_fake(nvmeNoFlush, true, false, false, false, 0, 0,
        block::BOOT_PROVENANCE_DEFINITELY_NOT_BOOT, block::BDEV_NVME);
    storage::TargetIdentity nvmeNoFlushIdentity;
    storage::capture_target_identity(index, nvmeNoFlushIdentity);
    storage::InitializeTargetValidation nvmeNoFlushValidation;
    flush = block::flush_with_result(index);
    check(flush.outcome == block::FLUSH_OUTCOME_UNSUPPORTED_UNKNOWN &&
          storage::query_device_capabilities(index, mismatchCapabilities) &&
          mismatchCapabilities.persistence == storage::PERSISTENCE_UNKNOWN &&
          storage::probe_initialize_target(nvmeNoFlushIdentity,
              storage::PARTITION_SCHEME_GPT, nvmeNoFlushValidation) ==
              storage::INITIALIZE_DISK_DURABILITY_UNKNOWN,
          "NVMe without a proven Flush command remains blocked by the common preflight engine");
    unregister_fake(index, nvmeNoFlush);

    FakeDisk noFlush(512, 128);
    index = register_fake(noFlush, true);
    flush = block::flush_with_result(index);
    check(flush.outcome == block::FLUSH_OUTCOME_UNSUPPORTED_UNKNOWN &&
          block::flush(index) == block::BLOCK_ERR_UNSUPPORTED,
          "missing flush callback is reported unsupported and unknown");
    storage::DeviceCapabilities noFlushCapabilities;
    storage::TargetIdentity noFlushTarget;
    storage::SafetyRequest durableRequest = {};
    durableRequest.requireWritable = true;
    durableRequest.requireDurableWrites = true;
    durableRequest.requireKnownPartitionState = true;
    durableRequest.allowNotInitialized = true;
    storage::SafetyValidation noFlushValidation;
    check(storage::query_device_capabilities(index, noFlushCapabilities) &&
          noFlushCapabilities.persistence == storage::PERSISTENCE_UNKNOWN &&
          storage::capture_target_identity(index, noFlushTarget) &&
          !storage::validate_destructive_target(noFlushTarget, durableRequest,
                                                noFlushValidation) &&
          (noFlushValidation.issues & storage::SAFETY_ISSUE_DURABILITY_UNKNOWN) != 0,
          "destructive preflight rejects a writable transport with unknown durability");
    unregister_fake(index, noFlush);

    FakeDisk synchronous(512, 128);
    index = register_fake(synchronous, true, false, false, true);
    flush = block::flush_with_result(index);
    check(flush.outcome == block::FLUSH_OUTCOME_SYNCHRONOUS_DURABLE &&
          flush.semanticsKnown, "explicit synchronous durability is represented");
    unregister_fake(index, synchronous);

    check(storage::DEFAULT_INITIALIZE_SCHEME == storage::PARTITION_SCHEME_GPT,
          "GPT is the default initialization scheme presented by the model");

    AtaFlushFakeIo ataIo = {};
    ataIo.ioBase = ata::ATA_PRIMARY_IO;
    ataIo.statuses[0] = ata::ATA_SR_DRDY;
    ataIo.statuses[1] = ata::ATA_SR_DRDY;
    ataIo.statusCount = 2;
    ata::AtaFlushIoOps ataOps = {
        &ataIo, fake_ata_read8, fake_ata_write8, nullptr
    };
    check(ata::ata_flush_command_with_io(ataIo.ioBase, ata::ATA_PRIMARY_CTRL,
              true, true, true, ataOps, 4) == block::BLOCK_OK &&
          ataIo.writeCount == 2 && ataIo.writeValues[0] == 0xA0 &&
          ataIo.writeValues[1] == ata::ATA_CMD_CACHE_FLUSH_EXT,
          "ATA flush selects the device, issues FLUSH CACHE EXT, and waits for ready completion");
    ataIo = {};
    ataIo.ioBase = ata::ATA_PRIMARY_IO;
    ataIo.statuses[0] = ata::ATA_SR_DRDY;
    ataIo.statuses[1] = ata::ATA_SR_DRDY | ata::ATA_SR_ERR;
    ataIo.statusCount = 2;
    ataOps.context = &ataIo;
    check(ata::ata_flush_command_with_io(ataIo.ioBase, ata::ATA_PRIMARY_CTRL,
              false, true, false, ataOps, 4) == block::BLOCK_ERR_IO &&
          ataIo.writeValues[0] == 0xB0 &&
          ataIo.writeValues[1] == ata::ATA_CMD_CACHE_FLUSH,
          "ATA flush reports ERR after FLUSH CACHE and uses the supported opcode");
    ataIo = {};
    ataIo.ioBase = ata::ATA_PRIMARY_IO;
    ataIo.statuses[0] = ata::ATA_SR_BSY;
    ataIo.statusCount = 1;
    ataOps.context = &ataIo;
    check(ata::ata_flush_command_with_io(ataIo.ioBase, ata::ATA_PRIMARY_CTRL,
              true, true, false, ataOps, 3) == block::BLOCK_ERR_TIMEOUT &&
          ataIo.writeCount == 1,
          "ATA flush times out before issuing a command when the device is not ready");
    ataIo = {};
    ataIo.ioBase = ata::ATA_PRIMARY_IO;
    ataOps.context = &ataIo;
    check(ata::ata_flush_command_with_io(ataIo.ioBase, ata::ATA_PRIMARY_CTRL,
              true, false, false, ataOps, 3) == block::BLOCK_ERR_UNSUPPORTED &&
          ataIo.writeCount == 0,
          "ATA flush is unsupported when IDENTIFY advertises neither flush command");
    const ata::AtaFlushSupport flushCacheOnly =
        ata::ata_flush_support_from_identify_word83(0x5000u);
    const ata::AtaFlushSupport flushExtOnly =
        ata::ata_flush_support_from_identify_word83(0x6000u);
    const ata::AtaFlushSupport invalidWord83 =
        ata::ata_flush_support_from_identify_word83(0x9000u);
    check(flushCacheOnly.flushCache && !flushCacheOnly.flushCacheExt &&
          !flushExtOnly.flushCache && flushExtOnly.flushCacheExt &&
          !invalidWord83.flushCache && !invalidWord83.flushCacheExt,
          "ATA cache-flush support is accepted only from valid IDENTIFY word 83 bits");

    AtaPioFakeIo pioIo = {};
    pioIo.ioBase = ata::ATA_PRIMARY_IO;
    pioIo.statuses[0] = ata::ATA_SR_BSY;
    pioIo.statuses[1] = ata::ATA_SR_DRDY;
    pioIo.statuses[2] = ata::ATA_SR_DRQ;
    pioIo.statuses[3] = ata::ATA_SR_DRDY;
    pioIo.statusCount = 4;
    ata::AtaPioIoOps pioOps = fake_ata_pio_ops(pioIo);
    uint8_t pioWriteBuffer[512];
    std::memset(pioWriteBuffer, 0x5A, sizeof(pioWriteBuffer));
    ata::AtaIoDiagnostic pioDiagnostic = {};
    check(ata::ata_pio_transfer_sector_with_io(ata::ATA_PRIMARY_IO,
              ata::ATA_PRIMARY_CTRL, false, true, 512, 0x01234567u, true,
              pioWriteBuffer, pioOps, pioDiagnostic, 8) == block::BLOCK_OK &&
          pioIo.delayCount == 1 && pioIo.writtenWords == 256 &&
          pioIo.firstWrittenWord == 0x5A5Au &&
          pioDiagnostic.completedSectors == 1 &&
          pioDiagnostic.dataSectorsTransferred == 1 &&
          pioIo.writeCount == 6 && pioIo.writeValues[0] == 0xF1u &&
          pioIo.writeValues[1] == 1 && pioIo.writeValues[2] == 0x67 &&
          pioIo.writeValues[3] == 0x45 && pioIo.writeValues[4] == 0x23 &&
          pioIo.writeValues[5] == ata::ATA_CMD_WRITE_PIO,
          "ATA PIO waits through BSY, issues one LBA28 write sector, transfers 256 words, and confirms completion");

    pioIo = {};
    pioIo.ioBase = ata::ATA_PRIMARY_IO;
    pioIo.statuses[0] = ata::ATA_SR_DRDY;
    pioIo.statuses[1] = ata::ATA_SR_DRQ;
    pioIo.statuses[2] = ata::ATA_SR_DRDY;
    pioIo.statusCount = 3;
    pioOps = fake_ata_pio_ops(pioIo);
    pioDiagnostic = {};
    uint8_t pioReadBuffer[512] = {};
    check(ata::ata_pio_transfer_sector_with_io(ata::ATA_PRIMARY_IO,
              ata::ATA_PRIMARY_CTRL, true, true, 512, 7, false,
              pioReadBuffer, pioOps, pioDiagnostic, 8) == block::BLOCK_OK &&
          pioIo.readWords == 256 && pioDiagnostic.completedSectors == 1 &&
          pioReadBuffer[0] == 0xCD && pioReadBuffer[1] == 0xAB,
          "ATA PIO read consumes exactly one sector and records successful completion");

    pioIo = {};
    pioIo.ioBase = ata::ATA_PRIMARY_IO;
    pioIo.statuses[0] = ata::ATA_SR_DRDY;
    pioIo.statuses[1] = ata::ATA_SR_DRQ;
    pioIo.statuses[2] = ata::ATA_SR_DRDY;
    pioIo.statusCount = 3;
    pioOps = fake_ata_pio_ops(pioIo);
    pioDiagnostic = {};
    check(ata::ata_pio_transfer_sector_with_io(ata::ATA_PRIMARY_IO,
              ata::ATA_PRIMARY_CTRL, false, true, 512,
              0x010203040506ull, true, pioWriteBuffer, pioOps,
              pioDiagnostic, 8) == block::BLOCK_OK &&
          pioIo.writeCount == 10 && pioIo.writeValues[0] == 0x50u &&
          pioIo.writeValues[1] == 0 && pioIo.writeValues[2] == 0x03 &&
          pioIo.writeValues[3] == 0x02 && pioIo.writeValues[4] == 0x01 &&
          pioIo.writeValues[5] == 1 && pioIo.writeValues[6] == 0x06 &&
          pioIo.writeValues[7] == 0x05 && pioIo.writeValues[8] == 0x04 &&
          pioIo.writeValues[9] == ata::ATA_CMD_WRITE_PIO_EXT,
          "ATA PIO LBA48 writes high task-file bytes before one-sector low bytes");

    pioIo = {};
    pioIo.ioBase = ata::ATA_PRIMARY_IO;
    pioIo.statuses[0] = ata::ATA_SR_DRDY;
    pioIo.statuses[1] = ata::ATA_SR_DRDY | ata::ATA_SR_ERR;
    pioIo.statusCount = 2;
    pioIo.error = 0x04;
    pioOps = fake_ata_pio_ops(pioIo);
    pioDiagnostic = {};
    check(ata::ata_pio_transfer_sector_with_io(ata::ATA_PRIMARY_IO,
              ata::ATA_PRIMARY_CTRL, true, true, 512, 9, false,
              pioReadBuffer, pioOps, pioDiagnostic, 8) == block::BLOCK_ERR_IO &&
          pioDiagnostic.stage == ata::ATA_STAGE_WAIT_DRQ &&
          pioDiagnostic.statusRegister == (ata::ATA_SR_DRDY | ata::ATA_SR_ERR) &&
          pioDiagnostic.errorRegisterValid && pioDiagnostic.errorRegister == 0x04 &&
          pioIo.readWords == 0,
          "ATA PIO captures ERR and the error register before data transfer");

    pioIo = {};
    pioIo.ioBase = ata::ATA_PRIMARY_IO;
    pioIo.statuses[0] = ata::ATA_SR_DRDY;
    pioIo.statuses[1] = ata::ATA_SR_DRDY | ata::ATA_SR_DF;
    pioIo.statusCount = 2;
    pioIo.error = 0x40;
    pioOps = fake_ata_pio_ops(pioIo);
    pioDiagnostic = {};
    check(ata::ata_pio_transfer_sector_with_io(ata::ATA_PRIMARY_IO,
              ata::ATA_PRIMARY_CTRL, true, true, 512, 9, false,
              pioReadBuffer, pioOps, pioDiagnostic, 8) == block::BLOCK_ERR_IO &&
          pioDiagnostic.stage == ata::ATA_STAGE_WAIT_DRQ &&
          pioDiagnostic.statusRegister == (ata::ATA_SR_DRDY | ata::ATA_SR_DF) &&
          pioDiagnostic.errorRegisterValid && pioDiagnostic.errorRegister == 0x40 &&
          pioIo.readWords == 0,
          "ATA PIO distinguishes device fault and retains its error register");

    pioIo = {};
    pioIo.ioBase = ata::ATA_PRIMARY_IO;
    pioIo.statuses[0] = ata::ATA_SR_DRDY;
    pioIo.statuses[1] = ata::ATA_SR_DRDY;
    pioIo.statusCount = 2;
    pioOps = fake_ata_pio_ops(pioIo);
    pioDiagnostic = {};
    check(ata::ata_pio_transfer_sector_with_io(ata::ATA_PRIMARY_IO,
              ata::ATA_PRIMARY_CTRL, true, true, 512, 9, false,
              pioReadBuffer, pioOps, pioDiagnostic, 4) ==
                  block::BLOCK_ERR_NOT_READY &&
          pioDiagnostic.stage == ata::ATA_STAGE_WAIT_DRQ &&
          pioDiagnostic.statusRegister == ata::ATA_SR_DRDY,
          "ATA PIO retains a bounded not-ready result when DRQ never arrives");

    pioIo = {};
    pioIo.ioBase = ata::ATA_PRIMARY_IO;
    pioIo.statuses[0] = ata::ATA_SR_BSY;
    pioIo.statusCount = 1;
    pioOps = fake_ata_pio_ops(pioIo);
    pioDiagnostic = {};
    check(ata::ata_pio_transfer_sector_with_io(ata::ATA_PRIMARY_IO,
              ata::ATA_PRIMARY_CTRL, true, true, 512, 10, false,
              pioReadBuffer, pioOps, pioDiagnostic, 4) == block::BLOCK_ERR_TIMEOUT &&
          pioDiagnostic.stage == ata::ATA_STAGE_WAIT_READY &&
          pioDiagnostic.statusRegister == ata::ATA_SR_BSY,
          "ATA PIO readiness wait returns a bounded timeout with its last status");

    pioIo = {};
    pioIo.ioBase = ata::ATA_PRIMARY_IO;
    pioIo.statuses[0] = ata::ATA_SR_DRDY;
    pioIo.statuses[1] = ata::ATA_SR_DRQ;
    pioIo.statuses[2] = ata::ATA_SR_BSY;
    pioIo.statusCount = 3;
    pioOps = fake_ata_pio_ops(pioIo);
    pioDiagnostic = {};
    check(ata::ata_pio_transfer_sector_with_io(ata::ATA_PRIMARY_IO,
              ata::ATA_PRIMARY_CTRL, true, true, 512, 11, true,
              pioWriteBuffer, pioOps, pioDiagnostic, 4) == block::BLOCK_ERR_TIMEOUT &&
          pioDiagnostic.stage == ata::ATA_STAGE_WAIT_COMPLETION &&
          pioDiagnostic.completedSectors == 0 &&
          pioDiagnostic.dataSectorsTransferred == 1,
          "ATA PIO distinguishes a timeout after data transfer from completed write");

    pioIo = {};
    pioIo.ioBase = ata::ATA_PRIMARY_IO;
    pioIo.statuses[0] = ata::ATA_SR_DRDY;
    pioIo.statuses[1] = ata::ATA_SR_DRQ;
    pioIo.statuses[2] = ata::ATA_SR_BSY;
    pioIo.statusCount = 3;
    pioIo.completionReadyAfterTick = 600;
    pioOps = fake_ata_pio_ops(pioIo);
    pioOps.ticks = fake_ata_pio_ticks;
    pioDiagnostic = {};
    check(ata::ata_pio_transfer_sector_with_io(ata::ATA_PRIMARY_IO,
              ata::ATA_PRIMARY_CTRL, true, true, 512, 12, true,
              pioWriteBuffer, pioOps, pioDiagnostic, 4) == block::BLOCK_OK &&
          pioIo.tick >= pioIo.completionReadyAfterTick &&
          pioIo.tick < ata::ATA_COMMAND_TIMEOUT_TICKS &&
          pioDiagnostic.completedSectors == 1,
          "ATA PIO completion deadline tolerates device BSY beyond the former five-second limit");

    pioIo = {};
    pioIo.ioBase = ata::ATA_PRIMARY_IO;
    pioIo.statuses[0] = ata::ATA_SR_BSY;
    pioIo.statusCount = 1;
    pioOps = fake_ata_pio_ops(pioIo);
    pioOps.ticks = fake_ata_pio_ticks;
    pioDiagnostic = {};
    check(ata::ata_pio_transfer_sector_with_io(ata::ATA_PRIMARY_IO,
              ata::ATA_PRIMARY_CTRL, true, true, 512, 13, false,
              pioReadBuffer, pioOps, pioDiagnostic, 4) == block::BLOCK_ERR_TIMEOUT &&
          pioIo.tick >= ata::ATA_COMMAND_TIMEOUT_TICKS &&
          pioIo.tick < ata::ATA_COMMAND_TIMEOUT_TICKS + 10u &&
          pioDiagnostic.stage == ata::ATA_STAGE_WAIT_READY &&
          pioDiagnostic.statusRegister == ata::ATA_SR_BSY,
          "ATA PIO still times out deterministically at the bounded command deadline");

    AtaFlushFakeIo slowFlushIo = {};
    slowFlushIo.ioBase = ata::ATA_PRIMARY_IO;
    slowFlushIo.statuses[0] = ata::ATA_SR_DRDY;
    slowFlushIo.statuses[1] = ata::ATA_SR_BSY;
    slowFlushIo.statusCount = 2;
    ata::AtaFlushIoOps slowFlushOps = {
        &slowFlushIo, fake_ata_read8, fake_ata_write8, fake_ata_flush_ticks
    };
    ata::AtaIoDiagnostic slowFlushDiagnostic = {};
    check(ata::ata_flush_command_with_io(ata::ATA_PRIMARY_IO,
              ata::ATA_PRIMARY_CTRL, true, true, true, slowFlushOps, 4,
              &slowFlushDiagnostic) == block::BLOCK_ERR_TIMEOUT &&
          slowFlushIo.tick >= ata::ATA_FLUSH_TIMEOUT_TICKS &&
          slowFlushIo.tick < ata::ATA_FLUSH_TIMEOUT_TICKS + 10u &&
          slowFlushDiagnostic.stage == ata::ATA_STAGE_FLUSH_WAIT_COMPLETION &&
          slowFlushDiagnostic.statusRegister == ata::ATA_SR_BSY,
          "ATA cache flush has its own longer bounded completion deadline");

    FakeDisk synchronousInitialize(512, 4096);
    index = register_fake(synchronousInitialize, true, false, false, true);
    storage::InitializeDiskRequest initializeRequest = {};
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    storage::InitializeDiskPlan initializePlan;
    storage::InitializeDiskResult initializeResult;
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
          storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_SUCCESS &&
          initializeResult.flushOutcome == block::FLUSH_OUTCOME_SYNCHRONOUS_DURABLE &&
          synchronousInitialize.flushes == 0,
          "GPT initialization accepts only an explicitly synchronous-durable write model");
    unregister_fake(index, synchronousInitialize);

    FakeDisk initializeGpt512(512, 4096);
    index = register_fake(initializeGpt512, true, true, true);
    initializeRequest = make_initialize_request(
        index, storage::PARTITION_SCHEME_GPT);
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
          initializePlan.confirmationReady && storage::storage_operation_active(),
          "GPT 512-byte raw disk reaches confirmation while holding the operation lease");
    check(storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_SUCCESS &&
          initializeResult.finalDetectedState == storage::DISK_STATE_VALID_GPT &&
          initializeResult.verificationPassed &&
          initializeResult.flushOutcome == block::FLUSH_OUTCOME_SUPPORTED_SUCCEEDED &&
          initializeResult.writeStagesCompleted ==
              (storage::INITIALIZE_WRITE_BACKUP_ARRAY |
               storage::INITIALIZE_WRITE_BACKUP_HEADER |
               storage::INITIALIZE_WRITE_PRIMARY_ARRAY |
               storage::INITIALIZE_WRITE_PRIMARY_HEADER |
               storage::INITIALIZE_WRITE_PROTECTIVE_MBR) &&
          !storage::storage_operation_active(),
          "GPT 512-byte initialization writes, flushes, verifies, rescans, and releases the lease");
    check(verify_gpt_bytes(initializeGpt512, initializePlan),
          "GPT 512-byte bytes have valid PMBR, primary/backup geometry, empty arrays, and CRCs");
    check((initializePlan.diskGuid[7] & 0xF0) == 0x40 &&
          (initializePlan.diskGuid[8] & 0xC0) == 0x80,
          "injected GPT GUID is emitted with UUID version and variant bits");
    check(storage::parse_partition_table(index, model) &&
          model.state == storage::DISK_STATE_VALID_GPT &&
          model.primaryGptValid && model.backupGptValid && model.gptCopiesAgree &&
          model.partitionCount == 0 &&
          std::memcmp(model.primaryDiskGuid, initializePlan.diskGuid, 16) == 0 &&
          std::memcmp(model.backupDiskGuid, initializePlan.diskGuid, 16) == 0,
          "normal parser confirms both GPT copies and zero used entries after rescan");
    unregister_fake(index, initializeGpt512);

    FakeDisk initializeGpt4Kn(4096, 1024);
    index = register_fake(initializeGpt4Kn, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
          initializePlan.entryArraySectors == 4 &&
          initializePlan.firstUsableLba == 256,
          "GPT 4096-byte layout uses four array sectors and 1 MiB usable alignment");
    check(storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_SUCCESS &&
          initializeResult.finalDetectedState == storage::DISK_STATE_VALID_GPT &&
          verify_gpt_bytes(initializeGpt4Kn, initializePlan),
          "GPT initialization and independent byte checks pass on 4096-byte logical sectors");
    unregister_fake(index, initializeGpt4Kn);

    FakeDisk initializeMbr512(512, 128);
    index = register_fake(initializeMbr512, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_MBR);
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
          storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_SUCCESS &&
          initializeResult.finalDetectedState == storage::DISK_STATE_VALID_MBR &&
          initializeResult.writeStagesCompleted == storage::INITIALIZE_WRITE_MBR,
          "MBR initializes a 512-byte raw disk as an empty valid MBR");
    check(initializeMbr512.bytes[510] == 0x55 && initializeMbr512.bytes[511] == 0xAA &&
          read_u32(initializeMbr512.bytes.data() + 440) == 0xA1B2C3D4u &&
          std::all_of(initializeMbr512.bytes.begin(), initializeMbr512.bytes.begin() + 440,
                      [](uint8_t byte) { return byte == 0; }) &&
          std::all_of(initializeMbr512.bytes.begin() + 446,
                      initializeMbr512.bytes.begin() + 510,
                      [](uint8_t byte) { return byte == 0; }) &&
          storage::parse_partition_table(index, model) &&
          model.state == storage::DISK_STATE_VALID_MBR &&
          model.partitionCount == 0 && model.mbrDiskSignature == 0xA1B2C3D4u,
          "MBR signature, zero entries, and expected disk signature are verified by parser");
    unregister_fake(index, initializeMbr512);

    FakeDisk initializeMbr4Kn(4096, 64);
    index = register_fake(initializeMbr4Kn, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_MBR);
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
          storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_SUCCESS &&
          initializeResult.finalDetectedState == storage::DISK_STATE_VALID_MBR &&
          initializeMbr4Kn.bytes[510] == 0x55 && initializeMbr4Kn.bytes[511] == 0xAA &&
          initializeMbr4Kn.bytes[4094] == 0 && initializeMbr4Kn.bytes[4095] == 0 &&
          std::all_of(initializeMbr4Kn.bytes.begin() + 512,
              initializeMbr4Kn.bytes.begin() + 4096,
              [](uint8_t byte) { return byte == 0; }),
          "4Kn MBR initializes the full LBA0 while keeping the signature at bytes 510–511");
    unregister_fake(index, initializeMbr4Kn);

    FakeDisk existingMbr(512, 128);
    set_mbr_signature(existingMbr);
    check(probe_fake_initialize(existingMbr, storage::PARTITION_SCHEME_GPT) ==
              storage::INITIALIZE_DISK_NOT_RAW,
          "initialization refuses an existing valid MBR");
    FakeDisk existingGpt(512, 4096);
    build_gpt(existingGpt);
    check(probe_fake_initialize(existingGpt, storage::PARTITION_SCHEME_MBR) ==
              storage::INITIALIZE_DISK_NOT_RAW,
          "initialization refuses an existing valid GPT");
    FakeDisk degradedGpt(512, 4096);
    build_gpt(degradedGpt, GptFixture::PrimaryHeaderCrcBad);
    check(probe_fake_initialize(degradedGpt, storage::PARTITION_SCHEME_GPT) ==
              storage::INITIALIZE_DISK_NOT_RAW,
          "initialization refuses a degraded GPT");
    FakeDisk invalidMbr(512, 128);
    set_mbr_signature(invalidMbr);
    set_mbr_partition(invalidMbr, 0, 0x7F, 0x83, 8, 10);
    check(probe_fake_initialize(invalidMbr, storage::PARTITION_SCHEME_GPT) ==
              storage::INITIALIZE_DISK_NOT_RAW,
          "initialization refuses an invalid partition table");
    FakeDisk corruptGptInit(512, 4096);
    build_gpt(corruptGptInit, GptFixture::BothArrayCrcBad);
    check(probe_fake_initialize(corruptGptInit,
                                storage::PARTITION_SCHEME_GPT) ==
              storage::INITIALIZE_DISK_NOT_RAW,
          "initialization refuses a GPT with corrupt primary and backup arrays");
    FakeDisk unsupportedMbrInit(512, 128);
    set_mbr_signature(unsupportedMbrInit);
    set_mbr_partition(unsupportedMbrInit, 0, 0, 0x0F, 8, 100);
    check(probe_fake_initialize(unsupportedMbrInit,
                                storage::PARTITION_SCHEME_GPT) ==
              storage::INITIALIZE_DISK_NOT_RAW,
          "initialization refuses an unsupported extended-partition scheme");
    FakeDisk unreadableInit(512, 128);
    unreadableInit.failReads = true;
    check(probe_fake_initialize(unreadableInit, storage::PARTITION_SCHEME_GPT) ==
              storage::INITIALIZE_DISK_READ_UNAVAILABLE,
          "initialization refuses unreadable media");
    {
        FakeDisk preflightReadFailure(512, 128);
        const uint8_t readFailureIndex =
            register_fake(preflightReadFailure, true, true, true);
        preflightReadFailure.failReads = true;
        storage::InitializeDiskRequest readFailureRequest =
            make_initialize_request(readFailureIndex,
                                    storage::PARTITION_SCHEME_GPT);
        storage::InitializeDiskPlan readFailurePlan = {};
        storage::InitializeDiskResult readFailureResult = {};
        check(storage::prepare_initialize_disk(readFailureRequest,
                  readFailurePlan, readFailureResult) ==
                  storage::INITIALIZE_DISK_READ_UNAVAILABLE &&
              readFailureResult.failedBeforeWrite &&
              readFailureResult.failureOutcome ==
                  storage::INITIALIZE_OUTCOME_FAILED_BEFORE_WRITE &&
              readFailureResult.firstFailedStage ==
                  storage::INITIALIZE_STAGE_PREFLIGHT &&
              readFailureResult.failedOperation ==
                  storage::INITIALIZE_OPERATION_READ &&
              readFailureResult.blockStatusValid &&
              readFailureResult.blockStatus == block::BLOCK_ERR_IO &&
              readFailureResult.writesCompleted == 0 &&
              !readFailureResult.flushAttempted &&
              !readFailureResult.rollbackAttempted &&
              preflightReadFailure.writeAttempts == 0,
              "preflight read failure retains the callback status and reports zero writes without flush or rollback");
        unregister_fake(readFailureIndex, preflightReadFailure);
    }
    {
        FakeDisk snapshotReadFailure(512, 4096);
        const uint8_t readFailureIndex =
            register_fake(snapshotReadFailure, true, true, true);
        snapshotReadFailure.failReadAtCall = 21;
        storage::InitializeDiskRequest readFailureRequest =
            make_initialize_request(readFailureIndex,
                                    storage::PARTITION_SCHEME_GPT);
        storage::InitializeDiskPlan readFailurePlan = {};
        storage::InitializeDiskResult readFailureResult = {};
        const storage::InitializeDiskStatus snapshotReadStatus =
            storage::prepare_initialize_disk(readFailureRequest,
                  readFailurePlan, readFailureResult);
        check(snapshotReadStatus ==
                  storage::INITIALIZE_DISK_READ_UNAVAILABLE &&
              readFailureResult.failedBeforeWrite &&
              readFailureResult.firstFailedStage ==
                  storage::INITIALIZE_STAGE_SNAPSHOT &&
              readFailureResult.failedOperation ==
                  storage::INITIALIZE_OPERATION_READ &&
              readFailureResult.blockStatusValid &&
              readFailureResult.blockStatus == block::BLOCK_ERR_IO &&
              readFailureResult.writesCompleted == 0 &&
              !readFailureResult.flushAttempted &&
              !readFailureResult.rollbackAttempted &&
              snapshotReadFailure.writeAttempts == 0,
              "metadata snapshot read failure retains its stage and raw status without claiming rollback");
        unregister_fake(readFailureIndex, snapshotReadFailure);
    }
    FakeDisk readOnlyInit(512, 128);
    check(probe_fake_initialize(readOnlyInit, storage::PARTITION_SCHEME_GPT,
                                false) == storage::INITIALIZE_DISK_READ_ONLY,
          "initialization refuses a read-only target");
    FakeDisk shortTransferInit(512, 128);
    index = register_fake(shortTransferInit, true, true, true, false, 0, 256);
    storage::TargetIdentity shortTransferIdentity;
    storage::InitializeTargetValidation shortTransferValidation;
    storage::capture_target_identity(index, shortTransferIdentity);
    check(storage::probe_initialize_target(shortTransferIdentity,
                                          storage::PARTITION_SCHEME_GPT,
                                          shortTransferValidation) ==
              storage::INITIALIZE_DISK_WRITE_UNAVAILABLE,
          "initialization rejects a transport that cannot write one logical sector");
    unregister_fake(index, shortTransferInit);
    FakeDisk mountedInit(512, 128);
    index = register_fake(mountedInit, true, true, true);
    storage::capture_target_identity(index, snapshot);
    vfs::test_set_mount(2, true, index, "/data");
    storage::InitializeTargetValidation initializeValidation;
    check(storage::probe_initialize_target(snapshot, storage::PARTITION_SCHEME_GPT,
                                           initializeValidation) ==
              storage::INITIALIZE_DISK_MOUNTED,
          "initialization refuses a mounted target");
    vfs::test_clear_mounts();
    vfs::test_set_mount(3, true, index, "/");
    check(storage::probe_initialize_target(snapshot, storage::PARTITION_SCHEME_GPT,
                                           initializeValidation) ==
              storage::INITIALIZE_DISK_ROOT_BACKING,
          "initialization refuses the root backing device");
    vfs::test_clear_mounts();
    unregister_fake(index, mountedInit);
    FakeDisk bootInit(512, 128);
    check(probe_fake_initialize(bootInit, storage::PARTITION_SCHEME_GPT, true,
                                true, true,
                                block::BOOT_PROVENANCE_BOOT_BACKING) ==
              storage::INITIALIZE_DISK_BOOT_BACKING,
          "initialization refuses a target explicitly marked as boot backing");
    FakeDisk unknownBootInit(512, 128);
    check(probe_fake_initialize(unknownBootInit, storage::PARTITION_SCHEME_GPT,
                                true, true, true,
                                block::BOOT_PROVENANCE_UNKNOWN) ==
              storage::INITIALIZE_DISK_BOOT_IDENTITY_UNKNOWN,
          "initialization refuses unknown firmware boot-device identity");
    guideXOS::BootSourceDescriptor nvmeBootPath = make_boot_source(true, 1);
    check(storage::set_boot_source_descriptor(&nvmeBootPath),
          "valid bounded UEFI NVMe device path is accepted");
    FakeDisk nvmeBootDisk(512, 128);
    const uint8_t nvmeBootIndex = register_fake(nvmeBootDisk, true, true, true,
        false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN, block::BDEV_NVME,
        true, 0, 0, 5, 0, false, 0, 0, 1);
    storage::TargetIdentity nvmeBootIdentity;
    storage::capture_target_identity(nvmeBootIndex, nvmeBootIdentity);
    check(storage::query_boot_protection(nvmeBootIdentity).safety ==
              storage::BOOT_DEVICE_IS_TARGET,
          "matching controller and namespace protect the whole boot disk despite a partition node");

    FakeDisk nvmeOtherNamespace(512, 128);
    const uint8_t nvmeOtherIndex = register_fake(nvmeOtherNamespace, true,
        true, true, false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN,
        block::BDEV_NVME, true, 0, 0, 5, 0, false, 0, 0, 2);
    storage::TargetIdentity nvmeOtherIdentity;
    storage::capture_target_identity(nvmeOtherIndex, nvmeOtherIdentity);
    check(storage::query_boot_protection(nvmeOtherIdentity).safety ==
              storage::BOOT_DEVICE_DEFINITELY_NOT_TARGET,
          "same NVMe controller with a different namespace is definitely not the boot namespace");

    FakeDisk sameCapacityOtherPci(512, 128);
    const uint8_t otherPciIndex = register_fake(sameCapacityOtherPci, true,
        true, true, false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN,
        block::BDEV_NVME, true, 0, 0, 6, 0, false, 0, 0, 1);
    storage::TargetIdentity otherPciIdentity;
    storage::capture_target_identity(otherPciIndex, otherPciIdentity);
    check(storage::query_boot_protection(otherPciIdentity).safety ==
              storage::BOOT_DEVICE_DEFINITELY_NOT_TARGET,
          "same-capacity device at a different PCI BDF is definitely not boot backing");

    guideXOS::BootSourceDescriptor atapiBootPath =
        make_boot_source(false, 0, 1, 1);
    check(storage::set_boot_source_descriptor(&atapiBootPath),
          "valid UEFI ATAPI path is accepted for ATA target matching");
    FakeDisk ataBootDisk(512, 128);
    const uint8_t ataBootIndex = register_fake(ataBootDisk, true, true, true,
        false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN, block::BDEV_ATA_PIO,
        true, 0, 0, 5, 0, true, 1, 1);
    storage::TargetIdentity ataBootIdentity;
    storage::capture_target_identity(ataBootIndex, ataBootIdentity);
    FakeDisk ataOtherTarget(512, 128);
    const uint8_t ataOtherIndex = register_fake(ataOtherTarget, true, true, true,
        false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN, block::BDEV_ATA_PIO,
        true, 0, 0, 5, 0, true, 1, 0);
    storage::TargetIdentity ataOtherIdentity;
    storage::capture_target_identity(ataOtherIndex, ataOtherIdentity);
    storage::capture_target_identity(ataBootIndex, ataBootIdentity);
    storage::capture_target_identity(nvmeBootIndex, nvmeBootIdentity);
    check(storage::query_boot_protection(ataBootIdentity).safety ==
              storage::BOOT_DEVICE_IS_TARGET &&
          storage::query_boot_protection(ataOtherIdentity).safety ==
              storage::BOOT_DEVICE_DEFINITELY_NOT_TARGET,
          "same ATA controller distinguishes the boot channel/target from another device");

    guideXOS::BootSourceDescriptor ahciBootPath = make_ahci_boot_source(1u);
    check(storage::set_boot_source_descriptor(&ahciBootPath),
          "valid direct-port UEFI SATA path is accepted for AHCI matching");
    FakeDisk ahciBootDisk(512, 128);
    const uint8_t ahciBootIndex = register_fake(ahciBootDisk, true, true, true,
        false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN, block::BDEV_AHCI,
        true, 0, 0, 5, 0, false, 0, 0, 0, false, 0, 0, 0, 0, 0,
        true, 1);
    storage::TargetIdentity ahciBootIdentity = {};
    storage::capture_target_identity(ahciBootIndex, ahciBootIdentity);
    FakeDisk ahciOtherPort(512, 128);
    const uint8_t ahciOtherIndex = register_fake(ahciOtherPort, true, true, true,
        false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN, block::BDEV_AHCI,
        true, 0, 0, 5, 0, false, 0, 0, 0, false, 0, 0, 0, 0, 0,
        true, 2);
    storage::TargetIdentity ahciOtherIdentity = {};
    storage::capture_target_identity(ahciOtherIndex, ahciOtherIdentity);
    storage::capture_target_identity(ahciBootIndex, ahciBootIdentity);
    check(storage::query_boot_protection(ahciBootIdentity).safety ==
              storage::BOOT_DEVICE_IS_TARGET &&
          storage::query_boot_protection(ahciOtherIdentity).safety ==
              storage::BOOT_DEVICE_DEFINITELY_NOT_TARGET,
          "direct SATA boot path protects its AHCI HBA port and distinguishes another port");
    guideXOS::BootSourceDescriptor ahciMultiplierPath =
        make_ahci_boot_source(1u, 3u, 0u);
    check(storage::set_boot_source_descriptor(&ahciMultiplierPath),
          "bounded UEFI SATA multiplier path is accepted as provenance input");
    check(storage::query_boot_protection(ahciBootIdentity).safety ==
              storage::BOOT_DEVICE_IDENTITY_UNKNOWN,
          "port-multiplier SATA provenance remains Unknown with a direct-port-only driver");

    guideXOS::BootSourceDescriptor usbBootPath = make_usb_boot_source();
    check(storage::set_boot_source_descriptor(&usbBootPath),
          "bounded UEFI USB/class/LUN/media path is accepted");
    FakeDisk usbBootDisk(512, 128);
    const uint8_t usbBootIndex = register_fake(usbBootDisk, true, true, true,
        false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN, block::BDEV_USB_MASS,
        true, 0, 0, 3, 0, false, 0, 0, 0, true, 0x1234, 0x5678, 1, 3, 0);
    storage::TargetIdentity usbBootIdentity = {};
    storage::capture_target_identity(usbBootIndex, usbBootIdentity);
    check(storage::query_boot_protection(usbBootIdentity).safety ==
              storage::BOOT_DEVICE_IS_TARGET,
          "matching controller, USB root port, interface, VID/PID, and LUN classify the USB boot backing disk");

    FakeDisk usbOtherPort(512, 128);
    const uint8_t usbOtherPortIndex = register_fake(usbOtherPort, true,
        true, true, false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN,
        block::BDEV_USB_MASS, true, 0, 0, 3, 0, false, 0, 0, 0,
        true, 0x1234, 0x5678, 2, 3, 0);
    storage::TargetIdentity usbOtherPortIdentity = {};
    storage::capture_target_identity(usbOtherPortIndex, usbOtherPortIdentity);
    check(storage::query_boot_protection(usbOtherPortIdentity).safety ==
              storage::BOOT_DEVICE_DEFINITELY_NOT_TARGET,
          "same VID/PID on another USB root port is definitely not the boot target");

    FakeDisk usbWrongLun(512, 128);
    const uint8_t usbWrongLunIndex = register_fake(usbWrongLun, true,
        true, true, false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN,
        block::BDEV_USB_MASS, true, 0, 0, 3, 0, false, 0, 0, 0,
        true, 0x1234, 0x5678, 1, 3, 1);
    storage::TargetIdentity usbWrongLunIdentity = {};
    storage::capture_target_identity(usbWrongLunIndex, usbWrongLunIdentity);
    check(storage::query_boot_protection(usbWrongLunIdentity).safety ==
              storage::BOOT_DEVICE_DEFINITELY_NOT_TARGET,
          "USB logical units are distinguished by the UEFI LUN node");

    FakeDisk usbNoPathIdentity(512, 128);
    const uint8_t usbNoPathIndex = register_fake(usbNoPathIdentity, true,
        true, true, false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN,
        block::BDEV_USB_MASS, true, 0, 0, 3, 0, false, 0, 0, 0,
        false);
    storage::TargetIdentity usbNoPathTarget = {};
    storage::capture_target_identity(usbNoPathIndex, usbNoPathTarget);
    check(storage::query_boot_protection(usbNoPathTarget).safety ==
              storage::BOOT_DEVICE_IDENTITY_UNKNOWN,
          "missing USB identity evidence stays Unknown even on the boot controller");
    storage::SafetyRequest usbUnknownRequest = { true, true, true, true };
    storage::SafetyValidation usbUnknownValidation = {};
    check(!storage::validate_destructive_target(usbNoPathTarget,
              usbUnknownRequest, usbUnknownValidation) &&
          (usbUnknownValidation.issues &
              storage::SAFETY_ISSUE_BOOT_IDENTITY_UNKNOWN) != 0,
          "unknown USB boot provenance blocks destructive eligibility");
    unregister_fake(usbNoPathIndex, usbNoPathIdentity);
    unregister_fake(usbWrongLunIndex, usbWrongLun);
    unregister_fake(usbOtherPortIndex, usbOtherPort);
    unregister_fake(usbBootIndex, usbBootDisk);
    storage::set_boot_source_descriptor(&nvmeBootPath);

    storage::capture_target_identity(nvmeBootIndex, nvmeBootIdentity);
    guideXOS::BootSourceDescriptor truncatedPath = nvmeBootPath;
    truncatedPath.DevicePathLength = guideXOS::GUIDEXOS_BOOT_SOURCE_PATH_MAX + 1;
    check(!storage::set_boot_source_descriptor(&truncatedPath) &&
          storage::query_boot_protection(nvmeBootIdentity).safety ==
              storage::BOOT_DEVICE_IDENTITY_UNKNOWN,
          "truncated device-path provenance is rejected and remains Unknown");
    guideXOS::BootSourceDescriptor malformedPath = nvmeBootPath;
    malformedPath.DevicePath[2] = 0;
    malformedPath.DevicePath[3] = 0;
    check(!storage::set_boot_source_descriptor(&malformedPath) &&
          storage::query_boot_protection(nvmeBootIdentity).safety ==
              storage::BOOT_DEVICE_IDENTITY_UNKNOWN,
          "malformed device-path provenance is rejected and remains Unknown");
    storage::initialize_boot_source(nullptr);
    check(storage::query_boot_protection(nvmeBootIdentity).safety ==
              storage::BOOT_DEVICE_IDENTITY_UNKNOWN,
          "missing BootInfo provenance does not infer DefinitelyNotBoot");
    guideXOS::BootInfo legacyBootInfo = {};
    legacyBootInfo.Magic = guideXOS::GUIDEXOS_BOOTINFO_MAGIC;
    legacyBootInfo.Version = guideXOS::GUIDEXOS_BOOTINFO_LEGACY_VERSION;
    legacyBootInfo.Size = guideXOS::GUIDEXOS_BOOTINFO_LEGACY_SIZE;
    fix_bootinfo_checksum(legacyBootInfo);
    check(guideXOS::guidexos_bootinfo_checksum_valid(&legacyBootInfo),
          "legacy BootInfo v2 checksum and exact old size remain valid");
    storage::initialize_boot_source(&legacyBootInfo);
    check(storage::query_boot_protection(nvmeBootIdentity).safety ==
              storage::BOOT_DEVICE_IDENTITY_UNKNOWN,
          "legacy BootInfo without a descriptor falls back to Unknown");
    guideXOS::BootInfo currentBootInfo = {};
    currentBootInfo.Magic = guideXOS::GUIDEXOS_BOOTINFO_MAGIC;
    currentBootInfo.Version = guideXOS::GUIDEXOS_BOOTINFO_VERSION;
    currentBootInfo.Size = sizeof(currentBootInfo);
    currentBootInfo.BootSource = nvmeBootPath;
    fix_bootinfo_checksum(currentBootInfo);
    check(guideXOS::guidexos_bootinfo_checksum_valid(&currentBootInfo),
          "current BootInfo v4 checksum includes its bounded boot descriptor");
    storage::initialize_boot_source(&currentBootInfo);
    check(storage::query_boot_protection(nvmeBootIdentity).safety ==
              storage::BOOT_DEVICE_IS_TARGET,
          "kernel copies a valid BootInfo v4 descriptor before matching storage");
    guideXOS::BootInfo v3BootInfo = currentBootInfo;
    v3BootInfo.Version = 3;
    v3BootInfo.Size = guideXOS::GUIDEXOS_BOOTINFO_V3_SIZE;
    fix_bootinfo_checksum(v3BootInfo);
    check(guideXOS::guidexos_bootinfo_checksum_valid(&v3BootInfo),
          "legacy BootInfo v3 checksum remains valid");
    storage::initialize_boot_source(&v3BootInfo);
    check(storage::query_boot_protection(nvmeBootIdentity).safety ==
              storage::BOOT_DEVICE_IS_TARGET,
          "kernel retains valid BootInfo v3 storage provenance");
    storage::set_boot_source_descriptor(&nvmeBootPath);

    storage::TargetIdentity oldProvenanceIdentity = nvmeBootIdentity;
    check(unregister_fake(nvmeBootIndex, nvmeBootDisk),
          "boot provenance test device unregisters when no lease pins it");
    FakeDisk reusedProvenanceSlot(512, 128);
    const uint8_t reusedIndex = register_fake(reusedProvenanceSlot, true,
        true, true, false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN,
        block::BDEV_NVME, true, 0, 0, 5, 0, false, 0, 0, 1);
    storage::TargetIdentity reusedIdentity;
    storage::capture_target_identity(reusedIndex, reusedIdentity);
    check(reusedIndex == oldProvenanceIdentity.globalIndex &&
          reusedIdentity.registrationId != oldProvenanceIdentity.registrationId &&
          !storage::target_identities_equal(oldProvenanceIdentity, reusedIdentity) &&
          storage::revalidate_target_identity(oldProvenanceIdentity) != storage::TARGET_VALID,
          "registry slot reuse after provenance matching rejects the old registration identity");
    unregister_fake(reusedIndex, reusedProvenanceSlot);
    unregister_fake(nvmeOtherIndex, nvmeOtherNamespace);
    unregister_fake(otherPciIndex, sameCapacityOtherPci);
    unregister_fake(ataBootIndex, ataBootDisk);
    unregister_fake(ataOtherIndex, ataOtherTarget);
    unregister_fake(ahciOtherIndex, ahciOtherPort);
    unregister_fake(ahciBootIndex, ahciBootDisk);

    FakeDisk unknownDurabilityInit(512, 128);
    check(probe_fake_initialize(unknownDurabilityInit,
                                storage::PARTITION_SCHEME_GPT,
                                true, false, false) ==
              storage::INITIALIZE_DISK_DURABILITY_UNKNOWN,
          "initialization refuses unknown durability");
    FakeDisk unsupportedSectorInit(1024, 4096);
    check(probe_fake_initialize(unsupportedSectorInit,
                                storage::PARTITION_SCHEME_GPT) ==
              storage::INITIALIZE_DISK_UNSUPPORTED_SECTOR_SIZE,
          "initialization refuses unsupported logical sector size");
    FakeDisk tooSmallGpt(512, 512);
    check(probe_fake_initialize(tooSmallGpt, storage::PARTITION_SCHEME_GPT) ==
              storage::INITIALIZE_DISK_TOO_SMALL,
          "GPT preflight rejects a disk too small for its 1 MiB usable range");
    FakeDisk tooSmallMbr(512, 8);
    check(probe_fake_initialize(tooSmallMbr, storage::PARTITION_SCHEME_MBR) ==
              storage::INITIALIZE_DISK_TOO_SMALL,
          "MBR preflight rejects a disk below its minimum sector count");
    FakeDisk tooLargeMbr(512, 0x100000001ull, false);
    check(probe_fake_initialize(tooLargeMbr, storage::PARTITION_SCHEME_MBR) ==
              storage::INITIALIZE_DISK_MBR_CAPACITY_LIMIT,
          "MBR preflight rejects capacity beyond 32-bit LBA addressability");
    FakeDisk dirtyBackupMetadata(512, 4096);
    sector(dirtyBackupMetadata, dirtyBackupMetadata.sectorCount - 33)[8] = 0x91;
    check(probe_fake_initialize(dirtyBackupMetadata,
                                storage::PARTITION_SCHEME_GPT) ==
              storage::INITIALIZE_DISK_METADATA_NOT_CLEAR,
          "initialization refuses nonzero metadata in an otherwise raw probe region");

    FakeDisk lockDiskA(512, 4096);
    FakeDisk lockDiskB(512, 4096);
    const uint8_t lockIndexA = register_fake(lockDiskA, true, true, true);
    const uint8_t lockIndexB = register_fake(lockDiskB, true, true, true);
    storage::InitializeDiskRequest lockRequestA = make_initialize_request(
        lockIndexA, storage::PARTITION_SCHEME_GPT);
    storage::InitializeDiskRequest lockRequestB = make_initialize_request(
        lockIndexB, storage::PARTITION_SCHEME_GPT);
    storage::InitializeDiskPlan lockPlanA;
    storage::InitializeDiskPlan lockPlanB;
    check(storage::prepare_initialize_disk(lockRequestA, lockPlanA,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION,
          "first initialization owns the storage operation lock through confirmation");
    check(storage::prepare_initialize_disk(lockRequestB, lockPlanB,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_OPERATION_BUSY &&
          storage::storage_operation_active(),
          "operation lock rejects a competing initialization while one is active");
    check(storage::cancel_initialize_disk(lockPlanA) &&
          !storage::storage_operation_active(),
          "cancel releases the confirmation-held operation lock");
    storage::StorageOperationLease leaseA = {};
    storage::StorageOperationLease leaseB = {};
    check(storage::try_acquire_storage_operation(leaseA) ==
              storage::STORAGE_OPERATION_LOCK_ACQUIRED,
          "operation lock can be acquired after cancellation");
    check(storage::try_acquire_storage_operation(leaseA) ==
              storage::STORAGE_OPERATION_LOCK_INVALID_OWNER &&
          storage::try_acquire_storage_operation(leaseB) ==
              storage::STORAGE_OPERATION_LOCK_BUSY,
          "nested and contending operation-lock acquisition are rejected");
    storage::StorageOperationLease staleLease = leaseA;
    check(storage::release_storage_operation(leaseA) &&
          storage::try_acquire_storage_operation(leaseB) ==
              storage::STORAGE_OPERATION_LOCK_ACQUIRED &&
          !storage::release_storage_operation(staleLease) &&
          storage::storage_operation_lease_is_current(leaseB),
          "stale ownership token cannot release a subsequently acquired operation");
    check(storage::release_storage_operation(leaseB) &&
          !storage::storage_operation_active(),
          "operation lock releases after explicit lease cleanup");
    check(storage::try_acquire_storage_operation(leaseA) ==
              storage::STORAGE_OPERATION_LOCK_ACQUIRED,
          "operation lease can be acquired for an executing operation");
    storage::StorageOperationLease copiedOwner = leaseA;
    check(storage::begin_storage_operation_execution(leaseA) &&
          !storage::release_storage_operation(copiedOwner) &&
          !storage::begin_storage_operation_execution(copiedOwner) &&
          storage::storage_operation_active(),
          "copied owner cannot cancel or begin a second execution after commit starts");
    check(storage::complete_storage_operation_execution(leaseA) &&
          !storage::storage_operation_active(),
          "executing operation releases only through its completion path");
    unregister_fake(lockIndexA, lockDiskA);
    unregister_fake(lockIndexB, lockDiskB);

    FakeDisk pinnedLeaseDisk(512, 128);
    const uint8_t pinnedLeaseIndex = register_fake(pinnedLeaseDisk, true,
        true, true);
    FakeDisk unrelatedLeaseDisk(512, 128);
    const uint8_t unrelatedLeaseIndex = register_fake(unrelatedLeaseDisk);
    storage::TargetIdentity pinnedLeaseIdentity;
    storage::capture_target_identity(pinnedLeaseIndex, pinnedLeaseIdentity);
    storage::StorageOperationLease pinnedLease = {};
    const bool leaseAcquired = storage::try_acquire_storage_operation(pinnedLease) ==
        storage::STORAGE_OPERATION_LOCK_ACQUIRED;
    const bool targetPinned = leaseAcquired && storage::pin_storage_operation_target(
        pinnedLease, pinnedLeaseIdentity);
    check(targetPinned && !block::unregister_device(pinnedLeaseIndex) &&
          block::get_device(pinnedLeaseIndex) != nullptr,
          "an operation target cannot be unregistered or rebound while its registration is pinned");
    FakeDisk registrationDuringLease(512, 128);
    const uint8_t registrationDuringLeaseIndex = register_fake(registrationDuringLease);
    check(registrationDuringLeaseIndex != 0xFF &&
          unregister_fake(registrationDuringLeaseIndex, registrationDuringLease),
          "unrelated registration remains possible while an operation target is pinned");
    check(unregister_fake(unrelatedLeaseIndex, unrelatedLeaseDisk) &&
          storage::release_storage_operation(pinnedLease) &&
          unregister_fake(pinnedLeaseIndex, pinnedLeaseDisk),
          "unrelated device removal remains available and target removal succeeds after lease release");

    FakeDisk replacedDisk(512, 4096);
    index = register_fake(replacedDisk, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION,
          "identity-revalidation fixture reaches confirmation-ready state");
    check(!unregister_fake(index, replacedDisk) &&
          block::get_device(index) != nullptr,
          "normal unregister refuses a confirmation-held target pin");
    FakeDisk replacementTargetDisk(512, 4096);
    const uint8_t replacementBlockIndex = register_fake(replacementTargetDisk, true, true, true);
    check(storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_REGISTRY_CHANGED &&
          replacedDisk.writeAttempts == 0 && replacementTargetDisk.writeAttempts == 0 &&
          !storage::storage_operation_active(),
          "registry change and device replacement after confirmation abort before writes");
    check(unregister_fake(index, replacedDisk),
          "registry change releases the original target pin before cleanup");
    unregister_fake(replacementBlockIndex, replacementTargetDisk);

    FakeDisk forcedRemovalDisk(512, 4096);
    index = register_fake(forcedRemovalDisk, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    storage::TargetIdentity forcedRemovalIdentity = initializeRequest.targetSnapshot;
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION,
          "forced-removal fixture pins a confirmation-ready target");
    check(block::mark_device_offline(index, forcedRemovalIdentity.registrationId) &&
          block::get_device(index) == nullptr,
          "forced disappearance marks a pinned target offline without exposing it");
    FakeDisk whileOffline(512, 128);
    const uint8_t whileOfflineIndex = register_fake(whileOffline);
    check(whileOfflineIndex != index,
          "offline pinned tombstone prevents registration slot reuse");
    check(storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_REGISTRY_CHANGED &&
          forcedRemovalDisk.writeAttempts == 0 &&
          !storage::storage_operation_active(),
          "forced removal after confirmation aborts before writes and releases ownership");
    g_fakeDisks[forcedRemovalDisk.driverId] = nullptr;
    FakeDisk reusedAfterRemoval(512, 128);
    const uint8_t reusedAfterRemovalIndex = register_fake(reusedAfterRemoval);
    storage::TargetIdentity reusedAfterRemovalIdentity;
    storage::capture_target_identity(reusedAfterRemovalIndex,
                                     reusedAfterRemovalIdentity);
    check(reusedAfterRemovalIndex == index &&
          reusedAfterRemovalIdentity.registrationId != forcedRemovalIdentity.registrationId &&
          storage::revalidate_target_identity(forcedRemovalIdentity) != storage::TARGET_VALID,
          "released offline tombstone permits slot reuse with a new incarnation identity");
    unregister_fake(reusedAfterRemovalIndex, reusedAfterRemoval);
    unregister_fake(whileOfflineIndex, whileOffline);

    FakeDisk identityChangedDisk(512, 4096);
    index = register_fake(identityChangedDisk, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION,
          "identity-change fixture reaches confirmation-ready state");
    const_cast<block::BlockDevice*>(block::get_device(index))->serial[0] = 'X';
    check(storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_IDENTITY_CHANGED &&
          identityChangedDisk.writeAttempts == 0 &&
          !storage::storage_operation_active(),
          "device identity change without a generation update aborts before writes");
    unregister_fake(index, identityChangedDisk);

    FakeDisk tamperedPlanDisk(512, 4096);
    index = register_fake(tamperedPlanDisk, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION,
          "immutable-plan fixture reaches confirmation-ready state");
    initializePlan.entryArraySectors = UINT32_MAX;
    check(storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_OPERATION_OWNERSHIP_INVALID &&
          tamperedPlanDisk.writeAttempts == 0 &&
          !storage::storage_operation_active(),
          "modified confirmation plan is rejected before any metadata write");
    unregister_fake(index, tamperedPlanDisk);

    FakeDisk changedTable(512, 4096);
    index = register_fake(changedTable, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION,
          "table-change fixture reaches confirmation-ready state");
    sector(changedTable, 0)[100] = 0x11;
    const storage::InitializeDiskStatus changedTableStatus =
        storage::execute_initialize_disk(initializePlan, initializeResult);
    check(changedTableStatus ==
              storage::INITIALIZE_DISK_NOT_RAW && changedTable.writeAttempts == 0 &&
          initializeResult.failedBeforeWrite && initializeResult.writesCompleted == 0 &&
          initializeResult.failureOutcome == storage::INITIALIZE_OUTCOME_FAILED_BEFORE_WRITE &&
          !initializeResult.flushAttempted &&
          initializeResult.flushOutcome == block::FLUSH_OUTCOME_INVALID &&
          !initializeResult.rollbackAttempted &&
          initializeResult.firstFailedStage == storage::INITIALIZE_STAGE_REVALIDATING,
          "media change is identified as a no-write snapshot failure without fake flush or rollback evidence");
    unregister_fake(index, changedTable);

    FakeDisk writeFailFirst(512, 4096);
    index = register_fake(writeFailFirst, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    writeFailFirst.failWriteAtCall1 = 1;
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
          storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_IO_FAILED &&
          initializeResult.rollbackAttempted && initializeResult.rollbackSucceeded &&
          initializeResult.finalDetectedState == storage::DISK_STATE_NOT_INITIALIZED &&
          initializeResult.firstFailedStage == storage::INITIALIZE_STAGE_WRITE_BACKUP_ARRAY &&
          initializeResult.lastStage == storage::INITIALIZE_STAGE_WRITE_BACKUP_ARRAY &&
          initializeResult.failedOperation == storage::INITIALIZE_OPERATION_WRITE &&
          initializeResult.blockStatusValid && initializeResult.blockStatus == block::BLOCK_ERR_IO &&
          initializeResult.writesCompleted == 0 && !initializeResult.failedBeforeWrite &&
          initializeResult.rollbackStage == storage::INITIALIZE_STAGE_ROLLBACK_VERIFY &&
          !storage::storage_operation_active(),
          "first GPT-array callback failure reports its stage/status and verifies rollback");
    unregister_fake(index, writeFailFirst);

    FakeDisk writeFailMiddle(512, 4096);
    index = register_fake(writeFailMiddle, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    writeFailMiddle.failWriteAtCall1 = 40;
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
          storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_IO_FAILED &&
          initializeResult.rollbackAttempted && initializeResult.rollbackSucceeded &&
          initializeResult.finalDetectedState == storage::DISK_STATE_NOT_INITIALIZED,
          "middle GPT metadata write failure restores the bounded sector snapshot");
    unregister_fake(index, writeFailMiddle);

    FakeDisk writeFailFinal(512, 4096);
    index = register_fake(writeFailFinal, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    writeFailFinal.failWriteAtCall1 = 67;
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
          storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_IO_FAILED &&
          initializeResult.rollbackAttempted && initializeResult.rollbackSucceeded &&
          initializeResult.firstFailedStage == storage::INITIALIZE_STAGE_WRITE_PROTECTIVE_MBR,
          "final protective-MBR write failure rolls back the GPT metadata");
    unregister_fake(index, writeFailFinal);

    FakeDisk flushFailAfterWrite(512, 4096);
    index = register_fake(flushFailAfterWrite, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    flushFailAfterWrite.failFlushAtCall = 2;
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
          storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_FLUSH_FAILED &&
          initializeResult.flushAttempted &&
          initializeResult.flushOutcome == block::FLUSH_OUTCOME_FAILED &&
          initializeResult.firstFailedStage == storage::INITIALIZE_STAGE_FLUSH &&
          initializeResult.failedOperation == storage::INITIALIZE_OPERATION_FLUSH &&
          initializeResult.rollbackAttempted && initializeResult.rollbackSucceeded,
          "post-write flush failure rejects success and verifies snapshot restoration");
    unregister_fake(index, flushFailAfterWrite);

    FakeDisk rollbackFlushFail(512, 4096);
    index = register_fake(rollbackFlushFail, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    rollbackFlushFail.failFlushAtCall = 2;
    rollbackFlushFail.failFlushAtCall2 = 3;
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
          storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_ROLLBACK_FAILED &&
          initializeResult.rollbackAttempted &&
          initializeResult.rollbackWriteAttempted &&
          initializeResult.rollbackFlushAttempted &&
          initializeResult.rollbackFlushOutcome == block::FLUSH_OUTCOME_FAILED &&
          initializeResult.rollbackFlushStatus == block::BLOCK_ERR_IO &&
          !initializeResult.rollbackVerificationPassed &&
          initializeResult.failureOutcome ==
              storage::INITIALIZE_OUTCOME_ROLLBACK_UNVERIFIED,
          "rollback flush failure retains its separate status and leaves metadata uncertain");
    unregister_fake(index, rollbackFlushFail);

    FakeDisk corruptVerification(512, 4096);
    index = register_fake(corruptVerification, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    corruptVerification.corruptWriteLbaOnce = 1;
    corruptVerification.corruptWritePending = true;
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
          storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_VERIFICATION_FAILED &&
          !initializeResult.verificationPassed && initializeResult.rollbackSucceeded &&
          initializeResult.finalDetectedState == storage::DISK_STATE_NOT_INITIALIZED,
          "normal-parser verification failure triggers bounded rollback");
    unregister_fake(index, corruptVerification);

    FakeDisk rollbackVerifyFail(512, 4096);
    index = register_fake(rollbackVerifyFail, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    rollbackVerifyFail.failLbaAfterWrite = 1;
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
          storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_ROLLBACK_FAILED &&
          initializeResult.rollbackAttempted &&
          initializeResult.rollbackFlushAttempted &&
          initializeResult.rollbackFlushOutcome ==
              block::FLUSH_OUTCOME_SUPPORTED_SUCCEEDED &&
          initializeResult.rollbackStage ==
              storage::INITIALIZE_STAGE_ROLLBACK_VERIFY &&
          !initializeResult.rollbackVerificationPassed &&
          !initializeResult.rollbackSucceeded,
          "rollback verification failure is distinct from write and flush failures");
    unregister_fake(index, rollbackVerifyFail);

    FakeDisk rollbackFail(512, 4096);
    index = register_fake(rollbackFail, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    rollbackFail.failWriteAtCall1 = 67;
    rollbackFail.failWriteAtCall2 = 68;
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
          storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_ROLLBACK_FAILED &&
          initializeResult.rollbackAttempted && !initializeResult.rollbackSucceeded &&
          initializeResult.finalStateUncertain && !storage::storage_operation_active(),
          "rollback failure is reported as uncertain while still releasing the lock");
    unregister_fake(index, rollbackFail);

    FakeDisk removedDuringVerify(512, 4096);
    index = register_fake(removedDuringVerify, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION,
          "surprise-removal verification fixture reaches confirmation");
    removedDuringVerify.removeOnVerifyRead = true;
    check(storage::execute_initialize_disk(initializePlan, initializeResult) !=
              storage::INITIALIZE_DISK_SUCCESS && removedDuringVerify.removed &&
          initializeResult.finalStateUncertain &&
          !storage::storage_operation_active() && block::get_device(index) == nullptr,
          "removal during verification stops safely, marks state uncertain, and releases the lease");
    g_fakeDisks[removedDuringVerify.driverId] = nullptr;

    FakeDisk removedDuringFlush(512, 4096);
    index = register_fake(removedDuringFlush, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION,
          "surprise-removal flush fixture reaches confirmation");
    removedDuringFlush.removeOnFlush = true;
    removedDuringFlush.removeOnFlushAt = 2;
    const storage::InitializeDiskStatus removedFlushStatus =
        storage::execute_initialize_disk(initializePlan, initializeResult);
    check(removedFlushStatus != storage::INITIALIZE_DISK_SUCCESS && removedDuringFlush.removed &&
          initializeResult.finalStateUncertain &&
          !storage::storage_operation_active() && block::get_device(index) == nullptr,
          "removal during flush stops further writes, reports uncertainty, and releases the lease");
    g_fakeDisks[removedDuringFlush.driverId] = nullptr;

    FakeDisk removedDuringInitializeWrite(512, 4096);
    index = register_fake(removedDuringInitializeWrite, true, true, true);
    initializeRequest = make_initialize_request(index,
        storage::PARTITION_SCHEME_GPT);
    const bool initializeWritePrepared =
        storage::prepare_initialize_disk(initializeRequest, initializePlan,
            initializeResult) == storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION;
    removedDuringInitializeWrite.removeOnWriteAtCall = 3;
    const storage::InitializeDiskStatus initializeWriteLossStatus =
        storage::execute_initialize_disk(initializePlan, initializeResult);
    check(initializeWritePrepared &&
          initializeWriteLossStatus != storage::INITIALIZE_DISK_SUCCESS &&
          removedDuringInitializeWrite.removed &&
          removedDuringInitializeWrite.writeAttempts == 3 &&
          !initializeResult.rollbackAttempted &&
          initializeResult.finalStateUncertain &&
          !storage::storage_operation_active() && block::get_device(index) == nullptr,
          "removal during Initialize stops at the failed callback, skips rollback to unavailable media, and reports uncertainty");
    g_fakeDisks[removedDuringInitializeWrite.driverId] = nullptr;

    FakeDisk firstFlushFail(512, 4096);
    index = register_fake(firstFlushFail, true, true, true);
    initializeRequest = make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
    firstFlushFail.failFlushAtCall = 1;
    check(storage::prepare_initialize_disk(initializeRequest, initializePlan,
                                           initializeResult) ==
              storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
          storage::execute_initialize_disk(initializePlan, initializeResult) ==
              storage::INITIALIZE_DISK_FLUSH_FAILED &&
          !initializeResult.writeAttempted && firstFlushFail.writeAttempts == 0 &&
          initializeResult.failedBeforeWrite && initializeResult.writesCompleted == 0 &&
          initializeResult.failureOutcome == storage::INITIALIZE_OUTCOME_FAILED_BEFORE_WRITE &&
          initializeResult.flushAttempted &&
          initializeResult.firstFailedStage == storage::INITIALIZE_STAGE_FLUSH &&
          !initializeResult.rollbackAttempted &&
          !storage::storage_operation_active(),
          "pre-write flush failure is diagnosed without writes or rollback claims");
    unregister_fake(index, firstFlushFail);

    {
        FakeDisk createGpt(512, 16384);
        build_empty_gpt(createGpt);
        index = register_fake(createGpt, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        storage::CreatePartitionProbe probe = {};
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        check(current_regions(index, createGpt, regions, regionCount) &&
              regionCount == 1 &&
              storage::probe_create_partition(target,
                  storage::PARTITION_SCHEME_GPT, regions[0], probe) ==
                  storage::CREATE_PARTITION_READY &&
              probe.firstAlignedLba == 2048 &&
              probe.maximumBytes >= 1024u * 1024u,
              "GPT create preflight derives a 1 MiB-aligned maximum from the selected gap");
        std::vector<uint8_t> before = createGpt.bytes;
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_GPT, regions[0], 0, true, 0xA0);
        uint8_t expectedGuid[16];
        for (uint8_t i = 0; i < 16; ++i)
            expectedGuid[i] = static_cast<uint8_t>(0xA0 + i * 3);
        expectedGuid[7] = static_cast<uint8_t>((expectedGuid[7] & 0x0F) | 0x40);
        expectedGuid[8] = static_cast<uint8_t>((expectedGuid[8] & 0x3F) | 0x80);
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_SUCCESS &&
              createResult.verificationPassed &&
              std::memcmp(createResult.createdPartition.uniqueGuid,
                          expectedGuid, sizeof(expectedGuid)) == 0 &&
              createResult.createdPartition.startLba == 2048 &&
              createResult.finalDetectedState == storage::DISK_STATE_VALID_GPT &&
              createResult.finalPartitionCount == 1 &&
              createResult.finalUnallocatedRegionCount == 1 &&
              !storage::storage_operation_active(),
              "GPT maximum-size creation succeeds, verifies, rescans, and releases the lease");
        check(independent_verify_gpt_create(createGpt, before, createResult,
                  "New Volume"),
              "independent GPT bytes verify entry, GUID, bounds, UTF-16 name, CRCs, copy parity, and preservation");
        unregister_fake(index, createGpt);
    }

    {
        FakeDisk unnamedGpt(512, 8192);
        build_empty_gpt(unnamedGpt);
        index = register_fake(unnamedGpt, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, unnamedGpt, regions, regionCount);
        std::vector<uint8_t> before = unnamedGpt.bytes;
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_GPT, regions[0], 0, true, 0xA8);
        request.gptName[0] = '\0';
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_SUCCESS &&
              independent_verify_gpt_create(unnamedGpt, before, createResult, "") &&
              createResult.createdPartition.name[0] == '\0',
              "GPT partition creation accepts an intentionally empty bounded name");
        unregister_fake(index, unnamedGpt);
    }

    {
        FakeDisk guidCollision(512, 16384);
        build_empty_gpt(guidCollision);
        uint8_t* primaryHeader = sector(guidCollision, 1);
        const uint64_t backupHeaderLba = guidCollision.sectorCount - 1;
        const uint64_t primaryArrayLba = read_u64(primaryHeader + 72);
        const uint32_t entryCount = read_u32(primaryHeader + 80);
        const uint32_t entrySize = read_u32(primaryHeader + 84);
        const size_t arrayBytes = static_cast<size_t>(entryCount) * entrySize;
        const size_t arraySectors = (arrayBytes + guidCollision.sectorSize - 1) /
            guidCollision.sectorSize;
        std::vector<uint8_t> entries(arrayBytes, 0);
        uint8_t collisionGuid[16];
        for (uint8_t i = 0; i < 16; ++i)
            collisionGuid[i] = static_cast<uint8_t>(0x30 + i);
        collisionGuid[7] = static_cast<uint8_t>((collisionGuid[7] & 0x0F) | 0x40);
        collisionGuid[8] = static_cast<uint8_t>((collisionGuid[8] & 0x3F) | 0x80);
        std::memcpy(entries.data(), storage::GPT_TYPE_BASIC_DATA_GUID, 16);
        std::memcpy(entries.data() + 16, collisionGuid, sizeof(collisionGuid));
        write_u64(entries.data() + 32, 34);
        write_u64(entries.data() + 40, 2047);
        for (uint8_t i = 0; i < 8; ++i)
            write_u16(entries.data() + 56 + i * 2, "Occupied"[i]);
        const uint32_t entriesCrc = storage::crc32(entries.data(), entries.size());
        const uint64_t backupArrayLba = read_u64(sector(guidCollision,
            backupHeaderLba) + 72);
        for (size_t i = 0; i < arraySectors; ++i) {
            const size_t offset = i * guidCollision.sectorSize;
            const size_t amount = entries.size() - offset < guidCollision.sectorSize
                ? entries.size() - offset : guidCollision.sectorSize;
            std::memcpy(sector(guidCollision, primaryArrayLba + i),
                        entries.data() + offset, amount);
            std::memcpy(sector(guidCollision, backupArrayLba + i),
                        entries.data() + offset, amount);
        }
        const uint64_t firstUsable = read_u64(primaryHeader + 40);
        const uint64_t lastUsable = read_u64(primaryHeader + 48);
        write_gpt_header(guidCollision, 1, backupHeaderLba, firstUsable,
            lastUsable, primaryArrayLba, entryCount, entriesCrc);
        write_gpt_header(guidCollision, backupHeaderLba, 1, firstUsable,
            lastUsable, backupArrayLba, entryCount, entriesCrc);
        index = register_fake(guidCollision, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, guidCollision, regions, regionCount);
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_GPT, regions[regionCount - 1],
            2ull * 1024 * 1024, false, 0xB8);
        std::memcpy(request.testUniqueGuid, collisionGuid,
                    sizeof(request.testUniqueGuid));
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_GUID_COLLISION &&
              guidCollision.writeAttempts == 0 &&
              !storage::storage_operation_active(),
              "GPT creation rejects an injected GUID already used by another entry without writing");
        unregister_fake(index, guidCollision);
    }

    {
        FakeDisk sequentialGpt(512, 16384);
        build_empty_gpt(sequentialGpt);
        index = register_fake(sequentialGpt, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, sequentialGpt, regions, regionCount);
        std::vector<uint8_t> beforeFirst = sequentialGpt.bytes;
        storage::CreatePartitionRequest firstRequest = make_create_request(index,
            storage::PARTITION_SCHEME_GPT, regions[0], 4ull * 1024 * 1024,
            false, 0xA1);
        storage::CreatePartitionResult firstResult = {};
        check(storage::create_partition(firstRequest, firstResult) ==
                  storage::CREATE_PARTITION_SUCCESS &&
              firstResult.createdPartition.startLba == 2048 &&
              firstResult.createdPartition.sectorCount == 8192 &&
              firstResult.createdPartition.endLba == 10239 &&
              independent_verify_gpt_create(sequentialGpt, beforeFirst,
                  firstResult, "New Volume"),
              "GPT partial-gap creation stays within the requested 4 MiB and preserves entry bytes");
        current_regions(index, sequentialGpt, regions, regionCount);
        check(regionCount == 2 && regions[1].startLba == 10240,
              "GPT partial creation recomputes the trailing gap from parser geometry");
        std::vector<uint8_t> beforeSecond = sequentialGpt.bytes;
        storage::CreatePartitionRequest secondRequest = make_create_request(index,
            storage::PARTITION_SCHEME_GPT, regions[1], 2ull * 1024 * 1024,
            false, 0xA2);
        storage::CreatePartitionResult secondResult = {};
        check(storage::create_partition(secondRequest, secondResult) ==
                  storage::CREATE_PARTITION_SUCCESS &&
              secondResult.createdPartition.partitionNumber == 2 &&
              secondResult.finalPartitionCount == 2 &&
              secondResult.finalUnallocatedRegionCount == 2 &&
              independent_verify_gpt_create(sequentialGpt, beforeSecond,
                  secondResult, "New Volume"),
              "sequential GPT creation preserves the first partition and creates a second real entry");
        storage::PartitionTableModel after = {};
        check(storage::parse_partition_table(index, after) &&
              after.state == storage::DISK_STATE_VALID_GPT &&
              after.partitionCount == 2 &&
              after.partitions[0].partitionNumber == 1 &&
              after.partitions[1].partitionNumber == 2 &&
              !storage::storage_operation_active(),
              "multiple GPT creates retain on-disk slots and leave Format unavailable");
        unregister_fake(index, sequentialGpt);
    }

    {
        FakeDisk fourKnGpt(4096, 8192);
        build_empty_gpt(fourKnGpt);
        index = register_fake(fourKnGpt, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, fourKnGpt, regions, regionCount);
        std::vector<uint8_t> before = fourKnGpt.bytes;
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_GPT, regions[0], 3ull * 1024 * 1024,
            false, 0xA3);
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_SUCCESS &&
              createResult.createdPartition.startLba == 256 &&
              createResult.createdPartition.startLba % 256 == 0 &&
              createResult.createdPartition.sectorCount == 768 &&
              independent_verify_gpt_create(fourKnGpt, before, createResult,
                  "New Volume"),
              "4096-byte GPT creation derives 1 MiB alignment as 256 sectors and verifies both copies");
        unregister_fake(index, fourKnGpt);
    }

    {
        FakeDisk sequentialMbr(512, 16384);
        set_mbr_signature(sequentialMbr);
        std::fill(sequentialMbr.bytes.begin(), sequentialMbr.bytes.begin() + 440, 0x6D);
        write_u32(sector(sequentialMbr, 0) + 440, 0x78563412u);
        index = register_fake(sequentialMbr, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, sequentialMbr, regions, regionCount);
        std::vector<uint8_t> beforeFirst = sequentialMbr.bytes;
        storage::CreatePartitionRequest firstRequest = make_create_request(index,
            storage::PARTITION_SCHEME_MBR, regions[0], 2ull * 1024 * 1024,
            false, 0xA4);
        storage::CreatePartitionResult firstResult = {};
        check(storage::create_partition(firstRequest, firstResult) ==
                  storage::CREATE_PARTITION_SUCCESS &&
              firstResult.createdPartition.partitionNumber == 1 &&
              firstResult.createdPartition.startLba == 2048 &&
              independent_verify_mbr_create(sequentialMbr, beforeFirst,
                  firstResult),
              "MBR creation writes an inactive FAT32-LBA entry and preserves boot code/signature");
        current_regions(index, sequentialMbr, regions, regionCount);
        check(regionCount == 2 && regions[1].startLba == 6144,
              "MBR partial creation exposes its exact remaining aligned gap");
        std::vector<uint8_t> beforeSecond = sequentialMbr.bytes;
        storage::CreatePartitionRequest secondRequest = make_create_request(index,
            storage::PARTITION_SCHEME_MBR, regions[1], 2ull * 1024 * 1024,
            false, 0xA5);
        storage::CreatePartitionResult secondResult = {};
        check(storage::create_partition(secondRequest, secondResult) ==
                  storage::CREATE_PARTITION_SUCCESS &&
              secondResult.createdPartition.partitionNumber == 2 &&
              secondResult.finalPartitionCount == 2 &&
              independent_verify_mbr_create(sequentialMbr, beforeSecond,
                  secondResult),
              "second MBR creation preserves the first entry and modifies only its own slot");
        unregister_fake(index, sequentialMbr);
    }

    {
        FakeDisk fourKnMbr(4096, 8192);
        set_mbr_signature(fourKnMbr);
        index = register_fake(fourKnMbr, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, fourKnMbr, regions, regionCount);
        std::vector<uint8_t> before = fourKnMbr.bytes;
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_MBR, regions[0], 2ull * 1024 * 1024,
            false, 0xA6);
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_SUCCESS &&
              createResult.createdPartition.startLba == 256 &&
              createResult.createdPartition.sectorCount == 512 &&
              independent_verify_mbr_create(fourKnMbr, before, createResult),
              "4096-byte MBR creation uses 256-sector alignment and preserves the full logical sector");
        unregister_fake(index, fourKnMbr);
    }

    {
        FakeDisk fullGpt(512, 16384);
        build_full_gpt(fullGpt);
        index = register_fake(fullGpt, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, fullGpt, regions, regionCount);
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_GPT, regions[regionCount - 1], 0, true, 0xA7);
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_NO_GPT_ENTRY &&
              fullGpt.writeAttempts == 0 && !storage::storage_operation_active(),
              "full GPT entry array rejects creation without metadata writes");
        unregister_fake(index, fullGpt);
    }

    {
        FakeDisk fullMbr(512, 16384);
        set_mbr_signature(fullMbr);
        for (uint8_t slot = 0; slot < 4; ++slot)
            set_mbr_partition(fullMbr, slot, 0, 0x0C,
                2048u + static_cast<uint32_t>(slot) * 2048u, 1024u);
        index = register_fake(fullMbr, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, fullMbr, regions, regionCount);
        storage::CreatePartitionProbe probe = {};
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        check(storage::probe_create_partition(target, storage::PARTITION_SCHEME_MBR,
                  regions[regionCount - 1], probe) ==
                  storage::CREATE_PARTITION_NO_MBR_ENTRY &&
              fullMbr.writeAttempts == 0,
              "full MBR primary table rejects creation and disables the contextual action");
        unregister_fake(index, fullMbr);
    }

    {
        FakeDisk degraded(512, 4096);
        build_gpt(degraded, GptFixture::PrimaryHeaderCrcBad);
        index = register_fake(degraded, true, true, true);
        storage::PartitionTableModel table = {};
        storage::parse_partition_table(index, table);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        check(storage::compute_unallocated_regions(table, degraded.sectorCount,
                  degraded.sectorSize, regions,
                  storage::MAX_UNALLOCATED_REGIONS, regionCount),
              "degraded GPT read-only regions remain available for inspection");
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_GPT, regions[0], 0, true, 0xA8);
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_GPT_DEGRADED &&
              degraded.writeAttempts == 0,
              "degraded GPT is explicitly rejected without attempting repair or creation");
        unregister_fake(index, degraded);
    }

    {
        FakeDisk conflicting(512, 4096);
        build_gpt(conflicting, GptFixture::CopiesDisagree);
        index = register_fake(conflicting, true, true, true);
        storage::CreatePartitionRequest request = {};
        storage::capture_target_identity(index, request.targetSnapshot);
        request.requestedScheme = storage::PARTITION_SCHEME_GPT;
        request.useMaximumSize = true;
        request.expectedRegistryGeneration = request.targetSnapshot.registryGeneration;
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_GPT_DEGRADED &&
              conflicting.writeAttempts == 0,
              "conflicting valid GPT copies are rejected before writes");
        unregister_fake(index, conflicting);
    }

    {
        FakeDisk extended(512, 16384);
        set_mbr_signature(extended);
        set_mbr_partition(extended, 0, 0, 0x0F, 2048, 4096);
        index = register_fake(extended, true, true, true);
        storage::CreatePartitionRequest request = {};
        storage::capture_target_identity(index, request.targetSnapshot);
        request.requestedScheme = storage::PARTITION_SCHEME_MBR;
        request.useMaximumSize = true;
        request.partitionType = storage::CREATE_PARTITION_MBR_FAT32_LBA;
        request.expectedRegistryGeneration = request.targetSnapshot.registryGeneration;
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_UNSUPPORTED_SCHEME &&
              extended.writeAttempts == 0,
              "extended/logical MBR layouts remain unsupported");
        unregister_fake(index, extended);
    }

    {
        FakeDisk changedGap(512, 16384);
        set_mbr_signature(changedGap);
        index = register_fake(changedGap, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, changedGap, regions, regionCount);
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_MBR, regions[0], 2ull * 1024 * 1024,
            false, 0xA9);
        // Simulate another writer changing the table after the row was selected.
        set_mbr_partition(changedGap, 0, 0, 0x0C, 4096, 1024);
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_STALE_REGION &&
              changedGap.writeAttempts == 0,
              "selected MBR gap bounds are reparsed and stale selections abort without writes");
        unregister_fake(index, changedGap);
    }

    {
        FakeDisk bounds(512, 16384);
        set_mbr_signature(bounds);
        index = register_fake(bounds, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, bounds, regions, regionCount);
        storage::CreatePartitionProbe probe = {};
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        storage::probe_create_partition(target, storage::PARTITION_SCHEME_MBR,
            regions[0], probe);
        storage::CreatePartitionRequest overlap = make_create_request(index,
            storage::PARTITION_SCHEME_MBR, regions[0], 2ull * 1024 * 1024,
            false, 0xAA);
        overlap.selectedRegion.startLba = 2048;
        overlap.selectedRegion.endLba = 4095;
        overlap.selectedRegion.sectorCount = 2048;
        overlap.selectedRegion.capacityBytes = 2048ull * 512;
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(overlap, createResult) ==
                  storage::CREATE_PARTITION_STALE_REGION && bounds.writeAttempts == 0,
              "overlap-shaped request cannot authorize space outside the validated gap model");
        storage::CreatePartitionRequest tooSmall = make_create_request(index,
            storage::PARTITION_SCHEME_MBR, regions[0],
            storage::CREATE_PARTITION_MINIMUM_BYTES - 1, false, 0xAB);
        check(storage::create_partition(tooSmall, createResult) ==
                  storage::CREATE_PARTITION_TOO_SMALL && bounds.writeAttempts == 0,
              "sub-minimum partition size is rejected by the storage layer");
        storage::CreatePartitionRequest tooLarge = make_create_request(index,
            storage::PARTITION_SCHEME_MBR, regions[0],
            probe.maximumBytes + 1024u * 1024u, false, 0xAC);
        check(storage::create_partition(tooLarge, createResult) ==
                  storage::CREATE_PARTITION_TOO_LARGE && bounds.writeAttempts == 0,
              "requested size above the revalidated maximum is rejected without rounding up");
        storage::CreatePartitionRequest badType = make_create_request(index,
            storage::PARTITION_SCHEME_MBR, regions[0], 2ull * 1024 * 1024,
            false, 0xAD);
        badType.partitionType = storage::CREATE_PARTITION_GPT_BASIC_DATA;
        check(storage::create_partition(badType, createResult) ==
                  storage::CREATE_PARTITION_UNSUPPORTED_TYPE && bounds.writeAttempts == 0,
              "unsupported partition types fail closed");
        unregister_fake(index, bounds);
    }

    {
        FakeDisk noAlignedSpace(512, 8192);
        set_mbr_signature(noAlignedSpace);
        set_mbr_partition(noAlignedSpace, 0, 0, 0x0C, 2048, 1024);
        index = register_fake(noAlignedSpace, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, noAlignedSpace, regions, regionCount);
        storage::CreatePartitionProbe probe = {};
        storage::TargetIdentity target = {};
        storage::capture_target_identity(index, target);
        check(storage::probe_create_partition(target, storage::PARTITION_SCHEME_MBR,
                  regions[0], probe) == storage::CREATE_PARTITION_NO_ALIGNED_SPACE,
              "gap too short to contain a 1 MiB-aligned partition is unavailable");
        unregister_fake(index, noAlignedSpace);
    }

    {
        FakeDisk mounted(512, 8192);
        set_mbr_signature(mounted);
        index = register_fake(mounted, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, mounted, regions, regionCount);
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_MBR, regions[0], 2ull * 1024 * 1024,
            false, 0xB0);
        storage::CreatePartitionResult createResult = {};
        vfs::test_set_mount(4, true, index, "/data");
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_MOUNTED && mounted.writeAttempts == 0,
              "mounted disk protection is preserved for partition-table writes");
        vfs::test_clear_mounts();
        unregister_fake(index, mounted);
    }

    {
        FakeDisk root(512, 8192);
        set_mbr_signature(root);
        index = register_fake(root, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, root, regions, regionCount);
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_MBR, regions[0], 2ull * 1024 * 1024,
            false, 0xB1);
        storage::CreatePartitionResult createResult = {};
        vfs::test_set_mount(5, true, index, "/");
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_ROOT_BACKING && root.writeAttempts == 0,
              "root backing disk remains protected from partition-table writes");
        vfs::test_clear_mounts();
        unregister_fake(index, root);
    }

    {
        FakeDisk boot(512, 8192);
        set_mbr_signature(boot);
        index = register_fake(boot, true, true, true, false, 0, 0,
            block::BOOT_PROVENANCE_BOOT_BACKING);
        storage::CreatePartitionRequest request = {};
        storage::capture_target_identity(index, request.targetSnapshot);
        request.requestedScheme = storage::PARTITION_SCHEME_MBR;
        request.useMaximumSize = true;
        request.partitionType = storage::CREATE_PARTITION_MBR_FAT32_LBA;
        request.expectedRegistryGeneration = request.targetSnapshot.registryGeneration;
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_BOOT_BACKING && boot.writeAttempts == 0,
              "boot device remains protected from partition-table writes");
        unregister_fake(index, boot);
    }

    {
        FakeDisk bootUnknown(512, 8192);
        set_mbr_signature(bootUnknown);
        index = register_fake(bootUnknown, true, true, true, false, 0, 0,
            block::BOOT_PROVENANCE_UNKNOWN);
        storage::CreatePartitionRequest request = {};
        storage::capture_target_identity(index, request.targetSnapshot);
        request.requestedScheme = storage::PARTITION_SCHEME_MBR;
        request.useMaximumSize = true;
        request.partitionType = storage::CREATE_PARTITION_MBR_FAT32_LBA;
        request.expectedRegistryGeneration = request.targetSnapshot.registryGeneration;
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_BOOT_IDENTITY_UNKNOWN &&
              bootUnknown.writeAttempts == 0,
              "unknown boot provenance fails closed for partition creation");
        unregister_fake(index, bootUnknown);
    }

    {
        FakeDisk readOnly(512, 8192);
        set_mbr_signature(readOnly);
        index = register_fake(readOnly, false, true, true);
        storage::CreatePartitionRequest request = {};
        storage::capture_target_identity(index, request.targetSnapshot);
        request.requestedScheme = storage::PARTITION_SCHEME_MBR;
        request.useMaximumSize = true;
        request.partitionType = storage::CREATE_PARTITION_MBR_FAT32_LBA;
        request.expectedRegistryGeneration = request.targetSnapshot.registryGeneration;
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_READ_ONLY && readOnly.writeAttempts == 0,
              "read-only disk is rejected before partition metadata writes");
        unregister_fake(index, readOnly);
    }

    {
        FakeDisk persistenceUnknown(512, 8192);
        set_mbr_signature(persistenceUnknown);
        index = register_fake(persistenceUnknown, true, false, false);
        storage::CreatePartitionRequest request = {};
        storage::capture_target_identity(index, request.targetSnapshot);
        request.requestedScheme = storage::PARTITION_SCHEME_MBR;
        request.useMaximumSize = true;
        request.partitionType = storage::CREATE_PARTITION_MBR_FAT32_LBA;
        request.expectedRegistryGeneration = request.targetSnapshot.registryGeneration;
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_DURABILITY_UNKNOWN &&
              persistenceUnknown.writeAttempts == 0,
              "unknown persistence cannot pass partition creation preflight");
        unregister_fake(index, persistenceUnknown);
    }

    {
        FakeDisk flushUnknown(512, 8192);
        set_mbr_signature(flushUnknown);
        index = register_fake(flushUnknown, true, true, false);
        storage::CreatePartitionRequest request = {};
        storage::capture_target_identity(index, request.targetSnapshot);
        request.requestedScheme = storage::PARTITION_SCHEME_MBR;
        request.useMaximumSize = true;
        request.partitionType = storage::CREATE_PARTITION_MBR_FAT32_LBA;
        request.expectedRegistryGeneration = request.targetSnapshot.registryGeneration;
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_DURABILITY_UNKNOWN &&
              flushUnknown.writeAttempts == 0,
              "unknown flush semantics reject creation before any write");
        unregister_fake(index, flushUnknown);
    }

    {
        FakeDisk generation(512, 8192);
        set_mbr_signature(generation);
        index = register_fake(generation, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, generation, regions, regionCount);
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_MBR, regions[0], 2ull * 1024 * 1024,
            false, 0xB2);
        FakeDisk unrelated(512, 128);
        const uint8_t unrelatedIndex = register_fake(unrelated);
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_REGISTRY_CHANGED &&
              generation.writeAttempts == 0,
              "registry generation change invalidates the captured target before writes");
        unregister_fake(unrelatedIndex, unrelated);
        unregister_fake(index, generation);
    }

    {
        FakeDisk replaced(512, 8192);
        set_mbr_signature(replaced);
        index = register_fake(replaced, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, replaced, regions, regionCount);
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_MBR, regions[0], 2ull * 1024 * 1024,
            false, 0xB3);
        unregister_fake(index, replaced);
        FakeDisk replacement(512, 8192);
        set_mbr_signature(replacement);
        const uint8_t replacementIndex = register_fake(replacement, true, true, true);
        storage::CreatePartitionResult createResult = {};
        check(replacementIndex == index &&
              storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_REGISTRY_CHANGED &&
              replacement.writeAttempts == 0,
              "slot replacement cannot redirect a stale create request to another disk");
        unregister_fake(replacementIndex, replacement);
    }

    {
        FakeDisk contended(512, 8192);
        set_mbr_signature(contended);
        index = register_fake(contended, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, contended, regions, regionCount);
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_MBR, regions[0], 2ull * 1024 * 1024,
            false, 0xB4);
        storage::StorageOperationLease held = {};
        storage::try_acquire_storage_operation(held);
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_OPERATION_BUSY &&
              contended.writeAttempts == 0 &&
              storage::release_storage_operation(held) &&
              !storage::storage_operation_active(),
              "partition creation shares operation-lock contention and does not start a second lock");
        unregister_fake(index, contended);
    }

    {
        FakeDisk largeMbr(512, 0x100000100ull, false);
        largeMbr.sparseMbr[510] = 0x55;
        largeMbr.sparseMbr[511] = 0xAA;
        index = register_fake(largeMbr, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        check(current_regions(index, largeMbr, regions, regionCount) &&
              regionCount == 1,
              "sparse fake MBR exposes addressable space on media above the 32-bit LBA ceiling");
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_MBR, regions[0], 0, true, 0xB5);
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_SUCCESS &&
              createResult.createdPartition.startLba == 2048 &&
              createResult.createdPartition.endLba == 0xFFFFFFFFull &&
              createResult.createdPartition.sectorCount <= 0xFFFFFFFFull &&
              read_u32(largeMbr.sparseMbr.data() + 446 + 8) == 2048 &&
              read_u32(largeMbr.sparseMbr.data() + 446 + 12) ==
                  createResult.createdPartition.sectorCount,
              "MBR creation clips ranges and sector counts to their 32-bit on-disk limits");
        unregister_fake(index, largeMbr);
    }

    {
        const uint32_t failureCalls[] = {1, 17, 66};
        const char* failureNames[] = {"first", "middle", "final"};
        for (size_t scenario = 0; scenario < 3; ++scenario) {
            FakeDisk failedWrite(512, 16384);
            build_empty_gpt(failedWrite);
            index = register_fake(failedWrite, true, true, true);
            storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
            uint16_t regionCount = 0;
            current_regions(index, failedWrite, regions, regionCount);
            std::vector<uint8_t> before = failedWrite.bytes;
            storage::CreatePartitionRequest request = make_create_request(index,
                storage::PARTITION_SCHEME_GPT, regions[0], 0, true,
                static_cast<uint8_t>(0xC0 + scenario));
            failedWrite.failWriteAtCall1 = failureCalls[scenario];
            storage::CreatePartitionResult createResult = {};
            const storage::CreatePartitionStatus status = storage::create_partition(
                request, createResult);
            char label[128];
            std::snprintf(label, sizeof(label),
                "%s GPT metadata write failure rolls back byte-for-byte and releases the lease",
                failureNames[scenario]);
            const storage::CreatePartitionStage expectedFailureStage =
                scenario == 2 ? storage::CREATE_PARTITION_STAGE_WRITE_PRIMARY_GPT
                              : storage::CREATE_PARTITION_STAGE_WRITE_BACKUP_GPT;
            check(status == storage::CREATE_PARTITION_IO_FAILED &&
                  createResult.rollbackAttempted && createResult.rollbackSucceeded &&
                  createResult.firstFailedStage == expectedFailureStage &&
                  createResult.lastStage == expectedFailureStage &&
                  createResult.failedOperation == block::OPERATION_WRITE &&
                  createResult.blockStatusValid &&
                  createResult.blockStatus == block::BLOCK_ERR_IO &&
                  createResult.flushAttempted &&
                  createResult.rollbackStage == storage::CREATE_PARTITION_STAGE_ROLLBACK_VERIFY &&
                  !createResult.finalStateUncertain && failedWrite.bytes == before &&
                  !storage::storage_operation_active(), label);
            unregister_fake(index, failedWrite);
        }
    }

    {
        FakeDisk flushFail(512, 16384);
        build_empty_gpt(flushFail);
        index = register_fake(flushFail, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, flushFail, regions, regionCount);
        std::vector<uint8_t> before = flushFail.bytes;
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_GPT, regions[0], 0, true, 0xC3);
        flushFail.failFlushAtCall = 2;
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_FLUSH_FAILED &&
              createResult.rollbackAttempted && createResult.rollbackSucceeded &&
              createResult.flushAttempted &&
              createResult.firstFailedStage == storage::CREATE_PARTITION_STAGE_FLUSH &&
              createResult.failedOperation == block::OPERATION_FLUSH &&
              createResult.rollbackFlushAttempted &&
              flushFail.bytes == before && !storage::storage_operation_active(),
              "post-write flush failure restores and verifies original GPT metadata");
        unregister_fake(index, flushFail);
    }

    {
        FakeDisk corruptVerification(512, 16384);
        build_empty_gpt(corruptVerification);
        index = register_fake(corruptVerification, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, corruptVerification, regions, regionCount);
        std::vector<uint8_t> before = corruptVerification.bytes;
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_GPT, regions[0], 0, true, 0xC4);
        corruptVerification.corruptWriteLbaOnce = 2;
        corruptVerification.corruptWritePending = true;
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_VERIFICATION_FAILED &&
              !createResult.verificationPassed && createResult.rollbackSucceeded &&
              corruptVerification.bytes == before,
              "normal-parser read-back failure triggers verified GPT rollback");
        unregister_fake(index, corruptVerification);
    }

    {
        FakeDisk rollbackFail(512, 16384);
        build_empty_gpt(rollbackFail);
        index = register_fake(rollbackFail, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, rollbackFail, regions, regionCount);
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_GPT, regions[0], 0, true, 0xC5);
        rollbackFail.failWriteAtCall1 = 1;
        rollbackFail.failWriteAtCall2 = 2;
        storage::CreatePartitionResult createResult = {};
        check(storage::create_partition(request, createResult) ==
                  storage::CREATE_PARTITION_ROLLBACK_FAILED &&
              createResult.rollbackAttempted && !createResult.rollbackSucceeded &&
              createResult.finalStateUncertain &&
              createResult.stage == storage::CREATE_PARTITION_STAGE_STATE_UNCERTAIN &&
              !storage::storage_operation_active(),
              "rollback failure reports uncertain state and releases the operation lease");
        unregister_fake(index, rollbackFail);
    }

    {
        FakeDisk removedDuringCreate(512, 16384);
        build_empty_gpt(removedDuringCreate);
        index = register_fake(removedDuringCreate, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, removedDuringCreate, regions, regionCount);
        storage::CreatePartitionRequest request = make_create_request(index,
            storage::PARTITION_SCHEME_GPT, regions[0], 0, true, 0xC6);
        removedDuringCreate.removeOnWriteAtCall = 2;
        storage::CreatePartitionResult createResult = {};
        const storage::CreatePartitionStatus createLossStatus =
            storage::create_partition(request, createResult);
        check(createLossStatus != storage::CREATE_PARTITION_SUCCESS &&
              removedDuringCreate.removed &&
              removedDuringCreate.writeAttempts == 2 &&
              !createResult.rollbackAttempted &&
              createResult.finalStateUncertain &&
              !storage::storage_operation_active() &&
              block::get_device(index) == nullptr,
              "removal during Create Partition stops writes, skips unavailable-media rollback and reports uncertain metadata");
        g_fakeDisks[removedDuringCreate.driverId] = nullptr;
    }

    {
        check(storage::FAT32_FORMAT_SCAN_BUFFER_MAX_BYTES == 1024u * 1024u &&
              storage::fat32_scan_batch_sectors(512u, 0u) == 2048u &&
              storage::fat32_scan_batch_sectors(512u, 64u * 1024u) == 128u &&
              storage::fat32_scan_batch_sectors(512u, 128u * 1024u) == 256u &&
              storage::fat32_scan_batch_sectors(512u, 1024u * 1024u) == 2048u,
              "scan batches use the one-MiB bound and honor common transfer caps");
        check(storage::fat32_scan_batch_sectors(4096u, 0u) == 256u &&
              storage::fat32_scan_batch_sectors(512u, 130000u) == 253u &&
              storage::fat32_scan_batch_sectors(512u, 511u) == 0u &&
              storage::fat32_scan_batch_sectors(256u, 0u) == 0u &&
              storage::fat32_scan_batch_sectors(8192u, 0u) == 0u,
              "scan batch calculation floors partial caps and rejects invalid sectors");
    }

    {
        storage::Fat32FormatGeometry smallGeometry = {};
        check(storage::calculate_fat32_format_geometry(2048, 70000, 512,
                  smallGeometry) == storage::FAT32_FORMAT_READY &&
              smallGeometry.sectorsPerCluster == 1 &&
              smallGeometry.clusterCount >= storage::FAT32_FORMAT_MIN_CLUSTERS &&
              storage::FAT32_FORMAT_ROLLBACK_MAX_BYTES <= 64,
              "minimum FAT32 geometry stays valid with a fixed-size rollback record");
        storage::Fat32FormatGeometry mediumGeometry = {};
        storage::Fat32FormatGeometry largerGeometry = {};
        check(storage::calculate_fat32_format_geometry(2048, 200000, 512,
                  mediumGeometry) == storage::FAT32_FORMAT_READY &&
              storage::calculate_fat32_format_geometry(2048, 400000, 512,
                  largerGeometry) == storage::FAT32_FORMAT_READY &&
              mediumGeometry.sectorsPerCluster == 2 &&
              largerGeometry.sectorsPerCluster == 4 &&
              mediumGeometry.clusterCount <= storage::FAT32_FORMAT_MAX_CLUSTERS &&
              largerGeometry.clusterCount <= storage::FAT32_FORMAT_MAX_CLUSTERS,
              "FAT32 cluster size grows by a deterministic power-of-two policy");
        storage::Fat32FormatGeometry rejectedGeometry = {};
        check(storage::calculate_fat32_format_geometry(2048, 60000, 512,
                  rejectedGeometry) == storage::FAT32_FORMAT_TOO_SMALL,
              "FAT32 layout rejects a volume below the minimum cluster count");
        storage::Fat32FormatGeometry minimumBoundary = {};
        check(storage::calculate_fat32_format_geometry(2048, 66580, 512,
                  rejectedGeometry) == storage::FAT32_FORMAT_TOO_SMALL &&
              storage::calculate_fat32_format_geometry(2048, 66581, 512,
                  minimumBoundary) == storage::FAT32_FORMAT_READY &&
              minimumBoundary.clusterCount == storage::FAT32_FORMAT_MIN_CLUSTERS,
              "FAT32 minimum cluster-count boundary is exact");
        storage::Fat32FormatGeometry minimum4Kn = {};
        check(storage::calculate_fat32_format_geometry(256, 65684, 4096,
                  rejectedGeometry) == storage::FAT32_FORMAT_TOO_SMALL &&
              storage::calculate_fat32_format_geometry(256, 65685, 4096,
                  minimum4Kn) == storage::FAT32_FORMAT_READY &&
              minimum4Kn.clusterCount == storage::FAT32_FORMAT_MIN_CLUSTERS &&
              minimum4Kn.sectorsPerCluster == 1 &&
              minimum4Kn.clusterSizeBytes == 4096 &&
              minimum4Kn.reservedSectorCount == 32 &&
              minimum4Kn.hiddenSectors == 256,
              "4Kn FAT32 minimum geometry retains 32 reserved sectors and represents hidden logical sectors");
        const uint64_t fourKnSectorCounts[] = {
            (3ull * 1024u * 1024u * 1024u) / 4096u,
            (4ull * 1024u * 1024u * 1024u) / 4096u,
            (10ull * 1024u * 1024u * 1024u) / 4096u,
            (32ull * 1024u * 1024u * 1024u) / 4096u,
            (64ull * 1024u * 1024u * 1024u) / 4096u,
            (128ull * 1024u * 1024u * 1024u) / 4096u,
        };
        bool fourKnGeometriesValid = true;
        storage::Fat32FormatGeometry fourGiBGeometry = {};
        for (uint64_t sectors : fourKnSectorCounts) {
            storage::Fat32FormatGeometry geometry = {};
            const storage::Fat32FormatStatus status =
                storage::calculate_fat32_format_geometry(256, sectors,
                    4096, geometry);
            const uint64_t fatCapacityEntries =
                static_cast<uint64_t>(geometry.fatSizeSectors) * 4096u / 4u;
            fourKnGeometriesValid = fourKnGeometriesValid &&
                status == storage::FAT32_FORMAT_READY &&
                geometry.bytesPerSector == 4096 &&
                geometry.sectorsPerCluster >= 1 &&
                geometry.sectorsPerCluster <= 8 &&
                (geometry.sectorsPerCluster &
                    (geometry.sectorsPerCluster - 1u)) == 0 &&
                geometry.clusterSizeBytes <= 32768u &&
                geometry.clusterSizeBytes ==
                    geometry.sectorsPerCluster * 4096u &&
                geometry.clusterCount >= storage::FAT32_FORMAT_MIN_CLUSTERS &&
                geometry.clusterCount <= storage::FAT32_FORMAT_MAX_CLUSTERS &&
                geometry.firstDataSector == 32u +
                    2u * geometry.fatSizeSectors &&
                fatCapacityEntries >=
                    static_cast<uint64_t>(geometry.clusterCount) + 2u;
            if (sectors == fourKnSectorCounts[1])
                fourGiBGeometry = geometry;
        }
        check(fourKnGeometriesValid &&
              fourGiBGeometry.clusterCount > 120000u &&
              storage::calculate_fat32_format_geometry(256, 70000, 1024,
                  rejectedGeometry) == storage::FAT32_FORMAT_UNSUPPORTED_SECTOR_SIZE &&
              storage::calculate_fat32_format_geometry(256, 70000, 2048,
                  rejectedGeometry) == storage::FAT32_FORMAT_UNSUPPORTED_SECTOR_SIZE,
              "4Kn 3–128 GiB layouts honor FAT capacity and a 32 KiB cluster ceiling; untested 1/2 KiB formats stay unsupported");
        storage::Fat32FormatGeometry eightTiBGeometry = {};
        const uint64_t eightTiBSectors =
            (8ull * 1024u * 1024u * 1024u * 1024u) / 4096u;
        check(storage::calculate_fat32_format_geometry(256,
                  eightTiBSectors, 4096, eightTiBGeometry) ==
                  storage::FAT32_FORMAT_READY &&
              eightTiBGeometry.totalSectors == eightTiBSectors &&
              eightTiBGeometry.clusterCount <=
                  storage::FAT32_FORMAT_MAX_CLUSTERS &&
              eightTiBGeometry.clusterSizeBytes <= 32768u,
              "largest tested representable 4Kn geometry stays within BPB sector and FAT32 cluster limits");
        check(storage::calculate_fat32_format_geometry(2048, 10000000, 512,
                  rejectedGeometry) == storage::FAT32_FORMAT_READY &&
              rejectedGeometry.sectorsPerCluster == 64 &&
              rejectedGeometry.clusterCount > 120000u,
              "FAT32 geometry accepts large volumes without capping FAT capacity");
        const uint64_t scalableSectorCounts[] = {
            (3ull * 1024u * 1024u * 1024u) / 512u,
            (4ull * 1024u * 1024u * 1024u) / 512u,
            (8ull * 1024u * 1024u * 1024u) / 512u,
            (16ull * 1024u * 1024u * 1024u) / 512u,
            (32ull * 1024u * 1024u * 1024u) / 512u,
            (64ull * 1024u * 1024u * 1024u) / 512u,
            (128ull * 1024u * 1024u * 1024u) / 512u,
        };
        bool scalableGeometriesValid = true;
        for (uint64_t sectors : scalableSectorCounts) {
            storage::Fat32FormatGeometry large = {};
            const storage::Fat32FormatStatus largeStatus =
                storage::calculate_fat32_format_geometry(2048, sectors, 512,
                                                           large);
            const uint64_t capacityEntries =
                static_cast<uint64_t>(large.fatSizeSectors) * 512u / 4u;
            scalableGeometriesValid = scalableGeometriesValid &&
                largeStatus == storage::FAT32_FORMAT_READY &&
                large.clusterCount >= storage::FAT32_FORMAT_MIN_CLUSTERS &&
                large.clusterCount <= storage::FAT32_FORMAT_MAX_CLUSTERS &&
                capacityEntries >= static_cast<uint64_t>(large.clusterCount) + 2u &&
                large.sectorsPerCluster != 0 &&
                (large.sectorsPerCluster & (large.sectorsPerCluster - 1u)) == 0 &&
                large.sectorsPerCluster <= 64u;
        }
        check(scalableGeometriesValid,
              "3–128 GiB FAT32 layouts have bounded, sufficient FAT capacity");
        const uint64_t oldLimitSectors = 32u + 2u * 938u +
            120000u * 64u;
        storage::Fat32FormatGeometry oldLimit = {};
        storage::Fat32FormatGeometry beyondOldLimit = {};
        check(storage::calculate_fat32_format_geometry(2048,
                  oldLimitSectors, 512, oldLimit) == storage::FAT32_FORMAT_READY &&
              oldLimit.sectorsPerCluster == 64u &&
              oldLimit.clusterCount == 120000u &&
              storage::calculate_fat32_format_geometry(2048,
                  oldLimitSectors + 64u, 512, beyondOldLimit) ==
                  storage::FAT32_FORMAT_READY &&
              beyondOldLimit.clusterCount == 120001u,
              "geometry accepts the former 120000-cluster boundary and the first cluster beyond it");
        check(storage::calculate_fat32_format_geometry(2048,
                  static_cast<uint64_t>(UINT32_MAX) + 1u, 512,
                  rejectedGeometry) == storage::FAT32_FORMAT_LAYOUT_OVERFLOW,
              "FAT32 geometry rejects totals beyond the BPB 32-bit sector field");
        check(storage::calculate_fat32_format_geometry(UINT64_MAX - 10u, 70000, 512,
                  rejectedGeometry) == storage::FAT32_FORMAT_LAYOUT_OVERFLOW,
              "FAT32 geometry rejects absolute partition end-LBA overflow");

        char normalized[11];
        check(storage::normalize_fat32_volume_label("data-01", normalized) ==
                  storage::FAT32_FORMAT_READY &&
              std::memcmp(normalized, "DATA-01    ", 11) == 0 &&
              storage::normalize_fat32_volume_label("12345678901", normalized) ==
                  storage::FAT32_FORMAT_READY &&
              storage::normalize_fat32_volume_label("", normalized) ==
                  storage::FAT32_FORMAT_READY && normalized[0] == ' ' &&
              storage::normalize_fat32_volume_label("bad/name", normalized) ==
                  storage::FAT32_FORMAT_LABEL_INVALID,
              "FAT labels normalize case, allow blank and 11 characters, and reject separators");
    }

    {
        const uint32_t partitionSectors = 70000u;
        const uint32_t maxReadBytes = 128u * 1024u;

        FakeDisk readOnlyJobDisk(512, 90000);
        set_mbr_signature(readOnlyJobDisk);
        set_mbr_partition(readOnlyJobDisk, 0, 0, 0x0C, 2048,
                          partitionSectors);
        const uint8_t readOnlyJobIndex = register_fake(readOnlyJobDisk,
            false, true, true, false, 0, maxReadBytes);
        storage::PartitionTableModel readOnlyJobTable = {};
        storage::PartitionEntry readOnlyJobPartition = {};
        const bool readOnlyJobParsed = parse_first_partition(
            readOnlyJobIndex, readOnlyJobTable, readOnlyJobPartition);
        storage::Fat32FormatJob readOnlyJob = {};
        const storage::Fat32FormatJobState readOnlyJobState =
            storage::begin_fat32_format_job(readOnlyJob,
                make_format_request(readOnlyJobIndex, readOnlyJobPartition,
                    "READONLY", 0xD33F0006u));
        check(readOnlyJobParsed && readOnlyJobState ==
                  storage::FAT32_FORMAT_JOB_FAILED &&
              readOnlyJob.result.status == storage::FAT32_FORMAT_READ_ONLY &&
              readOnlyJob.result.scanReadRequests == 0 &&
              !readOnlyJob.result.scanCoverageComplete &&
              readOnlyJobDisk.writeAttempts == 0 &&
              readOnlyJobDisk.flushes == 0 &&
              !storage::storage_operation_active(),
              "cooperative FAT32 Format rejects read-only media before Scanning, scan I/O, writes, or Flush and releases its lease");
        unregister_fake(readOnlyJobIndex, readOnlyJobDisk);

        FakeDisk cooperative(512, 90000);
        set_mbr_signature(cooperative);
        set_mbr_partition(cooperative, 0, 0, 0x0C, 2048,
                          partitionSectors);
        const uint8_t cooperativeIndex = register_fake(cooperative, true,
            true, true, false, 0, maxReadBytes);
        storage::PartitionTableModel cooperativeTable = {};
        storage::PartitionEntry cooperativePartition = {};
        const bool cooperativeParsed = parse_first_partition(cooperativeIndex,
            cooperativeTable, cooperativePartition);
        storage::Fat32FormatRequest cooperativeRequest = make_format_request(
            cooperativeIndex, cooperativePartition, "JOB", 0xD33F0001u);

        storage::Fat32FormatJob beforeFirstIo = {};
        const storage::Fat32FormatJobState beforeFirstState =
            storage::begin_fat32_format_job(beforeFirstIo, cooperativeRequest);
        const uint32_t scanReadsBeforeCancel =
            beforeFirstIo.result.scanReadRequests;
        const bool canceledBeforeFirstIo = storage::cancel_fat32_format_job(
            beforeFirstIo);
        check(cooperativeParsed && beforeFirstState ==
                  storage::FAT32_FORMAT_JOB_SCANNING && canceledBeforeFirstIo &&
              scanReadsBeforeCancel == 0 &&
              beforeFirstIo.state == storage::FAT32_FORMAT_JOB_CANCELED &&
              !beforeFirstIo.result.scanCoverageComplete &&
              cooperative.writeAttempts == 0 && cooperative.flushes == 0 &&
              !storage::storage_operation_active(),
              "cooperative blank format cancels before scan I/O without writes, Flush, or a retained lease");

        storage::Fat32FormatJob midScan = {};
        storage::Fat32FormatRequest mutableSelection = cooperativeRequest;
        const storage::Fat32FormatJobState midState =
            storage::begin_fat32_format_job(midScan, mutableSelection);
        const storage::TargetIdentity boundTarget = midScan.request.targetSnapshot;
        mutableSelection.targetSnapshot.globalIndex = 0xFE;
        mutableSelection.partitionSnapshot.startLba += 1u;
        const storage::Fat32FormatJobState oneStep =
            storage::step_fat32_format_job(midScan);
        const uint64_t midProgress = midScan.result.scanBytesRead;
        const storage::Fat32FormatJobState duplicateBegin =
            storage::begin_fat32_format_job(midScan, mutableSelection);
        const bool midCanceled = storage::cancel_fat32_format_job(midScan);
        check(midState == storage::FAT32_FORMAT_JOB_SCANNING &&
              oneStep == storage::FAT32_FORMAT_JOB_SCANNING &&
              duplicateBegin == storage::FAT32_FORMAT_JOB_SCANNING &&
              midProgress > 0 &&
              midScan.request.targetSnapshot.registrationId ==
                  boundTarget.registrationId &&
              midScan.request.partitionSnapshot.startLba ==
                  cooperativePartition.startLba && midCanceled &&
              midScan.result.status == storage::FAT32_FORMAT_CANCELED &&
              !midScan.result.scanCoverageComplete &&
              cooperative.writeAttempts == 0 && cooperative.flushes == 0 &&
              !storage::storage_operation_active(),
              "cooperative scan holds immutable target binding and cancels at a bounded I/O boundary");

        storage::Fat32FormatJob beforeCommit = {};
        storage::begin_fat32_format_job(beforeCommit, cooperativeRequest);
        while (beforeCommit.state == storage::FAT32_FORMAT_JOB_SCANNING)
            storage::step_fat32_format_job(beforeCommit);
        const bool reachedCommitBoundary = beforeCommit.state ==
            storage::FAT32_FORMAT_JOB_READY_TO_COMMIT &&
            beforeCommit.result.scanCoverageComplete &&
            beforeCommit.result.scanZeroVerifiedSectors == partitionSectors &&
            beforeCommit.result.scanProgressPercent == 100u;
        storage::Fat32FormatJob competingJob = {};
        const storage::Fat32FormatJobState competingState =
            storage::begin_fat32_format_job(competingJob, cooperativeRequest);
        const bool boundaryCanceled =
            storage::cancel_fat32_format_job(beforeCommit);
        check(reachedCommitBoundary && boundaryCanceled &&
              competingState == storage::FAT32_FORMAT_JOB_FAILED &&
              competingJob.result.status == storage::FAT32_FORMAT_OPERATION_BUSY &&
              beforeCommit.state == storage::FAT32_FORMAT_JOB_CANCELED &&
              cooperative.writeAttempts == 0 && cooperative.flushes == 0 &&
              !storage::storage_operation_active(),
              "cancellation after the final blank read wins before metadata commit and discards KnownZero evidence");

        uint8_t* nonzero = sector(cooperative,
            cooperativePartition.startLba + maxReadBytes / 512u);
        nonzero[37] = 0xA5;
        storage::Fat32FormatJob nonblankJob = {};
        storage::begin_fat32_format_job(nonblankJob, cooperativeRequest);
        while (nonblankJob.state == storage::FAT32_FORMAT_JOB_SCANNING)
            storage::step_fat32_format_job(nonblankJob);
        const bool stoppedAtNonzero = nonblankJob.state ==
                storage::FAT32_FORMAT_JOB_FAILED &&
            nonblankJob.result.status ==
                storage::FAT32_FORMAT_AMBIGUOUS_EXISTING_DATA &&
            nonblankJob.result.scanFirstNonzeroRelativeLba ==
                maxReadBytes / 512u && !nonblankJob.result.scanCoverageComplete &&
            cooperative.writeAttempts == 0 && cooperative.flushes == 0;
        nonzero[37] = 0;
        check(stoppedAtNonzero,
              "cooperative blank scan stops at the first nonzero transfer without a formatter write or Flush");

        storage::Fat32FormatJob retryJob = {};
        storage::begin_fat32_format_job(retryJob, cooperativeRequest);
        uint64_t previousBytes = 0;
        uint8_t previousPercent = 0;
        uint32_t progressUpdates = 0;
        bool monotonic = true;
        while (retryJob.state == storage::FAT32_FORMAT_JOB_SCANNING) {
            storage::step_fat32_format_job(retryJob);
            monotonic = monotonic &&
                retryJob.result.scanBytesRead >= previousBytes &&
                retryJob.result.scanProgressPercent >= previousPercent &&
                retryJob.result.scanProgressPercent <= 100u;
            if (retryJob.result.scanBytesRead != previousBytes) ++progressUpdates;
            previousBytes = retryJob.result.scanBytesRead;
            previousPercent = retryJob.result.scanProgressPercent;
        }
        const uint64_t expectedScanBytes =
            static_cast<uint64_t>(partitionSectors) * 512u;
        const bool exactCoverage = retryJob.state ==
                storage::FAT32_FORMAT_JOB_READY_TO_COMMIT &&
            retryJob.result.scanCoverageComplete &&
            retryJob.result.scanBytesRead == expectedScanBytes &&
            retryJob.result.scanZeroVerifiedSectors == partitionSectors &&
            retryJob.result.scanProgressPercent == 100u &&
            retryJob.result.scanLargestRequestBytes <=
                storage::FAT32_FORMAT_SCAN_BUFFER_MAX_BYTES;
        cooperative.cancelFormatJobOnWrite = &retryJob;
        while (retryJob.state == storage::FAT32_FORMAT_JOB_READY_TO_COMMIT)
            storage::step_fat32_format_job(retryJob);
        check(monotonic && exactCoverage && progressUpdates > 1 &&
              retryJob.state == storage::FAT32_FORMAT_JOB_COMPLETED &&
              retryJob.result.status == storage::FAT32_FORMAT_SUCCESS &&
              retryJob.result.verificationPassed &&
              cooperative.cancelOnWriteRejected &&
              retryJob.result.writeAttempted && retryJob.result.flushAttempted &&
              retryJob.request.targetSnapshot.registrationId ==
                  cooperativeRequest.targetSnapshot.registrationId,
              "retry after cancellation completes with exact progress; cancel is rejected after publication starts and Flush verification completes");
        check(sizeof(storage::Fat32FormatJob) < 2048u,
              "cooperative format job state remains below the 2 KiB bound");
        unregister_fake(cooperativeIndex, cooperative);
    }

    {
        FakeDisk fourKn(4096, 71000, false);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        uint8_t index = 0xFF;
        const bool parsed = setup_4kn_mbr_fixture(fourKn, index, table,
                                                   partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "FOURKN", 0xD33F0002u);
        storage::Fat32FormatJob job = {};
        const storage::Fat32FormatJobState begin =
            storage::begin_fat32_format_job(job, request);
        uint64_t previous = 0;
        bool monotonic = true;
        while (job.state == storage::FAT32_FORMAT_JOB_SCANNING) {
            storage::step_fat32_format_job(job);
            monotonic = monotonic && job.result.scanBytesRead >= previous;
            previous = job.result.scanBytesRead;
        }
        const uint64_t expected =
            static_cast<uint64_t>(partition.sectorCount) * 4096u;
        const bool complete = parsed && begin ==
                storage::FAT32_FORMAT_JOB_SCANNING && monotonic &&
            job.state == storage::FAT32_FORMAT_JOB_READY_TO_COMMIT &&
            job.result.scanCoverageComplete &&
            job.result.scanBytesRead == expected &&
            job.result.scanZeroVerifiedSectors == partition.sectorCount &&
            job.result.scanProgressPercent == 100u &&
            job.result.scanLargestRequestBytes <=
                storage::FAT32_FORMAT_SCAN_BUFFER_MAX_BYTES &&
            storage::cancel_fat32_format_job(job) &&
            fourKn.writeAttempts == 0 && fourKn.flushes == 0;
        check(complete,
              "4Kn cooperative scan preserves full exact byte coverage and cancellation boundary");
        unregister_fake(index, fourKn);
    }

    {
        const uint32_t partitionSectors = 70000u;
        const uint32_t maxReadBytes = 128u * 1024u;
        const uint32_t maxReadSectors = maxReadBytes / 512u;
        FakeDisk completionRace(512, 90000);
        set_mbr_signature(completionRace);
        set_mbr_partition(completionRace, 0, 0, 0x0C, 2048,
                          partitionSectors);
        const uint8_t index = register_fake(completionRace, true, true, true,
            false, 0, maxReadBytes);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        const bool parsed = parse_first_partition(index, table, partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "RACE", 0xD33F0004u);
        storage::Fat32FormatJob job = {};
        storage::begin_fat32_format_job(job, request);
        const uint64_t finalRelative =
            ((partitionSectors - 1u) / maxReadSectors) * maxReadSectors;
        completionRace.cancelFormatJobOnRead = &job;
        completionRace.cancelFormatJobOnReadLba =
            partition.startLba + finalRelative;
        while (job.state == storage::FAT32_FORMAT_JOB_SCANNING)
            storage::step_fat32_format_job(job);
        check(parsed && job.state == storage::FAT32_FORMAT_JOB_CANCELED &&
              job.result.status == storage::FAT32_FORMAT_CANCELED &&
              !job.result.scanCoverageComplete &&
              !job.result.verificationPassed && completionRace.writeAttempts == 0 &&
              completionRace.flushes == 0 &&
              !storage::storage_operation_active(),
              "cancel requested during the final scan transfer wins before KnownZero publication and formatter commit");
        unregister_fake(index, completionRace);
    }

    {
        const uint32_t maxReadBytes = 128u * 1024u;
        const uint32_t maxReadSectors = maxReadBytes / 512u;
        FakeDisk removed(512, 90000);
        FakeDisk replacement(512, 90000, false);
        set_mbr_signature(removed);
        set_mbr_partition(removed, 0, 0, 0x0C, 2048, 70000u);
        const uint8_t index = register_fake(removed, true, true, true,
            false, 0, maxReadBytes);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        const bool parsed = parse_first_partition(index, table, partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "REMOVE", 0xD33F0003u);
        removed.removeOnScanReadLba = partition.startLba + maxReadSectors;
        removed.removeOnScanReadMinCount = maxReadSectors;
        removed.replacementDuringScan = &replacement;
        storage::Fat32FormatJob job = {};
        storage::begin_fat32_format_job(job, request);
        while (job.state == storage::FAT32_FORMAT_JOB_SCANNING)
            storage::step_fat32_format_job(job);
        const bool safeRemoval = parsed && job.state ==
                storage::FAT32_FORMAT_JOB_FAILED &&
            job.result.status == storage::FAT32_FORMAT_READ_UNAVAILABLE &&
            removed.removed && removed.duplicateRemovalResult &&
            removed.replacementRegisteredDuringScan &&
            replacement.registrationId != request.targetSnapshot.registrationId &&
            replacement.sectorCount == removed.sectorCount &&
            replacement.reads == 0 && !job.result.scanCoverageComplete &&
            removed.writeAttempts == 0 && removed.flushes == 0 &&
            !storage::storage_operation_active();
        check(safeRemoval,
              "removal during a synchronous pending scan read settles once; duplicate invalidation is safe and the terminal old job never scans or writes a same-geometry replacement");
        set_mbr_signature(replacement);
        set_mbr_partition(replacement, 0, 0, 0x0C, 2048, 70000u);
        storage::Fat32FormatJob replacementJob = {};
        const storage::Fat32FormatJobState replacementBegin =
            storage::begin_fat32_format_job(replacementJob,
                make_format_request(removed.replacementIndex, partition,
                    "REPLACE", 0xD33F0005u));
        const bool replacementRequiresFreshScan = replacementBegin ==
                storage::FAT32_FORMAT_JOB_SCANNING &&
            replacementJob.result.scanBytesRead == 0 &&
            replacementJob.request.targetSnapshot.registrationId ==
                replacement.registrationId &&
            storage::cancel_fat32_format_job(replacementJob) &&
            replacementJob.state == storage::FAT32_FORMAT_JOB_CANCELED &&
            replacement.writeAttempts == 0 && replacement.flushes == 0;
        if (!replacementRequiresFreshScan) std::fprintf(stderr,
            "DEBUG replacement begin=%u result=%u bytes=%llu active=%d reg=%llu id=%llu read=%u\n",
            static_cast<unsigned>(replacementBegin),
            static_cast<unsigned>(replacementJob.result.status),
            static_cast<unsigned long long>(replacementJob.result.scanBytesRead),
            storage::storage_operation_active(),
            static_cast<unsigned long long>(replacementJob.request.targetSnapshot.registrationId),
            static_cast<unsigned long long>(replacement.registrationId), replacement.reads);
        check(replacementRequiresFreshScan,
              "same-geometry replacement starts a fresh scan and cannot reuse the removed incarnation's KnownZero authorization");
        if (removed.replacementIndex != 0xFF)
            (void)unregister_fake(removed.replacementIndex, replacement);
        else
            g_fakeDisks[replacement.driverId] = nullptr;
        g_fakeDisks[removed.driverId] = nullptr;
    }

    {
        const uint32_t partitionSectors = 70000u;
        const uint32_t maxReadBytes = 128u * 1024u;
        const uint32_t maxReadSectors = maxReadBytes / 512u;
        FakeDisk scanFailures(512, 90000);
        set_mbr_signature(scanFailures);
        set_mbr_partition(scanFailures, 0, 0, 0x0C, 2048,
                          partitionSectors);
        const uint8_t index = register_fake(scanFailures, true, true, true,
            false, 0, maxReadBytes);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        const bool parsed = parse_first_partition(index, table, partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "", 0xD23F0001u);
        const uint64_t scanStart = partition.startLba;
        const uint64_t midRelative =
            (static_cast<uint64_t>(partitionSectors / 2u) /
             maxReadSectors) * maxReadSectors;
        const uint64_t finalRelative =
            (static_cast<uint64_t>(partitionSectors - 1u) /
             maxReadSectors) * maxReadSectors;
        const uint64_t failingLbas[] = {
            scanStart,
            scanStart + midRelative,
            scanStart + finalRelative,
        };
        const uint64_t expectedRelative[] = {0u, midRelative, finalRelative};
        const uint32_t expectedRequestCounts[] = {
            1u,
            static_cast<uint32_t>(midRelative / maxReadSectors) + 1u,
            static_cast<uint32_t>(finalRelative / maxReadSectors) + 1u,
        };
        bool failuresStoppedBeforeWrites = parsed;
        bool mountWasBlocked = false;
        bool timeoutStoppedBeforeWrites = false;
        for (uint8_t i = 0; i < 3u; ++i) {
            scanFailures.failReadAtLba = failingLbas[i];
            scanFailures.failReadAtLbaMinCount = 5u;
            scanFailures.failReadStatus = i == 1u
                ? block::BLOCK_ERR_TIMEOUT : block::BLOCK_ERR_IO;
            scanFailures.attemptMountDuringScanRead = i == 1u;
            storage::Fat32FormatResult result = {};
            const storage::Fat32FormatStatus status =
                storage::format_fat32_partition(request, result);
            failuresStoppedBeforeWrites = failuresStoppedBeforeWrites &&
                status == storage::FAT32_FORMAT_READ_UNAVAILABLE &&
                result.existingState == storage::FAT32_EXISTING_UNREADABLE &&
                !result.scanCoverageComplete &&
                result.scanZeroVerifiedSectors == expectedRelative[i] &&
                result.scanRelativeLba == expectedRelative[i] &&
                result.scanCurrentLba == failingLbas[i] &&
                result.scanReadRequests == expectedRequestCounts[i] &&
                scanFailures.writeAttempts == 0 &&
                scanFailures.writeLog.empty();
            if (i == 1u)
                timeoutStoppedBeforeWrites =
                    result.blockStatusValid &&
                    result.blockStatus == block::BLOCK_ERR_TIMEOUT &&
                    scanFailures.writeAttempts == 0 &&
                    scanFailures.writeLog.empty();
            if (i == 1u)
                mountWasBlocked = scanFailures.mountAttemptError ==
                    vfs::PARTITION_MOUNT_OPERATION_BUSY;
            scanFailures.failReadAtLba = UINT64_MAX;
            scanFailures.failReadAtLbaMinCount = 0;
            scanFailures.failReadStatus = block::BLOCK_ERR_IO;
        }
        check(failuresStoppedBeforeWrites,
              "first, middle-timeout, and final scan read failures abort before formatting writes");
        check(timeoutStoppedBeforeWrites,
              "a scan timeout is retained in diagnostics and cannot fall through to formatting");
        check(mountWasBlocked,
              "VFS partition mounts are rejected while the blank scan holds the operation lease");

        const uint64_t finalReadStart = scanStart + finalRelative;
        scanFailures.mutatePartitionOnReadLba = finalReadStart;
        scanFailures.mutatePartitionStartTo = scanStart + 1u;
        storage::Fat32FormatResult changedDuringScan = {};
        const storage::Fat32FormatStatus changedStatus =
            storage::format_fat32_partition(request, changedDuringScan);
        check(changedStatus == storage::FAT32_FORMAT_PARTITION_IDENTITY_CHANGED &&
              changedDuringScan.scanCoverageComplete &&
              changedDuringScan.scanZeroVerifiedSectors == partitionSectors &&
              scanFailures.writeAttempts == 0 &&
              scanFailures.writeLog.empty(),
              "post-scan partition revalidation invalidates blank proof before the first write");
        unregister_fake(index, scanFailures);
    }

    {
        const uint32_t partitionSectors = 70000u;
        const uint32_t maxReadBytes = 128u * 1024u;
        const uint32_t maxReadSectors = maxReadBytes / 512u;
        FakeDisk removedDuringScan(512, 90000);
        FakeDisk replacement(512, 90000, false);
        set_mbr_signature(removedDuringScan);
        set_mbr_partition(removedDuringScan, 0, 0, 0x0C, 2048,
                          partitionSectors);
        const uint8_t index = register_fake(removedDuringScan, true, true,
            true, false, 0, maxReadBytes);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        const bool parsed = parse_first_partition(index, table, partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "", 0xD23F0002u);
        const uint64_t removalLba = partition.startLba + maxReadSectors;
        removedDuringScan.removeOnScanReadLba = removalLba;
        removedDuringScan.removeOnScanReadMinCount = maxReadSectors;
        removedDuringScan.replacementDuringScan = &replacement;
        storage::Fat32FormatResult result = {};
        const storage::Fat32FormatStatus status =
            storage::format_fat32_partition(request, result);
        block::BlockDevice replacementDevice = {};
        const bool replacementIdentityFresh =
            removedDuringScan.replacementRegisteredDuringScan &&
            removedDuringScan.replacementIndex != 0xFF &&
            removedDuringScan.replacementIndex != index &&
            replacement.registrationId != request.targetSnapshot.registrationId &&
            block::copy_device(removedDuringScan.replacementIndex,
                               replacementDevice) &&
            replacementDevice.registrationId == replacement.registrationId;
        check(parsed && status == storage::FAT32_FORMAT_READ_UNAVAILABLE &&
              removedDuringScan.removed && replacementIdentityFresh &&
              replacement.reads == 0 && !result.scanCoverageComplete &&
              result.scanReadRequests == 2u &&
              result.scanZeroVerifiedSectors == maxReadSectors &&
              result.scanCurrentLba == removalLba &&
              removedDuringScan.writeAttempts == 0 &&
              removedDuringScan.writeLog.empty() &&
              !storage::storage_operation_active(),
              "removal during a scan aborts the pinned incarnation and never reads a replacement or writes metadata");
        if (removedDuringScan.replacementIndex != 0xFF)
            (void)unregister_fake(removedDuringScan.replacementIndex,
                                  replacement);
        else
            g_fakeDisks[replacement.driverId] = nullptr;
        g_fakeDisks[removedDuringScan.driverId] = nullptr;
    }

    {
        const uint32_t largePartitionSectors =
            static_cast<uint32_t>(10ull * 1024u * 1024u * 1024u / 512u);
        const uint64_t largeDiskSectors =
            static_cast<uint64_t>(largePartitionSectors) + 4096u;
        FakeDisk largeSparse(512, largeDiskSectors, false);
        set_mbr_signature(largeSparse);
        set_mbr_partition(largeSparse, 0, 0, 0x0C, 2048,
                          largePartitionSectors);
        const uint64_t partitionEnd =
            2048ull + largePartitionSectors - 1u;
        std::memset(sector(largeSparse, 2047), 0xA7, 512);
        std::memset(sector(largeSparse, partitionEnd + 1), 0x5C, 512);
        const uint8_t largeIndex = register_fake(largeSparse, true, true,
            true, false, 0, 1024u * 1024u);
        storage::PartitionTableModel largeTable = {};
        storage::PartitionEntry largePartition = {};
        const bool largeParsed = parse_first_partition(
            largeIndex, largeTable, largePartition);
        storage::Fat32FormatRequest largeRequest = make_format_request(
            largeIndex, largePartition, "", 0xD22F3201u);
        largeSparse.writeLog.clear();
        storage::Fat32FormatResult largeResult = {};
        const storage::Fat32FormatStatus largeFormatStatus =
            storage::format_fat32_partition(largeRequest, largeResult);
        bool writesInside = true;
        for (const FakeWriteRecord& write : largeSparse.writeLog) {
            if (write.count != 1 || write.lba < largePartition.startLba ||
                write.lba > largePartition.endLba) writesInside = false;
        }
        check(largeParsed && largeFormatStatus == storage::FAT32_FORMAT_SUCCESS &&
              largeResult.scanCoverageComplete &&
              largeResult.scanZeroVerifiedSectors == largePartitionSectors &&
              largeResult.scanBytesRead ==
                  static_cast<uint64_t>(largePartitionSectors) * 512u &&
              largeResult.scanReadRequests == 10240u &&
              largeResult.scanLargestRequestBytes == 1024u * 1024u &&
              largeResult.scanSmallestRequestBytes == 1024u * 1024u &&
              largeResult.geometry.totalSectors == largePartitionSectors &&
              largeResult.geometry.clusterCount > 120000u &&
              largeResult.geometry.fatSizeSectors > 120000u / 64u &&
              largeSparse.writeLog.size() == 6 && writesInside &&
              largeResult.rollbackEntryCount == 6 &&
              largeResult.rollbackRecordBytes == 48 &&
              largeResult.rollbackRecordBytes <=
                  storage::FAT32_FORMAT_ROLLBACK_MAX_BYTES &&
              independent_verify_fat32(largeSparse, largePartition, "",
                                       0xD22F3201u) &&
              std::all_of(sector(largeSparse, 2047),
                          sector(largeSparse, 2047) + 512,
                          [](uint8_t v) { return v == 0xA7; }) &&
              std::all_of(sector(largeSparse, partitionEnd + 1),
                          sector(largeSparse, partitionEnd + 1) + 512,
                          [](uint8_t v) { return v == 0x5C; }),
              "10 GiB sparse media formats with bounded metadata writes and unchanged canaries");

        uint8_t* fsInfo = sector(largeSparse, largePartition.startLba + 1);
        uint8_t* backupFsInfo =
            sector(largeSparse, largePartition.startLba + 7);
        write_u32(fsInfo + 492, 120001u);
        write_u32(backupFsInfo + 492, 120001u);
        fs_fat::FATVolume largeVolume = {};
        const bool highHintMounted = fs_fat::test_probe_fat32_volume(
            largeIndex, largePartition.startLba, largeVolume);
        const uint32_t allocated =
            fs_fat::test_allocate_fat32_cluster(largeVolume);
        const uint32_t highCluster = 250000u;
        const uint32_t distantCluster = 65525u;
        const uint64_t highEntryBytes =
            static_cast<uint64_t>(highCluster) * 4u;
        const uint64_t highFatSector =
            largePartition.startLba + largeVolume.reservedSectors +
            highEntryBytes / 512u;
        const uint32_t highEntryOffset =
            static_cast<uint32_t>(highEntryBytes % 512u);
        const uint64_t distantEntryBytes =
            static_cast<uint64_t>(distantCluster) * 4u;
        const uint64_t distantFatSector =
            largePartition.startLba + largeVolume.reservedSectors +
            distantEntryBytes / 512u;
        const uint32_t distantEntryOffset =
            static_cast<uint32_t>(distantEntryBytes % 512u);
        (void)sector(largeSparse, highFatSector);
        (void)sector(largeSparse,
            highFatSector + largeVolume.fatSizeSectors);
        (void)sector(largeSparse, distantFatSector);
        (void)sector(largeSparse,
            distantFatSector + largeVolume.fatSizeSectors);
        uint8_t* highPrimary = sector(largeSparse, highFatSector);
        uint8_t* highMirror = sector(largeSparse,
            highFatSector + largeVolume.fatSizeSectors);
        write_u32(highPrimary + highEntryOffset, 0xA0000000u);
        write_u32(highMirror + highEntryOffset, 0xA0000000u);
        const block::Status chainFirstWrite = fs_fat::test_write_fat32_entry(
            largeVolume, distantCluster, allocated);
        const block::Status chainMiddleWrite = fs_fat::test_write_fat32_entry(
            largeVolume, allocated, highCluster);
        const block::Status highWriteStatus = fs_fat::test_write_fat32_entry(
            largeVolume, highCluster, 0x0FFFFFFFu);
        const uint32_t lastCluster = largeVolume.totalDataClusters + 1u;
        const block::Status lastWriteStatus = fs_fat::test_write_fat32_entry(
            largeVolume, lastCluster, 0x0FFFFFFFu);
        const uint64_t lastEntryBytes = static_cast<uint64_t>(lastCluster) * 4u;
        const uint64_t lastFatSector =
            largePartition.startLba + largeVolume.reservedSectors +
            lastEntryBytes / 512u;
        uint8_t primaryReadback[512], mirrorReadback[512];
        const bool mirrorsAgree =
            fake_sector_copy(largeSparse, distantFatSector, primaryReadback) &&
            fake_sector_copy(largeSparse,
                distantFatSector + largeVolume.fatSizeSectors,
                mirrorReadback) &&
            std::memcmp(primaryReadback, mirrorReadback, 512) == 0 &&
            fake_sector_copy(largeSparse, highFatSector, primaryReadback) &&
            fake_sector_copy(largeSparse,
                highFatSector + largeVolume.fatSizeSectors, mirrorReadback) &&
            std::memcmp(primaryReadback, mirrorReadback, 512) == 0 &&
            fake_sector_copy(largeSparse, lastFatSector, primaryReadback) &&
            fake_sector_copy(largeSparse,
                lastFatSector + largeVolume.fatSizeSectors, mirrorReadback) &&
            std::memcmp(primaryReadback, mirrorReadback, 512) == 0;
        const bool distantChainValid =
            chainFirstWrite == block::BLOCK_OK &&
            chainMiddleWrite == block::BLOCK_OK &&
            highWriteStatus == block::BLOCK_OK &&
            fs_fat::test_fat32_next_cluster(largeVolume, distantCluster) ==
                allocated &&
            fs_fat::test_fat32_next_cluster(largeVolume, allocated) ==
                highCluster &&
            fs_fat::test_fat32_next_cluster(largeVolume, highCluster) ==
                0x0FFFFFFFu &&
            !fs_fat::test_fat32_chain_cycle_detected(
                largeVolume, distantCluster, 8);
        const bool farCycleWrite = fs_fat::test_write_fat32_entry(
            largeVolume, highCluster, distantCluster) == block::BLOCK_OK;
        const bool farCycleDetected = farCycleWrite &&
            fs_fat::test_fat32_chain_cycle_detected(
                largeVolume, distantCluster, 8);
        const bool farCycleRestored = fs_fat::test_write_fat32_entry(
            largeVolume, highCluster, 0x0FFFFFFFu) == block::BLOCK_OK;
        check(highHintMounted && largeVolume.nextFreeCluster == 120002u &&
              allocated == 120001u && distantChainValid,
              "FSInfo hint allocates at 120001 and traverses a valid chain across distant FAT sectors");
        check(farCycleDetected && farCycleRestored,
              "FAT cycle detection catches a loop spanning distant FAT sectors");
        check(highWriteStatus == block::BLOCK_OK &&
              fs_fat::test_fat32_next_cluster(largeVolume, highCluster) ==
                  0x0FFFFFFFu &&
              read_u32(sector(largeSparse, highFatSector) + highEntryOffset) ==
                  (0xA0000000u | 0x0FFFFFFFu),
              "high FAT entry retains its checked offset and reserved high bits");
        check(read_u32(primaryReadback +
                  static_cast<uint32_t>(lastEntryBytes % 512u)) ==
                  0x0FFFFFFFu &&
              lastWriteStatus == block::BLOCK_OK &&
              fs_fat::test_fat32_next_cluster(largeVolume, lastCluster) ==
                  0x0FFFFFFFu,
              "final valid FAT32 data cluster is addressable and stores EOC");
        check(mirrorsAgree && farCycleRestored &&
              read_u32(sector(largeSparse, distantFatSector) +
                  distantEntryOffset) == allocated,
              "distant FAT-sector writes and the final high entry are mirrored");

        storage::Fat32FormatRequest largeQuickRequest = make_format_request(
            largeIndex, largePartition, "DM26", 0xD2602602u);
        storage::Fat32FormatResult largeQuickProbe = {};
        const storage::Fat32FormatStatus largeQuickProbeStatus =
            storage::probe_fat32_quick_reformat_partition(largeQuickRequest,
                largeQuickProbe);
        uint64_t largeDataCanaryLba = largePartition.startLba;
        const bool largeDataCanaryRange = largeQuickProbeStatus ==
                storage::FAT32_FORMAT_READY &&
            largeDataCanaryLba <= UINT64_MAX -
                largeQuickProbe.geometry.firstDataSector -
                largeQuickProbe.geometry.sectorsPerCluster;
        if (largeDataCanaryRange) {
            largeDataCanaryLba += largeQuickProbe.geometry.firstDataSector +
                largeQuickProbe.geometry.sectorsPerCluster;
            std::memset(sector(largeSparse, largeDataCanaryLba), 0xB6, 512);
        }
        uint8_t largeCanaryBefore[512] = {}, largeCanaryAfter[512] = {};
        const bool largeDataCanaryCaptured = largeDataCanaryRange &&
            fake_sector_copy(largeSparse, largeDataCanaryLba,
                             largeCanaryBefore);
        largeSparse.writeLog.clear();
        storage::Fat32FormatResult largeQuickResult = {};
        const storage::Fat32FormatStatus largeQuickStatus =
            largeQuickProbeStatus == storage::FAT32_FORMAT_READY
                ? storage::quick_reformat_fat32_partition(largeQuickRequest,
                    largeQuickResult)
                : storage::FAT32_FORMAT_INVALID_REQUEST;
        bool largeQuickWritesInside = true;
        for (const FakeWriteRecord& write : largeSparse.writeLog) {
            if (write.lba < largePartition.startLba ||
                write.lba > largePartition.endLba) largeQuickWritesInside = false;
        }
        const bool largeQuickCanaryPreserved =
            fake_sector_copy(largeSparse, largeDataCanaryLba,
                             largeCanaryAfter) &&
            std::memcmp(largeCanaryBefore, largeCanaryAfter, 512) == 0;
        std::printf("DM26 10 GiB sparse Quick Reformat: partition_bytes=%llu fat_bytes_per_copy=%llu fat1_bytes=%llu fat2_bytes=%llu reserved_bytes=%llu root_bytes=%llu total_metadata_bytes=%llu write_requests=%u elapsed_ticks=%llu (test clock is synthetic)\n",
            static_cast<unsigned long long>(largeQuickResult.geometry.totalSectors) *
                largeQuickResult.geometry.bytesPerSector,
            static_cast<unsigned long long>(largeQuickResult.geometry.fatSizeSectors) *
                largeQuickResult.geometry.bytesPerSector,
            static_cast<unsigned long long>(largeQuickResult.fat1BytesCleared),
            static_cast<unsigned long long>(largeQuickResult.fat2BytesCleared),
            static_cast<unsigned long long>(largeQuickResult.reservedBytesWritten),
            static_cast<unsigned long long>(largeQuickResult.rootClusterBytesWritten),
            static_cast<unsigned long long>(largeQuickResult.reformatBytesWritten),
            largeQuickResult.reformatWriteRequests,
            static_cast<unsigned long long>(largeQuickResult.reformatElapsedTicks));
        check(largeQuickProbeStatus == storage::FAT32_FORMAT_READY &&
              largeQuickStatus == storage::FAT32_FORMAT_SUCCESS &&
              largeQuickResult.reformatState ==
                  storage::FAT32_REFORMAT_DURABLE &&
              largeQuickResult.verificationPassed &&
              largeQuickResult.scanBytesRead == 0 &&
              largeQuickResult.scanReadRequests == 0 &&
              largeQuickResult.fat1BytesCleared ==
                  static_cast<uint64_t>(largeQuickResult.geometry.fatSizeSectors) * 512u &&
              largeQuickResult.fat2BytesCleared ==
                  largeQuickResult.fat1BytesCleared &&
              largeQuickResult.reformatBytesWritten <
                  static_cast<uint64_t>(largeQuickResult.geometry.totalSectors) *
                      largeQuickResult.geometry.bytesPerSector &&
              largeQuickResult.reformatWriteRequests > 0 &&
              largeQuickWritesInside && largeDataCanaryCaptured &&
              largeQuickCanaryPreserved &&
              independent_verify_fat32(largeSparse, largePartition,
                                       "DM26", 0xD2602602u),
              "10 GiB sparse Quick Reformat clears both complete FATs without scanning data, publishes a verified fresh volume, and preserves an old data-cluster canary");
        unregister_fake(largeIndex, largeSparse);
    }

    {
        block::init();
        vfs::test_clear_mounts();
        fs_fat::init();
        FakeDisk fourKnMbr(4096, 70400, false);
        std::memset(sector(fourKnMbr, 255), 0xA7, 4096);
        std::memset(sector(fourKnMbr, 70256), 0x5C, 4096);
        uint8_t fourKnIndex = 0xFF;
        storage::PartitionTableModel fourKnTable = {};
        storage::PartitionEntry fourKnPartition = {};
        const bool fourKnParsed = setup_4kn_mbr_fixture(fourKnMbr,
            fourKnIndex, fourKnTable, fourKnPartition);
        fourKnMbr.writeLog.clear();
        storage::Fat32FormatRequest fourKnRequest = make_format_request(
            fourKnIndex, fourKnPartition, "DM24", 0xD2400001u);
        storage::Fat32FormatResult fourKnFormat = {};
        const storage::Fat32FormatStatus fourKnFormatStatus = fourKnParsed
            ? storage::format_fat32_partition(fourKnRequest, fourKnFormat)
            : storage::FAT32_FORMAT_INVALID_REQUEST;
        const bool fourKnWritesBounded = std::all_of(
            fourKnMbr.writeLog.begin(), fourKnMbr.writeLog.end(),
            [&](const FakeWriteRecord& write) {
                return write.count == 1 && write.lba >= fourKnPartition.startLba &&
                    write.lba <= fourKnPartition.endLba;
            });
        check(fourKnParsed && fourKnPartition.startLba == 256 &&
              fourKnPartition.sectorCount == 70000 &&
              fourKnFormatStatus == storage::FAT32_FORMAT_SUCCESS &&
              fourKnFormat.geometry.bytesPerSector == 4096 &&
              fourKnFormat.geometry.sectorsPerCluster <= 8 &&
              fourKnFormat.geometry.clusterSizeBytes <= 32768 &&
              fourKnFormat.geometry.hiddenSectors == 256 &&
              fourKnFormat.scanCoverageComplete &&
              fourKnFormat.scanZeroVerifiedSectors == 70000 &&
              fourKnFormat.scanBytesRead == 70000ull * 4096u &&
              fourKnFormat.scanReadRequests == 274 &&
              fourKnFormat.scanLargestRequestBytes == 1024u * 1024u &&
              fourKnFormat.scanSmallestRequestBytes < 1024u * 1024u &&
              fourKnFormat.rollbackRecordBytes <=
                  storage::FAT32_FORMAT_ROLLBACK_MAX_BYTES &&
              fourKnWritesBounded &&
              independent_verify_fat32(fourKnMbr, fourKnPartition,
                                        "DM24", 0xD2400001u),
              "4Kn MBR FAT32 format scans every sector in 1 MiB batches, emits BPB/backup/FSInfo/FAT copies, and stays inside the partition");
        check(std::all_of(sector(fourKnMbr, 255),
                          sector(fourKnMbr, 255) + 4096,
                          [](uint8_t byte) { return byte == 0xA7; }) &&
              std::all_of(sector(fourKnMbr, 70256),
                          sector(fourKnMbr, 70256) + 4096,
                          [](uint8_t byte) { return byte == 0x5C; }),
              "4Kn formatter leaves full-sector canaries before and after its MBR partition unchanged");

        fs_fat::FATVolume fourKnVolume = {};
        const bool fourKnProbed = fourKnFormatStatus ==
                storage::FAT32_FORMAT_SUCCESS &&
            fs_fat::test_probe_fat32_volume(fourKnIndex,
                fourKnPartition.startLba, fourKnVolume);
        bool boundaryEntriesPass = fourKnProbed;
        const uint32_t boundaryClusters[] = {127u, 128u, 1023u, 1024u, 65525u};
        const uint64_t fatStart = fourKnPartition.startLba +
            fourKnVolume.reservedSectors;
        std::vector<uint64_t> touchedFatSectors;
        for (uint32_t cluster : boundaryClusters) {
            const uint64_t entryBytes = static_cast<uint64_t>(cluster) * 4u;
            const uint64_t sectorIndex = entryBytes / 4096u;
            const uint64_t primaryLba = fatStart + sectorIndex;
            const uint64_t mirrorLba = primaryLba +
                fourKnVolume.fatSizeSectors;
            (void)sector(fourKnMbr, primaryLba);
            (void)sector(fourKnMbr, mirrorLba);
            sector(fourKnMbr, primaryLba)[2040] = 0xA5;
            sector(fourKnMbr, mirrorLba)[2040] = 0xA5;
            if (std::find(touchedFatSectors.begin(), touchedFatSectors.end(),
                          sectorIndex) == touchedFatSectors.end())
                touchedFatSectors.push_back(sectorIndex);
        }
        for (uint32_t cluster : boundaryClusters) {
            const uint32_t value = 0x0FFFFFFFu;
            if (fs_fat::test_write_fat32_entry(fourKnVolume, cluster, value) !=
                    block::BLOCK_OK ||
                fs_fat::test_fat32_next_cluster(fourKnVolume, cluster) != value)
                boundaryEntriesPass = false;
        }
        for (uint64_t sectorIndex : touchedFatSectors) {
            std::vector<uint8_t> primary(4096), mirror(4096);
            if (!fake_sector_copy(fourKnMbr, fatStart + sectorIndex,
                    primary.data()) ||
                !fake_sector_copy(fourKnMbr,
                    fatStart + fourKnVolume.fatSizeSectors + sectorIndex,
                    mirror.data()) || primary != mirror ||
                primary[2040] != 0xA5) boundaryEntriesPass = false;
        }
        check(fourKnProbed && fourKnVolume.bytesPerSector == 4096 &&
              boundaryEntriesPass,
              "4Kn FAT entry writes cross 512-byte and 4096-byte offsets, reach the last entry and next sector, preserve canaries, and mirror complete sectors");

        if (fourKnProbed) {
            uint8_t* boot = sector(fourKnMbr, fourKnPartition.startLba);
            write_u16(boot + 11, 512);
        }
        fs_fat::FATVolume mismatched4k = {};
        check(fourKnProbed && !fs_fat::test_probe_fat32_volume(
                  fourKnIndex, fourKnPartition.startLba, mismatched4k),
              "4Kn block geometry rejects an otherwise valid FAT32 BPB that says 512 bytes per sector");
        unregister_fake(fourKnIndex, fourKnMbr);

        FakeDisk fourKnFailures(4096, 70400, false);
        uint8_t failureIndex = 0xFF;
        storage::PartitionTableModel failureTable = {};
        storage::PartitionEntry failurePartition = {};
        const bool failureFixture = setup_4kn_mbr_fixture(fourKnFailures,
            failureIndex, failureTable, failurePartition);
        fourKnFailures.failReadAtLba = failurePartition.startLba + 256u;
        fourKnFailures.failReadAtLbaMinCount = 1;
        storage::Fat32FormatRequest failureRequest = make_format_request(
            failureIndex, failurePartition, "", 0xD2400002u);
        storage::Fat32FormatResult scanFailureResult = {};
        const storage::Fat32FormatStatus scanFailureStatus = failureFixture
            ? storage::format_fat32_partition(failureRequest, scanFailureResult)
            : storage::FAT32_FORMAT_INVALID_REQUEST;
        check(failureFixture && scanFailureStatus != storage::FAT32_FORMAT_SUCCESS &&
              !scanFailureResult.scanCoverageComplete &&
              scanFailureResult.scanZeroVerifiedSectors < 70000,
              "4Kn blank scan stops and reports incomplete coverage after an injected sector read failure");
        fourKnFailures.failReadAtLba = UINT64_MAX;
        fourKnFailures.failReadAtLbaMinCount = 0;
        sector(fourKnFailures, failurePartition.startLba + 512u)[3000] = 0x81;
        storage::Fat32FormatResult nonzeroResult = {};
        const storage::Fat32FormatStatus nonzeroStatus = failureFixture
            ? storage::format_fat32_partition(failureRequest, nonzeroResult)
            : storage::FAT32_FORMAT_INVALID_REQUEST;
        check(failureFixture && nonzeroStatus != storage::FAT32_FORMAT_SUCCESS &&
              nonzeroResult.scanFirstNonzeroRelativeLba == 512u &&
              nonzeroResult.scanFirstNonzeroByteOffset == 3000u &&
              fourKnFailures.writeLog.empty(),
              "4Kn blank scan reports the exact logical LBA and byte offset of nonzero data before any write");
        unregister_fake(failureIndex, fourKnFailures);

        bool injectedWriteFailuresTruthful = true;
        bool injectedWritesBounded = true;
        for (uint32_t failedCall = 1; failedCall <= 7; ++failedCall) {
            FakeDisk failedDisk(4096, 70400, false);
            uint8_t failedIndex = 0xFF;
            storage::PartitionTableModel failedTable = {};
            storage::PartitionEntry failedPartition = {};
            bool setup = setup_4kn_mbr_fixture(failedDisk, failedIndex,
                failedTable, failedPartition);
            failedDisk.failWriteAtCall1 = failedCall;
            storage::Fat32FormatRequest failedRequest = make_format_request(
                failedIndex, failedPartition, "DM24", 0xD2400100u + failedCall);
            storage::Fat32FormatResult failedResult = {};
            const storage::Fat32FormatStatus failedStatus = setup
                ? storage::format_fat32_partition(failedRequest, failedResult)
                : storage::FAT32_FORMAT_INVALID_REQUEST;
            bool rollbackTargetsZero = true;
            const uint64_t firstFat = failedPartition.startLba + 32u;
            const uint64_t mirrorFat = firstFat +
                failedResult.geometry.fatSizeSectors;
            const uint64_t rootSector = failedPartition.startLba +
                failedResult.geometry.firstDataSector;
            const uint64_t metadataLbas[] = {
                failedPartition.startLba,
                failedPartition.startLba + 1,
                failedPartition.startLba + 6,
                failedPartition.startLba + 7,
                firstFat,
                mirrorFat,
                rootSector
            };
            for (uint64_t lba : metadataLbas) {
                std::vector<uint8_t> bytes(4096);
                if (!fake_sector_copy(failedDisk, lba, bytes.data()) ||
                    !std::all_of(bytes.begin(), bytes.end(),
                                 [](uint8_t byte) { return byte == 0; }))
                    rollbackTargetsZero = false;
            }
            const bool writesInside = std::all_of(failedDisk.writeLog.begin(),
                failedDisk.writeLog.end(), [&](const FakeWriteRecord& write) {
                    return write.count == 1 &&
                        write.lba >= failedPartition.startLba &&
                        write.lba <= failedPartition.endLba;
                });
            injectedWriteFailuresTruthful = injectedWriteFailuresTruthful &&
                setup && failedStatus != storage::FAT32_FORMAT_SUCCESS &&
                failedResult.rollbackRecordBytes <=
                    storage::FAT32_FORMAT_ROLLBACK_MAX_BYTES &&
                rollbackTargetsZero;
            injectedWritesBounded = injectedWritesBounded && writesInside;
            unregister_fake(failedIndex, failedDisk);
        }
        check(injectedWriteFailuresTruthful && injectedWritesBounded,
              "4Kn failure injection at every formatter metadata write restores complete KnownZero sectors and keeps rollback records bounded");

        FakeDisk fourKnFlushFailure(4096, 70400, false);
        uint8_t flushFailureIndex = 0xFF;
        storage::PartitionTableModel flushFailureTable = {};
        storage::PartitionEntry flushFailurePartition = {};
        const bool flushFailureFixture = setup_4kn_mbr_fixture(
            fourKnFlushFailure, flushFailureIndex, flushFailureTable,
            flushFailurePartition);
        fourKnFlushFailure.failFlushAtCall2 = 2;
        storage::Fat32FormatRequest flushFailureRequest = make_format_request(
            flushFailureIndex, flushFailurePartition, "DM24", 0xD2400180u);
        storage::Fat32FormatResult flushFailureResult = {};
        const storage::Fat32FormatStatus flushFailureStatus =
            flushFailureFixture ? storage::format_fat32_partition(
                flushFailureRequest, flushFailureResult)
                : storage::FAT32_FORMAT_INVALID_REQUEST;
        std::vector<uint8_t> flushRestoredSector(4096);
        const bool flushRestoredFullSector = fake_sector_copy(
            fourKnFlushFailure, flushFailurePartition.startLba + 1,
            flushRestoredSector.data()) &&
            std::all_of(flushRestoredSector.begin(), flushRestoredSector.end(),
                        [](uint8_t byte) { return byte == 0; });
        check(flushFailureFixture && flushFailureStatus !=
                  storage::FAT32_FORMAT_SUCCESS &&
              flushFailureResult.rollbackVerificationPassed &&
              flushFailureResult.rollbackRecordBytes <=
                  storage::FAT32_FORMAT_ROLLBACK_MAX_BYTES &&
              flushRestoredFullSector,
              "4Kn post-write flush failure rolls back and verifies the full logical metadata sector");
        unregister_fake(flushFailureIndex, fourKnFlushFailure);

        FakeDisk fourKnVerifyFailure(4096, 70400, false);
        uint8_t verifyIndex = 0xFF;
        storage::PartitionTableModel verifyTable = {};
        storage::PartitionEntry verifyPartition = {};
        const bool verifyFixture = setup_4kn_mbr_fixture(fourKnVerifyFailure,
            verifyIndex, verifyTable, verifyPartition);
        fourKnVerifyFailure.corruptWriteLbaOnce = verifyPartition.startLba + 1;
        fourKnVerifyFailure.corruptWriteByteOffset = 3000;
        fourKnVerifyFailure.corruptWritePending = true;
        storage::Fat32FormatRequest verifyRequest = make_format_request(
            verifyIndex, verifyPartition, "DM24", 0xD2400200u);
        storage::Fat32FormatResult verifyFailureResult = {};
        const storage::Fat32FormatStatus verifyFailureStatus = verifyFixture
            ? storage::format_fat32_partition(verifyRequest,
                                               verifyFailureResult)
            : storage::FAT32_FORMAT_INVALID_REQUEST;
        std::vector<uint8_t> restoredFsInfo(4096);
        const bool fullSectorRestored = fake_sector_copy(fourKnVerifyFailure,
            verifyPartition.startLba + 1, restoredFsInfo.data()) &&
            std::all_of(restoredFsInfo.begin(), restoredFsInfo.end(),
                        [](uint8_t byte) { return byte == 0; });
        check(verifyFixture && verifyFailureStatus !=
                  storage::FAT32_FORMAT_SUCCESS &&
              verifyFailureResult.rollbackVerificationPassed &&
              verifyFailureResult.rollbackRecordBytes <=
                  storage::FAT32_FORMAT_ROLLBACK_MAX_BYTES &&
              fullSectorRestored,
              "4Kn verification corruption beyond byte 512 is detected and rollback verifies the entire 4096-byte sector");
        unregister_fake(verifyIndex, fourKnVerifyFailure);

        FakeDisk mismatched512(512, 80000);
        set_mbr_signature(mismatched512);
        set_mbr_partition(mismatched512, 0, 0, 0x0C, 2048, 70000);
        const uint8_t mismatched512Index = register_fake(mismatched512,
            true, true, true);
        storage::PartitionTableModel mismatched512Table = {};
        storage::PartitionEntry mismatched512Partition = {};
        const bool mismatched512PartitionFound = parse_first_partition(
            mismatched512Index, mismatched512Table, mismatched512Partition);
        storage::Fat32FormatRequest mismatched512Request = make_format_request(
            mismatched512Index, mismatched512Partition, "", 0xD2400300u);
        storage::Fat32FormatResult mismatched512Format = {};
        const storage::Fat32FormatStatus mismatched512Status =
            mismatched512PartitionFound
                ? storage::format_fat32_partition(mismatched512Request,
                                                   mismatched512Format)
                : storage::FAT32_FORMAT_INVALID_REQUEST;
        if (mismatched512Status == storage::FAT32_FORMAT_SUCCESS)
            write_u16(sector(mismatched512,
                mismatched512Partition.startLba) + 11, 4096);
        fs_fat::FATVolume mismatched512Volume = {};
        check(mismatched512Status == storage::FAT32_FORMAT_SUCCESS &&
              !fs_fat::test_probe_fat32_volume(mismatched512Index,
                  mismatched512Partition.startLba, mismatched512Volume),
              "512-byte block geometry rejects a FAT32 BPB that claims 4096-byte logical sectors");
        unregister_fake(mismatched512Index, mismatched512);
    }

    {
        FakeDisk gptCreated(512, 100000);
        build_empty_gpt(gptCreated);
        const uint8_t index = register_fake(gptCreated, true, true, true,
            false, 0, 128u * 1024u);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, gptCreated, regions, regionCount);
        storage::CreatePartitionRequest createRequest = make_create_request(
            index, storage::PARTITION_SCHEME_GPT, regions[0], 0, true, 0xD0);
        storage::CreatePartitionResult createResult = {};
        const storage::CreatePartitionStatus created =
            storage::create_partition(createRequest, createResult);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        const bool havePartition = parse_first_partition(index, table, partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "DATA", 0x12345678u);
        const size_t partitionStart = static_cast<size_t>(partition.startLba) * 512;
        storage::PartitionEntry expectedPartition = partition;
        uint8_t expectedDiskGuid[16];
        std::memcpy(expectedDiskGuid, table.primaryDiskGuid,
                    sizeof(expectedDiskGuid));
        const std::vector<uint8_t> before = gptCreated.bytes;
        gptCreated.writeLog.clear();
        gptCreated.flushWriteCounts.clear();
        storage::Fat32FormatResult probe = {};
        const storage::Fat32FormatStatus probed =
            storage::probe_fat32_format_partition(request, probe);
        const bool preflightNoWrites = gptCreated.writeLog.empty();
        check(created == storage::CREATE_PARTITION_SUCCESS && havePartition &&
              probed == storage::FAT32_FORMAT_READY &&
              probe.existingState == storage::FAT32_EXISTING_CLEAN &&
              probe.scanCoverageComplete &&
              probe.scanZeroVerifiedSectors == partition.sectorCount &&
              probe.scanBytesRead == partition.sectorCount * 512u &&
              preflightNoWrites,
              "new DM6 GPT partition passes full clean-format scan without writes");

        const uint64_t nonzeroRelativeLbas[] = {
            0u, 255u, 256u, partition.sectorCount / 2u,
            partition.sectorCount - 2u, partition.sectorCount - 1u,
        };
        const uint32_t nonzeroByteOffsets[] = {0u, 511u, 0u, 37u, 11u, 511u};
        bool nonzeroCasesStoppedBeforeWrites = true;
        const uint32_t writesBeforeNonzeroCases = gptCreated.writeAttempts;
        for (uint8_t i = 0; i < 6u; ++i) {
            const size_t byteOffset = partitionStart + static_cast<size_t>(
                nonzeroRelativeLbas[i] * 512u + nonzeroByteOffsets[i]);
            gptCreated.bytes[byteOffset] = 0x6Du;
            storage::Fat32FormatResult nonzeroResult = {};
            const storage::Fat32FormatStatus nonzeroStatus =
                storage::format_fat32_partition(request, nonzeroResult);
            nonzeroCasesStoppedBeforeWrites =
                nonzeroCasesStoppedBeforeWrites &&
                nonzeroStatus == storage::FAT32_FORMAT_AMBIGUOUS_EXISTING_DATA &&
                nonzeroResult.existingState ==
                    storage::FAT32_EXISTING_AMBIGUOUS_DATA &&
                !nonzeroResult.scanCoverageComplete &&
                nonzeroResult.scanFirstNonzeroRelativeLba ==
                    nonzeroRelativeLbas[i] &&
                nonzeroResult.scanFirstNonzeroByteOffset ==
                    nonzeroByteOffsets[i] &&
                std::strstr(nonzeroResult.diagnostic,
                    "no formatter writes were made") != nullptr &&
                gptCreated.writeAttempts == writesBeforeNonzeroCases &&
                gptCreated.writeLog.empty();
            gptCreated.bytes[byteOffset] = 0;
        }
        check(nonzeroCasesStoppedBeforeWrites,
              "first, batch-boundary, middle, final-sector, and final-byte data stop before formatter writes");

        gptCreated.writeLog.clear();
        gptCreated.flushWriteCounts.clear();
        gptCreated.readLog.clear();
        storage::Fat32FormatResult formatResult = {};
        const storage::Fat32FormatStatus formatted =
            storage::format_fat32_partition(request, formatResult);
        const uint32_t scanBatchSectors = storage::fat32_scan_batch_sectors(
            512u, 128u * 1024u);
        const uint64_t scanRemainder =
            partition.sectorCount % scanBatchSectors;
        const uint32_t expectedScanRequests = static_cast<uint32_t>(
            (partition.sectorCount + scanBatchSectors - 1u) /
            scanBatchSectors);
        uint64_t observedRelative = 0;
        uint32_t observedScanRequests = 0;
        bool exactScanLogCoverage = false;
        for (size_t logIndex = 0; logIndex < gptCreated.readLog.size();
             ++logIndex) {
            const FakeWriteRecord& first = gptCreated.readLog[logIndex];
            if (first.lba != partition.startLba ||
                first.count != scanBatchSectors) continue;
            observedRelative = 0;
            observedScanRequests = 0;
            bool contiguous = true;
            for (uint32_t requestIndex = 0;
                 requestIndex < expectedScanRequests; ++requestIndex) {
                const size_t currentIndex = logIndex + requestIndex;
                if (currentIndex >= gptCreated.readLog.size()) {
                    contiguous = false;
                    break;
                }
                const FakeWriteRecord& read =
                    gptCreated.readLog[currentIndex];
                const uint32_t expectedCount = static_cast<uint32_t>(
                    partition.sectorCount - observedRelative < scanBatchSectors
                        ? partition.sectorCount - observedRelative
                        : scanBatchSectors);
                if (read.lba != partition.startLba + observedRelative ||
                    read.count != expectedCount) {
                    contiguous = false;
                    break;
                }
                observedRelative += read.count;
                ++observedScanRequests;
            }
            if (contiguous && observedRelative == partition.sectorCount) {
                exactScanLogCoverage = true;
                break;
            }
        }
        bool outsidePartitionUnchanged = true;
        const size_t partitionEnd = partitionStart +
            static_cast<size_t>(partition.sectorCount) * 512;
        for (size_t i = 0; i < gptCreated.bytes.size(); ++i) {
            if (i < partitionStart || i >= partitionEnd) {
                if (gptCreated.bytes[i] != before[i]) {
                    outsidePartitionUnchanged = false;
                    break;
                }
            }
        }
        bool writesBounded = !gptCreated.writeLog.empty();
        for (const FakeWriteRecord& write : gptCreated.writeLog) {
            if (write.count == 0 || write.lba < partition.startLba ||
                write.lba > partition.endLba ||
                write.count - 1 > partition.endLba - write.lba) {
                writesBounded = false;
                break;
            }
        }
        const bool flushOrdering = gptCreated.flushWriteCounts.size() >= 2 &&
            gptCreated.flushWriteCounts.back() == gptCreated.writeLog.size() &&
            gptCreated.writeLog.back().lba == partition.startLba;
        check(formatted == storage::FAT32_FORMAT_SUCCESS &&
              formatResult.verificationPassed &&
              formatResult.scanCoverageComplete &&
              formatResult.scanZeroVerifiedSectors == partition.sectorCount &&
              formatResult.scanBytesRead == partition.sectorCount * 512u &&
              formatResult.scanProgressPercent == 100u &&
              formatResult.scanReadRequests == expectedScanRequests &&
              formatResult.scanSmallestRequestBytes ==
                  static_cast<uint32_t>((scanRemainder == 0
                      ? scanBatchSectors : scanRemainder) * 512u) &&
              formatResult.scanLargestRequestBytes == 128u * 1024u &&
              exactScanLogCoverage &&
              observedScanRequests == expectedScanRequests &&
              formatResult.finalProbeState == storage::FAT32_FINAL_PROBE_FAT32 &&
              formatResult.geometry.volumeId == 0x12345678u &&
              formatResult.partition.startLba == partition.startLba &&
              writesBounded && flushOrdering && outsidePartitionUnchanged,
              "GPT FAT32 format stays in the selected extent, flushes before success, and preserves every outside byte");
        check(independent_verify_fat32(gptCreated, partition, "DATA",
                  0x12345678u) &&
              formatResult.geometry.fatCount == 2 &&
              formatResult.geometry.rootCluster == 2 &&
              formatResult.geometry.freeClusterCount + 1 ==
                  formatResult.geometry.clusterCount,
              "independent byte verifier confirms BPB, FSInfo, mirrored FATs, label, ID, and empty root");
        const uint32_t writesBeforeDriverProbe = gptCreated.writeAttempts;
        fs_fat::FATVolume driverVolume = {};
        check(fs_fat::test_probe_fat32_volume(index, partition.startLba,
                  driverVolume) && driverVolume.mounted &&
              driverVolume.type == fs_fat::FAT_TYPE_FAT32 &&
              driverVolume.bytesPerSector == 512 &&
              driverVolume.rootCluster == formatResult.geometry.rootCluster &&
              std::memcmp(driverVolume.volumeLabel, "DATA       ", 11) == 0 &&
              gptCreated.writeAttempts == writesBeforeDriverProbe,
              "existing FAT32 BPB parser recognizes the formatted GPT partition in a read-only bounded probe");
        check(storage::parse_partition_table(index, table) &&
              table.state == storage::DISK_STATE_VALID_GPT &&
              table.primaryGptValid && table.backupGptValid &&
              table.gptCopiesAgree && table.partitionCount == 1 &&
              std::memcmp(table.primaryDiskGuid, expectedDiskGuid, 16) == 0 &&
              std::memcmp(table.partitions[0].uniqueGuid,
                  expectedPartition.uniqueGuid, 16) == 0 &&
              std::memcmp(table.partitions[0].typeGuid,
                  expectedPartition.typeGuid, 16) == 0 &&
              table.partitions[0].startLba == expectedPartition.startLba &&
              table.partitions[0].sectorCount == expectedPartition.sectorCount &&
              table.partitions[0].attributes == expectedPartition.attributes &&
              std::strcmp(table.partitions[0].name, expectedPartition.name) == 0 &&
              !storage::storage_operation_active(),
              "GPT disk GUID, partition identity, type, name, bounds, and attributes remain unchanged after format");
        unregister_fake(index, gptCreated);
    }

    {
        FakeDisk mbrCreated(512, 100000);
        set_mbr_signature(mbrCreated);
        const uint8_t index = register_fake(mbrCreated, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, mbrCreated, regions, regionCount);
        storage::CreatePartitionRequest createRequest = make_create_request(
            index, storage::PARTITION_SCHEME_MBR, regions[0], 0, true);
        storage::CreatePartitionResult createResult = {};
        const bool createOk = storage::create_partition(createRequest,
            createResult) == storage::CREATE_PARTITION_SUCCESS;
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        const bool havePartition = parse_first_partition(index, table, partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "", 0xBEEFABCDu);
        const std::vector<uint8_t> mbrBefore(mbrCreated.bytes.begin(),
            mbrCreated.bytes.begin() + 512);
        mbrCreated.writeLog.clear();
        mbrCreated.flushWriteCounts.clear();
        storage::Fat32FormatResult result = {};
        const storage::Fat32FormatStatus status =
            storage::format_fat32_partition(request, result);
        check(createOk && havePartition && status ==
                  storage::FAT32_FORMAT_SUCCESS &&
              independent_verify_fat32(mbrCreated, partition, "",
                  0xBEEFABCDu) &&
              std::memcmp(mbrCreated.bytes.data(), mbrBefore.data(), 512) == 0 &&
              mbrCreated.writeLog.back().lba == partition.startLba,
              "new DM6 MBR partition formats FAT32 while preserving all of LBA0");
        check(result.finalProbeState == storage::FAT32_FINAL_PROBE_FAT32 &&
              !result.finalStateUncertain &&
              storage::query_mount_protection(request.targetSnapshot).safety ==
                  storage::DEVICE_UNMOUNTED,
              "successful MBR format remains unmounted");
        const uint32_t writesBeforeDriverProbe = mbrCreated.writeAttempts;
        fs_fat::FATVolume driverVolume = {};
        check(fs_fat::test_probe_fat32_volume(index, partition.startLba,
                  driverVolume) && driverVolume.type == fs_fat::FAT_TYPE_FAT32 &&
              driverVolume.partitionOffset == partition.startLba &&
              driverVolume.rootCluster == result.geometry.rootCluster &&
              mbrCreated.writeAttempts == writesBeforeDriverProbe,
              "existing FAT32 BPB parser recognizes the formatted MBR partition at its bounded offset");
        unregister_fake(index, mbrCreated);
    }

    {
        FakeDisk adjacent(512, 100000);
        set_mbr_signature(adjacent);
        set_mbr_partition(adjacent, 0, 0, 0x0C, 2048, 100);
        set_mbr_partition(adjacent, 1, 0, 0x0C, 4096, 80000);
        set_mbr_partition(adjacent, 2, 0, 0x0C, 84096, 64);
        std::memset(sector(adjacent, 4095), 0xA7, 512);
        std::memset(sector(adjacent, 84096), 0x5C, 512);
        std::memset(sector(adjacent, 2048), 0x31, 512);
        const std::vector<uint8_t> before = adjacent.bytes;
        const uint8_t index = register_fake(adjacent, true, true, true);
        storage::PartitionTableModel table = {};
        const bool parsed = storage::parse_partition_table(index, table);
        storage::PartitionEntry partition = parsed && table.partitionCount == 3
            ? table.partitions[1] : storage::PartitionEntry{};
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "ARCHIVE", 0x87654321u);
        adjacent.writeLog.clear();
        adjacent.flushWriteCounts.clear();
        storage::Fat32FormatResult result = {};
        const storage::Fat32FormatStatus status =
            storage::format_fat32_partition(request, result);
        bool bounded = true;
        for (const FakeWriteRecord& write : adjacent.writeLog) {
            if (write.lba < partition.startLba || write.lba > partition.endLba ||
                write.count == 0 || write.count - 1 > partition.endLba - write.lba)
                bounded = false;
        }
        const size_t targetStart = static_cast<size_t>(partition.startLba) * 512;
        const size_t targetEnd = targetStart +
            static_cast<size_t>(partition.sectorCount) * 512;
        bool neighborsUnchanged = true;
        for (size_t i = 0; i < adjacent.bytes.size(); ++i) {
            if ((i < targetStart || i >= targetEnd) &&
                adjacent.bytes[i] != before[i]) {
                neighborsUnchanged = false;
                break;
            }
        }
        check(parsed && status == storage::FAT32_FORMAT_SUCCESS && bounded &&
              neighborsUnchanged &&
              std::memcmp(sector(adjacent, 4095), before.data() + 4095 * 512,
                          512) == 0 &&
              std::memcmp(sector(adjacent, 84096), before.data() + 84096 * 512,
                          512) == 0 &&
              std::memcmp(sector(adjacent, 2048), before.data() + 2048 * 512,
                          512) == 0,
              "before/after partitions, immediate guard sectors, and MBR remain byte-for-byte unchanged");
        check(independent_verify_fat32(adjacent, partition, "ARCHIVE",
                  0x87654321u) && result.verificationPassed,
              "adjacent-partition format passes independent FAT32 structure verification");
        unregister_fake(index, adjacent);
    }

    {
        FakeDisk gates(512, 100000);
        set_mbr_signature(gates);
        set_mbr_partition(gates, 0, 0, 0x0C, 2048, 80000);
        const uint8_t index = register_fake(gates, true, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        parse_first_partition(index, table, partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "", 0x11223344u);
        storage::Fat32FormatResult result = {};

        gates.bytes[static_cast<size_t>(partition.startLba + 20) * 512 + 9] = 0xD3;
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_AMBIGUOUS_EXISTING_DATA &&
              result.existingState == storage::FAT32_EXISTING_AMBIGUOUS_DATA &&
              gates.writeLog.empty(),
              "non-zero unknown partition data is rejected without writes");
        gates.bytes[static_cast<size_t>(partition.startLba + 20) * 512 + 9] = 0;

        uint8_t* boot = sector(gates, partition.startLba);
        write_u16(boot + 11, 512);
        boot[13] = 1;
        std::memcpy(boot + 82, "FAT32   ", 8);
        boot[510] = 0x55;
        boot[511] = 0xAA;
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_FILESYSTEM_ALREADY_RECOGNIZED &&
              result.existingState ==
                  storage::FAT32_EXISTING_RECOGNIZED_FILESYSTEM &&
              gates.writeLog.empty(),
              "recognized existing FAT32 is rejected without writes");
        std::memset(boot, 0, 512);
        uint8_t* extSuper = sector(gates, partition.startLba + 2);
        write_u16(extSuper + 56, 0xEF53);
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_FILESYSTEM_ALREADY_RECOGNIZED &&
              gates.writeLog.empty(),
              "recognized non-FAT ext signature is rejected without writes");
        std::memset(extSuper, 0, 512);
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_READY && gates.writeLog.empty(),
              "fully zero-filled unformatted partition is accepted without preflight writes");
        unregister_fake(index, gates);
    }

    {
        FakeDisk guarded(512, 100000);
        set_mbr_signature(guarded);
        set_mbr_partition(guarded, 0, 0, 0x0C, 2048, 80000);
        const uint8_t index = register_fake(guarded, true, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        parse_first_partition(index, table, partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "FAILSAFE", 0xCAFEBABEu);
        storage::Fat32FormatGeometry geometry = {};
        storage::calculate_fat32_format_geometry(partition.startLba,
            partition.sectorCount, 512, geometry);
        const uint32_t totalMetadataWrites = 7;
        auto resetFaultState = [&]() {
            guarded.failWriteAtCall1 = 0;
            guarded.failWriteAtCall2 = 0;
            guarded.failFlushAtCall = 0;
            guarded.corruptWritePending = false;
            guarded.writeLog.clear();
            guarded.flushWriteCounts.clear();
        };

        const std::vector<uint8_t> before = guarded.bytes;
        guarded.failWriteAtCall1 = guarded.writeAttempts + 1;
        storage::Fat32FormatResult firstWriteFailure = {};
        const storage::Fat32FormatStatus firstFailure =
            storage::format_fat32_partition(request, firstWriteFailure);
        check(firstFailure == storage::FAT32_FORMAT_METADATA_WRITE_FAILED &&
              firstWriteFailure.rollbackAttempted &&
              firstWriteFailure.rollbackSucceeded && guarded.bytes == before &&
              firstWriteFailure.firstFailedStage == storage::FAT32_FORMAT_STAGE_WRITE_FAT &&
              firstWriteFailure.lastStage == storage::FAT32_FORMAT_STAGE_WRITE_FAT &&
              firstWriteFailure.failedOperation == block::OPERATION_WRITE &&
              firstWriteFailure.blockStatusValid &&
              firstWriteFailure.blockStatus == block::BLOCK_ERR_IO &&
              firstWriteFailure.flushAttempted &&
              firstWriteFailure.rollbackStage == storage::FAT32_FORMAT_STAGE_ROLLBACK_VERIFY &&
              !storage::storage_operation_active(),
              "first metadata write failure restores and verifies the snapshot");
        resetFaultState();

        const storage::Fat32FormatStage metadataStages[7] = {
            storage::FAT32_FORMAT_STAGE_WRITE_FAT,
            storage::FAT32_FORMAT_STAGE_WRITE_FAT,
            storage::FAT32_FORMAT_STAGE_WRITE_ROOT,
            storage::FAT32_FORMAT_STAGE_WRITE_BACKUP_METADATA,
            storage::FAT32_FORMAT_STAGE_WRITE_FSINFO,
            storage::FAT32_FORMAT_STAGE_WRITE_FSINFO,
            storage::FAT32_FORMAT_STAGE_WRITE_BOOT_SECTOR,
        };
        for (uint32_t step = 0; step < totalMetadataWrites; ++step) {
            guarded.failWriteAtCall1 = guarded.writeAttempts + step + 1;
            storage::Fat32FormatResult injectedFailure = {};
            const storage::Fat32FormatStatus injectedStatus =
                storage::format_fat32_partition(request, injectedFailure);
            check(injectedStatus == storage::FAT32_FORMAT_METADATA_WRITE_FAILED &&
                  injectedFailure.firstFailedStage == metadataStages[step] &&
                  injectedFailure.rollbackAttempted &&
                  injectedFailure.rollbackSucceeded && guarded.bytes == before,
                  "each FAT, root, backup, FSInfo, and publication write failure restores the exact blank partition");
            resetFaultState();
        }

        guarded.failWriteAtCall1 = guarded.writeAttempts + 3;
        storage::Fat32FormatResult middleFailureResult = {};
        const storage::Fat32FormatStatus middleFailure =
            storage::format_fat32_partition(request, middleFailureResult);
        check(middleFailure == storage::FAT32_FORMAT_METADATA_WRITE_FAILED &&
              middleFailureResult.rollbackSucceeded && guarded.bytes == before,
              "middle FAT metadata write failure restores the partition prefix");
        resetFaultState();

        guarded.failWriteAtCall1 = guarded.writeAttempts + totalMetadataWrites;
        storage::Fat32FormatResult finalBootFailureResult = {};
        const storage::Fat32FormatStatus finalBootFailure =
            storage::format_fat32_partition(request, finalBootFailureResult);
        check(finalBootFailure == storage::FAT32_FORMAT_METADATA_WRITE_FAILED &&
              finalBootFailureResult.rollbackSucceeded && guarded.bytes == before,
              "final primary boot-sector write failure rolls back all metadata");
        resetFaultState();

        guarded.corruptWriteLbaOnce = partition.startLba;
        guarded.corruptWritePending = true;
        storage::Fat32FormatResult verificationFailureResult = {};
        const storage::Fat32FormatStatus verificationFailure =
            storage::format_fat32_partition(request, verificationFailureResult);
        check(verificationFailure == storage::FAT32_FORMAT_VERIFICATION_FAILED &&
              !verificationFailureResult.verificationPassed &&
              verificationFailureResult.rollbackSucceeded && guarded.bytes == before,
              "byte-level verification failure restores and verifies the old partition bytes");
        resetFaultState();

        guarded.failFlushAtCall = guarded.flushes + 2;
        storage::Fat32FormatResult flushFailureResult = {};
        const storage::Fat32FormatStatus flushFailure =
            storage::format_fat32_partition(request, flushFailureResult);
        check(flushFailure == storage::FAT32_FORMAT_FLUSH_FAILED &&
              flushFailureResult.rollbackSucceeded && guarded.bytes == before,
              "post-write flush failure restores metadata before reporting failure");
        resetFaultState();

        guarded.failWriteAtCall1 = guarded.writeAttempts + 1;
        guarded.failWriteAtCall2 = guarded.writeAttempts + 2;
        storage::Fat32FormatResult rollbackFailureResult = {};
        const storage::Fat32FormatStatus rollbackFailure =
            storage::format_fat32_partition(request, rollbackFailureResult);
        check(rollbackFailure == storage::FAT32_FORMAT_ROLLBACK_FAILED &&
              rollbackFailureResult.finalStateUncertain &&
              rollbackFailureResult.stage ==
                  storage::FAT32_FORMAT_STAGE_STATE_UNCERTAIN &&
              !storage::storage_operation_active(),
              "rollback failure reports uncertain filesystem state and releases the lease");
        resetFaultState();
        unregister_fake(index, guarded);
    }

    {
        FakeDisk removedDuringFormat(512, 100000);
        set_mbr_signature(removedDuringFormat);
        set_mbr_partition(removedDuringFormat, 0, 0, 0x0C, 2048, 80000);
        index = register_fake(removedDuringFormat, true, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        parse_first_partition(index, table, partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "LOSS", 0x11224488u);
        removedDuringFormat.removeOnWriteAtCall = 3;
        storage::Fat32FormatResult result = {};
        const storage::Fat32FormatStatus formatLossStatus =
            storage::format_fat32_partition(request, result);
        check(formatLossStatus != storage::FAT32_FORMAT_SUCCESS &&
              removedDuringFormat.removed &&
              removedDuringFormat.writeAttempts == 3 &&
              !result.rollbackAttempted && result.finalStateUncertain &&
              !storage::storage_operation_active() &&
              block::get_device(index) == nullptr,
              "removal during FAT metadata update stops further writes, skips unavailable-media rollback and reports filesystem uncertainty");
        g_fakeDisks[removedDuringFormat.driverId] = nullptr;
    }

    {
        FakeDisk readFailure(512, 100000);
        set_mbr_signature(readFailure);
        set_mbr_partition(readFailure, 0, 0, 0x0C, 2048, 80000);
        const uint8_t index = register_fake(readFailure, true, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        parse_first_partition(index, table, partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "", 0x10203040u);
        readFailure.failLba = partition.startLba;
        storage::Fat32FormatResult result = {};
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_READ_UNAVAILABLE &&
              result.existingState == storage::FAT32_EXISTING_UNREADABLE &&
              readFailure.writeLog.empty(),
              "unreadable partition boot sector fails preflight without writes");
        unregister_fake(index, readFailure);
    }

    {
        FakeDisk rescanFailure(512, 100000);
        set_mbr_signature(rescanFailure);
        set_mbr_partition(rescanFailure, 0, 0, 0x0C, 2048, 80000);
        const std::vector<uint8_t> before = rescanFailure.bytes;
        const uint8_t index = register_fake(rescanFailure, true, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        parse_first_partition(index, table, partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "", 0x33445566u);
        rescanFailure.failLbaAfterWrite = 0;
        storage::Fat32FormatResult result = {};
        const storage::Fat32FormatStatus rescanStatus =
            storage::format_fat32_partition(request, result);
        check(rescanStatus == storage::FAT32_FORMAT_ROLLBACK_FAILED &&
              result.failureStatus ==
                  storage::FAT32_FORMAT_PARTITION_IDENTITY_CHANGED &&
              !result.rollbackAttempted && result.finalStateUncertain &&
              rescanFailure.writeAttempts == 1 &&
              rescanFailure.bytes != before,
              "table-read failure stops further writes and rollback when partition identity cannot be revalidated");
        unregister_fake(index, rescanFailure);
    }

    {
        FakeDisk disappeared(512, 100000);
        set_mbr_signature(disappeared);
        set_mbr_partition(disappeared, 0, 0, 0x0C, 2048, 80000);
        const uint8_t index = register_fake(disappeared, true, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        parse_first_partition(index, table, partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "", 0x50607080u);
        std::memset(sector(disappeared, 0) + 446, 0, 16);
        storage::Fat32FormatResult result = {};
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_PARTITION_DISAPPEARED &&
              disappeared.writeLog.empty(),
              "disappeared partition is rejected before formatting writes");
        unregister_fake(index, disappeared);
    }

    {
        FakeDisk policy(512, 100000);
        set_mbr_signature(policy);
        set_mbr_partition(policy, 0, 0, 0x0C, 2048, 80000);
        const uint8_t index = register_fake(policy, true, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        parse_first_partition(index, table, partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition, "", 0x01020304u);
        storage::Fat32FormatResult result = {};
        vfs::test_set_mount(6, true, index, "/");
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_ROOT_BACKING && policy.writeLog.empty(),
              "root-backed disk is protected from format");
        vfs::test_clear_mounts();
        vfs::test_set_mount(7, true, index, "/data");
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_MOUNTED && policy.writeLog.empty(),
              "a device mount conservatively protects every partition");
        vfs::test_clear_mounts();
        unregister_fake(index, policy);

        FakeDisk readOnly(512, 100000);
        set_mbr_signature(readOnly);
        set_mbr_partition(readOnly, 0, 0, 0x0C, 2048, 80000);
        const uint8_t readOnlyIndex = register_fake(readOnly, false, true, true);
        parse_first_partition(readOnlyIndex, table, partition);
        request = make_format_request(readOnlyIndex, partition);
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_READ_ONLY && readOnly.writeLog.empty(),
              "read-only media is rejected before the first write");
        unregister_fake(readOnlyIndex, readOnly);

        FakeDisk unknownPersistence(512, 100000);
        set_mbr_signature(unknownPersistence);
        set_mbr_partition(unknownPersistence, 0, 0, 0x0C, 2048, 80000);
        const uint8_t unknownIndex = register_fake(unknownPersistence, true,
            false, false);
        parse_first_partition(unknownIndex, table, partition);
        request = make_format_request(unknownIndex, partition);
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_DURABILITY_UNKNOWN &&
              unknownPersistence.writeLog.empty(),
              "unknown persistence cannot pass format preflight");
        unregister_fake(unknownIndex, unknownPersistence);

        FakeDisk unknownBoot(512, 100000);
        set_mbr_signature(unknownBoot);
        set_mbr_partition(unknownBoot, 0, 0, 0x0C, 2048, 80000);
        const uint8_t unknownBootIndex = register_fake(unknownBoot, true,
            true, true, false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN);
        parse_first_partition(unknownBootIndex, table, partition);
        request = make_format_request(unknownBootIndex, partition);
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_BOOT_IDENTITY_UNKNOWN &&
              unknownBoot.writeLog.empty(),
              "unknown boot provenance remains fail-closed for formatting");
        unregister_fake(unknownBootIndex, unknownBoot);

        FakeDisk bootDisk(512, 100000);
        set_mbr_signature(bootDisk);
        set_mbr_partition(bootDisk, 0, 0, 0x0C, 2048, 80000);
        const uint8_t bootIndex = register_fake(bootDisk, true, true, true,
            false, 0, 0, block::BOOT_PROVENANCE_BOOT_BACKING);
        parse_first_partition(bootIndex, table, partition);
        request = make_format_request(bootIndex, partition);
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_BOOT_BACKING && bootDisk.writeLog.empty(),
              "boot-protected disk cannot be formatted");
        unregister_fake(bootIndex, bootDisk);

        FakeDisk changedPartition(512, 100000);
        set_mbr_signature(changedPartition);
        set_mbr_partition(changedPartition, 0, 0, 0x0C, 2048, 80000);
        const uint8_t changedIndex = register_fake(changedPartition, true,
            true, true);
        parse_first_partition(changedIndex, table, partition);
        request = make_format_request(changedIndex, partition);
        set_mbr_partition(changedPartition, 0, 0, 0x0C, 4096, 80000);
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_PARTITION_IDENTITY_CHANGED &&
              changedPartition.writeLog.empty(),
              "changed MBR partition bounds are rejected by stable identity revalidation");
        unregister_fake(changedIndex, changedPartition);

        FakeDisk changedIdentity(512, 100000);
        set_mbr_signature(changedIdentity);
        set_mbr_partition(changedIdentity, 0, 0, 0x0C, 2048, 80000);
        const uint8_t changedIdentityIndex = register_fake(changedIdentity,
            true, true, true);
        parse_first_partition(changedIdentityIndex, table, partition);
        request = make_format_request(changedIdentityIndex, partition);
        const_cast<block::BlockDevice*>(block::get_device(
            changedIdentityIndex))->serial[0] = 'X';
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_IDENTITY_CHANGED &&
              changedIdentity.writeLog.empty(),
              "changed target identity aborts format preflight without writes");
        unregister_fake(changedIdentityIndex, changedIdentity);

        FakeDisk leaseBusy(512, 100000);
        set_mbr_signature(leaseBusy);
        set_mbr_partition(leaseBusy, 0, 0, 0x0C, 2048, 80000);
        const uint8_t busyIndex = register_fake(leaseBusy, true, true, true);
        parse_first_partition(busyIndex, table, partition);
        request = make_format_request(busyIndex, partition);
        storage::StorageOperationLease held = {};
        storage::try_acquire_storage_operation(held);
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_OPERATION_BUSY &&
              leaseBusy.writeLog.empty() &&
              storage::release_storage_operation(held),
              "format preflight shares the exclusive storage-operation lease");
        unregister_fake(busyIndex, leaseBusy);
    }

    {
        FakeDisk unsupported(2048, 100000, false);
        const uint8_t index = register_fake(unsupported, true, true, true);
        storage::PartitionEntry partition = {};
        partition.partitionNumber = 1;
        partition.startLba = 2048;
        partition.sectorCount = 80000;
        partition.endLba = partition.startLba + partition.sectorCount - 1;
        partition.mbrType = 0x0C;
        storage::Fat32FormatRequest request = {};
        storage::capture_target_identity(index, request.targetSnapshot);
        request.partitionScheme = storage::PARTITION_SCHEME_MBR;
        request.partitionSnapshot = partition;
        request.expectedRegistryGeneration =
            request.targetSnapshot.registryGeneration;
        request.testVolumeIdProvided = true;
        request.testVolumeId = 0x11112222u;
        storage::Fat32FormatResult result = {};
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_UNSUPPORTED_SECTOR_SIZE &&
              unsupported.writeLog.empty(),
              "FAT32 format preflight keeps unsupported 2048-byte sectors blocked before data writes");
        unregister_fake(index, unsupported);
    }

    {
        FakeDisk registryTarget(512, 100000);
        set_mbr_signature(registryTarget);
        set_mbr_partition(registryTarget, 0, 0, 0x0C, 2048, 80000);
        const uint8_t index = register_fake(registryTarget, true, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        parse_first_partition(index, table, partition);
        storage::Fat32FormatRequest request = make_format_request(index,
            partition);
        FakeDisk unrelatedRegistration(512, 64);
        const uint8_t unrelatedIndex = register_fake(unrelatedRegistration);
        storage::Fat32FormatResult result = {};
        check(storage::probe_fat32_format_partition(request, result) ==
                  storage::FAT32_FORMAT_REGISTRY_CHANGED &&
              registryTarget.writeLog.empty(),
              "registry-generation change after selection aborts before formatter writes");
        unregister_fake(unrelatedIndex, unrelatedRegistration);
        unregister_fake(index, registryTarget);
    }

    {
        block::init();
        vfs::test_clear_mounts();
        FakeDisk viewDisk(512, 16384);
        const uint8_t index = register_fake(viewDisk, true);
        storage::PartitionEntry partition = {};
        partition.partitionNumber = 1;
        partition.mbrType = 0x0C;
        partition.startLba = 4096;
        partition.sectorCount = 100;
        partition.endLba = partition.startLba + partition.sectorCount - 1;
        block::PartitionViewHandle handle = {};
        block::BlockEndpoint endpoint = {};
        block::PartitionIdentity identity = {};
        const bool created = block::create_partition_view(index,
            storage::PARTITION_SCHEME_MBR, partition, handle, endpoint,
            &identity);
        alignas(4096) uint8_t sector[4096] = {};
        const bool firstRead = created &&
            block::read_endpoint(endpoint, 0, 1, sector) == block::BLOCK_OK &&
            viewDisk.readLog.back().lba == 4096;
        const bool offsetRead = created &&
            block::read_endpoint(endpoint, 10, 1, sector) == block::BLOCK_OK &&
            viewDisk.readLog.back().lba == 4106;
        const bool finalRead = created &&
            block::read_endpoint(endpoint, 99, 1, sector) == block::BLOCK_OK &&
            viewDisk.readLog.back().lba == 4195;
        const bool multiRead = created &&
            block::read_endpoint(endpoint, 10, 4, sector) == block::BLOCK_OK &&
            viewDisk.readLog.back().lba == 4106 &&
            viewDisk.readLog.back().count == 4;
        const size_t readsBeforeReject = viewDisk.readLog.size();
        const block::Status pastEnd = block::read_endpoint(endpoint, 100, 1,
                                                            sector);
        const block::Status crossingEnd = block::read_endpoint(endpoint, 98, 3,
                                                                 sector);
        const block::Status hugeCount = block::read_endpoint(endpoint, 1,
            UINT32_MAX, sector);
        const block::Status lbaOverflow = block::read_endpoint(endpoint,
            UINT64_MAX, 1, sector);
        const block::Status zeroCount = block::read_endpoint(endpoint, 0, 0,
                                                              sector);
        block::BlockEndpoint mismatchedEndpoint = endpoint;
        ++mismatchedEndpoint.totalSectors;
        const block::Status mismatchedGeometry = block::read_endpoint(
            mismatchedEndpoint, 0, 1, sector);
        check(created && identity.valid && endpoint.sectorSize == 512 &&
              endpoint.totalSectors == 100,
              "partition view inherits parent geometry and retains exact MBR identity");
        check(firstRead && offsetRead && finalRead && multiRead,
              "partition reads translate first, offset, final and multi-sector ranges");
        check(pastEnd == block::BLOCK_ERR_INVALID &&
              crossingEnd == block::BLOCK_ERR_INVALID &&
              hugeCount == block::BLOCK_ERR_INVALID &&
              lbaOverflow == block::BLOCK_ERR_INVALID &&
              zeroCount == block::BLOCK_ERR_INVALID &&
              mismatchedGeometry == block::BLOCK_ERR_INVALID &&
              viewDisk.readLog.size() == readsBeforeReject,
              "zero, overflow, one-past-end, huge, crossing and mismatched-endpoint reads fail before parent I/O");
        std::memset(sector, 0xA5, sizeof(sector));
        const bool firstWrite = block::write_endpoint(endpoint, 0, 1, sector) ==
            block::BLOCK_OK && viewDisk.writeLog.back().lba == 4096;
        const bool finalWrite = block::write_endpoint(endpoint, 99, 1, sector) ==
            block::BLOCK_OK && viewDisk.writeLog.back().lba == 4195;
        const bool multiWrite = block::write_endpoint(endpoint, 10, 4, sector) ==
            block::BLOCK_OK && viewDisk.writeLog.back().lba == 4106 &&
            viewDisk.writeLog.back().count == 4;
        const size_t writesBeforeReject = viewDisk.writeLog.size();
        const block::Status writePastEnd = block::write_endpoint(endpoint, 100,
            1, sector);
        const block::Status writeCrossingEnd = block::write_endpoint(endpoint,
            99, 2, sector);
        check(firstWrite && finalWrite && multiWrite,
              "partition writes translate first, final and multi-sector requests");
        check(writePastEnd == block::BLOCK_ERR_INVALID &&
              writeCrossingEnd == block::BLOCK_ERR_INVALID &&
              viewDisk.writeLog.size() == writesBeforeReject,
              "out-of-range writes fail before parent callbacks");

        viewDisk.failLba = 4195;
        check(block::read_endpoint(endpoint, 99, 1, sector) == block::BLOCK_ERR_IO,
              "partition view propagates parent read errors");
        viewDisk.failLba = UINT64_MAX;
        viewDisk.failWriteAtCall1 = viewDisk.writeAttempts + 1;
        check(block::write_endpoint(endpoint, 0, 1, sector) == block::BLOCK_ERR_IO,
              "partition view propagates parent write errors");
        viewDisk.failWriteAtCall1 = 0;

        block::PartitionViewHandle duplicateHandle = {};
        block::BlockEndpoint duplicateEndpoint = {};
        check(block::create_partition_view(index,
                  storage::PARTITION_SCHEME_MBR, partition, duplicateHandle,
                  duplicateEndpoint) && duplicateHandle.slot == handle.slot &&
              duplicateHandle.generation == handle.generation,
              "duplicate partition view reuses its bounded slot with a reference");
        block::release_partition_view(duplicateHandle);
        const uint8_t oldSlot = handle.slot;
        const uint64_t oldGeneration = handle.generation;
        block::release_partition_view(handle);

        storage::PartitionEntry nextPartition = partition;
        nextPartition.partitionNumber = 2;
        nextPartition.startLba = 6000;
        nextPartition.endLba = 6003;
        nextPartition.sectorCount = 4;
        block::PartitionViewHandle reusedHandle = {};
        block::BlockEndpoint reusedEndpoint = {};
        const bool reused = block::create_partition_view(index,
            storage::PARTITION_SCHEME_MBR, nextPartition, reusedHandle,
            reusedEndpoint);
        const size_t readsBeforeStale = viewDisk.readLog.size();
        check(reused && reusedHandle.slot == oldSlot &&
              reusedHandle.generation != oldGeneration &&
              block::read_endpoint(endpoint, 0, 1, sector) ==
                  block::BLOCK_ERR_NO_MEDIA &&
              viewDisk.readLog.size() == readsBeforeStale,
              "released view handle cannot access a reused slot or redirect to another range");
        block::release_partition_view(reusedHandle);

        block::PartitionViewHandle capacityHandles[
            block::MAX_PARTITION_BLOCK_VIEWS] = {};
        bool capacityCreated = true;
        for (uint8_t i = 0; i < block::MAX_PARTITION_BLOCK_VIEWS; ++i) {
            storage::PartitionEntry entry = partition;
            entry.partitionNumber = static_cast<uint16_t>(i + 1);
            entry.startLba = 7000 + static_cast<uint64_t>(i) * 2;
            entry.sectorCount = 1;
            entry.endLba = entry.startLba;
            block::BlockEndpoint ignored = {};
            if (!block::create_partition_view(index,
                    storage::PARTITION_SCHEME_MBR, entry,
                    capacityHandles[i], ignored)) capacityCreated = false;
        }
        storage::PartitionEntry extra = partition;
        extra.partitionNumber = 99;
        extra.startLba = 7500;
        extra.sectorCount = 1;
        extra.endLba = extra.startLba;
        block::PartitionViewHandle extraHandle = {};
        block::BlockEndpoint extraEndpoint = {};
        const bool overCapacity = block::create_partition_view(index,
            storage::PARTITION_SCHEME_MBR, extra, extraHandle, extraEndpoint);
        for (uint8_t i = 0; i < block::MAX_PARTITION_BLOCK_VIEWS; ++i)
            block::release_partition_view(capacityHandles[i]);
        check(capacityCreated && !overCapacity,
              "partition view registry has a fixed capacity and deterministic release");

        FakeDisk readOnlyDisk(512, 8192);
        const uint8_t readOnlyIndex = register_fake(readOnlyDisk, false);
        storage::PartitionEntry readOnlyPartition = partition;
        readOnlyPartition.startLba = 1024;
        readOnlyPartition.sectorCount = 10;
        readOnlyPartition.endLba = 1033;
        block::PartitionViewHandle readOnlyHandle = {};
        block::BlockEndpoint readOnlyEndpoint = {};
        const bool readOnlyView = block::create_partition_view(readOnlyIndex,
            storage::PARTITION_SCHEME_MBR, readOnlyPartition,
            readOnlyHandle, readOnlyEndpoint);
        check(readOnlyView && readOnlyEndpoint.readOnly &&
              block::read_endpoint(readOnlyEndpoint, 0, 1, sector) ==
                  block::BLOCK_OK &&
              block::write_endpoint(readOnlyEndpoint, 0, 1, sector) ==
                  block::BLOCK_ERR_UNSUPPORTED && readOnlyDisk.writeLog.empty(),
              "partition view preserves read-only parent capability");
        block::release_partition_view(readOnlyHandle);
        unregister_fake(readOnlyIndex, readOnlyDisk);

        FakeDisk fourKnViewDisk(4096, 128);
        const uint8_t fourKnViewIndex = register_fake(fourKnViewDisk, true);
        storage::PartitionEntry fourKnPartition = partition;
        fourKnPartition.startLba = 8;
        fourKnPartition.sectorCount = 16;
        fourKnPartition.endLba = 23;
        block::PartitionViewHandle fourKnHandle = {};
        block::BlockEndpoint fourKnEndpoint = {};
        const bool fourKnView = block::create_partition_view(fourKnViewIndex,
            storage::PARTITION_SCHEME_MBR, fourKnPartition,
            fourKnHandle, fourKnEndpoint);
        check(fourKnView && fourKnEndpoint.sectorSize == 4096 &&
              block::read_endpoint(fourKnEndpoint, 15, 1, sector) ==
                  block::BLOCK_OK && fourKnViewDisk.readLog.back().lba == 23,
              "partition view inherits 4Kn geometry without widening FAT32 policy");
        block::release_partition_view(fourKnHandle);
        unregister_fake(fourKnViewIndex, fourKnViewDisk);
        unregister_fake(index, viewDisk);
    }

    {
        block::init();
        vfs::test_clear_mounts();
        fs_fat::init();
        FakeDisk gptVfs(512, 200000);
        build_empty_gpt(gptVfs);
        const uint8_t index = register_fake(gptVfs, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        bool haveRegions = current_regions(index, gptVfs, regions, regionCount);
        storage::CreatePartitionResult createA = {};
        storage::CreatePartitionResult createB = {};
        const uint64_t requestedBytes = 76000ull * 512ull;
        storage::CreatePartitionRequest createRequest = make_create_request(
            index, storage::PARTITION_SCHEME_GPT, regions[0],
            requestedBytes, false, 0x31);
        const storage::CreatePartitionStatus createAStatus = haveRegions
            ? storage::create_partition(createRequest, createA)
            : storage::CREATE_PARTITION_INVALID_REQUEST;
        haveRegions = current_regions(index, gptVfs, regions, regionCount);
        int secondRegion = -1;
        for (uint16_t i = 0; i < regionCount; ++i) {
            if (regions[i].sectorCount >= 76000) {
                secondRegion = i;
                break;
            }
        }
        createRequest = make_create_request(index,
            storage::PARTITION_SCHEME_GPT,
            secondRegion >= 0 ? regions[secondRegion] : regions[0],
            requestedBytes, false, 0x71);
        const storage::CreatePartitionStatus createBStatus =
            secondRegion >= 0
                ? storage::create_partition(createRequest, createB)
                : storage::CREATE_PARTITION_INVALID_REQUEST;
        storage::PartitionEntry partA = createA.createdPartition;
        storage::PartitionEntry partB = createB.createdPartition;
        storage::Fat32FormatRequest formatA = make_format_request(
            index, partA, "ALPHA", 0xA1B2C301u);
        storage::Fat32FormatRequest formatB = make_format_request(
            index, partB, "BETA", 0xA1B2C302u);
        storage::Fat32FormatResult formatResultA = {};
        storage::Fat32FormatResult formatResultB = {};
        const storage::Fat32FormatStatus formatStatusA =
            storage::format_fat32_partition(formatA, formatResultA);
        const storage::Fat32FormatStatus formatStatusB =
            storage::format_fat32_partition(formatB, formatResultB);
        check(createAStatus == storage::CREATE_PARTITION_SUCCESS &&
              createBStatus == storage::CREATE_PARTITION_SUCCESS &&
              partA.partitionNumber == 1 && partB.partitionNumber == 2,
              "fake GPT disk receives two independently identified FAT32 candidates");
        check(formatStatusA == storage::FAT32_FORMAT_SUCCESS &&
              formatStatusB == storage::FAT32_FORMAT_SUCCESS &&
              vfs::mount_count() == 0 &&
              independent_verify_fat32(gptVfs, partA, "ALPHA", 0xA1B2C301u) &&
              independent_verify_fat32(gptVfs, partB, "BETA", 0xA1B2C302u),
              "DM7 formatter creates two FAT32 filesystems and leaves them unmounted");

        const uint32_t readsBeforeUnmountedPreview = gptVfs.reads;
        const storage::MountProtection unmountedPreview =
            storage::query_mount_presence(createA.targetIdentity);
        check(unmountedPreview.safety == storage::DEVICE_UNMOUNTED &&
              gptVfs.reads == readsBeforeUnmountedPreview,
              "unmounted FAT32 preview reports no mount without issuing block I/O");

        const uint64_t parentRegistration = createA.targetIdentity.registrationId;
        char proposed[128] = {};
        const bool pathProposed = vfs::propose_partition_mount_path(
            index, partA.partitionNumber, proposed, sizeof(proposed));
        const std::string expectedPath = "/mnt/disk" +
            std::to_string(index) + "-part" +
            std::to_string(partA.partitionNumber);
        char collisionFallback[128] = {}, collisionFallbackAgain[128] = {};
        const uint8_t temporaryMountSlot = vfs::VFS_MAX_MOUNTS - 1;
        vfs::test_set_mount(temporaryMountSlot, true, index, proposed);
        const bool fallbackProposed = vfs::propose_partition_mount_path(
            index, partA.partitionNumber, collisionFallback,
            sizeof(collisionFallback));
        const bool fallbackRepeated = vfs::propose_partition_mount_path(
            index, partA.partitionNumber, collisionFallbackAgain,
            sizeof(collisionFallbackAgain));
        vfs::test_set_mount(temporaryMountSlot, false, index, nullptr);
        const bool pathPolicy = pathProposed && proposed == expectedPath &&
            fallbackProposed && fallbackRepeated &&
            std::string(collisionFallback) == expectedPath + "-2" &&
            std::strcmp(collisionFallback, collisionFallbackAgain) == 0;
        const vfs::PartitionMountResult mountAResult = vfs::mount_partition_detailed(
            "/mnt/a", index, partA.partitionNumber, parentRegistration, &partA);
        storage::TargetIdentity deleteTarget = {};
        storage::capture_target_identity(index, deleteTarget);
        storage::DeletePartitionResult mountedDeleteA = {};
        storage::DeletePartitionResult peerDeleteB = {};
        const uint32_t deleteProbeWritesBefore = gptVfs.writeAttempts;
        const storage::DeletePartitionStatus mountedDeleteAStatus =
            storage::probe_delete_partition(deleteTarget,
                                            storage::PARTITION_SCHEME_GPT,
                                            partA, mountedDeleteA);
        const storage::DeletePartitionStatus peerDeleteBStatus =
            storage::probe_delete_partition(deleteTarget,
                                            storage::PARTITION_SCHEME_GPT,
                                            partB, peerDeleteB);
        const vfs::PartitionMountResult duplicateResult =
            vfs::mount_partition_detailed("/mnt/a-copy", index,
                partA.partitionNumber, parentRegistration, &partA);
        const vfs::PartitionMountResult pathCollision =
            vfs::mount_partition_detailed("/mnt/a", index,
                partB.partitionNumber, parentRegistration, &partB);
        const uint32_t writesBeforeReadOnlyMount = gptVfs.writeAttempts;
        const uint32_t flushesBeforeReadOnlyMount = gptVfs.flushes;
        const vfs::PartitionMountResult mountBResult = vfs::mount_partition_detailed(
            "/mnt/b", index, partB.partitionNumber, parentRegistration, &partB,
            true);
        const uint8_t mountBIndex = vfs::mount_index_for_path("/mnt/b");
        const vfs::MountPoint* mountBReadOnly =
            vfs::get_mount_by_index(mountBIndex);
        const uint8_t rejectedWritePayload[] = { 'R', 'O' };
        const int32_t readOnlyCreateResult = vfs::create_file(
            "/mnt/b/read-only-check.txt", rejectedWritePayload,
            sizeof(rejectedWritePayload));
        const bool explicitReadOnlyMount = mountBResult.error ==
                vfs::PARTITION_MOUNT_OK && mountBReadOnly &&
            mountBReadOnly->readOnly && readOnlyCreateResult ==
                vfs::VFS_ERR_READ_ONLY && gptVfs.writeAttempts ==
                writesBeforeReadOnlyMount && gptVfs.flushes ==
                flushesBeforeReadOnlyMount;
        const uint8_t mountAIndex = vfs::mount_index_for_path("/mnt/a");
        const vfs::MountPoint* mountA = vfs::get_mount_by_index(mountAIndex);
        storage::TargetIdentity mountedTarget = {};
        storage::capture_target_identity(index, mountedTarget);
        const vfs::Status previewPeerUnmount = vfs::unmount("/mnt/b");
        const uint32_t previewBenchmarkIterations = 64;
        bool fullProtectionStable = true;
        const uint32_t readsBeforeFullProtection = gptVfs.reads;
        const auto fullProtectionStart = std::chrono::steady_clock::now();
        for (uint32_t iteration = 0;
             iteration < previewBenchmarkIterations; ++iteration) {
            const storage::MountProtection fullProtection =
                storage::query_mount_protection(mountedTarget);
            fullProtectionStable = fullProtectionStable &&
                fullProtection.safety == storage::DEVICE_MOUNTED &&
                fullProtection.partitionIdentityKnown;
        }
        const auto fullProtectionElapsed =
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - fullProtectionStart).count();
        const uint32_t fullProtectionReads =
            gptVfs.reads - readsBeforeFullProtection;

        bool presenceStable = true;
        const uint32_t readsBeforePresence = gptVfs.reads;
        const auto presenceStart = std::chrono::steady_clock::now();
        for (uint32_t iteration = 0;
             iteration < previewBenchmarkIterations; ++iteration) {
            const storage::MountProtection presence =
                storage::query_mount_presence(mountedTarget);
            presenceStable = presenceStable &&
                presence.safety == storage::DEVICE_MOUNTED &&
                !presence.partitionIdentityKnown;
        }
        const auto presenceElapsed =
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - presenceStart).count();
        const uint32_t presenceReads = gptVfs.reads - readsBeforePresence;
        const vfs::PartitionMountResult previewPeerRemount =
            vfs::mount_partition_detailed("/mnt/b", index,
                partB.partitionNumber, parentRegistration, &partB);
        std::printf("DM37 mounted GPT preview work (one mounted partition): iterations=%u full-validation-reads=%u full-validation-us=%llu presence-reads=%u presence-us=%llu\n",
            previewBenchmarkIterations, fullProtectionReads,
            static_cast<unsigned long long>(fullProtectionElapsed),
            presenceReads,
            static_cast<unsigned long long>(presenceElapsed));
        check(previewPeerUnmount == vfs::VFS_OK &&
              previewPeerRemount.error == vfs::PARTITION_MOUNT_OK &&
              vfs::mount_count() == 2 &&
              fullProtectionStable && fullProtectionReads != 0 &&
              presenceStable && presenceReads == 0,
              "DM37 repeated mounted render preview checks use live VFS metadata without rereading the GPT partition table");

        const storage::MountProtection mountProtection =
            storage::query_mount_protection(mountedTarget);
        check(pathPolicy && proposed[0] == '/' && mountAResult.error ==
                  vfs::PARTITION_MOUNT_OK && duplicateResult.error ==
                  vfs::PARTITION_MOUNT_ALREADY_MOUNTED && pathCollision.error ==
                  vfs::PARTITION_MOUNT_PATH_OCCUPIED && mountBResult.error ==
                  vfs::PARTITION_MOUNT_OK && mountA && mountA->partitionMount &&
              mountA->fsType == vfs::FS_TYPE_FAT32 &&
              mountA->partitionIdentity.scheme == storage::PARTITION_SCHEME_GPT &&
              mountA->partitionIdentity.parentRegistrationId == parentRegistration &&
              mountA->partitionIdentity.partitionNumber == partA.partitionNumber &&
              mountA->partitionIdentity.startLba == partA.startLba &&
              !mountA->readOnly && explicitReadOnlyMount &&
              mountA->partitionIdentity.endLba == partA.endLba &&
              std::memcmp(mountA->partitionIdentity.uniqueGuid,
                          partA.uniqueGuid, 16) == 0 &&
              vfs::mount_identity_valid(mountAIndex) &&
              mountProtection.safety == storage::DEVICE_MOUNTED &&
              mountProtection.partitionIdentityKnown,
              "VFS mounts exact GPT identity, rejects duplicates and occupied paths, and reports partition protection");
        check(mountedDeleteAStatus == storage::DELETE_PARTITION_MOUNTED &&
              peerDeleteBStatus == storage::DELETE_PARTITION_READY_FOR_CONFIRMATION &&
              gptVfs.writeAttempts == deleteProbeWritesBefore,
              "delete protects the exact mounted GPT partition while allowing its unmounted peer on the same disk");

        storage::Fat32FormatRequest blockedFormat = make_format_request(
            index, partA, "NOPE", 0x01020304u);
        storage::Fat32FormatResult blockedFormatResult = {};
        const storage::Fat32FormatStatus blockedFormatStatus =
            storage::probe_fat32_format_partition(blockedFormat,
                                                   blockedFormatResult);
        storage::UnallocatedRegion mountedRegions[
            storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t mountedRegionCount = 0;
        const bool foundMountedRegions = current_regions(index, gptVfs,
            mountedRegions, mountedRegionCount);
        storage::CreatePartitionRequest blockedCreate = make_create_request(
            index, storage::PARTITION_SCHEME_GPT,
            foundMountedRegions ? mountedRegions[0] : regions[0],
            2ull * 1024ull * 1024ull, false, 0x44);
        const uint32_t writesBeforeBlockedCreate = gptVfs.writeAttempts;
        storage::CreatePartitionResult blockedCreateResult = {};
        const storage::CreatePartitionStatus blockedCreateStatus =
            storage::create_partition(blockedCreate, blockedCreateResult);
        check(blockedFormatStatus == storage::FAT32_FORMAT_MOUNTED &&
              blockedCreateStatus == storage::CREATE_PARTITION_MOUNTED &&
              !blockedCreateResult.writeAttempted &&
              gptVfs.writeAttempts == writesBeforeBlockedCreate,
              "mounted partition makes formatting and partition-table changes fail before writes");

        std::vector<uint8_t> payloadA(1537), payloadB(73);
        for (size_t i = 0; i < payloadA.size(); ++i)
            payloadA[i] = static_cast<uint8_t>((i * 29u + 7u) & 0xFFu);
        for (size_t i = 0; i < payloadB.size(); ++i)
            payloadB[i] = static_cast<uint8_t>((i * 11u + 0x51u) & 0xFFu);
        const std::string rootA = "/mnt/a";
        const std::string rootB = "/mnt/b";
        const std::string dirA = rootA + "/test";
        const std::string fileA = dirA + "/hello.txt";
        const std::string fileB = rootB + "/second.txt";
        const size_t partBOffset = static_cast<size_t>(partB.startLba) * 512;
        const size_t partBEndOffset = partBOffset +
            static_cast<size_t>(partB.sectorCount) * 512;
        const std::vector<uint8_t> partBBefore(
            gptVfs.bytes.begin() + partBOffset,
            gptVfs.bytes.begin() + partBEndOffset);
        const uint64_t backupArrayFirst = gptVfs.sectorCount - 33;
        const std::vector<uint8_t> gptFrontBefore(gptVfs.bytes.begin(),
            gptVfs.bytes.begin() + 34 * 512);
        const std::vector<uint8_t> gptBackBefore(
            gptVfs.bytes.begin() + static_cast<size_t>(backupArrayFirst) * 512,
            gptVfs.bytes.end());
        const std::vector<uint8_t> guardBeforeA(
            gptVfs.bytes.begin() + static_cast<size_t>(partA.startLba - 1) * 512,
            gptVfs.bytes.begin() + static_cast<size_t>(partA.startLba) * 512);
        const std::vector<uint8_t> guardAfterA(
            gptVfs.bytes.begin() + static_cast<size_t>(partA.endLba + 1) * 512,
            gptVfs.bytes.begin() + static_cast<size_t>(partA.endLba + 2) * 512);
        gptVfs.writeLog.clear();
        const uint32_t flushesBeforeFiles = gptVfs.flushes;
        const vfs::HandleToken rootIterator = vfs::opendir(rootA.c_str());
        bool rootEnumerated = rootIterator != 0xFF;
        if (rootIterator != 0xFF) {
            vfs::DirEntry entry = {};
            while (vfs::readdir(rootIterator, &entry)) { }
            vfs::closedir(rootIterator);
        }
        const vfs::Status mkdirStatus = vfs::mkdir(dirA.c_str());
        const int32_t createABytes = vfs::create_file(fileA.c_str(),
            payloadA.data(), static_cast<uint32_t>(payloadA.size()));
        const bool writesAStayBounded = !gptVfs.writeLog.empty() &&
            std::all_of(gptVfs.writeLog.begin(), gptVfs.writeLog.end(),
                [&](const FakeWriteRecord& write) {
                    return write.count != 0 && write.lba >= partA.startLba &&
                        write.lba <= partA.endLba &&
                        write.count <= partA.endLba - write.lba + 1;
                });
        bool partitionBPreservedByA = std::equal(partBBefore.begin(),
            partBBefore.end(), gptVfs.bytes.begin() + partBOffset);
        check(rootEnumerated && mkdirStatus == vfs::VFS_OK &&
              createABytes == static_cast<int32_t>(payloadA.size()) &&
              writesAStayBounded && partitionBPreservedByA,
              "normal VFS root enumeration, mkdir and cross-cluster create/write stay inside GPT partition A");

        gptVfs.writeLog.clear();
        const int32_t createBBytes = vfs::create_file(fileB.c_str(),
            payloadB.data(), static_cast<uint32_t>(payloadB.size()));
        const bool writesBStayBounded = !gptVfs.writeLog.empty() &&
            std::all_of(gptVfs.writeLog.begin(), gptVfs.writeLog.end(),
                [&](const FakeWriteRecord& write) {
                    return write.count != 0 && write.lba >= partB.startLba &&
                        write.lba <= partB.endLba &&
                        write.count <= partB.endLba - write.lba + 1;
                });
        check(createBBytes == static_cast<int32_t>(payloadB.size()) &&
              writesBStayBounded,
              "second simultaneous VFS mount writes only into GPT partition B");

        vfs::HandleToken readHandle = vfs::open(fileA.c_str(), vfs::OPEN_READ);
        std::vector<uint8_t> readbackA(payloadA.size());
        const int32_t bytesReadA = readHandle == 0xFF ? vfs::VFS_ERR_IO
            : vfs::read(readHandle, readbackA.data(),
                        static_cast<uint32_t>(readbackA.size()));
        const bool contentAExact = bytesReadA == static_cast<int32_t>(payloadA.size()) &&
            readbackA == payloadA;
        const vfs::Status closeReadA = readHandle == 0xFF
            ? vfs::VFS_ERR_INVALID : vfs::close(readHandle);
        const vfs::HandleToken dirIterator = vfs::opendir(dirA.c_str());
        bool directoryListedFile = false;
        if (dirIterator != 0xFF) {
            vfs::DirEntry entry = {};
            while (vfs::readdir(dirIterator, &entry))
                if (std::strcmp(entry.name, "hello.txt") == 0 ||
                    std::strcmp(entry.name, "HELLO.TXT") == 0)
                    directoryListedFile = true;
            vfs::closedir(dirIterator);
        }
        const vfs::HandleToken busyHandle = vfs::open(fileA.c_str(), vfs::OPEN_READ);
        const vfs::Status busyUnmount = vfs::unmount(rootA.c_str());
        const vfs::Status closeBusyFile = busyHandle == 0xFF
            ? vfs::VFS_ERR_INVALID : vfs::close(busyHandle);
        const vfs::HandleToken busyDirectory = vfs::opendir(rootA.c_str());
        const vfs::Status busyDirectoryUnmount = vfs::unmount(rootA.c_str());
        if (busyDirectory != 0xFF) vfs::closedir(busyDirectory);
        check(contentAExact && closeReadA == vfs::VFS_OK && directoryListedFile &&
              busyUnmount == vfs::VFS_ERR_BUSY &&
              closeBusyFile == vfs::VFS_OK &&
              busyDirectoryUnmount == vfs::VFS_ERR_BUSY,
              "VFS reopens and verifies exact file bytes and refuses unmount with files or directories open");

        const bool gptMetadataUnchanged =
            std::equal(gptFrontBefore.begin(), gptFrontBefore.end(),
                       gptVfs.bytes.begin()) &&
            std::equal(gptBackBefore.begin(), gptBackBefore.end(),
                gptVfs.bytes.begin() + static_cast<size_t>(backupArrayFirst) * 512);
        const size_t guardBeforeAOffset =
            static_cast<size_t>(partA.startLba - 1) * 512;
        const size_t guardAfterAOffset =
            static_cast<size_t>(partA.endLba + 1) * 512;
        const bool guardsUnchanged =
            std::equal(guardBeforeA.begin(), guardBeforeA.end(),
                       gptVfs.bytes.begin() + guardBeforeAOffset) &&
            std::equal(guardAfterA.begin(), guardAfterA.end(),
                       gptVfs.bytes.begin() + guardAfterAOffset);
        const bool fatCopiesEqual = [&]() {
            const uint8_t* boot = gptVfs.bytes.data() +
                static_cast<size_t>(partA.startLba) * 512;
            const uint32_t reserved = read_u16(boot + 14);
            const uint32_t fatSectors = read_u32(boot + 36);
            const size_t fatBytes = static_cast<size_t>(fatSectors) * 512;
            const size_t firstFat = static_cast<size_t>(partA.startLba + reserved) * 512;
            const size_t secondFat = firstFat + fatBytes;
            return secondFat + fatBytes <= gptVfs.bytes.size() &&
                std::equal(gptVfs.bytes.begin() + firstFat,
                    gptVfs.bytes.begin() + firstFat + fatBytes,
                    gptVfs.bytes.begin() + secondFat);
        }();
        check(gptMetadataUnchanged,
              "VFS writes preserve primary and backup GPT metadata");
        check(guardsUnchanged,
              "VFS writes preserve both sectors adjacent to the mounted partition");
        check(fatCopiesEqual,
              "VFS writes keep the mirrored FAT copies equal");
        check(gptVfs.flushes > flushesBeforeFiles &&
              !gptVfs.flushWriteCounts.empty() &&
              gptVfs.flushWriteCounts.back() == gptVfs.writeLog.size(),
              "VFS FAT writes issue parent flushes after completed sector writes");

        const vfs::Status unmountAStatus = vfs::unmount(rootA.c_str());
        vfs::HandleToken readHandleB = vfs::open(fileB.c_str(), vfs::OPEN_READ);
        std::vector<uint8_t> readbackB(payloadB.size());
        const int32_t bytesReadB = readHandleB == 0xFF ? vfs::VFS_ERR_IO
            : vfs::read(readHandleB, readbackB.data(),
                        static_cast<uint32_t>(readbackB.size()));
        const bool contentBExact = bytesReadB == static_cast<int32_t>(payloadB.size()) &&
            readbackB == payloadB;
        if (readHandleB != 0xFF) vfs::close(readHandleB);
        const vfs::Status unmountBStatus = vfs::unmount(rootB.c_str());
        check(unmountAStatus == vfs::VFS_OK && contentBExact &&
              unmountBStatus == vfs::VFS_OK && vfs::mount_count() == 0,
              "one partition can unmount while the other remains usable");

        fs_fat::init();
        const vfs::PartitionMountResult remountA = vfs::mount_partition_detailed(
            "/mnt/a", index, partA.partitionNumber, parentRegistration, &partA);
        readHandle = vfs::open(fileA.c_str(), vfs::OPEN_READ);
        readbackA.assign(payloadA.size(), 0);
        const int32_t remountBytes = readHandle == 0xFF ? vfs::VFS_ERR_IO
            : vfs::read(readHandle, readbackA.data(),
                        static_cast<uint32_t>(readbackA.size()));
        const bool remountExact = remountA.error == vfs::PARTITION_MOUNT_OK &&
            remountBytes == static_cast<int32_t>(payloadA.size()) &&
            readbackA == payloadA;
        if (readHandle != 0xFF) vfs::close(readHandle);
        const vfs::Status remountUnmount = vfs::unmount(rootA.c_str());
        check(remountExact && remountUnmount == vfs::VFS_OK,
              "fresh VFS/FAT discovery after unmount reads persisted file bytes");

        bool mountStressPassed = true;
        for (uint32_t cycle = 0; cycle < 100; ++cycle) {
            const vfs::PartitionMountResult stressMount =
                vfs::mount_partition_detailed("/mnt/a", index,
                    partA.partitionNumber, parentRegistration, &partA);
            vfs::HandleToken stressHandle = vfs::open(fileA.c_str(), vfs::OPEN_READ);
            std::vector<uint8_t> stressRead(payloadA.size());
            const int32_t stressBytes = stressHandle == 0xFF
                ? vfs::VFS_ERR_IO
                : vfs::read(stressHandle, stressRead.data(),
                    static_cast<uint32_t>(stressRead.size()));
            const vfs::Status stressClose = stressHandle == 0xFF
                ? vfs::VFS_ERR_INVALID : vfs::close(stressHandle);
            const vfs::Status stressUnmount = vfs::unmount("/mnt/a");
            if (stressMount.error != vfs::PARTITION_MOUNT_OK ||
                stressBytes != static_cast<int32_t>(payloadA.size()) ||
                stressRead != payloadA || stressClose != vfs::VFS_OK ||
                stressUnmount != vfs::VFS_OK || vfs::mount_count() != 0) {
                mountStressPassed = false;
                break;
            }
        }
        check(mountStressPassed,
              "100 mount/read/unmount cycles reuse VFS and partition-view slots without leaking mounts or handles");

        const vfs::PartitionMountResult lossMount =
            vfs::mount_partition_detailed("/mnt/loss", index,
                partA.partitionNumber, parentRegistration, &partA);
        const uint8_t lossMountIndex = vfs::mount_index_for_path("/mnt/loss");
        const vfs::MountPoint* lossMountPoint =
            vfs::get_mount_by_index(lossMountIndex);
        const block::PartitionViewHandle lossView = lossMountPoint
            ? lossMountPoint->partitionView : block::PartitionViewHandle{};
        const vfs::HandleToken openLossHandle =
            vfs::open("/mnt/loss/test/hello.txt", vfs::OPEN_READ);
        const vfs::HandleToken lossIterator = vfs::opendir("/mnt/loss/test");
        bool iteratorPrimed = false;
        if (lossIterator != 0xFF) {
            vfs::DirEntry firstEntry{};
            bool hasEntry = false;
            iteratorPrimed = vfs::readdir_detailed(lossIterator,
                &firstEntry, hasEntry) == vfs::VFS_OK && hasEntry;
        }
        gptVfs.failReads = true;
        gptVfs.failReadStatus = block::BLOCK_ERR_NOT_READY;
        uint8_t errorByte = 0;
        const int32_t notReadyRead = openLossHandle == 0xFF
            ? vfs::VFS_ERR_INVALID
            : vfs::read(openLossHandle, &errorByte, 1);
        gptVfs.failReadStatus = block::BLOCK_ERR_TIMEOUT;
        const int32_t timeoutRead = openLossHandle == 0xFF
            ? vfs::VFS_ERR_INVALID
            : vfs::read(openLossHandle, &errorByte, 1);
        bool hasEntry = false;
        vfs::DirEntry errorEntry{};
        const vfs::Status timeoutDirectoryRead = lossIterator == 0xFF
            ? vfs::VFS_ERR_INVALID
            : vfs::readdir_detailed(lossIterator, &errorEntry, hasEntry);
        gptVfs.failReads = false;
        const bool removed = block::mark_device_offline(index,
            parentRegistration);
        const int32_t removedRead = openLossHandle == 0xFF
            ? vfs::VFS_ERR_INVALID
            : vfs::read(openLossHandle, &errorByte, 1);
        const vfs::Status removedDirectoryRead = lossIterator == 0xFF
            ? vfs::VFS_ERR_INVALID
            : vfs::readdir_detailed(lossIterator, &errorEntry, hasEntry);
        const vfs::Status busyOrphanUnmount = vfs::unmount("/mnt/loss");
        const vfs::Status closeRemovedFile = openLossHandle == 0xFF
            ? vfs::VFS_ERR_INVALID : vfs::close(openLossHandle);
        if (lossIterator != 0xFF) vfs::closedir(lossIterator);
        const vfs::Status removeOrphanUnmount = vfs::unmount("/mnt/loss");
        check(lossMount.error == vfs::PARTITION_MOUNT_OK && iteratorPrimed &&
              notReadyRead == vfs::VFS_ERR_NOT_READY &&
              timeoutRead == vfs::VFS_ERR_IO_TIMEOUT &&
              timeoutDirectoryRead == vfs::VFS_ERR_IO_TIMEOUT && removed &&
              removedRead == vfs::VFS_ERR_DEVICE_REMOVED &&
              removedDirectoryRead == vfs::VFS_ERR_DEVICE_REMOVED &&
              busyOrphanUnmount == vfs::VFS_ERR_BUSY &&
              closeRemovedFile == vfs::VFS_ERR_DEVICE_REMOVED &&
              removeOrphanUnmount == vfs::VFS_ERR_DEVICE_REMOVED &&
              vfs::mount_count() == 0 &&
              !block::partition_view_parent_valid(lossView),
              "open file and directory handles report not-ready, timeout and removal; close and explicit stale unmount remain safe");
        if (block::get_device(index)) unregister_fake(index, gptVfs);
        else g_fakeDisks[gptVfs.driverId] = nullptr;
    }

    {
        block::init();
        vfs::test_clear_mounts();
        fs_fat::init();
        FakeDisk mbrVfs(512, 100000);
        set_mbr_signature(mbrVfs);
        const uint8_t index = register_fake(mbrVfs, true, true, true);
        storage::UnallocatedRegion regions[storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        current_regions(index, mbrVfs, regions, regionCount);
        storage::CreatePartitionRequest createRequest = make_create_request(
            index, storage::PARTITION_SCHEME_MBR, regions[0],
            76000ull * 512ull, false, 0x91);
        storage::CreatePartitionResult createResult = {};
        const storage::CreatePartitionStatus createStatus =
            storage::create_partition(createRequest, createResult);
        const storage::PartitionEntry partition = createResult.createdPartition;
        const uint64_t parentRegistration = createRequest.targetSnapshot.registrationId;
        const vfs::PartitionMountResult unformattedMount =
            vfs::mount_partition_detailed("/mnt/unformatted", index,
                partition.partitionNumber, parentRegistration, &partition);
        storage::Fat32FormatRequest formatRequest = make_format_request(
            index, partition, "MBRDATA", 0x77889900u);
        storage::Fat32FormatResult formatResult = {};
        const storage::Fat32FormatStatus formatStatus =
            storage::format_fat32_partition(formatRequest, formatResult);
        const size_t bootSignatureOffset =
            static_cast<size_t>(partition.startLba) * 512 + 510;
        const uint8_t originalBootSignature0 =
            mbrVfs.bytes[bootSignatureOffset];
        const uint8_t originalBootSignature1 =
            mbrVfs.bytes[bootSignatureOffset + 1];
        mbrVfs.bytes[bootSignatureOffset] = 0;
        mbrVfs.bytes[bootSignatureOffset + 1] = 0;
        const vfs::PartitionMountResult invalidBootMount =
            vfs::mount_partition_detailed("/mnt/bad-boot", index,
                partition.partitionNumber, parentRegistration, &partition);
        mbrVfs.bytes[bootSignatureOffset] = originalBootSignature0;
        mbrVfs.bytes[bootSignatureOffset + 1] = originalBootSignature1;
        const vfs::PartitionMountResult mountResult =
            vfs::mount_partition_detailed("/mnt/mbr", index,
                partition.partitionNumber, parentRegistration, &partition);
        const uint8_t mountIndex = vfs::mount_index_for_path("/mnt/mbr");
        const vfs::MountPoint* mount = vfs::get_mount_by_index(mountIndex);
        check(createStatus == storage::CREATE_PARTITION_SUCCESS &&
              unformattedMount.error ==
                  vfs::PARTITION_MOUNT_FILESYSTEM_UNRECOGNIZED &&
              formatStatus == storage::FAT32_FORMAT_SUCCESS &&
              invalidBootMount.error ==
                  vfs::PARTITION_MOUNT_FILESYSTEM_UNRECOGNIZED &&
              mountResult.error == vfs::PARTITION_MOUNT_OK && mount &&
              mount->partitionIdentity.scheme == storage::PARTITION_SCHEME_MBR &&
              mount->partitionIdentity.mbrType == partition.mbrType &&
              mount->partitionIdentity.partitionNumber == partition.partitionNumber,
              "MBR primary FAT32 mounts through the same bounded production VFS path; unformatted media is rejected");

        const std::vector<uint8_t> mbrSectorBefore(
            mbrVfs.bytes.begin(), mbrVfs.bytes.begin() + 512);
        const size_t guardBeforeOffset =
            static_cast<size_t>(partition.startLba - 1) * 512;
        const size_t guardAfterOffset =
            static_cast<size_t>(partition.endLba + 1) * 512;
        const std::vector<uint8_t> guardBefore(
            mbrVfs.bytes.begin() + guardBeforeOffset,
            mbrVfs.bytes.begin() + guardBeforeOffset + 512);
        const std::vector<uint8_t> guardAfter(
            mbrVfs.bytes.begin() + guardAfterOffset,
            mbrVfs.bytes.begin() + guardAfterOffset + 512);
        std::vector<uint8_t> payload(701);
        for (size_t i = 0; i < payload.size(); ++i)
            payload[i] = static_cast<uint8_t>((i * 17u + 3u) & 0xFFu);
        mbrVfs.writeLog.clear();
        const int32_t created = vfs::create_file("/mnt/mbr/round.bin",
            payload.data(), static_cast<uint32_t>(payload.size()));
        vfs::HandleToken handle = vfs::open("/mnt/mbr/round.bin", vfs::OPEN_READ);
        std::vector<uint8_t> readback(payload.size());
        const int32_t bytesRead = handle == 0xFF ? vfs::VFS_ERR_IO
            : vfs::read(handle, readback.data(),
                        static_cast<uint32_t>(readback.size()));
        if (handle != 0xFF) vfs::close(handle);
        bool writesBounded = !mbrVfs.writeLog.empty() &&
            std::all_of(mbrVfs.writeLog.begin(), mbrVfs.writeLog.end(),
                [&](const FakeWriteRecord& write) {
                    return write.count != 0 && write.lba >= partition.startLba &&
                        write.lba <= partition.endLba &&
                        write.count <= partition.endLba - write.lba + 1;
                });
        check(created == static_cast<int32_t>(payload.size()) &&
              bytesRead == static_cast<int32_t>(payload.size()) &&
              readback == payload,
              "MBR FAT32 VFS file round-trip returns exact file bytes");
        check(writesBounded,
              "MBR FAT32 VFS file writes remain inside the selected partition");
        check(std::equal(mbrSectorBefore.begin(), mbrSectorBefore.end(),
                         mbrVfs.bytes.begin()),
              "MBR FAT32 VFS file writes preserve LBA 0");
        check(std::equal(guardBefore.begin(), guardBefore.end(),
                         mbrVfs.bytes.begin() + guardBeforeOffset),
              "MBR FAT32 VFS file writes preserve the preceding guard sector");
        check(std::equal(guardAfter.begin(), guardAfter.end(),
                         mbrVfs.bytes.begin() + guardAfterOffset),
              "MBR FAT32 VFS file writes preserve the following guard sector");
        mbrVfs.failFlushAtCall = mbrVfs.flushes + 1;
        const vfs::Status failedFlushUnmount = vfs::unmount("/mnt/mbr");
        const bool mountRetainedAfterFlushFailure =
            vfs::get_mount_by_index(mountIndex) != nullptr;
        mbrVfs.failFlushAtCall = 0;
        const vfs::Status unmountAfterFlushRetry = vfs::unmount("/mnt/mbr");
        check(failedFlushUnmount == vfs::VFS_ERR_IO &&
              mountRetainedAfterFlushFailure &&
              unmountAfterFlushRetry == vfs::VFS_OK,
              "failed unmount flush keeps the MBR mount active for retry; successful flush releases it");

        const uint8_t legacyMountIndex = vfs::mount("/mnt/legacy", index);
        const vfs::MountPoint* legacyMount =
            vfs::get_mount_by_index(legacyMountIndex);
        mbrVfs.writeLog.clear();
        const int32_t legacyCreate = vfs::create_file(
            "/mnt/legacy/legacy.bin", payload.data(),
            static_cast<uint32_t>(payload.size()));
        const bool legacyWritesBounded = !mbrVfs.writeLog.empty() &&
            std::all_of(mbrVfs.writeLog.begin(), mbrVfs.writeLog.end(),
                [&](const FakeWriteRecord& write) {
                    return write.count != 0 && write.lba >= partition.startLba &&
                        write.lba <= partition.endLba &&
                        write.count <= partition.endLba - write.lba + 1;
                });
        const bool legacyIdentityExact = legacyMount &&
            legacyMount->partitionMount &&
            legacyMount->partitionIdentity.partitionNumber ==
                partition.partitionNumber &&
            legacyMount->partitionIdentity.startLba == partition.startLba &&
            legacyMount->partitionIdentity.endLba == partition.endLba &&
            vfs::mount_identity_valid(legacyMountIndex);
        const vfs::Status legacyUnmount = vfs::unmount("/mnt/legacy");
        check(legacyMountIndex != 0xFF && legacyIdentityExact &&
              legacyCreate == static_cast<int32_t>(payload.size()) &&
              legacyWritesBounded && legacyUnmount == vfs::VFS_OK,
              "legacy MBR auto-mount is represented by an exact bounded VFS partition view");

        FakeDisk readOnlyDisk(512, mbrVfs.sectorCount);
        readOnlyDisk.bytes = mbrVfs.bytes;
        const uint8_t readOnlyIndex = register_fake(readOnlyDisk, false);
        storage::TargetIdentity readOnlyIdentity = {};
        storage::capture_target_identity(readOnlyIndex, readOnlyIdentity);
        storage::PartitionTableModel readOnlyTable = {};
        storage::PartitionEntry readOnlyPartition = {};
        parse_first_partition(readOnlyIndex, readOnlyTable, readOnlyPartition);
        const vfs::PartitionMountResult readOnlyMountResult =
            vfs::mount_partition_detailed("/mnt/read-only", readOnlyIndex,
                readOnlyPartition.partitionNumber,
                readOnlyIdentity.registrationId, &readOnlyPartition);
        const uint8_t readOnlyMountIndex =
            vfs::mount_index_for_path("/mnt/read-only");
        const vfs::MountPoint* readOnlyMount =
            vfs::get_mount_by_index(readOnlyMountIndex);
        const uint32_t readsBeforeReadOnlyPresence = readOnlyDisk.reads;
        const storage::MountProtection readOnlyPresence =
            storage::query_mount_presence(readOnlyIdentity);
        const uint32_t readsAfterReadOnlyPresence = readOnlyDisk.reads;
        const uint8_t originalMbrStartLbaByte = readOnlyDisk.bytes[446u + 8u];
        readOnlyDisk.bytes[446u + 8u] ^= 0x01u;
        const bool changedTableRejectedByFullIdentityCheck =
            !vfs::mount_identity_valid(readOnlyMountIndex);
        const uint32_t readsBeforeChangedTablePresence = readOnlyDisk.reads;
        const storage::MountProtection changedTablePresence =
            storage::query_mount_presence(readOnlyIdentity);
        const uint32_t readsAfterChangedTablePresence = readOnlyDisk.reads;
        readOnlyDisk.bytes[446u + 8u] = originalMbrStartLbaByte;
        const int32_t readOnlyWrite = vfs::create_file(
            "/mnt/read-only/no.txt", payload.data(),
            static_cast<uint32_t>(payload.size()));
        check(readOnlyMountResult.error == vfs::PARTITION_MOUNT_OK &&
              readOnlyMount && readOnlyMount->readOnly &&
              readOnlyPresence.safety == storage::DEVICE_MOUNTED &&
              readsAfterReadOnlyPresence == readsBeforeReadOnlyPresence &&
              changedTableRejectedByFullIdentityCheck &&
              changedTablePresence.safety == storage::DEVICE_MOUNTED &&
              readsAfterChangedTablePresence == readsBeforeChangedTablePresence &&
              readOnlyWrite == vfs::VFS_ERR_READ_ONLY &&
              readOnlyDisk.writeLog.empty(),
              "read-only parent creates a read-only VFS mount; live render presence checks issue no block reads and FAT writes stay blocked");

        const fs_fat::FATVolume* mountedVolume = readOnlyMount
            ? fs_fat::get_volume(readOnlyMount->fsVolumeIndex) : nullptr;
        const block::BlockEndpoint staleEndpoint = mountedVolume
            ? mountedVolume->endpoint : block::BlockEndpoint{};
        const uint8_t staleMountIndex = readOnlyMountIndex;
        check(unregister_fake(readOnlyIndex, readOnlyDisk),
              "parent can be removed after per-I/O pins are released");
        FakeDisk replacement(512, mbrVfs.sectorCount);
        replacement.bytes = mbrVfs.bytes;
        const uint8_t replacementIndex = register_fake(replacement, true,
                                                       true, true);
        replacement.readLog.clear();
        alignas(4096) uint8_t staleBuffer[4096] = {};
        const block::Status staleIo = block::read_endpoint(staleEndpoint,
            0, 1, staleBuffer);
        const bool invalidMount = !vfs::mount_identity_valid(staleMountIndex);
        const size_t replacementReads = replacement.readLog.size();
        const vfs::Status staleBackingStatus =
            vfs::mount_backing_status(staleMountIndex);
        storage::TargetIdentity replacementIdentity = {};
        storage::capture_target_identity(replacementIndex,
                                         replacementIdentity);
        const storage::MountProtection replacementMountProtection =
            storage::query_mount_protection(replacementIdentity);
        const storage::MountProtection staleTargetPresence =
            storage::query_mount_presence(readOnlyIdentity);
        const storage::MountProtection replacementPresence =
            storage::query_mount_presence(replacementIdentity);
        const vfs::Status invalidUnmount = vfs::unmount("/mnt/read-only");
        check(replacementIndex == readOnlyIndex && staleIo ==
                  block::BLOCK_ERR_NO_MEDIA && invalidMount &&
              replacementReads == 0 &&
              staleBackingStatus == vfs::VFS_ERR_DEVICE_REMOVED &&
              staleTargetPresence.safety == storage::DEVICE_IDENTITY_UNKNOWN &&
              replacementPresence.safety == storage::DEVICE_UNMOUNTED &&
              replacementMountProtection.safety == storage::DEVICE_UNMOUNTED &&
              invalidUnmount == vfs::VFS_ERR_DEVICE_REMOVED &&
              vfs::get_mount_by_index(staleMountIndex) == nullptr,
              "removed parent and reused slot invalidate mounted I/O without touching the replacement; cleanup remains possible");
        unregister_fake(replacementIndex, replacement);

        const uint8_t reinsertedIndex = register_fake(readOnlyDisk, false);
        block::BlockDevice reinsertedDevice = {};
        block::copy_device(reinsertedIndex, reinsertedDevice);
        const vfs::PartitionMountResult reinsertedMount =
            vfs::mount_partition_detailed("/mnt/reinserted", reinsertedIndex,
                readOnlyPartition.partitionNumber,
                reinsertedDevice.registrationId, &readOnlyPartition);
        const uint8_t reinsertedMountIndex =
            vfs::mount_index_for_path("/mnt/reinserted");
        readOnlyDisk.readLog.clear();
        const block::Status oldViewAfterReinsert = block::read_endpoint(
            staleEndpoint, 0, 1, staleBuffer);
        const size_t reinsertedReadsFromOldView = readOnlyDisk.readLog.size();
        const bool reinsertIdentityFresh = reinsertedIndex == readOnlyIndex &&
            reinsertedDevice.registrationId != readOnlyIdentity.registrationId &&
            reinsertedMount.error == vfs::PARTITION_MOUNT_OK &&
            reinsertedMountIndex != 0xFF &&
            vfs::mount_identity_valid(reinsertedMountIndex) &&
            oldViewAfterReinsert == block::BLOCK_ERR_NO_MEDIA &&
            reinsertedReadsFromOldView == 0;
        const vfs::Status reinsertedUnmount = vfs::unmount("/mnt/reinserted");
        check(reinsertIdentityFresh && reinsertedUnmount == vfs::VFS_OK,
              "reinserting the exact backing bytes gets a fresh registration while the old partition view stays stale");
        unregister_fake(reinsertedIndex, readOnlyDisk);

        FakeDisk mountChurn(512, 4096);
        const uint8_t registryCountBeforeChurn = block::device_count();
        uint64_t previousRegistrationId = 0;
        uint8_t firstChurnSlot = 0xFF;
        bool registryStressPassed = true;
        for (uint32_t cycle = 0; cycle < 100; ++cycle) {
            const uint8_t churnIndex = register_fake(mountChurn);
            block::BlockDevice churnDevice = {};
            if (churnIndex == 0xFF ||
                !block::copy_device(churnIndex, churnDevice) ||
                (cycle != 0 && churnIndex != firstChurnSlot) ||
                churnDevice.registrationId <= previousRegistrationId ||
                !unregister_fake(churnIndex, mountChurn)) {
                registryStressPassed = false;
                break;
            }
            if (cycle == 0) firstChurnSlot = churnIndex;
            previousRegistrationId = churnDevice.registrationId;
        }
        check(registryStressPassed &&
              block::device_count() == registryCountBeforeChurn,
              "100 fake-device register/unregister cycles reuse slots with strictly fresh identities and no registry leaks");

        const vfs::PartitionMountResult writeLossMount =
            vfs::mount_partition_detailed("/mnt/write-loss", index,
                partition.partitionNumber, parentRegistration, &partition);
        const uint32_t writeAttemptsBeforeLoss = mbrVfs.writeAttempts;
        mbrVfs.removeOnWriteAtCall = writeAttemptsBeforeLoss + 3;
        const uint8_t lossPayload[] = {0x14, 0x29, 0x3E, 0x53, 0x68};
        const int32_t fileWriteLoss = vfs::create_file(
            "/mnt/write-loss/loss.bin", lossPayload,
            sizeof(lossPayload));
        const uint8_t writeLossMountIndex =
            vfs::mount_index_for_path("/mnt/write-loss");
        const vfs::Status writeLossBackingStatus = writeLossMountIndex == 0xFF
            ? vfs::VFS_ERR_NOT_MOUNT
            : vfs::mount_backing_status(writeLossMountIndex);
        const vfs::Status writeLossCleanup =
            vfs::unmount("/mnt/write-loss");
        check(writeLossMount.error == vfs::PARTITION_MOUNT_OK &&
              fileWriteLoss == vfs::VFS_ERR_DEVICE_REMOVED &&
              mbrVfs.removed &&
              mbrVfs.writeAttempts == writeAttemptsBeforeLoss + 3 &&
              writeLossBackingStatus == vfs::VFS_ERR_DEVICE_REMOVED &&
              writeLossCleanup == vfs::VFS_ERR_DEVICE_REMOVED &&
              vfs::mount_count() == 0 && block::get_device(index) == nullptr,
              "device loss during a FAT file write is surfaced, stops callbacks, and still permits orphan mount cleanup");
        if (block::get_device(index)) unregister_fake(index, mbrVfs);
        else g_fakeDisks[mbrVfs.driverId] = nullptr;

    }

    {
        block::init();
        vfs::test_clear_mounts();
        fs_fat::init();
        FakeDisk flushLossDisk(512, 100000);
        set_mbr_signature(flushLossDisk);
        set_mbr_partition(flushLossDisk, 0, 0, 0x0C, 2048, 80000);
        const uint8_t flushLossIndex = register_fake(
            flushLossDisk, true, true, true);
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = {};
        const bool parsed = parse_first_partition(flushLossIndex, table,
                                                   partition);
        storage::Fat32FormatRequest request = make_format_request(
            flushLossIndex, partition, "FLUSHLSS", 0x8899AABBu);
        storage::Fat32FormatResult formatResult = {};
        const storage::Fat32FormatStatus formatted = parsed
            ? storage::format_fat32_partition(request, formatResult)
            : storage::FAT32_FORMAT_INVALID_REQUEST;
        block::BlockDevice parent = {};
        block::copy_device(flushLossIndex, parent);
        const vfs::PartitionMountResult mountResult =
            vfs::mount_partition_detailed("/mnt/flush-loss", flushLossIndex,
                partition.partitionNumber, parent.registrationId, &partition);
        const uint32_t flushesBeforeRemoval = flushLossDisk.flushes;
        flushLossDisk.removeOnFlush = true;
        flushLossDisk.removeOnFlushAt = flushesBeforeRemoval + 1;
        const vfs::Status unmountStatus = vfs::unmount("/mnt/flush-loss");
        check(formatted == storage::FAT32_FORMAT_SUCCESS &&
              mountResult.error == vfs::PARTITION_MOUNT_OK &&
              unmountStatus == vfs::VFS_ERR_DEVICE_REMOVED &&
              flushLossDisk.removed &&
              flushLossDisk.flushes == flushesBeforeRemoval + 1 &&
              vfs::mount_count() == 0 &&
              block::get_device(flushLossIndex) == nullptr,
              "device removal during unmount flush reports loss and releases the stale mount without another callback");
        if (block::get_device(flushLossIndex))
            unregister_fake(flushLossIndex, flushLossDisk);
        else
            g_fakeDisks[flushLossDisk.driverId] = nullptr;
    }

    {
        block::init();
        vfs::test_clear_mounts();
        fs_fat::init();
        FakeDisk dm37Disk(512, 100000);
        set_mbr_signature(dm37Disk);
        set_mbr_partition(dm37Disk, 0, 0, 0x0C, 2048, 80000);
        const uint8_t dm37Index = register_fake(dm37Disk, true, true, true);
        storage::PartitionTableModel dm37Table = {};
        storage::PartitionEntry dm37Partition = {};
        const bool dm37Parsed = parse_first_partition(
            dm37Index, dm37Table, dm37Partition);
        storage::Fat32FormatRequest dm37FormatRequest = make_format_request(
            dm37Index, dm37Partition, "DM37DATA", 0x37A1B2C3u);
        storage::Fat32FormatResult dm37FormatResult = {};
        const storage::Fat32FormatStatus dm37FormatStatus = dm37Parsed
            ? storage::format_fat32_partition(dm37FormatRequest,
                                               dm37FormatResult)
            : storage::FAT32_FORMAT_INVALID_REQUEST;
        block::BlockDevice dm37Parent = {};
        block::copy_device(dm37Index, dm37Parent);
        app::KernelWindow mountDialogWindow;
        app::Widget mountConfirmWidget = {};
        mountConfirmWidget.id = 41;
        mountConfirmWidget.type = app::WidgetType::Button;
        mountConfirmWidget.visible = true;
        mountConfirmWidget.enabled = true;
        app::Widget mountCancelWidget = {};
        mountCancelWidget.id = 42;
        mountCancelWidget.type = app::WidgetType::Button;
        mountCancelWidget.visible = true;
        mountCancelWidget.enabled = true;
        mountDialogWindow.widgetCount = 2;
        mountDialogWindow.widgets[0] = mountConfirmWidget;
        mountDialogWindow.widgets[1] = mountCancelWidget;
        bool mountModalOpen = true;
        int mountConfirmCalls = 0;
        int mountCancelCalls = 0;
        vfs::PartitionMountResult dm37Mount = {};
        const uint32_t mountCancelReads = dm37Disk.reads;
        const uint32_t mountCancelWrites = dm37Disk.writeAttempts;
        const uint32_t mountCancelFlushes = dm37Disk.flushes;
        const auto mountModalClick = [&](int widgetId) {
            const apps::disk_manager_input_focus::ModalButtonAction action =
                apps::disk_manager_input_focus::modal_button_action(
                    mountModalOpen, widgetId, 41, 42);
            if (action == apps::disk_manager_input_focus::MODAL_BUTTON_CANCEL) {
                ++mountCancelCalls;
                mountModalOpen = false;
            } else if (action ==
                       apps::disk_manager_input_focus::MODAL_BUTTON_CONFIRM) {
                ++mountConfirmCalls;
                dm37Mount = vfs::mount_partition_detailed("/mnt/dm37",
                    dm37Index, dm37Partition.partitionNumber,
                    dm37Parent.registrationId, &dm37Partition);
                mountModalOpen = false;
            }
        };
        const bool mountCancelDispatched =
            app::dispatch_focused_button_activation(&mountDialogWindow, 42,
                app::focused_button_widget_id_for_index(2, 2, 42), '\n',
                mountModalClick);
        check(mountCancelDispatched && mountCancelCalls == 1 &&
              mountConfirmCalls == 0 && !mountModalOpen &&
              vfs::mount_count() == 0 && dm37Disk.reads == mountCancelReads &&
              dm37Disk.writeAttempts == mountCancelWrites &&
              dm37Disk.flushes == mountCancelFlushes,
              "DM37 production widget dispatch routes Mount Cancel to zero VFS calls, reads, writes, and Flushes");
        mountModalOpen = true;
        const uint8_t mountConfirmFocus =
            apps::disk_manager_input_focus::next_mount_confirmation_focus(2);
        const bool mountConfirmDispatched =
            app::dispatch_focused_button_activation(&mountDialogWindow, 41,
                app::focused_button_widget_id_for_index(
                    mountConfirmFocus, 3, 41), '\n', mountModalClick);
        check(mountConfirmDispatched && mountConfirmCalls == 1 &&
              mountCancelCalls == 1 &&
              dm37Mount.error == vfs::PARTITION_MOUNT_OK &&
              vfs::mount_count() == 1,
              "DM37 deliberate focused Mount dispatch reaches production VFS Mount exactly once");
        const uint8_t dm37Payload[] = {
            0xD3, 0x37, 0x01, 0x02, 0x03, 0xF0, 0x0D, 0x7A, 0x55
        };
        const int32_t dm37Created = vfs::create_file("/mnt/dm37/round.bin",
            dm37Payload, sizeof(dm37Payload));
        const uint8_t dm37MountIndex = vfs::mount_index_for_path("/mnt/dm37");
        vfs::MountIdentity dm37Identity = {};
        const bool dm37IdentityCaptured = vfs::capture_mount_identity(
            dm37MountIndex, dm37Identity);
        storage::TargetIdentity dm37Target = {};
        vfs::MountPoint dm37Snapshot = {};
        apps::disk_manager_dismount_ui::CapturedTarget dm37GuiTarget = {};
        const bool dm37GuiTargetCaptured =
            storage::capture_target_identity(dm37Index, dm37Target) &&
            vfs::copy_mount_snapshot(dm37MountIndex, dm37Snapshot) &&
            apps::disk_manager_dismount_ui::capture_target(
                dm37Target, dm37Partition, dm37Identity, dm37Snapshot,
                dm37GuiTarget);
        const uint32_t flushesBeforeGuiConfirmation = dm37Disk.flushes;
        check(dm37GuiTargetCaptured &&
              apps::disk_manager_dismount_ui::partition_table_has_unique_entry(
                  dm37Table, dm37Partition) &&
              apps::disk_manager_dismount_ui::binding_matches(
                  dm37GuiTarget, dm37Target, dm37Identity, dm37Snapshot) &&
              dm37GuiTarget.mountPath[0] == '/' &&
              vfs::mount_count() == 1 &&
              dm37Disk.flushes == flushesBeforeGuiConfirmation,
              "DM37 GUI target capture binds the exact mounted partition and opening confirmation performs no Flush or dismount");

        storage::PartitionTableModel changedDm37Table = dm37Table;
        if (changedDm37Table.partitionCount != 0)
            ++changedDm37Table.partitions[0].startLba;
        storage::PartitionTableModel duplicateDm37Table = dm37Table;
        if (duplicateDm37Table.partitionCount < storage::MAX_PARSED_PARTITIONS &&
            duplicateDm37Table.partitionCount != 0) {
            duplicateDm37Table.partitions[duplicateDm37Table.partitionCount] =
                duplicateDm37Table.partitions[0];
            ++duplicateDm37Table.partitionCount;
        }
        check(changedDm37Table.partitionCount != 0 &&
              !apps::disk_manager_dismount_ui::partition_table_has_unique_entry(
                  changedDm37Table, dm37Partition) &&
              !apps::disk_manager_dismount_ui::partition_table_has_unique_entry(
                  duplicateDm37Table, dm37Partition),
              "DM37 final confirmation rejects changed or ambiguous captured partition-table identity");

        const vfs::HandleToken busyFile = vfs::open(
            "/mnt/dm37/round.bin", vfs::OPEN_READ);
        vfs::MountPoint dm37BusySnapshot = {};
        const bool busySnapshotCopied = vfs::copy_mount_snapshot(
            dm37MountIndex, dm37BusySnapshot);
        const auto busyAdmission =
            apps::disk_manager_dismount_ui::admission_reason(
                dm37GuiTargetCaptured,
                busySnapshotCopied && dm37IdentityCaptured,
                false, false, false,
                dm37BusySnapshot.openFileReferences != 0 ||
                    dm37BusySnapshot.openDirectoryReferences != 0 ||
                    dm37BusySnapshot.activeOperations != 0,
                true);
        const vfs::Status busyFileDismount = dm37IdentityCaptured
            ? vfs::dismount(dm37Identity) : vfs::VFS_ERR_INVALID;
        const vfs::Status busyFileClose = busyFile == vfs::INVALID_HANDLE
            ? vfs::VFS_ERR_INVALID : vfs::close(busyFile);
        const vfs::HandleToken busyDirectory = vfs::opendir("/mnt/dm37");
        const vfs::Status busyDirectoryDismount = dm37IdentityCaptured
            ? vfs::dismount(dm37Identity) : vfs::VFS_ERR_INVALID;
        const vfs::Status busyDirectoryClose = busyDirectory == vfs::INVALID_HANDLE
            ? vfs::VFS_ERR_INVALID : vfs::closedir(busyDirectory);

        dm37Disk.attemptUnmountDuringRead = true;
        std::strncpy(dm37Disk.unmountDuringReadPath, "/mnt/dm37",
                     sizeof(dm37Disk.unmountDuringReadPath) - 1);
        vfs::FileInfo duringIoInfo = {};
        const vfs::Status duringIoStat = vfs::stat(
            "/mnt/dm37/round.bin", &duringIoInfo);
        const uint32_t flushesBeforeDismount = dm37Disk.flushes;
        dm37Disk.attemptOpenDuringFlush = true;
        std::strncpy(dm37Disk.openDuringFlushPath,
                     "/mnt/dm37/round.bin",
                     sizeof(dm37Disk.openDuringFlushPath) - 1);
        dm37Disk.attemptUnmountDuringFlush = true;
        std::strncpy(dm37Disk.unmountDuringFlushPath, "/mnt/dm37",
                     sizeof(dm37Disk.unmountDuringFlushPath) - 1);
        app::KernelWindow dismountDialogWindow;
        app::Widget dismountConfirmWidget = {};
        dismountConfirmWidget.id = 51;
        dismountConfirmWidget.type = app::WidgetType::Button;
        dismountConfirmWidget.visible = true;
        dismountConfirmWidget.enabled = true;
        app::Widget dismountCancelWidget = {};
        dismountCancelWidget.id = 52;
        dismountCancelWidget.type = app::WidgetType::Button;
        dismountCancelWidget.visible = true;
        dismountCancelWidget.enabled = true;
        dismountDialogWindow.widgetCount = 2;
        dismountDialogWindow.widgets[0] = dismountConfirmWidget;
        dismountDialogWindow.widgets[1] = dismountCancelWidget;
        bool dismountConfirmationActive = true;
        bool dismountConfirmState = true;
        int dismountConfirmCalls = 0;
        int dismountCancelCalls = 0;
        bool dismountOperationActive = false;
        bool closeDeferredDuringDismount = false;
        vfs::Status dm37Dismount = vfs::VFS_ERR_INVALID;
        const uint32_t dismountCancelWrites = dm37Disk.writeAttempts;
        const uint32_t dismountCancelFlushes = dm37Disk.flushes;
        const auto dismountModalClick = [&](int widgetId) {
            const apps::disk_manager_input_focus::ModalButtonAction action =
                apps::disk_manager_input_focus::modal_button_action(
                    dismountConfirmationActive && dismountConfirmState,
                    widgetId, 51, 52);
            if (action == apps::disk_manager_input_focus::MODAL_BUTTON_CANCEL) {
                ++dismountCancelCalls;
                dismountConfirmationActive = false;
            } else if (action ==
                       apps::disk_manager_input_focus::MODAL_BUTTON_CONFIRM) {
                ++dismountConfirmCalls;
                {
                    std::lock_guard<std::mutex> lock(
                        dm37Disk.blockedFlushMutex);
                    dismountOperationActive = true;
                }
                dm37Dismount = dm37IdentityCaptured
                    ? vfs::dismount(dm37GuiTarget.mount)
                    : vfs::VFS_ERR_INVALID;
                {
                    std::lock_guard<std::mutex> lock(
                        dm37Disk.blockedFlushMutex);
                    dismountOperationActive = false;
                }
                dismountConfirmState = false;
            }
        };
        const bool dismountCancelDispatched =
            app::dispatch_focused_button_activation(&dismountDialogWindow,
                52, app::focused_button_widget_id_for_index(2, 2, 52),
                '\n', dismountModalClick);
        const bool cancelRetainedMount =
            vfs::mount_index_for_path("/mnt/dm37") != 0xFF;
        check(dismountCancelDispatched && dismountCancelCalls == 1 &&
              dismountConfirmCalls == 0 && cancelRetainedMount &&
              dm37Disk.writeAttempts == dismountCancelWrites &&
              dm37Disk.flushes == dismountCancelFlushes,
              "DM37 production widget dispatch routes Dismount Cancel to zero VFS calls and no writes or Flushes");
        dismountConfirmationActive = true;
        const uint8_t dismountConfirmFocus =
            apps::disk_manager_dismount_ui::next_confirmation_focus(2, true);
        {
            std::lock_guard<std::mutex> lock(dm37Disk.blockedFlushMutex);
            dm37Disk.holdFlushCallback = true;
            dm37Disk.flushCallbackBlocked = false;
            dm37Disk.releaseFlushCallback = false;
            dm37Disk.flushCallbackTimedOut = false;
        }
        bool dismountConfirmDispatched = false;
        std::thread guiDismountThread([&]() {
            dismountConfirmDispatched =
                app::dispatch_focused_button_activation(&dismountDialogWindow,
                51, app::focused_button_widget_id_for_index(
                    dismountConfirmFocus, 3, 51), 32,
                dismountModalClick);
        });
        bool finalFlushPaused = false;
        {
            std::unique_lock<std::mutex> lock(dm37Disk.blockedFlushMutex);
            finalFlushPaused = dm37Disk.blockedFlushCondition.wait_for(lock,
                std::chrono::seconds(3), [&]() {
                    return dm37Disk.flushCallbackBlocked;
                });
            closeDeferredDuringDismount =
                apps::disk_manager_input_focus::defer_close_for_active_dismount(
                    dismountOperationActive);
            if (finalFlushPaused)
                dm37Disk.failFlushAtCall = dm37Disk.flushes;
            dm37Disk.releaseFlushCallback = true;
        }
        dm37Disk.blockedFlushCondition.notify_all();
        guiDismountThread.join();
        {
            std::lock_guard<std::mutex> lock(dm37Disk.blockedFlushMutex);
            dm37Disk.holdFlushCallback = false;
        }
        vfs::MountPoint afterCloseFlushFailure = {};
        const bool failureSnapshotCopied = vfs::copy_mount_snapshot(
            dm37MountIndex, afterCloseFlushFailure);
        const bool dismountOperationSettled = !dismountOperationActive &&
            !dm37Disk.flushCallbackTimedOut &&
            dm37Disk.flushes == dismountCancelFlushes + 1 &&
            dm37Dismount == vfs::VFS_ERR_IO && vfs::mount_count() == 1 &&
            failureSnapshotCopied &&
            afterCloseFlushFailure.lifecycleState ==
                vfs::MOUNT_LIFECYCLE_MOUNTED &&
            afterCloseFlushFailure.activeOperations == 0;
        check(finalFlushPaused && closeDeferredDuringDismount &&
              dismountOperationSettled,
              "Close during GUI-dispatched failing final Flush defers destruction, preserves Mounted, and releases active ownership");
        dismountConfirmationActive = false;
        bool flushErrorResultOpen = true;
        int flushErrorResultCloseCalls = 0;
        const uint32_t writesBeforeFlushErrorClose = dm37Disk.writeAttempts;
        const uint32_t flushesBeforeFlushErrorClose = dm37Disk.flushes;
        const auto closeFlushErrorResult = [&](int widgetId) {
            if (widgetId == 52 && flushErrorResultOpen) {
                ++flushErrorResultCloseCalls;
                flushErrorResultOpen = false;
            }
        };
        const bool errorResultCloseDispatched =
            app::dispatch_widget_activation(&dismountDialogWindow, 52,
                closeFlushErrorResult);
        check(errorResultCloseDispatched && !flushErrorResultOpen &&
              flushErrorResultCloseCalls == 1 &&
              dm37Dismount == vfs::VFS_ERR_IO && vfs::mount_count() == 1 &&
              dm37Disk.writeAttempts == writesBeforeFlushErrorClose &&
              dm37Disk.flushes == flushesBeforeFlushErrorClose,
              "closing the terminal final-Flush error result dispatches no retry or underlying storage operation");
        dm37Disk.failFlushAtCall = 0;
        dismountConfirmationActive = true;
        dismountConfirmState = true;
        const uint32_t flushesAfterDeferredFailure = dm37Disk.flushes;
        const bool retryDismountDispatched =
            app::dispatch_focused_button_activation(&dismountDialogWindow,
                51, app::focused_button_widget_id_for_index(
                    dismountConfirmFocus, 3, 51), '\n',
                dismountModalClick);
        check(retryDismountDispatched && dismountConfirmCalls == 2 &&
              dm37Dismount == vfs::VFS_OK &&
              dm37Disk.flushes == flushesAfterDeferredFailure + 1 &&
              vfs::mount_count() == 0,
              "deliberate retry after terminal Flush failure settles exactly one successful Dismount and final Flush");
        check(dismountConfirmDispatched && dismountConfirmCalls == 2 &&
              dismountCancelCalls == 1 && dm37Dismount == vfs::VFS_OK &&
              !dismountConfirmState && dm37Disk.flushes ==
                  dismountCancelFlushes + 2,
              "DM37 focused Space confirmation and explicit retry each reach production VFS Dismount once");
        const uint32_t readsBeforeUnmountedPresence = dm37Disk.reads;
        const storage::MountProtection unmountedPresence =
            storage::query_mount_presence(dm37Target);
        check(dm37FormatStatus == storage::FAT32_FORMAT_SUCCESS &&
              dm37Mount.error == vfs::PARTITION_MOUNT_OK &&
              dm37Created == static_cast<int32_t>(sizeof(dm37Payload)) &&
              dm37IdentityCaptured && busyFile != vfs::INVALID_HANDLE &&
              busySnapshotCopied &&
              dm37BusySnapshot.openFileReferences == 1 &&
              busyAdmission == apps::disk_manager_dismount_ui::
                  DISMOUNT_ADMISSION_BUSY &&
              busyFileDismount == vfs::VFS_ERR_BUSY &&
              busyFileClose == vfs::VFS_OK &&
              busyDirectory != vfs::INVALID_HANDLE &&
              busyDirectoryDismount == vfs::VFS_ERR_BUSY &&
              busyDirectoryClose == vfs::VFS_OK &&
              duringIoStat == vfs::VFS_OK &&
              dm37Disk.unmountDuringReadStatus == vfs::VFS_ERR_BUSY &&
              dm37Disk.unmountDuringReadSnapshotCopied &&
              dm37Disk.unmountDuringReadSnapshot.activeOperations != 0 &&
              dm37Disk.unmountDuringReadSnapshot.openFileReferences == 0 &&
              dm37Disk.unmountDuringReadSnapshot.openDirectoryReferences == 0 &&
              dm37Disk.flushes == flushesBeforeDismount + 2 &&
              dm37Dismount == vfs::VFS_OK &&
              dm37Disk.openDuringFlushResult == vfs::INVALID_HANDLE &&
              dm37Disk.unmountDuringFlushStatus == vfs::VFS_ERR_BUSY &&
              unmountedPresence.safety == storage::DEVICE_UNMOUNTED &&
              dm37Disk.reads == readsBeforeUnmountedPresence &&
              vfs::mount_count() == 0 && !storage::storage_operation_active(),
              "DM37 exact FAT32 dismount rejects file, directory and active-I/O references; quiescence blocks reentrant opens and duplicate teardown");

        const uint32_t flushesAfterFirstDismount = dm37Disk.flushes;
        const vfs::Status repeatedDismount = vfs::dismount(dm37Identity);
        const vfs::PartitionMountResult remount =
            vfs::mount_partition_detailed("/mnt/dm37", dm37Index,
                dm37Partition.partitionNumber, dm37Parent.registrationId,
                &dm37Partition);
        const uint8_t remountIndex = vfs::mount_index_for_path("/mnt/dm37");
        vfs::MountIdentity remountIdentity = {};
        const bool remountIdentityCaptured = vfs::capture_mount_identity(
            remountIndex, remountIdentity);
        vfs::MountPoint remountSnapshot = {};
        const bool remountSnapshotCopied = vfs::copy_mount_snapshot(
            remountIndex, remountSnapshot);
        const storage::MountProtection remountedPresence =
            storage::query_mount_presence(dm37Target);
        const bool replacementRejected = remountSnapshotCopied &&
            !apps::disk_manager_dismount_ui::binding_matches(
                dm37GuiTarget, dm37Target, remountIdentity, remountSnapshot);
        const uint32_t flushesBeforeStaleRequest = dm37Disk.flushes;
        const vfs::Status staleDismount = vfs::dismount(dm37Identity);
        uint8_t dm37Readback[sizeof(dm37Payload)] = {};
        const int32_t dm37Read = vfs::read_file("/mnt/dm37/round.bin",
            dm37Readback, sizeof(dm37Readback));
        const bool dm37ContentExact = dm37Read ==
                static_cast<int32_t>(sizeof(dm37Payload)) &&
            std::memcmp(dm37Readback, dm37Payload, sizeof(dm37Payload)) == 0;
        const vfs::Status secondDismount = remountIdentityCaptured
            ? vfs::dismount(remountIdentity) : vfs::VFS_ERR_INVALID;
        check(dm37Dismount == vfs::VFS_OK &&
              repeatedDismount == vfs::VFS_ERR_MOUNT_STALE &&
              remount.error == vfs::PARTITION_MOUNT_OK &&
              remountIdentityCaptured &&
              replacementRejected &&
              remountedPresence.safety == storage::DEVICE_MOUNTED &&
              remountIdentity.mountGeneration != dm37Identity.mountGeneration &&
              staleDismount == vfs::VFS_ERR_MOUNT_STALE &&
              dm37Disk.flushes == flushesBeforeStaleRequest + 1 &&
              dm37ContentExact && secondDismount == vfs::VFS_OK &&
              dm37Disk.flushes == flushesAfterFirstDismount + 1 &&
              vfs::mount_count() == 0,
              "DM37 mount generations isolate repeated/stale requests and FAT32 content survives explicit dismount and remount");

        const vfs::PartitionMountResult referenceMount =
            vfs::mount_partition_detailed("/mnt/dm37-references", dm37Index,
                dm37Partition.partitionNumber, dm37Parent.registrationId,
                &dm37Partition);
        const uint8_t referenceMountIndex =
            vfs::mount_index_for_path("/mnt/dm37-references");
        vfs::MountIdentity referenceIdentity = {};
        const bool referenceIdentityCaptured = vfs::capture_mount_identity(
            referenceMountIndex, referenceIdentity);
        const vfs::HandleToken firstFileReference = vfs::open(
            "/mnt/dm37-references/round.bin", vfs::OPEN_READ);
        const vfs::HandleToken secondFileReference = vfs::open(
            "/mnt/dm37-references/round.bin", vfs::OPEN_READ);
        const vfs::HandleToken directoryReference = vfs::opendir(
            "/mnt/dm37-references");
        const uint32_t writeAttemptsBeforeBusyReferences =
            dm37Disk.writeAttempts;
        vfs::MountPoint bothReferencesSnapshot = {};
        const bool bothReferencesSnapshotCopied = vfs::copy_mount_snapshot(
            referenceMountIndex, bothReferencesSnapshot);
        const uint32_t flushesBeforeBusyReferenceAttempts = dm37Disk.flushes;
        const vfs::Status invalidReferenceClose = vfs::close(UINT64_MAX);
        const vfs::Status bothReferencesDismount = referenceIdentityCaptured
            ? vfs::dismount(referenceIdentity) : vfs::VFS_ERR_INVALID;
        const vfs::Status firstReferenceClose =
            firstFileReference == vfs::INVALID_HANDLE ? vfs::VFS_ERR_INVALID
            : vfs::close(firstFileReference);
        const uint32_t flushesAfterBothFileReferencesDismount =
            dm37Disk.flushes;
        vfs::MountPoint oneFileAndDirectorySnapshot = {};
        const bool oneFileAndDirectorySnapshotCopied = vfs::copy_mount_snapshot(
            referenceMountIndex, oneFileAndDirectorySnapshot);
        const vfs::Status oneFileAndDirectoryDismount = referenceIdentityCaptured
            ? vfs::dismount(referenceIdentity) : vfs::VFS_ERR_INVALID;
        const uint32_t flushesAfterFileAndDirectoryDismount =
            dm37Disk.flushes;
        const vfs::Status directoryReferenceClose =
            directoryReference == vfs::INVALID_HANDLE ? vfs::VFS_ERR_INVALID
            : vfs::closedir(directoryReference);
        vfs::MountPoint oneFileSnapshot = {};
        const bool oneFileSnapshotCopied = vfs::copy_mount_snapshot(
            referenceMountIndex, oneFileSnapshot);
        const vfs::Status lastFileDismount = referenceIdentityCaptured
            ? vfs::dismount(referenceIdentity) : vfs::VFS_ERR_INVALID;
        const uint32_t flushesAfterLastFileDismount = dm37Disk.flushes;
        const vfs::Status lastReferenceClose =
            secondFileReference == vfs::INVALID_HANDLE ? vfs::VFS_ERR_INVALID
            : vfs::close(secondFileReference);
        const uint32_t flushesBeforeLastReferenceRetry = dm37Disk.flushes;
        const vfs::Status lastReferenceRetry = referenceIdentityCaptured
            ? vfs::dismount(referenceIdentity) : vfs::VFS_ERR_INVALID;
        check(referenceMount.error == vfs::PARTITION_MOUNT_OK &&
              referenceIdentityCaptured &&
              firstFileReference != vfs::INVALID_HANDLE &&
              secondFileReference != vfs::INVALID_HANDLE &&
              directoryReference != vfs::INVALID_HANDLE &&
              bothReferencesSnapshotCopied &&
              bothReferencesSnapshot.openFileReferences == 2 &&
              bothReferencesSnapshot.openDirectoryReferences == 1 &&
              invalidReferenceClose == vfs::VFS_ERR_INVALID &&
              bothReferencesDismount == vfs::VFS_ERR_BUSY &&
              flushesAfterBothFileReferencesDismount ==
                  flushesBeforeBusyReferenceAttempts &&
              firstReferenceClose == vfs::VFS_OK &&
              oneFileAndDirectorySnapshotCopied &&
              oneFileAndDirectorySnapshot.openFileReferences == 1 &&
              oneFileAndDirectorySnapshot.openDirectoryReferences == 1 &&
              oneFileAndDirectoryDismount == vfs::VFS_ERR_BUSY &&
              flushesAfterFileAndDirectoryDismount ==
                  flushesBeforeBusyReferenceAttempts &&
              directoryReferenceClose == vfs::VFS_OK &&
              oneFileSnapshotCopied && oneFileSnapshot.openFileReferences == 1 &&
              oneFileSnapshot.openDirectoryReferences == 0 &&
              lastFileDismount == vfs::VFS_ERR_BUSY &&
              flushesAfterLastFileDismount ==
                  flushesBeforeBusyReferenceAttempts &&
              lastReferenceClose == vfs::VFS_OK &&
              lastReferenceRetry == vfs::VFS_OK &&
              dm37Disk.flushes == flushesBeforeLastReferenceRetry + 1 &&
              dm37Disk.flushes > flushesBeforeBusyReferenceAttempts &&
              dm37Disk.writeAttempts == writeAttemptsBeforeBusyReferences &&
              vfs::mount_count() == 0,
              "DM37 concurrent file/directory references survive busy rejection; one close preserves other ownership, invalid close is inert, and the last close permits a normal retry");

        const vfs::PartitionMountResult failedCloseMount =
            vfs::mount_partition_detailed("/mnt/dm37-close-failure", dm37Index,
                dm37Partition.partitionNumber, dm37Parent.registrationId,
                &dm37Partition);
        const uint8_t failedCloseMountIndex =
            vfs::mount_index_for_path("/mnt/dm37-close-failure");
        vfs::MountIdentity failedCloseIdentity = {};
        const bool failedCloseIdentityCaptured = vfs::capture_mount_identity(
            failedCloseMountIndex, failedCloseIdentity);
        const vfs::HandleToken failedCloseHandle = vfs::open(
            "/mnt/dm37-close-failure/round.bin", vfs::OPEN_RDWR);
        const uint32_t flushesBeforeFailedClose = dm37Disk.flushes;
        dm37Disk.failFlushAtCall = dm37Disk.flushes + 1;
        const vfs::Status failedCloseStatus =
            failedCloseHandle == vfs::INVALID_HANDLE ? vfs::VFS_ERR_INVALID
            : vfs::close(failedCloseHandle);
        dm37Disk.failFlushAtCall = 0;
        vfs::MountPoint failedCloseSnapshot = {};
        const bool failedCloseSnapshotCopied = vfs::copy_mount_snapshot(
            failedCloseMountIndex, failedCloseSnapshot);
        const bool failedHandleWasReleased = vfs::get_handle(
            failedCloseHandle) == nullptr;
        const vfs::Status afterFailedCloseDismount = failedCloseIdentityCaptured
            ? vfs::dismount(failedCloseIdentity) : vfs::VFS_ERR_INVALID;
        check(failedCloseMount.error == vfs::PARTITION_MOUNT_OK &&
              failedCloseIdentityCaptured &&
              failedCloseHandle != vfs::INVALID_HANDLE &&
              failedCloseStatus == vfs::VFS_ERR_IO &&
              failedCloseSnapshotCopied && failedHandleWasReleased &&
              failedCloseSnapshot.openFileReferences == 0 &&
              failedCloseSnapshot.activeOperations == 0 &&
              dm37Disk.flushes == flushesBeforeFailedClose + 2 &&
              afterFailedCloseDismount == vfs::VFS_OK &&
              vfs::mount_count() == 0,
              "DM37 failed write-handle Flush reports the close error, releases only its own reference, and leaves ordinary dismount retry eligible");

        const vfs::PartitionMountResult concurrentCloseMount =
            vfs::mount_partition_detailed("/mnt/dm37-close-in-flight", dm37Index,
                dm37Partition.partitionNumber, dm37Parent.registrationId,
                &dm37Partition);
        const uint8_t concurrentCloseMountIndex =
            vfs::mount_index_for_path("/mnt/dm37-close-in-flight");
        vfs::MountIdentity concurrentCloseIdentity = {};
        const bool concurrentCloseIdentityCaptured = vfs::capture_mount_identity(
            concurrentCloseMountIndex, concurrentCloseIdentity);
        const vfs::HandleToken concurrentCloseHandle = vfs::open(
            "/mnt/dm37-close-in-flight/round.bin", vfs::OPEN_RDWR);
        const uint32_t flushesBeforeConcurrentClose = dm37Disk.flushes;
        {
            std::lock_guard<std::mutex> lock(dm37Disk.blockedFlushMutex);
            dm37Disk.holdFlushCallback = true;
            dm37Disk.flushCallbackBlocked = false;
            dm37Disk.releaseFlushCallback = false;
            dm37Disk.flushCallbackTimedOut = false;
        }
        vfs::Status concurrentCloseStatus = vfs::VFS_ERR_IO;
        std::thread closingFileThread([&]() {
            concurrentCloseStatus = vfs::close(concurrentCloseHandle);
        });
        bool closeFlushEntered = false;
        {
            std::unique_lock<std::mutex> lock(dm37Disk.blockedFlushMutex);
            closeFlushEntered = dm37Disk.blockedFlushCondition.wait_for(
                lock, std::chrono::seconds(3), [&]() {
                    return dm37Disk.flushCallbackBlocked;
                });
        }
        vfs::MountPoint closingReferenceSnapshot = {};
        const bool closingReferenceSnapshotCopied = vfs::copy_mount_snapshot(
            concurrentCloseMountIndex, closingReferenceSnapshot);
        const uint32_t closeFlushesBeforeBusyDismount = dm37Disk.flushes;
        const uint32_t closeWritesBeforeBusyDismount = dm37Disk.writeAttempts;
        const vfs::Status closeInFlightDismount = closeFlushEntered &&
                concurrentCloseIdentityCaptured
            ? vfs::dismount(concurrentCloseIdentity) : vfs::VFS_ERR_INVALID;
        const uint32_t closeFlushesAfterBusyDismount = dm37Disk.flushes;
        const uint32_t closeWritesAfterBusyDismount = dm37Disk.writeAttempts;
        {
            std::lock_guard<std::mutex> lock(dm37Disk.blockedFlushMutex);
            dm37Disk.releaseFlushCallback = true;
        }
        dm37Disk.blockedFlushCondition.notify_all();
        closingFileThread.join();
        bool closeFlushTimedOut = false;
        {
            std::lock_guard<std::mutex> lock(dm37Disk.blockedFlushMutex);
            closeFlushTimedOut = dm37Disk.flushCallbackTimedOut;
            dm37Disk.holdFlushCallback = false;
        }
        vfs::MountPoint closedReferenceSnapshot = {};
        const bool closedReferenceSnapshotCopied = vfs::copy_mount_snapshot(
            concurrentCloseMountIndex, closedReferenceSnapshot);
        const uint32_t closeFlushesBeforeRetry = dm37Disk.flushes;
        const vfs::Status afterConcurrentCloseDismount =
            concurrentCloseIdentityCaptured
                ? vfs::dismount(concurrentCloseIdentity)
                : vfs::VFS_ERR_INVALID;
        check(concurrentCloseMount.error == vfs::PARTITION_MOUNT_OK &&
              concurrentCloseIdentityCaptured &&
              concurrentCloseHandle != vfs::INVALID_HANDLE &&
              closeFlushEntered && closingReferenceSnapshotCopied &&
              closingReferenceSnapshot.openFileReferences == 1 &&
              closingReferenceSnapshot.activeOperations != 0 &&
              closeInFlightDismount == vfs::VFS_ERR_BUSY &&
              closeFlushesBeforeBusyDismount ==
                  flushesBeforeConcurrentClose + 1 &&
              closeFlushesAfterBusyDismount == closeFlushesBeforeBusyDismount &&
              closeWritesAfterBusyDismount == closeWritesBeforeBusyDismount &&
              concurrentCloseStatus == vfs::VFS_OK && !closeFlushTimedOut &&
              closedReferenceSnapshotCopied &&
              closedReferenceSnapshot.openFileReferences == 0 &&
              closedReferenceSnapshot.activeOperations == 0 &&
              closeFlushesBeforeRetry == closeFlushesBeforeBusyDismount &&
              afterConcurrentCloseDismount == vfs::VFS_OK &&
              dm37Disk.flushes == closeFlushesBeforeRetry + 1 &&
              vfs::mount_count() == 0,
              "DM37 dismount remains busy while a concurrent write-handle close owns its reference and active Flush; close settles, releases its own reference, and normal retry succeeds");

        const vfs::PartitionMountResult writeAdmissionMount =
            vfs::mount_partition_detailed("/mnt/dm37-write-admission", dm37Index,
                dm37Partition.partitionNumber, dm37Parent.registrationId,
                &dm37Partition);
        const uint8_t writeAdmissionIndex =
            vfs::mount_index_for_path("/mnt/dm37-write-admission");
        vfs::MountIdentity writeAdmissionIdentity = {};
        const bool writeAdmissionIdentityCaptured = vfs::capture_mount_identity(
            writeAdmissionIndex, writeAdmissionIdentity);
        const uint8_t activeWritePayload[] = {0x37, 0xB1, 0x7E, 0x02};
        dm37Disk.attemptUnmountDuringWrite = true;
        std::strncpy(dm37Disk.unmountDuringWritePath,
                     "/mnt/dm37-write-admission",
                     sizeof(dm37Disk.unmountDuringWritePath) - 1);
        const uint32_t flushesBeforeActiveWrite = dm37Disk.flushes;
        const int32_t activeWriteResult = vfs::write_file(
            "/mnt/dm37-write-admission/write.bin", activeWritePayload,
            sizeof(activeWritePayload));
        const vfs::Status afterActiveWriteDismount =
            writeAdmissionIdentityCaptured
                ? vfs::dismount(writeAdmissionIdentity) : vfs::VFS_ERR_INVALID;
        check(writeAdmissionMount.error == vfs::PARTITION_MOUNT_OK &&
              writeAdmissionIdentityCaptured &&
              activeWriteResult == static_cast<int32_t>(sizeof(activeWritePayload)) &&
              dm37Disk.unmountDuringWriteSnapshotCopied &&
              dm37Disk.unmountDuringWriteSnapshot.activeOperations != 0 &&
              dm37Disk.unmountDuringWriteSnapshot.openFileReferences == 0 &&
              dm37Disk.unmountDuringWriteSnapshot.openDirectoryReferences == 0 &&
              dm37Disk.unmountDuringWriteStatus == vfs::VFS_ERR_BUSY &&
              dm37Disk.writeAttemptsAtUnmountDuringWriteReturn ==
                  dm37Disk.writeAttemptsBeforeUnmountDuringWrite &&
              dm37Disk.flushesAtUnmountDuringWriteReturn == flushesBeforeActiveWrite &&
              afterActiveWriteDismount == vfs::VFS_OK &&
              vfs::mount_count() == 0,
              "DM37 path-level active FAT write with no open handles rejects dismount without nested write or Flush; admission returns after the write settles");

        const vfs::PartitionMountResult enumerationMount =
            vfs::mount_partition_detailed("/mnt/dm37-enumeration", dm37Index,
                dm37Partition.partitionNumber, dm37Parent.registrationId,
                &dm37Partition);
        const uint8_t enumerationMountIndex =
            vfs::mount_index_for_path("/mnt/dm37-enumeration");
        vfs::MountIdentity enumerationIdentity = {};
        const bool enumerationIdentityCaptured = vfs::capture_mount_identity(
            enumerationMountIndex, enumerationIdentity);
        const vfs::HandleToken enumerationHandle = vfs::opendir(
            "/mnt/dm37-enumeration");
        dm37Disk.attemptUnmountDuringRead = true;
        std::strncpy(dm37Disk.unmountDuringReadPath,
                     "/mnt/dm37-enumeration",
                     sizeof(dm37Disk.unmountDuringReadPath) - 1);
        vfs::DirEntry enumeratedEntry = {};
        bool enumerationHasEntry = false;
        const vfs::Status enumerationStatus = enumerationHandle ==
                vfs::INVALID_HANDLE ? vfs::VFS_ERR_INVALID
            : vfs::readdir_detailed(enumerationHandle, &enumeratedEntry,
                                    enumerationHasEntry);
        const uint32_t flushesBeforeEnumerationClose = dm37Disk.flushes;
        const vfs::Status enumerationClose = enumerationHandle ==
                vfs::INVALID_HANDLE ? vfs::VFS_ERR_INVALID
            : vfs::closedir(enumerationHandle);
        const uint32_t flushesAfterEnumerationClose = dm37Disk.flushes;
        const vfs::Status afterEnumerationDismount = enumerationIdentityCaptured
            ? vfs::dismount(enumerationIdentity) : vfs::VFS_ERR_INVALID;
        check(enumerationMount.error == vfs::PARTITION_MOUNT_OK &&
              enumerationIdentityCaptured &&
              enumerationHandle != vfs::INVALID_HANDLE &&
              enumerationStatus == vfs::VFS_OK && enumerationHasEntry &&
              dm37Disk.unmountDuringReadSnapshotCopied &&
              dm37Disk.unmountDuringReadSnapshot.activeOperations != 0 &&
              dm37Disk.unmountDuringReadSnapshot.openDirectoryReferences == 1 &&
              dm37Disk.unmountDuringReadStatus == vfs::VFS_ERR_BUSY &&
              flushesAfterEnumerationClose == flushesBeforeEnumerationClose &&
              dm37Disk.flushes == flushesBeforeEnumerationClose + 1 &&
              enumerationClose == vfs::VFS_OK &&
              afterEnumerationDismount == vfs::VFS_OK &&
              vfs::mount_count() == 0,
              "DM37 live FAT enumeration rejects dismount while its iterator and operation are active, issues no dismount Flush, then permits retry after owner close");

        const vfs::PartitionMountResult concurrentMount =
            vfs::mount_partition_detailed("/mnt/dm37-concurrent", dm37Index,
                dm37Partition.partitionNumber, dm37Parent.registrationId,
                &dm37Partition);
        const uint8_t concurrentMountIndex =
            vfs::mount_index_for_path("/mnt/dm37-concurrent");
        vfs::MountIdentity concurrentIdentity = {};
        const bool concurrentIdentityCaptured = vfs::capture_mount_identity(
            concurrentMountIndex, concurrentIdentity);
        {
            std::lock_guard<std::mutex> lock(dm37Disk.blockedReadMutex);
            dm37Disk.holdReadCallback = true;
            dm37Disk.readCallbackBlocked = false;
            dm37Disk.releaseReadCallback = false;
            dm37Disk.readCallbackTimedOut = false;
        }
        vfs::Status concurrentReadStatus = vfs::VFS_ERR_IO;
        std::thread activeReadThread([&]() {
            vfs::FileInfo concurrentInfo = {};
            concurrentReadStatus = vfs::stat(
                "/mnt/dm37-concurrent/round.bin", &concurrentInfo);
        });
        bool concurrentReadEntered = false;
        {
            std::unique_lock<std::mutex> lock(dm37Disk.blockedReadMutex);
            concurrentReadEntered = dm37Disk.blockedReadCondition.wait_for(
                lock, std::chrono::seconds(3), [&]() {
                    return dm37Disk.readCallbackBlocked;
                });
        }
        vfs::MountPoint concurrentOperationSnapshot = {};
        const bool concurrentSnapshotCopied = vfs::copy_mount_snapshot(
            concurrentMountIndex, concurrentOperationSnapshot);
        const uint32_t flushesBeforeConcurrentAttempt = dm37Disk.flushes;
        const vfs::Status concurrentBusyDismount = concurrentReadEntered &&
                concurrentIdentityCaptured
            ? vfs::dismount(concurrentIdentity) : vfs::VFS_ERR_INVALID;
        const uint32_t flushesAfterConcurrentAttempt = dm37Disk.flushes;
        {
            std::lock_guard<std::mutex> lock(dm37Disk.blockedReadMutex);
            dm37Disk.releaseReadCallback = true;
        }
        dm37Disk.blockedReadCondition.notify_all();
        activeReadThread.join();
        bool concurrentReadTimedOut = false;
        {
            std::lock_guard<std::mutex> lock(dm37Disk.blockedReadMutex);
            concurrentReadTimedOut = dm37Disk.readCallbackTimedOut;
            dm37Disk.holdReadCallback = false;
        }
        const vfs::Status afterConcurrentReadDismount =
            concurrentIdentityCaptured
                ? vfs::dismount(concurrentIdentity) : vfs::VFS_ERR_INVALID;
        check(concurrentMount.error == vfs::PARTITION_MOUNT_OK &&
              concurrentIdentityCaptured && concurrentReadEntered &&
              concurrentSnapshotCopied &&
              concurrentOperationSnapshot.activeOperations != 0 &&
              concurrentOperationSnapshot.openFileReferences == 0 &&
              concurrentOperationSnapshot.openDirectoryReferences == 0 &&
              concurrentBusyDismount == vfs::VFS_ERR_BUSY &&
              flushesBeforeConcurrentAttempt == flushesAfterConcurrentAttempt &&
              concurrentReadStatus == vfs::VFS_OK && !concurrentReadTimedOut &&
              afterConcurrentReadDismount == vfs::VFS_OK &&
              vfs::mount_count() == 0,
              "DM37 two-thread operation admission keeps a path read active without handles, rejects concurrent dismount without Flush, and admits retry after completion");

        const vfs::PartitionMountResult rootSourceMount =
            vfs::mount_partition_detailed("/mnt/dm37-root", dm37Index,
                dm37Partition.partitionNumber, dm37Parent.registrationId,
                &dm37Partition);
        const uint8_t rootSourceIndex =
            vfs::mount_index_for_path("/mnt/dm37-root");
        vfs::MountIdentity rootSourceIdentity = {};
        const bool rootSourceCaptured = vfs::capture_mount_identity(
            rootSourceIndex, rootSourceIdentity);
        const uint8_t rootAliasIndex = vfs::mount_alias("/", "/mnt/dm37-root");
        const uint8_t mountedRootIndex = vfs::mount_index_for_path("/");
        vfs::MountIdentity rootIdentity = {};
        const bool rootIdentityCaptured = vfs::capture_mount_identity(
            mountedRootIndex, rootIdentity);
        const uint8_t systemAliasIndex = vfs::mount_alias(
            "/system", "/mnt/dm37-root");
        const uint8_t mountedSystemIndex = vfs::mount_index_for_path(
            "/system");
        vfs::MountIdentity systemIdentity = {};
        const bool systemIdentityCaptured = vfs::capture_mount_identity(
            mountedSystemIndex, systemIdentity);
        const vfs::Status rootDismount = rootIdentityCaptured
            ? vfs::dismount(rootIdentity) : vfs::VFS_ERR_INVALID;
        const vfs::Status rootPathDismount = vfs::unmount("/");
        const vfs::Status systemDismount = systemIdentityCaptured
            ? vfs::dismount(systemIdentity) : vfs::VFS_ERR_INVALID;
        const vfs::Status systemPathDismount = vfs::unmount("/system");
        const vfs::Status rootBackingDismount = rootSourceCaptured
            ? vfs::dismount(rootSourceIdentity) : vfs::VFS_ERR_INVALID;
        check(rootSourceMount.error == vfs::PARTITION_MOUNT_OK &&
              rootAliasIndex != 0xFF && rootIdentityCaptured &&
              systemAliasIndex != 0xFF && systemIdentityCaptured &&
              rootDismount == vfs::VFS_ERR_BUSY &&
              rootPathDismount == vfs::VFS_ERR_BUSY &&
              systemDismount == vfs::VFS_ERR_BUSY &&
              systemPathDismount == vfs::VFS_ERR_BUSY &&
              rootBackingDismount == vfs::VFS_ERR_BUSY,
              "DM37 rejects root/system mounts and their shared backing volume");
        vfs::test_clear_mounts();

        FakeDisk bootDisk(512, 100000, false);
        std::memcpy(bootDisk.sparseMbr.data(), dm37Disk.bytes.data(), 512);
        for (uint32_t i = 0; i < 8; ++i) {
            const uint64_t lba = dm37Partition.startLba + i;
            std::vector<uint8_t>& sector = bootDisk.sparseSectors[lba];
            const size_t offset = static_cast<size_t>(lba) * 512u;
            sector.assign(dm37Disk.bytes.begin() + offset,
                          dm37Disk.bytes.begin() + offset + 512u);
        }
        const uint8_t bootIndex = register_fake(bootDisk, true, true, true,
            false, 0, 0, block::BOOT_PROVENANCE_BOOT_BACKING);
        storage::PartitionTableModel bootTable = {};
        storage::PartitionEntry bootPartition = {};
        const bool bootParsed = parse_first_partition(
            bootIndex, bootTable, bootPartition);
        block::BlockDevice bootParent = {};
        block::copy_device(bootIndex, bootParent);
        const vfs::PartitionMountResult bootMount = bootParsed
            ? vfs::mount_partition_detailed("/mnt/dm37-boot", bootIndex,
                bootPartition.partitionNumber, bootParent.registrationId,
                &bootPartition)
            : vfs::PartitionMountResult{0xFF,
                vfs::PARTITION_MOUNT_INVALID_ARGUMENT};
        const uint8_t bootMountIndex = vfs::mount_index_for_path(
            "/mnt/dm37-boot");
        vfs::MountIdentity bootIdentity = {};
        const bool bootIdentityCaptured = vfs::capture_mount_identity(
            bootMountIndex, bootIdentity);
        const uint32_t bootFlushesBefore = bootDisk.flushes;
        const vfs::Status bootDismount = bootIdentityCaptured
            ? vfs::dismount(bootIdentity) : vfs::VFS_ERR_INVALID;
        const bool bootStillMounted = vfs::mount_count() == 1;
        block::mark_device_offline(bootIndex, bootParent.registrationId);
        const vfs::Status bootStaleCleanup = vfs::unmount("/mnt/dm37-boot");
        check(bootMount.error == vfs::PARTITION_MOUNT_OK &&
              bootIdentityCaptured && bootDismount == vfs::VFS_ERR_PROTECTED &&
              bootStillMounted && bootDisk.flushes == bootFlushesBefore &&
              bootStaleCleanup == vfs::VFS_ERR_DEVICE_REMOVED &&
              vfs::mount_count() == 0,
              "DM37 protects known boot backing and stale cleanup performs no Flush");
        g_fakeDisks[bootDisk.driverId] = nullptr;

        FakeDisk unknownBootDisk(512, 100000, false);
        std::memcpy(unknownBootDisk.sparseMbr.data(), dm37Disk.bytes.data(), 512);
        for (uint32_t i = 0; i < 8; ++i) {
            const uint64_t lba = dm37Partition.startLba + i;
            std::vector<uint8_t>& sector = unknownBootDisk.sparseSectors[lba];
            const size_t offset = static_cast<size_t>(lba) * 512u;
            sector.assign(dm37Disk.bytes.begin() + offset,
                          dm37Disk.bytes.begin() + offset + 512u);
        }
        const uint8_t unknownBootIndex = register_fake(unknownBootDisk, true,
            true, true, false, 0, 0, block::BOOT_PROVENANCE_UNKNOWN);
        storage::PartitionTableModel unknownBootTable = {};
        storage::PartitionEntry unknownBootPartition = {};
        const bool unknownBootParsed = parse_first_partition(
            unknownBootIndex, unknownBootTable, unknownBootPartition);
        block::BlockDevice unknownBootParent = {};
        block::copy_device(unknownBootIndex, unknownBootParent);
        const vfs::PartitionMountResult unknownBootMount = unknownBootParsed
            ? vfs::mount_partition_detailed("/mnt/dm37-unknown-boot",
                unknownBootIndex, unknownBootPartition.partitionNumber,
                unknownBootParent.registrationId, &unknownBootPartition)
            : vfs::PartitionMountResult{0xFF,
                vfs::PARTITION_MOUNT_INVALID_ARGUMENT};
        const uint8_t unknownBootMountIndex = vfs::mount_index_for_path(
            "/mnt/dm37-unknown-boot");
        vfs::MountIdentity unknownBootIdentity = {};
        const bool unknownBootIdentityCaptured = vfs::capture_mount_identity(
            unknownBootMountIndex, unknownBootIdentity);
        storage::TargetIdentity unknownBootTarget = {};
        vfs::MountPoint unknownBootSnapshot = {};
        apps::disk_manager_dismount_ui::CapturedTarget unknownBootCaptured = {};
        const bool unknownBootGuiCaptured =
            storage::capture_target_identity(unknownBootIndex,
                                             unknownBootTarget) &&
            vfs::copy_mount_snapshot(unknownBootMountIndex,
                                     unknownBootSnapshot) &&
            apps::disk_manager_dismount_ui::capture_target(
                unknownBootTarget, unknownBootPartition, unknownBootIdentity,
                unknownBootSnapshot, unknownBootCaptured);
        const storage::BootProtection unknownBootProtection =
            storage::query_boot_protection(unknownBootTarget);
        const auto unknownBootGuiAdmission =
            apps::disk_manager_dismount_ui::admission_reason(
                unknownBootGuiCaptured, unknownBootGuiCaptured, false, true,
                false, false, true);
        const uint32_t unknownBootFlushesBefore = unknownBootDisk.flushes;
        const vfs::Status unknownBootDismount = unknownBootIdentityCaptured
            ? vfs::dismount(unknownBootIdentity) : vfs::VFS_ERR_INVALID;
        const bool unknownBootStillMounted = vfs::mount_count() == 1;
        block::mark_device_offline(unknownBootIndex,
                                   unknownBootParent.registrationId);
        const vfs::Status unknownBootStaleCleanup =
            vfs::unmount("/mnt/dm37-unknown-boot");
        check(unknownBootMount.error == vfs::PARTITION_MOUNT_OK &&
              unknownBootIdentityCaptured && unknownBootGuiCaptured &&
              unknownBootProtection.safety ==
                  storage::BOOT_DEVICE_IDENTITY_UNKNOWN &&
              unknownBootGuiAdmission == apps::disk_manager_dismount_ui::
                  DISMOUNT_ADMISSION_PROTECTED &&
              unknownBootDismount == vfs::VFS_ERR_PROTECTED &&
              unknownBootStillMounted &&
              unknownBootDisk.flushes == unknownBootFlushesBefore &&
              unknownBootStaleCleanup == vfs::VFS_ERR_DEVICE_REMOVED &&
              vfs::mount_count() == 0,
              "DM37 unknown boot provenance disables GUI admission and final VFS admission independently; mounted state survives rejection without Flush");
        g_fakeDisks[unknownBootDisk.driverId] = nullptr;

        guideXOS::BootSourceDescriptor otherAtaBootSource =
            make_boot_source(false, 0, 1, 0);
        guideXOS::BootSourceDescriptor matchingAtaBootSource =
            make_boot_source(false, 0, 1, 1);
        const bool otherBootSourceSet =
            storage::set_boot_source_descriptor(&otherAtaBootSource);
        FakeDisk changingProtectionDisk(512, 100000, false);
        std::memcpy(changingProtectionDisk.sparseMbr.data(),
                    dm37Disk.bytes.data(), 512);
        for (uint32_t i = 0; i < 8; ++i) {
            const uint64_t lba = dm37Partition.startLba + i;
            std::vector<uint8_t>& sector =
                changingProtectionDisk.sparseSectors[lba];
            const size_t offset = static_cast<size_t>(lba) * 512u;
            sector.assign(dm37Disk.bytes.begin() + offset,
                          dm37Disk.bytes.begin() + offset + 512u);
        }
        const uint8_t changingProtectionIndex = register_fake(
            changingProtectionDisk, true, true, true, false, 0, 0,
            block::BOOT_PROVENANCE_UNKNOWN, block::BDEV_ATA_PIO, true,
            0, 0, 5, 0, true, 1, 1);
        storage::PartitionTableModel changingProtectionTable = {};
        storage::PartitionEntry changingProtectionPartition = {};
        const bool changingProtectionParsed = parse_first_partition(
            changingProtectionIndex, changingProtectionTable,
            changingProtectionPartition);
        block::BlockDevice changingProtectionParent = {};
        block::copy_device(changingProtectionIndex,
                           changingProtectionParent);
        const vfs::PartitionMountResult changingProtectionMount =
            changingProtectionParsed
                ? vfs::mount_partition_detailed(
                    "/mnt/dm37-protection-change", changingProtectionIndex,
                    changingProtectionPartition.partitionNumber,
                    changingProtectionParent.registrationId,
                    &changingProtectionPartition)
                : vfs::PartitionMountResult{0xFF,
                    vfs::PARTITION_MOUNT_INVALID_ARGUMENT};
        const uint8_t changingProtectionMountIndex =
            vfs::mount_index_for_path("/mnt/dm37-protection-change");
        vfs::MountIdentity changingProtectionIdentity = {};
        const bool changingProtectionIdentityCaptured =
            vfs::capture_mount_identity(changingProtectionMountIndex,
                                        changingProtectionIdentity);
        storage::TargetIdentity changingProtectionTarget = {};
        vfs::MountPoint changingProtectionSnapshot = {};
        apps::disk_manager_dismount_ui::CapturedTarget
            changingProtectionCaptured = {};
        const bool changingProtectionConfirmationCaptured =
            storage::capture_target_identity(changingProtectionIndex,
                changingProtectionTarget) &&
            vfs::copy_mount_snapshot(changingProtectionMountIndex,
                changingProtectionSnapshot) &&
            apps::disk_manager_dismount_ui::capture_target(
                changingProtectionTarget, changingProtectionPartition,
                changingProtectionIdentity, changingProtectionSnapshot,
                changingProtectionCaptured);
        const storage::BootProtection protectionAtConfirmation =
            storage::query_boot_protection(changingProtectionTarget);
        const bool confirmationBindingStillMatches =
            changingProtectionConfirmationCaptured &&
            apps::disk_manager_dismount_ui::binding_matches(
                changingProtectionCaptured, changingProtectionTarget,
                changingProtectionIdentity, changingProtectionSnapshot);
        const bool matchingBootSourceSet =
            storage::set_boot_source_descriptor(&matchingAtaBootSource);
        const storage::BootProtection protectionAtActivation =
            storage::query_boot_protection(changingProtectionTarget);
        const auto activationAdmission =
            apps::disk_manager_dismount_ui::admission_reason(
                changingProtectionConfirmationCaptured,
                confirmationBindingStillMatches, false,
                protectionAtActivation.safety !=
                    storage::BOOT_DEVICE_DEFINITELY_NOT_TARGET,
                false, false, true);
        const uint32_t changingProtectionFlushesBefore =
            changingProtectionDisk.flushes;
        const uint32_t changingProtectionWritesBefore =
            changingProtectionDisk.writeAttempts;
        const vfs::Status changingProtectionDismount =
            changingProtectionIdentityCaptured
                ? vfs::dismount(changingProtectionIdentity)
                : vfs::VFS_ERR_INVALID;
        const bool changingProtectionStillMounted =
            vfs::mount_index_for_path("/mnt/dm37-protection-change") ==
                changingProtectionMountIndex;
        const bool changingProtectionWentOffline =
            block::mark_device_offline(changingProtectionIndex,
                changingProtectionParent.registrationId);
        const vfs::Status changingProtectionStaleCleanup =
            vfs::unmount("/mnt/dm37-protection-change");
        check(otherBootSourceSet && changingProtectionMount.error ==
                  vfs::PARTITION_MOUNT_OK &&
              changingProtectionIdentityCaptured &&
              changingProtectionConfirmationCaptured &&
              protectionAtConfirmation.safety ==
                  storage::BOOT_DEVICE_DEFINITELY_NOT_TARGET &&
              confirmationBindingStillMatches && matchingBootSourceSet &&
              protectionAtActivation.safety == storage::BOOT_DEVICE_IS_TARGET &&
              activationAdmission == apps::disk_manager_dismount_ui::
                  DISMOUNT_ADMISSION_PROTECTED &&
              changingProtectionDismount == vfs::VFS_ERR_PROTECTED &&
              changingProtectionStillMounted &&
              changingProtectionDisk.flushes ==
                  changingProtectionFlushesBefore &&
              changingProtectionDisk.writeAttempts ==
                  changingProtectionWritesBefore &&
              changingProtectionWentOffline &&
              changingProtectionStaleCleanup == vfs::VFS_ERR_DEVICE_REMOVED &&
              vfs::mount_count() == 0,
              "DM37 boot protection changing after confirmation is rejected by fresh GUI and final VFS admission without Flush");
        if (block::get_device(changingProtectionIndex))
            unregister_fake(changingProtectionIndex, changingProtectionDisk);
        else
            g_fakeDisks[changingProtectionDisk.driverId] = nullptr;
        guideXOS::BootSourceDescriptor restoreBootSource =
            make_boot_source(true, 1);
        storage::set_boot_source_descriptor(&restoreBootSource);

        FakeDisk unsupportedFlushDisk(512, 100000, false);
        std::memcpy(unsupportedFlushDisk.sparseMbr.data(),
                    dm37Disk.bytes.data(), 512);
        for (uint32_t i = 0; i < 8; ++i) {
            const uint64_t lba = dm37Partition.startLba + i;
            std::vector<uint8_t>& sector =
                unsupportedFlushDisk.sparseSectors[lba];
            const size_t offset = static_cast<size_t>(lba) * 512u;
            sector.assign(dm37Disk.bytes.begin() + offset,
                          dm37Disk.bytes.begin() + offset + 512u);
        }
        const uint8_t unsupportedIndex = register_fake(
            unsupportedFlushDisk, true, false, false);
        storage::PartitionTableModel unsupportedTable = {};
        storage::PartitionEntry unsupportedPartition = {};
        const bool unsupportedParsed = parse_first_partition(
            unsupportedIndex, unsupportedTable, unsupportedPartition);
        block::BlockDevice unsupportedParent = {};
        block::copy_device(unsupportedIndex, unsupportedParent);
        const vfs::PartitionMountResult unsupportedMount = unsupportedParsed
            ? vfs::mount_partition_detailed("/mnt/dm37-no-flush",
                unsupportedIndex, unsupportedPartition.partitionNumber,
                unsupportedParent.registrationId, &unsupportedPartition)
            : vfs::PartitionMountResult{0xFF,
                vfs::PARTITION_MOUNT_INVALID_ARGUMENT};
        const uint8_t unsupportedMountIndex = vfs::mount_index_for_path(
            "/mnt/dm37-no-flush");
        const vfs::MountPoint* unsupportedMountInfo =
            vfs::get_mount_by_index(unsupportedMountIndex);
        const bool unsupportedReadOnly = unsupportedMountInfo &&
            unsupportedMountInfo->readOnly;
        vfs::MountIdentity unsupportedIdentity = {};
        const bool unsupportedIdentityCaptured = vfs::capture_mount_identity(
            unsupportedMountIndex, unsupportedIdentity);
        const vfs::Status unsupportedDismount = unsupportedIdentityCaptured
            ? vfs::dismount(unsupportedIdentity) : vfs::VFS_ERR_INVALID;
        check(unsupportedMount.error == vfs::PARTITION_MOUNT_OK &&
              unsupportedReadOnly &&
              unsupportedIdentityCaptured &&
              unsupportedDismount == vfs::VFS_OK &&
              unsupportedFlushDisk.flushes == 0 &&
              unsupportedFlushDisk.writeAttempts == 0,
              "DM37 keeps media with unsupported durability paths read-only and dismounts without claiming an unsupported Flush");
        unregister_fake(unsupportedIndex, unsupportedFlushDisk);

        const vfs::PartitionMountResult changedMount =
            vfs::mount_partition_detailed("/mnt/dm37-changed", dm37Index,
                dm37Partition.partitionNumber, dm37Parent.registrationId,
                &dm37Partition);
        const uint8_t changedMountIndex = vfs::mount_index_for_path(
            "/mnt/dm37-changed");
        vfs::MountIdentity changedIdentity = {};
        const bool changedIdentityCaptured = vfs::capture_mount_identity(
            changedMountIndex, changedIdentity);
        const std::vector<uint8_t> originalMbr(dm37Disk.bytes.begin(),
                                                dm37Disk.bytes.begin() + 512);
        dm37Disk.bytes[446u + 8u] = 0x00;
        dm37Disk.bytes[446u + 9u] = 0x20;
        dm37Disk.bytes[446u + 10u] = 0x00;
        dm37Disk.bytes[446u + 11u] = 0x00;
        const uint32_t changedFlushesBefore = dm37Disk.flushes;
        const vfs::Status changedIdentityDismount = changedIdentityCaptured
            ? vfs::dismount(changedIdentity) : vfs::VFS_ERR_INVALID;
        std::memcpy(dm37Disk.bytes.data(), originalMbr.data(), 512);
        check(changedMount.error == vfs::PARTITION_MOUNT_OK &&
              changedIdentityCaptured &&
              changedIdentityDismount == vfs::VFS_ERR_MOUNT_STALE &&
              dm37Disk.flushes == changedFlushesBefore &&
              vfs::mount_count() == 0,
              "DM37 changed partition-table identity is rejected and cleaned without flushing the stale extent");

        FakeDisk gptIdentityDisk(512, 100000);
        build_gpt(gptIdentityDisk);
        const uint64_t gptBackupArrayLba = read_u64(
            sector(gptIdentityDisk, gptIdentityDisk.sectorCount - 1) + 72);
        uint8_t* gptPrimaryEntry = sector(gptIdentityDisk, 2);
        uint8_t* gptBackupEntry = sector(gptIdentityDisk, gptBackupArrayLba);
        write_u64(gptPrimaryEntry + 32, 2048);
        write_u64(gptPrimaryEntry + 40, 82047);
        write_u64(gptBackupEntry + 32, 2048);
        write_u64(gptBackupEntry + 40, 82047);
        refresh_gpt_fixture_crcs(gptIdentityDisk);
        const uint8_t gptIdentityIndex = register_fake(gptIdentityDisk,
            true, true, true);
        storage::PartitionTableModel gptIdentityTable = {};
        storage::PartitionEntry gptIdentityPartition = {};
        const bool gptIdentityParsed = parse_first_partition(
            gptIdentityIndex, gptIdentityTable, gptIdentityPartition);
        storage::Fat32FormatRequest gptIdentityFormat = make_format_request(
            gptIdentityIndex, gptIdentityPartition, "DM37GPT", 0x37C0FFEEu);
        storage::Fat32FormatResult gptIdentityFormatResult = {};
        const auto gptIdentityFormatStatus = gptIdentityParsed
            ? storage::format_fat32_partition(gptIdentityFormat,
                                               gptIdentityFormatResult)
            : storage::FAT32_FORMAT_INVALID_REQUEST;
        block::BlockDevice gptIdentityParent = {};
        block::copy_device(gptIdentityIndex, gptIdentityParent);
        const vfs::PartitionMountResult gptIdentityMount =
            vfs::mount_partition_detailed("/mnt/dm37-gpt-identity",
                gptIdentityIndex, gptIdentityPartition.partitionNumber,
                gptIdentityParent.registrationId, &gptIdentityPartition);
        const uint8_t gptIdentityMountIndex = vfs::mount_index_for_path(
            "/mnt/dm37-gpt-identity");
        vfs::MountIdentity gptIdentity = {};
        const bool gptIdentityCaptured = vfs::capture_mount_identity(
            gptIdentityMountIndex, gptIdentity);
        const uint32_t gptIdentityFlushesBefore = gptIdentityDisk.flushes;
        gptPrimaryEntry[16] ^= 0x80;
        gptBackupEntry[16] ^= 0x80;
        refresh_gpt_fixture_crcs(gptIdentityDisk);
        const vfs::Status changedGptGuidDismount = gptIdentityCaptured
            ? vfs::dismount(gptIdentity) : vfs::VFS_ERR_INVALID;
        check(gptIdentityFormatStatus == storage::FAT32_FORMAT_SUCCESS &&
              gptIdentityMount.error == vfs::PARTITION_MOUNT_OK &&
              gptIdentityCaptured &&
              gptIdentity.partitionIdentity.scheme ==
                  storage::PARTITION_SCHEME_GPT &&
              changedGptGuidDismount == vfs::VFS_ERR_MOUNT_STALE &&
              gptIdentityDisk.flushes == gptIdentityFlushesBefore &&
              vfs::mount_count() == 0,
              "DM37 final VFS admission rechecks GPT unique partition identity even when geometry is unchanged, then removes only the stale mount without Flush");

        storage::PartitionTableModel currentGptTable = {};
        storage::PartitionEntry currentGptPartition = {};
        const bool currentGptPartitionParsed = parse_first_partition(
            gptIdentityIndex, currentGptTable, currentGptPartition);

        const vfs::PartitionMountResult replacedRegistrationMount =
            currentGptPartitionParsed
                ? vfs::mount_partition_detailed(
                    "/mnt/dm37-registry-replaced", gptIdentityIndex,
                    currentGptPartition.partitionNumber,
                    gptIdentityParent.registrationId, &currentGptPartition)
                : vfs::PartitionMountResult{0xFF,
                    vfs::PARTITION_MOUNT_INVALID_ARGUMENT};
        const uint8_t replacedRegistrationMountIndex =
            vfs::mount_index_for_path("/mnt/dm37-registry-replaced");
        vfs::MountIdentity replacedRegistrationIdentity = {};
        const bool replacedRegistrationIdentityCaptured =
            vfs::capture_mount_identity(replacedRegistrationMountIndex,
                                        replacedRegistrationIdentity);
        storage::TargetIdentity replacedRegistrationTarget = {};
        vfs::MountPoint replacedRegistrationSnapshot = {};
        apps::disk_manager_dismount_ui::CapturedTarget replacedRegistrationGui = {};
        const bool replacedRegistrationGuiCaptured =
            storage::capture_target_identity(gptIdentityIndex,
                replacedRegistrationTarget) &&
            vfs::copy_mount_snapshot(replacedRegistrationMountIndex,
                replacedRegistrationSnapshot) &&
            apps::disk_manager_dismount_ui::capture_target(
                replacedRegistrationTarget, currentGptPartition,
                replacedRegistrationIdentity, replacedRegistrationSnapshot,
                replacedRegistrationGui);
        const bool originalRegistrationWentOffline =
            currentGptPartitionParsed && block::mark_device_offline(
                gptIdentityIndex, gptIdentityParent.registrationId);
        FakeDisk sameCapacityGptReplacement(512,
            gptIdentityDisk.sectorCount, false);
        const uint8_t sameCapacityGptReplacementIndex = register_fake(
            sameCapacityGptReplacement, true, true, true);
        storage::TargetIdentity currentReplacementTarget = {};
        const bool currentReplacementCaptured =
            storage::capture_target_identity(sameCapacityGptReplacementIndex,
                                             currentReplacementTarget);
        const bool registrationBoundConfirmationRejected =
            currentReplacementCaptured &&
            !apps::disk_manager_dismount_ui::binding_matches(
                replacedRegistrationGui, currentReplacementTarget,
                replacedRegistrationIdentity, replacedRegistrationSnapshot);
        const vfs::Status replacedRegistrationDismount =
            replacedRegistrationIdentityCaptured
                ? vfs::dismount(replacedRegistrationIdentity)
                : vfs::VFS_ERR_INVALID;
        check(currentGptPartitionParsed &&
              replacedRegistrationMount.error == vfs::PARTITION_MOUNT_OK &&
              replacedRegistrationIdentityCaptured &&
              replacedRegistrationGuiCaptured && originalRegistrationWentOffline &&
              sameCapacityGptReplacementIndex == gptIdentityIndex &&
              currentReplacementCaptured &&
              currentReplacementTarget.registrationId !=
                  replacedRegistrationIdentity.registrationId &&
              currentReplacementTarget.registryGeneration !=
                  replacedRegistrationTarget.registryGeneration &&
              currentReplacementTarget.totalLogicalSectors ==
                  replacedRegistrationTarget.totalLogicalSectors &&
              registrationBoundConfirmationRejected &&
              replacedRegistrationDismount == vfs::VFS_ERR_DEVICE_REMOVED &&
              sameCapacityGptReplacement.reads == 0 &&
              sameCapacityGptReplacement.writeAttempts == 0 &&
              sameCapacityGptReplacement.flushes == 0 &&
              vfs::mount_count() == 0,
              "DM37 same-capacity registration replacement invalidates captured confirmation and stale dismount performs no I/O on the replacement");
        if (sameCapacityGptReplacementIndex != 0xFF)
            unregister_fake(sameCapacityGptReplacementIndex,
                            sameCapacityGptReplacement);
        g_fakeDisks[gptIdentityDisk.driverId] = nullptr;

        const vfs::PartitionMountResult replacementMount =
            vfs::mount_partition_detailed("/mnt/dm37-replacement", dm37Index,
                dm37Partition.partitionNumber, dm37Parent.registrationId,
                &dm37Partition);
        const uint8_t replacementMountIndex = vfs::mount_index_for_path(
            "/mnt/dm37-replacement");
        vfs::MountIdentity replacementIdentity = {};
        const bool replacementIdentityCaptured = vfs::capture_mount_identity(
            replacementMountIndex, replacementIdentity);
        storage::StorageOperationLease conflictingLease = {};
        const bool conflictingLeaseAcquired =
            storage::try_acquire_storage_operation(conflictingLease) ==
                storage::STORAGE_OPERATION_LOCK_ACQUIRED;
        const uint32_t flushesBeforeConflict = dm37Disk.flushes;
        const vfs::Status conflictingDismount = replacementIdentityCaptured
            ? vfs::dismount(replacementIdentity) : vfs::VFS_ERR_INVALID;
        const bool conflictingLeaseReleased =
            storage::release_storage_operation(conflictingLease);
        const bool mountRetainedAfterConflict =
            vfs::mount_index_for_path("/mnt/dm37-replacement") ==
                replacementMountIndex;
        FakeDisk sameCapacityReplacement(512, dm37Disk.sectorCount, false);
        dm37Disk.replacementOnRemoval = &sameCapacityReplacement;
        dm37Disk.removeOnFlush = true;
        dm37Disk.removeOnFlushAt = dm37Disk.flushes + 1;
        dm37Disk.attemptReplacementMountDuringFlush = true;
        dm37Disk.replacementMountDuringFlushPartition =
            dm37Partition.partitionNumber;
        const uint32_t replacementReadsBefore =
            sameCapacityReplacement.reads;
        const size_t replacementReadLogBefore =
            sameCapacityReplacement.readLog.size();
        const uint32_t replacementFlushBefore = sameCapacityReplacement.flushes;
        const uint32_t replacementWritesBefore =
            sameCapacityReplacement.writeAttempts;
        const vfs::Status removedDismount = replacementIdentityCaptured
            ? vfs::dismount(replacementIdentity) : vfs::VFS_ERR_INVALID;
        block::BlockDevice replacementDescriptor = {};
        const bool replacementCurrent = dm37Disk.replacementRegisteredDuringRemoval &&
            block::copy_device(dm37Disk.replacementIndex, replacementDescriptor) &&
            replacementDescriptor.totalSectors == dm37Disk.sectorCount &&
            replacementDescriptor.registrationId != dm37Identity.registrationId;
        check(replacementMount.error == vfs::PARTITION_MOUNT_OK &&
              replacementIdentityCaptured &&
              conflictingLeaseAcquired &&
              conflictingDismount == vfs::VFS_ERR_BUSY &&
              conflictingLeaseReleased && mountRetainedAfterConflict &&
              dm37Disk.flushes == flushesBeforeConflict + 1 &&
              removedDismount == vfs::VFS_ERR_DEVICE_REMOVED &&
              dm37Disk.removed && replacementCurrent &&
              dm37Disk.replacementMountDuringFlushError ==
                  vfs::PARTITION_MOUNT_OPERATION_BUSY &&
              sameCapacityReplacement.reads == replacementReadsBefore &&
              sameCapacityReplacement.readLog.size() ==
                  replacementReadLogBefore &&
              sameCapacityReplacement.flushes == replacementFlushBefore &&
              sameCapacityReplacement.writeAttempts == replacementWritesBefore &&
              vfs::mount_index_for_path("/mnt/dm37-replacement") == 0xFF &&
              vfs::mount_count() == 0 && !storage::storage_operation_active(),
              "DM37 removal during settlement terminates the original registration without I/O or inherited mount state on same-capacity replacement");
        if (dm37Disk.replacementIndex != 0xFF)
            unregister_fake(dm37Disk.replacementIndex, sameCapacityReplacement);
        g_fakeDisks[dm37Disk.driverId] = nullptr;
    }

    block::init();
    ramdisk::init();
    uint8_t* image = new uint8_t[512];
    std::memset(image, 0x5A, 512);
    const uint8_t ramIndex = ramdisk::create_readonly_owned(image, 512, "rescan.img");
    check(ramIndex != 0xFF && ramdisk::get_disk(ramIndex) != nullptr,
          "read-only image attaches with transferred ownership");
    const ramdisk::RamDisk* ram = ramdisk::get_disk(ramIndex);
    const uint8_t ramBlockIndex = ram ? ram->blockDeviceIndex : 0xFF;
    const uint64_t instanceId = ram ? ram->instanceId : 0;
    storage::DeviceCapabilities ramCapabilities;
    flush = block::flush_with_result(ramBlockIndex);
    check(storage::query_device_capabilities(ramBlockIndex, ramCapabilities) &&
          ramCapabilities.persistence == storage::PERSISTENCE_VOLATILE_MEMORY &&
          flush.outcome == block::FLUSH_OUTCOME_SUPPORTED_SUCCEEDED &&
          flush.semanticsKnown,
          "RAM-disk flush completes synchronously without claiming durable storage");
    check(storage::write_sectors_safe(ramBlockIndex, 0, 1, image, 512) ==
              block::BLOCK_ERR_UNSUPPORTED,
          "attached image remains read-only through the safe write API");
    ramdisk::clear(ramIndex);
    check(image[0] == 0x5A,
          "clear does not mutate a read-only attached image");
    uint64_t generation = block::registry_generation();
    bool repeatStable = ram != nullptr;
    for (int rescan = 0; rescan < 32 && ram; ++rescan) {
        const ramdisk::RamDisk* current = ramdisk::get_disk(ramIndex);
        storage::DeviceCapabilities currentCapabilities;
        if (!current || current->instanceId != instanceId ||
            current->blockDeviceIndex != ramBlockIndex ||
            !ramdisk::validate_attachment_identity(ramIndex, ramBlockIndex,
                                                    instanceId) ||
            !storage::query_device_capabilities(ramBlockIndex, currentCapabilities) ||
            block::registry_generation() != generation) {
            repeatStable = false;
            break;
        }
    }
    alignas(4096) uint8_t imageSector[4096];
    const block::Status imageRead = ramBlockIndex == 0xFF
        ? block::BLOCK_ERR_INVALID
        : storage::read_logical_sector(ramBlockIndex, 0, imageSector, sizeof(imageSector));
    check(repeatStable && imageRead == block::BLOCK_OK && imageSector[0] == 0x5A &&
          ramdisk::disk_count() == 1,
          "32 repeated rescans preserve one live attachment and its owned backing");
    storage::TargetIdentity ramLeaseIdentity;
    const bool ramIdentityCaptured = storage::capture_target_identity(
        ramBlockIndex, ramLeaseIdentity);
    storage::StorageOperationLease ramLease = {};
    const bool ramLeasePinned = ramIdentityCaptured &&
        storage::try_acquire_storage_operation(ramLease) ==
            storage::STORAGE_OPERATION_LOCK_ACQUIRED &&
        storage::pin_storage_operation_target(ramLease, ramLeaseIdentity);
    ramdisk::destroy(ramIndex);
    check(ramLeasePinned && ramdisk::get_disk(ramIndex) != nullptr &&
          block::get_device(ramBlockIndex) != nullptr && image[0] == 0x5A,
          "RAM-disk rescan cannot free image memory while a storage lease pins it");
    check(storage::release_storage_operation(ramLease),
          "RAM-disk operation lease releases its registry pin");
    ramdisk::destroy(ramIndex);
    check(block::get_device(ramBlockIndex) == nullptr && ramdisk::disk_count() == 0,
          "destroy unregisters attached image and releases its owned memory");
    check(!ramdisk::validate_attachment_identity(ramIndex, ramBlockIndex, instanceId),
          "destroyed attachment identity is rejected");
    uint8_t* replacement = new uint8_t[512];
    std::memset(replacement, 0xA6, 512);
    const uint8_t replacementIndex = ramdisk::create_readonly_owned(
        replacement, 512, "replacement.img");
    const ramdisk::RamDisk* replacementDisk = ramdisk::get_disk(replacementIndex);
    check(replacementIndex == ramIndex && replacementDisk &&
          replacementDisk->instanceId != instanceId &&
          !ramdisk::validate_attachment_identity(ramIndex, ramBlockIndex, instanceId),
          "reused RAM-disk slot cannot inherit a stale attachment identity");
    ramdisk::destroy(replacementIndex);

    uint8_t* orphanImage = new uint8_t[512];
    std::memset(orphanImage, 0x3C, 512);
    const uint8_t orphanIndex = ramdisk::create_readonly_owned(
        orphanImage, 512, "orphan.img");
    if (orphanIndex == 0xFF) delete[] orphanImage;
    const ramdisk::RamDisk* orphanDisk = ramdisk::get_disk(orphanIndex);
    const bool orphanWasLive = orphanDisk != nullptr;
    block::init();
    FakeDisk unrelated(512, 128);
    const uint8_t unrelatedIndex = register_fake(unrelated, true);
    ramdisk::destroy(orphanIndex);
    check(orphanWasLive && block::get_device(unrelatedIndex) != nullptr &&
          block::get_device(unrelatedIndex)->type == block::BDEV_ATA_PIO &&
          ramdisk::disk_count() == 0,
          "destroying a stale image cannot unregister a replacement block device");
    unregister_fake(unrelatedIndex, unrelated);

    {
        block::init();
        vfs::test_clear_mounts();
        fs_fat::init();
        const uint64_t diskSectors = 640ull * 1024u * 1024u / 4096u;
        FakeDisk fourKnGpt(4096u, diskSectors, false);
        const uint8_t index = register_fake(fourKnGpt, true, true, true,
            false, 0, 1024u * 1024u);
        storage::InitializeDiskRequest initializeRequest =
            make_initialize_request(index, storage::PARTITION_SCHEME_GPT);
        storage::InitializeDiskPlan initializePlan = {};
        storage::InitializeDiskResult initializeResult = {};
        const storage::InitializeDiskStatus initializePrepared =
            storage::prepare_initialize_disk(initializeRequest,
                initializePlan, initializeResult);
        const storage::InitializeDiskStatus initializeStatus =
            initializePrepared == storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION
                ? storage::execute_initialize_disk(initializePlan,
                    initializeResult)
                : initializePrepared;
        check(index != 0xFF &&
              initializePrepared == storage::INITIALIZE_DISK_READY_FOR_CONFIRMATION &&
              initializePlan.logicalSectorSize == 4096 &&
              initializePlan.entryArraySectors == 4 &&
              initializePlan.firstUsableLba == 256 &&
              initializeStatus == storage::INITIALIZE_DISK_SUCCESS &&
              verify_gpt_bytes(fourKnGpt, initializePlan),
              "4Kn GPT initialization independently verifies PMBR bytes 510–511, LBA1 header, four-sector entry arrays, backup placement, and CRCs");

        storage::UnallocatedRegion regions[
            storage::MAX_UNALLOCATED_REGIONS] = {};
        uint16_t regionCount = 0;
        const bool haveRegions = index != 0xFF && current_regions(index,
            fourKnGpt, regions, regionCount) && regionCount != 0;
        const uint64_t requestedBytes = 620ull * 1024u * 1024u;
        storage::CreatePartitionRequest createRequest = make_create_request(
            index, storage::PARTITION_SCHEME_GPT,
            haveRegions ? regions[0] : storage::UnallocatedRegion{},
            requestedBytes, false, 0xD4);
        storage::CreatePartitionResult createResult = {};
        const storage::CreatePartitionStatus createStatus = haveRegions
            ? storage::create_partition(createRequest, createResult)
            : storage::CREATE_PARTITION_INVALID_REQUEST;
        storage::PartitionTableModel table = {};
        storage::PartitionEntry partition = createResult.createdPartition;
        const bool gptValidAfterCreate = createStatus ==
                storage::CREATE_PARTITION_SUCCESS &&
            storage::parse_partition_table(index, table) &&
            table.state == storage::DISK_STATE_VALID_GPT &&
            table.primaryGptValid && table.backupGptValid &&
            independent_verify_gpt_4kn(fourKnGpt, partition) &&
            partition.startLba == 256 && partition.startLba % 256u == 0 &&
            static_cast<uint64_t>(partition.sectorCount) * 4096u >=
                600ull * 1024u * 1024u;
        check(gptValidAfterCreate,
              "4Kn GPT partition creation preserves 1 MiB alignment at 256 LBAs, exact bounds, mirrored arrays, and independent CRC validation");
        if (gptValidAfterCreate) {
            std::memset(sector(fourKnGpt, partition.startLba - 1), 0xA7, 4096);
            std::memset(sector(fourKnGpt, partition.endLba + 1), 0x5C, 4096);
        }
        storage::Fat32FormatRequest formatRequest = make_format_request(
            index, partition, "DM24", 0xD2402400u);
        fourKnGpt.writeLog.clear();
        storage::Fat32FormatResult formatResult = {};
        const storage::Fat32FormatStatus formatStatus = gptValidAfterCreate
            ? storage::format_fat32_partition(formatRequest, formatResult)
            : storage::FAT32_FORMAT_INVALID_REQUEST;
        uint64_t writeSectors = 0;
        bool writeBoundsValid = true;
        for (const FakeWriteRecord& write : fourKnGpt.writeLog) {
            writeSectors += write.count;
            if (write.count != 1 || write.lba < partition.startLba ||
                write.lba > partition.endLba) writeBoundsValid = false;
        }
        const bool gptFormatValid = formatStatus == storage::FAT32_FORMAT_SUCCESS &&
            formatResult.geometry.bytesPerSector == 4096 &&
            formatResult.geometry.sectorsPerCluster <= 8 &&
            formatResult.geometry.clusterSizeBytes <= 32768 &&
            formatResult.geometry.clusterCount > 65525 &&
            formatResult.geometry.hiddenSectors == partition.startLba &&
            formatResult.scanCoverageComplete &&
            formatResult.scanZeroVerifiedSectors == partition.sectorCount &&
            formatResult.scanBytesRead ==
                static_cast<uint64_t>(partition.sectorCount) * 4096u &&
            formatResult.scanReadRequests == partition.sectorCount / 256u &&
            formatResult.scanLargestRequestBytes == 1024u * 1024u &&
            formatResult.scanSmallestRequestBytes == 1024u * 1024u &&
            formatResult.sectorsWritten == writeSectors &&
            formatResult.rollbackRecordBytes <=
                storage::FAT32_FORMAT_ROLLBACK_MAX_BYTES &&
            writeBoundsValid && independent_verify_fat32(fourKnGpt,
                partition, "DM24", 0xD2402400u);
        check(gptFormatValid,
              "4Kn GPT volume above 600 MiB receives full-sector FAT32 metadata, complete 1 MiB blank scan, bounded rollback, and independent BPB/FSInfo/FAT/root checks");

        fs_fat::FATVolume highClusterVolume = {};
        const bool highClusterVolumeValid = gptFormatValid &&
            fs_fat::test_probe_fat32_volume(index, partition.startLba,
                                            highClusterVolume);
        const uint32_t highCluster = 70001u;
        const uint64_t highEntryBytes = static_cast<uint64_t>(highCluster) * 4u;
        const uint64_t highFatSector = partition.startLba +
            highClusterVolume.reservedSectors + highEntryBytes / 4096u;
        const uint32_t highEntryOffset = static_cast<uint32_t>(
            highEntryBytes % 4096u);
        const uint64_t highMirrorSector = highFatSector +
            highClusterVolume.fatSizeSectors;
        if (highClusterVolumeValid &&
            highCluster < highClusterVolume.totalDataClusters + 2u) {
            sector(fourKnGpt, highFatSector)[2000] = 0x6B;
            sector(fourKnGpt, highMirrorSector)[2000] = 0x6B;
        }
        const block::Status highEntryWrite = highClusterVolumeValid
            ? fs_fat::test_write_fat32_entry(highClusterVolume,
                highCluster, 0x0FFFFFFFu)
            : block::BLOCK_ERR_INVALID;
        std::vector<uint8_t> highFatPrimary(4096), highFatMirror(4096);
        const bool highClusterMirrored = highEntryWrite == block::BLOCK_OK &&
            fake_sector_copy(fourKnGpt, highFatSector,
                highFatPrimary.data()) &&
            fake_sector_copy(fourKnGpt, highMirrorSector,
                highFatMirror.data()) && highFatPrimary == highFatMirror &&
            read_u32(highFatPrimary.data() + highEntryOffset) == 0x0FFFFFFFu &&
            highFatPrimary[2000] == 0x6B &&
            fs_fat::test_fat32_next_cluster(highClusterVolume, highCluster) ==
                0x0FFFFFFFu;
        check(highClusterVolumeValid && highClusterMirrored,
              "4Kn FAT entry above cluster 70000 maps through geometry into matching full-sector FAT mirrors with canaries intact");

        std::vector<uint8_t> canaryBefore(4096), canaryAfter(4096);
        std::memset(canaryBefore.data(), 0xA7, canaryBefore.size());
        std::memset(canaryAfter.data(), 0x5C, canaryAfter.size());
        auto canariesIntact = [&]() {
            std::vector<uint8_t> before(4096), after(4096);
            return fake_sector_copy(fourKnGpt, partition.startLba - 1,
                        before.data()) &&
                fake_sector_copy(fourKnGpt, partition.endLba + 1,
                        after.data()) && before == canaryBefore &&
                after == canaryAfter;
        };

        block::BlockDevice registered = {};
        const bool identityCaptured = block::copy_device(index, registered);
        const vfs::PartitionMountResult mountResult = gptFormatValid &&
                identityCaptured
            ? vfs::mount_partition_detailed("/mnt/dm24", index,
                partition.partitionNumber, registered.registrationId,
                &partition)
            : vfs::PartitionMountResult{0xFF,
                vfs::PARTITION_MOUNT_DEVICE_UNAVAILABLE};
        storage::Fat32FormatResult mountedQuickProbe = {};
        const storage::Fat32FormatStatus mountedQuickStatus =
            mountResult.error == vfs::PARTITION_MOUNT_OK
                ? storage::probe_fat32_quick_reformat_partition(formatRequest,
                    mountedQuickProbe)
                : storage::FAT32_FORMAT_INVALID_REQUEST;
        check(mountedQuickStatus == storage::FAT32_FORMAT_MOUNTED &&
              mountedQuickProbe.failedBeforeWrite,
              "Quick Reformat preflight blocks an existing mounted FAT32 partition before any write");
        const uint8_t mountIndex = mountResult.mountIndex;
        const fs_fat::FATVolume* mountedVolume = mountResult.error ==
                vfs::PARTITION_MOUNT_OK
            ? fs_fat::get_volume(vfs::get_mount_by_index(mountIndex)->fsVolumeIndex)
            : nullptr;
        const vfs::HandleToken rootIterator = mountResult.error == vfs::PARTITION_MOUNT_OK
            ? vfs::opendir("/mnt/dm24") : 0xFF;
        bool rootEnumerated = rootIterator != 0xFF;
        if (rootIterator != 0xFF) {
            vfs::DirEntry entry = {};
            while (vfs::readdir(rootIterator, &entry)) { }
            vfs::closedir(rootIterator);
        }
        check(mountResult.error == vfs::PARTITION_MOUNT_OK &&
              mountedVolume && mountedVolume->type == fs_fat::FAT_TYPE_FAT32 &&
              mountedVolume->bytesPerSector == 4096 && rootEnumerated &&
              vfs::mount_identity_valid(mountIndex),
              "4Kn GPT partition mounts through its ordinary identity-bound view and immediately supports root enumeration");

        const vfs::Status mkdirStatus = gptFormatValid &&
                mountResult.error == vfs::PARTITION_MOUNT_OK
            ? vfs::mkdir("/mnt/dm24/dense") : vfs::VFS_ERR_NOT_MOUNT;
        bool denseCreated = mkdirStatus == vfs::VFS_OK;
        for (uint32_t i = 0; i < 140 && denseCreated; ++i) {
            char path[96];
            std::snprintf(path, sizeof(path),
                "/mnt/dm24/dense/F%07u.BIN", i);
            const uint8_t value = static_cast<uint8_t>(i * 17u + 3u);
            denseCreated = vfs::create_file(path, &value, 1) == 1;
        }
        uint32_t denseFiles = 0;
        const vfs::HandleToken denseIterator = denseCreated
            ? vfs::opendir("/mnt/dm24/dense") : 0xFF;
        bool denseEnumerated = denseIterator != 0xFF;
        if (denseIterator != 0xFF) {
            vfs::DirEntry entry = {};
            while (vfs::readdir(denseIterator, &entry)) {
                if (entry.name[0] != '.' &&
                    entry.type == vfs::FILE_TYPE_REGULAR) ++denseFiles;
            }
            vfs::closedir(denseIterator);
        }
        check(denseCreated && denseEnumerated && denseFiles == 140,
              "4Kn directory enumeration crosses the former 512-byte boundaries and the 4096-byte sector boundary with all 140 entries");

        std::vector<uint8_t> partialExpected(20000), partialReadback;
        for (size_t i = 0; i < partialExpected.size(); ++i)
            partialExpected[i] = static_cast<uint8_t>(i * 23u + 0x41u);
        const int32_t partialCreated = vfs::create_file(
            "/mnt/dm24/partial.bin", partialExpected.data(),
            static_cast<uint32_t>(partialExpected.size()));
        const vfs::HandleToken partialHandle = partialCreated ==
                static_cast<int32_t>(partialExpected.size())
            ? vfs::open("/mnt/dm24/partial.bin", vfs::OPEN_RDWR) : 0xFF;
        const uint32_t partialLengths[] = {1u, 31u, 512u, 513u, 4095u,
                                            4096u, 4097u};
        const uint32_t partialOffsets[] = {1u, 511u, 512u, 4095u,
                                            4096u, 4097u, 8193u};
        bool partialWrites = partialHandle != 0xFF;
        for (size_t i = 0; i < 7 && partialWrites; ++i) {
            std::vector<uint8_t> patchBytes(partialLengths[i]);
            for (size_t j = 0; j < patchBytes.size(); ++j)
                patchBytes[j] = static_cast<uint8_t>(i * 31u + j * 7u);
            if (vfs::seek(partialHandle, partialOffsets[i],
                    static_cast<vfs::SeekOrigin>(0)) !=
                    vfs::VFS_OK ||
                vfs::write(partialHandle, patchBytes.data(),
                    static_cast<uint32_t>(patchBytes.size())) !=
                    static_cast<int32_t>(patchBytes.size())) {
                partialWrites = false;
                break;
            }
            std::memcpy(partialExpected.data() + partialOffsets[i],
                        patchBytes.data(), patchBytes.size());
        }
        if (partialHandle != 0xFF &&
            vfs::close(partialHandle) != vfs::VFS_OK) partialWrites = false;
        auto readFile = [](const char* path, std::vector<uint8_t>& output) {
            const vfs::HandleToken handle = vfs::open(path, vfs::OPEN_READ);
            if (handle == 0xFF) return false;
            const int64_t fileBytes = vfs::file_size(handle);
            if (fileBytes < 0 || fileBytes > 1024 * 1024) {
                (void)vfs::close(handle);
                return false;
            }
            output.assign(static_cast<size_t>(fileBytes), 0);
            size_t offset = 0;
            bool valid = true;
            while (offset < output.size()) {
                const uint32_t amount = static_cast<uint32_t>(
                    std::min<size_t>(4096, output.size() - offset));
                const int32_t read = vfs::read(handle, output.data() + offset,
                                                amount);
                if (read <= 0) { valid = false; break; }
                offset += static_cast<size_t>(read);
            }
            return vfs::close(handle) == vfs::VFS_OK && valid &&
                offset == output.size();
        };
        const bool partialReadExact = partialWrites && readFile(
            "/mnt/dm24/partial.bin", partialReadback) &&
            partialReadback == partialExpected;

        std::vector<uint8_t> multiCluster(96u * 1024u), multiReadback;
        for (size_t i = 0; i < multiCluster.size(); ++i)
            multiCluster[i] = static_cast<uint8_t>(
                i * 37u + (i >> 8) * 13u + 0x5Au);
        const int32_t multiWritten = vfs::create_file("/mnt/dm24/multi.bin",
            multiCluster.data(), static_cast<uint32_t>(multiCluster.size()));
        const bool multiReadExact = multiWritten ==
                static_cast<int32_t>(multiCluster.size()) &&
            readFile("/mnt/dm24/multi.bin", multiReadback) &&
            multiReadback == multiCluster;
        check(partialReadExact && multiReadExact && canariesIntact(),
              "4Kn VFS preserves canaries through unaligned 1/31/512/513/4095/4096/4097-byte writes and exact multi-cluster file I/O");

        const vfs::Status unmounted = vfs::unmount("/mnt/dm24");
        const bool removed = unmounted == vfs::VFS_OK &&
            unregister_fake(index, fourKnGpt);
        fs_fat::init();
        vfs::test_clear_mounts();
        uint8_t restartedIndex = removed
            ? register_fake(fourKnGpt, true, true, true, false, 0,
                1024u * 1024u)
            : 0xFF;
        storage::PartitionTableModel restartedTable = {};
        storage::PartitionEntry restartedPartition = {};
        const bool restartedIdentity = restartedIndex != 0xFF &&
            parse_first_partition(restartedIndex, restartedTable,
                                  restartedPartition) &&
            restartedTable.state == storage::DISK_STATE_VALID_GPT &&
            restartedPartition.startLba == partition.startLba &&
            restartedPartition.endLba == partition.endLba;
        block::BlockDevice restartedDevice = {};
        const bool restartedDeviceCaptured = restartedIndex != 0xFF &&
            block::copy_device(restartedIndex, restartedDevice);
        const vfs::PartitionMountResult restartedMount = restartedIdentity &&
                restartedDeviceCaptured
            ? vfs::mount_partition_detailed("/mnt/dm24", restartedIndex,
                restartedPartition.partitionNumber,
                restartedDevice.registrationId, &restartedPartition)
            : vfs::PartitionMountResult{0xFF,
                vfs::PARTITION_MOUNT_DEVICE_UNAVAILABLE};
        std::vector<uint8_t> partialAfterRestart, multiAfterRestart;
        uint32_t denseFilesAfterRestart = 0;
        const vfs::HandleToken restartedDenseIterator = restartedMount.error ==
                vfs::PARTITION_MOUNT_OK
            ? vfs::opendir("/mnt/dm24/dense") : 0xFF;
        bool denseDirectoryPersisted = restartedDenseIterator != 0xFF;
        if (restartedDenseIterator != 0xFF) {
            vfs::DirEntry entry = {};
            while (vfs::readdir(restartedDenseIterator, &entry)) {
                if (entry.name[0] != '.' &&
                    entry.type == vfs::FILE_TYPE_REGULAR)
                    ++denseFilesAfterRestart;
            }
            vfs::closedir(restartedDenseIterator);
        }
        const bool restartFilesPersisted = restartedMount.error ==
                vfs::PARTITION_MOUNT_OK &&
            denseDirectoryPersisted && denseFilesAfterRestart == 140 &&
            readFile("/mnt/dm24/partial.bin", partialAfterRestart) &&
            partialAfterRestart == partialExpected &&
            readFile("/mnt/dm24/multi.bin", multiAfterRestart) &&
            multiAfterRestart == multiCluster &&
            vfs::mount_identity_valid(restartedMount.mountIndex) &&
            canariesIntact();
        const vfs::Status restartedUnmount = restartedMount.error ==
                vfs::PARTITION_MOUNT_OK
            ? vfs::unmount("/mnt/dm24") : vfs::VFS_ERR_INVALID;
        check(removed && restartedIdentity &&
              restartedMount.error == vfs::PARTITION_MOUNT_OK &&
              restartFilesPersisted && restartedUnmount == vfs::VFS_OK,
              "4Kn GPT/FAT32 unmount, device-registration restart, partition-identity remount, and persistent exact reads all pass");

        const vfs::PartitionMountResult oldIncarnationMount =
            restartedIdentity && restartedDeviceCaptured
                ? vfs::mount_partition_detailed("/mnt/dm26", restartedIndex,
                    restartedPartition.partitionNumber,
                    restartedDevice.registrationId, &restartedPartition)
                : vfs::PartitionMountResult{0xFF,
                    vfs::PARTITION_MOUNT_DEVICE_UNAVAILABLE};
        vfs::HandleToken oldIncarnationFile = vfs::INVALID_HANDLE;
        vfs::HandleToken oldIncarnationDirectory = vfs::INVALID_HANDLE;
        bool oldIncarnationReferencesInvalidated = false;
        if (oldIncarnationMount.error == vfs::PARTITION_MOUNT_OK) {
            oldIncarnationFile = vfs::open("/mnt/dm26/multi.bin",
                vfs::OPEN_READ);
            oldIncarnationDirectory = vfs::opendir("/mnt/dm26/dense");
            const bool openedOldObjects =
                oldIncarnationFile != vfs::INVALID_HANDLE &&
                oldIncarnationDirectory != vfs::INVALID_HANDLE;
            const vfs::Status oldFileClose = oldIncarnationFile !=
                    vfs::INVALID_HANDLE
                ? vfs::close(oldIncarnationFile) : vfs::VFS_ERR_INVALID;
            if (oldIncarnationDirectory != vfs::INVALID_HANDLE)
                vfs::closedir(oldIncarnationDirectory);
            const vfs::Status oldMountClose = vfs::unmount("/mnt/dm26");
            oldIncarnationReferencesInvalidated = openedOldObjects &&
                oldFileClose == vfs::VFS_OK && oldMountClose == vfs::VFS_OK;
        }
        check(oldIncarnationReferencesInvalidated &&
              oldIncarnationFile != vfs::INVALID_HANDLE &&
              oldIncarnationDirectory != vfs::INVALID_HANDLE,
              "old FAT file and directory references are closed and their mount is released before Quick Reformat");

        // Put a recognizable remnant in a data cluster immediately after the
        // new root cluster. The test verifies it survives both a failed
        // mid-FAT reformat and its explicit marker-authorized retry.
        storage::Fat32FormatResult quickProbe = {};
        storage::Fat32FormatRequest quickRequest = make_format_request(
            restartedIndex, restartedPartition, "FRESH", 0xD2602601u);
        const storage::Fat32FormatStatus quickProbeStatus = restartedIndex != 0xFF
            ? storage::probe_fat32_quick_reformat_partition(quickRequest,
                quickProbe)
            : storage::FAT32_FORMAT_INVALID_REQUEST;
        uint64_t dataCanaryLba = restartedPartition.startLba;
        const bool dataCanaryRange = quickProbeStatus == storage::FAT32_FORMAT_READY &&
            dataCanaryLba <= UINT64_MAX - quickProbe.geometry.firstDataSector -
                quickProbe.geometry.sectorsPerCluster;
        if (dataCanaryRange) {
            dataCanaryLba += quickProbe.geometry.firstDataSector +
                quickProbe.geometry.sectorsPerCluster;
            std::memset(sector(fourKnGpt, dataCanaryLba), 0xB6, 4096);
        }
        std::vector<uint8_t> dataCanaryBefore(4096), dataCanaryAfter(4096);
        const bool dataCanaryCaptured = dataCanaryRange &&
            fake_sector_copy(fourKnGpt, dataCanaryLba,
                             dataCanaryBefore.data());
        const uint32_t failedQuickWrite = fourKnGpt.writeAttempts + 7u;
        fourKnGpt.failWriteAtCall1 = failedQuickWrite;
        fourKnGpt.writeLog.clear();
        storage::Fat32FormatResult interruptedQuick = {};
        const storage::Fat32FormatStatus interruptedQuickStatus =
            quickProbeStatus == storage::FAT32_FORMAT_READY
                ? storage::quick_reformat_fat32_partition(quickRequest,
                    interruptedQuick)
                : storage::FAT32_FORMAT_INVALID_REQUEST;
        fourKnGpt.failWriteAtCall1 = 0;
        const bool interruptedTargetRemoved = unregister_fake(restartedIndex,
            fourKnGpt);
        fs_fat::init();
        vfs::test_clear_mounts();
        const uint8_t interruptedRestartIndex = interruptedTargetRemoved
            ? register_fake(fourKnGpt, true, true, true, false, 0,
                1024u * 1024u)
            : 0xFF;
        storage::PartitionTableModel interruptedRestartTable = {};
        storage::PartitionEntry interruptedRestartPartition = {};
        const bool interruptedRestartIdentity = interruptedRestartIndex != 0xFF &&
            parse_first_partition(interruptedRestartIndex,
                interruptedRestartTable, interruptedRestartPartition) &&
            interruptedRestartPartition.startLba == restartedPartition.startLba &&
            interruptedRestartPartition.endLba == restartedPartition.endLba &&
            std::memcmp(interruptedRestartPartition.uniqueGuid,
                restartedPartition.uniqueGuid, 16) == 0;
        restartedIndex = interruptedRestartIndex;
        restartedPartition = interruptedRestartPartition;
        quickRequest = make_format_request(restartedIndex,
            restartedPartition, "FRESH", 0xD2602601u);
        storage::Fat32FormatRequest mismatchedMarkerRequest = quickRequest;
        mismatchedMarkerRequest.gptDiskGuid[0] ^= 0x80u;
        storage::Fat32FormatResult mismatchedMarkerProbe = {};
        const storage::Fat32FormatStatus mismatchedMarkerStatus =
            storage::probe_fat32_quick_reformat_partition(
                mismatchedMarkerRequest, mismatchedMarkerProbe);
        check(interruptedRestartIdentity &&
              mismatchedMarkerStatus != storage::FAT32_FORMAT_READY &&
              mismatchedMarkerStatus != storage::FAT32_FORMAT_SUCCESS &&
              mismatchedMarkerProbe.failedBeforeWrite,
              "an interrupted Quick Reformat marker survives device re-registration but a mismatched GPT disk identity cannot authorize retry");
        const uint64_t markerLba = restartedPartition.startLba + 31u;
        std::vector<uint8_t> savedMarker(4096);
        std::memcpy(savedMarker.data(), sector(fourKnGpt, markerLba),
                    savedMarker.size());
        bool markerSignatureValid = std::memcmp(savedMarker.data(),
            "GXDM26RF", 8) == 0 && read_u32(savedMarker.data() + 8) == 2u;
        if (markerSignatureValid) {
            uint8_t* alteredMarker = sector(fourKnGpt, markerLba);
            write_u32(alteredMarker + 120, read_u32(alteredMarker + 120) ^ 1u);
            uint32_t checksum = 2166136261u;
            for (uint32_t i = 0; i < 128u; ++i) {
                checksum ^= alteredMarker[i];
                checksum *= 16777619u;
            }
            write_u32(alteredMarker + 128, checksum);
        }
        storage::Fat32FormatResult alteredFingerprintProbe = {};
        const storage::Fat32FormatStatus alteredFingerprintStatus =
            markerSignatureValid
                ? storage::probe_fat32_quick_reformat_partition(quickRequest,
                    alteredFingerprintProbe)
                : storage::FAT32_FORMAT_INVALID_REQUEST;
        std::memcpy(sector(fourKnGpt, markerLba), savedMarker.data(),
                    savedMarker.size());
        check(markerSignatureValid &&
              alteredFingerprintStatus != storage::FAT32_FORMAT_READY &&
              alteredFingerprintStatus != storage::FAT32_FORMAT_SUCCESS &&
              alteredFingerprintProbe.failedBeforeWrite,
              "an interrupted marker with a changed GPT table fingerprint cannot authorize retry");
        const uint32_t markerIdentityOffsets[] = {16u, 24u, 48u, 64u};
        bool markerIdentityMutationsRejected = markerSignatureValid;
        for (uint32_t offset : markerIdentityOffsets) {
            std::memcpy(sector(fourKnGpt, markerLba), savedMarker.data(),
                        savedMarker.size());
            uint8_t* alteredMarker = sector(fourKnGpt, markerLba);
            alteredMarker[offset] ^= 1u;
            uint32_t checksum = 2166136261u;
            for (uint32_t i = 0; i < 128u; ++i) {
                checksum ^= alteredMarker[i];
                checksum *= 16777619u;
            }
            write_u32(alteredMarker + 128u, checksum);
            storage::Fat32FormatResult mismatchedIdentityProbe = {};
            const storage::Fat32FormatStatus mismatchedIdentityStatus =
                storage::probe_fat32_quick_reformat_partition(quickRequest,
                    mismatchedIdentityProbe);
            markerIdentityMutationsRejected = markerIdentityMutationsRejected &&
                mismatchedIdentityStatus != storage::FAT32_FORMAT_READY &&
                mismatchedIdentityStatus != storage::FAT32_FORMAT_SUCCESS &&
                mismatchedIdentityProbe.failedBeforeWrite;
        }
        std::memcpy(sector(fourKnGpt, markerLba), savedMarker.data(),
                    savedMarker.size());
        check(markerIdentityMutationsRejected,
              "an interrupted marker with a changed partition start, extent, unique GUID, or type GUID cannot authorize retry");
        storage::Fat32FormatResult retryProbe = {};
        const storage::Fat32FormatStatus retryProbeStatus =
            restartedIndex != 0xFF
                ? storage::probe_fat32_quick_reformat_partition(quickRequest,
                    retryProbe)
                : storage::FAT32_FORMAT_INVALID_REQUEST;
        check(quickProbeStatus == storage::FAT32_FORMAT_READY &&
              interruptedQuickStatus == storage::FAT32_FORMAT_REFORMAT_INCOMPLETE &&
              interruptedQuick.reformatState == storage::FAT32_REFORMAT_IN_PROGRESS &&
              interruptedQuick.failureStatus == storage::FAT32_FORMAT_METADATA_WRITE_FAILED &&
              retryProbeStatus == storage::FAT32_FORMAT_READY && retryProbe.reformatRetry &&
              retryProbe.existingState == storage::FAT32_EXISTING_INTERRUPTED_REFORMAT,
              "failure during FAT2 clearing reports an incomplete reformat and a cold re-registration recognizes identity-bound retry without requiring the old FAT32 probe");

        fourKnGpt.writeLog.clear();
        fourKnGpt.readLog.clear();
        const uint32_t quickBaselineReads = fourKnGpt.reads;
        const uint32_t quickBaselineWrites = fourKnGpt.writeAttempts;
        storage::Fat32FormatResult quickResult = {};
        const uint32_t oldVolumeId = read_u32(sector(fourKnGpt,
            restartedPartition.startLba) + 67);
        const storage::Fat32FormatStatus quickStatus = retryProbeStatus ==
                storage::FAT32_FORMAT_READY
            ? storage::quick_reformat_fat32_partition(quickRequest, quickResult)
            : storage::FAT32_FORMAT_INVALID_REQUEST;
        const std::vector<FakeWriteRecord> quickWriteTrace = fourKnGpt.writeLog;
        const std::vector<FakeWriteRecord> quickReadTrace = fourKnGpt.readLog;
        storage::PartitionTableModel quickTable = {};
        const bool partitionIdentityPreserved = quickStatus ==
                storage::FAT32_FORMAT_SUCCESS &&
            storage::parse_partition_table(restartedIndex, quickTable) &&
            quickTable.state == storage::DISK_STATE_VALID_GPT &&
            quickTable.partitions[0].startLba == restartedPartition.startLba &&
            quickTable.partitions[0].endLba == restartedPartition.endLba &&
            std::memcmp(quickTable.partitions[0].uniqueGuid,
                restartedPartition.uniqueGuid, 16) == 0;
        std::vector<uint8_t> primaryFatSector(4096), mirrorFatSector(4096);
        bool fullFatMirrorClear = quickStatus == storage::FAT32_FORMAT_SUCCESS;
        const uint64_t fat1Lba = restartedPartition.startLba +
            quickResult.geometry.firstFatSector;
        const uint64_t fat2Lba = restartedPartition.startLba +
            quickResult.geometry.secondFatSector;
        for (uint32_t i = 0; i < quickResult.geometry.fatSizeSectors &&
                fullFatMirrorClear; ++i) {
            fullFatMirrorClear = fake_sector_copy(fourKnGpt, fat1Lba + i,
                    primaryFatSector.data()) &&
                fake_sector_copy(fourKnGpt, fat2Lba + i,
                    mirrorFatSector.data()) &&
                primaryFatSector == mirrorFatSector;
            if (i == 0) {
                fullFatMirrorClear = fullFatMirrorClear &&
                    read_u32(primaryFatSector.data()) == 0x0FFFFFF8u &&
                    read_u32(primaryFatSector.data() + 4) == 0x0FFFFFFFu &&
                    read_u32(primaryFatSector.data() + 8) == 0x0FFFFFFFu &&
                    std::all_of(primaryFatSector.begin() + 12,
                        primaryFatSector.end(), [](uint8_t b) { return b == 0; });
            } else {
                fullFatMirrorClear = fullFatMirrorClear &&
                    std::all_of(primaryFatSector.begin(), primaryFatSector.end(),
                        [](uint8_t b) { return b == 0; });
            }
        }
        uint8_t quickBoot[4096] = {};
        const bool quickBootRead = quickStatus == storage::FAT32_FORMAT_SUCCESS &&
            fake_sector_copy(fourKnGpt, restartedPartition.startLba, quickBoot);
        const uint32_t newVolumeId = quickBootRead
            ? read_u32(quickBoot + 67) : 0;
        const bool reservedRootAndDataValid = quickStatus ==
                storage::FAT32_FORMAT_SUCCESS &&
            quickResult.reformatState == storage::FAT32_REFORMAT_DURABLE &&
            quickResult.reformatInvalidationFlushPassed &&
            quickResult.verificationPassed && quickResult.scanBytesRead == 0 &&
            quickResult.scanReadRequests == 0 &&
            quickResult.fat1BytesCleared == static_cast<uint64_t>(
                quickResult.geometry.fatSizeSectors) * 4096u &&
            quickResult.fat2BytesCleared == quickResult.fat1BytesCleared &&
            quickResult.rootClusterBytesWritten >= static_cast<uint64_t>(
                quickResult.geometry.sectorsPerCluster) * 4096u &&
            newVolumeId != 0 && newVolumeId != oldVolumeId &&
            std::memcmp(quickBoot + 71, "FRESH      ", 11) == 0 &&
            fake_sector_copy(fourKnGpt, dataCanaryLba, dataCanaryAfter.data()) &&
            dataCanaryBefore == dataCanaryAfter &&
            std::all_of(sector(fourKnGpt, restartedPartition.startLba + 31),
                sector(fourKnGpt, restartedPartition.startLba + 31) + 4096,
                [](uint8_t b) { return b == 0; });
        check(quickStatus == storage::FAT32_FORMAT_SUCCESS &&
              partitionIdentityPreserved && fullFatMirrorClear &&
              reservedRootAndDataValid && dataCanaryCaptured,
              "4Kn Quick Reformat retries in place, clears the full mirrored FATs and reserved/root metadata, creates a fresh volume ID/label, preserves the GPT identity and an old data-sector canary, and skips the full-partition scan");

        const block::BlockDevice quickBeforeRestart = [&]() {
            block::BlockDevice value = {};
            (void)block::copy_device(restartedIndex, value);
            return value;
        }();
        const bool quickRemoved = unregister_fake(restartedIndex, fourKnGpt);
        fs_fat::init();
        vfs::test_clear_mounts();
        const uint8_t quickRestartedIndex = quickRemoved
            ? register_fake(fourKnGpt, true, true, true, false, 0,
                1024u * 1024u)
            : 0xFF;
        storage::PartitionTableModel quickRestartTable = {};
        storage::PartitionEntry quickRestartPartition = {};
        const bool quickRestartIdentity = quickRestartedIndex != 0xFF &&
            parse_first_partition(quickRestartedIndex, quickRestartTable,
                                  quickRestartPartition) &&
            quickRestartPartition.startLba == restartedPartition.startLba &&
            quickRestartPartition.endLba == restartedPartition.endLba &&
            std::memcmp(quickRestartPartition.uniqueGuid,
                restartedPartition.uniqueGuid, 16) == 0;
        block::BlockDevice quickRestartDevice = {};
        const bool quickRestartDeviceCaptured = quickRestartedIndex != 0xFF &&
            block::copy_device(quickRestartedIndex, quickRestartDevice);
        const vfs::PartitionMountResult quickRestartMount =
            quickRestartIdentity && quickRestartDeviceCaptured
                ? vfs::mount_partition_detailed("/mnt/dm26", quickRestartedIndex,
                    quickRestartPartition.partitionNumber,
                    quickRestartDevice.registrationId, &quickRestartPartition)
                : vfs::PartitionMountResult{0xFF,
                    vfs::PARTITION_MOUNT_DEVICE_UNAVAILABLE};
        const vfs::HandleToken staleOldFile = quickRestartMount.error ==
                vfs::PARTITION_MOUNT_OK
            ? vfs::open("/mnt/dm26/multi.bin", vfs::OPEN_READ) : 0xFF;
        const int32_t freshFileWrite = quickRestartMount.error ==
                vfs::PARTITION_MOUNT_OK
            ? vfs::create_file("/mnt/dm26/fresh.txt", "fresh", 5) : -1;
        const vfs::HandleToken freshFileHandle = freshFileWrite == 5
            ? vfs::open("/mnt/dm26/fresh.txt", vfs::OPEN_READ) : 0xFF;
        char freshFileBytes[5] = {};
        const bool freshFileRead = freshFileHandle != 0xFF &&
            vfs::read(freshFileHandle, freshFileBytes, sizeof(freshFileBytes)) == 5 &&
            std::memcmp(freshFileBytes, "fresh", sizeof(freshFileBytes)) == 0;
        const vfs::HandleToken freshDirectory = quickRestartMount.error ==
                vfs::PARTITION_MOUNT_OK
            ? vfs::opendir("/mnt/dm26") : vfs::INVALID_HANDLE;
        vfs::DirEntry staleDirectoryEntry{};
        bool staleDirectoryHasEntry = false;
        const vfs::Status staleDirectoryStatus =
            vfs::readdir_detailed(oldIncarnationDirectory,
                &staleDirectoryEntry, staleDirectoryHasEntry);
        uint8_t staleFileByte = 0;
        const int32_t staleFileRead = vfs::read(oldIncarnationFile,
            &staleFileByte, sizeof(staleFileByte));
        const bool staleIncarnationRejected = freshFileHandle !=
                vfs::INVALID_HANDLE && freshDirectory != vfs::INVALID_HANDLE &&
            freshFileHandle != oldIncarnationFile &&
            freshDirectory != oldIncarnationDirectory &&
            staleFileRead == vfs::VFS_ERR_INVALID &&
            staleDirectoryStatus == vfs::VFS_ERR_INVALID &&
            !staleDirectoryHasEntry;
        if (freshDirectory != vfs::INVALID_HANDLE)
            vfs::closedir(freshDirectory);
        if (freshFileHandle != 0xFF) (void)vfs::close(freshFileHandle);
        const vfs::Status quickRestartUnmount = quickRestartMount.error ==
                vfs::PARTITION_MOUNT_OK
            ? vfs::unmount("/mnt/dm26") : vfs::VFS_ERR_INVALID;
        check(quickRemoved && quickRestartIdentity &&
              quickRestartMount.error == vfs::PARTITION_MOUNT_OK &&
              staleOldFile == vfs::INVALID_HANDLE && freshFileRead &&
              staleIncarnationRejected &&
              quickRestartUnmount == vfs::VFS_OK &&
              quickBeforeRestart.registrationId !=
                  quickRestartDevice.registrationId,
              "4Kn Quick Reformat remounts after a new device-registration incarnation, hides prior directory/file entries, and supports fresh writes and reads");

        storage::Fat32FormatRequest stageFailureRequest = make_format_request(
            quickRestartedIndex, quickRestartPartition, "STAGE", 0xD2602610u);
        bool quickWriteFailureClassification = quickRestartedIndex != 0xFF;
        bool quickWriteFailuresRetry = quickWriteFailureClassification;
        for (uint32_t offset = 1;
             offset <= quickResult.reformatWriteRequests &&
                 quickWriteFailureClassification && quickWriteFailuresRetry;
             ++offset) {
            fourKnGpt.failWriteAtCall1 = fourKnGpt.writeAttempts + offset;
            storage::Fat32FormatResult failedStage = {};
            const storage::Fat32FormatStatus failedStageStatus =
                storage::quick_reformat_fat32_partition(stageFailureRequest,
                    failedStage);
            fourKnGpt.failWriteAtCall1 = 0;
            const bool conservativeClassification =
                failedStageStatus == storage::FAT32_FORMAT_REFORMAT_INCOMPLETE
                    ? failedStage.reformatState >= storage::FAT32_REFORMAT_IN_PROGRESS
                    : failedStageStatus != storage::FAT32_FORMAT_SUCCESS &&
                      failedStage.reformatState ==
                          storage::FAT32_REFORMAT_BEFORE_DESTRUCTIVE_COMMIT;
            quickWriteFailureClassification = quickWriteFailureClassification &&
                conservativeClassification;
            storage::Fat32FormatResult retryAfterStageProbe = {};
            const storage::Fat32FormatStatus retryAfterStageProbeStatus =
                storage::probe_fat32_quick_reformat_partition(
                    stageFailureRequest, retryAfterStageProbe);
            storage::Fat32FormatResult retryAfterStage = {};
            const storage::Fat32FormatStatus retryAfterStageStatus =
                retryAfterStageProbeStatus == storage::FAT32_FORMAT_READY
                    ? storage::quick_reformat_fat32_partition(
                        stageFailureRequest, retryAfterStage)
                    : retryAfterStageProbeStatus;
            quickWriteFailuresRetry = quickWriteFailuresRetry &&
                retryAfterStageProbeStatus == storage::FAT32_FORMAT_READY &&
                retryAfterStageStatus == storage::FAT32_FORMAT_SUCCESS &&
                retryAfterStage.reformatState == storage::FAT32_REFORMAT_DURABLE;
        }
        check(quickResult.reformatWriteRequests > 0 &&
              quickWriteFailureClassification,
              "Quick Reformat write-failure injection classifies every marker, invalidation, reserved, FAT, root, backup, publication, and marker-cleanup write without claiming success");
        check(quickResult.reformatWriteRequests > 0 && quickWriteFailuresRetry,
              "a fresh preflight and complete Quick Reformat retry succeeds after failure at every write position");

        bool quickFlushFailureClassification = quickRestartedIndex != 0xFF;
        bool quickFlushFailuresRetry = quickFlushFailureClassification;
        const uint32_t flushOrdinals[] = {1u, 2u, 3u, 4u, 5u};
        for (uint32_t ordinal : flushOrdinals) {
            fourKnGpt.failFlushAtCall = fourKnGpt.flushes + ordinal;
            storage::Fat32FormatResult failedFlush = {};
            const storage::Fat32FormatStatus failedFlushStatus =
                storage::quick_reformat_fat32_partition(stageFailureRequest,
                    failedFlush);
            fourKnGpt.failFlushAtCall = 0;
            quickFlushFailureClassification = quickFlushFailureClassification &&
                failedFlushStatus == storage::FAT32_FORMAT_REFORMAT_INCOMPLETE &&
                failedFlush.reformatState >= storage::FAT32_REFORMAT_IN_PROGRESS &&
                failedFlush.failureStatus == storage::FAT32_FORMAT_FLUSH_FAILED;
            if (ordinal == 1u)
                quickFlushFailureClassification = quickFlushFailureClassification &&
                    !failedFlush.reformatInvalidationFlushPassed;
            if (ordinal >= 4u)
                quickFlushFailureClassification = quickFlushFailureClassification &&
                    failedFlush.reformatState ==
                        storage::FAT32_REFORMAT_NEW_FILESYSTEM_WRITTEN_NOT_DURABLE;
            storage::Fat32FormatResult retryAfterFlushProbe = {};
            const storage::Fat32FormatStatus retryAfterFlushProbeStatus =
                storage::probe_fat32_quick_reformat_partition(
                    stageFailureRequest, retryAfterFlushProbe);
            storage::Fat32FormatResult retryAfterFlush = {};
            const storage::Fat32FormatStatus retryAfterFlushStatus =
                retryAfterFlushProbeStatus == storage::FAT32_FORMAT_READY
                    ? storage::quick_reformat_fat32_partition(
                        stageFailureRequest, retryAfterFlush)
                    : retryAfterFlushProbeStatus;
            quickFlushFailuresRetry = quickFlushFailuresRetry &&
                retryAfterFlushProbeStatus == storage::FAT32_FORMAT_READY &&
                retryAfterFlushStatus == storage::FAT32_FORMAT_SUCCESS &&
                retryAfterFlush.reformatState == storage::FAT32_REFORMAT_DURABLE;
        }
        check(quickFlushFailureClassification,
              "Quick Reformat failure at each invalidation, prepublication, publication, and marker-cleanup Flush reports the correct incomplete durability state");
        check(quickFlushFailuresRetry,
              "Quick Reformat safely rebuilds after every injected Flush failure");

        uint32_t primaryPublicationOffset = 0;
        uint32_t primaryWritesSeen = 0;
        for (size_t i = 0; i < fourKnGpt.writeLog.size(); ++i) {
            if (fourKnGpt.writeLog[i].lba != quickRestartPartition.startLba)
                continue;
            if (++primaryWritesSeen == 2) {
                primaryPublicationOffset = static_cast<uint32_t>(i + 1u);
                break;
            }
        }
        fourKnGpt.corruptWriteLbaOnce = quickRestartPartition.startLba;
        fourKnGpt.corruptWriteByteOffset = 67;
        fourKnGpt.corruptWriteAfterCall = primaryPublicationOffset == 0
            ? 0 : fourKnGpt.writeAttempts + primaryPublicationOffset;
        fourKnGpt.corruptWritePending = true;
        storage::Fat32FormatResult verifyStageFailure = {};
        const storage::Fat32FormatStatus verifyStageStatus =
            storage::quick_reformat_fat32_partition(stageFailureRequest,
                verifyStageFailure);
        fourKnGpt.corruptWriteLbaOnce = UINT64_MAX;
        fourKnGpt.corruptWriteAfterCall = 0;
        fourKnGpt.corruptWritePending = false;
        storage::Fat32FormatResult verifyStageRetryProbe = {};
        const storage::Fat32FormatStatus verifyStageRetryProbeStatus =
            storage::probe_fat32_quick_reformat_partition(stageFailureRequest,
                verifyStageRetryProbe);
        storage::Fat32FormatResult verifyStageRetry = {};
        const storage::Fat32FormatStatus verifyStageRetryStatus =
            verifyStageRetryProbeStatus == storage::FAT32_FORMAT_READY
                ? storage::quick_reformat_fat32_partition(stageFailureRequest,
                    verifyStageRetry)
                : verifyStageRetryProbeStatus;
        check(primaryPublicationOffset != 0 &&
              verifyStageStatus == storage::FAT32_FORMAT_REFORMAT_INCOMPLETE &&
              verifyStageFailure.failureStatus ==
                  storage::FAT32_FORMAT_VERIFICATION_FAILED &&
              verifyStageFailure.reformatState ==
                  storage::FAT32_REFORMAT_NEW_FILESYSTEM_WRITTEN_NOT_DURABLE &&
              verifyStageRetryProbeStatus == storage::FAT32_FORMAT_READY &&
              verifyStageRetryStatus == storage::FAT32_FORMAT_SUCCESS,
              "corrupt final-primary read-back is incomplete after publication and marker-authorized retry restores a verified FAT32 volume");

        storage::Fat32FormatRequest refreshFailureRequest = stageFailureRequest;
        refreshFailureRequest.testForceRescanFailure = true;
        storage::Fat32FormatResult refreshFailure = {};
        const storage::Fat32FormatStatus refreshFailureStatus =
            storage::quick_reformat_fat32_partition(refreshFailureRequest,
                refreshFailure);
        storage::Fat32FormatResult refreshRetryProbe = {};
        const storage::Fat32FormatStatus refreshRetryProbeStatus =
            storage::probe_fat32_quick_reformat_partition(stageFailureRequest,
                refreshRetryProbe);
        storage::Fat32FormatResult refreshRetry = {};
        const storage::Fat32FormatStatus refreshRetryStatus =
            refreshRetryProbeStatus == storage::FAT32_FORMAT_READY
                ? storage::quick_reformat_fat32_partition(stageFailureRequest,
                    refreshRetry)
                : refreshRetryProbeStatus;
        check(refreshFailureStatus == storage::FAT32_FORMAT_RESCAN_FAILED &&
              refreshFailure.failureStatus ==
                  storage::FAT32_FORMAT_RESCAN_FAILED &&
              refreshFailure.reformatState ==
                  storage::FAT32_REFORMAT_DURABLE_BUT_REFRESH_FAILED &&
              refreshFailure.finalProbeState == storage::FAT32_FINAL_PROBE_FAT32 &&
              refreshFailure.verificationPassed &&
              std::strstr(refreshFailure.diagnostic, "durable") != nullptr &&
              std::strstr(refreshFailure.diagnostic, "rescan") != nullptr &&
              refreshRetryProbeStatus == storage::FAT32_FORMAT_READY &&
              !refreshRetryProbe.reformatRetry &&
              refreshRetryStatus == storage::FAT32_FORMAT_SUCCESS,
              "post-commit rescan failure reports durable verified FAT32 with refresh failure and permits an explicit valid-filesystem retry");

        FakeDisk removalReplacement(4096, fourKnGpt.sectorCount, false);
        uint8_t matrixIndex = quickRestartedIndex;
        storage::PartitionEntry matrixPartition = quickRestartPartition;
        storage::Fat32FormatRequest matrixRequest = stageFailureRequest;
        auto refreshQuickTarget = [&]() {
            if (matrixIndex != 0xFF) {
                if (block::registration_is_present(matrixIndex,
                        fourKnGpt.registrationId)) {
                    if (!unregister_fake(matrixIndex, fourKnGpt)) return false;
                } else {
                    g_fakeDisks[fourKnGpt.driverId] = nullptr;
                }
                matrixIndex = 0xFF;
            }
            if (fourKnGpt.replacementIndex != 0xFF) {
                if (!unregister_fake(fourKnGpt.replacementIndex,
                        removalReplacement)) return false;
                fourKnGpt.replacementIndex = 0xFF;
                removalReplacement.registryIndex = 0xFF;
            }
            fourKnGpt.failReads = false;
            fourKnGpt.failReadAtCall = 0;
            fourKnGpt.failLba = UINT64_MAX;
            fourKnGpt.failLbaAfterWrite = UINT64_MAX;
            fourKnGpt.failLbaAfterWriteAtCall = 0;
            fourKnGpt.failWriteAtCall1 = 0;
            fourKnGpt.failWriteAtCall2 = 0;
            fourKnGpt.failFlushAtCall = 0;
            fourKnGpt.failFlushAtCall2 = 0;
            fourKnGpt.removeOnReadAtCall = 0;
            fourKnGpt.removeOnWriteAtCall = 0;
            fourKnGpt.removeOnFlush = false;
            fourKnGpt.removeOnFlushAt = 0;
            fourKnGpt.replacementOnRemoval = nullptr;
            fourKnGpt.replacementRegisteredDuringRemoval = false;
            fourKnGpt.removed = false;
            fs_fat::init();
            vfs::test_clear_mounts();
            matrixIndex = register_fake(fourKnGpt, true, true, true, false,
                0, 1024u * 1024u);
            storage::PartitionTableModel matrixTable = {};
            if (matrixIndex == 0xFF || !parse_first_partition(matrixIndex,
                    matrixTable, matrixPartition) ||
                matrixTable.state != storage::DISK_STATE_VALID_GPT)
                return false;
            matrixRequest = make_format_request(matrixIndex, matrixPartition,
                "DM27RETRY", 0xD2702701u);
            return true;
        };
        auto retryQuickAfterInjectedFailure = [&]() {
            if (!refreshQuickTarget()) return false;
            storage::Fat32FormatResult probe = {};
            const storage::Fat32FormatStatus probeStatus =
                storage::probe_fat32_quick_reformat_partition(matrixRequest,
                    probe);
            if (probeStatus != storage::FAT32_FORMAT_READY) return false;
            storage::Fat32FormatResult retry = {};
            return storage::quick_reformat_fat32_partition(matrixRequest,
                    retry) == storage::FAT32_FORMAT_SUCCESS &&
                retry.reformatState == storage::FAT32_REFORMAT_DURABLE &&
                retry.verificationPassed;
        };

        uint32_t publicationWriteOrdinal = 0;
        uint32_t primaryWriteCount = 0;
        for (const FakeWriteRecord& write : quickWriteTrace) {
            if (write.lba != quickRestartPartition.startLba) continue;
            if (++primaryWriteCount == 2) {
                publicationWriteOrdinal = write.ioOrdinal;
                break;
            }
        }
        uint32_t beforePublicationReadOrdinal = 0;
        if (publicationWriteOrdinal != 0) {
            for (const FakeWriteRecord& read : quickReadTrace) {
                if (read.writesAtCall == publicationWriteOrdinal - 1u &&
                    read.ioOrdinal > beforePublicationReadOrdinal)
                    beforePublicationReadOrdinal = read.ioOrdinal;
            }
        }
        const uint64_t fat1Start = quickRestartPartition.startLba +
            quickResult.geometry.firstFatSector;
        const uint64_t fat1End = fat1Start + quickResult.geometry.fatSizeSectors;
        const uint64_t fat2Start = quickRestartPartition.startLba +
            quickResult.geometry.secondFatSector;
        const uint64_t fat2End = fat2Start + quickResult.geometry.fatSizeSectors;
        uint64_t rootRelative = quickResult.geometry.firstDataSector +
            static_cast<uint64_t>(quickResult.geometry.rootCluster - 2u) *
                quickResult.geometry.sectorsPerCluster;
        const uint64_t rootStart = quickRestartPartition.startLba + rootRelative;
        const uint64_t rootEnd = rootStart + quickResult.geometry.sectorsPerCluster;
        auto writeOffsetForRange = [&](uint64_t start, uint64_t end) {
            for (const FakeWriteRecord& write : quickWriteTrace) {
                if (write.lba < end && write.lba + write.count > start)
                    return write.ioOrdinal - quickBaselineWrites;
            }
            return 0u;
        };
        uint32_t fat1ReadRelativeWrites = 0;
        uint32_t finalBootReadRelativeWrites = 0;
        for (const FakeWriteRecord& read : quickReadTrace) {
            if (read.lba == fat1Start &&
                read.writesAtCall > quickBaselineWrites &&
                fat1ReadRelativeWrites == 0)
                fat1ReadRelativeWrites = read.writesAtCall - quickBaselineWrites;
            if (publicationWriteOrdinal != 0 &&
                read.lba == quickRestartPartition.startLba &&
                read.writesAtCall == publicationWriteOrdinal) {
                finalBootReadRelativeWrites =
                    read.writesAtCall - quickBaselineWrites;
                break;
            }
        }

        auto removalTrial = [&](uint32_t relativeWrite,
                                uint32_t relativeRead,
                                uint32_t relativeFlush,
                                bool attachReplacement) {
            if (!refreshQuickTarget()) return false;
            const storage::TargetIdentity removedIdentity =
                matrixRequest.targetSnapshot;
            if (relativeWrite != 0)
                fourKnGpt.removeOnWriteAtCall =
                    fourKnGpt.writeAttempts + relativeWrite;
            if (relativeRead != 0)
                fourKnGpt.removeOnReadAtCall =
                    fourKnGpt.reads + relativeRead;
            if (relativeFlush != 0) {
                fourKnGpt.removeOnFlush = true;
                fourKnGpt.removeOnFlushAt =
                    fourKnGpt.flushes + relativeFlush;
            }
            if (attachReplacement)
                fourKnGpt.replacementOnRemoval = &removalReplacement;
            storage::Fat32FormatResult failure = {};
            const storage::Fat32FormatStatus failureStatus =
                storage::quick_reformat_fat32_partition(matrixRequest, failure);
            const bool exactIncarnationInvalidated = fourKnGpt.removed &&
                storage::revalidate_target_identity(removedIdentity) !=
                    storage::TARGET_VALID;
            const bool replacementProtected = !attachReplacement ||
                (fourKnGpt.replacementRegisteredDuringRemoval &&
                 removalReplacement.writeAttempts == 0);
            const bool retrySucceeded =
                retryQuickAfterInjectedFailure();
            return failureStatus == storage::FAT32_FORMAT_REFORMAT_INCOMPLETE &&
                failure.reformatState >= storage::FAT32_REFORMAT_IN_PROGRESS &&
                exactIncarnationInvalidated && replacementProtected &&
                retrySucceeded && matrixRequest.targetSnapshot.registrationId !=
                    removedIdentity.registrationId;
        };

        const uint32_t firstQuickWrite = quickWriteTrace.empty() ? 0u :
            quickWriteTrace.front().ioOrdinal - quickBaselineWrites;
        const uint32_t postInvalidationWrite = quickWriteTrace.size() > 3
            ? quickWriteTrace[3].ioOrdinal - quickBaselineWrites : 0u;
        check(firstQuickWrite != 0 &&
              removalTrial(firstQuickWrite, 0, 0, false),
              "removal before old boot invalidation cannot report success and the old FAT32 remains explicitly retryable");
        check(postInvalidationWrite != 0 &&
              removalTrial(postInvalidationWrite, 0, 0, false),
              "removal after invalidation Flush stops the pinned incarnation and a fresh registration can retry");
        const uint32_t fat1WriteOffset = writeOffsetForRange(fat1Start, fat1End);
        check(fat1WriteOffset != 0 &&
              removalTrial(fat1WriteOffset, 0, 0, true),
              "removal during FAT1 clearing stops writes before a registered replacement device and retry succeeds on a fresh incarnation");
        const uint32_t fat2WriteOffset = writeOffsetForRange(fat2Start, fat2End);
        check(fat2WriteOffset != 0 &&
              removalTrial(fat2WriteOffset, 0, 0, false),
              "removal during FAT2 clearing returns incomplete and retry clears both copies again");
        const uint32_t rootWriteOffset = writeOffsetForRange(rootStart, rootEnd);
        check(rootWriteOffset != 0 &&
              removalTrial(rootWriteOffset, 0, 0, false),
              "removal during root-cluster clearing returns incomplete and the identity-bound retry succeeds");
        const uint32_t beforePublicationReadOffset =
            beforePublicationReadOrdinal > quickBaselineReads
                ? beforePublicationReadOrdinal - quickBaselineReads : 0u;
        check(beforePublicationReadOffset != 0 &&
              removalTrial(0, beforePublicationReadOffset, 0, false),
              "removal during final prepublication verification prevents primary BPB publication and permits retry");
        check(removalTrial(0, 0, 3, false),
              "removal after primary publication but before its final Flush is not reported as success and remains retryable");

        bool preflightReadUnchanged = refreshQuickTarget();
        if (preflightReadUnchanged) {
            std::vector<uint8_t> oldPrimary(4096), oldBackup(4096), afterPrimary(4096), afterBackup(4096);
            const uint64_t oldBackupLba = matrixPartition.startLba +
                quickResult.geometry.backupBootSector;
            const bool capturedOldBoot = fake_sector_copy(fourKnGpt,
                matrixPartition.startLba, oldPrimary.data()) &&
                fake_sector_copy(fourKnGpt, oldBackupLba, oldBackup.data());
            const uint32_t attemptsBeforeReadFailure = fourKnGpt.writeAttempts;
            fourKnGpt.failReads = true;
            storage::Fat32FormatResult preflightReadFailure = {};
            const storage::Fat32FormatStatus preflightReadStatus =
                storage::quick_reformat_fat32_partition(matrixRequest,
                    preflightReadFailure);
            fourKnGpt.failReads = false;
            preflightReadUnchanged = capturedOldBoot &&
                preflightReadStatus == storage::FAT32_FORMAT_READ_UNAVAILABLE &&
                preflightReadFailure.failedBeforeWrite &&
                fourKnGpt.writeAttempts == attemptsBeforeReadFailure &&
                fake_sector_copy(fourKnGpt, matrixPartition.startLba,
                    afterPrimary.data()) && afterPrimary == oldPrimary &&
                fake_sector_copy(fourKnGpt, oldBackupLba,
                    afterBackup.data()) && afterBackup == oldBackup &&
                retryQuickAfterInjectedFailure();
        }
        check(preflightReadUnchanged,
              "preflight read failure occurs before the destructive commit and leaves both old boot copies unchanged");

        auto verificationReadFailureTrial = [&](uint64_t failedLba,
                                                uint32_t relativeWrites,
                                                storage::Fat32ReformatState expectedState) {
            if (!refreshQuickTarget() || relativeWrites == 0) return false;
            const uint32_t attemptsBefore = fourKnGpt.writeAttempts;
            fourKnGpt.failLbaAfterWrite = failedLba;
            fourKnGpt.failLbaAfterWriteAtCall = attemptsBefore + relativeWrites;
            storage::Fat32FormatResult failure = {};
            const storage::Fat32FormatStatus failureStatus =
                storage::quick_reformat_fat32_partition(matrixRequest, failure);
            fourKnGpt.failLbaAfterWrite = UINT64_MAX;
            fourKnGpt.failLbaAfterWriteAtCall = 0;
            const bool truthful =
                failureStatus == storage::FAT32_FORMAT_REFORMAT_INCOMPLETE &&
                failure.failureStatus ==
                    storage::FAT32_FORMAT_VERIFICATION_FAILED &&
                failure.reformatState == expectedState &&
                !failure.verificationPassed;
            return truthful && retryQuickAfterInjectedFailure();
        };
        check(verificationReadFailureTrial(matrixPartition.startLba, 3u,
                  storage::FAT32_REFORMAT_IN_PROGRESS),
              "invalidation verification read failure is classified as incomplete after the destructive commit and retries safely");
        check(fat1ReadRelativeWrites != 0 &&
              verificationReadFailureTrial(fat1Start, fat1ReadRelativeWrites,
                  storage::FAT32_REFORMAT_IN_PROGRESS),
              "FAT verification read failure cannot claim success and retries with full FAT initialization");
        check(finalBootReadRelativeWrites != 0 &&
              verificationReadFailureTrial(matrixPartition.startLba,
                  finalBootReadRelativeWrites,
                  storage::FAT32_REFORMAT_NEW_FILESYSTEM_WRITTEN_NOT_DURABLE),
              "final BPB verification read failure remains a non-durable incomplete operation and retries safely");

        if (matrixIndex != 0xFF) {
            (void)unregister_fake(matrixIndex, fourKnGpt);
            matrixIndex = 0xFF;
        }
        if (fourKnGpt.replacementIndex != 0xFF) {
            (void)unregister_fake(fourKnGpt.replacementIndex,
                removalReplacement);
            fourKnGpt.replacementIndex = 0xFF;
            removalReplacement.registryIndex = 0xFF;
        }

    }

    run_usb_mass_storage_tests();

    check(std::all_of(g_fakeDisks, g_fakeDisks + 256,
                      [](FakeDisk* disk) { return disk == nullptr; }),
          "fake-device suite leaves no registered fake callbacks");
    std::printf("Storage manager tests: %d checks, %d failures\n", g_checks, g_failures);
    std::printf("USB Mass Storage tests: %u checks included above\n", g_usbChecks);
    return g_failures == 0 ? 0 : 1;
}

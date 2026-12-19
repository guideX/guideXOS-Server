#include "kernel/shutdown_barrier.h"
#include "kernel/vfs.h"
#include "kernel/fs_fat.h"
#include <cstring>
#include <iostream>
#include <vector>

using namespace kernel;
static int checks = 0, failures = 0;
static void check(bool value, const char* name) {
    ++checks;
    if (!value) { ++failures; std::cerr << "FAIL " << name << "\n"; }
}
struct Disk {
    std::vector<uint8_t> bytes = std::vector<uint8_t>(1024 * 512);
    bool failWrite = false, failFlush = false;
    unsigned writes = 0, flushes = 0;
};
static Disk disks[2];
static block::Status readDisk(uint8_t d, uint64_t l, uint32_t n, void* buf) {
    if (d >= 2 || l + n > 1024) return block::BLOCK_ERR_INVALID;
    std::memcpy(buf, &disks[d].bytes[l*512], n*512); return block::BLOCK_OK;
}
static block::Status writeDisk(uint8_t d, uint64_t l, uint32_t n, const void* buf) {
    if (d >= 2 || l + n > 1024) return block::BLOCK_ERR_INVALID;
    ++disks[d].writes;
    if (disks[d].failWrite) return block::BLOCK_ERR_IO;
    std::memcpy(&disks[d].bytes[l*512], buf, n*512); return block::BLOCK_OK;
}
static block::Status flushDisk(uint8_t d) {
    ++disks[d].flushes;
    return disks[d].failFlush ? block::BLOCK_ERR_TIMEOUT : block::BLOCK_OK;
}
static uint8_t addDisk(uint8_t d, bool hasFlush = true) {
    auto& bytes = disks[d].bytes;
    auto* bpb = reinterpret_cast<fs_fat::FAT32_BPB*>(bytes.data());
    bpb->bytesPerSector = 512; bpb->sectorsPerCluster = 1;
    bpb->reservedSectors = 1; bpb->numFATs = 1;
    bpb->fatSize32 = 8; bpb->rootCluster = 2; bpb->totalSectors32 = 1024;
    std::memcpy(bpb->fsType, "FAT32   ", 8);
    bytes[510] = 0x55; bytes[511] = 0xAA;
    auto* fat = reinterpret_cast<uint32_t*>(bytes.data()+512);
    fat[0] = 0x0FFFFFF8; fat[1] = 0xFFFFFFFF; fat[2] = 0x0FFFFFFF;
    block::BlockDevice dev{};
    dev.active = true; dev.type = block::BDEV_ATA_PIO; dev.driverIndex = d;
    dev.totalSectors = 1024; dev.sectorSize = 512;
    dev.readFn = readDisk; dev.writeFn = writeDisk;
    dev.flushFn = hasFlush ? flushDisk : nullptr;
    return block::register_device(dev);
}
struct Ops {
    std::vector<shutdown::Stage> stages;
    unsigned quiesce() { return vfs::shutdown_quiesce(); }
    unsigned syncFilesystems() { return vfs::shutdown_sync_filesystems(); }
    unsigned flushDevices() { return vfs::shutdown_flush_devices(); }
    void mark(shutdown::Stage s, unsigned) { stages.push_back(s); }
};
int main(int argc, char** argv) {
    const char* mode = argc > 1 ? argv[1] : "success";
    block::init(); fs_fat::init(); vfs::init();
    check(vfs::shutdown_sync_filesystems() == block::BLOCK_ERR_NOT_READY, "requires quiesce");
    shutdown::MutationGate gate;
    {
        shutdown::MutationScope writer(gate);
        check(writer.ok() && !gate.freeze(), "active writer prevents quiescence");
        shutdown::MutationScope late(gate);
        check(!late.ok(), "frozen gate rejects a new writer");
    }
    bool unsupported = !std::strcmp(mode, "unsupported");
    uint8_t first = addDisk(0, !unsupported);
    check(vfs::mount("/", first) != 0xFF, "mount FAT32");
    bool multi = !std::strcmp(mode, "multi");
    if (multi) {
        uint8_t second = addDisk(1);
        check(vfs::mount("/second", second) != 0xFF, "mount second volume");
        check(vfs::mount_alias("/alias", "/") != 0xFF, "mount alias");
    }
    bool prior = !std::strcmp(mode, "prior-write");
    if (prior) {
        disks[0].failWrite = true;
        uint8_t sector[512] = {};
        check(block::write_sectors(first, 100, 1, sector) == block::BLOCK_ERR_IO, "write fails");
        disks[0].failWrite = false;
        check(block::write_error(first) == block::BLOCK_ERR_IO, "write error latched");
    } else if (!unsupported) {
        const char data[] = "controlled FAT write";
        check(vfs::write_file("/probe.cfg", data, sizeof(data)) == sizeof(data), "real FAT create");
        char readback[sizeof(data)] = {};
        check(vfs::read_file("/probe.cfg", readback, sizeof(readback)) == sizeof(data) &&
              !std::memcmp(data, readback, sizeof(data)), "real FAT readback");
        uint8_t handle = vfs::open("/probe.cfg", vfs::OPEN_READ);
        check(handle != 0xFF, "open read handle for flush contract");
        if (handle != 0xFF) {
            // Simulate a mounted backend without a VFS flush implementation.
            auto* mount = const_cast<vfs::MountPoint*>(vfs::get_mount_by_index(0));
            const auto type = mount->fsType;
            mount->fsType = vfs::FS_TYPE_EXT4;
            check(vfs::flush(handle) == vfs::VFS_ERR_NOT_SUPPORTED, "unsupported VFS flush fails");
            mount->fsType = type;
            check(vfs::close(handle) == vfs::VFS_OK, "close read handle");
        }
        if (multi) check(vfs::write_file("/second/probe.cfg", data, sizeof(data)) == sizeof(data),
                         "second volume write");
    }
    bool stale = !std::strcmp(mode, "stale");
    if (stale) { block::unregister_device(first); addDisk(0); }
    bool timeout = !std::strcmp(mode, "timeout");
    if (timeout) disks[0].failFlush = true;
    const unsigned secondFlushesBefore = disks[1].flushes;
    shutdown::Barrier barrier; Ops ops;
    check(barrier.request() && !barrier.request(), "repeated request coalesced");
    bool accepted = barrier.run(ops);
    bool expected = !(prior || stale || timeout || unsupported);
    check(accepted == expected, "barrier result");
    check(ops.stages.back() == (expected ? shutdown::Stage::Accepted : shutdown::Stage::Failed),
          "terminal marker");
    if (expected) {
        const std::vector<shutdown::Stage> order = {
            shutdown::Stage::Quiesced, shutdown::Stage::FilesystemsStarted,
            shutdown::Stage::FilesystemsComplete, shutdown::Stage::DevicesStarted,
            shutdown::Stage::DevicesComplete, shutdown::Stage::Accepted
        };
        check(ops.stages == order, "completion order");
    }
    auto count = ops.stages.size();
    check(barrier.run(ops) == expected && ops.stages.size() == count, "no automatic retry");
    const char data[] = "blocked";
    check(vfs::write_file("/probe.cfg", data, sizeof(data)) == vfs::VFS_ERR_BUSY &&
          vfs::open("/new.cfg", vfs::OPEN_WRITE | vfs::OPEN_CREATE) == 0xFF,
          "new mutations refused");
    uint8_t sector[512] = {};
    check(block::write_sectors(first, 100, 1, sector) == block::BLOCK_ERR_NOT_READY,
          "direct block writes refused");
    if (multi) check(disks[1].flushes == secondFlushesBefore + 1, "second device flushed once");
    if (prior) check(disks[0].flushes == 0, "prior write failure prevents flush");
    if (timeout) check(disks[0].flushes == 2, "one file flush and one shutdown attempt");
    std::cout << mode << " shutdown checks: " << checks-failures << "/" << checks << "\n";
    return failures != 0;
}

#pragma once

#include "kernel/types.h"

namespace guideXOS {
struct BootInfo;
}

namespace kernel {
namespace memory {
namespace address_space {

// Generic owner categories. VM-region pages and page-table pages share one
// allocator and are accounted separately; there is no second frame pool.
enum class FrameOwner : uint8_t {
    VmRegion = 1,
    PageTable = 2,
    Kernel = 3
};

enum class FrameReleaseReason : uint8_t {
    Decommit = 1,
    Release = 2,
    Other = 3
};

struct FrameAccounting {
    // Frame capacity is derived from the usable UEFI descriptors, not from a
    // fixed pool constant.  Metadata is packed one byte per enrolled frame.
    uint64_t totalKnownFrames;
    uint64_t discoveredUsableFrames;
    uint64_t metadataFrames;
    uint64_t usableRangeCount;
    uint64_t highestPhysicalAddress;
    uint64_t freeFrames;
    uint64_t allocatedFrames;
    uint64_t regionOwnedFrames;
    uint64_t pageTableFrames;
    uint64_t kernelOwnedFrames;
    // Leaf mappings installed through this address-space API. A committed
    // NoAccess page still owns a non-present PTE, so this counts mapping
    // ownership rather than only translations currently usable by the CPU.
    uint64_t mappingCount;
    uint64_t framesReleasedByDecommit;
    uint64_t framesReleasedByRelease;
    uint64_t tlbInvalidations;
};

struct MappingInfo {
    bool hasEntry;
    bool present;
    uint64_t physicalAddress;
    uint64_t flags;
};

// The current kernel has one address space. Keeping the owner explicit in
// reservation metadata makes the ownership hierarchy extensible without
// pretending that process isolation already exists.
struct AddressSpace {
    uint64_t identity;
    bool alive;
};

bool initialize(const guideXOS::BootInfo* bootInfo);
bool isInitialized();
AddressSpace* current();

// Claims the bootloader-loaded kernel image in the same frame ledger used by
// VM and page-table allocations.  The claim is idempotent and prevents a
// production application mapping from recycling the live kernel/boot stack.
bool reserveCurrentKernelImage();

uint64_t allocateFrame(FrameOwner owner);
bool releaseFrame(uint64_t physicalAddress, FrameOwner owner,
                  FrameReleaseReason reason);
bool zeroFrame(uint64_t physicalAddress);

// Allocation-free diagnostics used by bounded physical-frame proofs.  The
// invalid sentinel is deliberately distinct from every valid frame index.
uint64_t frameIndexForPhysical(uint64_t physicalAddress);

// The kernel virtual range whose leaf PTEs address_space rewrites to reach
// physical frames.  Nothing else may be placed on, or depend on, these pages.
uintptr_t physicalAccessWindowBase();
uint64_t physicalAccessWindowBytes();

bool mapPage(AddressSpace* owner, uintptr_t virtualAddress,
             uint64_t physicalAddress, uint64_t flags);
bool unmapPage(AddressSpace* owner, uintptr_t virtualAddress,
               MappingInfo* removed);
bool queryPage(AddressSpace* owner, uintptr_t virtualAddress,
               MappingInfo* mapping);
bool updatePageFlags(AddressSpace* owner, uintptr_t virtualAddress,
                     uint64_t flags);
bool rangeHasPresentMapping(AddressSpace* owner, uintptr_t base,
                            uint64_t pageCount);

void invalidateTlb(uintptr_t virtualAddress);
FrameAccounting accounting();

// Test-only policy controls make bounded exhaustion deterministic without
// draining the whole machine's memory.
void setVmRegionFrameLimitForTests(uint64_t additionalFrames);
void clearVmRegionFrameLimitForTests();

// The narrow teardown primitive used by the VM smoke. The VM layer releases
// owned reservations before invalidating this address-space owner.
void destroyCurrent();

} // namespace address_space
} // namespace memory
} // namespace kernel

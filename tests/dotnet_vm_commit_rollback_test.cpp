// DOTNET_RECOVERY3-R3A2 hosted test for the bare-metal true-reservation
// backend (runtime/memory/guidexos_virtual_memory_region_baremetal.cpp).
//
// The real backend source is compiled with the NativeAOT production profile
// (kMaxRegionPages = 32768) against a fake address_space: a bounded frame
// pool and a page table held in a map, with failure injection for frame
// allocation, page mapping and PTE flag updates.
//
// It proves that commit() and protect() keep their per-page bookkeeping in
// PageRecord rather than in per-call stack arrays: every success and every
// rollback leaves metadata and the fake page table in agreement (query()
// cross-checks them page by page), frames are neither leaked nor double
// released, and a failed call leaves no mark that a later call could act on.
// The stack-frame bound itself is checked by compiling the backend with
// -Wframe-larger-than (scripts/test-dotnet-vm-commit-stack.ps1).
//
// Hosted only: nothing here is hardware-enforced protection.

#include <cstdio>
#include <cstdint>
#include <map>
#include <set>

#include "runtime/memory/guidexos_virtual_memory_region.h"
#include "kernel/address_space.h"

namespace as = kernel::memory::address_space;
namespace vm = gxos::runtime::virtual_memory;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool condition, const char* label) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", label);
    }
}

constexpr uint64_t kPage = 4096;
constexpr uint64_t kFrameBase = 0x40000000ull;
constexpr uint64_t kFrameCount = 256;
constexpr uint64_t kPresent = 1ull << 0;

struct Fake {
    as::AddressSpace space{7, true};
    std::set<uint64_t> freeFrames;
    std::set<uint64_t> vmFrames;
    std::map<uintptr_t, as::MappingInfo> table;
    uint64_t releasedTwice = 0;
    uint64_t releasedUnowned = 0;
    uint64_t zeroed = 0;
    // Failure injection: the Nth call from now (1-based) fails; 0 = never.
    uint64_t failAllocateAt = 0;
    uint64_t failMapAt = 0;
    uint64_t failFlagsAt = 0;
    uint64_t allocateCalls = 0;
    uint64_t mapCalls = 0;
    uint64_t flagCalls = 0;
} g;

void resetFake() {
    g.freeFrames.clear();
    for (uint64_t i = 0; i < kFrameCount; ++i) g.freeFrames.insert(kFrameBase + i * kPage);
    g.vmFrames.clear();
    g.table.clear();
    g.releasedTwice = g.releasedUnowned = g.zeroed = 0;
    g.failAllocateAt = g.failMapAt = g.failFlagsAt = 0;
    g.allocateCalls = g.mapCalls = g.flagCalls = 0;
}

bool injected(uint64_t& at, uint64_t& calls) {
    ++calls;
    if (at != 0 && calls == at) {
        at = 0;
        return true;
    }
    return false;
}

} // namespace

namespace kernel {
namespace memory {
namespace address_space {

AddressSpace* current() { return g.space.alive ? &g.space : nullptr; }
void destroyCurrent() { g.space.alive = false; }

uint64_t allocateFrame(FrameOwner owner) {
    if (owner != FrameOwner::VmRegion) return 0;
    if (injected(g.failAllocateAt, g.allocateCalls) || g.freeFrames.empty()) return 0;
    const uint64_t frame = *g.freeFrames.begin();
    g.freeFrames.erase(g.freeFrames.begin());
    g.vmFrames.insert(frame);
    return frame;
}

bool releaseFrame(uint64_t physicalAddress, FrameOwner owner, FrameReleaseReason) {
    if (owner != FrameOwner::VmRegion || g.vmFrames.count(physicalAddress) == 0) {
        if (g.freeFrames.count(physicalAddress) != 0) ++g.releasedTwice;
        else ++g.releasedUnowned;
        return false;
    }
    g.vmFrames.erase(physicalAddress);
    g.freeFrames.insert(physicalAddress);
    return true;
}

bool zeroFrame(uint64_t physicalAddress) {
    ++g.zeroed;
    return physicalAddress >= kFrameBase && physicalAddress < kFrameBase + kFrameCount * kPage;
}

bool mapPage(AddressSpace* owner, uintptr_t virtualAddress, uint64_t physicalAddress,
             uint64_t flags) {
    if (owner != &g.space || injected(g.failMapAt, g.mapCalls)) return false;
    if (g.table.count(virtualAddress) != 0) return false;
    g.table[virtualAddress] = MappingInfo{true, (flags & kPresent) != 0, physicalAddress, flags};
    return true;
}

bool unmapPage(AddressSpace* owner, uintptr_t virtualAddress, MappingInfo* removed) {
    if (owner != &g.space) return false;
    auto it = g.table.find(virtualAddress);
    if (it == g.table.end()) return false;
    if (removed != nullptr) *removed = it->second;
    g.table.erase(it);
    return true;
}

bool queryPage(AddressSpace* owner, uintptr_t virtualAddress, MappingInfo* mapping) {
    if (owner != &g.space) return false;
    auto it = g.table.find(virtualAddress);
    if (it == g.table.end()) return false;
    if (mapping != nullptr) *mapping = it->second;
    return true;
}

bool updatePageFlags(AddressSpace* owner, uintptr_t virtualAddress, uint64_t flags) {
    if (owner != &g.space || injected(g.failFlagsAt, g.flagCalls)) return false;
    auto it = g.table.find(virtualAddress);
    if (it == g.table.end()) return false;
    it->second.flags = flags;
    it->second.present = (flags & kPresent) != 0;
    return true;
}

bool rangeHasPresentMapping(AddressSpace* owner, uintptr_t base, uint64_t pageCount) {
    if (owner != &g.space) return false;
    for (uint64_t i = 0; i < pageCount; ++i) {
        if (g.table.count(base + i * kPage) != 0) return true;
    }
    return false;
}

FrameAccounting accounting() {
    FrameAccounting result{};
    result.totalKnownFrames = kFrameCount;
    result.freeFrames = g.freeFrames.size();
    result.allocatedFrames = g.vmFrames.size();
    result.regionOwnedFrames = g.vmFrames.size();
    result.mappingCount = g.table.size();
    return result;
}

} // namespace address_space
} // namespace memory
} // namespace kernel

namespace {

using vm::MemoryProtection;
using vm::VmResult;

// Every page of the region agrees with the fake page table (query() returns
// HostFailure on any disagreement) and has the expected commit/protection.
bool regionMatches(vm::VirtualMemoryRegion& region, uint64_t pages,
                   const bool* committed, const MemoryProtection* protection) {
    for (uint64_t i = 0; i < pages; ++i) {
        vm::VirtualMemoryInfo info{};
        const auto* address = static_cast<const unsigned char*>(region.base) + i * kPage;
        if (vm::query(address, &info) != VmResult::Ok) return false;
        if (info.committed != committed[i]) return false;
        if (committed[i] && info.protection != protection[i]) return false;
    }
    return true;
}

bool framesBalanced(uint64_t committedPages) {
    return g.vmFrames.size() == committedPages && g.table.size() == committedPages &&
        g.freeFrames.size() + g.vmFrames.size() == kFrameCount &&
        g.releasedTwice == 0 && g.releasedUnowned == 0;
}

void fill(bool* committed, MemoryProtection* protection, uint64_t from, uint64_t to,
          bool value, MemoryProtection p) {
    for (uint64_t i = from; i < to; ++i) {
        committed[i] = value;
        protection[i] = p;
    }
}

constexpr uint64_t kPages = 32;

} // namespace

int main() {
    resetFake();
    bool committed[kPages] = {};
    MemoryProtection protection[kPages] = {};
    const auto RW = MemoryProtection::ReadWrite;
    const auto RO = MemoryProtection::ReadOnly;
    const auto NA = MemoryProtection::NoAccess;

    vm::VirtualMemoryRegion region;
    check(vm::reserve(kPages * kPage, kPage, nullptr, &region) == VmResult::Ok, "reserve 32 pages");
    check(region.base != nullptr, "reserve returns a base");
    check(regionMatches(region, kPages, committed, protection), "fresh reservation: nothing committed");

    // 1. Plain commit.
    check(vm::commit(region, 0, 8 * kPage, RW) == VmResult::Ok, "commit pages 0-7 RW");
    fill(committed, protection, 0, 8, true, RW);
    check(region.committedSize == 8 * kPage, "committedSize after first commit");
    check(regionMatches(region, kPages, committed, protection), "metadata agrees after first commit");
    check(framesBalanced(8), "8 frames owned and mapped");

    // 2. Overlapping commit: 4 existing pages change protection, 4 are new.
    check(vm::commit(region, 4 * kPage, 8 * kPage, RO) == VmResult::Ok, "commit pages 4-11 RO");
    fill(committed, protection, 4, 12, true, RO);
    check(region.committedSize == 12 * kPage, "committedSize after overlapping commit");
    check(regionMatches(region, kPages, committed, protection), "metadata agrees after overlapping commit");
    check(framesBalanced(12), "12 frames owned and mapped");

    // 3. Frame exhaustion in the middle of new pages: everything this call
    // mapped is undone, earlier pages are untouched.
    g.allocateCalls = 0;
    g.failAllocateAt = 5;
    check(vm::commit(region, 12 * kPage, 8 * kPage, RW) == VmResult::OutOfMemory,
          "commit fails on the 5th frame allocation");
    check(region.committedSize == 12 * kPage, "committedSize unchanged after exhaustion");
    check(regionMatches(region, kPages, committed, protection), "metadata agrees after exhaustion rollback");
    check(framesBalanced(12), "exhaustion rollback releases the 4 tentative frames");

    // 4. Page-map failure.
    g.mapCalls = 0;
    g.failMapAt = 3;
    check(vm::commit(region, 12 * kPage, 8 * kPage, RW) == VmResult::HostFailure,
          "commit fails on the 3rd page mapping");
    check(regionMatches(region, kPages, committed, protection), "metadata agrees after map-failure rollback");
    check(framesBalanced(12), "map-failure rollback releases its frames");

    // 5. Protection-update failure after new pages were mapped: changed
    // pages get their old flags back and the new pages are rolled back.
    g.flagCalls = 0;
    g.failFlagsAt = 3;
    check(vm::commit(region, 8 * kPage, 8 * kPage, RW) == VmResult::HostFailure,
          "commit fails on the 3rd protection update");
    check(regionMatches(region, kPages, committed, protection),
          "protection rollback restores flags and drops new pages");
    check(framesBalanced(12), "protection rollback releases the new frames");

    // 6. The same range now succeeds; no stale mark from steps 3-5 makes a
    // page committed or changes its protection.
    check(vm::commit(region, 8 * kPage, 8 * kPage, RW) == VmResult::Ok, "retry commit pages 8-15 RW");
    fill(committed, protection, 8, 16, true, RW);
    check(region.committedSize == 16 * kPage, "committedSize after retry");
    check(regionMatches(region, kPages, committed, protection), "metadata agrees after retry");
    check(framesBalanced(16), "16 frames owned and mapped");

    // 7. A commit that touches only uncommitted pages beside earlier failed
    // ranges marks exactly its own pages.
    check(vm::commit(region, 20 * kPage, 2 * kPage, NA) == VmResult::Ok, "commit pages 20-21 NoAccess");
    fill(committed, protection, 20, 22, true, NA);
    check(regionMatches(region, kPages, committed, protection), "only pages 20-21 added");
    check(framesBalanced(18), "18 frames owned and mapped");

    // 8. protect(): failure restores, success applies.
    g.flagCalls = 0;
    g.failFlagsAt = 4;
    check(vm::protect(region, 0, 8 * kPage, NA) == VmResult::HostFailure, "protect fails on 4th update");
    check(regionMatches(region, kPages, committed, protection), "protect failure restores every page");
    check(vm::protect(region, 2 * kPage, 4 * kPage, RO) == VmResult::Ok, "protect pages 2-5 RO");
    fill(committed, protection, 2, 6, true, RO);
    check(regionMatches(region, kPages, committed, protection), "protect success applies to its range only");
    check(vm::protect(region, 14 * kPage, 4 * kPage, RO) == VmResult::NotCommitted,
          "protect over uncommitted pages is refused");
    check(regionMatches(region, kPages, committed, protection), "refused protect changes nothing");

    // 9. A commit whose protection pass changes nothing still leaves no mark:
    // decommit then recommit of the same pages yields exact counts.
    check(vm::decommit(region, 0, 4 * kPage) == VmResult::Ok, "decommit pages 0-3");
    fill(committed, protection, 0, 4, false, NA);
    check(regionMatches(region, kPages, committed, protection), "decommit removes exactly pages 0-3");
    check(framesBalanced(14), "decommit releases 4 frames");
    check(vm::commit(region, 0, 6 * kPage, RO) == VmResult::Ok, "recommit pages 0-5 RO");
    fill(committed, protection, 0, 6, true, RO);
    check(regionMatches(region, kPages, committed, protection), "recommit marks exactly pages 0-3 new");
    check(framesBalanced(18), "18 frames after recommit");

    // 10. Release returns every frame.
    check(vm::release(region) == VmResult::Ok, "release region");
    check(g.vmFrames.empty() && g.table.empty() && g.freeFrames.size() == kFrameCount,
          "release returns every frame and mapping");
    check(g.releasedTwice == 0 && g.releasedUnowned == 0, "no frame released twice or unowned");

    std::printf("DOTNET_VM_COMMIT_ROLLBACK checks=%d failures=%d\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}

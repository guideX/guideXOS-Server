#pragma once
#include <stdint.h>

namespace kernel {
namespace vtd_image {
// Offline legacy-mode table construction. This class cannot install tables,
// invalidate hardware caches, authorize DMA, or prove platform ownership.
static const uint64_t Page = 4096;
static const unsigned Slots = 16;
static const unsigned TablePages = 5 + Slots;
static const uint64_t IovaBase = 0x10000000ULL;
static const uint64_t SlotBytes = 0x200000ULL;
enum class Access : uint8_t { Read = 1, Write = 2, ReadWrite = 3 };
struct Caps {
    uint8_t hostBits;
    uint8_t guestBits;
    bool fourLevels;
    uint32_t domainCount;
    bool legacy;
};
struct Entry { uint64_t low; uint64_t high; };
using Owns = bool (*)(void*, uint64_t, uint64_t);

inline bool physical_span(uint64_t base, uint64_t bytes, uint8_t bits)
{
    if (bits < 12 || bits > 52 || !bytes || (base & (Page - 1))) return false;
    const uint64_t limit = 1ULL << bits;
    return base < limit && bytes <= limit - base;
}
inline bool root_entry(uint64_t context, uint8_t bits, Entry& out)
{
    if (!physical_span(context, Page, bits)) return false;
    out = {context | 1ULL, 0};
    return true;
}
inline bool context_entry(uint64_t second, uint16_t did, const Caps& caps, Entry& out)
{
    if (!caps.legacy || !caps.fourLevels || caps.guestBits < 48 ||
        !did || did >= caps.domainCount || !physical_span(second, Page, caps.hostBits))
        return false;
    out = {second | 1ULL, (uint64_t(did) << 8) | 2ULL};
    return true;
}
inline bool page_entry(uint64_t physical, Access access, uint8_t bits, uint64_t& out)
{
    const unsigned flags = static_cast<unsigned>(access);
    if (flags < 1 || flags > 3 || !physical_span(physical, Page, bits)) return false;
    out = physical | flags;
    return true;
}

struct Mapping {
    uint64_t physical, iova, bytes;
    Access access;
    bool active;
};

// Caller supplies dedicated, contiguous, owned storage. The ownership callback
// must validate the entire span, including exclusion of reserved memory.
// Images are offline only. Slots are never reused during this image lifetime.
class Builder {
    uint64_t (*pages_)[512] = nullptr;
    uint64_t base_ = 0;
    Caps caps_{};
    Owns owns_ = nullptr;
    void* owner_ = nullptr;
    Mapping maps_[Slots]{};
    unsigned next_ = 0;
public:
    Builder() = default;
    Builder(const Builder&) = delete;
    Builder& operator=(const Builder&) = delete;
    // Slots are never reused while the image may have been visible to hardware.
    uint64_t next_iova() const {
        return pages_ && next_ < Slots ? IovaBase + next_ * SlotBytes : 0;
    }
    bool initialize(uint64_t (*pages)[512], uint64_t physical, const Caps& caps,
                    uint8_t bus, uint8_t devfn, uint16_t did, Owns owns, void* owner)
    {
        Entry root{}, context{};
        if (pages_ || !pages || (reinterpret_cast<uintptr_t>(pages) & (Page - 1)) ||
            !physical_span(physical, TablePages * Page, caps.hostBits) ||
            !owns || !owns(owner, physical, TablePages * Page) ||
            !root_entry(physical + Page, caps.hostBits, root) ||
            !context_entry(physical + 2 * Page, did, caps, context)) return false;
        pages_ = pages; base_ = physical; caps_ = caps; owns_ = owns; owner_ = owner;
        for (unsigned p = 0; p < TablePages; ++p)
            for (unsigned i = 0; i < 512; ++i) pages_[p][i] = 0;
        pages_[0][2 * bus] = root.low;
        pages_[1][2 * devfn] = context.low;
        pages_[1][2 * devfn + 1] = context.high;
        pages_[2][0] = (physical + 3 * Page) | 3;
        pages_[3][0] = (physical + 4 * Page) | 3;
        return true;
    }
    bool map(uint64_t physical, uint64_t bytes, Access access, Mapping& out)
    {
        out = {};
        if (!pages_ || next_ >= Slots || !bytes || bytes > SlotBytes ||
            (bytes & (Page - 1)) || !physical_span(physical, bytes, caps_.hostBits) ||
            !owns_(owner_, physical, bytes)) return false;
        uint64_t encoded;
        if (!page_entry(physical, access, caps_.hostBits, encoded)) return false;
        const uint64_t end = physical + bytes;
        if (physical < base_ + TablePages * Page && base_ < end) return false;
        for (unsigned i = 0; i < next_; ++i)
            if (maps_[i].active && physical < maps_[i].physical + maps_[i].bytes &&
                maps_[i].physical < end) return false;
        const unsigned slot = next_;
        const uint64_t iova = IovaBase + slot * SlotBytes;
        const unsigned pd = unsigned((iova >> 21) & 511);
        for (unsigned i = 0; i < bytes / Page; ++i)
            pages_[5 + slot][i] = (physical + i * Page) | static_cast<unsigned>(access);
        pages_[4][pd] = (base_ + (5 + slot) * Page) | 3;
        maps_[slot] = {physical, iova, bytes, access, true};
        out = maps_[slot];
        ++next_;
        return true;
    }
    bool revoke(uint64_t iova)
    {
        if (!pages_) return false;
        for (unsigned s = 0; s < next_; ++s) {
            if (!maps_[s].active || maps_[s].iova != iova) continue;
            pages_[4][(iova >> 21) & 511] = 0;
            for (unsigned i = 0; i < 512; ++i) pages_[5 + s][i] = 0;
            maps_[s].active = false;
            return true;
        }
        return false;
    }
    void discard()
    {
        if (pages_)
            for (unsigned p = 0; p < TablePages; ++p)
                for (unsigned i = 0; i < 512; ++i) pages_[p][i] = 0;
        pages_ = nullptr; base_ = 0; caps_ = {}; owns_ = nullptr; owner_ = nullptr;
        next_ = 0;
        for (unsigned i = 0; i < Slots; ++i) maps_[i] = {};
    }
    // Software walk of the image, useful for independent permission tests.
    bool inspect(uint64_t iova, Access access, uint64_t& physical) const
    {
        if (!pages_ || iova < IovaBase || iova >= IovaBase + Slots * SlotBytes)
            return false;
        const unsigned s = unsigned((iova - IovaBase) / SlotBytes);
        const unsigned pd = unsigned((iova >> 21) & 511);
        const unsigned pt = unsigned((iova >> 12) & 511);
        if (!(pages_[4][pd] & 1)) return false;
        const uint64_t pte = pages_[5 + s][pt];
        const unsigned flags = static_cast<unsigned>(access);
        if (flags < 1 || flags > 3 || (pte & flags) != flags) return false;
        physical = (pte & ~0xFFFULL) | (iova & 0xFFF);
        return true;
    }
};
}
}

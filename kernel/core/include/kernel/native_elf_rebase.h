#ifndef KERNEL_NATIVE_ELF_REBASE_H
#define KERNEL_NATIVE_ELF_REBASE_H

// Static ET_EXEC rebase for Native ELF images (freestanding; shared by the
// kernel loader and tests/native_elf_rebase_test.cpp).
//
// The production package has no relocation table. Its small-model x86-64
// code uses three forms of absolute address: aligned data pointers, movabs
// imm64 values and SIB disp32 fields. The loader rebases those by scanning
// bytes, not decoded instructions.
//
// CPU7D4: a scan never reads bytes that an earlier rebase in the same image
// already wrote. Before CPU7D4 a rewritten imm64/disp32 could be re-read by
// the next offsets as prefix/opcode/ModRM/SIB bytes, so whether a following
// instruction (for example a CALL rel32) was also rewritten depended on the
// load address. With the rule below the rewritten positions are a function of
// the file bytes alone, which is what the build-time stack gate
// (scripts/native-elf-stack-inspector.cs) models and checks.

#include <stdint.h>

namespace kernel {
namespace native_elf {
namespace rebase {

struct Ranges {
    uint64_t minimum;
    uint64_t maximum;
    uint64_t executableMinimum;
    uint64_t executableMaximum;
    uint64_t writableMinimum;
    uint64_t writableMaximum;
    uint64_t readOnlyMinimum;
    uint64_t readOnlyMaximum;
};

struct Stats {
    uint64_t movabs;
    uint64_t disp32;
    uint64_t writableWords;
    uint64_t readOnlyWords;
    uint64_t skippedRewritten;
    uint64_t refused;
};

// Optional observer: one call per rewritten field, offset relative to the
// image start. pass 1 = movabs imm64, 2 = disp32, 3 = writable word,
// 4 = read-only word.
typedef void (*RecordFn)(void* context, uint64_t offset, uint32_t width, uint32_t pass);

inline uint32_t read_u32(const uint8_t* b) {
    return static_cast<uint32_t>(b[0]) | (static_cast<uint32_t>(b[1]) << 8) |
        (static_cast<uint32_t>(b[2]) << 16) | (static_cast<uint32_t>(b[3]) << 24);
}

inline uint64_t read_u64(const uint8_t* b) {
    return static_cast<uint64_t>(read_u32(b)) | (static_cast<uint64_t>(read_u32(b + 4)) << 32);
}

inline void write_u32(uint8_t* b, uint32_t v) {
    for (uint32_t i = 0; i < 4u; ++i) b[i] = static_cast<uint8_t>(v >> (8u * i));
}

inline void write_u64(uint8_t* b, uint64_t v) {
    for (uint32_t i = 0; i < 8u; ++i) b[i] = static_cast<uint8_t>(v >> (8u * i));
}

inline bool opcode_has_modrm(uint8_t opcode) {
    switch (opcode) {
        case 0x00u: case 0x01u: case 0x02u: case 0x03u:
        case 0x08u: case 0x09u: case 0x0Au: case 0x0Bu:
        case 0x10u: case 0x11u: case 0x12u: case 0x13u:
        case 0x18u: case 0x19u: case 0x1Au: case 0x1Bu:
        case 0x20u: case 0x21u: case 0x22u: case 0x23u:
        case 0x28u: case 0x29u: case 0x2Au: case 0x2Bu:
        case 0x30u: case 0x31u: case 0x32u: case 0x33u:
        case 0x38u: case 0x39u: case 0x3Au: case 0x3Bu:
        case 0x62u: case 0x63u: case 0x69u: case 0x6Bu:
        case 0x80u: case 0x81u: case 0x82u: case 0x83u:
        case 0x84u: case 0x85u: case 0x86u: case 0x87u:
        case 0x88u: case 0x89u: case 0x8Au: case 0x8Bu:
        case 0x8Cu: case 0x8Du: case 0x8Eu: case 0x8Fu:
        case 0xC0u: case 0xC1u: case 0xC6u: case 0xC7u:
        case 0xD0u: case 0xD1u: case 0xD2u: case 0xD3u:
        case 0xD8u: case 0xD9u: case 0xDAu: case 0xDBu:
        case 0xDCu: case 0xDDu: case 0xDEu: case 0xDFu:
        case 0xF6u: case 0xF7u: case 0xFEu: case 0xFFu:
            return true;
        default:
            return false;
    }
}

inline bool two_byte_opcode_has_modrm(uint8_t opcode) {
    if ((opcode >= 0x10u && opcode <= 0x17u) ||
        (opcode >= 0x28u && opcode <= 0x2Fu) ||
        (opcode >= 0x40u && opcode <= 0x4Fu) ||
        (opcode >= 0x50u && opcode <= 0x6Fu) ||
        (opcode >= 0x70u && opcode <= 0x7Fu) ||
        (opcode >= 0x90u && opcode <= 0x9Fu)) return true;
    switch (opcode) {
        case 0xA3u: case 0xA4u: case 0xA5u: case 0xABu: case 0xAFu:
        case 0xB0u: case 0xB1u: case 0xB3u: case 0xB6u: case 0xB7u:
        case 0xBAu: case 0xBBu: case 0xBCu: case 0xBDu: case 0xBEu: case 0xBFu:
        case 0xC0u: case 0xC1u: case 0xC7u:
        case 0xD0u: case 0xD1u: case 0xD2u: case 0xD3u:
        case 0xE6u: case 0xE7u:
            return true;
        default:
            return false;
    }
}

// A mod=00, r/m=100 ModRM selects a SIB byte; base=101 means the following
// disp32 is absolute (index none, 0x25, or an indexed jump-table form).
inline bool absolute_disp32_offset(const uint8_t* bytes, uint64_t offset, uint64_t end,
                                   uint64_t* displacementOffset) {
    uint64_t cursor = offset;
    uint32_t prefixCount = 0;
    while (cursor < end && prefixCount < 6u) {
        const uint8_t prefix = bytes[cursor];
        if (prefix == 0xF0u || prefix == 0xF2u || prefix == 0xF3u ||
            prefix == 0x2Eu || prefix == 0x36u || prefix == 0x3Eu ||
            prefix == 0x26u || prefix == 0x64u || prefix == 0x65u ||
            prefix == 0x66u || prefix == 0x67u ||
            (prefix >= 0x40u && prefix <= 0x4Fu)) {
            ++cursor;
            ++prefixCount;
            continue;
        }
        break;
    }
    if (cursor >= end) return false;

    const uint8_t opcode = bytes[cursor++];
    if (opcode == 0x0Fu) {
        if (cursor >= end) return false;
        const uint8_t extended = bytes[cursor++];
        if (extended == 0x38u || extended == 0x3Au) {
            if (cursor >= end) return false;
            ++cursor;
        } else if (!two_byte_opcode_has_modrm(extended)) {
            return false;
        }
    } else if (!opcode_has_modrm(opcode)) {
        return false;
    }

    if (cursor + 6u > end) return false;
    const uint8_t modrm = bytes[cursor];
    if ((modrm & 0xC7u) != 0x04u || (bytes[cursor + 1u] & 0x07u) != 0x05u) return false;
    *displacementOffset = cursor + 2u;
    return true;
}

// Bitmap over [base, base + bits) image offsets.
inline bool any_marked(const uint8_t* bitmap, uint64_t base, uint64_t begin, uint64_t end) {
    for (uint64_t o = begin; o < end; ++o) {
        const uint64_t bit = o - base;
        if (bitmap[bit >> 3] & (1u << (bit & 7u))) return true;
    }
    return false;
}

inline void mark(uint8_t* bitmap, uint64_t base, uint64_t begin, uint64_t end) {
    for (uint64_t o = begin; o < end; ++o) {
        const uint64_t bit = o - base;
        bitmap[bit >> 3] = static_cast<uint8_t>(bitmap[bit >> 3] | (1u << (bit & 7u)));
    }
}

inline uint64_t bitmap_bytes(const Ranges& r) {
    return (r.executableMaximum - r.executableMinimum + 7u) / 8u;
}

// image holds [minimum, maximum); delta = loaded base - minimum. rewritten is
// a zeroed bitmap of bitmap_bytes(r) bytes covering the executable span.
inline uint64_t rebase_static_absolute_words(uint8_t* image, const Ranges& r, uint64_t delta,
                                             uint8_t* rewritten, Stats* stats,
                                             RecordFn record = nullptr, void* context = nullptr) {
    Stats local = {};
    Stats& s = stats ? *stats : local;
    const uint64_t minimum = r.minimum;
    const uint64_t maximum = r.maximum;
    const uint64_t executableStart = r.executableMinimum - minimum;
    const uint64_t executableEnd = r.executableMaximum - minimum;
    uint64_t count = 0;

    // REX.W + MOV r64, imm64 (48..4F B8..BF imm64).
    for (uint64_t offset = executableStart; offset + 10u <= executableEnd; ++offset) {
        const uint8_t rex = image[offset];
        const uint8_t opcode = image[offset + 1u];
        if ((rex & 0xF8u) != 0x48u || opcode < 0xB8u || opcode > 0xBFu) continue;
        if (any_marked(rewritten, executableStart, offset, offset + 10u)) { ++s.skippedRewritten; continue; }
        const uint64_t value = read_u64(image + offset + 2u);
        if (value < minimum || value >= maximum) continue;
        write_u64(image + offset + 2u, value + delta);
        mark(rewritten, executableStart, offset + 2u, offset + 10u);
        if (record) record(context, offset + 2u, 8u, 1u);
        ++s.movabs;
        ++count;
    }

    // Absolute disp32 memory operands (no-base SIB).
    uint64_t lastDisplacementOffset = ~0ull;
    for (uint64_t offset = executableStart; offset < executableEnd; ++offset) {
        uint64_t displacementOffset = 0;
        if (!absolute_disp32_offset(image, offset, executableEnd, &displacementOffset)) continue;
        if (displacementOffset == lastDisplacementOffset) continue;
        if (any_marked(rewritten, executableStart, offset, displacementOffset + 4u)) { ++s.skippedRewritten; continue; }
        lastDisplacementOffset = displacementOffset;
        const uint64_t value = read_u32(image + displacementOffset);
        if (value < minimum || value >= maximum) continue;
        if (value + delta > 0xFFFFFFFFull) { ++s.refused; continue; }
        write_u32(image + displacementOffset, static_cast<uint32_t>(value + delta));
        mark(rewritten, executableStart, displacementOffset, displacementOffset + 4u);
        if (record) record(context, displacementOffset, 4u, 2u);
        ++s.disp32;
        ++count;
    }

    // Aligned static pointer tables in writable / read-only PT_LOAD data.
    if (r.writableMaximum > r.writableMinimum) {
        for (uint64_t offset = r.writableMinimum - minimum; offset + 8u <= r.writableMaximum - minimum; offset += 8u) {
            const uint64_t value = read_u64(image + offset);
            if (value < minimum || value >= maximum) continue;
            write_u64(image + offset, value + delta);
            if (record) record(context, offset, 8u, 3u);
            ++s.writableWords;
            ++count;
        }
    }
    if (r.readOnlyMaximum > r.readOnlyMinimum) {
        for (uint64_t offset = r.readOnlyMinimum - minimum; offset + 8u <= r.readOnlyMaximum - minimum; offset += 8u) {
            const uint64_t value = read_u64(image + offset);
            if (value < minimum || value >= maximum) continue;
            write_u64(image + offset, value + delta);
            if (record) record(context, offset, 8u, 4u);
            ++s.readOnlyWords;
            ++count;
        }
    }
    return count;
}

} // namespace rebase
} // namespace native_elf
} // namespace kernel

#endif // KERNEL_NATIVE_ELF_REBASE_H

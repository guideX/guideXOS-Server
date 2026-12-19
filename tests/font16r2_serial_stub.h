#ifndef FONT16R2_SERIAL_STUB_H
#define FONT16R2_SERIAL_STUB_H
#define KERNEL_SERIAL_DEBUG_H
#include "kernel/types.h"
namespace kernel { namespace serial {
inline void puts(const char*) {}
inline void putc(char) {}
inline void put_hex8(uint8_t) {}
inline void put_hex16(uint16_t) {}
inline void put_hex32(uint32_t) {}
inline void put_hex64(uint64_t) {}
} }
#endif

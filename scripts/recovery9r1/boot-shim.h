#include <stddef.h>
extern "C" inline void __halt() { __asm__ volatile("hlt"); }
extern "C" inline unsigned char __inbyte(unsigned short p) {
    unsigned char v; __asm__ volatile("inb %1,%0" : "=a"(v) : "Nd"(p)); return v;
}
extern "C" inline void __outbyte(unsigned short p, unsigned char v) {
    __asm__ volatile("outb %0,%1" :: "a"(v), "Nd"(p));
}

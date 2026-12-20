extern "C" unsigned long long __readcr0() { unsigned long long v; __asm__ volatile("mov %%cr0,%0" : "=r"(v)); return v; }
extern "C" unsigned long long __readcr3() { unsigned long long v; __asm__ volatile("mov %%cr3,%0" : "=r"(v)); return v; }
extern "C" unsigned long long __readcr4() { unsigned long long v; __asm__ volatile("mov %%cr4,%0" : "=r"(v)); return v; }
extern "C" unsigned long long __readmsr(unsigned long n) {
    unsigned int lo, hi; __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(n));
    return ((unsigned long long)hi << 32) | lo;
}
extern "C" unsigned long __indword(unsigned short p) {
    unsigned long v; __asm__ volatile("inl %1,%0" : "=a"(v) : "Nd"(p)); return v;
}
extern "C" void __outdword(unsigned short p, unsigned long v) {
    __asm__ volatile("outl %0,%1" :: "a"(v), "Nd"(p));
}

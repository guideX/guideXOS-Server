#include "../kernel/core/include/kernel/protected_elf_contract.h"
#include <cstdio>
#include <vector>
#include <fstream>
#include <cstring>
using namespace kernel::protected_elf;
static int failures=0, checks=0;
static void check(bool ok, const char* label) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s\n", label); }
}
static void put(std::vector<uint8_t>& b, size_t pos, uint64_t value, unsigned n) {
    for (unsigned i=0; i<n; ++i) b[pos+i]=uint8_t(value >> (8*i));
}
int main(int argc, char** argv) {
    if (argc!=2) return 2;
    std::ifstream f(argv[1],std::ios::binary);
    std::vector<uint8_t> image((std::istreambuf_iterator<char>(f)),{});
    LoadPlan p{};
    check(image.size()==kFileBytes, "fixture size");
    check(plan(image.data(),image.size(),&p)==Error::Ok, "valid ELF");
    check(p.entry==kCode && p.code.address==kCode && p.data.address==kData &&
          p.data.fileBytes==4 && p.data.memoryBytes>p.data.fileBytes, "fixed layout and BSS");
    auto reject=[&](size_t pos,uint64_t val,unsigned n,const char* label) {
        auto bad=image; put(bad,pos,val,n);
        LoadPlan q{}; check(plan(bad.data(),bad.size(),&q)!=Error::Ok &&
                            q.entry==0, label);
    };
    if (image.size()<176) return 1;
    for (size_t n=0;n<176;++n)
        check(plan(image.data(),n,&p)!=Error::Ok,"truncated header");
    reject(0,0,1,"magic"); reject(4,1,1,"class"); reject(5,2,1,"endianness");
    reject(16,3,2,"PIE"); reject(18,3,2,"architecture");
    reject(32,UINT64_MAX,8,"program table overflow");
    reject(54,55,2,"program header size"); reject(56,65535,2,"header count");
    reject(40,64,8,"section table unsupported");
    reject(64,2,4,"dynamic"); reject(64,3,4,"interpreter");
    reject(64,7,4,"TLS"); reject(64,0x6474e551,4,"GNU stack unsupported");
    reject(68,7,4,"RWX"); reject(68,4,4,"non-executable code");
    reject(120+4,5,4,"duplicate RX"); reject(120+4,7,4,"writable executable data");
    reject(64+8,UINT64_MAX,8,"file extent overflow");
    reject(64+32,UINT64_MAX,8,"file size overflow");
    reject(120+40,1,8,"filesz exceeds memsz");
    reject(120+40,4097,8,"page overflow");
    reject(120+16,kGuard,8,"guard collision");
    reject(120+16,kCode,8,"virtual overlap");
    reject(120+8,4096,8,"file overlap");
    reject(64+48,1,8,"alignment");
    reject(64+8,4097,8,"offset congruence");
    reject(24,kData,8,"entry in data"); reject(24,kCode+4096,8,"entry outside code");
    reject(24,UINT64_MAX,8,"noncanonical entry");
    uint8_t digest[32]; std::memcpy(digest,kDigest,32);
    check(identity_matches(kFileBytes,digest),"pinned identity");
    digest[0]^=1; check(!identity_matches(kFileBytes,digest),"digest mismatch");
    check(!identity_matches(kFileBytes-1,kDigest),"size mismatch");
    check(!identity_matches(kFileBytes,nullptr),"missing digest");
    std::printf("%d checks, %d failures\n",checks,failures);
    return failures ? 1 : 0;
}

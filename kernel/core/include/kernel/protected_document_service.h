#pragma once
#include <stdint.h>
#include <stddef.h>

namespace kernel { namespace protected_document {
// Only the kernel may construct grants. Names are canonical FAT 8.3 names.
static constexpr uint32_t MaxBytes=4096, Transfer=512, Slots=4;
static constexpr uint32_t Read=1, Write=2;
static constexpr int64_t Denied=-1, Io=-5, BadHandle=-9, BadAddress=-14,
    Busy=-16, Invalid=-22, Full=-28, TooMany=-24;
struct Owner { uint32_t id, generation, grants; };
struct Path { char value[24]; };

// This diagnostic grants access to one named user document. Reject all other
// spellings, including dot components, alternate separators and FAT aliases.
inline bool canonical_path(const char* p, size_t n, Path* out) {
    static const char name[]="/Documents/NOTE.TXT";
    if (!p || !out || n!=sizeof(name)-1) return false;
    for (size_t i=0;i<n;++i) if (p[i]!=name[i]) return false;
    for (size_t i=0;i<sizeof(name);++i) out->value[i]=name[i];
    return true;
}
inline bool same_owner(Owner a, Owner b) {
    return a.id && a.generation && a.id==b.id && a.generation==b.generation;
}
// Backend supplies read(path, offset, buffer, length) and replace(path, bytes,
// length). replace must report success only after its synchronization succeeds.
// Inputs here are kernel buffers. The syscall boundary must validate/copy user
// buffers before calling these methods.
template<class Backend> class Service {
    struct Slot {
        Owner owner{};
        uint64_t token=0;
        uint32_t mode=0, length=0;
        bool saving=false;
        Path path{};
        uint8_t bytes[MaxBytes]{};
    };
    Backend& io_;
    Slot slots_[Slots]{};
    uint64_t next_=1;
    Slot* find(Owner owner, uint64_t token, uint32_t mode) {
        if (!owner.id || !owner.generation || (owner.grants & mode)!=mode) return nullptr;
        for (auto& s:slots_) if (s.token==token && token && same_owner(s.owner,owner)
            && (s.mode & mode)==mode) return &s;
        return nullptr;
    }
    static void clear(Slot& s) {
        for (uint32_t i=0;i<s.length;++i) s.bytes[i]=0;
        s=Slot{};
    }
public:
    explicit Service(Backend& io):io_(io) {}
    int64_t open(Owner owner, const char* path, size_t n, uint32_t mode) {
        Path p{};
        if (!owner.id || !owner.generation || !mode || (mode & ~(Read|Write)) ||
            (owner.grants & mode)!=mode || !canonical_path(path,n,&p)) return Denied;
        if (next_>0x0000ffffffffffffull) return TooMany;
        uint32_t owned=0;
        for (auto& s:slots_) if (s.token && same_owner(s.owner,owner)) ++owned;
        if (owned>=2) return TooMany;
        for (auto& s:slots_) if (!s.token) {
            s.owner=owner; s.mode=mode; s.path=p;
            s.token=0x444f000000000000ull | next_++;
            return static_cast<int64_t>(s.token);
        }
        return TooMany;
    }
    int64_t read(Owner owner, uint64_t token, uint32_t offset, uint8_t* dst, uint32_t n) {
        Slot* s=find(owner,token,Read);
        if (!s) return BadHandle;
        if (!dst || !n || n>Transfer || offset>MaxBytes || n>MaxBytes-offset) return Invalid;
        int64_t r=io_.read(s->path.value,offset,dst,n);
        return r<0 || r>n ? Io : r;
    }
    int64_t begin(Owner owner, uint64_t token) {
        Slot* s=find(owner,token,Write);
        if (!s) return BadHandle;
        if (s->saving) return Busy;
        // Serialize writers for the same document, including across instances.
        for (auto& other:slots_) if (other.token && other.saving) return Busy;
        s->saving=true; s->length=0; return 0;
    }
    int64_t append(Owner owner, uint64_t token, const uint8_t* src, uint32_t n) {
        Slot* s=find(owner,token,Write);
        if (!s) return BadHandle;
        if (!s->saving || !src || !n || n>Transfer) return Invalid;
        if (n>MaxBytes-s->length) return Full;
        for (uint32_t i=0;i<n;++i) s->bytes[s->length+i]=src[i];
        s->length+=n; return n;
    }
    int64_t commit(Owner owner, uint64_t token) {
        Slot* s=find(owner,token,Write);
        if (!s) return BadHandle;
        if (!s->saving) return Invalid;
        const bool ok=io_.replace(s->path.value,s->bytes,s->length);
        for (uint32_t i=0;i<s->length;++i) s->bytes[i]=0;
        s->length=0; s->saving=false;
        return ok ? 0 : Io;
    }
    int64_t close(Owner owner, uint64_t token) {
        Slot* s=find(owner,token,0);
        if (!s) return BadHandle;
        clear(*s); return 0;
    }
    void close_owner(Owner owner) {
        for (auto& s:slots_) if (s.token && same_owner(s.owner,owner)) clear(s);
    }
    uint32_t owned_count(Owner owner) const {
        uint32_t n=0; for (const auto& s:slots_) if (s.token && same_owner(s.owner,owner)) ++n; return n;
    }
    uint32_t count() const {
        uint32_t n=0; for (const auto& s:slots_) if (s.token) ++n; return n;
    }
};
} }

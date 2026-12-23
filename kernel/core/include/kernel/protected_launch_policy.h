#pragma once
#include <stdint.h>
#include <stddef.h>

namespace kernel { namespace protected_launch {
// Kernel-owned policy. Capability bits are an ABI between the kernel modules.
static const uint32_t ResourceRead = 1u;
static const uint32_t DiagnosticWrite = 2u;
static const uint32_t WindowAccess = 4u;
static const uint32_t DocumentRead = 8u;
static const uint32_t DocumentWrite = 16u;
static const uint32_t KnownCapabilities = ResourceRead | DiagnosticWrite | WindowAccess | DocumentRead | DocumentWrite;
static const uint32_t KernelOwner = 1u;
struct Limits {
    uint32_t handles, transferBytes, outputBytes, codePages, dataPages, stackPages;
};
struct Manifest {
    char application[64];
    uint8_t imageDigest[32];
    uint32_t imageBytes, declarations;
    Limits limits;
};
struct Policy {
    Manifest manifest;
    uint32_t allowed;
};
struct Grant {
    uint32_t capabilities;
    Limits limits;
};
enum class Result { Ok, Identity, ManifestMismatch, UnknownCapability, Denied, LimitsExceeded };

inline bool same_id(const char* a, const char* b) {
    if (!a || !b) return false;
    for (unsigned i=0; i<64; ++i) {
        if (a[i]!=b[i]) return false;
        if (!a[i]) return i!=0;
    }
    return false;
}
inline bool same_digest(const uint8_t* a, const uint8_t* b) {
    uint8_t diff=0;
    for (unsigned i=0;i<32;++i) diff |= a[i]^b[i];
    return diff==0;
}
inline bool same_limits(const Limits& a, const Limits& b) {
    return a.handles==b.handles && a.transferBytes==b.transferBytes &&
        a.outputBytes==b.outputBytes && a.codePages==b.codePages &&
        a.dataPages==b.dataPages && a.stackPages==b.stackPages;
}
// The caller selects a kernel-owned policy by exact application ID and supplies
// the digest of the authenticated immutable image snapshot. No grant is inherited.
inline Result authorize(const Policy* policy, const Manifest* manifest,
                        const uint8_t* imageDigest, size_t imageBytes, Grant* grant) {
    if (!grant) return Result::Identity;
    *grant=Grant{};
    if (!policy || !manifest || !imageDigest ||
        !same_id(policy->manifest.application,manifest->application) ||
        imageBytes!=policy->manifest.imageBytes ||
        !same_digest(policy->manifest.imageDigest,imageDigest)) return Result::Identity;
    if ((manifest->declarations | policy->allowed) & ~KnownCapabilities)
        return Result::UnknownCapability;
    if (manifest->imageBytes!=policy->manifest.imageBytes ||
        !same_digest(manifest->imageDigest,policy->manifest.imageDigest) ||
        manifest->declarations!=policy->manifest.declarations ||
        !same_limits(manifest->limits,policy->manifest.limits)) return Result::ManifestMismatch;
    if (manifest->declarations & ~policy->allowed) return Result::Denied;
    const Limits& l=manifest->limits;
    if (!l.handles || l.handles>3 || !l.transferBytes || l.transferBytes>512 ||
        !l.outputBytes || l.outputBytes>128 || l.codePages!=1 ||
        (l.dataPages!=1 && !(l.dataPages==4 && same_id(manifest->application,"com.guidexos.notepad"))) || l.stackPages!=1) return Result::LimitsExceeded;
    grant->capabilities=manifest->declarations & policy->allowed;
    grant->limits=l;
    return Result::Ok;
}

struct ProcessId { uint32_t identity, generation; };
enum class State : uint8_t { Empty, Ready, Running, Exited, Faulted, Cancelled, Reaped };
struct Process {
    ProcessId id;
    uint32_t owner;
    char application[64];
    Grant grant;
    State state;
    uint32_t ownedHandles;
    uint64_t reason;
    bool cleanupComplete, cancelRequested;
};
inline bool same_process(ProcessId a, ProcessId b) {
    return a.identity && a.generation && a.identity==b.identity && a.generation==b.generation;
}
inline bool owned(const Process& p, ProcessId id, uint32_t owner) {
    return owner && p.owner==owner && same_process(p.id,id) && p.state!=State::Empty;
}
inline bool query(const Process& p, ProcessId id, uint32_t owner, Process* out) {
    if (!out || !owned(p,id,owner)) return false;
    *out=p; return true;
}
inline bool request_cancel(Process& p, ProcessId id, uint32_t owner) {
    if (!owned(p,id,owner) || p.cancelRequested ||
        (p.state!=State::Ready && p.state!=State::Running)) return false;
    p.cancelRequested=true; return true;
}
inline bool initialize(Process& p, ProcessId id, uint32_t owner,
                       const Manifest& m, const Grant& g) {
    if (p.state!=State::Empty || !id.identity || !id.generation || !owner ||
        !same_id(m.application,m.application)) return false;
    p=Process{}; p.id=id; p.owner=owner; p.grant=g; p.state=State::Ready;
    for (unsigned i=0;i<64;++i) p.application[i]=m.application[i];
    return true;
}
inline bool finish_cleanup(Process& p) {
    if (p.cleanupComplete) return p.state==State::Reaped && !p.ownedHandles;
    if (p.ownedHandles || (p.state!=State::Exited && p.state!=State::Faulted &&
        p.state!=State::Cancelled)) return false;
    p.state=State::Reaped; p.cleanupComplete=true; return true;
}
} }

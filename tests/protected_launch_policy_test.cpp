#include "../kernel/core/include/kernel/protected_launch_policy.h"
#include <cassert>
#include <cstdio>
using namespace kernel::protected_launch;

int main() {
    Policy p{};
    const char id[]="com.guidexos.manifestviewer";
    for (unsigned i=0;i<sizeof(id);++i) p.manifest.application[i]=id[i];
    for (unsigned i=0;i<32;++i) p.manifest.imageDigest[i]=uint8_t(i+1);
    p.manifest.imageBytes=8212;
    p.manifest.declarations=ResourceRead|DiagnosticWrite;
    p.manifest.limits={3,512,128,1,1,1};
    p.allowed=p.manifest.declarations;
    Grant g{};
    auto run=[&](const Manifest* m, const uint8_t* digest) {
        return authorize(&p,m,digest,8212,&g);
    };
    assert(run(&p.manifest,p.manifest.imageDigest)==Result::Ok);
    assert(g.capabilities==p.allowed && g.limits.handles==3);
    assert(run(nullptr,p.manifest.imageDigest)==Result::Identity && !g.capabilities);
    Manifest m=p.manifest;
    m.application[0]='x';
    assert(run(&m,p.manifest.imageDigest)==Result::Identity);
    m=p.manifest; m.imageDigest[0]^=1;
    assert(run(&m,p.manifest.imageDigest)==Result::ManifestMismatch);
    assert(run(&p.manifest,m.imageDigest)==Result::Identity);
    m=p.manifest; m.declarations|=0x80000000u;
    assert(run(&m,p.manifest.imageDigest)==Result::UnknownCapability);
    m=p.manifest; m.limits.handles=4;
    assert(run(&m,p.manifest.imageDigest)==Result::ManifestMismatch);
    p.allowed=ResourceRead;
    assert(run(&p.manifest,p.manifest.imageDigest)==Result::Denied && !g.capabilities);
    p.allowed=KnownCapabilities;
    p.manifest.limits.handles=4;
    assert(run(&p.manifest,p.manifest.imageDigest)==Result::LimitsExceeded);
    p.manifest.limits.handles=3;
    assert(run(&p.manifest,p.manifest.imageDigest)==Result::Ok);
    Process a{},b{},out{};
    ProcessId ai{7,1},bi{8,2},stale{7,2};
    assert(initialize(a,ai,KernelOwner,p.manifest,g));
    assert(initialize(b,bi,KernelOwner,p.manifest,g));
    assert(query(a,ai,KernelOwner,&out));
    assert(!query(a,ai,0,&out) && !query(a,stale,KernelOwner,&out));
    assert(!request_cancel(b,bi,0) && !request_cancel(b,ai,KernelOwner));
    assert(request_cancel(a,ai,KernelOwner) && !request_cancel(a,ai,KernelOwner));
    assert(!b.cancelRequested && b.grant.capabilities==g.capabilities);
    a.state=State::Cancelled; a.ownedHandles=1;
    assert(!finish_cleanup(a)); a.ownedHandles=0;
    assert(finish_cleanup(a) && finish_cleanup(a));
    assert(!request_cancel(a,ai,KernelOwner));
    b.state=State::Faulted; b.reason=14;
    assert(finish_cleanup(b) && b.reason==14);
    std::puts("S22R41 policy and lifecycle contract PASS");
}

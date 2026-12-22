#include "kernel/ahci_observation.h"
#include "ahci_handoff_model.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>
using namespace kernel::ahci_observation;
static unsigned checks, failures;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("FAIL line %d: %s\n",__LINE__,#x); } } while (0)
struct Fixture {
    uint32_t regs[0x1100/4]{};
    unsigned reads=0, forbidden=0;
    bool mutate=false;
    bool read32(uint32_t offset, uint32_t& value) {
        ++reads;
        if (offset >= sizeof(regs) || (offset & 3)) { ++forbidden; return false; }
        bool global=offset==0 || offset==4 || offset==0xc || offset==0x10 ||
            offset==0x24 || offset==0x28;
        unsigned p=offset >= 0x100 ? (offset-0x100)%0x80 : 0xff;
        bool port=p==0 || p==4 || p==8 || p==12 || p==16 || p==20 || p==24 ||
            p==32 || p==40 || p==44 || p==52 || p==56;
        if (!global && !port) { ++forbidden; return false; }
        value=regs[offset/4];
        if (mutate && offset == 0x138 && reads > 12) ++value;
        return true;
    }
};
int main() {
    Access a{0x010601,0xfebf0000,4,4,0xfebf0000,0x2000,0xffffc00000000000ULL,0x2000,true,true,true};
    Fixture f; f.regs[0]=uint32_t(1)<<31; f.regs[0xc/4]=1;
    f.regs[0x10/4]=0x10301; f.regs[0x24/4]=1; f.regs[0x28/4]=2;
    Sample s{};
    CHECK(observe(a,f,s)); CHECK(s.valid && s.firmware==Firmware::ReleaseObserved);
    CHECK(s.quiescence==Quiescence::CandidateIdle && s.activity==Activity::NoneObserved);
    CHECK(s.portsRead==1 && !f.forbidden);
    f.regs[0x138/4]=1; f.regs[0x118/4]=0xc011;
    CHECK(observe(a,f,s)); CHECK(s.activity==Activity::Outstanding);
    CHECK(s.commandEngine==Engine::Running && s.fisEngine==Engine::Running);
    CHECK(s.quiescence==Quiescence::NotQuiesced);
    f.regs[0x138/4]=0; f.regs[0x118/4]=0; f.reads=0; f.mutate=true;
    CHECK(!observe(a,f,s)); CHECK(!s.valid); f.mutate=false;
    for (unsigned i=0;i<8;++i) {
        Access bad=a;
        switch(i) {
        case 0: bad.pciClass=0x010101; break;
        case 1: bad.pciClass=0x010602; break;
        case 2: bad.barLow=0; break;
        case 3: bad.barLow|=4; break;
        case 4: bad.resourceBytes=0; break;
        case 5: bad.mappedBase=UINT64_MAX-1; break;
        case 6: ++bad.currentGeneration; break;
        case 7: bad.present=false; break;
        }
        unsigned before=f.reads; CHECK(!observe(bad,f,s)); CHECK(f.reads==before);
    }
    f.regs[0x10/4]=0x20000; CHECK(!observe(a,f,s)); f.regs[0x10/4]=0x10301;
    f.regs[0x24/4]=0; CHECK(observe(a,f,s)); CHECK(s.handoff==Capability::Unsupported);
    CHECK(s.firmware==Firmware::Unknown);
    f.regs[0x24/4]=1;
    for (uint32_t b: {1u,3u,18u,0u}) {
        f.regs[0x28/4]=b; CHECK(observe(a,f,s));
        CHECK(s.firmware==(b==1 ? Firmware::BiosOwned : b==0 ? Firmware::Unknown : Firmware::Pending));
    }
    f.regs[0xc/4]=2; CHECK(observe(a,f,s)); CHECK(s.portsRead==1);
    f.regs[0xc/4]=3; CHECK(!observe(a,f,s)); f.regs[0xc/4]=1;
    f.regs[4/4]=1; CHECK(!observe(a,f,s)); f.regs[4/4]=0;
    Access shortMap=a; shortMap.mappedBytes=0x120; CHECK(!observe(shortMap,f,s));
    CHECK(!f.forbidden);
    using namespace ahci_model;
    const Event path[]={Event::ValidIdentity,Event::Supported,Event::RequestAllowed,
        Event::BiosReleased,Event::SubmissionsClosed,Event::CommandsComplete,
        Event::CommandStopped,Event::FisStopped,Event::DrainVerified};
    Model m; for (Event e:path) CHECK(m.advance(e,25));
    CHECK(m.memory_safe());
    for (Event fault:{Event::Timeout,Event::IdentityChanged,Event::Reset,Event::InvalidRead,
                      Event::Expired,Event::BackingLost}) {
        for (unsigned i=0;i<9;++i) {
            Model n; for (unsigned j=0;j<i;++j) CHECK(n.advance(path[j],25));
            CHECK(!n.advance(fault)); CHECK(!n.memory_safe());
            CHECK(n.backingRetained == (fault != Event::BackingLost));
        }
    }
    Model unsupported; CHECK(unsupported.advance(Event::ValidIdentity));
    CHECK(!unsupported.advance(Event::Unsupported)); CHECK(!unsupported.memory_safe());
    Model wrong; CHECK(!wrong.advance(Event::DrainVerified)); CHECK(!wrong.memory_safe());
    Model busy; CHECK(busy.advance(Event::ValidIdentity)); CHECK(busy.advance(Event::Supported));
    CHECK(busy.advance(Event::RequestAllowed)); CHECK(busy.advance(Event::BiosBusy,10));
    CHECK(!busy.advance(Event::BiosReleased,100)); CHECK(!busy.memory_safe());
    std::printf("AHCI hosted checks=%u failures=%u\n",checks,failures);
    return failures ? 1 : 0;
}

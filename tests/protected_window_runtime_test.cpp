#include "../kernel/core/include/kernel/protected_window_state.h"
#include "../kernel/core/include/kernel/protected_launch_policy.h"
#include "../kernel/core/include/kernel/protected_resource_service.h"
#include <cassert>
#include <cstdio>
using namespace kernel::protected_window_abi;
using namespace kernel::protected_window_contract;
int main() {
    using kernel::protected_resource_service::Capability;
    assert(kernel::protected_resource_service::can_copy_user(Capability::S22R43TallyCounter));
    assert(!kernel::protected_resource_service::can_use_resources(Capability::S22R43TallyCounter));
    assert(!kernel::protected_resource_service::can_copy_user(Capability::None));
    ClippedAxis axis{};
    assert(clip_axis(-20,240,240,200,axis) && axis.source==20 &&
        axis.destination==0 && axis.length==200);
    assert(clip_axis(180,240,240,200,axis) && axis.source==0 &&
        axis.destination==180 && axis.length==20);
    assert(!clip_axis(INT32_MIN,240,240,200,axis));
    assert(!clip_axis(-240,240,240,200,axis));
    assert(!clip_axis(200,240,240,200,axis));
    assert(!clip_axis(0,0,240,200,axis));
    UploadHeader h{1,1,2,2,8};
    assert(upload_size(h,4,4,36));
    assert(!upload_size(h,4,4,35));
    assert(!upload_size({UINT32_MAX,0,2,1,8},4,4,28));
    assert(!upload_size({0,0,1,UINT32_MAX,UINT32_MAX},4,4,512));
    assert(!upload_size({0,0,1,1,3},4,4,23));
    uint32_t pixels[16]{};
    const uint8_t data[]={1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};
    if (upload_size(h,4,4,36)) apply_upload(pixels,4,h,data);
    assert(pixels[5]==0x04030201 && pixels[6]==0x08070605);
    assert(pixels[9]==0x0c0b0a09 && pixels[10]==0x100f0e0d && pixels[4]==0);
    EventQueue q; Event e{};
    assert(!q.peek(e) && e.type==0);
    for (unsigned i=0;i<kMaximumEvents;++i) assert(q.push({3,0,0,i,0}));
    assert(!q.push({3,0,0,999,0}));
    for (unsigned i=0;i<kMaximumEvents;++i) { assert(q.peek(e) && e.value==i); q.pop(); }
    q.push({3,0,0,42,0}); q.reset(); q.push({2,0,0,0,0});
    assert(q.peek(e) && e.type==2 && e.value==0);
    assert(!valid_handle(4,4,{1,1},{2,1},true));
    assert(!valid_handle(4,4,{1,1},{1,2},true));
    assert(!valid_handle(5,4,{1,1},{1,1},true));
    assert(!valid_transfer(UINT64_MAX,4) && !valid_transfer(4096,513));
    namespace launch=kernel::protected_launch;
    launch::Policy policy{};
    policy.manifest.application[0]='A';
    policy.manifest.imageBytes=1;
    policy.manifest.declarations=launch::WindowAccess;
    policy.manifest.limits={1,512,128,1,1,1};
    launch::Grant grant{};
    assert(launch::authorize(&policy,&policy.manifest,policy.manifest.imageDigest,1,&grant)
        ==launch::Result::Denied);
    assert(grant.capabilities==0);
    policy.allowed=launch::WindowAccess;
    assert(launch::authorize(&policy,&policy.manifest,policy.manifest.imageDigest,1,&grant)
        ==launch::Result::Ok);
    launch::Process process{};
    assert(launch::initialize(process,{1,1},launch::KernelOwner,policy.manifest,grant));
    process.state=launch::State::Running;
    assert(!launch::request_cancel(process,{2,1},launch::KernelOwner));
    assert(launch::request_cancel(process,{1,1},launch::KernelOwner));
    assert(!launch::request_cancel(process,{1,1},launch::KernelOwner));
    process.state=launch::State::Cancelled;
    process.ownedHandles=1;
    assert(!launch::finish_cleanup(process));
    process.ownedHandles=0;
    assert(launch::finish_cleanup(process) && launch::finish_cleanup(process));
    std::puts("protected window runtime state: PASS");
}

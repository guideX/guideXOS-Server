#include "../kernel/core/include/kernel/protected_reap_contract.h"
#include <cassert>
using namespace kernel;
int main() {
    memory::FrameAccounting after{}; after.freeFrames=50;
    auto before=after;
    before.freeFrames-=10; before.taskDataFrames+=4;
    ++before.taskCodeFrames; ++before.taskStackFrames;
    before.pageTableFrames+=4; before.mappedTaskFrames+=6;
    assert(protected_reap::valid_delta(before,after,6,true));
    assert(!protected_reap::valid_delta(before,after,6,false));
    assert(!protected_reap::valid_delta(before,after,3,true));
    auto corrupt=before; --corrupt.taskDataFrames;
    assert(!protected_reap::valid_delta(corrupt,after,6,true));
    corrupt=before; ++corrupt.mappedTaskFrames;
    assert(!protected_reap::valid_delta(corrupt,after,6,true));
    before=after; before.freeFrames-=7; ++before.taskDataFrames;
    ++before.taskCodeFrames; ++before.taskStackFrames;
    before.pageTableFrames+=4; before.mappedTaskFrames+=3;
    assert(protected_reap::valid_delta(before,after,3,false));
    assert(!protected_reap::valid_delta(before,after,4,true));
}



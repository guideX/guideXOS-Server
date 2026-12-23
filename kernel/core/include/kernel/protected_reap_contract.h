#pragma once
#include "physical_frame_owner.h"

namespace kernel { namespace protected_reap {
// The normal image has one data page. The Notepad image adds three private
// data pages. Reject every other shape at the selective retirement boundary.
inline bool valid_delta(const memory::FrameAccounting& before,
                        const memory::FrameAccounting& after,
                        uint32_t mappings, bool allowNotepad) {
    if (mappings!=3u && !(allowNotepad && mappings==6u)) return false;
    const uint32_t dataPages=mappings-2u;
    if (before.pageTableFrames < after.pageTableFrames ||
        before.freeFrames > after.freeFrames) return false;
    const uint32_t tables=before.pageTableFrames-after.pageTableFrames;
    return before.capacityFrames==after.capacityFrames &&
        before.reservedFrames==after.reservedFrames &&
        before.kernelOwnedFrames==after.kernelOwnedFrames &&
        before.sharedKernelFrames==after.sharedKernelFrames &&
        before.taskDataFrames>=after.taskDataFrames &&
        before.taskDataFrames-after.taskDataFrames==dataPages &&
        before.taskCodeFrames==after.taskCodeFrames+1u &&
        before.taskStackFrames==after.taskStackFrames+1u &&
        tables!=0u && before.mappedTaskFrames>=after.mappedTaskFrames &&
        before.mappedTaskFrames-after.mappedTaskFrames==mappings &&
        after.freeFrames-before.freeFrames==mappings+tables;
}
} }


#include "kernel/shell/rexx_private_stack.h"

#include <cstdint>
#include <cstdio>

namespace {

bool callbackCalled = false;

int32_t test_entry(void*, uintptr_t, uintptr_t)
{
    callbackCalled = true;
    return 42;
}

} // namespace

extern "C" int32_t gxos_amd64_rexx_call_on_private_stack(
    uintptr_t, int32_t (*)(void*), void*)
{
    return -1;
}

int main()
{
    int32_t returnCode = 99;
    size_t highWaterBytes = 99u;
    const kernel::shell::RexxPrivateStackStatus status =
        kernel::shell::rexx_run_on_private_stack(
            test_entry, nullptr, &returnCode, &highWaterBytes);
    if (status != kernel::shell::RexxPrivateStackStatus::ExecutionDisabled ||
        callbackCalled || returnCode != 0 || highWaterBytes != 0u) {
        std::fprintf(stderr,
                     "FAIL: kernel private-stack gate status=%u called=%u rc=%d high-water=%zu\n",
                     static_cast<unsigned int>(status),
                     callbackCalled ? 1u : 0u,
                     returnCode, highWaterBytes);
        return 1;
    }
    std::puts("RECOVERY8_PRIVATE_STACK_GATE=PASS callback=not-invoked");
    return 0;
}

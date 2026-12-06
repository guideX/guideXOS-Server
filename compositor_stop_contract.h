#pragma once

#include <cstdint>
#include <utility>

namespace gxos {
namespace detail {

// The worker-completion callback must return true only after the worker has
// actually finished. A timeout is an invitation to retry the stop request,
// never evidence that teardown is safe.
template <typename RequestStop, typename WaitForCompletion>
int stopAndWaitForWorkerCompletion(RequestStop&& requestStop,
    WaitForCompletion&& waitForCompletion, std::uint64_t waitTimeoutMs)
{
    requestStop();
    int exitCode = 0;
    while (!waitForCompletion(waitTimeoutMs, &exitCode)) requestStop();
    return exitCode;
}

} // namespace detail
} // namespace gxos

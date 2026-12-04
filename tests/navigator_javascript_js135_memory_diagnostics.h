#pragma once

#include <cstddef>
#include <cstdint>

namespace gxos {
namespace javascript {
namespace js135 {

enum class JsonScratchKind : std::uint32_t {
    ParseDecodedBytes = 0,
    ParseKeyBytes,
    ReviverFrames,
    ReviverSnapshotEntries,
    ReviverSnapshotKeyBytes,
    ReviverArrayIndexKeyBytes,
    SerializeOutputBytes,
    SerializeSnapshotEntries,
    SerializeSnapshotKeyBytes,
    SerializeTraversalFrames,
    HostedSerializeOutputBytes,
    Count,
};

enum class JsonOperationKind : std::uint32_t {
    Parse = 0,
    Serialize,
    HostedSerialize,
    Count,
};

struct AllocationSnapshot {
    std::uint64_t currentBytes = 0u;
    std::uint64_t peakBytes = 0u;
    std::uint64_t allocationCount = 0u;
    std::uint64_t freeCount = 0u;
};

struct JsonDiagnosticsSnapshot {
    std::uint64_t scratchCurrentBytes[
        static_cast<std::size_t>(JsonScratchKind::Count)]{};
    std::uint64_t scratchPeakBytes[
        static_cast<std::size_t>(JsonScratchKind::Count)]{};
    std::uint32_t activeOperations[
        static_cast<std::size_t>(JsonOperationKind::Count)]{};
    std::uint32_t maximumActiveOperations[
        static_cast<std::size_t>(JsonOperationKind::Count)]{};
};

void noteJsonScratch(JsonScratchKind kind, std::int64_t byteDelta);
void noteJsonOperation(JsonOperationKind kind, int depthDelta);
AllocationSnapshot allocationSnapshot();
void resetAllocationPeak();
void resetJsonDiagnostics();
JsonDiagnosticsSnapshot jsonDiagnosticsSnapshot();

} // namespace js135
} // namespace javascript
} // namespace gxos

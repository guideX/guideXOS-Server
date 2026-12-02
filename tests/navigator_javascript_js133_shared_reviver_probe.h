#pragma once

#include "navigator_javascript/execution_core.h"
#include "navigator_javascript/json_reviver.h"
#include "navigator_javascript_js130_portable_json_callbacks_probe.h"

#include <cstddef>
#include <cstdint>

namespace gxos {
namespace javascript {

struct Js133SharedReviverStorage {
    char* decodedStringScratch = nullptr;
    std::size_t decodedStringScratchCapacity = 0u;
    char* parserKeyScratch = nullptr;
    std::size_t parserKeyScratchCapacity = 0u;
    PortableJsonReviverFrame* traversalFrames = nullptr;
    std::size_t traversalFrameCapacity = 0u;
    PortablePropertyKeySnapshotEntry* snapshotEntries = nullptr;
    std::size_t snapshotEntryCapacity = 0u;
    char* snapshotKeyBytes = nullptr;
    std::size_t snapshotKeyByteCapacity = 0u;
    char* arrayIndexKeyBytes = nullptr;
    std::size_t arrayIndexKeyByteCapacity = 0u;
};

struct Js133SharedReviverResult {
    std::uint32_t status = 0u;
    std::uint8_t parseError = 0u;
    std::uint8_t reviverError = 0u;
    std::uint8_t callbackError = 0u;
    Value parsedRoot = Value::undefined();
    Value value = Value::undefined();
    RuntimeObjectId rootHolder = kInvalidRuntimeObjectId;
    std::size_t callbacksAttempted = 0u;
    std::size_t callbacksStarted = 0u;
    std::size_t callbacksCompleted = 0u;
    std::size_t traversalFrameHighWater = 0u;
    std::size_t snapshotEntryHighWater = 0u;
    std::size_t snapshotKeyByteHighWater = 0u;
    std::size_t arrayIndexKeyByteHighWater = 0u;
    std::size_t callbackCallDepthHighWater = 0u;
    std::size_t callbackExecutionFrameHighWater = 0u;
    std::size_t callbackPreflightFrameHighWater = 0u;
    std::size_t callbackArgumentHighWater = 0u;
    std::size_t executionSteps = 0u;
};

} // namespace javascript
} // namespace gxos

extern "C" std::uint32_t gxos_js133_shared_reviver_probe(
    const char* json, std::size_t jsonLength, gxos::javascript::Value reviver,
    gxos::javascript::RuntimeStringStore* strings,
    const gxos::javascript::Js130PortableJsonCallbackCore* callbackCore,
    const gxos::javascript::Js133SharedReviverStorage* storage,
    gxos::javascript::Js133SharedReviverResult* output);

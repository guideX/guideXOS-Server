#pragma once

#include "navigator_javascript/execution_core.h"
#include "navigator_javascript/json_serializer.h"

#include <cstddef>
#include <cstdint>

namespace gxos {
namespace javascript {

struct Js130PortableJsonCallbackCore {
    Ast* ast = nullptr;
    EnvironmentStore* environments = nullptr;
    FunctionStore* functions = nullptr;
    PortableObjectStore* objects = nullptr;
    EnvironmentId globalEnvironment = kInvalidEnvironmentId;
    PortableExecutionStorageView executionStorage;
    PortableExecutionLimits executionLimits;
    std::size_t* executionSteps = nullptr;
};

struct Js130PortableJsonCallbackStorage {
    PortableJsonTraversalFrame* traversalFrames = nullptr;
    std::size_t traversalFrameCapacity = 0u;
    PortablePropertyKeySnapshotEntry* snapshotEntries = nullptr;
    std::size_t snapshotEntryCapacity = 0u;
    char* snapshotKeyBytes = nullptr;
    std::size_t snapshotKeyByteCapacity = 0u;
    char* numberScratch = nullptr;
    std::size_t numberScratchCapacity = 0u;
    char* outputBytes = nullptr;
    std::size_t outputCapacity = 0u;
};

struct Js130PortableJsonCallbackResult {
    std::uint32_t status = 0u;
    std::uint8_t serializeStatus = 0u;
    std::uint8_t serializeError = 0u;
    std::uint8_t callbackError = 0u;
    std::size_t outputLength = 0u;
    std::size_t callbacksInvoked = 0u;
    std::size_t executionSteps = 0u;
    std::size_t callDepthHighWater = 0u;
    std::size_t executionFrameHighWater = 0u;
    std::size_t preflightFrameHighWater = 0u;
    std::size_t preflightWorkUnits = 0u;
};

} // namespace javascript
} // namespace gxos

extern "C" std::uint32_t gxos_js130_portable_json_callbacks_probe(
    const gxos::javascript::Value* input,
    gxos::javascript::RuntimeStringStore* strings,
    const gxos::javascript::Js130PortableJsonCallbackCore* callbackCore,
    const gxos::javascript::Js130PortableJsonCallbackStorage* storage,
    gxos::javascript::Js130PortableJsonCallbackResult* output);

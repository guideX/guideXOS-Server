#pragma once

#include "navigator_javascript/execution_core.h"

#include <cstddef>
#include <cstdint>

namespace gxos {
namespace javascript {

struct Js131PortableJsonReadinessStorage {
    struct Parser {
        PortableObjectRecord* objects = nullptr;
        std::size_t objectCapacity = 0u;
        PortablePropertyRecord* properties = nullptr;
        std::size_t propertyCapacity = 0u;
        PortableArrayElementRecord* arrayElements = nullptr;
        std::size_t arrayElementCapacity = 0u;
        char* propertyNameBytes = nullptr;
        std::size_t propertyNameCapacity = 0u;
        RuntimeStringRecord* stringRecords = nullptr;
        std::size_t stringRecordCapacity = 0u;
        char* stringBytes = nullptr;
        std::size_t stringByteCapacity = 0u;
        char* decodedScratch = nullptr;
        std::size_t decodedScratchCapacity = 0u;
        char* keyScratch = nullptr;
        std::size_t keyScratchCapacity = 0u;
    } parser;

    struct Serializer {
        void* traversalFrames = nullptr;
        std::size_t traversalFrameCapacity = 0u;
        void* snapshotEntries = nullptr;
        std::size_t snapshotEntryCapacity = 0u;
        char* snapshotKeyBytes = nullptr;
        std::size_t snapshotKeyByteCapacity = 0u;
        char* numberScratch = nullptr;
        std::size_t numberScratchCapacity = 0u;
        char* outputBytes = nullptr;
        std::size_t outputCapacity = 0u;
    } serializer;
};

struct Js131PortableJsonReadinessCore {
    Ast* ast = nullptr;
    EnvironmentStore* environments = nullptr;
    FunctionStore* functions = nullptr;
    EnvironmentId globalEnvironment = kInvalidEnvironmentId;
    PortableExecutionStorageView executionStorage;
    PortableExecutionLimits executionLimits;
    std::size_t* executionSteps = nullptr;
};

struct Js131PortableJsonReadinessResult {
    std::uint32_t status = 0u;
    std::uint8_t parseError = 0u;
    std::uint8_t serializeStatus = 0u;
    std::uint8_t serializeError = 0u;
    std::size_t parsedObjects = 0u;
    std::size_t parsedProperties = 0u;
    std::size_t parsedArrayElements = 0u;
    std::size_t parsedStringValues = 0u;
    std::size_t parsedStringBytes = 0u;
    std::size_t parseSteps = 0u;
    std::size_t outputLength = 0u;
    std::size_t callbacksInvoked = 0u;
};

} // namespace javascript
} // namespace gxos

extern "C" std::uint32_t gxos_js131_json_readiness_probe(
    const char* input, std::size_t inputLength,
    const gxos::javascript::Js131PortableJsonReadinessStorage* storage,
    const gxos::javascript::Js131PortableJsonReadinessCore* callbackCore,
    gxos::javascript::Js131PortableJsonReadinessResult* output);

#include "navigator_javascript_js131_resource_readiness_probe.h"
#include "navigator_javascript/json_parser.h"
#include "navigator_javascript/json_number_impl.inl"

#include <cstddef>
#include <cstdint>

using namespace gxos::javascript;

static_assert(sizeof(Value) == 16u, "JS131 AMD64 Value size");
static_assert(sizeof(Token) == 56u, "JS131 AMD64 token size");
static_assert(sizeof(AstNode) == 128u, "JS131 AMD64 AST node size");
static_assert(sizeof(PortableCallFrame) == 80u,
    "JS131 AMD64 call frame size");
static_assert(sizeof(PortableExecutionFrame) == 112u,
    "JS131 AMD64 execution frame size");

namespace {

struct JsonTraversalFrameAbi {
    RuntimeObjectId object = kInvalidRuntimeObjectId;
    std::size_t cursor = 0u;
    std::size_t arrayLength = 0u;
    std::size_t emittedProperties = 0u;
    std::size_t snapshotEntryOffset = 0u;
    std::size_t snapshotEntryCount = 0u;
    std::size_t snapshotEntryCursor = 0u;
    std::size_t snapshotKeyByteOffset = 0u;
    std::size_t snapshotKeyByteLength = 0u;
    SourceView pendingPropertyKey;
    bool array = false;
    bool hasPendingPropertyKey = false;
};

struct PropertySnapshotEntryAbi {
    std::uint32_t byteOffset = 0u;
    std::uint32_t byteLength = 0u;
    std::uint8_t attributes = 0u;
};

struct JsonCallbackCoreAbi {
    Ast* ast = nullptr;
    EnvironmentStore* environments = nullptr;
    FunctionStore* functions = nullptr;
    PortableObjectStore* objects = nullptr;
    EnvironmentId globalEnvironment = kInvalidEnvironmentId;
    PortableExecutionStorageView executionStorage;
    PortableExecutionLimits executionLimits;
    std::size_t* executionSteps = nullptr;
};

struct JsonCallbackStorageAbi {
    JsonTraversalFrameAbi* traversalFrames = nullptr;
    std::size_t traversalFrameCapacity = 0u;
    PropertySnapshotEntryAbi* snapshotEntries = nullptr;
    std::size_t snapshotEntryCapacity = 0u;
    char* snapshotKeyBytes = nullptr;
    std::size_t snapshotKeyByteCapacity = 0u;
    char* numberScratch = nullptr;
    std::size_t numberScratchCapacity = 0u;
    char* outputBytes = nullptr;
    std::size_t outputCapacity = 0u;
};

struct JsonCallbackResultAbi {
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

static_assert(sizeof(JsonTraversalFrameAbi) == 96u,
    "JS131 AMD64 JSON traversal frame ABI size");
static_assert(sizeof(PropertySnapshotEntryAbi) == 12u,
    "JS131 AMD64 property snapshot ABI size");

} // namespace

extern "C" std::uint32_t gxos_js130_portable_json_callbacks_probe(
    const Value*, RuntimeStringStore*, const void*, const void*, void*);

extern "C" std::uint32_t gxos_js131_json_readiness_probe(
    const char* input, std::size_t inputLength,
    const Js131PortableJsonReadinessStorage* storage,
    const Js131PortableJsonReadinessCore* callbackCore,
    Js131PortableJsonReadinessResult* output)
{
    if (output == nullptr) return 1u;
    *output = Js131PortableJsonReadinessResult();
    if ((input == nullptr && inputLength != 0u) || storage == nullptr ||
        callbackCore == nullptr || callbackCore->ast == nullptr ||
        callbackCore->environments == nullptr ||
        callbackCore->functions == nullptr ||
        callbackCore->executionSteps == nullptr ||
        storage->parser.objects == nullptr ||
        storage->parser.properties == nullptr ||
        storage->parser.arrayElements == nullptr ||
        storage->parser.propertyNameBytes == nullptr ||
        storage->parser.stringRecords == nullptr ||
        storage->parser.stringBytes == nullptr ||
        storage->parser.decodedScratch == nullptr ||
        storage->parser.keyScratch == nullptr ||
        storage->serializer.numberScratch == nullptr ||
        storage->serializer.numberScratchCapacity == 0u ||
        (storage->serializer.outputBytes == nullptr &&
            storage->serializer.outputCapacity != 0u) ||
        (storage->serializer.traversalFrames == nullptr &&
            storage->serializer.traversalFrameCapacity != 0u) ||
        (storage->serializer.snapshotEntries == nullptr &&
            storage->serializer.snapshotEntryCapacity != 0u) ||
        (storage->serializer.snapshotKeyBytes == nullptr &&
            storage->serializer.snapshotKeyByteCapacity != 0u)) {
        output->status = 2u;
        return output->status;
    }

    PortableObjectLimits objectLimits;
    objectLimits.maxObjects = storage->parser.objectCapacity;
    objectLimits.maxProperties = storage->parser.propertyCapacity;
    objectLimits.maxArrayElements = storage->parser.arrayElementCapacity;
    objectLimits.maxTotalArrayElements =
        storage->parser.arrayElementCapacity;
    objectLimits.maxPropertyNameBytes =
        storage->parser.propertyNameCapacity;
    objectLimits.maxArrayLength = storage->parser.arrayElementCapacity;
    objectLimits.maxArrayIndex = storage->parser.arrayElementCapacity == 0u
        ? 0u : storage->parser.arrayElementCapacity - 1u;

    PortableObjectStore objects;
    PortableObjectError objectError;
    if (!objects.configure(PortableObjectStorageView{
            storage->parser.objects, storage->parser.objectCapacity,
            storage->parser.properties, storage->parser.propertyCapacity,
            storage->parser.arrayElements,
            storage->parser.arrayElementCapacity,
            storage->parser.propertyNameBytes,
            storage->parser.propertyNameCapacity}, objectLimits, 1u,
            objectError)) {
        output->status = 3u;
        return output->status;
    }

    RuntimeStringStore strings;
    RuntimeStringError stringError;
    if (!strings.configure(RuntimeStringStorageView{
            storage->parser.stringRecords,
            storage->parser.stringRecordCapacity,
            storage->parser.stringBytes,
            storage->parser.stringByteCapacity}, 1u, stringError)) {
        output->status = 4u;
        return output->status;
    }

    PortableJsonParseLimits parseLimits;
    parseLimits.maxStringLength = storage->parser.decodedScratchCapacity;
    parseLimits.maxStringValues = storage->parser.stringRecordCapacity;
    parseLimits.maxStringBytes = storage->parser.stringByteCapacity;
    parseLimits.maxArrayLength = objectLimits.maxArrayLength;
    parseLimits.maxArrayElements = objectLimits.maxArrayElements;
    parseLimits.maxTotalArrayElements =
        objectLimits.maxTotalArrayElements;
    PortableJsonParseStats parseStats;
    PortableJsonParseError parseError;
    Value parsed = Value::undefined();
    if (!parsePortableJson(SourceView(input, inputLength), objects, strings,
            parseLimits, storage->parser.decodedScratch,
            storage->parser.decodedScratchCapacity,
            storage->parser.keyScratch,
            storage->parser.keyScratchCapacity, nullptr, nullptr, parsed,
            parseError, &parseStats)) {
        output->status = 5u;
        output->parseError = static_cast<std::uint8_t>(parseError.code);
        output->parsedObjects = parseStats.objectsCreated;
        output->parsedProperties = objects.propertyCount();
        output->parsedArrayElements = objects.arrayElementCount();
        output->parsedStringValues = strings.count();
        output->parsedStringBytes = strings.bytesUsed();
        output->parseSteps = parseStats.stepsConsumed;
        return output->status;
    }

    JsonCallbackCoreAbi portableCallbackCore;
    portableCallbackCore.ast = callbackCore->ast;
    portableCallbackCore.environments = callbackCore->environments;
    portableCallbackCore.functions = callbackCore->functions;
    portableCallbackCore.objects = &objects;
    portableCallbackCore.globalEnvironment =
        callbackCore->globalEnvironment;
    portableCallbackCore.executionStorage = callbackCore->executionStorage;
    portableCallbackCore.executionLimits = callbackCore->executionLimits;
    portableCallbackCore.executionSteps = callbackCore->executionSteps;

    JsonCallbackStorageAbi serializerStorage;
    serializerStorage.traversalFrames =
        static_cast<JsonTraversalFrameAbi*>(
            storage->serializer.traversalFrames);
    serializerStorage.traversalFrameCapacity =
        storage->serializer.traversalFrameCapacity;
    serializerStorage.snapshotEntries = static_cast<
        PropertySnapshotEntryAbi*>(storage->serializer.snapshotEntries);
    serializerStorage.snapshotEntryCapacity =
        storage->serializer.snapshotEntryCapacity;
    serializerStorage.snapshotKeyBytes =
        storage->serializer.snapshotKeyBytes;
    serializerStorage.snapshotKeyByteCapacity =
        storage->serializer.snapshotKeyByteCapacity;
    serializerStorage.numberScratch = storage->serializer.numberScratch;
    serializerStorage.numberScratchCapacity =
        storage->serializer.numberScratchCapacity;
    serializerStorage.outputBytes = storage->serializer.outputBytes;
    serializerStorage.outputCapacity = storage->serializer.outputCapacity;
    JsonCallbackResultAbi serializeResult;
    const std::uint32_t serializeStatus =
        gxos_js130_portable_json_callbacks_probe(&parsed, &strings,
            &portableCallbackCore, &serializerStorage,
            &serializeResult);
    output->status = serializeStatus == 0u ? 0u : 6u;
    output->parseError = static_cast<std::uint8_t>(
        PortableJsonParseErrorCode::None);
    output->serializeStatus = serializeResult.serializeStatus;
    output->serializeError = serializeResult.serializeError;
    output->parsedObjects = parseStats.objectsCreated;
    output->parsedProperties = objects.propertyCount();
    output->parsedArrayElements = objects.arrayElementCount();
    output->parsedStringValues = strings.count();
    output->parsedStringBytes = strings.bytesUsed();
    output->parseSteps = parseStats.stepsConsumed;
    output->outputLength = serializeResult.outputLength;
    output->callbacksInvoked = serializeResult.callbacksInvoked;
    return output->status;
}

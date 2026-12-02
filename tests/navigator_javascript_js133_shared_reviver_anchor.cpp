#include "navigator_javascript_js133_shared_reviver_probe.h"
#include "navigator_javascript/json_parser.h"

#include <cstddef>
#include <cstdint>

using namespace gxos::javascript;

static_assert(sizeof(Value) == 16u, "JS133 AMD64 Value size");
static_assert(sizeof(PortableJsonReviverFrame) == 144u,
    "JS133 AMD64 reviver frame size");
static_assert(alignof(PortableJsonReviverFrame) == 8u,
    "JS133 AMD64 reviver frame alignment");

extern "C" __attribute__((noinline)) std::uint32_t
gxos_js130_invoke_callable_entry(PortableObjectExecutionCore* execution,
    Value callable, Value receiver, const Value* arguments,
    std::size_t argumentCount, EnvironmentId globalEnvironment,
    PortableExecutionResult* output);

namespace {

struct CallbackContext {
    RuntimeStringStore* strings = nullptr;
    const Js130PortableJsonCallbackCore* core = nullptr;
    Js133SharedReviverResult* result = nullptr;
};

PortableJsonCallbackInvokeStatus invokeReviverCallback(void* opaque,
    Value callable, Value receiver, SourceView key, Value valueArgument,
    Value& replacement, bool& callbackStarted)
{
    CallbackContext* context = static_cast<CallbackContext*>(opaque);
    if (context == nullptr || context->strings == nullptr ||
        context->core == nullptr || context->core->ast == nullptr ||
        context->core->environments == nullptr ||
        context->core->functions == nullptr ||
        context->core->objects == nullptr ||
        context->core->executionSteps == nullptr ||
        context->result == nullptr || !callable.isFunction())
        return PortableJsonCallbackInvokeStatus::Unsupported;

    FunctionStoreError functionError;
    const FunctionRecord* function = context->core->functions->get(
        callable.functionId(), functionError);
    if (function == nullptr) {
        context->result->callbackError = static_cast<std::uint8_t>(
            PortableExecutionErrorCode::InvalidFunctionReference);
        return PortableJsonCallbackInvokeStatus::Failed;
    }
    if (function->kind != FunctionRecord::Kind::User)
        return PortableJsonCallbackInvokeStatus::Unsupported;

    RuntimeStringId keyId = kInvalidRuntimeStringId;
    RuntimeStringError stringError;
    if (!context->strings->create(key,
            context->core->executionLimits.maxRuntimeStringLength,
            keyId, stringError)) {
        context->result->callbackError = static_cast<std::uint8_t>(
            stringError.code);
        return PortableJsonCallbackInvokeStatus::Failed;
    }

    const Value arguments[2] = {Value::string(keyId), valueArgument};
    PortableObjectExecutionCore execution(*context->core->ast,
        *context->strings, *context->core->environments,
        *context->core->functions, *context->core->objects,
        context->core->executionStorage,
        context->core->executionLimits, *context->core->executionSteps);
    PortableExecutionResult executionResult;
    callbackStarted = true;
    const std::uint32_t entryStatus = gxos_js130_invoke_callable_entry(
        &execution, callable, receiver, arguments, 2u,
        context->core->globalEnvironment, &executionResult);
    if (executionResult.callDepthHighWater >
            context->result->callbackCallDepthHighWater)
        context->result->callbackCallDepthHighWater =
            executionResult.callDepthHighWater;
    if (executionResult.executionFrameHighWater >
            context->result->callbackExecutionFrameHighWater)
        context->result->callbackExecutionFrameHighWater =
            executionResult.executionFrameHighWater;
    if (executionResult.preflightFrameHighWater >
            context->result->callbackPreflightFrameHighWater)
        context->result->callbackPreflightFrameHighWater =
            executionResult.preflightFrameHighWater;
    if (executionResult.argumentValuesHighWater >
            context->result->callbackArgumentHighWater)
        context->result->callbackArgumentHighWater =
            executionResult.argumentValuesHighWater;
    if (entryStatus != 0u) {
        context->result->callbackError = static_cast<std::uint8_t>(
            executionResult.error.code);
        return executionResult.error.code ==
                PortableExecutionErrorCode::UnsupportedOperation
            ? PortableJsonCallbackInvokeStatus::Unsupported
            : PortableJsonCallbackInvokeStatus::Failed;
    }
    replacement = executionResult.finalValue;
    return PortableJsonCallbackInvokeStatus::Success;
}

struct StepContext {
    const Js130PortableJsonCallbackCore* core = nullptr;
};

bool consumeReviverStep(void* opaque)
{
    StepContext* context = static_cast<StepContext*>(opaque);
    if (context == nullptr || context->core == nullptr ||
        context->core->executionSteps == nullptr) return false;
    std::size_t& steps = *context->core->executionSteps;
    if (steps >= context->core->executionLimits.maxExecutionSteps)
        return false;
    ++steps;
    return true;
}

} // namespace

extern "C" __attribute__((noinline)) std::uint32_t
gxos_js133_shared_reviver_probe(const char* json, std::size_t jsonLength,
    Value reviver, RuntimeStringStore* strings,
    const Js130PortableJsonCallbackCore* callbackCore,
    const Js133SharedReviverStorage* storage,
    Js133SharedReviverResult* output)
{
    if (output == nullptr) return 1u;
    *output = Js133SharedReviverResult();
    if ((json == nullptr && jsonLength != 0u) || strings == nullptr ||
        callbackCore == nullptr || callbackCore->ast == nullptr ||
        callbackCore->environments == nullptr ||
        callbackCore->functions == nullptr || callbackCore->objects == nullptr ||
        callbackCore->executionSteps == nullptr || storage == nullptr ||
        storage->decodedStringScratch == nullptr ||
        storage->parserKeyScratch == nullptr ||
        storage->traversalFrames == nullptr ||
        storage->snapshotEntries == nullptr ||
        storage->snapshotKeyBytes == nullptr ||
        storage->arrayIndexKeyBytes == nullptr ||
        !callbackCore->objects->configured() ||
        strings->generation() == kInvalidRuntimeGeneration) {
        output->status = 1u;
        return output->status;
    }

    PortableJsonParseLimits parseLimits;
    parseLimits.maxStringLength = storage->decodedStringScratchCapacity;
    parseLimits.maxStringValues = strings->recordCapacity();
    parseLimits.maxStringBytes = strings->byteCapacity();
    parseLimits.maxArrayLength = callbackCore->objects->limits().maxArrayLength;
    parseLimits.maxArrayElements =
        callbackCore->objects->limits().maxArrayElements;
    parseLimits.maxTotalArrayElements =
        callbackCore->objects->limits().maxTotalArrayElements;
    parseLimits.numberConverter = &parsePortableJsonBinary64;
    Value parsed = Value::undefined();
    PortableJsonParseError parseError;
    if (!parsePortableJson(SourceView(json, jsonLength),
            *callbackCore->objects, *strings, parseLimits,
            storage->decodedStringScratch,
            storage->decodedStringScratchCapacity, storage->parserKeyScratch,
            storage->parserKeyScratchCapacity, nullptr, nullptr, parsed,
            parseError)) {
        output->status = 2u;
        output->parseError = static_cast<std::uint8_t>(parseError.code);
        return output->status;
    }
    output->parsedRoot = parsed;

    PortableObjectError objectError;
    if (!callbackCore->objects->createObject(kInvalidRuntimeObjectId,
            output->rootHolder, objectError) ||
        !callbackCore->objects->setOwnProperty(output->rootHolder,
            SourceView(nullptr, 0u), parsed, objectError)) {
        output->status = 3u;
        return output->status;
    }

    CallbackContext callbackContext{strings, callbackCore, output};
    StepContext stepContext{callbackCore};
    PortableJsonReviverLimits limits;
    limits.maxNestingDepth = parseLimits.maxNestingDepth;
    limits.maxArrayLength = callbackCore->objects->limits().maxArrayLength;
    limits.maxPropertiesPerObject =
        callbackCore->objects->limits().maxPropertiesPerObject;
    limits.maxSnapshotEntries = callbackCore->objects->limits().maxProperties;
    limits.maxSnapshotKeyBytes =
        callbackCore->objects->limits().maxPropertyNameBytes;
    const std::size_t steps = *callbackCore->executionSteps;
    limits.maxSteps = steps >= callbackCore->executionLimits.maxExecutionSteps
        ? 0u : callbackCore->executionLimits.maxExecutionSteps - steps;

    const PortableJsonReviverResult revived = revivePortableJson(reviver,
        output->rootHolder, *callbackCore->objects,
        PortableJsonReviverStorageView{storage->traversalFrames,
            storage->traversalFrameCapacity, storage->snapshotEntries,
            storage->snapshotEntryCapacity, storage->snapshotKeyBytes,
            storage->snapshotKeyByteCapacity, storage->arrayIndexKeyBytes,
            storage->arrayIndexKeyByteCapacity}, limits, consumeReviverStep,
        &stepContext, invokeReviverCallback, &callbackContext);
    output->status = revived.status == PortableJsonReviverStatus::Success
        ? 0u : 4u;
    output->reviverError = static_cast<std::uint8_t>(revived.error.code);
    output->value = revived.value;
    output->callbacksAttempted = revived.stats.callbacksAttempted;
    output->callbacksStarted = revived.stats.callbacksStarted;
    output->callbacksCompleted = revived.stats.callbacksCompleted;
    output->traversalFrameHighWater = revived.stats.framesHighWater;
    output->snapshotEntryHighWater =
        revived.stats.snapshotEntriesHighWater;
    output->snapshotKeyByteHighWater =
        revived.stats.snapshotKeyBytesHighWater;
    output->arrayIndexKeyByteHighWater =
        revived.stats.arrayIndexKeyBytesHighWater;
    output->executionSteps = *callbackCore->executionSteps;
    return output->status;
}

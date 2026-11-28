#include "navigator_javascript_js130_portable_json_callbacks_probe.h"

#include <cstddef>
#include <cstdint>

using namespace gxos::javascript;

static_assert(sizeof(Value) == 16u, "JS130 AMD64 Value size");
static_assert(sizeof(PortableCallFrame) == 80u,
    "JS130 AMD64 invocation frame size");
static_assert(sizeof(PortableExecutionFrame) == 112u,
    "JS130 AMD64 execution frame size");
static_assert(alignof(PortableExecutionFrame) == 8u,
    "JS130 AMD64 execution frame alignment");

extern "C" __attribute__((noinline)) std::uint32_t
gxos_js130_invoke_callable_entry(PortableObjectExecutionCore* execution,
    Value callable, Value receiver, const Value* arguments,
    std::size_t argumentCount, EnvironmentId globalEnvironment,
    PortableExecutionResult* output)
{
    if (execution == nullptr || output == nullptr) return 1u;
    *output = PortableExecutionResult();
    return execution->invokeCallable(callable, receiver, arguments,
        argumentCount, globalEnvironment, *output) ? 0u : 2u;
}

namespace {

struct CallbackContext {
    const Js130PortableJsonCallbackCore* core = nullptr;
    RuntimeStringStore* strings = nullptr;
    Js130PortableJsonCallbackResult* output = nullptr;
};

PortableJsonCallbackInvokeStatus invokePortableJsonCallback(
    void* opaque, Value callable, Value receiver, SourceView key,
    bool hasValueArgument, Value valueArgument, Value& replacement)
{
    CallbackContext* context = static_cast<CallbackContext*>(opaque);
    if (context == nullptr || context->core == nullptr ||
        context->core->ast == nullptr ||
        context->core->environments == nullptr ||
        context->core->functions == nullptr ||
        context->core->objects == nullptr || context->strings == nullptr ||
        context->output == nullptr || context->core->executionSteps == nullptr)
        return PortableJsonCallbackInvokeStatus::Unsupported;

    RuntimeStringId keyId = kInvalidRuntimeStringId;
    RuntimeStringError stringError;
    if (!context->strings->create(key,
            context->core->executionLimits.maxRuntimeStringLength,
            keyId, stringError)) {
        context->output->callbackError = static_cast<std::uint8_t>(
            stringError.code);
        return PortableJsonCallbackInvokeStatus::Failed;
    }

    Value arguments[2] = {Value::string(keyId), valueArgument};
    const std::size_t argumentCount = hasValueArgument ? 2u : 1u;
    PortableObjectExecutionCore execution(*context->core->ast,
        *context->strings, *context->core->environments,
        *context->core->functions, *context->core->objects,
        context->core->executionStorage,
        context->core->executionLimits, *context->core->executionSteps);
    PortableExecutionResult result;
    if (gxos_js130_invoke_callable_entry(&execution, callable, receiver,
            arguments, argumentCount, context->core->globalEnvironment,
            &result) != 0u) {
        context->output->callbackError = static_cast<std::uint8_t>(
            result.error.code);
        context->output->executionSteps = result.executionSteps;
        context->output->callDepthHighWater = result.callDepthHighWater;
        context->output->executionFrameHighWater =
            result.executionFrameHighWater;
        context->output->preflightFrameHighWater =
            result.preflightFrameHighWater;
        context->output->preflightWorkUnits = result.preflightWorkUnits;
        return result.error.code ==
                PortableExecutionErrorCode::UnsupportedOperation
            ? PortableJsonCallbackInvokeStatus::Unsupported
            : PortableJsonCallbackInvokeStatus::Failed;
    }

    replacement = result.finalValue;
    context->output->callbackError = 0u;
    context->output->executionSteps = result.executionSteps;
    context->output->callDepthHighWater = result.callDepthHighWater;
    context->output->executionFrameHighWater =
        result.executionFrameHighWater;
    context->output->preflightFrameHighWater =
        result.preflightFrameHighWater;
    context->output->preflightWorkUnits = result.preflightWorkUnits;
    return PortableJsonCallbackInvokeStatus::Success;
}

} // namespace

extern "C" std::uint32_t gxos_js130_portable_json_callbacks_probe(
    const Value* input, RuntimeStringStore* strings,
    const Js130PortableJsonCallbackCore* callbackCore,
    const Js130PortableJsonCallbackStorage* storage,
    Js130PortableJsonCallbackResult* output)
{
    if (output == nullptr) return 1u;
    *output = Js130PortableJsonCallbackResult();
    if (input == nullptr || strings == nullptr || callbackCore == nullptr ||
        callbackCore->ast == nullptr ||
        callbackCore->environments == nullptr ||
        callbackCore->functions == nullptr ||
        callbackCore->objects == nullptr ||
        callbackCore->executionSteps == nullptr || storage == nullptr ||
        storage->numberScratch == nullptr ||
        storage->numberScratchCapacity == 0u ||
        (storage->outputBytes == nullptr && storage->outputCapacity != 0u) ||
        (storage->traversalFrames == nullptr &&
            storage->traversalFrameCapacity != 0u) ||
        (storage->snapshotEntries == nullptr &&
            storage->snapshotEntryCapacity != 0u) ||
        (storage->snapshotKeyBytes == nullptr &&
            storage->snapshotKeyByteCapacity != 0u)) return 2u;

    CallbackContext callbackContext{callbackCore, strings, output};
    PortableJsonOutputWriter writer(storage->outputBytes,
        storage->outputCapacity);
    PortableJsonSerializeLimits limits;
    const PortableJsonSerializeResult result = serializePortableJson(*input,
        *callbackCore->objects, *strings, writer,
        PortableJsonSerializeStorageView{storage->traversalFrames,
            storage->traversalFrameCapacity, storage->numberScratch,
            storage->numberScratchCapacity, storage->snapshotEntries,
            storage->snapshotEntryCapacity, storage->snapshotKeyBytes,
            storage->snapshotKeyByteCapacity},
        limits, nullptr, nullptr, nullptr, nullptr,
        invokePortableJsonCallback, &callbackContext);
    output->serializeStatus = static_cast<std::uint8_t>(result.status);
    output->serializeError = static_cast<std::uint8_t>(result.error.code);
    output->callbacksInvoked = result.stats.callbacksInvoked;
    if (result.status == PortableJsonSerializeStatus::Success)
        output->outputLength = result.output.length;
    output->status = result.status == PortableJsonSerializeStatus::Error
        ? 3u : 0u;
    return output->status;
}

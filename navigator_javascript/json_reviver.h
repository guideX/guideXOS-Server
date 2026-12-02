#pragma once

#include "json_serializer.h"

#include <cstddef>
#include <cstdint>

namespace gxos {
namespace javascript {

enum class PortableJsonReviverErrorCode : std::uint8_t {
    None = 0,
    InvalidInput,
    InvalidStorage,
    InvalidHolder,
    InvalidCallable,
    TraversalCapacityExceeded,
    SnapshotEntryCapacityExceeded,
    SnapshotKeyCapacityExceeded,
    ArrayIndexKeyCapacityExceeded,
    JsonNestingLimitExceeded,
    ArrayLengthExceeded,
    ExecutionBudgetExceeded,
    ObjectStoreFailure,
    CallbackUnavailable,
    CallbackUnsupported,
    CallbackFailed,
    MutationFailed,
    InvalidReference,
    ArithmeticOverflow,
};

struct PortableJsonReviverError {
    PortableJsonReviverErrorCode code =
        PortableJsonReviverErrorCode::None;
    PortableObjectErrorCode objectError = PortableObjectErrorCode::None;
    PortableJsonCallbackInvokeStatus callbackStatus =
        PortableJsonCallbackInvokeStatus::Success;
};

enum class PortableJsonReviverStage : std::uint8_t {
    ReadValue = 0,
    VisitChildren,
    InvokeCallback,
};

// A traversal frame contains handles and offsets only. Object property names
// refer into the caller's stable snapshot arena; Array indices refer into the
// caller's per-frame key scratch. No frame owns a native string or container.
struct PortableJsonReviverFrame {
    RuntimeObjectId holder = kInvalidRuntimeObjectId;
    Value value = Value::undefined();
    Value callbackResult = Value::undefined();
    std::size_t keyOffset = 0u;
    std::size_t keyLength = 0u;
    std::size_t parentContainerDepth = 0u;
    std::size_t containerDepth = 0u;
    std::size_t capturedArrayLength = 0u;
    std::size_t nextArrayIndex = 0u;
    std::size_t snapshotEntryStart = 0u;
    std::size_t snapshotEntryCount = 0u;
    std::size_t nextSnapshotEntry = 0u;
    std::size_t snapshotKeyBytesStart = 0u;
    std::size_t snapshotKeyBytesLength = 0u;
    std::size_t returnFrameIndex = static_cast<std::size_t>(-1);
    PortableJsonReviverStage stage = PortableJsonReviverStage::ReadValue;
    bool keyIsArrayIndex = false;
    bool initialized = false;
    bool array = false;
};

struct PortableJsonReviverStorageView {
    PortableJsonReviverFrame* frames = nullptr;
    std::size_t frameCapacity = 0u;
    PortablePropertyKeySnapshotEntry* snapshotEntries = nullptr;
    std::size_t snapshotEntryCapacity = 0u;
    char* snapshotKeyBytes = nullptr;
    std::size_t snapshotKeyByteCapacity = 0u;
    char* arrayIndexKeyBytes = nullptr;
    std::size_t arrayIndexKeyByteCapacity = 0u;
};

struct PortableJsonReviverLimits {
    std::size_t maxNestingDepth = 32u;
    std::size_t maxArrayLength = 1024u;
    std::size_t maxPropertiesPerObject = 256u;
    std::size_t maxSnapshotEntries = 4096u;
    std::size_t maxSnapshotKeyBytes = 256u * 1024u;
    std::size_t maxSteps = 100000u;
};

struct PortableJsonReviverStats {
    std::size_t framesHighWater = 0u;
    std::size_t snapshotEntriesHighWater = 0u;
    std::size_t snapshotKeyBytesHighWater = 0u;
    std::size_t arrayIndexKeyBytesHighWater = 0u;
    std::size_t callbacksAttempted = 0u;
    std::size_t callbacksStarted = 0u;
    std::size_t callbacksCompleted = 0u;
    std::size_t stepsConsumed = 0u;
};

enum class PortableJsonReviverStatus : std::uint8_t {
    Success = 0,
    Error,
};

struct PortableJsonReviverResult {
    PortableJsonReviverStatus status = PortableJsonReviverStatus::Error;
    PortableJsonReviverError error;
    Value value = Value::undefined();
    PortableJsonReviverStats stats;
};

using PortableJsonReviverStepConsumer = bool (*)(void* context);
using PortableJsonReviverCallbackInvoker =
    PortableJsonCallbackInvokeStatus (*)(void* context, Value callable,
        Value receiver, SourceView key, Value valueArgument,
        Value& replacement, bool& callbackStarted);

// Runs the single iterative post-order traversal used by both the hosted
// RuntimeContext adapter and the bounded portable path. The caller creates an
// ordinary root holder with an own empty-string property containing the parsed
// root Value, then supplies that holder here. All traversal state is caller-
// backed and is cleared before this function returns.
PortableJsonReviverResult revivePortableJson(Value reviver,
    RuntimeObjectId rootHolder, PortableObjectStore& objects,
    PortableJsonReviverStorageView storage,
    PortableJsonReviverLimits limits = PortableJsonReviverLimits(),
    PortableJsonReviverStepConsumer stepConsumer = nullptr,
    void* stepContext = nullptr,
    PortableJsonReviverCallbackInvoker callbackInvoker = nullptr,
    void* callbackContext = nullptr);

const char* portableJsonReviverErrorCodeName(
    PortableJsonReviverErrorCode code);

} // namespace javascript
} // namespace gxos

#include "json_reviver.inl"

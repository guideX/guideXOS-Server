#pragma once

namespace gxos {
namespace javascript {

namespace portable_json_reviver_detail {

inline void setError(PortableJsonReviverResult& result,
    PortableJsonReviverErrorCode code)
{
    if (result.error.code == PortableJsonReviverErrorCode::None)
        result.error.code = code;
    result.status = PortableJsonReviverStatus::Error;
}

inline bool consumeStep(PortableJsonReviverResult& result,
    PortableJsonReviverLimits limits,
    PortableJsonReviverStepConsumer consumer, void* context)
{
    if (result.stats.stepsConsumed >= limits.maxSteps) {
        setError(result,
            PortableJsonReviverErrorCode::ExecutionBudgetExceeded);
        return false;
    }
    if (consumer != nullptr && !consumer(context)) {
        setError(result,
            PortableJsonReviverErrorCode::ExecutionBudgetExceeded);
        return false;
    }
    ++result.stats.stepsConsumed;
    return true;
}

inline bool readLiveProperty(PortableObjectStore& objects,
    SourceView key, PortableJsonReviverResult& result,
    PortableJsonReviverLimits limits,
    PortableJsonReviverStepConsumer stepConsumer, void* stepContext,
    RuntimeObjectId holder, Value& value)
{
    value = Value::undefined();
    RuntimeObjectId current = holder;
    const std::size_t prototypeLimit = objects.limits().maxPrototypeDepth;
    for (std::size_t depth = 0u; depth < prototypeLimit; ++depth) {
        if (!consumeStep(result, limits, stepConsumer, stepContext))
            return false;
        bool found = false;
        PortableObjectError objectError;
        if (!objects.getOwnProperty(current, key, value, found,
                objectError)) {
            setError(result,
                PortableJsonReviverErrorCode::ObjectStoreFailure);
            result.error.objectError = objectError.code;
            return false;
        }
        if (found) return true;
        RuntimeObjectId prototype = kInvalidRuntimeObjectId;
        if (!objects.prototypeOf(current, prototype, objectError)) {
            setError(result,
                PortableJsonReviverErrorCode::ObjectStoreFailure);
            result.error.objectError = objectError.code;
            return false;
        }
        if (prototype == kInvalidRuntimeObjectId) return true;
        current = prototype;
    }
    setError(result, PortableJsonReviverErrorCode::ObjectStoreFailure);
    result.error.objectError = PortableObjectErrorCode::PrototypeDepthExceeded;
    return false;
}

inline bool makeArrayIndexKey(PortableJsonReviverStorageView storage,
    std::size_t frameIndex, std::size_t arrayIndex,
    std::size_t& keyLength, PortableJsonReviverResult& result)
{
    keyLength = 0u;
    constexpr std::size_t stride = sizeof(std::size_t) * 3u;
    if (frameIndex > static_cast<std::size_t>(-1) / stride) {
        setError(result, PortableJsonReviverErrorCode::ArithmeticOverflow);
        return false;
    }
    const std::size_t offset = frameIndex * stride;
    if (offset > storage.arrayIndexKeyByteCapacity) {
        setError(result,
            PortableJsonReviverErrorCode::ArrayIndexKeyCapacityExceeded);
        return false;
    }
    const std::size_t available =
        storage.arrayIndexKeyByteCapacity - offset;
    std::size_t digits = 1u;
    for (std::size_t probe = arrayIndex; probe >= 10u; probe /= 10u) {
        if (digits == static_cast<std::size_t>(-1)) {
            setError(result,
                PortableJsonReviverErrorCode::ArithmeticOverflow);
            return false;
        }
        ++digits;
    }
    if (digits > stride || digits > available ||
        (digits != 0u && storage.arrayIndexKeyBytes == nullptr)) {
        setError(result,
            PortableJsonReviverErrorCode::ArrayIndexKeyCapacityExceeded);
        return false;
    }
    char* const bytes = storage.arrayIndexKeyBytes + offset;
    std::size_t remaining = arrayIndex;
    for (std::size_t index = 0u; index < digits; ++index) {
        bytes[index] = static_cast<char>('0' + (remaining % 10u));
        remaining /= 10u;
    }
    for (std::size_t left = 0u, right = digits - 1u;
        left < right; ++left, --right) {
        const char temporary = bytes[left];
        bytes[left] = bytes[right];
        bytes[right] = temporary;
    }
    keyLength = digits;
    return true;
}

inline SourceView frameKey(const PortableJsonReviverFrame& frame,
    std::size_t frameIndex, PortableJsonReviverStorageView storage,
    PortableJsonReviverResult& result)
{
    if (frame.keyLength == 0u) return SourceView(nullptr, 0u);
    if (frame.keyIsArrayIndex) {
        constexpr std::size_t stride = sizeof(std::size_t) * 3u;
        if (frameIndex > static_cast<std::size_t>(-1) / stride) {
            setError(result,
                PortableJsonReviverErrorCode::ArithmeticOverflow);
            return SourceView();
        }
        const std::size_t offset = frameIndex * stride;
        if (storage.arrayIndexKeyBytes == nullptr ||
            offset > storage.arrayIndexKeyByteCapacity ||
            frame.keyLength > storage.arrayIndexKeyByteCapacity - offset) {
            setError(result,
                PortableJsonReviverErrorCode::ArrayIndexKeyCapacityExceeded);
            return SourceView();
        }
        return SourceView(storage.arrayIndexKeyBytes + offset,
            frame.keyLength);
    }
    if (storage.snapshotKeyBytes == nullptr ||
        frame.keyOffset > storage.snapshotKeyByteCapacity ||
        frame.keyLength > storage.snapshotKeyByteCapacity - frame.keyOffset) {
        setError(result,
            PortableJsonReviverErrorCode::SnapshotKeyCapacityExceeded);
        return SourceView();
    }
    return SourceView(storage.snapshotKeyBytes + frame.keyOffset,
        frame.keyLength);
}

} // namespace portable_json_reviver_detail

#if defined(__GNUC__)
__attribute__((noinline))
#endif
inline PortableJsonReviverResult revivePortableJson(Value reviver,
    RuntimeObjectId rootHolder, PortableObjectStore& objects,
    PortableJsonReviverStorageView storage,
    PortableJsonReviverLimits limits,
    PortableJsonReviverStepConsumer stepConsumer, void* stepContext,
    PortableJsonReviverCallbackInvoker callbackInvoker,
    void* callbackContext)
{
    using namespace portable_json_reviver_detail;
    PortableJsonReviverResult result;
    if (!reviver.isFunction()) {
        setError(result, PortableJsonReviverErrorCode::InvalidCallable);
        return result;
    }
    if (!objects.configured() || storage.frames == nullptr ||
        (storage.snapshotEntries == nullptr &&
            storage.snapshotEntryCapacity != 0u) ||
        (storage.snapshotKeyBytes == nullptr &&
            storage.snapshotKeyByteCapacity != 0u) ||
        (storage.arrayIndexKeyBytes == nullptr &&
            storage.arrayIndexKeyByteCapacity != 0u)) {
        setError(result, PortableJsonReviverErrorCode::InvalidStorage);
        return result;
    }
    if (storage.frameCapacity == 0u) {
        setError(result,
            PortableJsonReviverErrorCode::TraversalCapacityExceeded);
        return result;
    }
    if (callbackInvoker == nullptr) {
        setError(result, PortableJsonReviverErrorCode::CallbackUnavailable);
        return result;
    }
    PortableObjectError validationError;
    if (!objects.validObject(rootHolder, validationError)) {
        setError(result, PortableJsonReviverErrorCode::InvalidHolder);
        result.error.objectError = validationError.code;
        return result;
    }
    bool hasRootValue = false;
    if (!objects.hasOwnProperty(rootHolder, SourceView(nullptr, 0u),
            hasRootValue, validationError) || !hasRootValue) {
        setError(result, PortableJsonReviverErrorCode::InvalidHolder);
        result.error.objectError = validationError.code;
        return result;
    }

    std::size_t frameCount = 1u;
    std::size_t snapshotEntryUsed = 0u;
    std::size_t snapshotKeyBytesUsed = 0u;
    std::size_t arrayIndexBytesWritten = 0u;
    result.stats.framesHighWater = 1u;
    storage.frames[0] = PortableJsonReviverFrame();
    storage.frames[0].holder = rootHolder;

    while (frameCount != 0u &&
        result.error.code == PortableJsonReviverErrorCode::None) {
        const std::size_t frameIndex = frameCount - 1u;
        PortableJsonReviverFrame& frame = storage.frames[frameIndex];

        if (frame.stage == PortableJsonReviverStage::ReadValue) {
            if (!consumeStep(result, limits, stepConsumer, stepContext))
                break;
            const SourceView key = frameKey(frame, frameIndex, storage,
                result);
            if (result.error.code != PortableJsonReviverErrorCode::None)
                break;
            if (!readLiveProperty(objects, key, result, limits,
                    stepConsumer, stepContext, frame.holder, frame.value))
                break;
            frame.initialized = true;
            if (frame.value.isObject()) {
                const RuntimeObjectId container = frame.value.objectId();
                PortableObjectError objectError;
                bool array = false;
                if (!objects.isArray(container, array, objectError)) {
                    setError(result,
                        PortableJsonReviverErrorCode::InvalidReference);
                    result.error.objectError = objectError.code;
                    break;
                }
                if (frame.parentContainerDepth >= limits.maxNestingDepth) {
                    setError(result,
                        PortableJsonReviverErrorCode::JsonNestingLimitExceeded);
                    break;
                }
                frame.containerDepth = frame.parentContainerDepth + 1u;
                frame.array = array;
                if (array) {
                    if (!objects.arrayLength(container,
                            frame.capturedArrayLength, objectError)) {
                        setError(result,
                            PortableJsonReviverErrorCode::ObjectStoreFailure);
                        result.error.objectError = objectError.code;
                        break;
                    }
                    if (frame.capturedArrayLength > limits.maxArrayLength) {
                        setError(result,
                            PortableJsonReviverErrorCode::ArrayLengthExceeded);
                        break;
                    }
                } else {
                    frame.snapshotEntryStart = snapshotEntryUsed;
                    frame.snapshotKeyBytesStart = snapshotKeyBytesUsed;
                    if (snapshotEntryUsed > limits.maxSnapshotEntries ||
                        snapshotKeyBytesUsed > limits.maxSnapshotKeyBytes) {
                        setError(result,
                            PortableJsonReviverErrorCode::ArithmeticOverflow);
                        break;
                    }
                    const std::size_t entryLimit =
                        storage.snapshotEntryCapacity <
                            limits.maxSnapshotEntries
                        ? storage.snapshotEntryCapacity
                        : limits.maxSnapshotEntries;
                    const std::size_t byteLimit =
                        storage.snapshotKeyByteCapacity <
                            limits.maxSnapshotKeyBytes
                        ? storage.snapshotKeyByteCapacity
                        : limits.maxSnapshotKeyBytes;
                    const std::size_t remainingEntries = entryLimit -
                        snapshotEntryUsed;
                    const std::size_t remainingBytes = byteLimit -
                        snapshotKeyBytesUsed;
                    PortablePropertyKeySnapshotEntry* entries =
                        storage.snapshotEntries == nullptr
                            ? nullptr
                            : storage.snapshotEntries + snapshotEntryUsed;
                    char* keyBytes = storage.snapshotKeyBytes == nullptr
                        ? nullptr
                        : storage.snapshotKeyBytes + snapshotKeyBytesUsed;
                    std::size_t snapshotCount = 0u;
                    std::size_t snapshotBytes = 0u;
                    if (!objects.snapshotOwnEnumerableStringProperties(
                            container, entries, remainingEntries, keyBytes,
                            remainingBytes, snapshotCount, snapshotBytes,
                            objectError)) {
                        if (objectError.code ==
                                PortableObjectErrorCode::PropertyCapacityExceeded) {
                            setError(result,
                                PortableJsonReviverErrorCode::SnapshotEntryCapacityExceeded);
                        } else if (objectError.code ==
                                PortableObjectErrorCode::NameStorageExhausted) {
                            setError(result,
                                PortableJsonReviverErrorCode::SnapshotKeyCapacityExceeded);
                        } else {
                            setError(result,
                                PortableJsonReviverErrorCode::ObjectStoreFailure);
                            result.error.objectError = objectError.code;
                        }
                        break;
                    }
                    if (snapshotCount > entryLimit - snapshotEntryUsed ||
                        snapshotBytes > byteLimit - snapshotKeyBytesUsed) {
                        setError(result,
                            PortableJsonReviverErrorCode::ArithmeticOverflow);
                        break;
                    }
                    const std::size_t snapshotEntriesHighWater =
                        snapshotEntryUsed + snapshotCount;
                    const std::size_t snapshotKeyBytesHighWater =
                        snapshotKeyBytesUsed + snapshotBytes;
                    if (result.stats.snapshotEntriesHighWater <
                            snapshotEntriesHighWater)
                        result.stats.snapshotEntriesHighWater =
                            snapshotEntriesHighWater;
                    if (result.stats.snapshotKeyBytesHighWater <
                            snapshotKeyBytesHighWater)
                        result.stats.snapshotKeyBytesHighWater =
                            snapshotKeyBytesHighWater;
                    if (snapshotCount > limits.maxPropertiesPerObject) {
                        setError(result,
                            PortableJsonReviverErrorCode::SnapshotEntryCapacityExceeded);
                        break;
                    }
                    // JS110 charges one execution step for every own property
                    // observed while taking an object-key snapshot, including
                    // non-enumerable and symbol properties that are excluded
                    // from the final string-key list.
                    std::size_t ownPropertyCount = 0u;
                    for (std::size_t ordinal = 0u;; ++ordinal) {
                        PortablePropertyEntry property;
                        bool found = false;
                        if (!objects.getOwnPropertyAt(container, ordinal,
                                property, found, objectError)) {
                            setError(result,
                                PortableJsonReviverErrorCode::ObjectStoreFailure);
                            result.error.objectError = objectError.code;
                            break;
                        }
                        if (!found) break;
                        if (ownPropertyCount == static_cast<std::size_t>(-1) ||
                            ownPropertyCount >= limits.maxPropertiesPerObject) {
                            setError(result,
                                PortableJsonReviverErrorCode::SnapshotEntryCapacityExceeded);
                            break;
                        }
                        ++ownPropertyCount;
                        if (!consumeStep(result, limits, stepConsumer,
                                stepContext)) break;
                    }
                    if (result.error.code !=
                        PortableJsonReviverErrorCode::None) break;
                    frame.snapshotEntryCount = snapshotCount;
                    frame.snapshotKeyBytesLength = snapshotBytes;
                    snapshotEntryUsed += snapshotCount;
                    snapshotKeyBytesUsed += snapshotBytes;
                }
            }
            frame.stage = PortableJsonReviverStage::VisitChildren;
        }

        if (frame.stage == PortableJsonReviverStage::VisitChildren) {
            bool hasChild = false;
            PortableJsonReviverFrame child;
            child.snapshotEntryStart = snapshotEntryUsed;
            child.snapshotKeyBytesStart = snapshotKeyBytesUsed;
            child.returnFrameIndex = frameIndex;
            if (frame.value.isObject() && frame.array &&
                frame.nextArrayIndex < frame.capturedArrayLength) {
                if (frameCount >= storage.frameCapacity) {
                    setError(result,
                        PortableJsonReviverErrorCode::TraversalCapacityExceeded);
                    break;
                }
                const std::size_t arrayIndex = frame.nextArrayIndex++;
                child.holder = frame.value.objectId();
                child.parentContainerDepth = frame.containerDepth;
                child.keyIsArrayIndex = true;
                if (!makeArrayIndexKey(storage, frameCount, arrayIndex,
                        child.keyLength, result)) break;
                constexpr std::size_t stride = sizeof(std::size_t) * 3u;
                const std::size_t offset = frameCount * stride;
                if (offset <= storage.arrayIndexKeyByteCapacity &&
                    child.keyLength <=
                        storage.arrayIndexKeyByteCapacity - offset &&
                    arrayIndexBytesWritten < offset + child.keyLength)
                    arrayIndexBytesWritten = offset + child.keyLength;
                if (result.stats.arrayIndexKeyBytesHighWater <
                        offset + child.keyLength)
                    result.stats.arrayIndexKeyBytesHighWater =
                        offset + child.keyLength;
                hasChild = true;
            } else if (frame.value.isObject() && !frame.array &&
                frame.nextSnapshotEntry < frame.snapshotEntryCount) {
                if (frameCount >= storage.frameCapacity) {
                    setError(result,
                        PortableJsonReviverErrorCode::TraversalCapacityExceeded);
                    break;
                }
                if (frame.snapshotEntryStart >
                        storage.snapshotEntryCapacity ||
                    frame.nextSnapshotEntry >=
                        frame.snapshotEntryCount ||
                    frame.snapshotEntryStart >
                        static_cast<std::size_t>(-1) -
                            frame.nextSnapshotEntry) {
                    setError(result,
                        PortableJsonReviverErrorCode::InvalidStorage);
                    break;
                }
                const std::size_t entryIndex = frame.snapshotEntryStart +
                    frame.nextSnapshotEntry++;
                if (entryIndex >= storage.snapshotEntryCapacity) {
                    setError(result,
                        PortableJsonReviverErrorCode::InvalidStorage);
                    break;
                }
                const PortablePropertyKeySnapshotEntry& entry =
                    storage.snapshotEntries[entryIndex];
                if (entry.byteOffset > frame.snapshotKeyBytesLength ||
                    entry.byteLength > frame.snapshotKeyBytesLength -
                        entry.byteOffset ||
                    frame.snapshotKeyBytesStart >
                        static_cast<std::size_t>(-1) - entry.byteOffset) {
                    setError(result,
                        PortableJsonReviverErrorCode::InvalidStorage);
                    break;
                }
                child.holder = frame.value.objectId();
                child.parentContainerDepth = frame.containerDepth;
                child.keyOffset = frame.snapshotKeyBytesStart +
                    entry.byteOffset;
                child.keyLength = entry.byteLength;
                hasChild = true;
            }

            if (hasChild) {
                if (!consumeStep(result, limits, stepConsumer, stepContext))
                    break;
                if (frameCount == static_cast<std::size_t>(-1)) {
                    setError(result,
                        PortableJsonReviverErrorCode::ArithmeticOverflow);
                    break;
                }
                storage.frames[frameCount] = child;
                ++frameCount;
                if (result.stats.framesHighWater < frameCount)
                    result.stats.framesHighWater = frameCount;
                continue;
            }
            frame.stage = PortableJsonReviverStage::InvokeCallback;
        }

        if (frame.stage == PortableJsonReviverStage::InvokeCallback) {
            const SourceView key = frameKey(frame, frameIndex, storage,
                result);
            if (result.error.code != PortableJsonReviverErrorCode::None)
                break;
            Value replacement = Value::undefined();
            bool callbackStarted = false;
            ++result.stats.callbacksAttempted;
            const PortableJsonCallbackInvokeStatus callbackStatus =
                callbackInvoker(callbackContext, reviver,
                    Value::object(frame.holder), key, frame.value,
                    replacement, callbackStarted);
            if (callbackStarted) ++result.stats.callbacksStarted;
            if (callbackStatus != PortableJsonCallbackInvokeStatus::Success) {
                result.error.callbackStatus = callbackStatus;
                setError(result,
                    callbackStatus ==
                            PortableJsonCallbackInvokeStatus::Unsupported
                        ? PortableJsonReviverErrorCode::CallbackUnsupported
                        : PortableJsonReviverErrorCode::CallbackFailed);
                break;
            }
            ++result.stats.callbacksCompleted;
            frame.callbackResult = replacement;
            PortableObjectError objectError;
            if (replacement.isUndefined()) {
                bool deleted = false;
                if (!objects.deleteOwnProperty(frame.holder, key, deleted,
                        objectError)) {
                    setError(result,
                        PortableJsonReviverErrorCode::MutationFailed);
                    result.error.objectError = objectError.code;
                    break;
                }
            } else if (!objects.setOwnProperty(frame.holder, key,
                    replacement, objectError, 0x07u)) {
                setError(result,
                    PortableJsonReviverErrorCode::MutationFailed);
                result.error.objectError = objectError.code;
                break;
            }

            const bool isRoot = frameIndex == 0u;
            const Value rootResult = frame.callbackResult;
            const std::size_t returnFrameIndex = frame.returnFrameIndex;
            if (frame.snapshotEntryStart > snapshotEntryUsed ||
                frame.snapshotKeyBytesStart > snapshotKeyBytesUsed) {
                setError(result,
                    PortableJsonReviverErrorCode::InvalidStorage);
                break;
            }
            snapshotEntryUsed = frame.snapshotEntryStart;
            snapshotKeyBytesUsed = frame.snapshotKeyBytesStart;
            storage.frames[frameIndex] = PortableJsonReviverFrame();
            --frameCount;
            if (isRoot) {
                result.value = rootResult;
                result.status = PortableJsonReviverStatus::Success;
                break;
            }
            if (frameCount == 0u ||
                returnFrameIndex != frameCount - 1u) {
                setError(result,
                    PortableJsonReviverErrorCode::InvalidStorage);
                break;
            }
        }
    }

    if (result.error.code != PortableJsonReviverErrorCode::None) {
        result.status = PortableJsonReviverStatus::Error;
        result.value = Value::undefined();
    } else if (result.status != PortableJsonReviverStatus::Success) {
        setError(result, PortableJsonReviverErrorCode::InvalidInput);
        result.value = Value::undefined();
    }

    // Clear all used frames and key material before returning so a reused
    // caller arena cannot expose stale handles or prior property names.
    for (std::size_t index = 0u; index < result.stats.framesHighWater;
        ++index) {
        storage.frames[index] = PortableJsonReviverFrame();
    }
    if (storage.snapshotEntries != nullptr) {
        for (std::size_t index = 0u;
            index < result.stats.snapshotEntriesHighWater; ++index) {
            storage.snapshotEntries[index] =
                PortablePropertyKeySnapshotEntry();
        }
    }
    if (storage.snapshotKeyBytes != nullptr) {
        for (std::size_t index = 0u;
            index < result.stats.snapshotKeyBytesHighWater; ++index) {
            storage.snapshotKeyBytes[index] = '\0';
        }
    }
    if (storage.arrayIndexKeyBytes != nullptr) {
        for (std::size_t index = 0u; index < arrayIndexBytesWritten; ++index)
            storage.arrayIndexKeyBytes[index] = '\0';
    }
    return result;
}

inline const char* portableJsonReviverErrorCodeName(
    PortableJsonReviverErrorCode code)
{
    switch (code) {
    case PortableJsonReviverErrorCode::None: return "None";
    case PortableJsonReviverErrorCode::InvalidInput: return "InvalidInput";
    case PortableJsonReviverErrorCode::InvalidStorage: return "InvalidStorage";
    case PortableJsonReviverErrorCode::InvalidHolder: return "InvalidHolder";
    case PortableJsonReviverErrorCode::InvalidCallable: return "InvalidCallable";
    case PortableJsonReviverErrorCode::TraversalCapacityExceeded:
        return "TraversalCapacityExceeded";
    case PortableJsonReviverErrorCode::SnapshotEntryCapacityExceeded:
        return "SnapshotEntryCapacityExceeded";
    case PortableJsonReviverErrorCode::SnapshotKeyCapacityExceeded:
        return "SnapshotKeyCapacityExceeded";
    case PortableJsonReviverErrorCode::ArrayIndexKeyCapacityExceeded:
        return "ArrayIndexKeyCapacityExceeded";
    case PortableJsonReviverErrorCode::JsonNestingLimitExceeded:
        return "JsonNestingLimitExceeded";
    case PortableJsonReviverErrorCode::ArrayLengthExceeded:
        return "ArrayLengthExceeded";
    case PortableJsonReviverErrorCode::ExecutionBudgetExceeded:
        return "ExecutionBudgetExceeded";
    case PortableJsonReviverErrorCode::ObjectStoreFailure:
        return "ObjectStoreFailure";
    case PortableJsonReviverErrorCode::CallbackUnavailable:
        return "CallbackUnavailable";
    case PortableJsonReviverErrorCode::CallbackUnsupported:
        return "CallbackUnsupported";
    case PortableJsonReviverErrorCode::CallbackFailed:
        return "CallbackFailed";
    case PortableJsonReviverErrorCode::MutationFailed:
        return "MutationFailed";
    case PortableJsonReviverErrorCode::InvalidReference:
        return "InvalidReference";
    case PortableJsonReviverErrorCode::ArithmeticOverflow:
        return "ArithmeticOverflow";
    }
    return "InvalidInput";
}

} // namespace javascript
} // namespace gxos

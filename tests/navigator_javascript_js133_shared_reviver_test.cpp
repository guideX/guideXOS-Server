#include "navigator_javascript/json_reviver.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using namespace gxos::javascript;

namespace {

int checks = 0;
int failures = 0;

void expect(bool condition, const char* description)
{
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
}

SourceView view(const char* text)
{
    std::size_t length = 0u;
    while (text[length] != '\0') ++length;
    return SourceView(text, length);
}

bool equals(SourceView text, const char* expected)
{
    const SourceView other = view(expected);
    if (text.length != other.length) return false;
    for (std::size_t index = 0u; index < text.length; ++index)
        if (text.data[index] != other.data[index]) return false;
    return true;
}

struct Fixture {
    std::vector<PortableObjectRecord> objectRecords{128u};
    std::vector<PortablePropertyRecord> propertyRecords{512u};
    std::vector<PortableArrayElementRecord> arrayRecords{256u};
    std::vector<char> propertyNames = std::vector<char>(32768u);
    PortableObjectStore objects;
    PortableObjectError error;

    Fixture()
    {
        PortableObjectLimits limits;
        limits.maxObjects = objectRecords.size();
        limits.maxProperties = propertyRecords.size();
        limits.maxPropertiesPerObject = 64u;
        limits.maxPropertyNameLength = 256u;
        limits.maxPropertyNameBytes = propertyNames.size();
        limits.maxArrayElements = arrayRecords.size();
        limits.maxTotalArrayElements = arrayRecords.size();
        limits.maxArrayIndex = arrayRecords.size() - 1u;
        limits.maxArrayLength = arrayRecords.size();
        expect(objects.configure(PortableObjectStorageView{
                objectRecords.data(), objectRecords.size(),
                propertyRecords.data(), propertyRecords.size(),
                arrayRecords.data(), arrayRecords.size(), propertyNames.data(),
                propertyNames.size()}, limits, 1u, error),
            "portable object store configures");
    }

    RuntimeObjectId object()
    {
        RuntimeObjectId result = kInvalidRuntimeObjectId;
        expect(objects.createObject(kInvalidRuntimeObjectId, result, error),
            "object allocation succeeds");
        return result;
    }

    RuntimeObjectId array(std::size_t length)
    {
        RuntimeObjectId result = kInvalidRuntimeObjectId;
        expect(objects.createArray(length, kInvalidRuntimeObjectId, result,
                error), "Array allocation succeeds");
        return result;
    }

    void set(RuntimeObjectId target, const char* key, Value value,
        std::uint8_t attributes = 0x07u)
    {
        expect(objects.setOwnProperty(target, view(key), value, error,
                attributes), "property write succeeds");
    }

    void setElement(RuntimeObjectId target, std::size_t index, Value value)
    {
        expect(objects.setArrayElement(target, index, value, error),
            "Array element write succeeds");
    }
};

struct Storage {
    std::vector<PortableJsonReviverFrame> frames{40u};
    std::vector<PortablePropertyKeySnapshotEntry> entries{128u};
    std::vector<char> keyBytes = std::vector<char>(4096u);
    std::vector<char> arrayIndexBytes = std::vector<char>(
        40u * sizeof(std::size_t) * 3u);

    PortableJsonReviverStorageView view()
    {
        return PortableJsonReviverStorageView{frames.data(), frames.size(),
            entries.data(), entries.size(), keyBytes.data(), keyBytes.size(),
            arrayIndexBytes.data(), arrayIndexBytes.size()};
    }

    bool cleared() const
    {
        for (const PortableJsonReviverFrame& frame : frames)
            if (frame.holder != kInvalidRuntimeObjectId ||
                frame.value.type() != ValueType::Undefined ||
                frame.callbackResult.type() != ValueType::Undefined)
                return false;
        for (const PortablePropertyKeySnapshotEntry& entry : entries)
            if (entry.byteOffset != 0u || entry.byteLength != 0u ||
                entry.attributes != 0u) return false;
        for (char byte : keyBytes) if (byte != '\0') return false;
        for (char byte : arrayIndexBytes) if (byte != '\0') return false;
        return true;
    }
};

enum class CallbackMode {
    Identity,
    SnapshotMutation,
    ArrayMutation,
    ReplacePropertyKinds,
    ReplaceRoot,
    DeleteRoot,
    FailOnB,
    Unsupported,
};

struct CallbackState {
    Fixture* fixture = nullptr;
    CallbackMode mode = CallbackMode::Identity;
    RuntimeObjectId target = kInvalidRuntimeObjectId;
    RuntimeObjectId array = kInvalidRuntimeObjectId;
    RuntimeObjectId replacementObject = kInvalidRuntimeObjectId;
    RuntimeObjectId replacementArray = kInvalidRuntimeObjectId;
    std::vector<std::string> keys;
    std::vector<Value> values;
    std::vector<RuntimeObjectId> receivers;
    std::size_t failOnAttempt = 0u;
};

PortableJsonCallbackInvokeStatus invoke(void* opaque, Value callable,
    Value receiver, SourceView key, Value valueArgument, Value& replacement,
    bool& callbackStarted)
{
    CallbackState* state = static_cast<CallbackState*>(opaque);
    if (state == nullptr || state->fixture == nullptr ||
        !callable.isFunction())
        return PortableJsonCallbackInvokeStatus::Unsupported;
    callbackStarted = true;
    state->keys.emplace_back(key.data == nullptr ? "" :
        std::string(key.data, key.length));
    state->values.push_back(valueArgument);
    state->receivers.push_back(receiver.isObject()
        ? receiver.objectId() : kInvalidRuntimeObjectId);

    if (state->mode == CallbackMode::Unsupported)
        return PortableJsonCallbackInvokeStatus::Unsupported;
    if (state->mode == CallbackMode::FailOnB && equals(key, "b"))
        return PortableJsonCallbackInvokeStatus::Failed;

    if (state->mode == CallbackMode::SnapshotMutation && equals(key, "2")) {
        state->fixture->set(state->target, "a", Value::number(99.0));
        bool deleted = false;
        expect(state->fixture->objects.deleteOwnProperty(state->target,
                view("10"), deleted, state->fixture->error) && deleted,
            "callback deletes a later snapshotted key");
        state->fixture->set(state->target, "new", Value::number(77.0));
    }
    if (state->mode == CallbackMode::ArrayMutation && equals(key, "0")) {
        state->fixture->setElement(state->array, 2u, Value::number(9.0));
        bool deleted = false;
        expect(state->fixture->objects.deleteArrayElement(state->array, 1u,
                deleted, state->fixture->error) && deleted,
            "callback creates a later Array hole");
    }
    if (state->mode == CallbackMode::ReplaceRoot && equals(key, "")) {
        replacement = Value::number(7.0);
        return PortableJsonCallbackInvokeStatus::Success;
    }
    if (state->mode == CallbackMode::DeleteRoot && equals(key, "")) {
        replacement = Value::undefined();
        return PortableJsonCallbackInvokeStatus::Success;
    }
    if (state->mode == CallbackMode::FailOnB && equals(key, "a")) {
        state->fixture->set(state->target, "sideEffect", Value::number(55.0));
        replacement = Value::number(11.0);
        return PortableJsonCallbackInvokeStatus::Success;
    }
    if (state->mode == CallbackMode::ArrayMutation && equals(key, "2")) {
        replacement = Value::undefined();
        return PortableJsonCallbackInvokeStatus::Success;
    }
    if (state->mode == CallbackMode::ReplacePropertyKinds) {
        if (equals(key, "obj"))
            replacement = Value::object(state->replacementObject);
        else if (equals(key, "arr"))
            replacement = Value::object(state->replacementArray);
        else if (equals(key, "fn"))
            replacement = Value::function(77u);
        else
            replacement = valueArgument;
        return PortableJsonCallbackInvokeStatus::Success;
    }
    replacement = valueArgument;
    return PortableJsonCallbackInvokeStatus::Success;
}

PortableJsonReviverResult run(Fixture& fixture, Storage& storage,
    RuntimeObjectId rootHolder, CallbackState& callbacks,
    PortableJsonReviverLimits limits = PortableJsonReviverLimits())
{
    callbacks.fixture = &fixture;
    return revivePortableJson(Value::function(1u), rootHolder,
        fixture.objects, storage.view(), limits, nullptr, nullptr, invoke,
        &callbacks);
}

RuntimeObjectId rootHolder(Fixture& fixture, Value root)
{
    const RuntimeObjectId holder = fixture.object();
    fixture.set(holder, "", root);
    return holder;
}

bool hasOwn(Fixture& fixture, RuntimeObjectId object, const char* key)
{
    bool found = false;
    return fixture.objects.hasOwnProperty(object, view(key), found,
            fixture.error) && found;
}

bool numberEquals(Value value, double expected)
{
    return value.isNumber() && value.numberValue() == expected;
}

void testPrimitiveRootAndRootContract()
{
    Fixture fixture;
    Storage storage;
    CallbackState callbacks;
    const RuntimeObjectId holder = rootHolder(fixture, Value::number(3.0));
    const PortableJsonReviverResult result = run(fixture, storage, holder,
        callbacks);
    expect(result.status == PortableJsonReviverStatus::Success &&
            numberEquals(result.value, 3.0),
        "primitive root is returned from its callback");
    expect(callbacks.keys == std::vector<std::string>{""} &&
            callbacks.receivers == std::vector<RuntimeObjectId>{holder},
        "root callback receives the empty key and root holder");
    expect(storage.cleared(), "successful traversal clears caller storage");

    const RuntimeObjectId invalidHolder = fixture.object();
    CallbackState missingRoot;
    const PortableJsonReviverResult invalid = run(fixture, storage,
        invalidHolder, missingRoot);
    expect(invalid.status == PortableJsonReviverStatus::Error &&
            invalid.error.code == PortableJsonReviverErrorCode::InvalidHolder &&
            missingRoot.keys.empty(),
        "holder without its own empty-string property is rejected");
}

void testPostOrderAndIndependentTrace()
{
    Fixture fixture;
    const RuntimeObjectId inner = fixture.object();
    fixture.set(inner, "x", Value::number(1.0));
    const RuntimeObjectId array = fixture.array(2u);
    fixture.setElement(array, 0u, Value::object(inner));
    fixture.setElement(array, 1u, Value::number(2.0));
    const RuntimeObjectId nested = fixture.object();
    fixture.set(nested, "arr", Value::object(array));
    fixture.set(nested, "q", Value::number(3.0));
    const RuntimeObjectId root = fixture.object();
    fixture.set(root, "nested", Value::object(nested));
    fixture.set(root, "p", Value::number(4.0));
    const RuntimeObjectId holder = rootHolder(fixture, Value::object(root));
    Storage storage;
    CallbackState callbacks;
    const PortableJsonReviverResult result = run(fixture, storage, holder,
        callbacks);
    const std::vector<std::string> expected{
        "x", "0", "1", "arr", "q", "nested", "p", ""};
    const std::vector<RuntimeObjectId> expectedReceivers{
        inner, array, array, nested, nested, root, root, holder};
    expect(result.status == PortableJsonReviverStatus::Success &&
            result.value.isObject() && result.value.objectId() == root,
        "mixed nested root retains its original identity");
    expect(callbacks.keys == expected,
        "independent expected trace proves iterative post-order");
    expect(callbacks.receivers == expectedReceivers,
        "callbacks receive the holder that owns each visited key");
    expect(result.stats.callbacksCompleted == expected.size(),
        "every nested value and the root receives one callback");
    expect(storage.cleared(), "nested traversal clears all arenas");
}

void testSnapshotAndLiveRead()
{
    Fixture fixture;
    const RuntimeObjectId object = fixture.object();
    fixture.set(object, "10", Value::number(10.0));
    fixture.set(object, "2", Value::number(2.0));
    fixture.set(object, "a", Value::number(1.0));
    fixture.set(object, "b", Value::number(4.0));
    const RuntimeObjectId holder = rootHolder(fixture, Value::object(object));
    Storage storage;
    CallbackState callbacks;
    callbacks.mode = CallbackMode::SnapshotMutation;
    callbacks.target = object;
    const PortableJsonReviverResult result = run(fixture, storage, holder,
        callbacks);
    const std::vector<std::string> expected{"2", "10", "a", "b", ""};
    expect(result.status == PortableJsonReviverStatus::Success &&
            callbacks.keys == expected &&
            result.stats.snapshotEntriesHighWater == 4u &&
            result.stats.snapshotKeyBytesHighWater == 5u,
        "snapshot keeps ECMAScript integer/string key order and excludes new keys");
    expect(callbacks.values.size() == expected.size() &&
            callbacks.values[1].isUndefined() &&
            numberEquals(callbacks.values[2], 99.0),
        "later deleted key is live-read as undefined and changed key is live-read");
    Value value;
    bool found = false;
    expect(fixture.objects.getOwnProperty(object, view("a"), value, found,
                fixture.error) && found && numberEquals(value, 99.0),
        "live-read replacement mutation is retained");
    expect(!hasOwn(fixture, object, "10") && hasOwn(fixture, object, "new"),
        "deletion remains applied and new key is absent from traversal");
    expect(storage.cleared(), "snapshot traversal clears copied key bytes");
}

void testArrayHolesAndLength()
{
    Fixture fixture;
    const RuntimeObjectId array = fixture.array(3u);
    fixture.setElement(array, 0u, Value::number(1.0));
    fixture.setElement(array, 1u, Value::number(2.0));
    fixture.setElement(array, 2u, Value::number(3.0));
    const RuntimeObjectId holder = rootHolder(fixture, Value::object(array));
    Storage storage;
    CallbackState callbacks;
    callbacks.mode = CallbackMode::ArrayMutation;
    callbacks.array = array;
    const PortableJsonReviverResult result = run(fixture, storage, holder,
        callbacks);
    const std::vector<std::string> expected{"0", "1", "2", ""};
    std::size_t length = 0u;
    bool index1 = true;
    bool index2 = true;
    expect(result.status == PortableJsonReviverStatus::Success &&
            callbacks.keys == expected,
        "Array callback keys follow captured logical length");
    expect(callbacks.values.size() == 4u &&
            callbacks.values[1].isUndefined() &&
            numberEquals(callbacks.values[2], 9.0),
        "deleted future index is read live and later mutation is observed");
    expect(fixture.objects.arrayLength(array, length, fixture.error) &&
            length == 3u &&
            fixture.objects.hasOwnArrayElement(array, 1u, index1,
                fixture.error) && !index1 &&
            fixture.objects.hasOwnArrayElement(array, 2u, index2,
                fixture.error) && !index2,
        "deletion creates holes without shrinking Array length");
    expect(storage.cleared(), "Array traversal clears index scratch");
}

void testRootReplacementAndDeletion()
{
    for (CallbackMode mode : {CallbackMode::ReplaceRoot,
            CallbackMode::DeleteRoot}) {
        Fixture fixture;
        Storage storage;
        CallbackState callbacks;
        callbacks.mode = mode;
        const RuntimeObjectId holder = rootHolder(fixture,
            Value::number(5.0));
        const PortableJsonReviverResult result = run(fixture, storage,
            holder, callbacks);
        if (mode == CallbackMode::ReplaceRoot) {
            Value root;
            bool found = false;
            expect(result.status == PortableJsonReviverStatus::Success &&
                    numberEquals(result.value, 7.0) &&
                    fixture.objects.getOwnProperty(holder, view(""), root,
                        found, fixture.error) && found &&
                    numberEquals(root, 7.0),
                "root replacement updates wrapper and returned value");
        } else {
            expect(result.status == PortableJsonReviverStatus::Success &&
                    result.value.isUndefined() && !hasOwn(fixture, holder, ""),
                "root deletion returns undefined and removes wrapper key");
        }
        expect(storage.cleared(), "root completion clears traversal state");
    }
}

void testObjectArrayAndFunctionReplacementIdentity()
{
    Fixture fixture;
    const RuntimeObjectId originalNested = fixture.object();
    fixture.set(originalNested, "leaf", Value::number(1.0));
    const RuntimeObjectId root = fixture.object();
    fixture.set(root, "obj", Value::object(originalNested));
    fixture.set(root, "arr", Value::number(2.0));
    fixture.set(root, "fn", Value::number(3.0));
    const RuntimeObjectId replacementObject = fixture.object();
    const RuntimeObjectId replacementArray = fixture.array(1u);
    fixture.setElement(replacementArray, 0u, Value::number(9.0));
    const RuntimeObjectId holder = rootHolder(fixture, Value::object(root));
    Storage storage;
    CallbackState callbacks;
    callbacks.mode = CallbackMode::ReplacePropertyKinds;
    callbacks.replacementObject = replacementObject;
    callbacks.replacementArray = replacementArray;

    const PortableJsonReviverResult result = run(fixture, storage, holder,
        callbacks);
    Value objectValue;
    Value arrayValue;
    Value functionValue;
    bool foundObject = false;
    bool foundArray = false;
    bool foundFunction = false;
    bool isArray = false;
    PortableObjectError objectError;
    expect(result.status == PortableJsonReviverStatus::Success &&
            callbacks.keys ==
                std::vector<std::string>{"leaf", "obj", "arr", "fn", ""},
        "replacement callbacks retain independent post-order visitation");
    expect(fixture.objects.getOwnProperty(root, view("obj"), objectValue,
                foundObject, fixture.error) && foundObject &&
            objectValue.isObject() &&
            objectValue.objectId() == replacementObject,
        "object replacement preserves the returned identity");
    expect(fixture.objects.getOwnProperty(root, view("arr"), arrayValue,
                foundArray, fixture.error) && foundArray &&
            arrayValue.isObject() &&
            arrayValue.objectId() == replacementArray &&
            fixture.objects.isArray(replacementArray, isArray, objectError) &&
            isArray,
        "Array replacement preserves the returned identity and kind");
    expect(fixture.objects.getOwnProperty(root, view("fn"), functionValue,
                foundFunction, fixture.error) && foundFunction &&
            functionValue.isFunction() && functionValue.functionId() == 77u,
        "function replacement preserves the callable reference");
    expect(storage.cleared(), "replacement traversal clears caller state");
}

void testAbruptCompletionPreservesEffects()
{
    Fixture fixture;
    const RuntimeObjectId object = fixture.object();
    fixture.set(object, "a", Value::number(1.0));
    fixture.set(object, "b", Value::number(2.0));
    const RuntimeObjectId holder = rootHolder(fixture, Value::object(object));
    Storage storage;
    CallbackState callbacks;
    callbacks.mode = CallbackMode::FailOnB;
    callbacks.target = object;
    const PortableJsonReviverResult result = run(fixture, storage, holder,
        callbacks);
    Value value;
    bool found = false;
    expect(result.status == PortableJsonReviverStatus::Error &&
            result.error.code == PortableJsonReviverErrorCode::CallbackFailed &&
            result.error.callbackStatus ==
                PortableJsonCallbackInvokeStatus::Failed,
        "callback failure propagates as a typed abrupt completion");
    expect(callbacks.keys == std::vector<std::string>{"a", "b"} &&
            result.stats.callbacksCompleted == 1u,
        "no callback runs after abrupt completion");
    expect(fixture.objects.getOwnProperty(object, view("a"), value, found,
                fixture.error) && found && numberEquals(value, 11.0) &&
            hasOwn(fixture, object, "sideEffect"),
        "earlier replacement and callback side effect remain valid");
    expect(storage.cleared(), "error completion releases caller state");
}

void testBoundedFailuresAndReuse()
{
    Fixture fixture;
    const RuntimeObjectId object = fixture.object();
    fixture.set(object, "key", Value::number(1.0));
    const RuntimeObjectId holder = rootHolder(fixture, Value::object(object));
    Storage storage;
    CallbackState callbacks;

    PortableJsonReviverLimits limits;
    limits.maxSteps = 0u;
    auto result = run(fixture, storage, holder, callbacks, limits);
    expect(result.error.code ==
            PortableJsonReviverErrorCode::ExecutionBudgetExceeded &&
            callbacks.keys.empty() && storage.cleared(),
        "step budget exhaustion is typed and clears storage");

    auto view = storage.view();
    view.frameCapacity = 1u;
    result = revivePortableJson(Value::function(1u), holder, fixture.objects,
        view, PortableJsonReviverLimits(), nullptr, nullptr, invoke,
        &callbacks);
    expect(result.error.code ==
            PortableJsonReviverErrorCode::TraversalCapacityExceeded &&
            callbacks.keys.empty() && storage.cleared(),
        "frame exhaustion stops before invoking callbacks");

    view = storage.view();
    view.snapshotEntryCapacity = 0u;
    result = revivePortableJson(Value::function(1u), holder, fixture.objects,
        view, PortableJsonReviverLimits(), nullptr, nullptr, invoke,
        &callbacks);
    expect(result.error.code ==
            PortableJsonReviverErrorCode::SnapshotEntryCapacityExceeded &&
            storage.cleared(),
        "snapshot entry exhaustion is explicit");

    view = storage.view();
    view.snapshotKeyByteCapacity = 0u;
    result = revivePortableJson(Value::function(1u), holder, fixture.objects,
        view, PortableJsonReviverLimits(), nullptr, nullptr, invoke,
        &callbacks);
    expect(result.error.code ==
            PortableJsonReviverErrorCode::SnapshotKeyCapacityExceeded &&
            storage.cleared(),
        "snapshot key byte exhaustion is explicit");

    limits = PortableJsonReviverLimits();
    limits.maxPropertiesPerObject = 0u;
    result = run(fixture, storage, holder, callbacks, limits);
    expect(result.error.code ==
            PortableJsonReviverErrorCode::SnapshotEntryCapacityExceeded &&
            storage.cleared(),
        "per-object snapshot limit clears copied keys on failure");

    const RuntimeObjectId array = fixture.array(1u);
    fixture.setElement(array, 0u, Value::number(4.0));
    const RuntimeObjectId arrayHolder = rootHolder(fixture,
        Value::object(array));
    view = storage.view();
    view.arrayIndexKeyByteCapacity = 0u;
    result = revivePortableJson(Value::function(1u), arrayHolder,
        fixture.objects, view, PortableJsonReviverLimits(), nullptr, nullptr,
        invoke, &callbacks);
    expect(result.error.code ==
            PortableJsonReviverErrorCode::ArrayIndexKeyCapacityExceeded &&
            storage.cleared(),
        "Array index key scratch exhaustion is explicit");

    PortableJsonReviverLimits arrayLimits;
    arrayLimits.maxArrayLength = 0u;
    result = run(fixture, storage, arrayHolder, callbacks, arrayLimits);
    expect(result.error.code ==
            PortableJsonReviverErrorCode::ArrayLengthExceeded &&
            storage.cleared(), "captured Array length is bounded");

    callbacks = CallbackState();
    result = run(fixture, storage, holder, callbacks);
    expect(result.status == PortableJsonReviverStatus::Success &&
            storage.cleared(),
        "same caller arenas are reusable after each capacity error");
}

void testUnsupportedCallback()
{
    Fixture fixture;
    Storage storage;
    CallbackState callbacks;
    callbacks.mode = CallbackMode::Unsupported;
    const RuntimeObjectId holder = rootHolder(fixture, Value::number(1.0));
    const PortableJsonReviverResult result = run(fixture, storage, holder,
        callbacks);
    expect(result.error.code ==
            PortableJsonReviverErrorCode::CallbackUnsupported &&
            result.error.callbackStatus ==
                PortableJsonCallbackInvokeStatus::Unsupported,
        "unsupported Native/Host callbacks remain explicit");
    expect(storage.cleared(), "unsupported callback releases state");
}

} // namespace

int main()
{
    testPrimitiveRootAndRootContract();
    testPostOrderAndIndependentTrace();
    testSnapshotAndLiveRead();
    testArrayHolesAndLength();
    testRootReplacementAndDeletion();
    testObjectArrayAndFunctionReplacementIdentity();
    testAbruptCompletionPreservesEffects();
    testBoundedFailuresAndReuse();
    testUnsupportedCallback();
    std::cout << "Navigator JavaScript JS133 shared reviver checks: "
        << (checks - failures) << '/' << checks << " passed\n";
    return failures == 0 ? 0 : 1;
}

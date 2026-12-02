#include "navigator_javascript/frontend_storage.h"
#include "navigator_javascript/lexer.h"
#include "navigator_javascript/parser.h"
#include "navigator_javascript_js133_shared_reviver_probe.h"

#include <cstddef>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

using namespace gxos::javascript;

namespace {

int checks = 0;
int failures = 0;

void expect(bool condition, const char* description)
{
    ++checks;
    if (condition) return;
    ++failures;
    std::cerr << "FAIL: " << description << '\n';
}

SourceView view(const char* text)
{
    std::size_t length = 0u;
    while (text[length] != '\0') ++length;
    return SourceView(text, length);
}

bool sameText(SourceView left, const char* right)
{
    const SourceView expected = view(right);
    if (left.length != expected.length) return false;
    for (std::size_t index = 0u; index < left.length; ++index)
        if (left.data[index] != expected.data[index]) return false;
    return true;
}

bool numberIs(Value value, double expected)
{
    return value.isNumber() && value.numberValue() == expected;
}

class Fixture {
public:
    explicit Fixture(std::string source)
        : source_(std::move(source)), tokens_(8192u), nodes_(8192u),
          children_(16384u), parserScratch_(128u * 1024u),
          ast_(SourceView(source_.data(), source_.size()),
              AstStorageView{nodes_.data(), nodes_.size(), children_.data(),
                  children_.size()}),
          environmentRecords_(512u), bindings_(4096u),
          bindingNames_(256u * 1024u), stringRecords_(1024u),
          stringBytes_(256u * 1024u), functionsStorage_(512u),
          objectRecords_(512u), properties_(4096u), arrayElements_(2048u),
          propertyNames_(128u * 1024u), callFrames_(64u), arguments_(512u),
          executionFrames_(kDefaultPortableExecutionFrameCapacity),
          limits_{64u, 64u, 4096u, 100000u, 256u, 256u, 64u * 1024u,
              256u, kDefaultPortableExecutionFrameCapacity, 65536u},
          core_(ast_, strings_, environments_, functions_, objects_,
              PortableExecutionStorageView{callFrames_.data(),
                  callFrames_.size(), arguments_.data(), arguments_.size(),
                  executionFrames_.data(), executionFrames_.size()},
              limits_, steps_)
    {
    }

    bool initialize()
    {
        ast_.reset(SourceView(source_.data(), source_.size()));
        TokenBuffer tokenBuffer{tokens_.data(), tokens_.size()};
        Lexer lexer;
        const LexerResult lexed = lexer.tokenizeInto(
            SourceView(source_.data(), source_.size()), tokenBuffer);
        if (!lexed.succeeded()) {
            std::cerr << "JS133 setup lexer error="
                << static_cast<unsigned>(lexed.error.code) << '\n';
            return false;
        }
        FrontendArena scratch(parserScratch_.data(), parserScratch_.size());
        Parser parser;
        ParserError parserError;
        if (!parser.parseInto(makeTokenView(
                SourceView(source_.data(), source_.size()), tokenBuffer), ast_,
                scratch, parserError)) {
            std::cerr << "JS133 setup parser error="
                << static_cast<unsigned>(parserError.code) << '\n';
            return false;
        }

        EnvironmentError environmentError;
        if (!environments_.configure(EnvironmentStorageView{
                environmentRecords_.data(), environmentRecords_.size(),
                bindings_.data(), bindings_.size(), bindingNames_.data(),
                bindingNames_.size()}, 1u, environmentError) ||
            !environments_.createRoot(EnvironmentLimits(), globalEnvironment_,
                environmentError)) {
            std::cerr << "JS133 setup environment error="
                << static_cast<unsigned>(environmentError.code) << '\n';
            return false;
        }
        RuntimeStringError stringError;
        if (!strings_.configure(RuntimeStringStorageView{
                stringRecords_.data(), stringRecords_.size(),
                stringBytes_.data(), stringBytes_.size()}, 1u, stringError))
            return false;
        FunctionStoreError functionError;
        if (!functions_.configure(FunctionStorageView{
                functionsStorage_.data(), functionsStorage_.size()}, 1u, 0u,
                functionError)) return false;

        PortableObjectLimits objectLimits;
        objectLimits.maxObjects = objectRecords_.size();
        objectLimits.maxProperties = properties_.size();
        objectLimits.maxPropertiesPerObject = 256u;
        objectLimits.maxPropertyNameLength = 256u;
        objectLimits.maxPropertyNameBytes = propertyNames_.size();
        objectLimits.maxArrayElements = 256u;
        objectLimits.maxTotalArrayElements = arrayElements_.size();
        objectLimits.maxArrayIndex = 255u;
        objectLimits.maxArrayLength = 256u;
        objectLimits.maxPrototypeDepth = 16u;
        PortableObjectError objectError;
        if (!objects_.configure(PortableObjectStorageView{
                objectRecords_.data(), objectRecords_.size(),
                properties_.data(), properties_.size(), arrayElements_.data(),
                arrayElements_.size(), propertyNames_.data(),
                propertyNames_.size()}, objectLimits, 1u, objectError))
            return false;
        const bool succeeded = core_.run(ast_.root(), globalEnvironment_,
            scriptValue_, scriptResult_);
        if (!succeeded)
            std::cerr << "JS133 setup execution error="
                << static_cast<unsigned>(scriptResult_.error.code)
                << " preflight=" << scriptResult_.preflightCompleted
                << " offset=" << scriptResult_.error.location.offset
                << " length=" << scriptResult_.error.location.length
                << " text=" << source_.substr(
                    scriptResult_.error.location.offset,
                    scriptResult_.error.location.length) << '\n';
        return succeeded;
    }

    bool readBinding(const char* name, Value& value) const
    {
        EnvironmentError error;
        return environments_.readChain(globalEnvironment_, view(name), value,
            error);
    }

    bool readProperty(RuntimeObjectId object, const char* key,
        Value& value) const
    {
        bool found = false;
        PortableObjectError error;
        return objects_.getOwnProperty(object, view(key), value, found,
                error) && found;
    }

    bool readTrace(std::vector<std::string>& trace) const
    {
        Value traceValue;
        if (!readBinding("trace", traceValue) || !traceValue.isObject())
            return false;
        std::size_t length = 0u;
        PortableObjectError objectError;
        if (!objects_.arrayLength(traceValue.objectId(), length,
                objectError)) return false;
        for (std::size_t index = 0u; index < length; ++index) {
            Value key;
            bool found = false;
            if (!objects_.getOwnArrayElement(traceValue.objectId(), index,
                    key, found, objectError) || !found || !key.isString())
                return false;
            SourceView bytes;
            RuntimeStringError stringError;
            if (!strings_.view(key.stringId(), bytes, stringError))
                return false;
            trace.emplace_back(bytes.data == nullptr ? "" :
                std::string(bytes.data, bytes.length));
        }
        return true;
    }

    std::string source_;
    std::vector<Token> tokens_;
    std::vector<AstNode> nodes_;
    std::vector<AstNodeId> children_;
    std::vector<unsigned char> parserScratch_;
    Ast ast_;
    std::vector<EnvironmentRecord> environmentRecords_;
    std::vector<Binding> bindings_;
    std::vector<char> bindingNames_;
    EnvironmentStore environments_;
    std::vector<RuntimeStringRecord> stringRecords_;
    std::vector<char> stringBytes_;
    RuntimeStringStore strings_;
    std::vector<FunctionRecord> functionsStorage_;
    FunctionStore functions_;
    std::vector<PortableObjectRecord> objectRecords_;
    std::vector<PortablePropertyRecord> properties_;
    std::vector<PortableArrayElementRecord> arrayElements_;
    std::vector<char> propertyNames_;
    PortableObjectStore objects_;
    std::vector<PortableCallFrame> callFrames_;
    std::vector<Value> arguments_;
    std::vector<PortableExecutionFrame> executionFrames_;
    std::size_t steps_ = 0u;
    PortableExecutionLimits limits_;
    PortableObjectExecutionCore core_;
    EnvironmentId globalEnvironment_ = kInvalidEnvironmentId;
    Value scriptValue_ = Value::undefined();
    PortableExecutionResult scriptResult_;
};

struct ReviverScratch {
    std::vector<char> decoded = std::vector<char>(64u * 1024u);
    std::vector<char> parserKeys = std::vector<char>(16u * 1024u);
    std::vector<PortableJsonReviverFrame> frames =
        std::vector<PortableJsonReviverFrame>(40u);
    std::vector<PortablePropertyKeySnapshotEntry> entries =
        std::vector<PortablePropertyKeySnapshotEntry>(4096u);
    std::vector<char> snapshotKeys = std::vector<char>(128u * 1024u);
    std::vector<char> arrayKeys = std::vector<char>(
        40u * sizeof(std::size_t) * 3u);

    Js133SharedReviverStorage view()
    {
        return Js133SharedReviverStorage{decoded.data(), decoded.size(),
            parserKeys.data(), parserKeys.size(), frames.data(), frames.size(),
            entries.data(), entries.size(), snapshotKeys.data(),
            snapshotKeys.size(), arrayKeys.data(), arrayKeys.size()};
    }

    bool traversalCleared() const
    {
        for (const PortableJsonReviverFrame& frame : frames) {
            if (frame.holder != kInvalidRuntimeObjectId ||
                frame.value.type() != ValueType::Undefined ||
                frame.callbackResult.type() != ValueType::Undefined)
                return false;
        }
        for (const PortablePropertyKeySnapshotEntry& entry : entries) {
            if (entry.byteOffset != 0u || entry.byteLength != 0u ||
                entry.attributes != 0u) return false;
        }
        for (char byte : snapshotKeys) if (byte != '\0') return false;
        for (char byte : arrayKeys) if (byte != '\0') return false;
        return true;
    }
};

Js133SharedReviverResult parseAndRevive(Fixture& fixture,
    const char* json, Value reviver, ReviverScratch& scratch)
{
    Js130PortableJsonCallbackCore callbackCore;
    callbackCore.ast = &fixture.ast_;
    callbackCore.environments = &fixture.environments_;
    callbackCore.functions = &fixture.functions_;
    callbackCore.objects = &fixture.objects_;
    callbackCore.globalEnvironment = fixture.globalEnvironment_;
    callbackCore.executionStorage = PortableExecutionStorageView{
        fixture.callFrames_.data(), fixture.callFrames_.size(),
        fixture.arguments_.data(), fixture.arguments_.size(),
        fixture.executionFrames_.data(), fixture.executionFrames_.size()};
    callbackCore.executionLimits = fixture.limits_;
    callbackCore.executionSteps = &fixture.steps_;
    const Js133SharedReviverStorage storage = scratch.view();
    Js133SharedReviverResult output;
    const std::size_t length = std::string(json).size();
    gxos_js133_shared_reviver_probe(json, length, reviver, &fixture.strings_,
        &callbackCore, &storage, &output);
    return output;
}

void testRealCallableEntryAndReceiver()
{
    Fixture fixture(
        "let trace=[];"
        "function reviver(k,v){trace[trace.length]=k;"
        "this.seen=v;this.ownerKey=k;return v;}");
    expect(fixture.initialize(),
        "portable script initializes callable and closure state");
    Value reviver;
    expect(fixture.readBinding("reviver", reviver) && reviver.isFunction(),
        "ordinary reviver is a registered user function");
    ReviverScratch scratch;
    const Js133SharedReviverResult result = parseAndRevive(fixture,
        "{\"a\":1,\"nested\":{\"c\":2},\"b\":3}", reviver, scratch);
    std::vector<std::string> trace;
    expect(result.status == 0u &&
            result.reviverError == static_cast<std::uint8_t>(
                PortableJsonReviverErrorCode::None) &&
            result.callbacksAttempted == 5u &&
            result.callbacksCompleted == 5u,
        "shared core invokes every reviver through the callable entry");
    expect(result.value.isObject(), "integrated parser returns object root");
    Value a;
    Value seen;
    Value ownerKey;
    expect(fixture.readProperty(result.value.objectId(), "a", a) &&
            numberIs(a, 1.0) &&
            fixture.readProperty(result.value.objectId(), "seen", seen) &&
            numberIs(seen, 3.0) &&
            fixture.readProperty(result.value.objectId(), "ownerKey", ownerKey) &&
            ownerKey.isString(),
        "ordinary callbacks receive the owning property holder");
    SourceView ownerKeyText;
    RuntimeStringError ownerKeyError;
    expect(ownerKey.isString() && fixture.strings_.view(
                ownerKey.stringId(), ownerKeyText, ownerKeyError) &&
            sameText(ownerKeyText, "b"),
        "ordinary receiver observes the last root-owned property key");
    Value rootSeen;
    expect(fixture.readProperty(result.rootHolder, "seen", rootSeen) &&
            rootSeen.isObject() && rootSeen.objectId() == result.value.objectId(),
        "root callback receiver is the live root holder");
    expect(fixture.readTrace(trace) && trace ==
            std::vector<std::string>{"a", "c", "nested", "b", ""},
        "callback trace is independent post-order from actual JS execution");
}

void testArrowClosureAndNestedCall()
{
    Fixture fixture(
        "let trace=[];let delta=5;"
        "function add(v){return delta;}"
        "let reviver=(k,v)=>{trace[trace.length]=k;return add(v);};");
    expect(fixture.initialize(), "arrow callback script initializes");
    Value reviver;
    expect(fixture.readBinding("reviver", reviver) && reviver.isFunction(),
        "arrow reviver retains its callable identity");
    ReviverScratch scratch;
    const Js133SharedReviverResult result = parseAndRevive(fixture,
        "{\"a\":2,\"b\":{\"c\":3}}", reviver, scratch);
    std::vector<std::string> trace;
    Value a;
    expect(result.status == 0u && result.callbacksCompleted == 4u &&
            numberIs(result.value, 5.0),
        "arrow callback uses closure and nested supported JS call");
    expect(fixture.readTrace(trace) &&
            trace == std::vector<std::string>{"a", "c", "b", ""},
        "arrow callback receives key/value arguments in independent post-order");
}

void testCallbackReferenceErrorPreservesPriorEffects()
{
    Fixture fixture(
        "let trace=[];function reviver(k,v){trace[trace.length]=k;"
        "return v&&missingName;}function identity(k,v){return v;}");
    expect(fixture.initialize(), "error callback script initializes");
    Value reviver;
    expect(fixture.readBinding("reviver", reviver),
        "error callback is available");
    ReviverScratch scratch;
    const Js133SharedReviverResult result = parseAndRevive(fixture,
        "{\"a\":0,\"b\":2,\"c\":3}", reviver, scratch);
    std::vector<std::string> trace;
    Value kept;
    expect(result.status == 4u &&
            result.reviverError == static_cast<std::uint8_t>(
                PortableJsonReviverErrorCode::CallbackFailed) &&
            result.callbackError == static_cast<std::uint8_t>(
                PortableExecutionErrorCode::MissingBinding),
        "ReferenceError from callback remains a typed abrupt completion");
    expect(result.callbacksAttempted == 2u && result.callbacksCompleted == 1u &&
            fixture.readTrace(trace) &&
            trace == std::vector<std::string>{"a", "b"},
        "earlier callback effects remain and later callbacks stop at error");
    Value parsedRoot;
    bool hasRootValue = false;
    PortableObjectError objectError;
    expect(result.value.isUndefined() &&
            fixture.objects_.getOwnProperty(result.rootHolder, view(""),
                parsedRoot, hasRootValue, objectError) && hasRootValue &&
            parsedRoot.isObject(),
        "failure leaves the root wrapper valid without publishing success");
    expect(fixture.readProperty(parsedRoot.objectId(), "a", kept) &&
            numberIs(kept, 0.0),
        "completed child callback replacement survives the later failure");
    Value identity;
    expect(fixture.readBinding("identity", identity) && identity.isFunction(),
        "realm retains another valid callable after the failure");
    const Js133SharedReviverResult recovered = parseAndRevive(fixture,
        "{\"ok\":true}", identity, scratch);
    expect(recovered.status == 0u && recovered.callbacksCompleted == 2u,
        "same realm and caller arenas recover after abrupt completion");
}

void testCallbackTypeErrorIsTyped()
{
    Fixture fixture("function reviver(k,v){return v.x;}");
    expect(fixture.initialize(), "TypeError callback script initializes");
    Value reviver;
    expect(fixture.readBinding("reviver", reviver) && reviver.isFunction(),
        "TypeError reviver is available");
    ReviverScratch scratch;
    const Js133SharedReviverResult result = parseAndRevive(fixture,
        "null", reviver, scratch);
    expect(result.status == 4u && result.callbacksAttempted == 1u &&
            result.callbacksCompleted == 0u &&
            result.callbackError == static_cast<std::uint8_t>(
                PortableExecutionErrorCode::TypeError),
        "invalid property read propagates a typed callback TypeError");
    expect(scratch.traversalCleared(),
        "TypeError callback clears traversal storage");
}

} // namespace

int main()
{
    testRealCallableEntryAndReceiver();
    testArrowClosureAndNestedCall();
    testCallbackReferenceErrorPreservesPriorEffects();
    testCallbackTypeErrorIsTyped();
    std::cout << "Navigator JavaScript JS133 callable reviver checks: "
        << (checks - failures) << '/' << checks << " passed\n";
    return failures == 0 ? 0 : 1;
}

#include "navigator_javascript/execution_core.h"
#include "navigator_javascript/frontend_storage.h"
#include "navigator_javascript/json_number.h"
#include "navigator_javascript/json_parser.h"
#include "navigator_javascript/json_serializer.h"
#include "navigator_javascript/json_writer.h"
#include "navigator_javascript/lexer.h"
#include "navigator_javascript/parser.h"

#include <cstddef>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "navigator_javascript/json_number_impl.inl"

using namespace gxos::javascript;

namespace {

int checks = 0;
int failures = 0;

void expect(bool condition, const char* label)
{
    ++checks;
    if (condition) return;
    ++failures;
    std::cerr << "FAIL: " << label << '\n';
}

SourceView view(const char* text)
{
    std::size_t length = 0u;
    while (text[length] != '\0') ++length;
    return SourceView(text, length);
}

bool numberIs(Value value, double expected)
{
    return value.isNumber() && value.numberValue() == expected;
}

bool sameText(SourceView text, const char* expected)
{
    const SourceView other = view(expected);
    if (text.length != other.length) return false;
    for (std::size_t index = 0u; index < text.length; ++index)
        if (text.data[index] != other.data[index]) return false;
    return true;
}

class CallerOwnedInstance {
public:
    enum class AdapterError : std::uint8_t {
        None,
        ReentrantEntry,
    };

    explicit CallerOwnedInstance(std::string source,
        std::size_t callCapacity = 64u, std::size_t callDepthLimit = 64u)
        : source_(std::move(source)), tokens_(8192u), nodes_(8192u),
          children_(16384u), parserScratch_(128u * 1024u),
          ast_(SourceView(source_.data(), source_.size()),
              AstStorageView{nodes_.data(), nodes_.size(), children_.data(),
                  children_.size()}),
          environmentRecords_(512u), bindings_(4096u),
          bindingNames_(256u * 1024u), stringRecords_(1024u),
          stringBytes_(256u * 1024u), functionsStorage_(512u),
          objectRecords_(512u), properties_(4096u), arrayElements_(2048u),
          propertyNames_(128u * 1024u), callFrames_(callCapacity),
          arguments_(512u),
          executionFrames_(kDefaultPortableExecutionFrameCapacity),
          decodedScratch_(64u * 1024u), keyScratch_(8192u),
          jsonOutput_(64u * 1024u), numberScratch_(384u),
          serializerFrames_(32u), snapshots_(4096u),
          snapshotKeyBytes_(256u * 1024u), callDepthLimit_(callDepthLimit),
          core_(ast_, strings_, environments_, functions_, objects_,
              PortableExecutionStorageView{callFrames_.data(),
                  callFrames_.size(), arguments_.data(), arguments_.size(),
                  executionFrames_.data(), executionFrames_.size()},
              PortableExecutionLimits{callDepthLimit_, 64u, 4096u, 100000u,
                  256u, 256u, 64u * 1024u, 256u,
                  kDefaultPortableExecutionFrameCapacity, 65536u}, steps_)
    {
    }

    bool create()
    {
        if (created_ || destroyed_) return false;
        EnvironmentError environmentError;
        if (!environments_.configure(EnvironmentStorageView{
                environmentRecords_.data(), environmentRecords_.size(),
                bindings_.data(), bindings_.size(), bindingNames_.data(),
                bindingNames_.size()}, generation_, environmentError)) {
            return false;
        }
        RuntimeStringError stringError;
        if (!strings_.configure(RuntimeStringStorageView{
                stringRecords_.data(), stringRecords_.size(),
                stringBytes_.data(), stringBytes_.size()}, generation_,
                stringError)) {
            return false;
        }
        FunctionStoreError functionError;
        if (!functions_.configure(FunctionStorageView{
                functionsStorage_.data(), functionsStorage_.size()},
                generation_, 0u, functionError)) {
            return false;
        }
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
                propertyNames_.size()}, objectLimits, generation_,
                objectError)) {
            return false;
        }
        if (!environments_.createRoot(EnvironmentLimits(), root_,
                environmentError)) {
            return false;
        }
        created_ = true;
        return parseCurrentSource();
    }

    bool reset(const char* source)
    {
        if (!created_ || destroyed_ || active_ || source == nullptr ||
            generation_ == 0xffffu) return false;
        ++generation_;
        source_.assign(source);
        ast_.reset(SourceView(source_.data(), source_.size()));
        EnvironmentError environmentError;
        environments_.reset(generation_);
        strings_.reset(generation_);
        functions_.reset(generation_);
        PortableObjectError objectError;
        if (!objects_.reset(generation_, objectError)) return false;
        if (!environments_.createRoot(EnvironmentLimits(), root_,
                environmentError)) return false;
        steps_ = 0u;
        programParsed_ = false;
        hasRun_ = false;
        adapterError_ = AdapterError::None;
        return parseCurrentSource();
    }

    bool run(Value& value, PortableExecutionResult& result)
    {
        if (!enterExternal()) return false;
        const bool succeeded = core_.run(ast_.root(), root_, value, result);
        active_ = false;
        if (succeeded) hasRun_ = true;
        return succeeded;
    }

    bool invoke(Value function, const Value* arguments, std::size_t count,
        Value& value, PortableExecutionResult& result)
    {
        if (!enterExternal()) return false;
        if (!hasRun_) {
            active_ = false;
            return false;
        }
        const bool succeeded = core_.invokeCallable(function,
            Value::undefined(), arguments, count, result);
        active_ = false;
        if (succeeded) value = result.finalValue;
        return succeeded;
    }

    bool parseAndStringifyObject()
    {
        if (!created_ || destroyed_ || active_ || !hasRun_) return false;
        active_ = true;
        const char json[] = "{\"answer\":42}";
        PortableJsonParseLimits parseLimits;
        parseLimits.numberConverter = &parsePortableJsonBinary64;
        Value parsed = Value::undefined();
        PortableJsonParseError parseError;
        const bool parsedOk = parsePortableJson(view(json), objects_, strings_,
            parseLimits, decodedScratch_.data(), decodedScratch_.size(),
            keyScratch_.data(), keyScratch_.size(), nullptr, nullptr, parsed,
            parseError);
        bool propertyOk = false;
        if (parsedOk && parsed.isObject()) {
            Value answer;
            PortableObjectError objectError;
            bool found = false;
            propertyOk = objects_.getOwnProperty(parsed.objectId(),
                view("answer"), answer, found, objectError) && found &&
                numberIs(answer, 42.0);
        }

        PortableJsonOutputWriter writer(jsonOutput_.data(),
            jsonOutput_.size());
        PortableJsonSerializeStorageView serializeStorage{
            serializerFrames_.data(), serializerFrames_.size(),
            numberScratch_.data(), numberScratch_.size(), snapshots_.data(),
            snapshots_.size(), snapshotKeyBytes_.data(),
            snapshotKeyBytes_.size()};
        PortableJsonSerializeLimits serializeLimits;
        const PortableJsonSerializeResult serialized = parsedOk
            ? serializePortableJson(parsed, objects_, strings_, writer,
                serializeStorage, serializeLimits)
            : PortableJsonSerializeResult();
        SourceView output;
        const bool outputOk =
            serialized.status == PortableJsonSerializeStatus::Success &&
            writer.complete(output);
        active_ = false;
        return parsedOk && propertyOk && outputOk &&
            sameText(output, "{\"answer\":42}");
    }

    bool read(const char* name, Value& value) const
    {
        EnvironmentError error;
        return environments_.readChain(root_, view(name), value, error);
    }

    bool function(const char* name, Value& value) const
    {
        return read(name, value) && value.isFunction();
    }

    bool tryReentrantEntry()
    {
        active_ = true;
        Value result;
        PortableExecutionResult execution;
        const bool accepted = run(result, execution);
        const bool rejected = !accepted &&
            adapterError_ == AdapterError::ReentrantEntry;
        active_ = false;
        return rejected;
    }

    bool destroy()
    {
        if (!created_ || destroyed_ || active_ || generation_ == 0xffffu)
            return false;
        ++generation_;
        EnvironmentError environmentError;
        environments_.reset(generation_);
        strings_.reset(generation_);
        functions_.reset(generation_);
        PortableObjectError objectError;
        if (!objects_.reset(generation_, objectError)) return false;
        ast_.reset();
        created_ = false;
        destroyed_ = true;
        return true;
    }

    bool alive() const { return created_ && !destroyed_; }
    bool programParsed() const { return programParsed_; }
    ParserError parserError() const { return parserError_; }
    LexerError lexerError() const { return lexerError_; }
    AdapterError adapterError() const { return adapterError_; }
    RuntimeFunctionId functionId(Value value) const
    {
        return value.isFunction() ? value.functionId()
            : kInvalidRuntimeFunctionId;
    }
    bool staleFunction(Value value)
    {
        FunctionStoreError error;
        return functions_.get(value.functionId(), error) == nullptr &&
            error.code == FunctionStoreErrorCode::StaleGeneration;
    }
    bool noActiveFrames() const
    {
        for (const PortableExecutionFrame& frame : executionFrames_)
            if (frame.kind != PortableExecutionFrameKind::Empty) return false;
        for (const PortableCallFrame& frame : callFrames_)
            if (frame.continuationNode != kInvalidAstNodeId) return false;
        return true;
    }

private:
    bool enterExternal()
    {
        if (!created_ || destroyed_) return false;
        if (active_) {
            adapterError_ = AdapterError::ReentrantEntry;
            return false;
        }
        active_ = true;
        adapterError_ = AdapterError::None;
        return true;
    }

    bool parseCurrentSource()
    {
        const SourceView source(source_.data(), source_.size());
        if (source.length == 0u || source.length > 1024u * 1024u) {
            return false;
        }
        ast_.reset(source);
        TokenBuffer tokenBuffer{tokens_.data(), tokens_.size()};
        const LexerResult lexed = Lexer().tokenizeInto(source, tokenBuffer);
        lexerError_ = lexed.error;
        if (!lexed.succeeded()) {
            return false;
        }
        FrontendArena scratch(parserScratch_.data(), parserScratch_.size());
        ParserError parserError;
        if (!Parser().parseInto(makeTokenView(source, tokenBuffer), ast_,
                scratch, parserError)) {
            parserError_ = parserError;
            return false;
        }
        parserError_ = ParserError();
        programParsed_ = true;
        return true;
    }

    std::string source_;
    std::vector<Token> tokens_;
    std::vector<AstNode> nodes_;
    std::vector<AstNodeId> children_;
    std::vector<unsigned char> parserScratch_;
    Ast ast_;
    EnvironmentStore environments_;
    std::vector<EnvironmentRecord> environmentRecords_;
    std::vector<Binding> bindings_;
    std::vector<char> bindingNames_;
    RuntimeStringStore strings_;
    std::vector<RuntimeStringRecord> stringRecords_;
    std::vector<char> stringBytes_;
    FunctionStore functions_;
    std::vector<FunctionRecord> functionsStorage_;
    PortableObjectStore objects_;
    std::vector<PortableObjectRecord> objectRecords_;
    std::vector<PortablePropertyRecord> properties_;
    std::vector<PortableArrayElementRecord> arrayElements_;
    std::vector<char> propertyNames_;
    std::vector<PortableCallFrame> callFrames_;
    std::vector<Value> arguments_;
    std::vector<PortableExecutionFrame> executionFrames_;
    std::vector<char> decodedScratch_;
    std::vector<char> keyScratch_;
    std::vector<char> jsonOutput_;
    std::vector<char> numberScratch_;
    std::vector<PortableJsonTraversalFrame> serializerFrames_;
    std::vector<PortablePropertyKeySnapshotEntry> snapshots_;
    std::vector<char> snapshotKeyBytes_;
    std::size_t callDepthLimit_;
    EnvironmentId root_ = kInvalidEnvironmentId;
    RuntimeGeneration generation_ = 1u;
    std::size_t steps_ = 0u;
    PortableObjectExecutionCore core_;
    LexerError lexerError_;
    ParserError parserError_;
    AdapterError adapterError_ = AdapterError::None;
    bool created_ = false;
    bool destroyed_ = false;
    bool programParsed_ = false;
    bool hasRun_ = false;
    bool active_ = false;
};

void testCreateRunAndJson()
{
    CallerOwnedInstance instance(
        "let base=40; function add(n){return base+n;} "
        "const arrow=(n)=>base+n; let answer=add(2); answer;");
    expect(instance.create(), "caller supplies storage and initializes instance");
    expect(instance.alive(), "created instance owns a live realm generation");
    Value result;
    PortableExecutionResult execution;
    expect(instance.run(result, execution) && numberIs(result, 42.0) &&
        execution.preflightCompleted,
        "portable run returns a primitive through the real execution core");
    Value add;
    Value arrow;
    expect(instance.function("add", add) && instance.function("arrow", arrow),
        "run retains ordinary and arrow callables in the realm");
    const Value argument = Value::number(2.0);
    expect(instance.invoke(add, &argument, 1u, result, execution) &&
        numberIs(result, 42.0) && instance.noActiveFrames(),
        "ordinary callable entry uses the same realm and releases frames");
    expect(instance.invoke(arrow, &argument, 1u, result, execution) &&
        numberIs(result, 42.0) && instance.noActiveFrames(),
        "arrow callable entry preserves its captured environment");
    expect(instance.parseAndStringifyObject(),
        "portable JSON parse and stringify use caller-backed stores");
}

void testTypedFailureAndSameInstanceRecovery()
{
    CallerOwnedInstance invalid("let = ;");
    expect(!invalid.create() && invalid.parserError().code !=
            ParserErrorCode::None,
        "invalid source returns a typed parser error");
    expect(invalid.reset("let value=42; value;"),
        "reset recovers the same initialized instance after parse failure");
    Value result;
    PortableExecutionResult execution;
    expect(invalid.run(result, execution) && numberIs(result, 42.0),
        "same instance executes successfully after reset");

    CallerOwnedInstance unsupported(
        "let side=0; side=1; while(false){ side=2; };");
    expect(unsupported.create(), "unsupported-operation fixture initializes");
    expect(!unsupported.run(result, execution) &&
        execution.error.code == PortableExecutionErrorCode::UnsupportedOperation &&
        !execution.preflightCompleted,
        "preflight rejects unsupported syntax before execution");
    Value side;
    expect(!unsupported.read("side", side),
        "unsupported source has no observable earlier declaration or write");
    expect(unsupported.reset("let side=41; side=side+1; side;") &&
        unsupported.run(result, execution) && numberIs(result, 42.0),
        "same instance recovers after unsupported preflight");
}

void testResourceReentryResetAndDestroy()
{
    CallerOwnedInstance instance(
        "function count(n){return n&&count(n-1)+1;}", 64u, 4u);
    expect(instance.create(), "bounded callable realm initializes");
    Value result;
    PortableExecutionResult execution;
    expect(instance.run(result, execution), "callable program executes");
    Value count;
    expect(instance.function("count", count), "recursive function is retained");
    const RuntimeFunctionId priorHandle = instance.functionId(count);
    const Value tooDeep = Value::number(5.0);
    expect(!instance.invoke(count, &tooDeep, 1u, result, execution) &&
        execution.error.code == PortableExecutionErrorCode::CallDepthExhausted &&
        instance.noActiveFrames(),
        "call-depth exhaustion returns a typed error and clears frames");
    const Value shallow = Value::number(1.0);
    expect(instance.invoke(count, &shallow, 1u, result, execution) &&
        numberIs(result, 1.0),
        "same instance recovers after resource exhaustion");
    expect(instance.tryReentrantEntry() && instance.alive(),
        "adapter rejects a second external entry while one is active");

    expect(instance.reset("let replacement=42; replacement;"),
        "realm reset advances generation and reparses new source");
    expect(instance.staleFunction(Value::function(priorHandle)),
        "old callable handle is rejected after realm reset");
    expect(instance.run(result, execution) && numberIs(result, 42.0),
        "reset realm executes independently");
    expect(instance.destroy() && !instance.alive(),
        "destroy invalidates realm state without freeing caller-owned backing");
    expect(!instance.run(result, execution),
        "entry after destruction is rejected");

    bool repeated = true;
    for (std::size_t index = 0u; index < 8u; ++index) {
        CallerOwnedInstance shortLived("let value=42; value;");
        Value value;
        PortableExecutionResult shortResult;
        if (!shortLived.create() || !shortLived.run(value, shortResult) ||
            !numberIs(value, 42.0) || !shortLived.destroy()) {
            repeated = false;
            break;
        }
    }
    expect(repeated, "repeated create-run-destroy releases each owned arena");
}

} // namespace

int main()
{
    testCreateRunAndJson();
    testTypedFailureAndSameInstanceRecovery();
    testResourceReentryResetAndDestroy();
    std::cout << "Navigator JavaScript JS139 portable contract checks: "
        << (checks - failures) << '/' << checks << '\n';
    return failures == 0 ? 0 : 1;
}

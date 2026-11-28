#include "navigator_javascript/navigator_script_host.h"

#include <iostream>
#include <string>

namespace gxos::javascript {

struct NavigatorScriptRuntimeTestAccess {
    static bool setPrototype(RuntimeContext& runtime, Value object,
        Value prototype)
    {
        if (!object.isObject() || !prototype.isObject()) return false;
        PortableObjectError error;
        return runtime.objectStore_.setPrototype(object.objectId(),
            prototype.objectId(), error);
    }

    static bool attachNativeStringify(RuntimeContext& runtime,
        Value object)
    {
        if (!object.isObject()) return false;
        RuntimeErrorCode error = RuntimeErrorCode::None;
        return runtime.writeProperty(object.objectId(), "toJSON",
            Value::function(runtime.jsonStringifyFunction_), error);
    }

    static bool readProperty(RuntimeContext& runtime, Value object,
        const std::string& key, Value& value, RuntimeErrorCode& error)
    {
        return object.isObject() && runtime.readProperty(object.objectId(),
            key, value, error);
    }
};

} // namespace gxos::javascript

namespace {

using namespace gxos::javascript;

std::size_t checks = 0u;
std::size_t failures = 0u;

void expect(bool condition, const char* label)
{
    ++checks;
    if (condition) return;
    ++failures;
    std::cerr << "FAIL: " << label << '\n';
}

ScriptResult run(RuntimeContext& runtime, const std::string& source)
{
    ScriptResult result = runtime.execute(SourceView(source.data(),
        source.size()));
    if (!result.succeeded()) {
        std::cerr << "JS130 script error: "
            << runtimeErrorCodeName(result.runtimeError.code)
            << " source=" << source << '\n';
    }
    return result;
}

ScriptResult runSameRealm(RuntimeContext& runtime,
    const std::string& source)
{
    ScriptResult result = runtime.executeInSameRealm(SourceView(source.data(),
        source.size()));
    if (!result.succeeded()) {
        std::cerr << "JS130 same-realm script error: "
            << runtimeErrorCodeName(result.runtimeError.code)
            << " source=" << source << '\n';
    }
    return result;
}

const Value* binding(const RuntimeContext& runtime, const char* name)
{
    return runtime.lookup(SourceView(name, std::char_traits<char>::length(name)));
}

bool booleanBinding(const RuntimeContext& runtime, const char* name)
{
    const Value* value = binding(runtime, name);
    return value != nullptr && value->isBoolean() && value->booleanValue();
}

bool stringBinding(const RuntimeContext& runtime, const char* name,
    const char* expected)
{
    const Value* value = binding(runtime, name);
    return value != nullptr && value->isString() &&
        runtime.stringValue(*value) == expected;
}

void testOrdinaryArrowAndKeys()
{
    RuntimeContext runtime;
    const ScriptResult result = run(runtime,
        "var root={value:5};"
        "root.toJSON=function(key){this.seen=key;return this.value;};"
        "var rootText=JSON.stringify(root);"
        "var rootKey=root.seen;"
        "var nestedText=JSON.stringify({child:root});"
        "var nestedKey=root.seen;"
        "var arrayText=JSON.stringify([root]);"
        "var arrayKey=root.seen;"
        "var owner={value:11};"
        "owner.make=function(){return (key)=>this.value;};"
        "var arrow=owner.make();var subject={toJSON:arrow};"
        "var arrowText=JSON.stringify({item:subject});"
        "var callbackKeysOk=rootKey===\"\"&&nestedKey===\"child\"&&"
            "arrayKey===\"0\";"
        "var callCount=0;"
        "var counted={toJSON:function(key){callCount=callCount+1;return key;}};"
        "var countedText=JSON.stringify({entry:counted});"
        "var callbackExactlyOnce=callCount===1;");
    expect(result.succeeded() &&
        stringBinding(runtime, "rootText", "5") &&
        stringBinding(runtime, "nestedText", "{\"child\":5}") &&
        stringBinding(runtime, "arrayText", "[5]") &&
        stringBinding(runtime, "arrowText", "{\"item\":11}") &&
        booleanBinding(runtime, "callbackKeysOk") &&
        stringBinding(runtime, "countedText", "{\"entry\":\"entry\"}") &&
        booleanBinding(runtime, "callbackExactlyOnce"),
        "ordinary and arrow toJSON callbacks substitute values with their receivers");
    const Value* root = binding(runtime, "root");
    Value seen;
    RuntimeErrorCode propertyError = RuntimeErrorCode::None;
    expect(root != nullptr && root->isObject() &&
        NavigatorScriptRuntimeTestAccess::readProperty(runtime, *root,
            "seen", seen, propertyError) &&
        seen.isString() && runtime.stringValue(seen) == "0",
        "toJSON receives the root, nested, and Array-element property keys");
}

void testSharedNonCyclicReferences()
{
    RuntimeContext runtime;
    const ScriptResult result = run(runtime,
        "var shared={value:2};"
        "var sharedText=JSON.stringify({left:shared,right:shared});");
    expect(result.succeeded() && stringBinding(runtime, "sharedText",
            "{\"left\":{\"value\":2},\"right\":{\"value\":2}}"),
        "repeated noncyclic object references serialize once per occurrence");
}

void testInheritedAndNativeHostedCallbacks()
{
    RuntimeContext inherited;
    const ScriptResult setup = run(inherited,
        "function inheritedToJSON(key){this.seen=key;return this.value;}"
        "var prototype={toJSON:inheritedToJSON};"
        "var target={value:7};");
    const Value* prototype = binding(inherited, "prototype");
    const Value* target = binding(inherited, "target");
    const bool linked = setup.succeeded() && prototype != nullptr &&
        target != nullptr && NavigatorScriptRuntimeTestAccess::setPrototype(
            inherited, *target, *prototype);
    const ScriptResult serialized = linked
        ? runSameRealm(inherited,
            "var inheritedText=JSON.stringify(target);")
        : ScriptResult();
    Value inheritedSeen = Value::undefined();
    RuntimeErrorCode inheritedReadError = RuntimeErrorCode::None;
    const bool inheritedReceiver = target != nullptr &&
        NavigatorScriptRuntimeTestAccess::readProperty(inherited, *target,
            "seen", inheritedSeen, inheritedReadError);
    expect(linked && serialized.succeeded() &&
        stringBinding(inherited, "inheritedText", "7"),
        "inherited toJSON lookup runs once through the shared callback entry");
    expect(inheritedReceiver && inheritedReadError == RuntimeErrorCode::None &&
        inheritedSeen.isString() && inherited.stringValue(inheritedSeen).empty(),
        "an inherited toJSON callback keeps the original target as this");

    RuntimeContext nonCallable;
    const ScriptResult nonCallableResult = run(nonCallable,
        "var ordinary={toJSON:3,value:1};"
        "var ordinaryText=JSON.stringify(ordinary);");
    expect(nonCallableResult.succeeded() && stringBinding(nonCallable,
            "ordinaryText", "{\"toJSON\":3,\"value\":1}"),
        "a noncallable toJSON property leaves ordinary serialization intact");

    RuntimeContext native;
    const ScriptResult nativeSetup = run(native, "var item={};");
    const Value* item = binding(native, "item");
    const bool attached = nativeSetup.succeeded() && item != nullptr &&
        NavigatorScriptRuntimeTestAccess::attachNativeStringify(native,
            *item);
    const ScriptResult nativeResult = attached
        ? runSameRealm(native, "var nativeText=JSON.stringify(item);")
        : ScriptResult();
    expect(attached && nativeResult.succeeded() &&
        stringBinding(native, "nativeText", R"json("\"\"")json"),
        "hosted Native toJSON retains its established dispatcher behavior");
}

void testOmissionCyclesAndSnapshotMutation()
{
    RuntimeContext omissions;
    const ScriptResult omitted = run(omissions,
        "var holder={drop:{toJSON:function(key){return undefined;}},keep:4};"
        "var omittedText=JSON.stringify(holder);"
        "var arrayText=JSON.stringify([{toJSON:function(key){return undefined;}}]);"
        "var topText=JSON.stringify({toJSON:function(key){return undefined;}});");
    expect(omitted.succeeded() &&
        stringBinding(omissions, "omittedText", "{\"keep\":4}") &&
        stringBinding(omissions, "arrayText", "[null]") &&
        binding(omissions, "topText") != nullptr &&
        binding(omissions, "topText")->isUndefined(),
        "undefined toJSON results omit object properties, null Array slots, and return top-level undefined");

    RuntimeContext mutation;
    const ScriptResult mutated = run(mutation,
        "var source={};"
        "var child={toJSON:function(key){source.second=3;source.added=2;return 9;}};"
        "source.first=child;source.second=1;"
        "var mutationText=JSON.stringify(source);");
    expect(mutated.succeeded() && stringBinding(mutation, "mutationText",
            "{\"first\":9,\"second\":3}"),
        "toJSON reads live snapshotted values and ignores later inserted keys");

    RuntimeContext cycle;
    const ScriptResult cyclic = run(cycle,
        "var parent={};var child={toJSON:function(key){return parent;}};"
        "parent.child=child;JSON.stringify(parent);");
    expect(!cyclic.succeeded() &&
        cyclic.runtimeError.code == RuntimeErrorCode::TypeError,
        "cycle detection runs after toJSON substitution");
}

void testReviverCallbacksAndErrorRecovery()
{
    RuntimeContext runtime;
    const ScriptResult result = run(runtime,
        "var revived=JSON.parse('{\"x\":1}',function(key,value){"
            "return {key:key,value:value};});"
        "var postOrderOk=revived.key===\"\"&&revived.value.x.key===\"x\"&&"
            "revived.value.x.value===1;"
        "var owner={value:13};"
        "owner.make=function(){return (key,value)=>this.value;};"
        "var arrowReviver=owner.make();"
        "var arrowValue=JSON.parse(\"1\",arrowReviver);"
        "function rootReviver(key,value){return this[key];}"
        "var rootValue=JSON.parse(\"3\",rootReviver);"
        "var deletion=JSON.parse('{\\\"drop\\\":1,\\\"keep\\\":2,\\\"arr\\\":[1,2]}',"
            "function(key,value){if(key==='drop'||key==='0')return undefined;"
                "return value;});"
        "var deletionText=JSON.stringify(deletion);"
        "var deletionOk=deletionText===\"{\\\"keep\\\":2,\\\"arr\\\":[null,2]}\"&&"
            "deletion.arr.length===2;"
        "var visitedAdded=false;"
        "var mutation=JSON.parse('{\\\"first\\\":1,\\\"second\\\":2}',"
            "function(key,value){if(key==='first'){this.second=3;this.added=4;}"
                "if(key==='added')visitedAdded=true;return value;});"
        "var mutationOk=mutation.second===3&&mutation.added===4&&!visitedAdded;");
    const Value* revived = binding(runtime, "revived");
    expect(result.succeeded() &&
        booleanBinding(runtime, "postOrderOk") &&
        binding(runtime, "arrowValue") != nullptr &&
        binding(runtime, "arrowValue")->isNumber() &&
        binding(runtime, "arrowValue")->numberValue() == 13.0 &&
        binding(runtime, "rootValue") != nullptr &&
        binding(runtime, "rootValue")->isNumber() &&
        binding(runtime, "rootValue")->numberValue() == 3.0 &&
        booleanBinding(runtime, "deletionOk") &&
        booleanBinding(runtime, "mutationOk"),
        "portable revivers preserve arrow lexical this and root-holder key lookup");
    expect(revived != nullptr && revived->isObject() &&
        booleanBinding(runtime, "postOrderOk"),
        "post-order reviver result retains nested replacement objects");
    expect(stringBinding(runtime, "deletionText",
            R"json({"keep":2,"arr":[null,2]})json") &&
        booleanBinding(runtime, "deletionOk"),
        "undefined reviver results delete object keys and create length-preserving Array holes");
    expect(booleanBinding(runtime, "mutationOk"),
        "reviver snapshots keys, then live-reads sibling updates and ignores later keys");

    RuntimeContext failures;
    const ScriptResult failed = run(failures,
        "var sideEffect=0;var item={toJSON:function(key){"
        "sideEffect={value:9};return missingName;}};JSON.stringify(item);");
    const Value* sideEffect = binding(failures, "sideEffect");
    Value sideEffectValue = Value::undefined();
    RuntimeErrorCode sideEffectReadError = RuntimeErrorCode::None;
    expect(!failed.succeeded() &&
        failed.runtimeError.code == RuntimeErrorCode::UnknownIdentifier &&
        sideEffect != nullptr && sideEffect->isObject() &&
        NavigatorScriptRuntimeTestAccess::readProperty(failures,
            *sideEffect, "value", sideEffectValue, sideEffectReadError) &&
        sideEffectReadError == RuntimeErrorCode::None &&
        sideEffectValue.isNumber() && sideEffectValue.numberValue() == 9.0,
        "callback errors preserve object side effects and hosted adapters");
    const ScriptResult recovered = runSameRealm(failures,
        "var recoveredText=JSON.stringify({value:4});");
    expect(recovered.succeeded() &&
        stringBinding(failures, "recoveredText", "{\"value\":4}"),
        "a valid same-realm stringify succeeds after callback failure");
}

void testResourceExhaustionAndRealmReset()
{
    RuntimeLimits limits;
    limits.maxCallDepth = 1u;
    RuntimeContext bounded(limits);
    const ScriptResult exhausted = run(bounded,
        "JSON.parse(\"1\",function(key,value){return value;});");
    expect(!exhausted.succeeded() &&
        exhausted.runtimeError.code == RuntimeErrorCode::CallDepthExceeded,
        "portable JSON callback entry obeys the existing logical call-depth budget");

    RuntimeContext reset;
    const ScriptResult before = run(reset,
        "var old={toJSON:function(key){return 8;}};"
        "var oldText=JSON.stringify(old);");
    const ScriptResult after = run(reset,
        "var newText=JSON.stringify({value:2});");
    expect(before.succeeded() && after.succeeded() &&
        stringBinding(reset, "newText", "{\"value\":2}") &&
        binding(reset, "old") == nullptr,
        "realm reset releases callback state and leaves later JSON work valid");
}

} // namespace

int main()
{
    testOrdinaryArrowAndKeys();
    testSharedNonCyclicReferences();
    testInheritedAndNativeHostedCallbacks();
    testOmissionCyclesAndSnapshotMutation();
    testReviverCallbacksAndErrorRecovery();
    testResourceExhaustionAndRealmReset();
    std::cout << "Navigator JavaScript JS130 portable JSON callback checks: "
        << checks - failures << '/' << checks << " passed\n";
    return failures == 0u ? 0 : 1;
}

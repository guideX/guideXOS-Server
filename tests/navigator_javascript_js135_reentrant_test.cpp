#include "navigator_javascript/runtime.h"
#include "navigator_javascript_js135_memory_diagnostics.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace gxos::javascript;

namespace {

std::uint32_t g_checks = 0u;
std::uint32_t g_failures = 0u;

void check(bool condition, const char* name)
{
    ++g_checks;
    if (!condition) ++g_failures;
    std::printf("check_%03u=%s:%s\n", g_checks,
        condition ? "PASS" : "FAIL", name);
}

SourceView source(const char* text)
{
    return SourceView(text, std::strlen(text));
}

bool booleanBinding(const RuntimeContext& runtime, const char* name)
{
    const Value* value = runtime.lookup(source(name));
    return value != nullptr && value->isBoolean() && value->booleanValue();
}

bool numberBinding(const RuntimeContext& runtime, const char* name,
    double expected)
{
    const Value* value = runtime.lookup(source(name));
    return value != nullptr && value->isNumber() &&
        std::fabs(value->numberValue() - expected) < 0.000001;
}

bool run(RuntimeContext& runtime, const char* text, bool sameRealm,
    RuntimeErrorCode expectedError = RuntimeErrorCode::None)
{
    const ScriptResult result = sameRealm
        ? runtime.executeInSameRealm(source(text))
        : runtime.execute(source(text));
    if (!result.succeeded() && expectedError == RuntimeErrorCode::None) {
        std::printf("script_status=%u\nscript_runtime_error=%s\n"
            "script_lexer_error=%u\nscript_parser_error=%u\n",
            static_cast<unsigned>(result.status),
            runtimeErrorCodeName(result.runtimeError.code),
            static_cast<unsigned>(result.lexerError.code),
            static_cast<unsigned>(result.parserError.code));
    }
    return expectedError == RuntimeErrorCode::None
        ? result.succeeded()
        : !result.succeeded() && result.runtimeError.code == expectedError;
}

void printAllocationWindow(const char* prefix,
    const js135::AllocationSnapshot& before,
    const js135::AllocationSnapshot& after)
{
    std::printf("%s_before_current_tracked_bytes=%llu\n", prefix,
        static_cast<unsigned long long>(before.currentBytes));
    std::printf("%s_after_current_tracked_bytes=%llu\n", prefix,
        static_cast<unsigned long long>(after.currentBytes));
    std::printf("%s_process_peak_tracked_bytes=%llu\n", prefix,
        static_cast<unsigned long long>(after.peakBytes));
    std::printf("%s_current_tracked_delta_bytes=%lld\n", prefix,
        static_cast<long long>(after.currentBytes) -
            static_cast<long long>(before.currentBytes));
    std::printf("%s_peak_tracked_additional_bytes=%lld\n", prefix,
        static_cast<long long>(after.peakBytes) -
            static_cast<long long>(before.currentBytes));
    std::printf("%s_allocation_count=%llu\n", prefix,
        static_cast<unsigned long long>(after.allocationCount -
            before.allocationCount));
    std::printf("%s_free_count=%llu\n", prefix,
        static_cast<unsigned long long>(after.freeCount - before.freeCount));
}

int testNestedSemantics()
{
    RuntimeContext runtime;
    js135::resetJsonDiagnostics();
    js135::resetAllocationPeak();
    const js135::AllocationSnapshot before = js135::allocationSnapshot();
    const bool executed = run(runtime,
        "var trace='';var laterValue=0;"
        "function rev(k,v){trace=trace+k+',';"
        "if(k===\"first\")this.later=9;"
        "if(k===\"gone\")return undefined;"
        "if(k===\"nested\")return {changed:7};return v;}"
        "var parsed=JSON.parse('{\"first\":1,\"later\":2,\"gone\":3,\"nested\":{\"leaf\":4}}',rev);"
        "var orderOk=trace===\"first,later,gone,leaf,nested,,\";"
        "var mutationOk=parsed.later===9;"
        "var deleteOk=!parsed.hasOwnProperty(\"gone\");"
        "var replaceOk=parsed.nested.changed===7;"
        "var rootHolderOk=false;"
        "JSON.parse(\"5\",function(k,v){if(k===\"\")rootHolderOk=this[\"\"]===5;return v;});"
        "var holes=JSON.parse('[1,2,3]',function(k,v){"
        "if(k===\"1\")return undefined;if(k===\"2\")return [8];return v;});"
        "var holesOk=holes.length===3&&!holes.hasOwnProperty(\"1\")&&"
        "JSON.stringify(holes)===\"[1,null,[8]]\";"
        "var nestedCalls=0;function inner(k,v){nestedCalls++;return v;}"
        "function outer(k,v){if(k===\"x\")return JSON.parse('{\"y\":2}',inner);return v;}"
        "var nested=JSON.parse('{\"x\":0}',outer);"
        "var nestedParseOk=nested.x.y===2&&nestedCalls===2;"
        "var toJSONCalls=0;var child={toJSON:function(k){toJSONCalls++;"
        "return JSON.parse('{\"z\":4}',inner);}};"
        "var serialized=JSON.stringify({child:child});"
        "var toJSONParseOk=toJSONCalls===1&&serialized===\"{\\\"child\\\":{\\\"z\\\":4}}\";"
        "var fallbackCalls=0;Math.toJSON=function(k){fallbackCalls++;"
        "return JSON.parse('{\"fallback\":6}',inner);};"
        "var fallbackSerialized=JSON.stringify(Math);"
        "var hostedFallbackOk=fallbackCalls===1&&fallbackSerialized==="
        "\"{\\\"fallback\\\":6}\";",
        false);
    if (const Value* trace = runtime.lookup(source("trace"))) {
        const std::string rendered = runtime.stringValue(*trace);
        std::printf("callback_trace=%s\n", rendered.c_str());
    }
    check(executed, "mixed parse/reviver/serializer script executes");
    check(booleanBinding(runtime, "orderOk"),
        "post-order callback order remains stable");
    check(booleanBinding(runtime, "mutationOk"),
        "later property values are read live after earlier mutation");
    check(booleanBinding(runtime, "deleteOk"),
        "undefined still deletes object properties");
    check(booleanBinding(runtime, "replaceOk"),
        "reviver object replacement preserves shared identity");
    check(booleanBinding(runtime, "rootHolderOk"),
        "primitive root holder keeps the empty-string property");
    check(booleanBinding(runtime, "holesOk"),
        "Array holes and replacements survive nested serialization");
    check(booleanBinding(runtime, "nestedParseOk"),
        "reviver can invoke another parse with its own reviver");
    check(booleanBinding(runtime, "toJSONParseOk"),
        "toJSON can invoke parse and reviver before serialization resumes");
    check(booleanBinding(runtime, "hostedFallbackOk"),
        "hosted serializer fallback can invoke toJSON and nested parse");
    const js135::AllocationSnapshot after = js135::allocationSnapshot();
    printAllocationWindow("mixed_semantics", before, after);
    return static_cast<int>(g_failures);
}

int testNestedParseDepth()
{
    RuntimeContext runtime;
    js135::resetJsonDiagnostics();
    js135::resetAllocationPeak();
    const js135::AllocationSnapshot before = js135::allocationSnapshot();
    const bool boundedFailure = run(runtime,
        "var entered=0;function again(k,v){entered++;return JSON.parse('1',again);}"
        "JSON.parse('1',again);", false,
        RuntimeErrorCode::CallDepthExceeded);
    check(boundedFailure,
        "nested revivers stop at the existing call-frame limit");
    check(numberBinding(runtime, "entered", 32.0),
        "call-frame admission occurs before callback 33 enters");
    const js135::AllocationSnapshot failed = js135::allocationSnapshot();
    printAllocationWindow("nested_parse_failure", before, failed);
    const bool recovered = run(runtime,
        "var recovered=JSON.parse('{\"ok\":1}');"
        "var recoveredOk=recovered.ok===1&&entered===32;", true);
    check(recovered && booleanBinding(runtime, "recoveredOk"),
        "valid parse succeeds in the same realm after nested depth failure");
    const js135::AllocationSnapshot afterRecovery =
        js135::allocationSnapshot();
    printAllocationWindow("nested_parse_after_recovery", failed,
        afterRecovery);
    return static_cast<int>(g_failures);
}

int testNestedStringifyDepth()
{
    RuntimeContext runtime;
    js135::resetJsonDiagnostics();
    js135::resetAllocationPeak();
    const js135::AllocationSnapshot before = js135::allocationSnapshot();
    const bool boundedFailure = run(runtime,
        "var entered=0;function again(k){entered++;"
        "return JSON.stringify({toJSON:again});}"
        "JSON.stringify({toJSON:again});", false,
        RuntimeErrorCode::CallDepthExceeded);
    check(boundedFailure,
        "nested toJSON serializers stop at the existing call-frame limit");
    check(numberBinding(runtime, "entered", 32.0),
        "serializer callback admission occurs before callback 33 enters");
    const js135::AllocationSnapshot failed = js135::allocationSnapshot();
    printAllocationWindow("nested_stringify_failure", before, failed);
    const bool recovered = run(runtime,
        "var small=JSON.stringify({toJSON:function(k){return 4;}});"
        "var recoveredOk=small===\"4\"&&entered===32;", true);
    check(recovered && booleanBinding(runtime, "recoveredOk"),
        "valid stringify succeeds after nested toJSON depth failure");
    const js135::AllocationSnapshot afterRecovery =
        js135::allocationSnapshot();
    printAllocationWindow("nested_stringify_after_recovery", failed,
        afterRecovery);
    return static_cast<int>(g_failures);
}

int testNestedErrorAndReuse()
{
    RuntimeContext runtime;
    js135::resetJsonDiagnostics();
    js135::resetAllocationPeak();
    const js135::AllocationSnapshot before = js135::allocationSnapshot();
    const bool callbackFailure = run(runtime,
        "var sideEffect=0;function bad(k,v){if(k===\"x\"){sideEffect=9;"
        "JSON.parse('{');}return v;}JSON.parse('{\"x\":1}',bad);",
        false, RuntimeErrorCode::SyntaxError);
    check(callbackFailure,
        "nested JSON syntax errors propagate through the reviver");
    check(numberBinding(runtime, "sideEffect", 9.0),
        "completed callback side effects remain visible after nested failure");
    const js135::AllocationSnapshot failed = js135::allocationSnapshot();
    printAllocationWindow("nested_parse_syntax_failure", before, failed);
    const bool recovered = run(runtime,
        "var next=JSON.parse('{\"ok\":1}',function(k,v){return v;});"
        "var recoveredOk=next.ok===1&&sideEffect===9;", true);
    check(recovered && booleanBinding(runtime, "recoveredOk"),
        "same realm can parse and revive after callback failure");
    const js135::AllocationSnapshot afterRecovery =
        js135::allocationSnapshot();
    printAllocationWindow("nested_parse_syntax_after_recovery", failed,
        afterRecovery);
    const std::string excessiveJsonDepth = std::string(33u, '[') + "0" +
        std::string(33u, ']');
    const std::string nestedDepthFailureScript =
        "var nestedSideEffect=0;function deep(k,v){if(k===\"x\"){"
        "nestedSideEffect=11;JSON.parse('" + excessiveJsonDepth +
        "');}return v;}JSON.parse('{\"x\":1}',deep);";
    const bool nestedDepthFailure = run(runtime,
        nestedDepthFailureScript.c_str(), true,
        RuntimeErrorCode::JsonNestingLimitExceeded);
    check(nestedDepthFailure,
        "nested parse reports its JSON nesting limit through the reviver");
    check(numberBinding(runtime, "nestedSideEffect", 11.0),
        "side effects before nested JSON depth failure remain visible");
    const bool recoveredAfterDepthFailure = run(runtime,
        "var depthRecovery=JSON.parse('{\"ok\":3}');"
        "var depthRecoveryOk=depthRecovery.ok===3&&nestedSideEffect===11;",
        true);
    check(recoveredAfterDepthFailure &&
            booleanBinding(runtime, "depthRecoveryOk"),
        "same realm recovers after nested JSON depth exhaustion");
    return static_cast<int>(g_failures);
}

int testRepeatedParseRetention()
{
    RuntimeContext runtime;
    js135::resetJsonDiagnostics();
    js135::resetAllocationPeak();
    const js135::AllocationSnapshot before = js135::allocationSnapshot();
    bool succeeded = true;
    for (std::size_t index = 0u; index < 64u; ++index) {
        succeeded = run(runtime, "var item=JSON.parse('{\"k\":1}');",
            true) && succeeded;
    }
    const js135::AllocationSnapshot afterLoop =
        js135::allocationSnapshot();
    printAllocationWindow("repeated_64_parse", before, afterLoop);
    check(succeeded && runtime.objectCount() >= 64u,
        "64 sequential parses complete and retain their realm objects");
    runtime.reset();
    const js135::AllocationSnapshot afterReset =
        js135::allocationSnapshot();
    printAllocationWindow("after_realm_reset", afterLoop, afterReset);
    check(runtime.execute(source("var afterReset=JSON.parse('3');")).succeeded(),
        "realm accepts another valid operation after reset");
    return static_cast<int>(g_failures);
}

int testDeepHostedSerializerComposition()
{
    RuntimeContext runtime;
    js135::resetJsonDiagnostics();
    js135::resetAllocationPeak();
    const js135::AllocationSnapshot before = js135::allocationSnapshot();
    const bool boundedFailure = run(runtime,
        "var entered=0;"
        "function leafToJSON(k){entered++;return JSON.stringify(Math);}"
        "function makeTree(){var value={toJSON:leafToJSON};var i=1;"
        "while(i<32){value={child:value};i++;}return value;}"
        "Math.toJSON=function(k){return makeTree();};"
        "JSON.stringify(Math);", false,
        RuntimeErrorCode::CallDepthExceeded);
    check(boundedFailure,
        "deep hosted serializers unwind at the shared call-frame limit");
    const Value* enteredValue = runtime.lookup(source("entered"));
    const bool callbackEntered = enteredValue != nullptr &&
        enteredValue->isNumber() && enteredValue->numberValue() > 0.0 &&
        enteredValue->numberValue() <= 32.0;
    std::printf("deep_serializer_callback_count=%.0f\n",
        enteredValue != nullptr && enteredValue->isNumber()
            ? enteredValue->numberValue() : 0.0);
    check(callbackEntered,
        "deep serializer callbacks stop within the admitted shared depth");
    const js135::JsonDiagnosticsSnapshot failedJson =
        js135::jsonDiagnosticsSnapshot();
    check(failedJson.maximumActiveOperations[
            static_cast<std::size_t>(js135::JsonOperationKind::Serialize)] ==
            32u &&
        failedJson.maximumActiveOperations[
            static_cast<std::size_t>(js135::JsonOperationKind::HostedSerialize)] ==
            32u,
        "portable fallback and hosted serializer nesting are both bounded");
    const js135::AllocationSnapshot failed = js135::allocationSnapshot();
    printAllocationWindow("deep_hosted_serializer_failure", before, failed);
    const bool recovered = run(runtime,
        "var recovered=JSON.stringify({ok:1});"
        "var recoveredOk=recovered===\"{\\\"ok\\\":1}\"&&entered>0;",
        true);
    check(recovered && booleanBinding(runtime, "recoveredOk"),
        "serializer remains usable after maximum-depth fallback unwinds");
    const js135::JsonDiagnosticsSnapshot afterJson =
        js135::jsonDiagnosticsSnapshot();
    bool operationsCleared = true;
    for (std::size_t index = 0u; index <
            static_cast<std::size_t>(js135::JsonOperationKind::Count); ++index) {
        operationsCleared = operationsCleared &&
            afterJson.activeOperations[index] == 0u;
    }
    check(operationsCleared,
        "nested serializer operation ownership clears after failure and reuse");
    const js135::AllocationSnapshot afterRecovery =
        js135::allocationSnapshot();
    printAllocationWindow("deep_hosted_serializer_after_recovery", failed,
        afterRecovery);
    return static_cast<int>(g_failures);
}

} // namespace

extern "C" int navigator_javascript_js135_run_case(std::uint32_t caseId,
    std::uint32_t* checks, std::uint32_t* failures)
{
    g_checks = 0u;
    g_failures = 0u;
    switch (caseId) {
    case 1u: (void)testNestedSemantics(); break;
    case 2u: (void)testNestedParseDepth(); break;
    case 3u: (void)testNestedStringifyDepth(); break;
    case 4u: (void)testNestedErrorAndReuse(); break;
    case 5u: (void)testRepeatedParseRetention(); break;
    case 6u: (void)testDeepHostedSerializerComposition(); break;
    default:
        ++g_checks;
        ++g_failures;
        std::printf("unknown JS135 case id=%u\n", caseId);
        break;
    }
    if (checks != nullptr) *checks = g_checks;
    if (failures != nullptr) *failures = g_failures;
    std::printf("JS135 case %u checks: %u/%u passed\n", caseId,
        g_checks - g_failures, g_checks);
    return g_failures == 0u ? 0 : 1;
}

#include "navigator_javascript/runtime.h"
#include "navigator_javascript/navigator_script_host.h"
#include "navigator_javascript/hosted_runtime_entry.h"
#if defined(GXOS_JS138_TEST_WINDOWS_STACK_ADMISSION)
#include "navigator_javascript/hosted_windows_stack_admission.h"
#endif
#include "navigator_javascript_js135_memory_diagnostics.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <thread>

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

std::string leftAssociatedSum(std::size_t additions)
{
    std::string expression = "1";
    for (std::size_t index = 0u; index < additions; ++index)
        expression += "+1";
    return expression;
}

bool invokeNamed(RuntimeContext& runtime, const char* name,
    Value& result, RuntimeErrorCode& error)
{
    const Value* function = runtime.lookup(source(name));
    if (function == nullptr || !function->isFunction()) {
        error = RuntimeErrorCode::InvalidFunction;
        return false;
    }
    const std::vector<Value> noArguments;
    return runtime.invokeFunctionInSameRealm(*function, noArguments, result,
        error);
}

int testHostedEvaluatorExpressionAdmission()
{
    RuntimeContext runtime;
    const std::string boundary = leftAssociatedSum(
        kMaxJavaScriptHostedEvaluatorDepth - 2u);
    const std::string excessive = leftAssociatedSum(
        kMaxJavaScriptHostedEvaluatorDepth + 8u);
    const std::string program =
        "var sideEffects=0;function boundary(){return " + boundary +
        ";}function excessive(){sideEffects=sideEffects+1;return " +
        excessive + ";}function recover(){return 42;}";
    check(runtime.execute(source(program.c_str())).succeeded(),
        "left-deep hosted evaluator fixtures parse and install");

    Value result;
    RuntimeErrorCode error = RuntimeErrorCode::None;
    const bool boundarySucceeded = invokeNamed(runtime, "boundary", result,
        error);
    check(boundarySucceeded && result.isNumber() &&
            result.numberValue() ==
                static_cast<double>(kMaxJavaScriptHostedEvaluatorDepth - 1u),
        "left-deep expression at the evaluator boundary completes");

    error = RuntimeErrorCode::None;
    const bool excessiveRejected = !invokeNamed(runtime, "excessive", result,
            error) &&
        error == RuntimeErrorCode::HostedEvaluatorDepthExceeded;
    check(excessiveRejected,
        "left-deep expression beyond the evaluator boundary fails explicitly");
    check(numberBinding(runtime, "sideEffects", 1.0),
        "side effects completed before evaluator exhaustion remain visible");

    error = RuntimeErrorCode::None;
    const bool recovered = invokeNamed(runtime, "recover", result, error);
    check(recovered && result.isNumber() && result.numberValue() == 42.0,
        "a valid hosted function succeeds after depth rejection unwinds");
    return static_cast<int>(g_failures);
}

int testHostedEvaluatorStatementAdmission()
{
    RuntimeContext runtime;
    std::string nestedIfs;
    for (std::size_t index = 0u; index <
            kMaxJavaScriptHostedEvaluatorDepth + 8u; ++index)
        nestedIfs += "if(true)";
    const std::string program =
        "var statementEffects=0;function deepStatements(){"
        "statementEffects=statementEffects+1;" + nestedIfs +
        "return 9;}function recoverStatement(){return 7;}";
    check(runtime.execute(source(program.c_str())).succeeded(),
        "nested statement fixture parses under existing parser limits");

    Value result;
    RuntimeErrorCode error = RuntimeErrorCode::None;
    const bool rejected = !invokeNamed(runtime, "deepStatements", result,
            error) &&
        error == RuntimeErrorCode::HostedEvaluatorDepthExceeded;
    check(rejected,
        "nested statements stop at the shared hosted evaluator budget");
    check(numberBinding(runtime, "statementEffects", 1.0),
        "statement-prefix mutation remains visible after bounded failure");
    error = RuntimeErrorCode::None;
    const bool recovered = invokeNamed(runtime, "recoverStatement", result,
        error);
    check(recovered && result.isNumber() && result.numberValue() == 7.0,
        "statement-depth rejection leaves the evaluator reusable");
    return static_cast<int>(g_failures);
}

int testHostAdapterReentryAdmission()
{
    RuntimeLimits successfulLimits;
    NavigatorScriptExecutionHarness successful(successfulLimits);
    RuntimeErrorCode error = RuntimeErrorCode::None;
    check(successful.loadHtml("file:///js137-host-reentry.html",
            "<html><body><button id=\"target\">go</button></body></html>",
            error) && successful.relayout(),
        "Navigator HostAdapter event fixture loads");
    std::uint64_t target = 0u;
    for (const gxos::web::HtmlElementRef& element :
            successful.document().structuralElements) {
        if (element.id == "target") target = element.serial;
    }
    const ScriptResult setup = successful.execute(
        "var target=document.getElementById(\"target\");var hits=0;"
        "target.addEventListener(\"click\",function(){hits=hits+1;"
        "target.setAttribute(\"data-hit\",\"yes\");});");
    check(target != 0u && setup.succeeded(),
        "JavaScript event callback registers through the host adapter");
    error = RuntimeErrorCode::None;
    const bool dispatched = successful.dispatchClick(target, error);
    check(dispatched && error == RuntimeErrorCode::None &&
            numberBinding(successful.runtime(), "hits", 1.0),
        "HostAdapter callback can synchronously call back into HostAdapter");

    RuntimeLimits boundedLimits;
    boundedLimits.maxHostedEvaluatorDepth = 12u;
    NavigatorScriptExecutionHarness bounded(boundedLimits);
    error = RuntimeErrorCode::None;
    const bool boundedLoaded = bounded.loadHtml(
        "file:///js137-host-reentry-limit.html",
        "<html><body><button id=\"target\">go</button></body></html>",
        error) && bounded.relayout();
    std::uint64_t boundedTarget = 0u;
    for (const gxos::web::HtmlElementRef& element :
            bounded.document().structuralElements) {
        if (element.id == "target") boundedTarget = element.serial;
    }
    const ScriptResult boundedSetup = bounded.execute(
        "var target=document.getElementById(\"target\");var clicks=0;"
        "function nested(){clicks=clicks+1;target.click();}"
        "target.addEventListener(\"click\",nested);");
    check(boundedLoaded && boundedTarget != 0u && boundedSetup.succeeded(),
        "bounded reentrant event callback registers");
    error = RuntimeErrorCode::None;
    const bool dispatchResult = bounded.dispatchClick(boundedTarget, error);
    check(!dispatchResult && error ==
            RuntimeErrorCode::HostedEvaluatorDepthExceeded,
        "nested HostAdapter event dispatch shares evaluator admission");
    const Value* clicks = bounded.runtime().lookup(source("clicks"));
    check(clicks != nullptr && clicks->isNumber() &&
            clicks->numberValue() > 0.0 && clicks->numberValue() < 100.0,
        "nested host callback stops after bounded visible work");
    const ScriptResult recovery = bounded.execute(
        "var recoveredAfterReentry=clicks>0;");
    check(recovery.succeeded() &&
            booleanBinding(bounded.runtime(), "recoveredAfterReentry"),
        "same HostAdapter realm accepts work after reentry exhaustion");
    return static_cast<int>(g_failures);
}

struct InjectedStackBudget {
    std::size_t admittedCalls = 0u;
    std::size_t calls = 0u;
    HostedStackAdmissionResult rejection =
        HostedStackAdmissionResult::BudgetExceeded;
};

HostedStackAdmissionResult injectedStackAdmission(void* opaque,
    std::size_t requiredHeadroomBytes)
{
    auto* budget = static_cast<InjectedStackBudget*>(opaque);
    if (budget == nullptr || requiredHeadroomBytes !=
            kHostedEvaluatorNextEntryHeadroomBytes)
        return HostedStackAdmissionResult::BoundsUnavailable;
    ++budget->calls;
    return budget->calls <= budget->admittedCalls
        ? HostedStackAdmissionResult::Admitted : budget->rejection;
}

int testHostedByteAdmission()
{
    RuntimeContext runtime;
    const ScriptResult setup = runtime.execute(source(
        "var byteAdmissionEffects=0;"
        "function byteAdmissionWork(){byteAdmissionEffects="
        "byteAdmissionEffects+1;return 4+4;}"));
    check(setup.succeeded(),
        "byte-admission fixture is prepared before provider injection");

    InjectedStackBudget budget;
    budget.admittedCalls = 5u;
    runtime.setHostedStackAdmissionProvider(&injectedStackAdmission,
        &budget);
    Value result;
    RuntimeErrorCode error = RuntimeErrorCode::None;
    const bool completed = invokeNamed(runtime, "byteAdmissionWork", result,
        error);
    check(!completed && error == RuntimeErrorCode::HostedStackBudgetExceeded,
        "injected low headroom returns HostedStackBudgetExceeded");
    check(budget.calls > budget.admittedCalls &&
            numberBinding(runtime, "byteAdmissionEffects", 1.0),
        "admission rejects before the next statement and preserves prior writes");
    check(std::string(runtimeErrorCodeName(
            RuntimeErrorCode::HostedStackBudgetExceeded)) ==
            "HostedStackBudgetExceeded",
        "stack-budget error name is stable");

    budget = InjectedStackBudget{};
    budget.rejection = HostedStackAdmissionResult::BoundsUnavailable;
    error = RuntimeErrorCode::None;
    const bool boundsCompleted = invokeNamed(runtime, "byteAdmissionWork",
        result, error);
    check(!boundsCompleted &&
            error == RuntimeErrorCode::HostedStackBoundsUnavailable,
        "unavailable stack bounds fail closed with a separate classification");

    budget = InjectedStackBudget{};
    budget.admittedCalls = (std::numeric_limits<std::size_t>::max)();
    error = RuntimeErrorCode::None;
    const bool recovered = invokeNamed(runtime, "byteAdmissionWork", result,
        error);
    check(recovered && error == RuntimeErrorCode::None && result.isNumber() &&
            result.numberValue() == 8.0 &&
            numberBinding(runtime, "byteAdmissionEffects", 2.0),
        "same realm succeeds after injected stack-admission rejection");
    runtime.setHostedStackAdmissionProvider(nullptr, nullptr);
    return static_cast<int>(g_failures);
}

int testHostedRuntimeThreadOwnership()
{
    auto runtime = std::make_unique<RuntimeContext>();
    check(runtime->execute(source("var ownerThreadValue=41;")).succeeded(),
        "owner-thread runtime fixture initializes");

    HostedRuntimeEntryGate gate;
    std::atomic<int> foreignStatus{-1};
    std::atomic<unsigned> foreignMutations{0u};
    std::atomic<bool> shutdownStarted{false};
    std::atomic<bool> shutdownReturned{false};
    bool closeResult = false;
    std::thread shutdown;
    {
        HostedRuntimeEntryScope beforeOwner(gate);
        check(beforeOwner.status() ==
                HostedRuntimeEntryStatus::OwnerNotEstablished,
            "entry before Navigator main establishes ownership cannot claim it");
    }
    check(gate.establishCurrentThreadAsOwner() ==
            HostedRuntimeEntryStatus::Entered,
        "designated lifecycle entry explicitly establishes the owner token");
    {
        HostedRuntimeEntryScope owner(gate);
        check(owner.entered(), "owner-thread execution enters after explicit binding");
        {
            HostedRuntimeEntryScope nested(gate);
            check(nested.entered(), "same-thread synchronous reentry succeeds");
        }

        std::thread foreign([&] {
            HostedRuntimeEntryScope entry(gate);
            foreignStatus.store(static_cast<int>(entry.status()),
                std::memory_order_release);
            if (entry.entered()) {
                foreignMutations.fetch_add(1u, std::memory_order_relaxed);
                (void)runtime->execute(source("ownerThreadValue=99;"));
            }
        });
        foreign.join();
        check(foreignStatus.load(std::memory_order_acquire) ==
                static_cast<int>(HostedRuntimeEntryStatus::WrongThread),
            "foreign-thread entry is rejected before runtime access");
        check(foreignMutations.load(std::memory_order_relaxed) == 0u &&
                numberBinding(*runtime, "ownerThreadValue", 41.0),
            "rejected cross-thread operation leaves the realm unchanged");
        const ScriptResult afterRejection = runtime->executeInSameRealm(
            source("ownerThreadValue=ownerThreadValue+1;"));
        check(afterRejection.succeeded() &&
                numberBinding(*runtime, "ownerThreadValue", 42.0),
            "owner-thread execution remains valid after a rejected foreign entry");

        shutdown = std::thread([&] {
            shutdownStarted.store(true, std::memory_order_release);
            closeResult = gate.closeAndWait();
            shutdownReturned.store(true, std::memory_order_release);
        });
        while (!shutdownStarted.load(std::memory_order_acquire))
            std::this_thread::yield();
        const auto deadline = std::chrono::steady_clock::now() +
            std::chrono::seconds(2);
        while (!gate.shuttingDownForTesting() &&
                std::chrono::steady_clock::now() < deadline)
            std::this_thread::yield();
        check(gate.shuttingDownForTesting(),
            "shutdown closes admission before waiting for active entries");
        HostedRuntimeEntryScope duringShutdown(gate);
        check(duringShutdown.status() ==
                HostedRuntimeEntryStatus::ShuttingDown,
            "entry attempted during shutdown is rejected explicitly");
        check(!shutdownReturned.load(std::memory_order_acquire),
            "shutdown waits while the owner entry remains active");
    }

    // The detached waiter has now observed the final entry leave; runtime
    // destruction is sequenced after that completion signal.
    shutdown.join();
    check(closeResult && shutdownReturned.load(std::memory_order_acquire),
        "shutdown completes after the owner entry leaves");
    runtime.reset();
    check(runtime == nullptr,
        "runtime storage can be destroyed after active entries finish");
    return static_cast<int>(g_failures);
}

#if defined(GXOS_JS138_TEST_WINDOWS_STACK_ADMISSION)
int testActualHostedWindowsStackAdmission()
{
    RuntimeContext runtime;
    const ScriptResult setup = runtime.execute(source(
        "var actualStackAdmissionValue=0;"
        "function actualStackAdmissionWork(){"
        "actualStackAdmissionValue=actualStackAdmissionValue+1;return 42;}"));
    check(setup.succeeded(),
        "actual Windows stack-admission fixture initializes");
    runtime.setHostedStackAdmissionProvider(
        &admitHostedWindowsStack, nullptr);
    Value result;
    RuntimeErrorCode error = RuntimeErrorCode::None;
    const bool completed = invokeNamed(runtime, "actualStackAdmissionWork",
        result, error);
    check(completed && error == RuntimeErrorCode::None && result.isNumber() &&
            result.numberValue() == 42.0 &&
            numberBinding(runtime, "actualStackAdmissionValue", 1.0),
        "real GetCurrentThreadStackLimits and VirtualQuery admission succeeds on the guarded worker");
    runtime.setHostedStackAdmissionProvider(nullptr, nullptr);
    return static_cast<int>(g_failures);
}
#endif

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
    case 7u: (void)testHostedEvaluatorExpressionAdmission(); break;
    case 8u: (void)testHostedEvaluatorStatementAdmission(); break;
    case 9u: (void)testHostAdapterReentryAdmission(); break;
    case 10u: (void)testHostedByteAdmission(); break;
    case 11u: (void)testHostedRuntimeThreadOwnership(); break;
#if defined(GXOS_JS138_TEST_WINDOWS_STACK_ADMISSION)
    case 12u: (void)testActualHostedWindowsStackAdmission(); break;
#endif
    default:
        ++g_checks;
        ++g_failures;
        std::printf("unknown JS13x case id=%u\n", caseId);
        break;
    }
    if (checks != nullptr) *checks = g_checks;
    if (failures != nullptr) *failures = g_failures;
    std::printf("JS13%u case %u checks: %u/%u passed\n",
        caseId >= 7u ? 7u : 5u, caseId,
        g_checks - g_failures, g_checks);
    return g_failures == 0u ? 0 : 1;
}

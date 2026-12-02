#include "navigator_javascript/execution_core.h"
#include "navigator_javascript/frontend_storage.h"
#include "navigator_javascript/lexer.h"
#include "navigator_javascript/parser.h"

#include <cstddef>
#include <cstdio>

using namespace gxos::javascript;

namespace {

struct TestBacking {
    Token tokens[256];
    AstNode nodes[1024];
    AstNodeId children[1024];
    alignas(8) unsigned char parserScratch[64u * 1024u];
    EnvironmentRecord environments[16];
    Binding bindings[128];
    char bindingNames[8192];
    RuntimeStringRecord strings[64];
    char stringBytes[8192];
    FunctionRecord functions[32];
    PortableCallFrame calls[8];
    Value arguments[32];
    PortableExecutionFrame execution[256];
};

TestBacking boundedBacking;
TestBacking unsupportedBacking;
TestBacking groupedBacking;
TestBacking callFrameBacking;
TestBacking argumentBacking;
std::size_t assertionsPassed = 0u;
std::size_t assertionsFailed = 0u;

bool expect(bool condition, const char* label)
{
    if (condition) {
        ++assertionsPassed;
        return true;
    }
    ++assertionsFailed;
    std::fprintf(stderr, "FAIL: %s\n", label);
    return false;
}

bool parseProgram(const char* source, std::size_t sourceLength,
    TestBacking& backing, Ast& ast)
{
    const SourceView sourceView(source, sourceLength);
    TokenBuffer tokens{backing.tokens, sizeof(backing.tokens) /
        sizeof(backing.tokens[0])};
    Lexer lexer;
    const LexerResult lexed = lexer.tokenizeInto(sourceView, tokens);
    if (!lexed.succeeded()) return false;

    ast.setSource(sourceView);
    FrontendArena scratch(backing.parserScratch,
        sizeof(backing.parserScratch));
    Parser parser;
    ParserError error;
    return parser.parseInto(makeTokenView(sourceView, tokens), ast, scratch,
        error);
}

bool initializeStores(TestBacking& backing, RuntimeGeneration generation,
    EnvironmentStore& environments, EnvironmentId& root,
    RuntimeStringStore& strings, FunctionStore& functions)
{
    EnvironmentError environmentError;
    if (!environments.configure(EnvironmentStorageView{
            backing.environments, sizeof(backing.environments) /
                sizeof(backing.environments[0]), backing.bindings,
            sizeof(backing.bindings) / sizeof(backing.bindings[0]),
            backing.bindingNames, sizeof(backing.bindingNames)}, generation,
            environmentError) ||
        !environments.createRoot(EnvironmentLimits(), root, environmentError))
        return false;

    RuntimeStringError stringError;
    if (!strings.configure(RuntimeStringStorageView{backing.strings,
            sizeof(backing.strings) / sizeof(backing.strings[0]),
            backing.stringBytes, sizeof(backing.stringBytes)}, generation,
            stringError)) return false;

    FunctionStoreError functionError;
    return functions.configure(FunctionStorageView{backing.functions,
        sizeof(backing.functions) / sizeof(backing.functions[0])},
        generation, 0u, functionError);
}

} // namespace

int main()
{
    const char boundedSource[] = "let side=7;";
    Ast boundedAst(SourceView(boundedSource, sizeof(boundedSource) - 1u),
        AstStorageView{boundedBacking.nodes,
            sizeof(boundedBacking.nodes) / sizeof(boundedBacking.nodes[0]),
            boundedBacking.children,
            sizeof(boundedBacking.children) / sizeof(
                boundedBacking.children[0])});
    EnvironmentStore boundedEnvironments;
    RuntimeStringStore boundedStrings;
    FunctionStore boundedFunctions;
    EnvironmentId boundedRoot = kInvalidEnvironmentId;
    const bool boundedParsed = parseProgram(boundedSource,
        sizeof(boundedSource) - 1u, boundedBacking, boundedAst);
    if (!expect(boundedParsed,
            "caller-backed bounded program parses") ||
        !expect(initializeStores(boundedBacking, 1u, boundedEnvironments,
            boundedRoot, boundedStrings, boundedFunctions),
            "caller-backed realm stores configure")) return 1;

    PortableExecutionStorageView noFrames;
    PortableExecutionLimits limits;
    std::size_t steps = 0u;
    PortableExecutionCore noFrameCore(boundedAst, boundedStrings,
        boundedEnvironments, boundedFunctions, noFrames, limits, steps);
    Value resultValue = Value::undefined();
    PortableExecutionResult result;
    const bool noFrameSucceeded = noFrameCore.run(boundedAst.root(),
        boundedRoot, resultValue, result);
    EnvironmentError sideLookupError;
    const Binding* side = boundedEnvironments.resolveLocal(boundedRoot,
        SourceView("side", 4u), sideLookupError);
    if (!expect(!noFrameSucceeded && result.error.code ==
            PortableExecutionErrorCode::ExecutionFrameCapacityExhausted &&
            !result.preflightCompleted,
            "missing execution frames fail before selecting recursive evaluation") ||
        !expect(side == nullptr && resultValue.isUndefined(),
            "missing execution-frame backing preserves global side effects"))
        return 1;

    const PortableExecutionStorageView frames{
        boundedBacking.calls, sizeof(boundedBacking.calls) /
            sizeof(boundedBacking.calls[0]),
        boundedBacking.arguments, sizeof(boundedBacking.arguments) /
            sizeof(boundedBacking.arguments[0]),
        boundedBacking.execution, sizeof(boundedBacking.execution) /
            sizeof(boundedBacking.execution[0])};
    PortableExecutionCore boundedCore(boundedAst, boundedStrings,
        boundedEnvironments, boundedFunctions, frames, limits, steps);
    const bool boundedSucceeded = boundedCore.run(boundedAst.root(),
        boundedRoot, resultValue, result);
    if (!boundedSucceeded) std::fprintf(stderr,
        "bounded run error=%u preflight=%u completed=%u frames=%zu\n",
        static_cast<unsigned>(result.error.code),
        result.preflightCompleted ? 1u : 0u, result.completed ? 1u : 0u,
        result.executionFrameHighWater);
    if (!expect(boundedSucceeded && result.completed &&
            result.preflightCompleted,
            "iterative caller-backed execution succeeds after rejected entry"))
        return 1;
    EnvironmentError readError;
    Value sideValue = Value::undefined();
    if (!expect(boundedEnvironments.readChain(boundedRoot,
            SourceView("side", 4u), sideValue, readError) &&
            sideValue.isNumber() && sideValue.numberValue() == 7.0,
            "valid execution reuses the realm after resource rejection"))
        return 1;

    const char unsupportedSource[] =
        "let side=0;side=1;new UnsupportedThing();";
    Ast unsupportedAst(SourceView(unsupportedSource,
            sizeof(unsupportedSource) - 1u),
        AstStorageView{unsupportedBacking.nodes,
            sizeof(unsupportedBacking.nodes) /
                sizeof(unsupportedBacking.nodes[0]),
            unsupportedBacking.children,
            sizeof(unsupportedBacking.children) /
                sizeof(unsupportedBacking.children[0])});
    EnvironmentStore unsupportedEnvironments;
    RuntimeStringStore unsupportedStrings;
    FunctionStore unsupportedFunctions;
    EnvironmentId unsupportedRoot = kInvalidEnvironmentId;
    if (!expect(parseProgram(unsupportedSource,
            sizeof(unsupportedSource) - 1u, unsupportedBacking,
            unsupportedAst), "unsupported-operation program parses") ||
        !expect(initializeStores(unsupportedBacking, 1u,
            unsupportedEnvironments, unsupportedRoot, unsupportedStrings,
            unsupportedFunctions), "second caller-backed realm configures"))
        return 1;

    const PortableExecutionStorageView unsupportedFrames{
        unsupportedBacking.calls, sizeof(unsupportedBacking.calls) /
            sizeof(unsupportedBacking.calls[0]),
        unsupportedBacking.arguments, sizeof(unsupportedBacking.arguments) /
            sizeof(unsupportedBacking.arguments[0]),
        unsupportedBacking.execution, sizeof(unsupportedBacking.execution) /
            sizeof(unsupportedBacking.execution[0])};
    PortableExecutionCore unsupportedCore(unsupportedAst, unsupportedStrings,
        unsupportedEnvironments, unsupportedFunctions, unsupportedFrames,
        limits, steps);
    resultValue = Value::undefined();
    result = PortableExecutionResult();
    const bool unsupportedSucceeded = unsupportedCore.run(
        unsupportedAst.root(), unsupportedRoot, resultValue, result);
    EnvironmentError missingError;
    const Binding* unpublished = unsupportedEnvironments.resolveLocal(
        unsupportedRoot, SourceView("side", 4u), missingError);
    if (!expect(!unsupportedSucceeded && result.error.code ==
            PortableExecutionErrorCode::UnsupportedOperation &&
            !result.preflightCompleted,
            "unsupported AST operation is rejected during iterative preflight") ||
        !expect(unpublished == nullptr && unsupportedEnvironments.bindingCount()
                == 0u,
            "unsupported operation rejection occurs before earlier statements"))
        return 1;

    const char callFrameSource[] =
        "let side=3;function work(){side=9;}work();";
    Ast callFrameAst(SourceView(callFrameSource,
            sizeof(callFrameSource) - 1u),
        AstStorageView{callFrameBacking.nodes,
            sizeof(callFrameBacking.nodes) / sizeof(callFrameBacking.nodes[0]),
            callFrameBacking.children,
            sizeof(callFrameBacking.children) /
                sizeof(callFrameBacking.children[0])});
    EnvironmentStore callFrameEnvironments;
    RuntimeStringStore callFrameStrings;
    FunctionStore callFrameFunctions;
    EnvironmentId callFrameRoot = kInvalidEnvironmentId;
    if (!expect(parseProgram(callFrameSource, sizeof(callFrameSource) - 1u,
            callFrameBacking, callFrameAst),
            "call-frame exhaustion program parses") ||
        !expect(initializeStores(callFrameBacking, 4u,
            callFrameEnvironments, callFrameRoot, callFrameStrings,
            callFrameFunctions), "call-frame exhaustion realm configures"))
        return 1;
    const PortableExecutionStorageView noCallFrames{
        callFrameBacking.calls, 0u,
        callFrameBacking.arguments, sizeof(callFrameBacking.arguments) /
            sizeof(callFrameBacking.arguments[0]),
        callFrameBacking.execution, sizeof(callFrameBacking.execution) /
            sizeof(callFrameBacking.execution[0])};
    std::size_t callFrameSteps = 0u;
    PortableExecutionCore noCallFrameCore(callFrameAst, callFrameStrings,
        callFrameEnvironments, callFrameFunctions, noCallFrames, limits,
        callFrameSteps);
    resultValue = Value::undefined();
    result = PortableExecutionResult();
    const bool noCallFrameSucceeded = noCallFrameCore.run(
        callFrameAst.root(), callFrameRoot, resultValue, result);
    if (!expect(!noCallFrameSucceeded && result.error.code ==
            PortableExecutionErrorCode::CallDepthExhausted,
            "missing invocation-frame backing reports bounded exhaustion"))
        return 1;
    EnvironmentError callFrameReadError;
    Value callFrameSide = Value::undefined();
    if (!expect(callFrameEnvironments.readChain(callFrameRoot,
            SourceView("side", 4u), callFrameSide, callFrameReadError) &&
            callFrameSide.isNumber() && callFrameSide.numberValue() == 3.0,
            "invocation-frame failure retains prior committed state"))
        return 1;

    const char callFrameRecoverySource[] = "side=11;";
    Ast callFrameRecoveryAst(SourceView(callFrameRecoverySource,
            sizeof(callFrameRecoverySource) - 1u),
        AstStorageView{callFrameBacking.nodes,
            sizeof(callFrameBacking.nodes) / sizeof(callFrameBacking.nodes[0]),
            callFrameBacking.children,
            sizeof(callFrameBacking.children) /
                sizeof(callFrameBacking.children[0])});
    if (!expect(parseProgram(callFrameRecoverySource,
            sizeof(callFrameRecoverySource) - 1u, callFrameBacking,
            callFrameRecoveryAst), "call-frame recovery program parses"))
        return 1;
    const PortableExecutionStorageView fullCallFrames{
        callFrameBacking.calls, sizeof(callFrameBacking.calls) /
            sizeof(callFrameBacking.calls[0]),
        callFrameBacking.arguments, sizeof(callFrameBacking.arguments) /
            sizeof(callFrameBacking.arguments[0]),
        callFrameBacking.execution, sizeof(callFrameBacking.execution) /
            sizeof(callFrameBacking.execution[0])};
    PortableExecutionCore callFrameRecoveryCore(callFrameRecoveryAst,
        callFrameStrings, callFrameEnvironments, callFrameFunctions,
        fullCallFrames, limits, callFrameSteps);
    resultValue = Value::undefined();
    result = PortableExecutionResult();
    const bool callFrameRecoverySucceeded = callFrameRecoveryCore.run(
        callFrameRecoveryAst.root(), callFrameRoot, resultValue, result);
    EnvironmentError callFrameRecoveryReadError;
    Value recoveredCallFrameSide = Value::undefined();
    if (!expect(callFrameRecoverySucceeded && result.completed &&
            callFrameEnvironments.readChain(callFrameRoot,
                SourceView("side", 4u), recoveredCallFrameSide,
                callFrameRecoveryReadError) &&
            recoveredCallFrameSide.isNumber() &&
            recoveredCallFrameSide.numberValue() == 11.0,
            "realm recovers after invocation-frame exhaustion")) return 1;

    const char argumentSource[] =
        "let side=3;function work(a,b){side=9;return a;}work(1,2);";
    Ast argumentAst(SourceView(argumentSource, sizeof(argumentSource) - 1u),
        AstStorageView{argumentBacking.nodes,
            sizeof(argumentBacking.nodes) / sizeof(argumentBacking.nodes[0]),
            argumentBacking.children,
            sizeof(argumentBacking.children) /
                sizeof(argumentBacking.children[0])});
    EnvironmentStore argumentEnvironments;
    RuntimeStringStore argumentStrings;
    FunctionStore argumentFunctions;
    EnvironmentId argumentRoot = kInvalidEnvironmentId;
    if (!expect(parseProgram(argumentSource, sizeof(argumentSource) - 1u,
            argumentBacking, argumentAst),
            "argument exhaustion program parses") ||
        !expect(initializeStores(argumentBacking, 5u, argumentEnvironments,
            argumentRoot, argumentStrings, argumentFunctions),
            "argument exhaustion realm configures")) return 1;
    const PortableExecutionStorageView shortArguments{
        argumentBacking.calls, sizeof(argumentBacking.calls) /
            sizeof(argumentBacking.calls[0]),
        argumentBacking.arguments, 1u,
        argumentBacking.execution, sizeof(argumentBacking.execution) /
            sizeof(argumentBacking.execution[0])};
    std::size_t argumentSteps = 0u;
    PortableExecutionCore shortArgumentCore(argumentAst, argumentStrings,
        argumentEnvironments, argumentFunctions, shortArguments, limits,
        argumentSteps);
    resultValue = Value::undefined();
    result = PortableExecutionResult();
    const bool shortArgumentSucceeded = shortArgumentCore.run(
        argumentAst.root(), argumentRoot, resultValue, result);
    if (!expect(!shortArgumentSucceeded && result.error.code ==
            PortableExecutionErrorCode::ArgumentCapacityExhausted,
            "insufficient invocation arguments report bounded exhaustion"))
        return 1;
    EnvironmentError argumentReadError;
    Value argumentSide = Value::undefined();
    if (!expect(argumentEnvironments.readChain(argumentRoot,
            SourceView("side", 4u), argumentSide, argumentReadError) &&
            argumentSide.isNumber() && argumentSide.numberValue() == 3.0,
            "argument exhaustion retains prior state and skips function body"))
        return 1;

    const char argumentRecoverySource[] = "side=12;";
    Ast argumentRecoveryAst(SourceView(argumentRecoverySource,
            sizeof(argumentRecoverySource) - 1u),
        AstStorageView{argumentBacking.nodes,
            sizeof(argumentBacking.nodes) / sizeof(argumentBacking.nodes[0]),
            argumentBacking.children,
            sizeof(argumentBacking.children) /
                sizeof(argumentBacking.children[0])});
    if (!expect(parseProgram(argumentRecoverySource,
            sizeof(argumentRecoverySource) - 1u, argumentBacking,
            argumentRecoveryAst), "argument recovery program parses"))
        return 1;
    const PortableExecutionStorageView fullArguments{
        argumentBacking.calls, sizeof(argumentBacking.calls) /
            sizeof(argumentBacking.calls[0]),
        argumentBacking.arguments, sizeof(argumentBacking.arguments) /
            sizeof(argumentBacking.arguments[0]),
        argumentBacking.execution, sizeof(argumentBacking.execution) /
            sizeof(argumentBacking.execution[0])};
    PortableExecutionCore argumentRecoveryCore(argumentRecoveryAst,
        argumentStrings, argumentEnvironments, argumentFunctions,
        fullArguments, limits, argumentSteps);
    resultValue = Value::undefined();
    result = PortableExecutionResult();
    const bool argumentRecoverySucceeded = argumentRecoveryCore.run(
        argumentRecoveryAst.root(), argumentRoot, resultValue, result);
    EnvironmentError argumentRecoveryReadError;
    Value recoveredArgumentSide = Value::undefined();
    if (!expect(argumentRecoverySucceeded && result.completed &&
            argumentEnvironments.readChain(argumentRoot,
                SourceView("side", 4u), recoveredArgumentSide,
                argumentRecoveryReadError) &&
            recoveredArgumentSide.isNumber() &&
            recoveredArgumentSide.numberValue() == 12.0,
            "realm recovers after argument exhaustion")) return 1;


    const char groupedSource[] =
        "let literal=(1);let grouped=(literal);";
    Ast groupedAst(SourceView(groupedSource, sizeof(groupedSource) - 1u),
        AstStorageView{groupedBacking.nodes,
            sizeof(groupedBacking.nodes) / sizeof(groupedBacking.nodes[0]),
            groupedBacking.children,
            sizeof(groupedBacking.children) /
                sizeof(groupedBacking.children[0])});
    EnvironmentStore groupedEnvironments;
    RuntimeStringStore groupedStrings;
    FunctionStore groupedFunctions;
    EnvironmentId groupedRoot = kInvalidEnvironmentId;
    if (!expect(parseProgram(groupedSource, sizeof(groupedSource) - 1u,
            groupedBacking, groupedAst),
            "parenthesized leaf program parses") ||
        !expect(initializeStores(groupedBacking, 3u, groupedEnvironments,
            groupedRoot, groupedStrings, groupedFunctions),
            "parenthesized leaf realm configures")) return 1;
    const PortableExecutionStorageView groupedFrames{
        groupedBacking.calls, sizeof(groupedBacking.calls) /
            sizeof(groupedBacking.calls[0]),
        groupedBacking.arguments, sizeof(groupedBacking.arguments) /
            sizeof(groupedBacking.arguments[0]),
        groupedBacking.execution, sizeof(groupedBacking.execution) /
            sizeof(groupedBacking.execution[0])};
    std::size_t groupedSteps = 0u;
    PortableExecutionCore groupedCore(groupedAst, groupedStrings,
        groupedEnvironments, groupedFunctions, groupedFrames, limits,
        groupedSteps);
    resultValue = Value::undefined();
    result = PortableExecutionResult();
    const bool groupedSucceeded = groupedCore.run(groupedAst.root(),
        groupedRoot, resultValue, result);
    if (!expect(groupedSucceeded && result.completed,
            "iterative execution accepts parenthesized primitive leaves"))
        return 1;
    EnvironmentError literalReadError;
    EnvironmentError groupedReadError;
    Value literalValue = Value::undefined();
    Value groupedValue = Value::undefined();
    if (!expect(groupedEnvironments.readChain(groupedRoot,
            SourceView("literal", 7u), literalValue, literalReadError) &&
            literalValue.isNumber() && literalValue.numberValue() == 1.0,
            "parenthesized numeric literal keeps its token span") ||
        !expect(groupedEnvironments.readChain(groupedRoot,
            SourceView("grouped", 7u), groupedValue, groupedReadError) &&
            groupedValue.isNumber() && groupedValue.numberValue() == 1.0,
            "parenthesized identifier keeps its token span")) return 1;

    std::printf("Navigator JavaScript JS132 resource closure checks: %zu/27 passed\n",
        assertionsPassed);
    return assertionsFailed == 0u && assertionsPassed == 27u ? 0 : 1;
}

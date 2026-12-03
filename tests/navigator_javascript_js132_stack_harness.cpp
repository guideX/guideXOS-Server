#include "navigator_javascript/execution_core.h"
#include "navigator_javascript/frontend_storage.h"
#include "navigator_javascript/json_serializer.h"
#include "navigator_javascript/lexer.h"
#include "navigator_javascript/parser.h"
#include "navigator_javascript/runtime_string_storage.h"
#include "navigator_javascript/json_parser.h"
#include "navigator_javascript/json_writer.h"
#include "navigator_javascript_js130_portable_json_callbacks_probe.h"
#include "navigator_javascript_js131_resource_readiness_probe.h"
#include "navigator_javascript_js133_shared_reviver_probe.h"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace gxos::javascript;

namespace {

constexpr std::size_t kStackUsableBytes = 128u * 1024u;
constexpr std::size_t kAssignmentStressStackUsableBytes = 512u * 1024u;
constexpr std::uint64_t kReturnedMagic = 0x4a5331333253544bull;

struct HarnessBacking {
    alignas(4096) char programSource[1024u * 1024u];
    alignas(4096) Token tokens[8192];
    alignas(4096) AstNode nodes[16384];
    alignas(4096) AstNodeId children[65536];
    alignas(4096) unsigned char parserScratch[512u * 1024u];
    alignas(4096) EnvironmentRecord environments[4096];
    alignas(4096) Binding bindings[16384];
    alignas(4096) char bindingNames[1024u * 1024u];
    alignas(4096) RuntimeStringRecord strings[4096];
    alignas(4096) char stringBytes[256u * 1024u];
    alignas(4096) FunctionRecord functions[4096];
    alignas(4096) PortableCallFrame calls[64];
    alignas(4096) Value arguments[512];
    alignas(4096) PortableExecutionFrame executionFrames[4096];
    alignas(4096) PortableObjectRecord objects[1024];
    alignas(4096) PortablePropertyRecord properties[4096];
    alignas(4096) PortableArrayElementRecord arrayElements[4096];
    alignas(4096) char propertyNames[256u * 1024u];
    alignas(4096) PortableJsonTraversalFrame serializerFrames[32];
    alignas(4096) PortablePropertyKeySnapshotEntry snapshots[4096];
    alignas(4096) char snapshotKeyBytes[256u * 1024u];
    alignas(4096) char numberScratch[384];
    alignas(4096) char serializerOutput[64u * 1024u];
    alignas(4096) PortableJsonReviverFrame reviverFrames[40];
    alignas(4096) char reviverArrayIndexKeys[40u * sizeof(std::size_t) * 3u];

    alignas(4096) PortableObjectRecord jsonObjects[32];
    alignas(4096) PortablePropertyRecord jsonProperties[256];
    alignas(4096) PortableArrayElementRecord jsonArrayElements[1024];
    alignas(4096) char jsonPropertyNames[8192];
    alignas(4096) RuntimeStringRecord jsonStringRecords[128];
    alignas(4096) char jsonStringBytes[64u * 1024u];
    alignas(4096) char decodedScratch[64u * 1024u];
    alignas(4096) char keyScratch[32u * 256u];
    alignas(4096) unsigned char jsonTraversalFrames[32u * 96u];
    alignas(4096) unsigned char jsonSnapshotEntries[256u * 12u];
    alignas(4096) char jsonSnapshotKeyBytes[8192];
    alignas(4096) char jsonNumberScratch[384];
    alignas(4096) char jsonOutputBytes[64u * 1024u];
    alignas(4096) char overlapSource[256];
    alignas(4096) Token overlapTokens[32];
    alignas(4096) AstNode overlapNodes[64];
    alignas(4096) AstNodeId overlapChildren[64];
    alignas(4096) unsigned char overlapParserScratch[16u * 1024u];

    alignas(4096) char parserNear[8192];
    alignas(4096) char parserExhaust[8192];
    alignas(4096) char parserRecovery[256];
    alignas(4096) char jsonDepthInput[1024];
    alignas(4096) char jsonNumericInput[256];
    alignas(4096) char jsonFailureInput[128];
    alignas(4096) char jsonSnapshotInput[4096];
} g_backing;

volatile std::uintptr_t g_minStackPointer = 0u;
volatile std::uintptr_t g_stackLow = 0u;
volatile std::uintptr_t g_stackTop = 0u;
volatile std::uintptr_t g_entryStackPointer = 0u;
volatile std::uint64_t g_trackedNewCount = 0u;
volatile std::uint64_t g_trackedNewBytes = 0u;
volatile bool g_trackStack = false;
volatile bool g_trackAllocations = false;

struct Job {
    const char* caseName = nullptr;
    std::uint32_t status = 0u;
    std::uint32_t checks = 0u;
    std::uint32_t failedChecks = 0u;
    std::uint64_t failedCheckMask = 0u;
    std::uint32_t parserError = 0u;
    std::uint32_t parserBoundaryError = 0u;
    std::uint32_t parserAssignmentBoundaryError = 0u;
    std::size_t parserMaxAcceptedNesting = 0u;
    std::size_t parserMaxAcceptedAssignmentOperators = 0u;
    std::size_t parserAssignmentBoundaryOperators = 0u;
    std::uint32_t jsonParseError = 0u;
    std::uint32_t snapshotError = 0u;
    std::uint32_t outputError = 0u;
    std::uintptr_t returnedMagic = 0u;

    bool parserNearSucceeded = false;
    bool parserDeepExecutionSucceeded = false;
    std::uint32_t parserDeepExecutionError = 0u;
    bool parserRecoverySucceeded = false;
    bool jsonNumericSucceeded = false;
    std::size_t sourceBytes = 0u;
    std::size_t tokenCount = 0u;
    std::size_t astNodeCount = 0u;
    std::size_t astChildCount = 0u;
    std::size_t parserScratchHighWater = 0u;
    std::size_t environmentCount = 0u;
    std::size_t bindingCount = 0u;
    std::size_t bindingNameBytes = 0u;
    std::size_t stringCount = 0u;
    std::size_t stringBytesUsed = 0u;
    std::size_t functionCount = 0u;
    std::size_t objectCount = 0u;
    std::size_t propertyCount = 0u;
    std::size_t propertyNameBytes = 0u;
    std::size_t argumentHighWater = 0u;
    std::size_t callDepthHighWater = 0u;
    std::size_t executionFrameHighWater = 0u;
    std::size_t preflightFrameHighWater = 0u;
    std::size_t callbackCount = 0u;
    std::size_t reviverCallbacks = 0u;
    std::size_t reviverFrameHighWater = 0u;
    std::size_t reviverSnapshotEntryHighWater = 0u;
    std::size_t reviverSnapshotKeyBytesHighWater = 0u;
    std::size_t reviverArrayKeyBytesHighWater = 0u;
    std::size_t reviverCallbackCallDepthHighWater = 0u;
    std::size_t reviverCallbackExecutionFrameHighWater = 0u;
    std::size_t reviverCallbackPreflightFrameHighWater = 0u;
    std::size_t reviverCallbackArgumentHighWater = 0u;
    std::size_t reviverEnvironmentRecordsAdded = 0u;
    std::size_t reviverBindingsAdded = 0u;
    std::size_t reviverBindingNameBytesAdded = 0u;
    std::size_t reviverFunctionRecordsAdded = 0u;
    std::size_t reviverAdditionalLivePayloadBytes = 0u;
    std::uint32_t reviverStatus = 0u;
    std::uint32_t reviverError = 0u;
    std::uint32_t reviverCallbackError = 0u;

    std::size_t jsonDepth = 0u;
    std::size_t jsonObjects = 0u;
    std::size_t jsonProperties = 0u;
    std::size_t jsonArrayElements = 0u;
    std::size_t jsonDeepLivePayloadBytes = 0u;
    std::size_t jsonSnapshotLivePayloadBytes = 0u;
    std::size_t jsonNumericOutputBytes = 0u;
    std::size_t parserSourceAstOverlapPayloadBytes = 0u;
    std::size_t jsonSnapshotEntries = 0u;
    std::size_t jsonSnapshotKeyBytes = 0u;
    std::size_t jsonOutputBytes = 0u;
    std::size_t jsonInputBytes = 0u;
    std::size_t snapshotObjectInputBytes = 0u;

    std::size_t backingConfiguredBytes = 0u;
    std::size_t backingCommittedBytes = 0u;
    std::size_t programLivePayloadBytes = 0u;
    std::size_t jsonLivePayloadBytes = 0u;
    std::size_t simultaneousLivePayloadBytes = 0u;
    std::uint64_t operatorNewCount = 0u;
    std::uint64_t operatorNewBytes = 0u;
};

struct StackInfo {
    unsigned char* reservation = nullptr;
    std::size_t pageSize = 0u;
    std::size_t usableBytes = 0u;
    std::size_t reservedBytes = 0u;
    unsigned char* usableBase = nullptr;
    unsigned char* top = nullptr;
    bool guardProtected = false;
};

extern "C" void gxos_js132_call_on_stack(void* stackTop,
    void (*entry)(void*), void* argument, std::uintptr_t* entryStackPointer);

void check(Job& job, bool condition)
{
    ++job.checks;
    if (!condition) {
        ++job.failedChecks;
        if (job.checks <= 64u)
            job.failedCheckMask |= std::uint64_t(1u) << (job.checks - 1u);
    }
}

std::size_t configuredBackingBytes()
{
    std::size_t total = 0u;
#define ADD_BACKING(member) total += sizeof(g_backing.member)
    ADD_BACKING(programSource);
    ADD_BACKING(tokens);
    ADD_BACKING(nodes);
    ADD_BACKING(children);
    ADD_BACKING(parserScratch);
    ADD_BACKING(environments);
    ADD_BACKING(bindings);
    ADD_BACKING(bindingNames);
    ADD_BACKING(strings);
    ADD_BACKING(stringBytes);
    ADD_BACKING(functions);
    ADD_BACKING(calls);
    ADD_BACKING(arguments);
    ADD_BACKING(executionFrames);
    ADD_BACKING(objects);
    ADD_BACKING(properties);
    ADD_BACKING(arrayElements);
    ADD_BACKING(propertyNames);
    ADD_BACKING(serializerFrames);
    ADD_BACKING(snapshots);
    ADD_BACKING(snapshotKeyBytes);
    ADD_BACKING(numberScratch);
    ADD_BACKING(serializerOutput);
    ADD_BACKING(reviverFrames);
    ADD_BACKING(reviverArrayIndexKeys);
    ADD_BACKING(jsonObjects);
    ADD_BACKING(jsonProperties);
    ADD_BACKING(jsonArrayElements);
    ADD_BACKING(jsonPropertyNames);
    ADD_BACKING(jsonStringRecords);
    ADD_BACKING(jsonStringBytes);
    ADD_BACKING(decodedScratch);
    ADD_BACKING(keyScratch);
    ADD_BACKING(jsonTraversalFrames);
    ADD_BACKING(jsonSnapshotEntries);
    ADD_BACKING(jsonSnapshotKeyBytes);
    ADD_BACKING(jsonNumberScratch);
    ADD_BACKING(jsonOutputBytes);
    ADD_BACKING(overlapSource);
    ADD_BACKING(overlapTokens);
    ADD_BACKING(overlapNodes);
    ADD_BACKING(overlapChildren);
    ADD_BACKING(overlapParserScratch);
    ADD_BACKING(parserNear);
    ADD_BACKING(parserExhaust);
    ADD_BACKING(parserRecovery);
    ADD_BACKING(jsonDepthInput);
    ADD_BACKING(jsonNumericInput);
    ADD_BACKING(jsonFailureInput);
    ADD_BACKING(jsonSnapshotInput);
#undef ADD_BACKING
    return total;
}

std::size_t committedBytes(const void* address, std::size_t bytes)
{
    const std::uintptr_t start = reinterpret_cast<std::uintptr_t>(address);
    const std::uintptr_t end = start + bytes;
    std::uintptr_t cursor = start;
    std::size_t committed = 0u;
    while (cursor < end) {
        MEMORY_BASIC_INFORMATION info;
        if (VirtualQuery(reinterpret_cast<const void*>(cursor), &info,
                sizeof(info)) == 0u) break;
        const std::uintptr_t regionStart =
            reinterpret_cast<std::uintptr_t>(info.BaseAddress);
        const std::uintptr_t regionEnd = regionStart + info.RegionSize;
        if (info.State == MEM_COMMIT) {
            const std::uintptr_t overlapStart = cursor > regionStart
                ? cursor : regionStart;
            const std::uintptr_t overlapEnd = end < regionEnd ? end : regionEnd;
            if (overlapEnd > overlapStart)
                committed += static_cast<std::size_t>(overlapEnd - overlapStart);
        }
        if (regionEnd <= cursor) break;
        cursor = regionEnd;
    }
    return committed;
}

bool reserveStack(StackInfo& stack,
    std::size_t usableBytes = kStackUsableBytes)
{
    SYSTEM_INFO systemInfo;
    GetSystemInfo(&systemInfo);
    stack.pageSize = systemInfo.dwPageSize;
    stack.usableBytes = usableBytes;
    stack.reservedBytes = stack.usableBytes + stack.pageSize;
    stack.reservation = static_cast<unsigned char*>(VirtualAlloc(nullptr,
        stack.reservedBytes, MEM_RESERVE, PAGE_NOACCESS));
    if (stack.reservation == nullptr) return false;
    stack.usableBase = stack.reservation + stack.pageSize;
    stack.top = stack.usableBase + stack.usableBytes;
    if (VirtualAlloc(stack.reservation, stack.pageSize, MEM_COMMIT,
            PAGE_NOACCESS) != stack.reservation ||
        VirtualAlloc(stack.usableBase, stack.usableBytes, MEM_COMMIT,
            PAGE_READWRITE) != stack.usableBase) {
        VirtualFree(stack.reservation, 0u, MEM_RELEASE);
        stack.reservation = nullptr;
        return false;
    }
    MEMORY_BASIC_INFORMATION guardInfo;
    stack.guardProtected = VirtualQuery(stack.reservation, &guardInfo,
            sizeof(guardInfo)) != 0u &&
        guardInfo.State == MEM_COMMIT &&
        (guardInfo.Protect & PAGE_NOACCESS) != 0u;
    std::memset(stack.usableBase, 0xa5, stack.usableBytes);
    if (!stack.guardProtected) {
        VirtualFree(stack.reservation, 0u, MEM_RELEASE);
        stack.reservation = nullptr;
    }
    return stack.guardProtected;
}

std::size_t appendText(char* output, std::size_t capacity,
    std::size_t offset, const char* bytes, std::size_t length)
{
    if (offset > capacity || length > capacity - offset) return capacity + 1u;
    std::memcpy(output + offset, bytes, length);
    return offset + length;
}

std::size_t appendParens(char* output, std::size_t capacity,
    std::size_t nesting)
{
    const char prefix[] = "let result=";
    std::size_t length = appendText(output, capacity, 0u, prefix,
        sizeof(prefix) - 1u);
    for (std::size_t index = 0u; index < nesting && length <= capacity; ++index)
        output[length++] = '(';
    if (length <= capacity) output[length++] = '1';
    for (std::size_t index = 0u; index < nesting && length <= capacity; ++index)
        output[length++] = ')';
    if (length <= capacity) output[length++] = ';';
    if (length <= capacity) output[length] = '\0';
    return length;
}

std::size_t buildAssignmentChain(char* output, std::size_t capacity,
    std::size_t assignmentOperators)
{
    if (assignmentOperators == 0u) return 0u;
    const char prefix[] = "let result=0;result=";
    std::size_t length = appendText(output, capacity, 0u, prefix,
        sizeof(prefix) - 1u);
    for (std::size_t index = 1u; index < assignmentOperators; ++index) {
        const char assignment[] = "result=";
        length = appendText(output, capacity, length, assignment,
            sizeof(assignment) - 1u);
        if (length > capacity) return 0u;
    }
    const char suffix[] = "1;";
    length = appendText(output, capacity, length, suffix,
        sizeof(suffix) - 1u);
    if (length >= capacity) return 0u;
    output[length] = '\0';
    return length;
}

std::size_t buildCallbackProgram()
{
    std::size_t length = 0u;
    for (std::size_t index = 0u; index < 64u; ++index) {
        int written;
        if (index == 0u) {
            written = std::snprintf(g_backing.programSource + length,
                sizeof(g_backing.programSource) - length,
                "function f0(key){state.reviverTouched=1;return 1;}");
        } else {
            written = std::snprintf(g_backing.programSource + length,
                sizeof(g_backing.programSource) - length,
                "function f%zu(key){return f%zu(key);}", index, index - 1u);
        }
        if (written <= 0 || static_cast<std::size_t>(written) >=
                sizeof(g_backing.programSource) - length) return 0u;
        length += static_cast<std::size_t>(written);
    }
    const char callbackState[] =
        "let state={};function bad(key,value){return missingName;}";
    length = appendText(g_backing.programSource,
        sizeof(g_backing.programSource), length, callbackState,
        sizeof(callbackState) - 1u);
    const char ending[] = "let result=f63(\"seed\");";
    length = appendText(g_backing.programSource,
        sizeof(g_backing.programSource), length, ending, sizeof(ending) - 1u);
    if (length > sizeof(g_backing.programSource)) return 0u;
    g_backing.programSource[length] = '\0';
    return length;
}

std::size_t buildNestedJson()
{
    std::size_t length = 0u;
    const char prefix[] = "{\"x\":";
    const char close[] = "}";
    for (std::size_t index = 0u; index < 32u; ++index) {
        length = appendText(g_backing.jsonDepthInput,
            sizeof(g_backing.jsonDepthInput), length, prefix,
            sizeof(prefix) - 1u);
        if (length > sizeof(g_backing.jsonDepthInput)) return 0u;
    }
    length = appendText(g_backing.jsonDepthInput,
        sizeof(g_backing.jsonDepthInput), length, "0", 1u);
    for (std::size_t index = 0u; index < 32u; ++index) {
        length = appendText(g_backing.jsonDepthInput,
            sizeof(g_backing.jsonDepthInput), length, close, 1u);
        if (length > sizeof(g_backing.jsonDepthInput)) return 0u;
    }
    g_backing.jsonDepthInput[length] = '\0';
    return length;
}

std::size_t buildSnapshotObject()
{
    std::size_t length = 0u;
    length = appendText(g_backing.jsonSnapshotInput,
        sizeof(g_backing.jsonSnapshotInput), length, "{", 1u);
    for (std::size_t index = 0u; index < 256u; ++index) {
        if (index != 0u)
            length = appendText(g_backing.jsonSnapshotInput,
                sizeof(g_backing.jsonSnapshotInput), length, ",", 1u);
        const int written = std::snprintf(g_backing.jsonSnapshotInput + length,
            sizeof(g_backing.jsonSnapshotInput) - length,
            "\"k%zu\":0", index);
        if (written <= 0 || static_cast<std::size_t>(written) >=
                sizeof(g_backing.jsonSnapshotInput) - length) return 0u;
        length += static_cast<std::size_t>(written);
    }
    length = appendText(g_backing.jsonSnapshotInput,
        sizeof(g_backing.jsonSnapshotInput), length, "}", 1u);
    if (length > sizeof(g_backing.jsonSnapshotInput)) return 0u;
    g_backing.jsonSnapshotInput[length] = '\0';
    return length;
}

std::size_t snapshotKeyPayloadBytes()
{
    std::size_t total = 0u;
    for (std::size_t index = 0u; index < 256u; ++index) {
        total += 1u;
        if (index >= 10u) total += 1u;
        if (index >= 100u) total += 1u;
    }
    return total;
}

Js131PortableJsonReadinessStorage makeJsonStorage(
    std::size_t snapshotCapacity)
{
    Js131PortableJsonReadinessStorage storage;
    storage.parser = Js131PortableJsonReadinessStorage::Parser{
        g_backing.jsonObjects, 32u,
        g_backing.jsonProperties, 256u,
        g_backing.jsonArrayElements, 1024u,
        g_backing.jsonPropertyNames, sizeof(g_backing.jsonPropertyNames),
        g_backing.jsonStringRecords, 128u,
        g_backing.jsonStringBytes, sizeof(g_backing.jsonStringBytes),
        g_backing.decodedScratch, sizeof(g_backing.decodedScratch),
        g_backing.keyScratch, sizeof(g_backing.keyScratch)};
    storage.serializer = Js131PortableJsonReadinessStorage::Serializer{
        g_backing.jsonTraversalFrames, 32u,
        g_backing.jsonSnapshotEntries, snapshotCapacity,
        g_backing.jsonSnapshotKeyBytes,
        sizeof(g_backing.jsonSnapshotKeyBytes),
        g_backing.jsonNumberScratch, sizeof(g_backing.jsonNumberScratch),
        g_backing.jsonOutputBytes, sizeof(g_backing.jsonOutputBytes)};
    return storage;
}

void runJsonProbe(const char* input, std::size_t inputBytes,
    Js131PortableJsonReadinessStorage& storage,
    const Js131PortableJsonReadinessCore& core,
    Js131PortableJsonReadinessResult& result)
{
    gxos_js131_json_readiness_probe(input, inputBytes, &storage, &core,
        &result);
}

std::size_t calculateProgramLiveBytes(const Job& job)
{
    return job.sourceBytes +
        job.tokenCount * sizeof(Token) +
        job.astNodeCount * sizeof(AstNode) +
        job.astChildCount * sizeof(AstNodeId) +
        job.parserScratchHighWater +
        job.environmentCount * sizeof(EnvironmentRecord) +
        job.bindingCount * sizeof(Binding) +
        job.bindingNameBytes +
        job.stringCount * sizeof(RuntimeStringRecord) +
        job.stringBytesUsed +
        job.functionCount * sizeof(FunctionRecord) +
        job.objectCount * sizeof(PortableObjectRecord) +
        job.propertyCount * sizeof(PortablePropertyRecord) +
        job.propertyNameBytes +
        job.callDepthHighWater * sizeof(PortableCallFrame) +
        job.argumentHighWater * sizeof(Value) +
        job.executionFrameHighWater * sizeof(PortableExecutionFrame);
}

std::size_t calculateJsonLiveBytes(const Js131PortableJsonReadinessResult& result,
    std::size_t inputBytes, std::size_t frameDepth,
    std::size_t snapshotCount, std::size_t keyBytes)
{
    return inputBytes +
        result.parsedObjects * sizeof(PortableObjectRecord) +
        result.parsedProperties * sizeof(PortablePropertyRecord) +
        result.parsedArrayElements * sizeof(PortableArrayElementRecord) +
        keyBytes +
        result.parsedStringValues * sizeof(RuntimeStringRecord) +
        result.parsedStringBytes +
        frameDepth * sizeof(PortableJsonTraversalFrame) +
        snapshotCount * sizeof(PortablePropertyKeySnapshotEntry) +
        keyBytes +
        result.outputLength;
}

bool configureProgramStores(HarnessBacking& backing,
    EnvironmentStore& environments, EnvironmentId& root,
    RuntimeStringStore& strings, FunctionStore& functions,
    PortableObjectStore* objects)
{
    EnvironmentError environmentError;
    if (!environments.configure(EnvironmentStorageView{
            backing.environments, sizeof(backing.environments) /
                sizeof(backing.environments[0]),
            backing.bindings, sizeof(backing.bindings) /
                sizeof(backing.bindings[0]),
            backing.bindingNames, sizeof(backing.bindingNames)}, 1u,
            environmentError) ||
        !environments.createRoot(EnvironmentLimits(), root,
            environmentError)) return false;

    RuntimeStringError stringError;
    if (!strings.configure(RuntimeStringStorageView{
            backing.strings, sizeof(backing.strings) /
                sizeof(backing.strings[0]),
            backing.stringBytes, sizeof(backing.stringBytes)}, 1u,
            stringError)) return false;

    FunctionStoreError functionError;
    if (!functions.configure(FunctionStorageView{backing.functions,
            sizeof(backing.functions) / sizeof(backing.functions[0])},
            FunctionStoragePrefixView(), 1u, 1u, 0u, functionError))
        return false;

    if (objects != nullptr) {
        PortableObjectLimits objectLimits;
        PortableObjectError objectError;
        if (!objects->configure(PortableObjectStorageView{
                backing.objects, sizeof(backing.objects) /
                    sizeof(backing.objects[0]),
                backing.properties, sizeof(backing.properties) /
                    sizeof(backing.properties[0]),
                backing.arrayElements, sizeof(backing.arrayElements) /
                    sizeof(backing.arrayElements[0]),
                backing.propertyNames, sizeof(backing.propertyNames)},
                objectLimits, 1u, objectError)) return false;
    }
    return true;
}

bool parseProgram(const char* source, std::size_t sourceBytes,
    HarnessBacking& backing, TokenBuffer& tokenBuffer, Ast& ast,
    FrontendArena& parserArena, ParserError& parserError)
{
    const SourceView sourceView(source, sourceBytes);
    tokenBuffer = TokenBuffer{backing.tokens,
        sizeof(backing.tokens) / sizeof(backing.tokens[0])};
    Lexer lexer;
    const LexerResult lexed = lexer.tokenizeInto(sourceView, tokenBuffer);
    if (!lexed.succeeded()) return false;
    ast.setSource(sourceView);
    Parser parser;
    return parser.parseInto(makeTokenView(sourceView, tokenBuffer), ast,
        parserArena, parserError);
}

void runCallbackAndJson(Job& job)
{
    const std::size_t sourceBytes = std::strlen(g_backing.programSource);
    job.sourceBytes = sourceBytes;
    check(job, sourceBytes != 0u);

    TokenBuffer tokenBuffer;
    Ast ast(SourceView(g_backing.programSource, sourceBytes),
        AstStorageView{g_backing.nodes,
            sizeof(g_backing.nodes) / sizeof(g_backing.nodes[0]),
            g_backing.children,
            sizeof(g_backing.children) / sizeof(g_backing.children[0])});
    FrontendArena parserArena(g_backing.parserScratch,
        sizeof(g_backing.parserScratch));
    ParserError parserError;
    const bool parsed = parseProgram(g_backing.programSource, sourceBytes,
        g_backing, tokenBuffer, ast, parserArena, parserError);
    job.tokenCount = tokenBuffer.count;
    job.astNodeCount = ast.nodeCount();
    job.astChildCount = ast.childStorageUsed();
    job.parserScratchHighWater = parserArena.highWater();
    job.parserError = static_cast<std::uint32_t>(parserError.code);
    check(job, parsed);

    EnvironmentStore environments;
    RuntimeStringStore strings;
    FunctionStore functions;
    PortableObjectStore objects;
    EnvironmentId root = kInvalidEnvironmentId;
    check(job, configureProgramStores(g_backing, environments, root, strings,
        functions, &objects));

    const PortableExecutionStorageView executionStorage{
        g_backing.calls, sizeof(g_backing.calls) / sizeof(g_backing.calls[0]),
        g_backing.arguments, sizeof(g_backing.arguments) /
            sizeof(g_backing.arguments[0]),
        g_backing.executionFrames, sizeof(g_backing.executionFrames) /
            sizeof(g_backing.executionFrames[0])};
    PortableExecutionLimits limits;
    std::size_t executionSteps = 0u;
    PortableObjectExecutionCore core(ast, strings, environments, functions,
        objects, executionStorage, limits, executionSteps);
    Value finalValue = Value::undefined();
    PortableExecutionResult executionResult;
    const bool executed = core.run(ast.root(), root, finalValue,
        executionResult);
    if (!executed)
        std::printf("portable program execution error=%u preflight=%s\n",
            static_cast<unsigned>(executionResult.error.code),
            executionResult.preflightCompleted ? "true" : "false");
    check(job, executed && executionResult.completed &&
        executionResult.preflightCompleted);
    check(job, executionResult.callDepthHighWater == 64u);
    job.callDepthHighWater = executionResult.callDepthHighWater;
    job.argumentHighWater = executionResult.argumentValuesHighWater;
    job.executionFrameHighWater = executionResult.executionFrameHighWater;
    job.preflightFrameHighWater = executionResult.preflightFrameHighWater;

    EnvironmentError readError;
    Value callback = Value::undefined();
    check(job, environments.readChain(root, SourceView("f63", 3u), callback,
        readError) && callback.isFunction());

    RuntimeObjectId callbackObject = kInvalidRuntimeObjectId;
    PortableObjectError objectError;
    const bool objectCreated = objects.createObject(kInvalidRuntimeObjectId,
        callbackObject, objectError);
    const bool callbackAttached = objectCreated &&
        objects.setOwnProperty(callbackObject, SourceView("toJSON", 6u),
            callback, objectError);
    check(job, callbackAttached);
    Value callbackRoot = Value::object(callbackObject);
    Js130PortableJsonCallbackCore callbackCore;
    callbackCore.ast = &ast;
    callbackCore.environments = &environments;
    callbackCore.functions = &functions;
    callbackCore.objects = &objects;
    callbackCore.globalEnvironment = root;
    callbackCore.executionStorage = executionStorage;
    callbackCore.executionLimits = limits;
    callbackCore.executionSteps = &executionSteps;
    Js130PortableJsonCallbackStorage callbackStorage{
        g_backing.serializerFrames,
        sizeof(g_backing.serializerFrames) /
            sizeof(g_backing.serializerFrames[0]),
        g_backing.snapshots,
        sizeof(g_backing.snapshots) / sizeof(g_backing.snapshots[0]),
        g_backing.snapshotKeyBytes, sizeof(g_backing.snapshotKeyBytes),
        g_backing.numberScratch, sizeof(g_backing.numberScratch),
        g_backing.serializerOutput, sizeof(g_backing.serializerOutput)};
    Js130PortableJsonCallbackResult callbackResult;
    const std::uint32_t callbackStatus =
        gxos_js130_portable_json_callbacks_probe(&callbackRoot, &strings,
            &callbackCore, &callbackStorage, &callbackResult);
    check(job, callbackStatus == 0u &&
        callbackResult.serializeStatus == static_cast<std::uint8_t>(
            PortableJsonSerializeStatus::Success) &&
        callbackResult.callbacksInvoked == 1u &&
        callbackResult.outputLength == 1u &&
        g_backing.serializerOutput[0] == '1');
    check(job, callbackResult.callDepthHighWater == 64u);
    job.callbackCount = callbackResult.callbacksInvoked;
    if (callbackResult.callDepthHighWater > job.callDepthHighWater)
        job.callDepthHighWater = callbackResult.callDepthHighWater;
    if (callbackResult.executionFrameHighWater >
            job.executionFrameHighWater)
        job.executionFrameHighWater =
            callbackResult.executionFrameHighWater;
    if (callbackResult.preflightFrameHighWater >
            job.preflightFrameHighWater)
        job.preflightFrameHighWater =
            callbackResult.preflightFrameHighWater;

    RuntimeObjectId traversalObject = kInvalidRuntimeObjectId;
    const bool traversalObjectCreated = objects.createObject(
        kInvalidRuntimeObjectId, traversalObject, objectError);
    check(job, traversalObjectCreated);
    if (traversalObjectCreated) {
        const Value traversalRoot = Value::object(traversalObject);
        const std::size_t traversalFrameCapacity =
            callbackStorage.traversalFrameCapacity;
        callbackStorage.traversalFrameCapacity = 0u;
        Js130PortableJsonCallbackResult traversalResult;
        const std::uint32_t traversalStatus =
            gxos_js130_portable_json_callbacks_probe(&traversalRoot,
                &strings, &callbackCore, &callbackStorage,
                &traversalResult);
        check(job, traversalStatus == 3u &&
            traversalResult.serializeStatus == static_cast<std::uint8_t>(
                PortableJsonSerializeStatus::Error) &&
            traversalResult.serializeError == static_cast<std::uint8_t>(
                PortableJsonSerializeErrorCode::TraversalCapacityExceeded) &&
            traversalResult.callbacksInvoked == 0u &&
            traversalResult.outputLength == 0u);
        callbackStorage.traversalFrameCapacity = traversalFrameCapacity;
    }

    job.environmentCount = environments.environmentCount();
    job.bindingCount = environments.bindingCount();
    job.bindingNameBytes = environments.nameBytesUsed();
    job.stringCount = strings.count();
    job.stringBytesUsed = strings.bytesUsed();
    job.functionCount = functions.count();
    job.objectCount = objects.objectCount();
    job.propertyCount = objects.propertyCount();
    job.propertyNameBytes = objects.propertyNameBytesUsed();
    job.programLivePayloadBytes = calculateProgramLiveBytes(job);

    const std::size_t nestedJsonBytes = std::strlen(g_backing.jsonDepthInput);
    Js131PortableJsonReadinessCore readinessCore;
    readinessCore.ast = &ast;
    readinessCore.environments = &environments;
    readinessCore.functions = &functions;
    readinessCore.globalEnvironment = root;
    readinessCore.executionStorage = executionStorage;
    readinessCore.executionLimits = limits;
    readinessCore.executionSteps = &executionSteps;

    Js131PortableJsonReadinessResult readiness;
    Js131PortableJsonReadinessStorage jsonStorage = makeJsonStorage(256u);
    runJsonProbe(g_backing.jsonDepthInput, nestedJsonBytes, jsonStorage,
        readinessCore, readiness);
    check(job, readiness.status == 0u &&
        readiness.serializeStatus == static_cast<std::uint8_t>(
            PortableJsonSerializeStatus::Success) &&
        readiness.parsedObjects == 32u &&
        readiness.parsedProperties == 32u &&
        readiness.outputLength == nestedJsonBytes);
    job.jsonDepth = 32u;
    job.jsonObjects = readiness.parsedObjects;
    job.jsonProperties = readiness.parsedProperties;
    job.jsonArrayElements = readiness.parsedArrayElements;
    job.jsonInputBytes = nestedJsonBytes;
    job.jsonOutputBytes = readiness.outputLength;
    job.jsonSnapshotEntries = 32u;
    job.jsonSnapshotKeyBytes = 32u;
    job.jsonDeepLivePayloadBytes = calculateJsonLiveBytes(readiness,
        nestedJsonBytes, 32u, 32u, 32u);
    job.jsonLivePayloadBytes = job.jsonDeepLivePayloadBytes;
    const std::size_t deepCombinedLive = job.programLivePayloadBytes +
        job.jsonDeepLivePayloadBytes;
    if (deepCombinedLive > job.simultaneousLivePayloadBytes)
        job.simultaneousLivePayloadBytes = deepCombinedLive;

    const std::size_t numericInputBytes =
        std::strlen(g_backing.jsonNumericInput);
    jsonStorage = makeJsonStorage(256u);
    runJsonProbe(g_backing.jsonNumericInput, numericInputBytes, jsonStorage,
        readinessCore, readiness);
    job.jsonNumericSucceeded = readiness.status == 0u &&
        readiness.serializeStatus == static_cast<std::uint8_t>(
            PortableJsonSerializeStatus::Success) && readiness.outputLength > 0u;
    job.jsonNumericOutputBytes = readiness.outputLength;
    check(job, job.jsonNumericSucceeded);

    const std::size_t failureBytes =
        std::strlen(g_backing.jsonFailureInput);
    jsonStorage = makeJsonStorage(256u);
    runJsonProbe(g_backing.jsonFailureInput, failureBytes, jsonStorage,
        readinessCore, readiness);
    job.jsonParseError = readiness.parseError;
    check(job, readiness.status != 0u && readiness.parseError ==
        static_cast<std::uint8_t>(PortableJsonParseErrorCode::SyntaxError) &&
        readiness.outputLength == 0u);

    job.snapshotObjectInputBytes =
        std::strlen(g_backing.jsonSnapshotInput);
    jsonStorage = makeJsonStorage(256u);
    runJsonProbe(g_backing.jsonSnapshotInput, job.snapshotObjectInputBytes,
        jsonStorage, readinessCore, readiness);
    const std::size_t exactKeyBytes = snapshotKeyPayloadBytes();
    check(job, readiness.status == 0u &&
        readiness.serializeStatus == static_cast<std::uint8_t>(
            PortableJsonSerializeStatus::Success) &&
        readiness.parsedProperties == 256u &&
        readiness.outputLength == job.snapshotObjectInputBytes);
    job.jsonObjects = readiness.parsedObjects;
    job.jsonProperties = readiness.parsedProperties;
    job.jsonSnapshotEntries = 256u;
    job.jsonSnapshotKeyBytes = exactKeyBytes;
    job.jsonInputBytes = job.snapshotObjectInputBytes;
    job.jsonOutputBytes = readiness.outputLength;
    job.jsonSnapshotLivePayloadBytes = calculateJsonLiveBytes(readiness,
        job.snapshotObjectInputBytes, 1u, 256u, exactKeyBytes);
    if (job.jsonSnapshotLivePayloadBytes > job.jsonLivePayloadBytes)
        job.jsonLivePayloadBytes = job.jsonSnapshotLivePayloadBytes;
    const std::size_t combinedLive = job.programLivePayloadBytes +
        job.jsonSnapshotLivePayloadBytes;
    if (combinedLive > job.simultaneousLivePayloadBytes)
        job.simultaneousLivePayloadBytes = combinedLive;

    jsonStorage = makeJsonStorage(255u);
    runJsonProbe(g_backing.jsonSnapshotInput, job.snapshotObjectInputBytes,
        jsonStorage, readinessCore, readiness);
    job.snapshotError = readiness.serializeError;
    check(job, readiness.status != 0u &&
        readiness.serializeStatus == static_cast<std::uint8_t>(
            PortableJsonSerializeStatus::Error) &&
        readiness.serializeError == static_cast<std::uint8_t>(
            PortableJsonSerializeErrorCode::SnapshotCapacityExceeded) &&
        readiness.outputLength == 0u);

    const char outputExhaustionInput[] = "true";
    jsonStorage = makeJsonStorage(256u);
    jsonStorage.serializer.outputCapacity = 3u;
    runJsonProbe(outputExhaustionInput,
        sizeof(outputExhaustionInput) - 1u, jsonStorage, readinessCore,
        readiness);
    job.outputError = readiness.serializeError;
    check(job, readiness.status != 0u &&
        readiness.serializeStatus == static_cast<std::uint8_t>(
            PortableJsonSerializeStatus::Error) &&
        readiness.serializeError == static_cast<std::uint8_t>(
            PortableJsonSerializeErrorCode::OutputCapacityExceeded) &&
        readiness.outputLength == 0u);

    const char recovery[] = "true";
    jsonStorage = makeJsonStorage(256u);
    runJsonProbe(recovery, sizeof(recovery) - 1u, jsonStorage, readinessCore,
        readiness);

    Value deepReviver = Value::undefined();
    Value failingReviver = Value::undefined();
    check(job, environments.readChain(root, SourceView("f63", 3u),
        deepReviver, readError) && deepReviver.isFunction());
    check(job, environments.readChain(root, SourceView("bad", 3u),
        failingReviver, readError) && failingReviver.isFunction());
    Js133SharedReviverStorage reviverStorage{
        g_backing.decodedScratch, sizeof(g_backing.decodedScratch),
        g_backing.keyScratch, sizeof(g_backing.keyScratch),
        g_backing.reviverFrames,
        sizeof(g_backing.reviverFrames) / sizeof(g_backing.reviverFrames[0]),
        g_backing.snapshots,
        sizeof(g_backing.snapshots) / sizeof(g_backing.snapshots[0]),
        g_backing.snapshotKeyBytes, sizeof(g_backing.snapshotKeyBytes),
        g_backing.reviverArrayIndexKeys,
        sizeof(g_backing.reviverArrayIndexKeys)};

    const std::size_t beforeObjects = objects.objectCount();
    const std::size_t beforeProperties = objects.propertyCount();
    const std::size_t beforeNameBytes = objects.propertyNameBytesUsed();
    const std::size_t beforeStrings = strings.count();
    const std::size_t beforeStringBytes = strings.bytesUsed();
    const std::size_t beforeEnvironments = environments.environmentCount();
    const std::size_t beforeBindings = environments.bindingCount();
    const std::size_t beforeBindingNameBytes = environments.nameBytesUsed();
    const std::size_t beforeFunctions = functions.count();
    const std::size_t deepJsonBytes =
        std::strlen(g_backing.jsonDepthInput);
    Js133SharedReviverResult reviverResult;
    const std::uint32_t reviverStatus = gxos_js133_shared_reviver_probe(
        g_backing.jsonDepthInput, deepJsonBytes, deepReviver, &strings,
        &callbackCore, &reviverStorage, &reviverResult);
    job.reviverStatus = reviverStatus;
    job.reviverError = reviverResult.reviverError;
    job.reviverCallbacks = reviverResult.callbacksCompleted;
    job.reviverFrameHighWater = reviverResult.traversalFrameHighWater;
    job.reviverSnapshotEntryHighWater =
        reviverResult.snapshotEntryHighWater;
    job.reviverSnapshotKeyBytesHighWater =
        reviverResult.snapshotKeyByteHighWater;
    job.reviverArrayKeyBytesHighWater =
        reviverResult.arrayIndexKeyByteHighWater;
    job.reviverCallbackCallDepthHighWater =
        reviverResult.callbackCallDepthHighWater;
    job.reviverCallbackExecutionFrameHighWater =
        reviverResult.callbackExecutionFrameHighWater;
    job.reviverCallbackPreflightFrameHighWater =
        reviverResult.callbackPreflightFrameHighWater;
    job.reviverCallbackArgumentHighWater =
        reviverResult.callbackArgumentHighWater;
    const SourceView touchedKey("reviverTouched", 14u);
    Value state;
    Value touched;
    bool touchedFound = false;
    const bool mutationObserved = environments.readChain(root,
        SourceView("state", 5u), state, readError) && state.isObject() &&
        objects.getOwnProperty(state.objectId(), touchedKey, touched,
            touchedFound, objectError) && touchedFound && touched.isNumber() &&
        touched.numberValue() == 1.0;
    check(job, mutationObserved);
    check(job, reviverStatus == 0u && reviverResult.value.isNumber() &&
        reviverResult.value.numberValue() == 1.0 &&
        reviverResult.callbacksCompleted == 33u &&
        reviverResult.traversalFrameHighWater == 33u &&
        reviverResult.callbackCallDepthHighWater == 64u);
    const std::size_t reviverObjectDelta =
        objects.objectCount() - beforeObjects;
    const std::size_t reviverPropertyDelta =
        objects.propertyCount() - beforeProperties;
    const std::size_t reviverNameByteDelta =
        objects.propertyNameBytesUsed() - beforeNameBytes;
    const std::size_t reviverStringDelta = strings.count() - beforeStrings;
    const std::size_t reviverStringByteDelta =
        strings.bytesUsed() - beforeStringBytes;
    job.reviverEnvironmentRecordsAdded =
        environments.environmentCount() - beforeEnvironments;
    job.reviverBindingsAdded = environments.bindingCount() - beforeBindings;
    job.reviverBindingNameBytesAdded =
        environments.nameBytesUsed() - beforeBindingNameBytes;
    job.reviverFunctionRecordsAdded = functions.count() - beforeFunctions;
    const std::size_t callbackExecutionFrameHighWater =
        reviverResult.callbackExecutionFrameHighWater >
                reviverResult.callbackPreflightFrameHighWater
            ? reviverResult.callbackExecutionFrameHighWater
            : reviverResult.callbackPreflightFrameHighWater;
    job.reviverAdditionalLivePayloadBytes = deepJsonBytes +
        job.reviverEnvironmentRecordsAdded * sizeof(EnvironmentRecord) +
        job.reviverBindingsAdded * sizeof(Binding) +
        job.reviverBindingNameBytesAdded +
        job.reviverFunctionRecordsAdded * sizeof(FunctionRecord) +
        reviverObjectDelta * sizeof(PortableObjectRecord) +
        reviverPropertyDelta * sizeof(PortablePropertyRecord) +
        reviverNameByteDelta +
        reviverStringDelta * sizeof(RuntimeStringRecord) +
        reviverStringByteDelta +
        reviverResult.callbackCallDepthHighWater *
            sizeof(PortableCallFrame) +
        reviverResult.callbackArgumentHighWater * sizeof(Value) +
        callbackExecutionFrameHighWater * sizeof(PortableExecutionFrame) +
        reviverResult.traversalFrameHighWater *
            sizeof(PortableJsonReviverFrame) +
        reviverResult.snapshotEntryHighWater *
            sizeof(PortablePropertyKeySnapshotEntry) +
        reviverResult.snapshotKeyByteHighWater +
        reviverResult.arrayIndexKeyByteHighWater;
    const std::size_t reviverCombinedLive = job.programLivePayloadBytes +
        job.reviverAdditionalLivePayloadBytes;
    if (reviverCombinedLive > job.simultaneousLivePayloadBytes)
        job.simultaneousLivePayloadBytes = reviverCombinedLive;

    const char reviverErrorInput[] = "{\"e\":1}";
    Js133SharedReviverResult failedReviver;
    const std::uint32_t failedStatus = gxos_js133_shared_reviver_probe(
        reviverErrorInput, sizeof(reviverErrorInput) - 1u, failingReviver,
        &strings, &callbackCore, &reviverStorage, &failedReviver);
    job.reviverCallbackError = failedReviver.callbackError;
    check(job, failedStatus == 4u && failedReviver.callbacksAttempted == 1u &&
        failedReviver.callbacksCompleted == 0u &&
        failedReviver.reviverError == static_cast<std::uint8_t>(
            PortableJsonReviverErrorCode::CallbackFailed) &&
        failedReviver.callbackError == static_cast<std::uint8_t>(
            PortableExecutionErrorCode::MissingBinding));

    Js133SharedReviverResult reviverRecovery;
    const std::uint32_t reviverRecoveryStatus =
        gxos_js133_shared_reviver_probe(recovery, sizeof(recovery) - 1u,
            deepReviver, &strings, &callbackCore, &reviverStorage,
            &reviverRecovery);
    check(job, reviverRecoveryStatus == 0u &&
        reviverRecovery.callbacksCompleted == 1u &&
        reviverRecovery.callbackCallDepthHighWater == 64u);

    job.environmentCount = environments.environmentCount();
    job.bindingCount = environments.bindingCount();
    job.bindingNameBytes = environments.nameBytesUsed();
    job.stringCount = strings.count();
    job.stringBytesUsed = strings.bytesUsed();
    job.functionCount = functions.count();
    job.objectCount = objects.objectCount();
    job.propertyCount = objects.propertyCount();
    job.propertyNameBytes = objects.propertyNameBytesUsed();

    job.backingConfiguredBytes = configuredBackingBytes();
    job.backingCommittedBytes = committedBytes(&g_backing, sizeof(g_backing));
    job.operatorNewCount = g_trackedNewCount;
    job.operatorNewBytes = g_trackedNewBytes;
    job.status = job.failedChecks == 0u ? 0u : 1u;
}

struct ParserRunResult {
    bool parsed = false;
    bool executed = false;
    std::uint32_t parserError = 0u;
    std::uint32_t executionError = 0u;
    std::size_t tokenCount = 0u;
    std::size_t nodes = 0u;
    std::size_t children = 0u;
    std::size_t scratchHighWater = 0u;
    std::size_t callDepth = 0u;
    std::size_t frameHighWater = 0u;
    double resultNumber = 0.0;
};

ParserRunResult parseAndExecute(const char* source, std::size_t sourceBytes)
{
    ParserRunResult output;
    TokenBuffer tokenBuffer;
    Ast ast(SourceView(source, sourceBytes),
        AstStorageView{g_backing.nodes,
            sizeof(g_backing.nodes) / sizeof(g_backing.nodes[0]),
            g_backing.children,
            sizeof(g_backing.children) / sizeof(g_backing.children[0])});
    FrontendArena parserArena(g_backing.parserScratch,
        sizeof(g_backing.parserScratch));
    ParserError parserError;
    output.parsed = parseProgram(source, sourceBytes, g_backing, tokenBuffer,
        ast, parserArena, parserError);
    output.parserError = static_cast<std::uint32_t>(parserError.code);
    output.tokenCount = tokenBuffer.count;
    output.nodes = ast.nodeCount();
    output.children = ast.childStorageUsed();
    output.scratchHighWater = parserArena.highWater();
    if (!output.parsed) return output;

    EnvironmentStore environments;
    RuntimeStringStore strings;
    FunctionStore functions;
    EnvironmentId root = kInvalidEnvironmentId;
    if (!configureProgramStores(g_backing, environments, root, strings,
            functions, nullptr)) return output;
    const PortableExecutionStorageView storage{
        g_backing.calls, sizeof(g_backing.calls) / sizeof(g_backing.calls[0]),
        g_backing.arguments, sizeof(g_backing.arguments) /
            sizeof(g_backing.arguments[0]),
        g_backing.executionFrames, sizeof(g_backing.executionFrames) /
            sizeof(g_backing.executionFrames[0])};
    PortableExecutionLimits limits;
    std::size_t steps = 0u;
    PortableExecutionCore core(ast, strings, environments, functions, storage,
        limits, steps);
    Value finalValue = Value::undefined();
    PortableExecutionResult result;
    output.executed = core.run(ast.root(), root, finalValue, result);
    output.executionError = static_cast<std::uint32_t>(result.error.code);
    output.callDepth = result.callDepthHighWater;
    output.frameHighWater = result.executionFrameHighWater;
    EnvironmentError readError;
    Value answer = Value::undefined();
    if (output.executed && environments.readChain(root,
            SourceView("result", 6u), answer, readError) &&
        answer.isNumber()) output.resultNumber = answer.numberValue();
    return output;
}

ParserRunResult parseOnly(const char* source, std::size_t sourceBytes)
{
    ParserRunResult output;
    TokenBuffer tokenBuffer;
    Ast ast(SourceView(source, sourceBytes),
        AstStorageView{g_backing.nodes,
            sizeof(g_backing.nodes) / sizeof(g_backing.nodes[0]),
            g_backing.children,
            sizeof(g_backing.children) / sizeof(g_backing.children[0])});
    FrontendArena parserArena(g_backing.parserScratch,
        sizeof(g_backing.parserScratch));
    ParserError parserError;
    output.parsed = parseProgram(source, sourceBytes, g_backing, tokenBuffer,
        ast, parserArena, parserError);
    output.parserError = static_cast<std::uint32_t>(parserError.code);
    output.tokenCount = tokenBuffer.count;
    output.nodes = ast.nodeCount();
    output.children = ast.childStorageUsed();
    output.scratchHighWater = parserArena.highWater();
    return output;
}

void runAssignmentStressCase(Job& job)
{
    constexpr std::size_t kMaximumAssignmentOperators = 128u;
    std::size_t acceptedOperators = 0u;
    ParserRunResult boundary;
    std::size_t boundaryOperators = 0u;
    for (std::size_t operators = 1u;
            operators <= kMaximumAssignmentOperators; ++operators) {
        const std::size_t sourceBytes = buildAssignmentChain(
            g_backing.parserNear, sizeof(g_backing.parserNear), operators);
        if (sourceBytes == 0u) break;
        const ParserRunResult candidate = parseOnly(g_backing.parserNear,
            sourceBytes);
        if (!candidate.parsed) {
            boundary = candidate;
            boundaryOperators = operators;
            break;
        }
        acceptedOperators = operators;
    }

    job.parserMaxAcceptedAssignmentOperators = acceptedOperators;
    job.parserAssignmentBoundaryOperators = boundaryOperators;
    job.parserAssignmentBoundaryError = boundary.parserError;
    job.parserError = boundary.parserError;
    check(job, acceptedOperators != 0u &&
        boundaryOperators == acceptedOperators + 1u);
    check(job, boundaryOperators != 0u &&
        boundary.parserError == static_cast<std::uint32_t>(
            ParserErrorCode::ParserStackBudgetExceeded));

    const std::size_t acceptedSourceBytes = buildAssignmentChain(
        g_backing.parserNear, sizeof(g_backing.parserNear), acceptedOperators);
    const ParserRunResult deepest = parseAndExecute(g_backing.parserNear,
        acceptedSourceBytes);
    job.sourceBytes = acceptedSourceBytes;
    job.tokenCount = deepest.tokenCount;
    job.astNodeCount = deepest.nodes;
    job.astChildCount = deepest.children;
    job.parserScratchHighWater = deepest.scratchHighWater;
    job.parserNearSucceeded = deepest.parsed;
    job.parserDeepExecutionSucceeded = deepest.executed &&
        deepest.resultNumber == 1.0;
    job.parserDeepExecutionError = deepest.executionError;
    check(job, deepest.parsed && deepest.executed &&
        deepest.resultNumber == 1.0);

    const char recovery[] = "let result=1+1;";
    const std::size_t recoveryBytes = appendText(g_backing.parserRecovery,
        sizeof(g_backing.parserRecovery), 0u, recovery,
        sizeof(recovery) - 1u);
    const ParserRunResult recovered = parseAndExecute(
        g_backing.parserRecovery, recoveryBytes);
    job.parserRecoverySucceeded = recovered.parsed && recovered.executed &&
        recovered.resultNumber == 2.0;
    check(job, job.parserRecoverySucceeded);

    job.backingConfiguredBytes = configuredBackingBytes();
    job.backingCommittedBytes = committedBytes(&g_backing, sizeof(g_backing));
    job.operatorNewCount = g_trackedNewCount;
    job.operatorNewBytes = g_trackedNewBytes;
    job.status = job.failedChecks == 0u ? 0u : 1u;
}

void runParserCase(Job& job)
{
    const std::size_t retainedSourceBytes =
        std::strlen(g_backing.overlapSource);
    const SourceView retainedSource(g_backing.overlapSource,
        retainedSourceBytes);
    TokenBuffer retainedTokens{g_backing.overlapTokens,
        sizeof(g_backing.overlapTokens) / sizeof(g_backing.overlapTokens[0])};
    Lexer retainedLexer;
    const LexerResult retainedLexed = retainedLexer.tokenizeInto(
        retainedSource, retainedTokens);
    Ast retainedAst(retainedSource, AstStorageView{
        g_backing.overlapNodes,
        sizeof(g_backing.overlapNodes) / sizeof(g_backing.overlapNodes[0]),
        g_backing.overlapChildren,
        sizeof(g_backing.overlapChildren) /
            sizeof(g_backing.overlapChildren[0])});
    FrontendArena retainedScratch(g_backing.overlapParserScratch,
        sizeof(g_backing.overlapParserScratch));
    Parser retainedParser;
    ParserError retainedError;
    const bool retainedParsed = retainedLexed.succeeded() &&
        retainedParser.parseInto(makeTokenView(retainedSource, retainedTokens),
            retainedAst, retainedScratch, retainedError);
    check(job, retainedParsed && retainedAst.nodeCount() != 0u);
    const std::size_t retainedNodes = retainedAst.nodeCount();
    const std::size_t retainedChildren = retainedAst.childStorageUsed();
    const std::size_t retainedScratchBytes = retainedScratch.highWater();

    std::size_t nearBytes = 0u;
    ParserRunResult nearRun;
    for (std::size_t nesting = 1u; nesting <= 257u; ++nesting) {
        const std::size_t candidateBytes = appendParens(
            g_backing.parserNear, sizeof(g_backing.parserNear), nesting);
        const ParserRunResult candidate = parseOnly(
            g_backing.parserNear, candidateBytes);
        if (candidate.parsed) {
            job.parserMaxAcceptedNesting = nesting;
            nearBytes = candidateBytes;
            nearRun = candidate;
        } else {
            job.parserBoundaryError = candidate.parserError;
            break;
        }
    }
    const std::size_t exhaustBytes =
        std::strlen(g_backing.parserExhaust);
    const std::size_t recoveryBytes =
        std::strlen(g_backing.parserRecovery);

    job.parserNearSucceeded = job.parserMaxAcceptedNesting != 0u;
    check(job, job.parserNearSucceeded);
    check(job, job.parserBoundaryError == static_cast<std::uint32_t>(
        ParserErrorCode::NestingLimitExceeded));
    nearBytes = appendParens(g_backing.parserNear,
        sizeof(g_backing.parserNear), job.parserMaxAcceptedNesting);
    const ParserRunResult deepExecution = parseAndExecute(
        g_backing.parserNear, nearBytes);
    job.parserDeepExecutionSucceeded = deepExecution.executed;
    job.parserDeepExecutionError = deepExecution.executionError;
    check(job, retainedAst.nodeCount() == retainedNodes &&
        retainedAst.childStorageUsed() == retainedChildren &&
        g_backing.overlapSource[0] == 'l');
    job.parserSourceAstOverlapPayloadBytes =
        retainedSourceBytes + retainedTokens.count * sizeof(Token) +
        retainedNodes * sizeof(AstNode) +
        retainedChildren * sizeof(AstNodeId) + retainedScratchBytes +
        nearBytes + nearRun.tokenCount * sizeof(Token) +
        nearRun.nodes * sizeof(AstNode) + nearRun.children * sizeof(AstNodeId) +
        nearRun.scratchHighWater;
    job.programLivePayloadBytes =
        job.parserSourceAstOverlapPayloadBytes;
    job.simultaneousLivePayloadBytes =
        job.parserSourceAstOverlapPayloadBytes;
    job.sourceBytes = nearBytes;
    job.tokenCount = nearRun.tokenCount;
    job.astNodeCount = nearRun.nodes;
    job.astChildCount = nearRun.children;
    job.parserScratchHighWater = nearRun.scratchHighWater;
    job.callDepthHighWater = nearRun.callDepth;
    job.executionFrameHighWater = nearRun.frameHighWater;

    const ParserRunResult exhausted = parseAndExecute(g_backing.parserExhaust,
        exhaustBytes);
    check(job, !exhausted.parsed &&
        exhausted.parserError != static_cast<std::uint32_t>(
            ParserErrorCode::None));
    job.parserError = exhausted.parserError;
    if (exhausted.scratchHighWater > job.parserScratchHighWater)
        job.parserScratchHighWater = exhausted.scratchHighWater;

    const ParserRunResult recovery = parseAndExecute(g_backing.parserRecovery,
        recoveryBytes);
    job.parserRecoverySucceeded = recovery.parsed && recovery.executed &&
        recovery.resultNumber == 2.0;
    check(job, job.parserRecoverySucceeded);
    job.backingConfiguredBytes = configuredBackingBytes();
    job.backingCommittedBytes = committedBytes(&g_backing, sizeof(g_backing));
    job.operatorNewCount = g_trackedNewCount;
    job.operatorNewBytes = g_trackedNewBytes;
    job.status = job.failedChecks == 0u ? 0u : 1u;
}

void worker(void* argument)
{
    Job* job = static_cast<Job*>(argument);
    if (job == nullptr) return;
    if (job->caseName != nullptr &&
            std::strcmp(job->caseName, "pipeline") == 0) {
        runCallbackAndJson(*job);
    } else if (job->caseName != nullptr &&
            std::strcmp(job->caseName, "parser-assignment") == 0) {
        runAssignmentStressCase(*job);
    } else {
        runParserCase(*job);
    }
    job->returnedMagic = kReturnedMagic;
}

bool prepareStack(StackInfo& stack, std::size_t usableBytes)
{
    if (!reserveStack(stack, usableBytes)) return false;
    g_stackLow = reinterpret_cast<std::uintptr_t>(stack.usableBase);
    g_stackTop = reinterpret_cast<std::uintptr_t>(stack.top);
    g_minStackPointer = g_stackTop - 40u;
    g_entryStackPointer = 0u;
    g_trackedNewCount = 0u;
    g_trackedNewBytes = 0u;
    g_trackAllocations = false;
    g_trackStack = false;
    return true;
}

bool executeChild(const char* caseName, const char* reportPath)
{
    if (std::strcmp(caseName, "pipeline") == 0) {
        if (buildCallbackProgram() == 0u || buildNestedJson() == 0u ||
            buildSnapshotObject() == 0u) {
            std::printf("pipeline input build failed\n");
            return false;
        }
        const char numeric[] =
            "1.23456789012345678901234567890123456789e+250";
        std::memcpy(g_backing.jsonNumericInput, numeric, sizeof(numeric));
        std::size_t failureBytes = 0u;
        for (std::size_t index = 0u; index < 32u; ++index)
            g_backing.jsonFailureInput[failureBytes++] = '[';
        g_backing.jsonFailureInput[failureBytes++] = '0';
        for (std::size_t index = 0u; index < 31u; ++index)
            g_backing.jsonFailureInput[failureBytes++] = ']';
        g_backing.jsonFailureInput[failureBytes] = '\0';
    } else if (std::strcmp(caseName, "parser-assignment") == 0) {
        if (buildAssignmentChain(g_backing.parserNear,
                sizeof(g_backing.parserNear), 1u) == 0u) {
            std::printf("assignment stress input build failed\n");
            return false;
        }
    } else if (std::strcmp(caseName, "parser") == 0) {
        const std::size_t nearBytes = appendParens(g_backing.parserNear,
            sizeof(g_backing.parserNear), 32u);
        const std::size_t exhaustBytes = appendParens(
            g_backing.parserExhaust, sizeof(g_backing.parserExhaust), 257u);
        const char retained[] = "let previous=1;";
        std::memcpy(g_backing.overlapSource, retained, sizeof(retained));
        const char recovery[] = "let result=1+1;";
        const std::size_t recoveryBytes = appendText(
            g_backing.parserRecovery, sizeof(g_backing.parserRecovery), 0u,
            recovery, sizeof(recovery) - 1u);
        if (nearBytes > sizeof(g_backing.parserNear) ||
            exhaustBytes > sizeof(g_backing.parserExhaust) ||
            recoveryBytes >= sizeof(g_backing.parserRecovery)) {
            std::printf("parser input build failed\n");
            return false;
        }
    }

    StackInfo stack;
    const std::size_t usableStackBytes =
        std::strcmp(caseName, "parser-assignment") == 0
            ? kAssignmentStressStackUsableBytes : kStackUsableBytes;
    if (!prepareStack(stack, usableStackBytes)) {
        std::printf("custom stack preparation failed\n");
        return false;
    }
    Job job;
    job.caseName = caseName;
    g_trackAllocations = true;
    g_trackStack = true;
    std::uintptr_t originalStackMarker = 0u;
    gxos_js132_call_on_stack(stack.top, &worker, &job,
        const_cast<std::uintptr_t*>(&g_entryStackPointer));
    g_trackStack = false;
    g_trackAllocations = false;

    const std::uintptr_t minimum = g_minStackPointer;
    const std::uintptr_t usableBase =
        reinterpret_cast<std::uintptr_t>(stack.usableBase);
    const std::uintptr_t stackTop = reinterpret_cast<std::uintptr_t>(stack.top);
    const std::size_t stackHighWater = minimum <= stackTop
        ? static_cast<std::size_t>(stackTop - minimum) : 0u;
    const std::size_t stackMargin = minimum >= usableBase
        ? static_cast<std::size_t>(minimum - usableBase) : 0u;
    const std::size_t entryAlignment = static_cast<std::size_t>(
        g_entryStackPointer & 15u);
    const bool returnedOnOriginalStack =
        reinterpret_cast<std::uintptr_t>(&originalStackMarker) <
            reinterpret_cast<std::uintptr_t>(stack.reservation) ||
        reinterpret_cast<std::uintptr_t>(&originalStackMarker) >=
            reinterpret_cast<std::uintptr_t>(stack.top);
    const bool stackValid = stack.guardProtected &&
        entryAlignment == 8u && returnedOnOriginalStack &&
        minimum >= usableBase && stackHighWater <= stack.usableBytes;
    if (!stackValid || job.returnedMagic != kReturnedMagic)
        job.failedChecks += 1u;

    std::FILE* report = std::fopen(reportPath, "wb");
    if (report != nullptr) {
        std::fprintf(report, "case=%s\nchild_process_isolated=true\n",
            caseName);
        std::fprintf(report, "amd64_entry_rsp_mod16=%zu\n",
            entryAlignment);
        std::fprintf(report, "verified_return=true\n");
        std::fprintf(report, "stack_reservation_bytes=%zu\n",
            stack.reservedBytes);
        std::fprintf(report, "stack_usable_bytes=%zu\n", stack.usableBytes);
        std::fprintf(report, "stack_commit_bytes=%zu\n",
            stack.usableBytes + stack.pageSize);
        std::fprintf(report, "guard_page_bytes=%zu\n", stack.pageSize);
        std::fprintf(report, "guard_page_noaccess=%s\n",
            stack.guardProtected ? "true" : "false");
        std::fprintf(report, "instrumented_stack_high_water_bytes=%zu\n",
            stackHighWater);
        std::fprintf(report, "observed_stack_margin_bytes=%zu\n",
            stackMargin);
        std::fprintf(report, "observed_stack_margin_kib=%zu\n",
            stackMargin / 1024u);
        std::fprintf(report, "stack_overflow_test_forced=false\n");
        std::fprintf(report, "configured_caller_backing_bytes=%zu\n",
            job.backingConfiguredBytes);
        std::fprintf(report, "committed_caller_backing_bytes=%zu\n",
            job.backingCommittedBytes);
        std::fprintf(report, "program_live_payload_bytes=%zu\n",
            job.programLivePayloadBytes);
        std::fprintf(report, "json_live_payload_bytes=%zu\n",
            job.jsonLivePayloadBytes);
        std::fprintf(report, "simultaneous_live_payload_high_water_bytes=%zu\n",
            job.simultaneousLivePayloadBytes);
        std::fprintf(report, "tracked_cpp_operator_new_count=%llu\n",
            static_cast<unsigned long long>(job.operatorNewCount));
        std::fprintf(report, "tracked_cpp_operator_new_bytes=%llu\n",
            static_cast<unsigned long long>(job.operatorNewBytes));
        std::fprintf(report, "source_bytes=%zu\ntoken_count=%zu\n",
            job.sourceBytes, job.tokenCount);
        std::fprintf(report, "ast_nodes=%zu\nast_children=%zu\n",
            job.astNodeCount, job.astChildCount);
        std::fprintf(report, "parser_scratch_high_water_bytes=%zu\n",
            job.parserScratchHighWater);
        std::fprintf(report, "parser_error_code=%u\n", job.parserError);
        std::fprintf(report, "parser_nested_parentheses_max_accepted=%zu\n",
            job.parserMaxAcceptedNesting);
        std::fprintf(report, "parser_nested_parentheses_boundary_error=%u\n",
            job.parserBoundaryError);
        std::fprintf(report, "parser_assignment_boundary_error=%u\n",
            job.parserAssignmentBoundaryError);
        std::fprintf(report,
            "parser_assignment_max_accepted_operators=%zu\n",
            job.parserMaxAcceptedAssignmentOperators);
        std::fprintf(report,
            "parser_assignment_boundary_operators=%zu\n",
            job.parserAssignmentBoundaryOperators);
        std::fprintf(report, "parser_deep_execution_success=%s\n",
            job.parserDeepExecutionSucceeded ? "true" : "false");
        std::fprintf(report, "parser_deep_execution_error=%u\n",
            job.parserDeepExecutionError);
        std::fprintf(report, "parser_source_ast_overlap_payload_bytes=%zu\n",
            job.parserSourceAstOverlapPayloadBytes);
        std::fprintf(report, "environment_records=%zu\n",
            job.environmentCount);
        std::fprintf(report, "bindings=%zu\nbinding_name_bytes=%zu\n",
            job.bindingCount, job.bindingNameBytes);
        std::fprintf(report, "runtime_strings=%zu\nruntime_string_bytes=%zu\n",
            job.stringCount, job.stringBytesUsed);
        std::fprintf(report, "function_records=%zu\n", job.functionCount);
        std::fprintf(report, "objects=%zu\nproperties=%zu\n",
            job.objectCount, job.propertyCount);
        std::fprintf(report, "property_name_bytes=%zu\n",
            job.propertyNameBytes);
        std::fprintf(report, "call_depth_high_water=%zu\n",
            job.callDepthHighWater);
        std::fprintf(report, "argument_value_high_water=%zu\n",
            job.argumentHighWater);
        std::fprintf(report, "execution_frame_high_water=%zu\n",
            job.executionFrameHighWater);
        std::fprintf(report, "preflight_frame_high_water=%zu\n",
            job.preflightFrameHighWater);
        std::fprintf(report, "json_callbacks_invoked=%zu\n",
            job.callbackCount);
        std::fprintf(report, "shared_reviver_callbacks_invoked=%zu\n",
            job.reviverCallbacks);
        std::fprintf(report, "shared_reviver_status=%u\n",
            job.reviverStatus);
        std::fprintf(report, "shared_reviver_error=%u\n",
            job.reviverError);
        std::fprintf(report, "shared_reviver_callback_error=%u\n",
            job.reviverCallbackError);
        std::fprintf(report, "shared_reviver_frame_high_water=%zu\n",
            job.reviverFrameHighWater);
        std::fprintf(report, "shared_reviver_snapshot_entry_high_water=%zu\n",
            job.reviverSnapshotEntryHighWater);
        std::fprintf(report, "shared_reviver_snapshot_key_bytes_high_water=%zu\n",
            job.reviverSnapshotKeyBytesHighWater);
        std::fprintf(report, "shared_reviver_array_key_bytes_high_water=%zu\n",
            job.reviverArrayKeyBytesHighWater);
        std::fprintf(report, "shared_reviver_callback_call_depth_high_water=%zu\n",
            job.reviverCallbackCallDepthHighWater);
        std::fprintf(report,
            "shared_reviver_callback_execution_frame_high_water=%zu\n",
            job.reviverCallbackExecutionFrameHighWater);
        std::fprintf(report,
            "shared_reviver_callback_preflight_frame_high_water=%zu\n",
            job.reviverCallbackPreflightFrameHighWater);
        std::fprintf(report,
            "shared_reviver_callback_argument_high_water=%zu\n",
            job.reviverCallbackArgumentHighWater);
        std::fprintf(report,
            "shared_reviver_environment_records_added=%zu\n",
            job.reviverEnvironmentRecordsAdded);
        std::fprintf(report, "shared_reviver_bindings_added=%zu\n",
            job.reviverBindingsAdded);
        std::fprintf(report,
            "shared_reviver_binding_name_bytes_added=%zu\n",
            job.reviverBindingNameBytesAdded);
        std::fprintf(report,
            "shared_reviver_function_records_added=%zu\n",
            job.reviverFunctionRecordsAdded);
        std::fprintf(report, "shared_reviver_additional_live_payload_bytes=%zu\n",
            job.reviverAdditionalLivePayloadBytes);
        std::fprintf(report, "json_depth=%zu\njson_objects=%zu\n",
            job.jsonDepth, job.jsonObjects);
        std::fprintf(report, "json_properties=%zu\njson_array_elements=%zu\n",
            job.jsonProperties, job.jsonArrayElements);
        std::fprintf(report, "json_snapshot_entries=%zu\n",
            job.jsonSnapshotEntries);
        std::fprintf(report, "json_snapshot_key_bytes=%zu\n",
            job.jsonSnapshotKeyBytes);
        std::fprintf(report, "json_input_bytes=%zu\njson_output_bytes=%zu\n",
            job.jsonInputBytes, job.jsonOutputBytes);
        std::fprintf(report, "json_parse_failure_code=%u\n",
            job.jsonParseError);
        std::fprintf(report, "json_snapshot_exhaustion_code=%u\n",
            job.snapshotError);
        std::fprintf(report, "json_output_exhaustion_code=%u\n",
            job.outputError);
        std::fprintf(report, "json_numeric_output_bytes=%zu\n",
            job.jsonNumericOutputBytes);
        std::fprintf(report, "json_deep_live_payload_bytes=%zu\n",
            job.jsonDeepLivePayloadBytes);
        std::fprintf(report, "json_snapshot_live_payload_bytes=%zu\n",
            job.jsonSnapshotLivePayloadBytes);
        std::fprintf(report, "parser_near_success=%s\n",
            job.parserNearSucceeded ? "true" : "false");
        std::fprintf(report, "json_numeric_conversion_success=%s\n",
            job.jsonNumericSucceeded ? "true" : "false");
        std::fprintf(report, "parser_recovery_success=%s\n",
            job.parserRecoverySucceeded ? "true" : "false");
        std::fprintf(report, "failed_check_mask=0x%llx\n",
            static_cast<unsigned long long>(job.failedCheckMask));
        std::fprintf(report, "focused_checks=%u/%u\n",
            job.checks - job.failedChecks, job.checks);
        std::fprintf(report, "process_exit=%u\n",
            job.status == 0u && stackValid &&
                job.returnedMagic == kReturnedMagic ? 0u : 1u);
        std::fclose(report);
    }
    VirtualFree(stack.reservation, 0u, MEM_RELEASE);
    return job.status == 0u && stackValid &&
        job.returnedMagic == kReturnedMagic;
}

void printReport(const char* path)
{
    std::FILE* report = std::fopen(path, "rb");
    if (report == nullptr) {
        std::printf("missing child report: %s\n", path);
        return;
    }
    char line[512];
    while (std::fgets(line, sizeof(line), report) != nullptr)
        std::fputs(line, stdout);
    std::fclose(report);
}

bool launchChild(const char* executable, const char* caseName)
{
    char reportPath[MAX_PATH];
    const int pathLength = std::snprintf(reportPath, sizeof(reportPath),
        "stack-%s.txt", caseName);
    if (pathLength <= 0 || static_cast<std::size_t>(pathLength) >=
            sizeof(reportPath)) return false;
    char commandLine[MAX_PATH * 2];
    const int commandLength = std::snprintf(commandLine, sizeof(commandLine),
        "\"%s\" --child %s %s", executable, caseName, reportPath);
    if (commandLength <= 0 || static_cast<std::size_t>(commandLength) >=
            sizeof(commandLine)) return false;

    STARTUPINFOA startup;
    std::memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process;
    std::memset(&process, 0, sizeof(process));
    if (!CreateProcessA(nullptr, commandLine, nullptr, nullptr, FALSE,
            CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
        std::printf("case=%s CreateProcess error=%lu\n", caseName,
            static_cast<unsigned long>(GetLastError()));
        return false;
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exitCode = 1u;
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    std::printf("=== isolated case %s; process exit=%lu ===\n", caseName,
        static_cast<unsigned long>(exitCode));
    printReport(reportPath);
    return exitCode == 0u;
}

} // namespace

extern "C" __attribute__((no_instrument_function, noinline))
void __cyg_profile_func_enter(void*, void*)
{
    if (!g_trackStack) return;
    std::uintptr_t currentStackPointer = 0u;
    __asm__ __volatile__("movq %%rsp, %0" : "=r"(currentStackPointer));
    if (currentStackPointer < g_minStackPointer)
        g_minStackPointer = currentStackPointer;
}

extern "C" __attribute__((no_instrument_function, noinline))
void __cyg_profile_func_exit(void*, void*)
{
    if (!g_trackStack) return;
    std::uintptr_t currentStackPointer = 0u;
    __asm__ __volatile__("movq %%rsp, %0" : "=r"(currentStackPointer));
    if (currentStackPointer < g_minStackPointer)
        g_minStackPointer = currentStackPointer;
}

void* operator new(std::size_t bytes)
{
    if (g_trackAllocations) {
        ++g_trackedNewCount;
        g_trackedNewBytes += bytes;
    }
    void* allocation = std::malloc(bytes == 0u ? 1u : bytes);
    if (allocation == nullptr) std::abort();
    return allocation;
}

void* operator new[](std::size_t bytes)
{
    return ::operator new(bytes);
}

void operator delete(void* allocation) noexcept
{
    std::free(allocation);
}

void operator delete(void* allocation, std::size_t) noexcept
{
    std::free(allocation);
}

void operator delete[](void* allocation) noexcept
{
    ::operator delete(allocation);
}

void operator delete[](void* allocation, std::size_t) noexcept
{
    ::operator delete(allocation);
}

int main(int argc, char** argv)
{
    if (argc >= 4 && std::strcmp(argv[1], "--child") == 0)
        return executeChild(argv[2], argv[3]) ? 0 : 1;

    char executable[MAX_PATH];
    const DWORD executableBytes = GetModuleFileNameA(nullptr, executable,
        sizeof(executable));
    if (executableBytes == 0u || executableBytes >= sizeof(executable)) {
        std::printf("GetModuleFileName failed: %lu\n",
            static_cast<unsigned long>(GetLastError()));
        return 2;
    }
    bool passed = launchChild(executable, "pipeline");
    if (!launchChild(executable, "parser")) passed = false;
    if (!launchChild(executable, "parser-assignment")) passed = false;
    std::printf("JS134 controlled stack harness %s\n",
        passed ? "PASS" : "FAIL");
    return passed ? 0 : 1;
}

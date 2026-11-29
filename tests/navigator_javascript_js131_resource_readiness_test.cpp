#include "navigator_javascript_js131_resource_readiness_probe.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>

using namespace gxos::javascript;

namespace {

PortableObjectRecord objects[32];
PortablePropertyRecord properties[256];
PortableArrayElementRecord arrayElements[1024];
char propertyNames[8192];
RuntimeStringRecord stringRecords[128];
char stringBytes[64u * 1024u];
char decodedScratch[64u * 1024u];
char keyScratch[32u * 256u];
alignas(8) unsigned char traversalFrames[32u * 96u];
alignas(4) unsigned char snapshotEntries[256u * 12u];
char snapshotKeyBytes[8192];
char numberScratch[384];
char outputBytes[64u * 1024u];
FunctionRecord functionRecords[8];
EnvironmentRecord environmentRecords[8];
Binding bindings[64];
char bindingNames[4096];
PortableCallFrame callFrames[64];
Value arguments[512];
PortableExecutionFrame executionFrames[4096];
Ast callbackAst;
EnvironmentStore callbackEnvironments;
FunctionStore callbackFunctions;
std::size_t executionSteps = 0u;
EnvironmentId callbackGlobalEnvironment = kInvalidEnvironmentId;

bool expect(bool condition, const char* message, std::size_t& passed)
{
    if (condition) {
        ++passed;
        return true;
    }
    std::fprintf(stderr, "FAIL: %s\n", message);
    return false;
}

Js131PortableJsonReadinessStorage makeStorage(std::size_t outputCapacity)
{
    Js131PortableJsonReadinessStorage storage;
    storage.parser = Js131PortableJsonReadinessStorage::Parser{
        objects, 32u, properties, 256u, arrayElements,
        sizeof(arrayElements) / sizeof(arrayElements[0]),
        propertyNames, sizeof(propertyNames), stringRecords, 128u,
        stringBytes, sizeof(stringBytes), decodedScratch,
        sizeof(decodedScratch), keyScratch, sizeof(keyScratch)};
    storage.serializer = Js131PortableJsonReadinessStorage::Serializer{
        traversalFrames, 32u, snapshotEntries, 256u, snapshotKeyBytes,
        sizeof(snapshotKeyBytes), numberScratch, sizeof(numberScratch),
        outputBytes, outputCapacity};
    return storage;
}

Js131PortableJsonReadinessCore makeCore()
{
    Js131PortableJsonReadinessCore core;
    core.ast = &callbackAst;
    core.environments = &callbackEnvironments;
    core.functions = &callbackFunctions;
    core.globalEnvironment = callbackGlobalEnvironment;
    core.executionStorage = PortableExecutionStorageView{
        callFrames, 64u, arguments, 512u, executionFrames, 4096u};
    core.executionSteps = &executionSteps;
    return core;
}

bool runProbe(const char* input, std::size_t inputLength,
    Js131PortableJsonReadinessStorage& storage,
    Js131PortableJsonReadinessResult& result)
{
    const Js131PortableJsonReadinessCore core = makeCore();
    return gxos_js131_json_readiness_probe(input, inputLength, &storage,
        &core, &result) == result.status;
}

} // namespace

int main()
{
    std::size_t passed = 0u;
    std::size_t setupPassed = 0u;
    EnvironmentError environmentError;
    if (!expect(callbackEnvironments.configure(EnvironmentStorageView{
            environmentRecords, 8u, bindings, 64u, bindingNames,
            sizeof(bindingNames)}, 1u, environmentError),
            "callback environment storage configures", setupPassed)) return 1;
    if (!expect(callbackEnvironments.createRoot(EnvironmentLimits(),
            callbackGlobalEnvironment, environmentError) &&
            callbackGlobalEnvironment != kInvalidEnvironmentId,
            "callback global environment initializes", setupPassed)) return 1;
    FunctionStoreError functionError;
    if (!expect(callbackFunctions.configure(FunctionStorageView{
            functionRecords, 8u}, FunctionStoragePrefixView(), 1u, 1u, 0u,
            functionError), "callback function storage configures",
            setupPassed))
        return 1;

    const char validJson[] = "{\"a\":[1,\"x\"]}";
    Js131PortableJsonReadinessResult result;
    Js131PortableJsonReadinessStorage storage = makeStorage(4u);
    const bool outputFailureCall = runProbe(validJson,
        sizeof(validJson) - 1u, storage, result);
    if (!expect(outputFailureCall && result.status == 6u &&
            result.serializeStatus == 0u && result.serializeError == 5u &&
            result.outputLength == 0u,
            "JSON output exhaustion publishes no partial output", passed))
        return 1;

    storage = makeStorage(sizeof(outputBytes));
    const bool successAfterOutputFailure = runProbe(validJson,
        sizeof(validJson) - 1u, storage, result);
    const char expectedOutput[] = "{\"a\":[1,\"x\"]}";
    bool outputMatches = result.outputLength == sizeof(expectedOutput) - 1u;
    for (std::size_t index = 0u; outputMatches &&
            index < result.outputLength; ++index) {
        outputMatches = outputBytes[index] == expectedOutput[index];
    }
    if (!expect(successAfterOutputFailure && result.status == 0u &&
            result.serializeStatus == 1u &&
            result.parsedObjects == 2u && result.parsedArrayElements == 2u &&
            result.parsedStringValues == 1u && outputMatches,
            "combined parse and stringify succeeds after exhaustion", passed))
        return 1;

    static char maximumStringJson[64u * 1024u];
    maximumStringJson[0] = '"';
    for (std::size_t index = 1u; index < sizeof(maximumStringJson) - 1u;
        ++index) maximumStringJson[index] = 'x';
    maximumStringJson[sizeof(maximumStringJson) - 1u] = '"';
    storage = makeStorage(sizeof(outputBytes));
    const bool maximumStringCall = runProbe(maximumStringJson,
        sizeof(maximumStringJson), storage, result);
    if (!expect(maximumStringCall && result.status == 0u &&
            result.serializeStatus == 1u &&
            result.parsedStringBytes == sizeof(maximumStringJson) - 2u &&
            result.outputLength == sizeof(outputBytes) &&
            outputBytes[0] == '"' &&
            outputBytes[sizeof(outputBytes) - 1u] == '"',
            "maximum JSON input, long string, and output fit exactly", passed))
        return 1;

    static char maximumArrayJson[2049];
    std::size_t maximumArrayLength = 0u;
    maximumArrayJson[maximumArrayLength++] = '[';
    for (std::size_t index = 0u; index < 1024u; ++index) {
        maximumArrayJson[maximumArrayLength++] = '0';
        if (index + 1u < 1024u)
            maximumArrayJson[maximumArrayLength++] = ',';
    }
    maximumArrayJson[maximumArrayLength++] = ']';
    storage = makeStorage(sizeof(outputBytes));
    const bool maximumArrayCall = runProbe(maximumArrayJson,
        maximumArrayLength, storage, result);
    if (!expect(maximumArrayCall && result.status == 0u &&
            result.serializeStatus == 1u && result.parsedObjects == 1u &&
            result.parsedArrayElements == 1024u &&
            result.outputLength == maximumArrayLength &&
            outputBytes[0] == '[' &&
            outputBytes[result.outputLength - 1u] == ']',
            "maximum supported JSON Array parses and serializes", passed))
        return 1;

    static char maximumObjectJson[4096];
    std::size_t maximumObjectLength = 0u;
    maximumObjectJson[maximumObjectLength++] = '{';
    for (std::size_t index = 0u; index < 256u; ++index) {
        if (index != 0u)
            maximumObjectJson[maximumObjectLength++] = ',';
        const int written = std::snprintf(maximumObjectJson +
            maximumObjectLength, sizeof(maximumObjectJson) -
                maximumObjectLength, "\"k%zu\":0", index);
        if (written <= 0 || static_cast<std::size_t>(written) >=
                sizeof(maximumObjectJson) - maximumObjectLength) return 1;
        maximumObjectLength += static_cast<std::size_t>(written);
    }
    maximumObjectJson[maximumObjectLength++] = '}';
    storage = makeStorage(sizeof(outputBytes));
    const bool maximumObjectCall = runProbe(maximumObjectJson,
        maximumObjectLength, storage, result);
    if (!expect(maximumObjectCall && result.status == 0u &&
            result.serializeStatus == 1u && result.parsedObjects == 1u &&
            result.parsedProperties == 256u &&
            result.outputLength == maximumObjectLength &&
            outputBytes[0] == '{' &&
            outputBytes[result.outputLength - 1u] == '}',
            "maximum supported JSON object parses and serializes", passed))
        return 1;

    char nestedJson[80];
    std::size_t nestedLength = 0u;
    for (std::size_t index = 0u; index < 33u; ++index)
        nestedJson[nestedLength++] = '[';
    nestedJson[nestedLength++] = '0';
    for (std::size_t index = 0u; index < 33u; ++index)
        nestedJson[nestedLength++] = ']';
    storage = makeStorage(sizeof(outputBytes));
    const bool depthFailureCall = runProbe(nestedJson, nestedLength, storage,
        result);
    if (!expect(depthFailureCall && result.status == 5u &&
            result.parseError == 7u &&
            result.outputLength == 0u,
            "JSON depth exhaustion fails before serialization", passed))
        return 1;

    storage = makeStorage(sizeof(outputBytes));
    const bool syntaxFailureCall = runProbe("{", 1u, storage, result);
    if (!expect(syntaxFailureCall && result.status == 5u &&
            result.parseError == 3u && result.outputLength == 0u,
            "invalid JSON syntax fails without publishing output", passed))
        return 1;

    storage = makeStorage(sizeof(outputBytes));
    storage.parser.objectCapacity = 1u;
    const char nestedObjects[] = "{\"a\":{}}";
    const bool objectFailureCall = runProbe(nestedObjects,
        sizeof(nestedObjects) - 1u, storage, result);
    if (!expect(objectFailureCall && result.status == 5u &&
            result.parseError == 9u && result.outputLength == 0u,
            "object-store exhaustion fails before serialization", passed))
        return 1;

    storage = makeStorage(sizeof(outputBytes));
    storage.parser.arrayElementCapacity = 1u;
    const bool arrayFailureCall = runProbe("[0,1]", 5u, storage, result);
    if (!expect(arrayFailureCall && result.status == 5u &&
            result.parseError == 11u && result.outputLength == 0u,
            "Array-store exhaustion fails before serialization", passed))
        return 1;

    storage = makeStorage(sizeof(outputBytes));
    storage.parser.stringByteCapacity = 3u;
    const bool stringFailureCall = runProbe("\"long\"", 6u, storage,
        result);
    if (!expect(stringFailureCall && result.status == 5u &&
            result.parseError == 8u && result.outputLength == 0u,
            "string-store exhaustion fails before serialization", passed))
        return 1;

    static char overlargeInput[64u * 1024u + 1u];
    for (char& byte : overlargeInput) byte = ' ';
    storage = makeStorage(sizeof(outputBytes));
    const bool inputFailureCall = runProbe(overlargeInput,
        sizeof(overlargeInput), storage, result);
    if (!expect(inputFailureCall && result.status == 5u &&
            result.parseError == 2u &&
            result.outputLength == 0u,
            "JSON input exhaustion fails without output", passed)) return 1;

    storage = makeStorage(sizeof(outputBytes));
    const bool successAfterFailures = runProbe("true", 4u, storage, result);
    if (!expect(successAfterFailures && result.status == 0u &&
            result.serializeStatus == 1u &&
            result.outputLength == 4u && outputBytes[0] == 't' &&
            outputBytes[1] == 'r' && outputBytes[2] == 'u' &&
            outputBytes[3] == 'e',
            "valid JSON operation succeeds after parse failures", passed))
        return 1;

    std::printf("Navigator JavaScript JS131 resource checks: %zu/12 passed\n",
        passed);
    return passed == 12u ? 0 : 1;
}

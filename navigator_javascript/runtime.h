#pragma once

#include "ast.h"
#include "environment.h"
#include "execution_core.h"
#include "function_storage.h"
#include "host.h"
#include "object_storage.h"
#include "parser.h"
#include "runtime_string_storage.h"
#include "value.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace gxos {
namespace javascript {

constexpr std::uint8_t kEventPhaseNone = 0u;
constexpr std::uint8_t kEventPhaseCapturing = 1u;
constexpr std::uint8_t kEventPhaseAtTarget = 2u;
constexpr std::uint8_t kEventPhaseBubbling = 3u;
constexpr std::uint64_t kMaximumJavaScriptArrayLength = 4294967295ull;

enum class RuntimeErrorCode : std::uint8_t {
    None = 0,
    UnknownIdentifier,
    UninitializedBinding,
    InvalidAssignmentTarget,
    InvalidOperandType,
    UnsupportedFeature,
    UnsupportedFunctionConstruct,
    NotCallable,
    CallDepthExceeded,
    HostedEvaluatorDepthExceeded,
    HostedStackBudgetExceeded,
    HostedStackBoundsUnavailable,
    EnvironmentLimitExceeded,
    FunctionLimitExceeded,
    InvalidFunction,
    BindingLimitExceeded,
    BindingNameTooLong,
    StringLimitExceeded,
    ExecutionBudgetExceeded,
    IllegalBreak,
    IllegalContinue,
    IllegalReturn,
    InvalidAstState,
    AllocationFailure,
    NotObject,
    CannotReadProperty,
    CannotWriteProperty,
    ObjectLimitExceeded,
    PropertyLimitExceeded,
    PropertyNameTooLong,
    ArrayLimitExceeded,
    ArrayIndexOutOfRange,
    InvalidArrayLength,
    InvalidPropertyKey,
    InvalidReceiver,
    TypeError,
    NativeFunctionLimitExceeded,
    InvalidNativeFunction,
    PrototypeChainExceeded,
    BuiltInInitializationFailed,
    HostObjectLimitExceeded,
    InvalidHostObject,
    StaleHostObject,
    HostPropertyNotFound,
    HostPropertyReadOnly,
    HostPropertyWriteFailed,
    HostCallFailed,
    HostOperationBudgetExceeded,
    HostReentryUnsupported,
    HostGenerationLimitExceeded,
    InvalidHostReturn,
    HostMethodLimitExceeded,
    HostInvalidValue,
    TooManyArguments,
    DocumentLookupLimitExceeded,
    DocumentTextLimitExceeded,
    DocumentMutationLimitExceeded,
    RealmSourceLimitExceeded,
    HostCallbackLimitExceeded,
    PropagationPathLimitExceeded,
    DuplicateBinding,
    SyntaxError,
    JsonNestingLimitExceeded,
    PortableCapacityExceeded,
    StaleObjectReference,
};

struct RuntimeError {
    RuntimeErrorCode code = RuntimeErrorCode::None;
    SourceLocation location;
};

enum class HostedStackAdmissionResult : std::uint8_t {
    Admitted,
    BoundsUnavailable,
    BudgetExceeded,
};

using HostedStackAdmissionProvider = HostedStackAdmissionResult (*)(
    void* userData, std::size_t requiredHeadroomBytes);

// JS137's production -O2 stack records compose to about 5 KiB for the
// evaluator -> HostAdapter event -> JavaScript callback edge. Rounded to 8 KiB
// for ABI alignment and unlisted wrapper frames. Windows admission separately
// withholds one OS page at the reserved stack boundary.
constexpr std::size_t kHostedEvaluatorNextEntryHeadroomBytes = 8u * 1024u;

enum class ScriptStatus : std::uint8_t {
    Success = 0,
    LexicalFailure,
    ParseFailure,
    RuntimeFailure,
    ExecutionBudgetExceeded,
};

struct ScriptResult {
    ScriptStatus status = ScriptStatus::Success;
    LexerError lexerError;
    ParserError parserError;
    RuntimeError runtimeError;
    std::size_t executionSteps = 0;

    bool succeeded() const { return status == ScriptStatus::Success; }
};

constexpr std::size_t kDefaultMaxJavaScriptRuntimeBindings = 256u;
constexpr std::size_t kDefaultMaxJavaScriptBindingNameLength = 256u;
constexpr std::size_t kDefaultMaxJavaScriptRuntimeStringLength = 64u * 1024u;
constexpr std::size_t kDefaultMaxJavaScriptRuntimeStringBytes = 256u * 1024u;
constexpr std::size_t kDefaultMaxJavaScriptRuntimeStringValues = 4096u;
constexpr std::size_t kDefaultJavaScriptExecutionSteps = 100000u;
constexpr std::size_t kDefaultMaxJavaScriptCallDepth = 64u;
// The hosted recursive evaluator counts active expression and statement
// frames together across synchronous callback reentry. This fixed ceiling is
// intentionally below the parser's AST-node limit; callers may lower it but
// cannot raise the implementation's hard admission bound.
constexpr std::size_t kMaxJavaScriptHostedEvaluatorDepth = 128u;
// The portable core uses one shared flat pool for live call arguments. It
// grows by actual call use and reports exhaustion instead of reserving a
// maximum argument array in every possible call frame.
constexpr std::size_t kDefaultMaxJavaScriptPortableArgumentValues = 512u;
// Call frames retain their lexical environments so escaped closures remain
// valid. The larger bounded pool also permits one maximum-capacity Navigator
// collection callback pass in a long-lived realm.
constexpr std::size_t kDefaultMaxJavaScriptEnvironments = 2048u;
// A single retained pool bounds actual binding metadata without reserving the
// 2048 x 256 per-environment theoretical maximum.
constexpr std::size_t kDefaultMaxJavaScriptEnvironmentBindings = 16384u;
constexpr std::size_t kDefaultMaxJavaScriptEnvironmentNameBytes =
    1024u * 1024u;
constexpr std::size_t kDefaultMaxJavaScriptFunctionValues = 4096u;
constexpr std::size_t kDefaultMaxJavaScriptRuntimeObjects = 1024u;
constexpr std::size_t kDefaultMaxJavaScriptPropertiesPerObject = 256u;
constexpr std::size_t kDefaultMaxJavaScriptRuntimeProperties = 4096u;
constexpr std::size_t kDefaultMaxJavaScriptPropertyNameLength = 256u;
constexpr std::size_t kDefaultMaxJavaScriptPropertyKeyBytes = 256u * 1024u;
constexpr std::size_t kDefaultMaxJavaScriptArrayElements = 1024u;
constexpr std::size_t kDefaultMaxJavaScriptArrayElementCount = 4096u;
constexpr std::size_t kDefaultMaxJavaScriptArrayIndex = 1023u;
constexpr std::size_t kDefaultMaxJavaScriptNativeFunctionValues = 64u;
constexpr std::size_t kDefaultMaxJavaScriptPrototypeDepth = 32u;
// Canonical per-Element handles plus document and retained-collection handles
// must fit during a full-capacity Navigator collection callback traversal.
constexpr std::size_t kDefaultMaxJavaScriptHostObjects = 2048u;
constexpr std::size_t kDefaultMaxJavaScriptHostPropertyNameLength = 256u;
constexpr std::size_t kDefaultMaxJavaScriptHostOperations = 10000u;
constexpr std::size_t kDefaultMaxJavaScriptHostGenerations = 4096u;
constexpr std::size_t kDefaultMaxJavaScriptHostMethodValues = 64u;
constexpr std::size_t kDefaultMaxJavaScriptRealmSourceBytes = 1u * 1024u * 1024u;
constexpr std::size_t kDefaultMaxJavaScriptJsonNestingDepth = 32u;

struct RuntimeLimits {
    LexerLimits lexer;
    ParserLimits parser;

    std::size_t maxBindings = kDefaultMaxJavaScriptRuntimeBindings;
    // Global bindings retain the JS3 limit.  Each function invocation uses
    // this separate per-environment bound.
    std::size_t maxFunctionEnvironmentBindings =
        kDefaultMaxJavaScriptRuntimeBindings;
    std::size_t maxBindingNameLength =
        kDefaultMaxJavaScriptBindingNameLength;
    std::size_t maxRuntimeStringLength =
        kDefaultMaxJavaScriptRuntimeStringLength;
    std::size_t maxTotalRuntimeStringBytes =
        kDefaultMaxJavaScriptRuntimeStringBytes;
    // This also bounds repeated empty-string allocations, which consume no
    // bytes but are still runtime-owned values.
    std::size_t maxRuntimeStringValues =
        kDefaultMaxJavaScriptRuntimeStringValues;
    std::size_t maxExecutionSteps = kDefaultJavaScriptExecutionSteps;
    std::size_t maxCallDepth = kDefaultMaxJavaScriptCallDepth;
    // Environment records are retained until reset so captured lexical
    // parents never dangle.  This is both the live-environment and total
    // environment bound for the context lifetime.
    std::size_t maxEnvironments = kDefaultMaxJavaScriptEnvironments;
    std::size_t maxTotalEnvironmentBindings =
        kDefaultMaxJavaScriptEnvironmentBindings;
    std::size_t maxEnvironmentBindingNameBytes =
        kDefaultMaxJavaScriptEnvironmentNameBytes;
    std::size_t maxFunctions = kDefaultMaxJavaScriptFunctionValues;
    std::size_t maxNativeFunctions =
        kDefaultMaxJavaScriptNativeFunctionValues;
    std::size_t maxObjects = kDefaultMaxJavaScriptRuntimeObjects;
    std::size_t maxPropertiesPerObject =
        kDefaultMaxJavaScriptPropertiesPerObject;
    std::size_t maxTotalProperties = kDefaultMaxJavaScriptRuntimeProperties;
    std::size_t maxPropertyNameLength =
        kDefaultMaxJavaScriptPropertyNameLength;
    std::size_t maxTotalPropertyKeyBytes =
        kDefaultMaxJavaScriptPropertyKeyBytes;
    std::size_t maxArrayElements = kDefaultMaxJavaScriptArrayElements;
    std::size_t maxTotalArrayElements =
        kDefaultMaxJavaScriptArrayElementCount;
    std::size_t maxArrayIndex = kDefaultMaxJavaScriptArrayIndex;
    std::size_t maxPrototypeDepth = kDefaultMaxJavaScriptPrototypeDepth;
    std::size_t maxHostObjects = kDefaultMaxJavaScriptHostObjects;
    std::size_t maxHostPropertyNameLength =
        kDefaultMaxJavaScriptHostPropertyNameLength;
    std::size_t maxHostOperations = kDefaultMaxJavaScriptHostOperations;
    std::size_t maxHostGenerations = kDefaultMaxJavaScriptHostGenerations;
    std::size_t maxHostMethodValues = kDefaultMaxJavaScriptHostMethodValues;
    // Cumulative explicit-script source retained by a same-document realm.
    std::size_t maxRealmSourceBytes = kDefaultMaxJavaScriptRealmSourceBytes;
    // Dedicated JSON reader, reviver, and serializer depth. The implementation
    // also applies a hard depth ceiling so native traversal stays bounded.
    std::size_t maxJsonNestingDepth =
        kDefaultMaxJavaScriptJsonNestingDepth;
    std::size_t maxPortableArgumentValues =
        kDefaultMaxJavaScriptPortableArgumentValues;
    std::size_t maxHostedEvaluatorDepth =
        kMaxJavaScriptHostedEvaluatorDepth;
};

// Bounded, native-readable allocation history since the most recent reset.
// Allocation totals include objects later removed by construction rollback;
// published iterator results count only results returned successfully.
// High-water values describe concurrently retained pool use. No counter
// implies that an object is unreachable or eligible for reclamation.
struct RuntimeDiagnostics {
    std::size_t runtimeObjectsAllocated = 0u;
    std::size_t objectPoolHighWater = 0u;
    std::size_t iteratorResultObjectsAllocated = 0u;
    std::size_t iteratorResultObjectsPublished = 0u;
    std::size_t iteratorEntryArraysAllocated = 0u;
    std::size_t iteratorEntryArraysPublished = 0u;
    std::size_t runtimePropertiesAllocated = 0u;
    std::size_t propertyPoolHighWater = 0u;
    std::size_t arraySlotsAllocated = 0u;
    std::size_t arraySlotHighWater = 0u;
    std::size_t environmentsAllocated = 0u;
    std::size_t environmentPoolHighWater = 0u;
    std::size_t hostHandlesCreated = 0u;
    std::size_t hostHandleLiveHighWater = 0u;
    std::size_t hostHandleRegistryHighWater = 0u;
    std::size_t failedObjectAllocations = 0u;
    std::size_t failedPropertyAllocations = 0u;
    std::size_t failedArraySlotAllocations = 0u;
    std::size_t failedEnvironmentAllocations = 0u;
    std::size_t failedHostHandleAllocations = 0u;
    std::size_t collectionResultRollbacks = 0u;
    std::size_t collectionEntryRollbacks = 0u;
    std::size_t arrayIteratorResultRollbacks = 0u;
    std::size_t arrayIteratorEntryRollbacks = 0u;
};

// A context is an independent, resettable bounded JavaScript realm.  execute() copies a
// bounded source view before lexing, so the resulting AST and diagnostics do
// not borrow the caller's source lifetime.  AST nodes retain views into that
// context-owned copy. Global bindings, function values, lexical environments,
// call-frame state, and runtime strings are cleared by reset().
class RuntimeContext {
public:
    explicit RuntimeContext(RuntimeLimits limits = RuntimeLimits());

    RuntimeContext(const RuntimeContext&) = delete;
    RuntimeContext& operator=(const RuntimeContext&) = delete;
    RuntimeContext(RuntimeContext&&) = delete;
    RuntimeContext& operator=(RuntimeContext&&) = delete;

    ScriptResult execute(SourceView source);
    // Execute another explicit script without resetting globals, closures,
    // host handles, or the shared execution/host-operation budgets.
    ScriptResult executeInSameRealm(SourceView source);
    void reset();

    // Hosted integration may install a platform stack query. The portable
    // interpreter leaves this unset and has no OS or thread dependency.
    void setHostedStackAdmissionProvider(HostedStackAdmissionProvider provider,
        void* userData = nullptr);

    const RuntimeLimits& limits() const { return limits_; }
    const Environment& environment() const { return environment_; }
    const Ast& ast() const { return ast_; }
    const ScriptResult& lastResult() const { return result_; }
    const Value& finalValue() const { return finalValue_; }

    const Value* lookup(SourceView name) const { return environment_.lookup(name); }
    // Hosted convenience adapter. Portable runtime code reads the stable,
    // caller-backed bytes through stringView.
    std::string stringValue(const Value& value) const;
    std::size_t runtimeStringBytes() const { return totalStringBytes_; }
    std::size_t runtimeStringValueCount() const { return stringStore_.count(); }
    std::size_t environmentCount() const
    {
        return environmentStore_.environmentCount();
    }
    std::size_t functionValueCount() const
    {
        return functions_.size() + portableFunctions_.count();
    }
    std::size_t userFunctionCount() const { return userFunctionCount_; }
    std::size_t nativeFunctionCount() const { return nativeFunctionCount_; }
    std::size_t objectCount() const { return objectStore_.objectCount(); }
    std::size_t propertyCount() const { return objectStore_.propertyCount(); }
    std::size_t arrayElementCount() const
    {
        return objectStore_.arrayElementCount();
    }
    std::size_t activeCallFrameCount() const { return activeCallFrames_; }

    RuntimeObjectId objectPrototypeId() const { return objectPrototype_; }
    RuntimeObjectId arrayPrototypeId() const { return arrayPrototype_; }
    RuntimeObjectId mathObjectId() const { return mathObject_; }
    RuntimeObjectId prototypeOf(RuntimeObjectId object) const;
    // Test/diagnostic hook for proving cycle protection.  Script code has no
    // prototype mutation API; production host code should not use this hook.
    bool setPrototypeForTesting(RuntimeObjectId object,
        RuntimeObjectId prototype);
    bool readPropertyForTesting(RuntimeObjectId object, const std::string& key,
        Value& value, RuntimeErrorCode& error);
    // Synchronous host adapters may inspect a bounded ordinary runtime object
    // while validating a host call. Missing properties return Undefined.
    bool readObjectPropertyForHost(RuntimeObjectId object,
        const std::string& key, Value& value, RuntimeErrorCode& error);
    // Creates one fresh ordinary result object for the bounded collection
    // iterator host API. The value is converted through the active realm's
    // normal host-value path so Element handles retain canonical identity.
    bool createCollectionIteratorResult(const HostValue& value, bool done,
        Value& result, RuntimeErrorCode& error);
    // Creates a genuine two-element Array and its outer iterator result as
    // one bounded operation. On failure, newly appended object, property,
    // Array-element, and host-object records are rolled back before returning.
    bool createCollectionIteratorEntryResult(std::uint32_t index,
        const HostValue& element, Value& result, RuntimeErrorCode& error);
    // Primitive ToNumber conversion for Web IDL host arguments. Objects and
    // callable values are rejected because this bounded runtime does not
    // implement ToPrimitive for host-call coercion.
    static bool toNumberForHostArgument(const HostValue& input,
        double& number);
    bool readHostPropertyForTesting(RuntimeHostObjectId object,
        const std::string& key, Value& value, RuntimeErrorCode& error);
    bool writeHostPropertyForTesting(RuntimeHostObjectId object,
        const std::string& key, Value value, RuntimeErrorCode& error);
    bool invokeFunctionForTesting(const Value& function,
        const std::vector<Value>& arguments, Value& result,
        RuntimeErrorCode& error);
    // Invoke a retained same-realm function from a synchronous host event.
    // Diagnostics are reset for this event, so a failing callback cannot
    // poison a later independent click.
    bool invokeFunctionInSameRealm(const Value& function,
        const std::vector<Value>& arguments, Value& result,
        RuntimeErrorCode& error);

    // Create or update the one synchronous host-created Event object used by
    // Navigator's bounded synchronous event dispatch paths. The returned
    // value is an ordinary runtime object, so normal property lookup,
    // assignment, and equality semantics apply. The host-defined properties
    // are immutable from script; target handles remain generation-scoped host
    // values and are canonicalized by the existing host-object registry.
    bool createOrUpdateEventObject(SourceView type,
        const HostObjectReference& target,
        const HostObjectReference& currentTarget, SourceView key,
        SourceView code, bool bubbles, bool cancelable,
        const HostObjectReference* relatedTarget, Value& result,
        RuntimeErrorCode& error);

    // The Navigator click adapter brackets one synchronous dispatch with
    // these calls. Event propagation methods are methods on the cached Event
    // object; outside this active window they are harmless no-ops and cannot
    // affect a later event.
    bool beginEventDispatch();
    void endEventDispatch();
    // The host updates one dispatch-scoped byte at stage boundaries. The
    // cached Event property mirrors this value and remains host-owned.
    void setEventPhase(std::uint8_t phase);
    std::uint8_t eventPhase() const { return eventPhase_; }
    bool eventPropagationStopped() const
    {
        return eventDispatchActive_ && eventPropagationStopped_;
    }
    bool eventImmediatePropagationStopped() const
    {
        return eventDispatchActive_ && eventImmediatePropagationStopped_;
    }
    bool eventDefaultPrevented() const
    {
        return eventDispatchActive_ && eventDefaultPrevented_;
    }

    void setHostAdapter(HostAdapter* adapter) { hostAdapter_ = adapter; }
    HostAdapter* hostAdapter() const { return hostAdapter_; }
    bool registerHostObject(HostInstanceId instance, HostObjectKind kind,
        RuntimeHostObjectId& result, RuntimeErrorCode& error);
    bool installHostGlobal(const std::string& name, HostInstanceId instance,
        HostObjectKind kind, RuntimeErrorCode& error);
    bool invalidateHostGeneration(RuntimeErrorCode& error);
    HostGenerationId hostGeneration() const { return hostGeneration_; }
    std::size_t hostObjectCount() const { return liveHostObjectCount_; }
    std::size_t hostOperationCount() const { return hostOperations_; }
    std::size_t hostMethodCount() const { return hostMethodCount_; }
#ifdef GXOS_JAVASCRIPT_LIFETIME_DIAGNOSTICS
    const RuntimeDiagnostics& diagnostics() const { return diagnostics_; }
#endif
    bool builtInsInitialized() const { return builtInsInitialized_; }

private:
    using FunctionRecord = gxos::javascript::FunctionRecord;
    class Evaluator;
    friend class Evaluator;
    friend struct NavigatorScriptRuntimeTestAccess;

    enum class NativeFunctionId : std::uint8_t {
        ObjectHasOwnProperty = 0,
        ObjectKeys,
        ObjectGetOwnPropertyDescriptor,
        ArrayPush,
        ArrayPop,
        ArrayForEach,
        ArrayMap,
        ArrayFilter,
        ArraySome,
        ArrayEvery,
        ArrayIteratorCreate,
        ArrayIteratorCreateKeys,
        ArrayIteratorCreateEntries,
        ArrayIteratorNext,
        ArrayIteratorSelf,
        MathAbs,
        MathMin,
        MathMax,
        MathFloor,
        MathCeil,
        MathRound,
        EventStopPropagation,
        EventStopImmediatePropagation,
        EventPreventDefault,
        ArrayFind,
        ArrayFindIndex,
        ArrayFindLast,
        ArrayReduce,
        ArrayReduceRight,
        JsonParse,
        JsonStringify,
    };

    enum class ArrayIteratorMode : std::uint8_t {
        Values = 0,
        Keys,
        Entries,
    };

    struct PropertyAttributes {
        enum : std::uint8_t {
            Writable = 1u << 0u,
            Enumerable = 1u << 1u,
            Configurable = 1u << 2u,
            WritableKnown = 1u << 3u,
            EnumerableKnown = 1u << 4u,
            ConfigurableKnown = 1u << 5u,
            ValueMask = Writable | Enumerable | Configurable,
            KnownMask = WritableKnown | EnumerableKnown | ConfigurableKnown,
            AllMask = ValueMask | KnownMask,
        };

        std::uint8_t bits = 0u;

        static constexpr PropertyAttributes unknown()
        {
            return {0u};
        }

        static constexpr PropertyAttributes ordinaryData()
        {
            return {AllMask};
        }

        static constexpr PropertyAttributes writableOnly(bool writable)
        {
            return {static_cast<std::uint8_t>(
                static_cast<std::uint8_t>(WritableKnown) |
                (writable ? static_cast<std::uint8_t>(Writable)
                    : static_cast<std::uint8_t>(0u)))};
        }

        static constexpr PropertyAttributes arrayLength()
        {
            return {static_cast<std::uint8_t>(Writable | WritableKnown |
                EnumerableKnown | ConfigurableKnown)};
        }

        constexpr bool isValid() const
        {
            return (bits & static_cast<std::uint8_t>(~AllMask)) == 0u &&
                ((bits & Writable) == 0u ||
                    (bits & WritableKnown) != 0u) &&
                ((bits & Enumerable) == 0u ||
                    (bits & EnumerableKnown) != 0u) &&
                ((bits & Configurable) == 0u ||
                    (bits & ConfigurableKnown) != 0u);
        }

        constexpr bool hasWritable() const
        {
            return (bits & WritableKnown) != 0u;
        }

        constexpr bool hasEnumerable() const
        {
            return (bits & EnumerableKnown) != 0u;
        }

        constexpr bool hasConfigurable() const
        {
            return (bits & ConfigurableKnown) != 0u;
        }

        constexpr bool isFullyKnown() const
        {
            return (bits & KnownMask) == KnownMask;
        }

        constexpr bool writable() const { return (bits & Writable) != 0u; }
        constexpr bool enumerable() const { return (bits & Enumerable) != 0u; }
        constexpr bool configurable() const
        {
            return (bits & Configurable) != 0u;
        }
    };

    struct RuntimeProperty {
        std::string key;
        Value value;
        PropertyAttributes attributes = PropertyAttributes::unknown();
        // Typed Symbol identity remains separate from string keys and uses
        // the existing tail padding in this bounded record.
        WellKnownSymbol symbolKey = WellKnownSymbol::None;
    };

    struct RuntimeArrayElement {
        // ECMAScript Array indices are bounded to uint32_t by the key parser.
        // Pairing this with the attribute byte uses the old size_t padding.
        std::uint32_t index = 0u;
        PropertyAttributes attributes = PropertyAttributes::ordinaryData();
        Value value = Value::undefined();

        RuntimeArrayElement() = default;
        RuntimeArrayElement(std::size_t indexValue, const Value& elementValue)
            : index(static_cast<std::uint32_t>(indexValue)),
              attributes(PropertyAttributes::ordinaryData()),
              value(elementValue) {}
    };

    struct RuntimeObject {
        // Host-only iterator state is the sole object sidecar. Ordinary
        // properties, prototypes, Array kind/length, and indexed slots live
        // exclusively in PortableObjectStore.
        bool arrayIterator = false;
        bool arrayIteratorExhausted = false;
        ArrayIteratorMode arrayIteratorMode = ArrayIteratorMode::Values;
        RuntimeObjectId arrayIteratorSource = kInvalidRuntimeObjectId;
        std::size_t arrayIteratorIndex = 0u;
    };

    struct HostObjectRecord {
        bool live = false;
        HostObjectReference reference;
    };

    struct HostMethodRecord {
        RuntimeHostObjectId hostObject = kInvalidRuntimeHostObjectId;
        std::uint32_t method = 0;
        bool requiresReceiver = false;
        RuntimeFunctionId function = kInvalidRuntimeFunctionId;
    };

    struct PropertyKey {
        std::string string;
        WellKnownSymbol symbol = WellKnownSymbol::None;

        bool isSymbol() const { return symbol != WellKnownSymbol::None; }
    };

    struct HostGlobalSpec {
        std::string name;
        HostInstanceId instance = 0;
        HostObjectKind kind = 0;
    };

    bool createString(SourceView text, Value& value, RuntimeErrorCode& error);
    bool createOrGetCachedString(SourceView text, Value& value,
        RuntimeErrorCode& error);
    bool stringView(const Value& value, SourceView& view,
        RuntimeErrorCode& error) const;
    bool initializePortableStorage(RuntimeErrorCode& error);
    RuntimeErrorCode mapPortableObjectError(
        PortableObjectErrorCode code) const;
    bool configurePortableExecutionStorage(RuntimeErrorCode& error);
    bool appendFunctionRecord(const FunctionRecord& function,
        RuntimeFunctionId& result, RuntimeErrorCode& error);
    RuntimeErrorCode mapPortableExecutionError(
        PortableExecutionErrorCode code) const;
    bool createEnvironment(EnvironmentId parent, EnvironmentId& result,
        RuntimeErrorCode& error,
        EnvironmentKind kind = EnvironmentKind::Function);
    Environment* environmentAt(EnvironmentId id);
    const Environment* environmentAt(EnvironmentId id) const;
    bool createFunction(AstNodeId declaration, EnvironmentId closure,
        RuntimeFunctionId& result, RuntimeErrorCode& error,
        bool arrowFunction = false, Value lexicalThis = Value::undefined());
    bool createNativeFunction(NativeFunctionId native,
        RuntimeFunctionId& result, RuntimeErrorCode& error);
    bool createHostMethod(RuntimeHostObjectId object, std::uint32_t method,
        bool requiresReceiver, bool sharedAcrossReceivers,
        RuntimeFunctionId& result,
        RuntimeErrorCode& error);
    const FunctionRecord* functionAt(RuntimeFunctionId id) const;
    bool createObject(bool array, const std::vector<Value>& initialElements,
        RuntimeObjectId& result, RuntimeErrorCode& error,
        RuntimeObjectId prototype = kInvalidRuntimeObjectId);
    bool createArray(std::size_t logicalLength,
        std::vector<RuntimeArrayElement>&& initialElements,
        RuntimeObjectId& result, RuntimeErrorCode& error,
        RuntimeObjectId prototype = kInvalidRuntimeObjectId);
    bool rollbackObjects(std::size_t retainedCount,
        RuntimeErrorCode& error);
    bool isArrayObject(RuntimeObjectId object, bool& result) const;
    bool getArrayLength(RuntimeObjectId object, std::size_t& result) const;
    bool getOwnPropertyEntry(RuntimeObjectId object, const PropertyKey& key,
        PortablePropertyEntry& result, bool& found,
        RuntimeErrorCode& error) const;
    bool hasOwnStoredProperty(RuntimeObjectId object,
        const PropertyKey& key, bool& found, RuntimeErrorCode& error) const;
    bool snapshotOwnProperties(RuntimeObjectId object,
        std::vector<RuntimeProperty>& result, RuntimeErrorCode& error) const;
    bool snapshotArrayElements(RuntimeObjectId object,
        std::vector<RuntimeArrayElement>& result,
        RuntimeErrorCode& error) const;
    bool readArrayIndex(RuntimeObjectId object, std::size_t index,
        Value& value, RuntimeErrorCode& error, SourceLocation location);
    bool setArrayLength(RuntimeObjectId object, const Value& value,
        RuntimeErrorCode& error);
    bool createArrayIteratorResult(const Value& value, bool done,
        Value& result, RuntimeErrorCode& error);
    bool createArrayIteratorEntryResult(std::size_t index,
        const Value& value, Value& result, RuntimeErrorCode& error);
    RuntimeObject* objectAt(RuntimeObjectId id);
    const RuntimeObject* objectAt(RuntimeObjectId id) const;
    bool readProperty(RuntimeObjectId object, const std::string& key,
        Value& value, RuntimeErrorCode& error,
        SourceLocation location = SourceLocation());
    bool readProperty(RuntimeObjectId object, const PropertyKey& key,
        Value& value, RuntimeErrorCode& error,
        SourceLocation location = SourceLocation());
    bool writeProperty(RuntimeObjectId object, const std::string& key,
        Value value, RuntimeErrorCode& error, bool readOnly = false);
    bool writeProperty(RuntimeObjectId object, const PropertyKey& key,
        Value value, RuntimeErrorCode& error, bool readOnly = false);
    bool writeProperty(RuntimeObjectId object, const std::string& key,
        Value value, RuntimeErrorCode& error,
        const PropertyAttributes& attributes);
    bool writeProperty(RuntimeObjectId object, const PropertyKey& key,
        Value value, RuntimeErrorCode& error,
        const PropertyAttributes& attributes);
    bool deleteOwnProperty(RuntimeObjectId object, const std::string& key,
        bool& deleted, RuntimeErrorCode& error);
    bool updateExistingProperty(RuntimeObjectId object, const std::string& key,
        Value value, RuntimeErrorCode& error);
    bool initializeBuiltIns(RuntimeErrorCode& error);
    bool installHostGlobalInternal(const HostGlobalSpec& spec,
        RuntimeErrorCode& error, bool recordSpec);
    bool createHostObject(const HostObjectReference& reference,
        RuntimeHostObjectId& result, RuntimeErrorCode& error,
        bool validateAdapter);
    bool resolveHostObject(RuntimeHostObjectId object,
        HostObjectReference& reference, RuntimeErrorCode& error) const;
    bool resolveHostObjectIgnoringGeneration(RuntimeHostObjectId object,
        HostObjectReference& reference) const;
    bool consumeHostOperation(SourceLocation location);
    bool readHostProperty(RuntimeHostObjectId object, const std::string& key,
        Value& value, RuntimeErrorCode& error, SourceLocation location);
    bool readHostProperty(RuntimeHostObjectId object, const PropertyKey& key,
        Value& value, RuntimeErrorCode& error, SourceLocation location);
    bool writeHostProperty(RuntimeHostObjectId object, const std::string& key,
        Value value, RuntimeErrorCode& error, SourceLocation location);
    bool writeHostProperty(RuntimeHostObjectId object, const PropertyKey& key,
        Value value, RuntimeErrorCode& error, SourceLocation location);
    bool invokeHostMethod(const FunctionRecord& function,
        const std::vector<Value>& arguments, Value receiver,
        SourceLocation location, Value& result,
        HostFunctionInvoker& functionInvoker);
    bool convertValueToHost(const Value& value, HostValue& result,
        RuntimeErrorCode& error, SourceLocation location);
    bool convertHostValue(const HostValue& value, RuntimeHostObjectId methodOwner,
        Value& result, RuntimeErrorCode& error, SourceLocation location);
    bool validateAdapterReference(const HostObjectReference& reference,
        RuntimeErrorCode& error);
    RuntimeErrorCode mapHostResult(HostResultCode code) const;
    bool advanceHostGeneration(RuntimeErrorCode& error);
    void clearRuntimeState();
    void setRuntimeError(RuntimeErrorCode code, SourceLocation location);
    bool consumeStep(SourceLocation location);

    RuntimeLimits limits_;
    std::string sourceStorage_;
    std::string realmSourceStorage_;
    std::size_t realmSourceLineCount_ = 0;
    Ast ast_;
    EnvironmentStore environmentStore_;
    Environment environment_;
    std::vector<Environment> environments_;
    std::vector<EnvironmentRecord> environmentRecordStorage_;
    std::vector<Binding> bindingStorage_;
    std::vector<char> bindingNameStorage_;
    std::vector<FunctionRecord> functions_;
    std::vector<FunctionRecord> portableFunctionStorage_;
    FunctionStore portableFunctions_;
    std::vector<PortableCallFrame> portableCallFrameStorage_;
    std::vector<Value> portableArgumentStorage_;
    std::vector<PortableExecutionFrame> portableExecutionFrameStorage_;
    std::vector<RuntimeStringRecord> runtimeStringRecordStorage_;
    std::vector<char> runtimeStringStorage_;
    RuntimeStringStore stringStore_;
    PortableObjectStore objectStore_;
    std::vector<PortableObjectRecord> objectRecordStorage_;
    std::vector<PortablePropertyRecord> objectPropertyStorage_;
    std::vector<PortableArrayElementRecord> arrayElementStorage_;
    std::vector<char> propertyNameStorage_;
    std::vector<RuntimeObject> objectAdapters_;
    std::size_t totalStringBytes_ = 0;
#if defined(GXOS_JAVASCRIPT_TEST_FAILURE_INJECTION)
    bool failNextArrayCreationForTesting_ = false;
    bool failNextArraySlotInsertionForTesting_ = false;
    bool failArraySlotInsertionAfterCountForTesting_ = false;
    std::size_t arraySlotInsertionsBeforeFailureForTesting_ = 0u;
    bool failNextObjectKeysScratchAllocationForTesting_ = false;
    bool failNextObjectKeysStringCreationForTesting_ = false;
    bool failNextObjectKeysElementInsertionForTesting_ = false;
    bool failNextPropertyInsertionForTesting_ = false;
    bool failPropertyInsertionAfterCountForTesting_ = false;
    std::size_t propertyInsertionsBeforeFailureForTesting_ = 0u;
#endif
#ifdef GXOS_JAVASCRIPT_LIFETIME_DIAGNOSTICS
    RuntimeDiagnostics diagnostics_;
#endif
    std::size_t userFunctionCount_ = 0;
    std::size_t nativeFunctionCount_ = 0;
    std::size_t hostMethodCount_ = 0;
    std::size_t executionSteps_ = 0;
    ScriptResult result_;
    Value finalValue_;
    std::size_t activeCallFrames_ = 0;
    // Shared across Evaluator instances so synchronous HostAdapter/JSON
    // callbacks consume the same logical native-recursion budget.
    std::size_t activeHostedEvaluatorDepth_ = 0;
    HostedStackAdmissionProvider hostedStackAdmissionProvider_ = nullptr;
    void* hostedStackAdmissionUserData_ = nullptr;
    bool portableCallbackInvocationActive_ = false;
    RuntimeObjectId objectPrototype_ = kInvalidRuntimeObjectId;
    RuntimeObjectId arrayPrototype_ = kInvalidRuntimeObjectId;
    RuntimeObjectId mathObject_ = kInvalidRuntimeObjectId;
    RuntimeObjectId eventConstantsObject_ = kInvalidRuntimeObjectId;
    RuntimeObjectId eventObject_ = kInvalidRuntimeObjectId;
    EnvironmentId globalEnvironmentId_ = kInvalidEnvironmentId;
    RuntimeFunctionId eventStopPropagationFunction_ =
        kInvalidRuntimeFunctionId;
    RuntimeFunctionId arrayIteratorNextFunction_ =
        kInvalidRuntimeFunctionId;
    RuntimeFunctionId arrayIteratorSelfFunction_ =
        kInvalidRuntimeFunctionId;
    RuntimeFunctionId objectKeysFunction_ = kInvalidRuntimeFunctionId;
    RuntimeFunctionId objectGetOwnPropertyDescriptorFunction_ =
        kInvalidRuntimeFunctionId;
    RuntimeFunctionId jsonParseFunction_ = kInvalidRuntimeFunctionId;
    RuntimeFunctionId jsonStringifyFunction_ = kInvalidRuntimeFunctionId;
    RuntimeFunctionId eventStopImmediatePropagationFunction_ =
        kInvalidRuntimeFunctionId;
    RuntimeFunctionId eventPreventDefaultFunction_ =
        kInvalidRuntimeFunctionId;
    bool builtInsInitialized_ = false;
    bool eventDispatchActive_ = false;
    std::uint8_t eventPhase_ = kEventPhaseNone;
    bool eventPropagationStopped_ = false;
    bool eventImmediatePropagationStopped_ = false;
    bool eventDefaultPrevented_ = false;
    bool eventCancelable_ = true;
    struct EventDispatchState {
        RuntimeObjectId eventObject = kInvalidRuntimeObjectId;
        std::uint8_t eventPhase = kEventPhaseNone;
        bool propagationStopped = false;
        bool immediatePropagationStopped = false;
        bool defaultPrevented = false;
        bool cancelable = true;
    };
    static constexpr std::size_t kMaxEventDispatchDepth = 16u;
    std::array<RuntimeObjectId, kMaxEventDispatchDepth> eventObjectCache_{};
    std::array<EventDispatchState, kMaxEventDispatchDepth> eventDispatchStack_{};
    std::size_t eventDispatchDepth_ = 0;
    HostAdapter* hostAdapter_ = nullptr;
    HostGenerationId hostGeneration_ = kInvalidHostGenerationId;
    RuntimeGeneration runtimeGeneration_ = kInvalidRuntimeGeneration;
    RuntimeFunctionRegistryId functionRegistryId_ =
        kInvalidRuntimeFunctionRegistryId;
    std::vector<HostObjectRecord> hostObjects_;
    std::vector<HostMethodRecord> hostMethods_;
    std::vector<HostGlobalSpec> hostGlobalSpecs_;
    std::size_t liveHostObjectCount_ = 0;
    std::size_t hostOperations_ = 0;
    bool hostCallActive_ = false;
    bool hostReentryAllowed_ = false;
};

ScriptResult executeScript(SourceView source, RuntimeContext& context);

const char* runtimeErrorCodeName(RuntimeErrorCode code);
const char* scriptStatusName(ScriptStatus status);

} // namespace javascript
} // namespace gxos

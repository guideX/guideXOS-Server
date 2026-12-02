#include "navigator_javascript/execution_core.h"
#include "navigator_javascript_js130_portable_json_callbacks_anchor.cpp"

#include <cstddef>
#include <cstdint>

using namespace gxos::javascript;

static_assert(sizeof(Value) == 16u, "JS132 AMD64 Value size");
static_assert(sizeof(PortableCallFrame) == 80u,
    "JS132 AMD64 call frame size");
static_assert(sizeof(PortableExecutionFrame) == 112u,
    "JS132 AMD64 execution frame size");

extern "C" __attribute__((noinline)) std::uint32_t
gxos_js132_portable_run_entry(Ast* ast, RuntimeStringStore* strings,
    EnvironmentStore* environments, FunctionStore* functions,
    PortableObjectStore* objects, PortableExecutionStorageView storage,
    PortableExecutionLimits limits, std::size_t* sharedExecutionSteps,
    AstNodeId root, EnvironmentId globalEnvironment,
    PortableExecutionResult* output)
{
    if (output == nullptr) return 1u;
    *output = PortableExecutionResult();
    if (ast == nullptr || strings == nullptr || environments == nullptr ||
        functions == nullptr || objects == nullptr ||
        sharedExecutionSteps == nullptr) {
        output->error.code =
            PortableExecutionErrorCode::InternalInvariantFailure;
        return 2u;
    }

    PortableObjectExecutionCore execution(*ast, *strings, *environments,
        *functions, *objects, storage, limits, *sharedExecutionSteps);
    Value finalValue = Value::undefined();
    return execution.run(root, globalEnvironment, finalValue, *output)
        ? 0u : 3u;
}

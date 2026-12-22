#include "include/kernel/aarch64_studio_async.h"
#include "include/kernel/common_scheduler.h"
#include "compiler/compiler_build_service.h"
#include "../arch/arm64/phase2_el0.h"
#include "guidexos/types.h"
#if defined(GXOS_STUDIO_RUN1_QUALIFICATION)
#include "include/kernel/serial_debug.h"
#endif

namespace kernel { namespace studio_async {
namespace {
constexpr unsigned kOwners = 8;
constexpr unsigned kRequests = 16;
struct Owner { uint64_t id, incarnation; uint32_t task_id; bool closing; };
struct Request {
    uint64_t id, owner, execution;
    gx_studio_async_result_v1 result;
    bool reaped;
    gx_studio_build_identity_v1 identity;
    gx_studio_async_result_v2 details;
};
Owner owners[kOwners]{};
Request requests[kRequests]{};
#if defined(GXOS_STUDIO_RUN1_QUALIFICATION)
void evidence_value(const char* name, uint64_t value) {
    serial::puts(name);
    serial::put_hex64(value);
}
void evidence_request(const char* event, const Request& r) {
    serial::puts("[STUDIO-RUN1] ");
    serial::puts(event);
    evidence_value(" owner=", r.owner);
    evidence_value(" generation=", r.identity.generation);
    evidence_value(" request=", r.id);
    evidence_value(" execution=", r.execution);
}
#endif
uint64_t next_owner = UINT64_C(0x5354000000000001);
uint64_t next_request = UINT64_C(0x5352000000000001);
struct Guard {
    arch::interrupt_state_t state;
    Guard() : state(arch::irq_save()) {}
    ~Guard() { arch::irq_restore(state); }
};
Owner* find_owner(uint64_t id) {
    if (!id) return nullptr;
    for (auto& o : owners) if (o.id == id) return &o;
    return nullptr;
}
bool current(const Owner* o) {
    auto* t = scheduler::current_task();
    return o && !o->closing && t && t->execution_kind == scheduler::EXECUTION_KERNEL &&
        t->id == o->task_id && t->incarnation == o->incarnation;
}
Request* find_request(uint64_t owner, uint64_t id) {
    if (!current(find_owner(owner)) || !id) return nullptr;
    for (auto& r : requests) if (r.id == id && r.owner == owner) return &r;
    return nullptr;
}
bool equal_bytes(const void* a, const void* b, size_t n) {
    auto* x = static_cast<const uint8_t*>(a);
    auto* y = static_cast<const uint8_t*>(b);
    for (size_t i = 0; i < n; ++i) if (x[i] != y[i]) return false;
    return true;
}
void closing(Owner& o) {
    if (!o.id || o.closing) return;
    o.closing = true;
#if defined(GXOS_STUDIO_RUN1_QUALIFICATION)
    serial::puts("[STUDIO-RUN1] OWNER_CLOSE");
    evidence_value(" owner=", o.id);
    evidence_value(" incarnation=", o.incarnation);
    serial::puts("\n");
#endif
    compiler::BareMetalBuildService::abandon_owner(o.id);
}
uint32_t state_for(uint64_t s) {
    switch (s) {
    case scheduler::EXECUTION_CREATED: return GX_STUDIO_CREATED;
    case scheduler::EXECUTION_READY: return GX_STUDIO_READY;
    case scheduler::EXECUTION_RUNNING:
    case scheduler::EXECUTION_PREEMPTED:
    case scheduler::EXECUTION_RETURNING: return GX_STUDIO_RUNNING;
    case scheduler::EXECUTION_COMPLETED: return GX_STUDIO_COMPLETED;
    case scheduler::EXECUTION_FAULTED: return GX_STUDIO_FAULTED;
    case scheduler::EXECUTION_TIMED_OUT: return GX_STUDIO_TIMED_OUT;
    case scheduler::EXECUTION_CANCELLED: return GX_STUDIO_CANCELLED;
    case scheduler::EXECUTION_START_FAILED: return GX_STUDIO_START_FAILED;
    case scheduler::EXECUTION_REAPED: return GX_STUDIO_REAPED;
    default: return 0;
    }
}
bool update(Request& r, const Owner& o) {
    if (r.reaped) return true;
    gxos_aarch64_el0_task_result native{};
    if (!phase2_el0_task_query(r.execution, o.task_id, &native)) return false;
    uint32_t state = state_for(native.state);
    if (!state) return false;
    r.result.state = state;
    r.result.result_kind = static_cast<uint32_t>(native.result_kind);
    r.result.result_value = native.result_value;
    return true;
}
}

uint64_t open_owner() {
    Guard g;
    auto* t = scheduler::current_task();
    if (!t || !t->id || !t->incarnation || t->execution_kind != scheduler::EXECUTION_KERNEL ||
        !next_owner || next_owner == UINT64_MAX) return 0;
    for (const auto& o : owners)
        if (o.id && !o.closing && o.incarnation == t->incarnation) return 0;
    for (auto& o : owners) if (!o.id) {
        o = {next_owner++, t->incarnation, t->id, false};
        scheduler::set_task_exit_observer(task_exited);
        return o.id;
    }
    return 0;
}
bool owner_current(uint64_t owner) { Guard g; return current(find_owner(owner)); }
void close_owner(uint64_t owner) {
    Guard g;
    Owner* o = find_owner(owner);
    if (o) closing(*o);
}
void task_exited(uint64_t incarnation) {
    Guard g;
    for (auto& o : owners) if (o.id && o.incarnation == incarnation) closing(o);
}
void maintenance() {
    Guard g;
    (void)scheduler::retry_deferred_stack_releases();
    (void)phase2_el0_retry_construction_cleanup();
    for (auto& o : owners) {
        if (!o.id || !o.closing) continue;
        bool pending = false;
        for (auto& r : requests) if (r.id && r.owner == o.id) {
            if (r.reaped || phase2_el0_task_abandon(r.execution, o.task_id)) r = {};
            else pending = true;
        }
        if (!pending) {
#if defined(GXOS_STUDIO_RUN1_QUALIFICATION)
            serial::puts("[STUDIO-RUN1] OWNER_CLEANED");
            evidence_value(" owner=", o.id);
            serial::puts("\n");
#endif
            o = {};
        }
    }
}
int32_t build_identity(uint64_t owner, uint64_t handle, const char* project,
                       gx_studio_build_identity_v1* output) {
    Guard g;
    if (!current(find_owner(owner))) return GX_ERROR_PERMISSION_DENIED;
    const bool valid = compiler::BareMetalBuildService::build_identity(owner, handle, project, output);
#if defined(GXOS_STUDIO_RUN1_QUALIFICATION)
    if (valid) {
        serial::puts("[STUDIO-RUN1] BUILD_IDENTITY");
        evidence_value(" owner=", owner);
        evidence_value(" handle=", handle);
        evidence_value(" generation=", output->generation);
        serial::puts("\n");
    }
#endif
    return valid ? GX_OK : GX_ERROR_INVALID_ARGUMENT;
}
int32_t prepare(uint64_t owner, const gx_studio_build_identity_v1* identity,
                uint64_t budget_us, uint64_t* request) {
    if (request) *request = 0;
    if (!request || !identity || identity->size != sizeof(*identity) ||
        identity->version != GX_STUDIO_BUILD_IDENTITY_VERSION) return GX_ERROR_INVALID_ARGUMENT;
    Guard g;
    Owner* o = find_owner(owner);
    if (!current(o)) return GX_ERROR_PERMISSION_DENIED;
    gx_studio_build_identity_v1 authentic{};
    authentic.size = sizeof(authentic);
    authentic.version = GX_STUDIO_BUILD_IDENTITY_VERSION;
    // Use the handle to obtain the canonical bounded project before comparing.
    bool terminated = false;
    for (size_t i = 0; i < sizeof(identity->project_id); ++i)
        if (!identity->project_id[i]) { terminated = true; break; }
    if (!terminated || !compiler::BareMetalBuildService::build_identity(
            owner, identity->build_handle, identity->project_id, &authentic) ||
        !equal_bytes(identity, &authentic, sizeof(authentic)) ||
        !compiler::BareMetalBuildService::source_current(owner, identity->build_handle))
        return GX_ERROR_INVALID_ARGUMENT;
    if (!next_request || next_request == UINT64_MAX) return GX_ERROR_FAILED;
    Request* slot = nullptr;
    for (auto& r : requests) if (!r.id) { slot = &r; break; }
    if (!slot) return GX_ERROR_BUSY;
    gxos_aarch64_studio_build_identity native{
        authentic.owner, authentic.generation, authentic.artifact_size,
        authentic.project_id, authentic.artifact_path, authentic.package_path,
        authentic.package_generation, authentic.architecture, authentic.abi,
        authentic.source_sha256, authentic.artifact_sha256
    };
    uint64_t execution = 0;
    if (!phase2_el0_task_prepare_studio_build_for_owner(
            &native, authentic.build_handle, o->task_id, budget_us, &execution))
        return GX_ERROR_FAILED;
    slot->id = next_request++;
    slot->owner = owner;
    slot->identity = authentic;
    slot->execution = execution;
    slot->result = {sizeof(slot->result), 1, slot->id, execution, GX_STUDIO_CREATED, 0, 0};
    *request = slot->id;
#if defined(GXOS_STUDIO_RUN1_QUALIFICATION)
    evidence_request("PREPARE", *slot);
    serial::puts("\n");
#endif
    return GX_OK;
}
int32_t start(uint64_t owner, uint64_t id, uint64_t execution,
              const gx_studio_build_identity_v1* identity) {
    if (!identity || identity->size != sizeof(*identity) ||
        identity->version != GX_STUDIO_BUILD_IDENTITY_VERSION) return GX_ERROR_INVALID_ARGUMENT;
    Guard g;
    Request* r = find_request(owner, id);
    if (!r || r->reaped || !execution || r->execution != execution ||
        !equal_bytes(identity, &r->identity, sizeof(*identity)) ||
        !update(*r, *find_owner(owner)) || r->result.state != GX_STUDIO_CREATED)
        return GX_ERROR_INVALID_ARGUMENT;
    gx_studio_build_identity_v1 authentic{};
    authentic.size = sizeof(authentic);
    authentic.version = GX_STUDIO_BUILD_IDENTITY_VERSION;
    if (!compiler::BareMetalBuildService::build_identity(owner, identity->build_handle,
            r->identity.project_id, &authentic) ||
        !equal_bytes(identity, &authentic, sizeof(authentic)) ||
        !compiler::BareMetalBuildService::source_current(owner, identity->build_handle))
        return GX_ERROR_PERMISSION_DENIED;
    // The runtime checks task state and scheduler eligibility while interrupts are masked.
    if (!phase2_el0_task_start(execution, find_owner(owner)->task_id)) return GX_ERROR_FAILED;
    r->result.state = GX_STUDIO_READY;
#if defined(GXOS_STUDIO_RUN1_QUALIFICATION)
    evidence_request("START", *r);
    serial::puts("\n");
#endif
    return GX_OK;
}
int32_t query_details(uint64_t owner, uint64_t id, gx_studio_async_result_v2* result) {
    if (!result || result->base.size != sizeof(*result) || result->base.version != 2)
        return GX_ERROR_INVALID_ARGUMENT;
    Guard g;
    Request* r = find_request(owner, id);
    if (!r || !update(*r, *find_owner(owner))) return GX_ERROR_INVALID_ARGUMENT;
    if (!r->reaped) {
        gxos_aarch64_el0_task_result n{};
        if (!phase2_el0_task_query(r->execution, find_owner(owner)->task_id, &n)) return GX_ERROR_FAILED;
        r->details.fault_esr = n.fault_esr;
        r->details.fault_elr = n.fault_elr;
        r->details.fault_spsr = n.fault_spsr;
        r->details.fault_far = n.fault_far;
        r->details.resources_cleaned = n.resources_cleaned;
    }
    r->details.base = r->result;
    r->details.base.size = sizeof(*result);
    r->details.base.version = 2;
    *result = r->details;
    return GX_OK;
}
int32_t query(uint64_t owner, uint64_t id, gx_studio_async_result_v1* result) {
    if (!result || result->size < sizeof(*result) || result->version != 1) return GX_ERROR_INVALID_ARGUMENT;
    Guard g;
    Request* r = find_request(owner, id);
    if (!r || !update(*r, *find_owner(owner))) return GX_ERROR_INVALID_ARGUMENT;
    *result = r->result;
    return GX_OK;
}
int32_t cancel(uint64_t owner, uint64_t id) {
    Guard g;
    Request* r = find_request(owner, id);
    if (!r || r->reaped) return GX_ERROR_INVALID_ARGUMENT;
    return phase2_el0_task_cancel(r->execution, find_owner(owner)->task_id)
        ? GX_OK : GX_ERROR_FAILED;
}
int32_t reap(uint64_t owner, uint64_t id) {
    Guard g;
    Request* r = find_request(owner, id);
    if (!r || r->reaped) return GX_ERROR_INVALID_ARGUMENT;
    Owner* o = find_owner(owner);
    if (!update(*r, *o)) return GX_ERROR_FAILED;
#if defined(GXOS_STUDIO_RUN1_QUALIFICATION)
    gxos_aarch64_el0_task_result observed{};
    const bool have_observation = phase2_el0_task_query(r->execution, o->task_id, &observed) != 0;
#endif
    if (!phase2_el0_task_reap(r->execution, o->task_id)) return GX_ERROR_BUSY;
    r->reaped = true;
    r->result.state = GX_STUDIO_REAPED;
#if defined(GXOS_STUDIO_RUN1_QUALIFICATION)
    if (have_observation) {
        evidence_request("TERMINAL", *r);
        evidence_value(" state=", observed.state);
        evidence_value(" result_kind=", observed.result_kind);
        if (observed.state == scheduler::EXECUTION_COMPLETED)
            evidence_value(" result_bits=", observed.result_value);
        evidence_value(" el0_entries=", observed.el0_entry_count);
        evidence_value(" timer_irqs=", observed.el0_timer_interrupt_count);
        evidence_value(" user_pages=", observed.user_page_count);
        evidence_value(" table_pages=", observed.page_table_page_count);
        evidence_value(" root_restored=", observed.kernel_root_restored);
        evidence_value(" esr=", observed.fault_esr);
        evidence_value(" elr=", observed.fault_elr);
        evidence_value(" spsr=", observed.fault_spsr);
        evidence_value(" far=", observed.fault_far);
        scheduler::Stats stats{};
        scheduler::get_stats(&stats);
        evidence_value(" context_switches=", stats.context_switches);
        evidence_value(" unexpected_irqs=", stats.unexpected_irqs);
        serial::puts(" reaped=1 snapshot_released=1\n");
    }
#endif
    return GX_OK;
}
int32_t release(uint64_t owner, uint64_t id) {
    Guard g;
    Request* r = find_request(owner, id);
    if (!r || !r->reaped) return GX_ERROR_INVALID_ARGUMENT;
#if defined(GXOS_STUDIO_RUN1_QUALIFICATION)
    evidence_request("RELEASE", *r);
    serial::puts("\n");
#endif
    *r = {};
    return GX_OK;
}
} }

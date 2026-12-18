#include "include/gxos_roughtime_measurement.h"

#include "../../third_party/libsodium/src/include/sodium/crypto_hash_sha512.h"

#if !defined(GXOS_ROUGHTIME_MEASUREMENT_TESTING)
#include "include/kernel/pit.h"
#include "include/kernel/secure_random.h"
#endif

namespace {

static const uint64_t kPitTickNanoseconds = 10000000ULL;
static bool s_measurement_active = false;
static gxos_roughtime_measurement_transcript s_transcript = {};
struct MeasurementWorkspace {
    uint8_t initial_nonce[32];
    uint8_t hash_input[GXOS_ROUGHTIME_V1_MAX_RESPONSE_PACKET_BYTES + 32U];
    uint8_t digest[64];
    gxos_roughtime_verified_evidence agreement_tokens[
        GXOS_ROUGHTIME_MEASUREMENT_MAX_RESPONSES];
};
static MeasurementWorkspace s_measurement_workspace = {};
static uint8_t s_validation_request[GXOS_ROUGHTIME_V1_MAX_REQUEST_PACKET_BYTES] = {};

typedef gxos_roughtime_acquisition_status (*MeasurementProvider)(
    void*, const gxos_roughtime_round_source*, const uint8_t[32],
    gxos_roughtime_v1_acquisition_result*, uint8_t*, size_t, size_t*,
    uint8_t*, size_t, size_t*);

static void clear_bytes(void* memory, size_t length)
{
    uint8_t* bytes = static_cast<uint8_t*>(memory);
    for (size_t i = 0; i < length; ++i) bytes[i] = 0;
}

struct MeasurementWorkspaceLease {
    ~MeasurementWorkspaceLease()
    {
        clear_bytes(&s_measurement_workspace, sizeof(s_measurement_workspace));
        clear_bytes(s_validation_request, sizeof(s_validation_request));
        s_measurement_active = false;
    }
};

static void copy_bytes(uint8_t* output, const uint8_t* input, size_t length)
{
    for (size_t i = 0; i < length; ++i) output[i] = input[i];
}

static bool equal_bytes(const uint8_t* left, const uint8_t* right, size_t length)
{
    uint8_t difference = 0;
    for (size_t i = 0; i < length; ++i) difference |= left[i] ^ right[i];
    return difference == 0;
}

static bool token_is_nonzero(const gxos_roughtime_verified_evidence& token)
{
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&token);
    uint8_t aggregate = 0;
    for (size_t i = 0; i < sizeof(token); ++i) aggregate |= bytes[i];
    return aggregate != 0;
}

static bool fill_bounded_random_index(
    gxos_roughtime_random_fill_fn random_fill, void* random_context,
    uint32_t upper_bound, uint32_t* output)
{
    if (!random_fill || !output || upper_bound < 2U) return false;
    const uint32_t threshold = static_cast<uint32_t>(0U - upper_bound) % upper_bound;
    for (uint32_t attempt = 0; attempt < 8U; ++attempt) {
        uint8_t bytes[4] = {};
        if (random_fill(random_context, bytes, sizeof(bytes)) != 1) {
            clear_bytes(bytes, sizeof(bytes));
            return false;
        }
        const uint32_t value = static_cast<uint32_t>(bytes[0]) |
            (static_cast<uint32_t>(bytes[1]) << 8) |
            (static_cast<uint32_t>(bytes[2]) << 16) |
            (static_cast<uint32_t>(bytes[3]) << 24);
        clear_bytes(bytes, sizeof(bytes));
        if (value >= threshold) {
            *output = value % upper_bound;
            return true;
        }
    }
    return false;
}

static bool make_random_order(
    gxos_roughtime_random_fill_fn random_fill, void* random_context,
    uint8_t order[GXOS_ROUGHTIME_ROUND_MAX_SOURCES])
{
    order[0] = 0;
    order[1] = 1;
    order[2] = 2;
    for (uint32_t count = 3; count > 1; --count) {
        uint32_t selected = 0;
        if (!fill_bounded_random_index(random_fill, random_context, count, &selected)) {
            return false;
        }
        const uint8_t temporary = order[count - 1U];
        order[count - 1U] = order[selected];
        order[selected] = temporary;
    }
    return true;
}

static bool build_measurement_policy(
    const gxos_roughtime_round_configuration& configuration,
    gxos_roughtime_agreement_policy* policy)
{
    if (!policy || configuration.policy_identity == 0 ||
        configuration.source_count != GXOS_ROUGHTIME_ROUND_MAX_SOURCES ||
        (configuration.quorum != 2 && configuration.quorum != 3) ||
        configuration.reserved != 0 || configuration.maximum_age_seconds == 0 ||
        configuration.maximum_age_seconds > GXOS_ROUGHTIME_AGREEMENT_MAX_POLICY_AGE_SECONDS ||
        configuration.maximum_source_uncertainty_seconds == 0 ||
        configuration.maximum_source_uncertainty_seconds > 302U ||
        configuration.maximum_transport_delay_ms == 0 ||
        configuration.maximum_transport_delay_ms > 2000U ||
        configuration.maximum_forward_jump_seconds == 0 ||
        configuration.maximum_forward_jump_seconds >
            GXOS_ROUGHTIME_AGREEMENT_MAX_FORWARD_JUMP_SECONDS) return false;

    clear_bytes(policy, sizeof(*policy));
    policy->policy_identity = configuration.policy_identity;
    policy->profile = GXOS_ROUGHTIME_AGREEMENT_PROFILE_UNAPPROVED_PRODUCTION_CANDIDATE;
    policy->source_count = GXOS_ROUGHTIME_ROUND_MAX_SOURCES;
    policy->quorum = configuration.quorum;
    policy->maximum_age_seconds = configuration.maximum_age_seconds;
    policy->maximum_source_uncertainty_seconds =
        configuration.maximum_source_uncertainty_seconds;
    policy->maximum_transport_delay_ms = configuration.maximum_transport_delay_ms;
    policy->maximum_forward_jump_seconds = configuration.maximum_forward_jump_seconds;

    for (uint8_t i = 0; i < GXOS_ROUGHTIME_ROUND_MAX_SOURCES; ++i) {
        const gxos_roughtime_round_source& source = configuration.sources[i];
        if (source.server_ipv4 == 0 || source.server_port == 0 ||
            source.operator_identity == 0 || source.reserved != 0) return false;
        for (uint8_t prior = 0; prior < i; ++prior) {
            const gxos_roughtime_round_source& previous = configuration.sources[prior];
            if (source.server_ipv4 == previous.server_ipv4 &&
                source.server_port == previous.server_port) return false;
            if (source.operator_identity == previous.operator_identity ||
                equal_bytes(source.server_public_key, previous.server_public_key, 32)) return false;
        }
        policy->sources[i].operator_identity = source.operator_identity;
        copy_bytes(policy->sources[i].server_public_key, source.server_public_key, 32);
    }
    return true;
}

static bool identity_matches(const gxos_roughtime_v1_evidence& evidence,
                             const uint8_t public_key[32])
{
    uint8_t input[33];
    uint8_t digest[64];
    input[0] = 0xff;
    copy_bytes(input + 1, public_key, 32);
    const int hash_status = crypto_hash_sha512(digest, input, sizeof(input));
    const bool matches = hash_status == 0 && equal_bytes(evidence.server_key_identity, digest, 32);
    clear_bytes(input, sizeof(input));
    clear_bytes(digest, sizeof(digest));
    return matches;
}

static bool request_identity_matches(
    const gxos_roughtime_v1_evidence& evidence,
    const uint8_t* request_packet, size_t request_length)
{
    uint8_t input[GXOS_ROUGHTIME_V1_MAX_REQUEST_PACKET_BYTES + 1U];
    uint8_t digest[64];
    if (request_length > GXOS_ROUGHTIME_V1_MAX_REQUEST_PACKET_BYTES) return false;
    input[0] = 0;
    copy_bytes(input + 1, request_packet, request_length);
    const int hash_status = crypto_hash_sha512(
        digest, input, static_cast<unsigned long long>(request_length + 1U));
    const bool matches = hash_status == 0 && equal_bytes(evidence.request_identity, digest, 32);
    clear_bytes(input, request_length + 1U);
    clear_bytes(digest, sizeof(digest));
    return matches;
}

static bool evidence_valid_for_step(
    const gxos_roughtime_round_source& source,
    const uint8_t nonce[32],
    const gxos_roughtime_v1_acquisition_result& acquired,
    const uint8_t* request_packet, size_t request_length,
    const uint8_t* response_packet, size_t response_length,
    uint32_t maximum_delay_ms, uint32_t maximum_uncertainty_seconds)
{
    (void)response_packet; // The transport's shared v1 verifier validated these exact bytes.
    const gxos_roughtime_v1_evidence& evidence = acquired.evidence;
    if (acquired.status != GXOS_ROUGHTIME_ACQUISITION_SUCCESS ||
        !acquired.clock_evidence_contract_valid ||
        acquired.request_bytes != GXOS_ROUGHTIME_V1_UDP_REQUEST_BYTES ||
        request_length != GXOS_ROUGHTIME_V1_UDP_REQUEST_BYTES ||
        acquired.response_bytes == 0 || acquired.response_bytes != response_length ||
        response_length > GXOS_ROUGHTIME_V1_MAX_RESPONSE_PACKET_BYTES ||
        response_length > request_length || !token_is_nonzero(acquired.agreement_evidence) ||
        evidence.status != GXOS_ROUGHTIME_V1_VERIFIED || evidence.protocol_version != 1 ||
        !evidence.signature_verified || !evidence.nonce_matched ||
        !evidence.merkle_proof_verified || evidence.production_policy_accepted ||
        !equal_bytes(evidence.request_nonce, nonce, 32) ||
        evidence.estimated_uncertainty_seconds > maximum_uncertainty_seconds ||
        !identity_matches(evidence, source.server_public_key) ||
        !request_identity_matches(evidence, request_packet, request_length) ||
        evidence.sent_monotonic_ns > evidence.received_monotonic_ns ||
        evidence.measured_transport_delay_ns >
            static_cast<uint64_t>(maximum_delay_ms) * 1000000ULL) return false;

    size_t expected_length = 0;
    const gxos_roughtime_acquisition_status build_status = gxos_roughtime_v1_build_request(
        nonce, source.server_public_key, s_validation_request,
        sizeof(s_validation_request), &expected_length);
    const bool request_matches = build_status == GXOS_ROUGHTIME_ACQUISITION_SUCCESS &&
        expected_length == request_length &&
        equal_bytes(s_validation_request, request_packet, request_length);
    clear_bytes(s_validation_request, sizeof(s_validation_request));
    return request_matches;
}

static bool causal_order_is_consistent(
    const gxos_roughtime_v1_evidence* evidence, size_t count)
{
    if (!evidence || count != GXOS_ROUGHTIME_MEASUREMENT_MAX_RESPONSES) return false;
    for (size_t earlier = 0; earlier < count; ++earlier) {
        for (size_t later = earlier + 1U; later < count; ++later) {
            if (evidence[earlier].server_earliest_unix_seconds >
                evidence[later].server_latest_unix_seconds) return false;
        }
    }
    return true;
}

static bool elapsed_within_bound(
    const gxos_roughtime_v1_evidence* evidence, uint64_t* duration_ns)
{
    if (!evidence || !duration_ns) return false;
    const uint64_t first = evidence[0].sent_monotonic_ns;
    const uint64_t last = evidence[GXOS_ROUGHTIME_MEASUREMENT_MAX_RESPONSES - 1U].received_monotonic_ns;
    if (last < first) return false;
    *duration_ns = last - first;
    return *duration_ns <= GXOS_ROUGHTIME_MEASUREMENT_MAX_DURATION_NS;
}

static gxos_roughtime_measurement_status run_measurement(
    const gxos_roughtime_round_configuration* configuration,
    uint64_t now_monotonic_ns,
    gxos_roughtime_random_fill_fn random_fill,
    void* random_context,
    gxos_roughtime_agreement_continuity* continuity,
    gxos_roughtime_measurement_result* result,
    MeasurementProvider provider,
    void* provider_context)
{
    if (!result) return GXOS_ROUGHTIME_MEASUREMENT_INVALID_CONFIGURATION;
    clear_bytes(result, sizeof(*result));
    result->status = GXOS_ROUGHTIME_MEASUREMENT_INVALID_CONFIGURATION;
    result->diagnostic_agreement.status = GXOS_ROUGHTIME_AGREEMENT_INVALID_SOURCE_POLICY;
    if (!configuration || !random_fill || !provider) return result->status;

    gxos_roughtime_agreement_policy policy = {};
    if (!build_measurement_policy(*configuration, &policy)) return result->status;

    if (s_measurement_active) {
        result->status = GXOS_ROUGHTIME_MEASUREMENT_BUSY;
        return result->status;
    }
    s_measurement_active = true;
    MeasurementWorkspaceLease workspace_lease;
    s_transcript = {};
    s_transcript.version = GXOS_ROUGHTIME_MEASUREMENT_TRANSCRIPT_VERSION;
    clear_bytes(&s_measurement_workspace, sizeof(s_measurement_workspace));
    clear_bytes(s_validation_request, sizeof(s_validation_request));

    uint8_t order[GXOS_ROUGHTIME_ROUND_MAX_SOURCES] = {};
    if (!make_random_order(random_fill, random_context, order)) {
        result->status = GXOS_ROUGHTIME_MEASUREMENT_RANDOM_FAILURE;
        return result->status;
    }
    result->independent_operator_count = GXOS_ROUGHTIME_ROUND_MAX_SOURCES;
    for (uint8_t index = 0; index < GXOS_ROUGHTIME_MEASUREMENT_MAX_RESPONSES; ++index) {
        result->source_order[index] = order[index % GXOS_ROUGHTIME_ROUND_MAX_SOURCES];
    }

    if (random_fill(random_context, s_measurement_workspace.initial_nonce,
            sizeof(s_measurement_workspace.initial_nonce)) != 1) {
        result->status = GXOS_ROUGHTIME_MEASUREMENT_RANDOM_FAILURE;
        return result->status;
    }

    for (uint8_t step = 0; step < GXOS_ROUGHTIME_MEASUREMENT_MAX_RESPONSES; ++step) {
        const uint8_t source_index = order[step % GXOS_ROUGHTIME_ROUND_MAX_SOURCES];
        const gxos_roughtime_round_source& source = configuration->sources[source_index];
        gxos_roughtime_measurement_transcript_entry& transcript = s_transcript.entries[step];
        transcript.source_index = source_index;
        transcript.operator_identity = source.operator_identity;
        transcript.server_ipv4 = source.server_ipv4;
        transcript.server_port = source.server_port;
        copy_bytes(transcript.server_public_key, source.server_public_key, 32);
        s_transcript.entry_count = static_cast<uint8_t>(step + 1U);
        result->source_status[source_index] = GXOS_ROUGHTIME_ACQUISITION_INVALID_ARGUMENT;

        if (step != 0) {
            transcript.random_input_present = 1;
            if (random_fill(random_context, transcript.random_input,
                    sizeof(transcript.random_input)) != 1) {
                transcript.acquisition_status = GXOS_ROUGHTIME_ACQUISITION_RANDOM_FAILURE;
                result->status = GXOS_ROUGHTIME_MEASUREMENT_RANDOM_FAILURE;
                return result->status;
            }
            for (uint8_t prior = 1; prior < step; ++prior) {
                if (equal_bytes(transcript.random_input,
                        s_transcript.entries[prior].random_input, 32)) {
                    transcript.acquisition_status = GXOS_ROUGHTIME_ACQUISITION_RANDOM_FAILURE;
                    result->status = GXOS_ROUGHTIME_MEASUREMENT_RANDOM_FAILURE;
                    return result->status;
                }
            }
            const gxos_roughtime_measurement_transcript_entry& previous =
                s_transcript.entries[step - 1U];
            if (previous.response_length == 0 ||
                previous.response_length > GXOS_ROUGHTIME_V1_MAX_RESPONSE_PACKET_BYTES) {
                transcript.acquisition_status = GXOS_ROUGHTIME_ACQUISITION_INVALID_ARGUMENT;
                result->status = GXOS_ROUGHTIME_MEASUREMENT_INVALID_EVIDENCE;
                return result->status;
            }
            copy_bytes(s_measurement_workspace.hash_input,
                previous.response_packet, previous.response_length);
            copy_bytes(s_measurement_workspace.hash_input + previous.response_length,
                transcript.random_input, 32);
            const int hash_status = crypto_hash_sha512(
                s_measurement_workspace.digest, s_measurement_workspace.hash_input,
                static_cast<unsigned long long>(previous.response_length + 32U));
            if (hash_status != 0) {
                transcript.acquisition_status = GXOS_ROUGHTIME_ACQUISITION_CRYPTO_FAILURE;
                result->status = GXOS_ROUGHTIME_MEASUREMENT_CRYPTO_FAILURE;
                return result->status;
            }
            copy_bytes(transcript.nonce, s_measurement_workspace.digest, 32);
        } else {
            copy_bytes(transcript.nonce, s_measurement_workspace.initial_nonce, 32);
        }
        for (uint8_t prior = 0; prior < step; ++prior) {
            if (equal_bytes(transcript.nonce, s_transcript.entries[prior].nonce, 32)) {
                transcript.acquisition_status = GXOS_ROUGHTIME_ACQUISITION_RANDOM_FAILURE;
                result->status = GXOS_ROUGHTIME_MEASUREMENT_RANDOM_FAILURE;
                return result->status;
            }
        }

        gxos_roughtime_v1_acquisition_result acquired = {};
        size_t request_length = 0;
        size_t response_length = 0;
        const gxos_roughtime_acquisition_status acquisition_status = provider(
            provider_context, &source, transcript.nonce, &acquired,
            transcript.request_packet, sizeof(transcript.request_packet), &request_length,
            transcript.response_packet, sizeof(transcript.response_packet), &response_length);
        transcript.acquisition_status = static_cast<uint8_t>(acquisition_status);
        transcript.request_length = static_cast<uint16_t>(request_length <= 0xffffU ? request_length : 0U);
        transcript.response_length = static_cast<uint16_t>(response_length <= 0xffffU ? response_length : 0U);
        transcript.sent_monotonic_ns = acquired.evidence.sent_monotonic_ns;
        transcript.received_monotonic_ns = acquired.evidence.received_monotonic_ns;
        result->source_status[source_index] = acquisition_status;
        if (acquisition_status != GXOS_ROUGHTIME_ACQUISITION_SUCCESS) {
            result->status = GXOS_ROUGHTIME_MEASUREMENT_ACQUISITION_FAILURE;
            clear_bytes(&acquired, sizeof(acquired));
            return result->status;
        }
        if (!evidence_valid_for_step(source, transcript.nonce, acquired,
                transcript.request_packet, request_length,
                transcript.response_packet, response_length,
                configuration->maximum_transport_delay_ms,
                configuration->maximum_source_uncertainty_seconds)) {
            transcript.acquisition_status = GXOS_ROUGHTIME_ACQUISITION_CLOCK_EVIDENCE_REJECTED;
            result->source_status[source_index] = GXOS_ROUGHTIME_ACQUISITION_CLOCK_EVIDENCE_REJECTED;
            result->status = GXOS_ROUGHTIME_MEASUREMENT_INVALID_EVIDENCE;
            clear_bytes(&acquired, sizeof(acquired));
            return result->status;
        }
        if (step != 0 && acquired.evidence.sent_monotonic_ns <
            result->evidence[step - 1U].received_monotonic_ns) {
            transcript.acquisition_status = GXOS_ROUGHTIME_ACQUISITION_MONOTONIC_DISCONTINUITY;
            result->status = GXOS_ROUGHTIME_MEASUREMENT_INVALID_EVIDENCE;
            clear_bytes(&acquired, sizeof(acquired));
            return result->status;
        }

        result->evidence[step] = acquired.evidence;
        s_measurement_workspace.agreement_tokens[step] = acquired.agreement_evidence;
        ++result->completed_response_count;
        result->source_status[source_index] = GXOS_ROUGHTIME_ACQUISITION_SUCCESS;
        clear_bytes(&acquired, sizeof(acquired));
    }

    uint64_t duration_ns = 0;
    if (!elapsed_within_bound(result->evidence, &duration_ns)) {
        result->status = GXOS_ROUGHTIME_MEASUREMENT_DURATION_EXCEEDED;
        return result->status;
    }
    result->duration_ns = duration_ns;
#if !defined(GXOS_ROUGHTIME_MEASUREMENT_TESTING)
    const uint64_t ticks = kernel::pit::ticks();
    if (ticks > (~static_cast<uint64_t>(0) / kPitTickNanoseconds)) {
        result->status = GXOS_ROUGHTIME_MEASUREMENT_INVALID_EVIDENCE;
        return result->status;
    }
    now_monotonic_ns = ticks * kPitTickNanoseconds;
#else
    (void)kPitTickNanoseconds;
#endif
    if (now_monotonic_ns < result->evidence[
            GXOS_ROUGHTIME_MEASUREMENT_MAX_RESPONSES - 1U].received_monotonic_ns) {
        result->status = GXOS_ROUGHTIME_MEASUREMENT_INVALID_EVIDENCE;
        return result->status;
    }
    if (!causal_order_is_consistent(result->evidence,
            GXOS_ROUGHTIME_MEASUREMENT_MAX_RESPONSES)) {
        result->status = GXOS_ROUGHTIME_MEASUREMENT_CAUSAL_INCONSISTENCY;
        result->causal_consistent = 0;
        return result->status;
    }

    result->causal_consistent = 1;
    result->diagnostic_agreement_evaluated = 1;
    result->diagnostic_agreement.status = gxos_roughtime_agreement_evaluate(
        &policy, s_measurement_workspace.agreement_tokens,
        GXOS_ROUGHTIME_MEASUREMENT_MAX_RESPONSES,
        now_monotonic_ns, continuity, &result->diagnostic_agreement);
    result->status = GXOS_ROUGHTIME_MEASUREMENT_SUCCESS;
    return result->status;
}

#if !defined(GXOS_ROUGHTIME_MEASUREMENT_TESTING)
static int secure_random_fill(void*, uint8_t* output, size_t length)
{
    return kernel::secure_random::fill(output, length) ? 1 : 0;
}

static bool monotonic_now(uint64_t* output)
{
    if (!output) return false;
    const uint64_t ticks = kernel::pit::ticks();
    if (ticks > (~static_cast<uint64_t>(0) / kPitTickNanoseconds)) return false;
    *output = ticks * kPitTickNanoseconds;
    return true;
}

static gxos_roughtime_acquisition_status production_provider(
    void*, const gxos_roughtime_round_source* source, const uint8_t nonce[32],
    gxos_roughtime_v1_acquisition_result* acquired,
    uint8_t* request, size_t request_capacity, size_t* request_length,
    uint8_t* response, size_t response_capacity, size_t* response_length)
{
    if (!source) return GXOS_ROUGHTIME_ACQUISITION_INVALID_ARGUMENT;
    return kernel::roughtime::acquire_ipv4_with_nonce(
        source->server_ipv4, source->server_port, source->server_public_key, nonce,
        acquired, request, request_capacity, request_length,
        response, response_capacity, response_length);
}
#endif

} // namespace

extern "C" const char* gxos_roughtime_measurement_status_name(
    gxos_roughtime_measurement_status status)
{
    switch (status) {
    case GXOS_ROUGHTIME_MEASUREMENT_SUCCESS: return "success";
    case GXOS_ROUGHTIME_MEASUREMENT_INVALID_CONFIGURATION: return "invalid-configuration";
    case GXOS_ROUGHTIME_MEASUREMENT_BUSY: return "measurement-already-active";
    case GXOS_ROUGHTIME_MEASUREMENT_RANDOM_FAILURE: return "secure-random-failure";
    case GXOS_ROUGHTIME_MEASUREMENT_ACQUISITION_FAILURE: return "incomplete-measurement";
    case GXOS_ROUGHTIME_MEASUREMENT_INVALID_EVIDENCE: return "invalid-measurement-evidence";
    case GXOS_ROUGHTIME_MEASUREMENT_CAUSAL_INCONSISTENCY: return "causal-inconsistency";
    case GXOS_ROUGHTIME_MEASUREMENT_DURATION_EXCEEDED: return "measurement-duration-exceeded";
    case GXOS_ROUGHTIME_MEASUREMENT_CRYPTO_FAILURE: return "hash-failure";
    default: return "unknown";
    }
}

extern "C" int gxos_roughtime_measurement_copy_transcript(
    gxos_roughtime_measurement_transcript* output)
{
    if (!output || s_measurement_active ||
        s_transcript.version != GXOS_ROUGHTIME_MEASUREMENT_TRANSCRIPT_VERSION) return 0;
    *output = s_transcript;
    return 1;
}

#if !defined(GXOS_ROUGHTIME_MEASUREMENT_TESTING)
namespace kernel {
namespace roughtime {

gxos_roughtime_measurement_status acquire_chained_measurement(
    const gxos_roughtime_round_configuration* configuration,
    gxos_roughtime_agreement_continuity* continuity,
    gxos_roughtime_measurement_result* result)
{
    uint64_t now_ns = 0;
    if (!monotonic_now(&now_ns)) {
        s_transcript = {};
        s_transcript.version = GXOS_ROUGHTIME_MEASUREMENT_TRANSCRIPT_VERSION;
        if (result) {
            clear_bytes(result, sizeof(*result));
            result->status = GXOS_ROUGHTIME_MEASUREMENT_INVALID_EVIDENCE;
        }
        return GXOS_ROUGHTIME_MEASUREMENT_INVALID_EVIDENCE;
    }
    return run_measurement(configuration, now_ns, secure_random_fill, nullptr,
        continuity, result, production_provider, nullptr);
}

} // namespace roughtime
} // namespace kernel
#endif

#if defined(GXOS_ROUGHTIME_MEASUREMENT_TESTING)
extern "C" gxos_roughtime_measurement_status gxos_roughtime_measurement_test_run(
    const gxos_roughtime_round_configuration* configuration,
    uint64_t now_monotonic_ns,
    gxos_roughtime_random_fill_fn random_fill,
    void* random_context,
    gxos_roughtime_agreement_continuity* continuity,
    gxos_roughtime_measurement_result* result,
    gxos_roughtime_measurement_test_provider_fn provider,
    void* provider_context)
{
    return run_measurement(configuration, now_monotonic_ns, random_fill, random_context,
        continuity, result, provider, provider_context);
}
#endif

// Qualification-only diagnostics using the production chained coordinator.
#if defined(GXOS_NAVHTTPS30_GUEST_QUALIFICATION_ACTIVE)
#include "include/gxos_roughtime_measurement.h"
#include "include/kernel/serial_debug.h"
#include "../../third_party/libsodium/src/include/sodium/crypto_hash_sha512.h"
#if defined(GXOS_NAVHTTPS30_PUBLIC_DIAGNOSTIC_ACTIVE)
#include "include/gxos_roughtime_acquisition.h"
#include "include/kernel/dns.h"
#include "include/kernel/pit.h"
#include "include/kernel/secure_random.h"
#endif

namespace {
void hex_bytes(const uint8_t* bytes, size_t count)
{
    for (size_t i = 0; i < count; ++i) kernel::serial::put_hex8(bytes[i]);
}

void packet_hash(const uint8_t* bytes, size_t count)
{
    uint8_t hash[64] = {};
    if (crypto_hash_sha512(hash, bytes, static_cast<unsigned long long>(count)) == 0)
        hex_bytes(hash, sizeof(hash));
}
#if defined(GXOS_NAVHTTPS30_PUBLIC_DIAGNOSTIC_ACTIVE)
#include "gxos_roughtime_navhttps30_live.inc"
#endif
}

extern "C" bool gxos_navhttps30_guest_checks(
    const gxos_roughtime_round_configuration* configuration,
    const gxos_roughtime_round_result* round,
    const gxos_roughtime_measurement_result* measurement)
{
    static gxos_roughtime_measurement_transcript transcript;
    bool passed = configuration && round && measurement &&
        gxos_roughtime_measurement_copy_transcript(&transcript) && transcript.entry_count == 6 &&
        measurement->diagnostic_agreement.status == GXOS_ROUGHTIME_AGREEMENT_SATISFIED &&
        measurement->diagnostic_agreement.independent_source_count == 3 &&
        !measurement->diagnostic_agreement.production_policy_accepted;
    if (!passed) {
        kernel::serial::puts("[NAVHTTPS30] transcript=FAIL\n");
        return false;
    }
    for (uint8_t i = 0; i < transcript.entry_count; ++i) {
        const gxos_roughtime_measurement_transcript_entry& entry = transcript.entries[i];
        const gxos_roughtime_v1_evidence& evidence = measurement->evidence[i];
        const bool valid = entry.source_index < 3 && entry.source_index == measurement->source_order[i] &&
            entry.operator_identity == configuration->sources[entry.source_index].operator_identity &&
            entry.random_input_present == (i != 0) && evidence.protocol_version == 1 &&
            evidence.signature_verified && evidence.nonce_matched && evidence.merkle_proof_verified &&
            evidence.server_earliest_unix_seconds <= evidence.server_latest_unix_seconds &&
            !evidence.production_policy_accepted;
        passed = passed && valid;
        kernel::serial::puts("[NAVHTTPS30-TRANSCRIPT] step=");
        kernel::serial::put_hex8(i);
        kernel::serial::puts(" source="); kernel::serial::put_hex8(entry.source_index);
        kernel::serial::puts(" operator="); kernel::serial::put_hex32(entry.operator_identity);
        kernel::serial::puts(" nonce="); hex_bytes(entry.nonce, 32);
        kernel::serial::puts(" random=");
        if (entry.random_input_present) hex_bytes(entry.random_input, 32);
        else kernel::serial::puts("none");
        kernel::serial::puts(" request_sha512="); packet_hash(entry.request_packet, entry.request_length);
        kernel::serial::puts(" response_sha512="); packet_hash(entry.response_packet, entry.response_length);
        kernel::serial::puts(" interval="); kernel::serial::put_hex64(evidence.server_earliest_unix_seconds);
        kernel::serial::putc('-'); kernel::serial::put_hex64(evidence.server_latest_unix_seconds);
        kernel::serial::puts(valid ? " verified=yes\n" : " verified=no\n");
    }

    gxos_roughtime_agreement_policy policy = {};
    policy.policy_identity = configuration->policy_identity;
    policy.profile = GXOS_ROUGHTIME_AGREEMENT_PROFILE_UNAPPROVED_PRODUCTION_CANDIDATE;
    policy.source_count = 3;
    policy.quorum = configuration->quorum;
    policy.maximum_age_seconds = configuration->maximum_age_seconds;
    policy.maximum_source_uncertainty_seconds = configuration->maximum_source_uncertainty_seconds;
    policy.maximum_transport_delay_ms = configuration->maximum_transport_delay_ms;
    policy.maximum_forward_jump_seconds = configuration->maximum_forward_jump_seconds;
    for (uint8_t i = 0; i < 3; ++i) {
        policy.sources[i].operator_identity = configuration->sources[i].operator_identity;
        for (uint8_t j = 0; j < 32; ++j)
            policy.sources[i].server_public_key[j] = configuration->sources[i].server_public_key[j];
    }
    gxos_roughtime_agreement_result aged = {};
    const uint64_t age_ns = (static_cast<uint64_t>(policy.maximum_age_seconds) + 1U) * 1000000000ULL;
    const bool age_safe = round->agreement.evaluated_monotonic_ns <= UINT64_MAX - age_ns;
    const bool expired = age_safe && gxos_roughtime_agreement_evaluate(&policy, round->evidence, 3,
        round->agreement.evaluated_monotonic_ns + age_ns, nullptr, &aged) ==
        GXOS_ROUGHTIME_AGREEMENT_STALE_EVIDENCE && !aged.production_policy_accepted;
    kernel::serial::puts(expired ? "[NAVHTTPS30-NEGATIVE] case=expired-evidence result=PASS\n" :
        "[NAVHTTPS30-NEGATIVE] case=expired-evidence result=FAIL\n");
    passed = passed && expired;

    // Each case has its own controlled UDP port triplet. The existing coordinator
    // and verifier perform all requests and rejection decisions.
    static const char* const names[] = {"wrong-nonce", "bad-signature", "unknown-key", "missing",
        "wrong-order", "replay", "causal", "uncertainty", "expired-delegation", "invalid-delegation"};
    static gxos_roughtime_measurement_result negative;
    for (uint8_t test = 0; test < sizeof(names) / sizeof(names[0]); ++test) {
        gxos_roughtime_round_configuration candidate = *configuration;
        for (uint8_t i = 0; i < 3; ++i) candidate.sources[i].server_port = 5400U + test * 3U + i;
        gxos_roughtime_agreement_continuity continuity = {};
        const gxos_roughtime_measurement_status status = kernel::roughtime::acquire_chained_measurement(
            &candidate, &continuity, &negative);
        const gxos_roughtime_measurement_status expected = test == 6
            ? GXOS_ROUGHTIME_MEASUREMENT_CAUSAL_INCONSISTENCY
            : test == 7 ? GXOS_ROUGHTIME_MEASUREMENT_INVALID_EVIDENCE
                        : GXOS_ROUGHTIME_MEASUREMENT_ACQUISITION_FAILURE;
        const bool rejected = status == expected && !negative.production_source_policy_approved &&
            !negative.production_time_authorized && !negative.production_tls_lease_issued;
        kernel::serial::puts("[NAVHTTPS30-NEGATIVE] case="); kernel::serial::puts(names[test]);
        kernel::serial::puts(rejected ? " result=PASS status=" : " result=FAIL status=");
        kernel::serial::puts(gxos_roughtime_measurement_status_name(status)); kernel::serial::putc('\n');
        passed = passed && rejected;
    }
#if defined(GXOS_NAVHTTPS32_GUEST_QUALIFICATION_ACTIVE)
    // Acquire one genuinely verified token under the three-source policy.
    // The evaluator must reject it because the quorum requires two operators.
    static gxos_roughtime_v1_acquisition_result single;
    const gxos_roughtime_round_source& source = configuration->sources[0];
    const auto acquired = kernel::roughtime::acquire_ipv4(source.server_ipv4, 5430U,
        source.server_public_key, &single);
    gxos_roughtime_agreement_result insufficient = {};
    const bool insufficientRejected = acquired == GXOS_ROUGHTIME_ACQUISITION_SUCCESS &&
        single.clock_evidence_contract_valid &&
        gxos_roughtime_agreement_evaluate(&policy, &single.agreement_evidence, 1,
            single.evidence.received_monotonic_ns, nullptr, &insufficient) ==
                GXOS_ROUGHTIME_AGREEMENT_INSUFFICIENT_SOURCES &&
        !insufficient.production_policy_accepted;
    kernel::serial::puts(insufficientRejected ? "[NAVHTTPS32] case=insufficient-agreement result=PASS\n" :
        "[NAVHTTPS32] case=insufficient-agreement result=FAIL\n");
    passed = passed && insufficientRejected;
#endif
#if defined(GXOS_NAVHTTPS30_PUBLIC_DIAGNOSTIC_ACTIVE)
    const bool live = public_chain_diagnostic();
    kernel::serial::puts(live ? "[NAVHTTPS30-LIVE] result=PASS production_authorized=0\n" :
        "[NAVHTTPS30-LIVE] result=FAIL production_authorized=0\n");
    passed = passed && live;
#endif
    return passed;
}
#endif

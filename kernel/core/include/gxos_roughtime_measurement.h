#pragma once

#include <stddef.h>
#include <stdint.h>

#include "gxos_roughtime_round.h"

#define GXOS_ROUGHTIME_MEASUREMENT_PASSES 2U
#define GXOS_ROUGHTIME_MEASUREMENT_MAX_RESPONSES 6U
#define GXOS_ROUGHTIME_MEASUREMENT_MAX_DURATION_NS 20000000000ULL
#define GXOS_ROUGHTIME_MEASUREMENT_TRANSCRIPT_VERSION 1U

#ifdef __cplusplus
extern "C" {
#endif

typedef enum gxos_roughtime_measurement_status {
    GXOS_ROUGHTIME_MEASUREMENT_SUCCESS = 0,
    GXOS_ROUGHTIME_MEASUREMENT_INVALID_CONFIGURATION = 1,
    GXOS_ROUGHTIME_MEASUREMENT_BUSY = 2,
    GXOS_ROUGHTIME_MEASUREMENT_RANDOM_FAILURE = 3,
    GXOS_ROUGHTIME_MEASUREMENT_ACQUISITION_FAILURE = 4,
    GXOS_ROUGHTIME_MEASUREMENT_INVALID_EVIDENCE = 5,
    GXOS_ROUGHTIME_MEASUREMENT_CAUSAL_INCONSISTENCY = 6,
    GXOS_ROUGHTIME_MEASUREMENT_DURATION_EXCEEDED = 7,
    GXOS_ROUGHTIME_MEASUREMENT_CRYPTO_FAILURE = 8
} gxos_roughtime_measurement_status;

typedef struct gxos_roughtime_measurement_transcript_entry {
    uint8_t source_index;
    uint8_t random_input_present;
    uint8_t acquisition_status;
    uint8_t reserved;
    uint32_t operator_identity;
    uint32_t server_ipv4;
    uint16_t server_port;
    uint16_t request_length;
    uint16_t response_length;
    uint16_t reserved2;
    uint8_t server_public_key[32];
    uint8_t nonce[32];
    uint8_t random_input[32];
    uint32_t reserved3;
    uint64_t sent_monotonic_ns;
    uint64_t received_monotonic_ns;
    uint8_t request_packet[GXOS_ROUGHTIME_V1_MAX_REQUEST_PACKET_BYTES];
    uint8_t response_packet[GXOS_ROUGHTIME_V1_MAX_RESPONSE_PACKET_BYTES];
} gxos_roughtime_measurement_transcript_entry;

typedef struct gxos_roughtime_measurement_transcript {
    uint32_t version;
    uint8_t entry_count;
    uint8_t reserved[3];
    gxos_roughtime_measurement_transcript_entry entries[
        GXOS_ROUGHTIME_MEASUREMENT_MAX_RESPONSES];
} gxos_roughtime_measurement_transcript;

typedef struct gxos_roughtime_measurement_result {
    gxos_roughtime_measurement_status status;
    uint8_t completed_response_count;
    uint8_t independent_operator_count;
    uint8_t causal_consistent;
    uint8_t diagnostic_agreement_evaluated;
    uint8_t production_source_policy_approved;
    uint8_t production_time_authorized;
    uint8_t production_tls_lease_issued;
    uint8_t reserved;
    uint64_t duration_ns;
    uint8_t source_order[GXOS_ROUGHTIME_MEASUREMENT_MAX_RESPONSES];
    gxos_roughtime_acquisition_status source_status[
        GXOS_ROUGHTIME_ROUND_MAX_SOURCES];
    gxos_roughtime_v1_evidence evidence[
        GXOS_ROUGHTIME_MEASUREMENT_MAX_RESPONSES];
    gxos_roughtime_agreement_result diagnostic_agreement;
} gxos_roughtime_measurement_result;

const char* gxos_roughtime_measurement_status_name(
    gxos_roughtime_measurement_status status);

// Copy the fixed-size most recent transcript. A failed/short copy does not
// change or clear the retained evidence. A later measurement replaces it.
int gxos_roughtime_measurement_copy_transcript(
    gxos_roughtime_measurement_transcript* output);

#ifdef __cplusplus
}

namespace kernel {
namespace roughtime {

// Performs exactly six sequential requests to three distinct configured
// operators (A,B,C,A,B,C), with RFC 10049 response chaining. The result is
// diagnostic only and can never issue a production time lease.
gxos_roughtime_measurement_status acquire_chained_measurement(
    const gxos_roughtime_round_configuration* configuration,
    gxos_roughtime_agreement_continuity* continuity,
    gxos_roughtime_measurement_result* result);

} // namespace roughtime
} // namespace kernel

#if defined(GXOS_ROUGHTIME_MEASUREMENT_TESTING)
typedef gxos_roughtime_acquisition_status (*gxos_roughtime_measurement_test_provider_fn)(
    void* context,
    const gxos_roughtime_round_source* source,
    const uint8_t nonce[32],
    gxos_roughtime_v1_acquisition_result* result,
    uint8_t* request_packet,
    size_t request_capacity,
    size_t* request_length,
    uint8_t* response_packet,
    size_t response_capacity,
    size_t* response_length);

extern "C" gxos_roughtime_measurement_status gxos_roughtime_measurement_test_run(
    const gxos_roughtime_round_configuration* configuration,
    uint64_t now_monotonic_ns,
    gxos_roughtime_random_fill_fn random_fill,
    void* random_context,
    gxos_roughtime_agreement_continuity* continuity,
    gxos_roughtime_measurement_result* result,
    gxos_roughtime_measurement_test_provider_fn provider,
    void* provider_context);
#endif
#endif

// Qualification-only two-operator diagnostic. The production coordinator
// continues to require three distinct operators and six responses.
struct PublicOperator {
    const char* hostname;
    uint32_t identity;
    uint8_t key[32];
};

static const PublicOperator public_operators[2] = {
    {"rough.time.nl", 262401U, {0xbf,0x60,0xa2,0x7a,0xf8,0x60,0x2a,0xcc,0x73,0x95,0x63,0xf0,0x22,0x46,0x05,0x51,0x77,0x80,0xe7,0x50,0x24,0x86,0x4b,0xf9,0xba,0x12,0x42,0x8f,0x5f,0xe4,0x6e,0x26}},
    {"time.txryan.com", 262402U, {0x88,0x15,0x63,0xc6,0x0f,0xf5,0x8f,0xbc,0xb5,0xfa,0x44,0x14,0x4c,0x16,0x1d,0x4d,0xa6,0xf1,0x0a,0x9a,0x5e,0xb1,0x4f,0xf4,0xec,0x3e,0x0f,0x30,0x32,0x64,0xd9,0x60}}
};

struct PublicExchange {
    uint8_t source, nonce[32], random[32];
    uint8_t request[GXOS_ROUGHTIME_V1_MAX_REQUEST_PACKET_BYTES];
    uint8_t response[GXOS_ROUGHTIME_V1_MAX_RESPONSE_PACKET_BYTES];
    size_t request_length, response_length;
    gxos_roughtime_v1_acquisition_result acquired;
};

bool public_chain_diagnostic()
{
    static PublicExchange exchanges[4];
    static uint8_t hash_input[GXOS_ROUGHTIME_V1_MAX_RESPONSE_PACKET_BYTES + 32];
    uint32_t addresses[2] = {};
    uint8_t selection = 0;
    for (uint8_t i = 0; i < 2; ++i) {
        const kernel::dns::Status status = kernel::dns::resolve(public_operators[i].hostname, &addresses[i]);
        kernel::serial::puts("[NAVHTTPS30-DNS] source="); kernel::serial::put_hex8(i);
        kernel::serial::puts(" status="); kernel::serial::put_hex8(static_cast<uint8_t>(status));
        kernel::serial::puts(" ipv4="); kernel::serial::put_hex32(addresses[i]); kernel::serial::putc('\n');
        if (status != kernel::dns::DNS_OK || !addresses[i]) return false;
    }
    if (addresses[0] == addresses[1] || !kernel::secure_random::fill(&selection, 1)) return false;
    selection &= 1U;
    uint8_t completed = 0;
    bool passed = true;
    const uint64_t start_ticks = kernel::pit::ticks();
    for (uint8_t step = 0; step < 4 && passed; ++step) {
        PublicExchange& e = exchanges[step];
        e.source = selection ^ (step & 1U);
        if (!kernel::secure_random::fill(e.random, sizeof(e.random))) { passed = false; break; }
        if (step == 0) {
            for (size_t i = 0; i < 32; ++i) e.nonce[i] = e.random[i];
        } else {
            const PublicExchange& prior = exchanges[step - 1];
            for (size_t i = 0; i < prior.response_length; ++i) hash_input[i] = prior.response[i];
            for (size_t i = 0; i < 32; ++i) hash_input[prior.response_length + i] = e.random[i];
            uint8_t digest[64];
            if (crypto_hash_sha512(digest, hash_input, prior.response_length + 32U) != 0) { passed = false; break; }
            for (size_t i = 0; i < 32; ++i) e.nonce[i] = digest[i];
        }
        for (uint8_t prior = 0; prior < step; ++prior) {
            bool same_nonce = true, same_random = true;
            for (size_t i = 0; i < 32; ++i) {
                same_nonce = same_nonce && e.nonce[i] == exchanges[prior].nonce[i];
                same_random = same_random && e.random[i] == exchanges[prior].random[i];
            }
            if (same_nonce || same_random) passed = false;
        }
        if (!passed) break;
        const gxos_roughtime_acquisition_status status = kernel::roughtime::acquire_ipv4_with_nonce(
            addresses[e.source], 5319, public_operators[e.source].key, e.nonce, &e.acquired,
            e.request, sizeof(e.request), &e.request_length, e.response, sizeof(e.response), &e.response_length);
        kernel::serial::puts("[NAVHTTPS30-ACQUIRE] step="); kernel::serial::put_hex8(step);
        kernel::serial::puts(" source="); kernel::serial::put_hex8(e.source);
        kernel::serial::puts(" status="); kernel::serial::puts(gxos_roughtime_acquisition_status_name(status));
        kernel::serial::putc('\n');
        const gxos_roughtime_v1_evidence& v = e.acquired.evidence;
        passed = status == GXOS_ROUGHTIME_ACQUISITION_SUCCESS && e.acquired.clock_evidence_contract_valid &&
            v.protocol_version == 1 && v.signature_verified && v.nonce_matched && v.merkle_proof_verified &&
            !v.production_policy_accepted && v.estimated_uncertainty_seconds <= 30 &&
            v.measured_transport_delay_ns <= 2000000000ULL && e.response_length > 0 &&
            e.response_length <= sizeof(e.response) && v.sent_monotonic_ns <= v.received_monotonic_ns;
        if (passed && step && v.sent_monotonic_ns < exchanges[step - 1].acquired.evidence.received_monotonic_ns)
            passed = false;
        if (passed) ++completed;
    }
    const uint64_t end_ticks = kernel::pit::ticks();
    passed = passed && completed == 4 && end_ticks >= start_ticks && end_ticks - start_ticks <= 2000U;
    for (uint8_t i = 0; i < completed; ++i) {
        const PublicExchange& e = exchanges[i];
        for (uint8_t j = i + 1; j < completed; ++j)
            if (e.acquired.evidence.server_earliest_unix_seconds >
                exchanges[j].acquired.evidence.server_latest_unix_seconds) passed = false;
        kernel::serial::puts("[NAVHTTPS30-LIVE-PACKET] step="); kernel::serial::put_hex8(i);
        kernel::serial::puts(" source="); kernel::serial::put_hex8(e.source);
        kernel::serial::puts(" nonce="); hex_bytes(e.nonce, 32);
        kernel::serial::puts(" random="); hex_bytes(e.random, 32);
        kernel::serial::puts(" request="); hex_bytes(e.request, e.request_length);
        kernel::serial::puts(" response="); hex_bytes(e.response, e.response_length);
        kernel::serial::puts(" sent="); kernel::serial::put_hex64(e.acquired.evidence.sent_monotonic_ns);
        kernel::serial::puts(" received="); kernel::serial::put_hex64(e.acquired.evidence.received_monotonic_ns);
        kernel::serial::putc('\n');
    }
    return passed;
}

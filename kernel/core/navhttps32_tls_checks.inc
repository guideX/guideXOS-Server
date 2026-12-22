// Included only in the qualification build, after the TLS implementation.
#include "kernel/core/navhttps32_fixtures.inc"

namespace {
int64_t navhttps32_fixture_time(int64_t* out)
{
    if (out) *out = INT64_C(1796126400); // 2026-12-01 12:00 UTC
    return INT64_C(1796126400);
}

bool navhttps32_crl_case(const unsigned char* bytes, size_t length, int expected,
                         const unsigned char* chainBytes = n32_chain, size_t chainLength = sizeof(n32_chain),
                         bool includeRootCrl = true, bool duplicateLeafCrl = false)
{
    static mbedtls_x509_crt chain, root;
    static mbedtls_x509_crl crls;
    mbedtls_x509_crt_init(&chain);
    mbedtls_x509_crt_init(&root);
    mbedtls_x509_crl_init(&crls);
    bool ok = mbedtls_x509_crt_parse(&chain, chainBytes, chainLength) == 0 &&
        mbedtls_x509_crt_parse(&root, n32_root, sizeof(n32_root)) == 0;
    int parsed = 0;
    if (ok && bytes) parsed = mbedtls_x509_crl_parse_der(&crls, bytes, length);
    if (ok && bytes && parsed == 0 && includeRootCrl)
        parsed = mbedtls_x509_crl_parse_der(&crls, n32_crl_root, sizeof(n32_crl_root));
    if (ok && bytes && parsed == 0 && duplicateLeafCrl)
        parsed = mbedtls_x509_crl_parse_der(&crls, bytes, length);
    if (ok && parsed == 0) {
        int coverage = 0;
        for (const mbedtls_x509_crt* child = &chain; child && child->raw.len; child = child->next) {
            unsigned matches = 0;
            for (const mbedtls_x509_crl* crl = &crls; crl && crl->raw.len; crl = crl->next)
                if (tls_x509_bufs_equal(crl->issuer_raw, child->issuer_raw)) ++matches;
            if (matches > 1) { coverage = 2; break; }
            if (matches == 0) coverage = 3;
        }
        if (!bytes || coverage != 0) {
            ok = expected == (bytes ? coverage : 3);
        } else {
            uint32_t flags = 0;
            const int ret = mbedtls_x509_crt_verify_with_profile(&chain, &root, &crls,
                &mbedtls_x509_crt_profile_default,
                "digicert-tls-ecc-p384-root-g5.chain-demos.digicert.com", &flags, nullptr, nullptr);
            const int actual = (flags & MBEDTLS_X509_BADCERT_REVOKED) ? 1 :
                (ret == 0 && flags == 0 ? 0 : 2);
            kernel::serial::puts("[NAVHTTPS32-CRL] verify=");
            kernel::serial::put_hex32(static_cast<uint32_t>(ret));
            kernel::serial::puts(" flags="); kernel::serial::put_hex32(flags);
            kernel::serial::putc('\n');
            ok = actual == expected;
        }
    } else ok = ok && parsed != 0 && expected == 2;
    mbedtls_x509_crl_free(&crls);
    mbedtls_x509_crt_free(&root);
    mbedtls_x509_crt_free(&chain);
    return ok;
}

void navhttps32_line(const char* name, bool pass)
{
    kernel::serial::puts("[NAVHTTPS32] case=");
    kernel::serial::puts(name);
    kernel::serial::puts(pass ? " result=PASS\n" : " result=FAIL\n");
}
kernel::time::DateTime n32_rtc_before;
int64_t n32_wall_before;
uint64_t n32_tick_before;
bool n32_clock_read;
}

extern "C" void gxos_navhttps32_clock_begin()
{
    n32_clock_read = kernel::time::get_current_datetime(n32_rtc_before) &&
        gxos::gxos_wall_clock_unix_seconds(&n32_wall_before);
    n32_tick_before = kernel::pit::ticks();
    gxos::clockassurance::TlsTimeEstimateLease lease{};
    const auto status = gxos::clockassurance::time_estimate_store().request_tls_lease(0, &lease);
    navhttps32_line("boot-no-retained-lease", !lease.available &&
        status != gxos::clockassurance::TlsTimeEstimateResult::Ready);
}

extern "C" bool gxos_navhttps32_tls_checks()
{
    const GxosValidatedHttpsPolicyInfo policy = gxos_validated_https_policy_info();
    const bool publicDisabled = !policy.broadPublicHttpsEnabled && !policy.productionReady;
    navhttps32_line("production-public-https-disabled", publicDisabled);
    const bool closed = !tls_public_revocation_time_authority_ready();
    navhttps32_line("production-crl-time-gate-closed", closed);
    const bool ready = ensure_psa_initialized();
    navhttps32_line("tls-fixture-initialization", ready);
    // Exercise the production final verdict with absent coverage and failure flags.
    // The public time gate stays closed throughout.
    GxosTlsLocalHandshakeResult verdict{};
    GxosTlsHttpByteStreamSession verdictSession{};
    verdictSession.result = &verdict;
    verdictSession.revocationRequired = true;
    const bool noCoverage = !tls_revocation_final_check(&verdictSession, 0) &&
        verdict.revocationStatus == GxosRevocationStatus::Unavailable;
    const bool revoked = !tls_revocation_final_check(&verdictSession, MBEDTLS_X509_BADCERT_REVOKED) &&
        verdict.revocationStatus == GxosRevocationStatus::Revoked;
    GxosTlsLocalHandshakeResult invalidVerdict{};
    verdictSession.result = &invalidVerdict;
    const bool invalid = !tls_revocation_final_check(&verdictSession, MBEDTLS_X509_BADCRL_EXPIRED) &&
        invalidVerdict.revocationStatus == GxosRevocationStatus::Invalid;
    const bool failClosed = closed && noCoverage && revoked && invalid;
    navhttps32_line("production-revocation-verdict-fail-closed", failClosed);
    bool passed = publicDisabled && closed && ready && failClosed;
    if (!ready) return false;
    mbedtls_platform_set_time(navhttps32_fixture_time);
#define N32_CRL(name, data, result) do { \
    bool pass = navhttps32_crl_case(data, sizeof(data), result); \
    navhttps32_line(name, pass); passed = passed && pass; \
} while (0)
    N32_CRL("crl-good", n32_crl_good, 0);
    N32_CRL("crl-revoked", n32_crl_revoked, 1);
    N32_CRL("crl-signature", n32_crl_signature, 2);
    N32_CRL("crl-scope", n32_crl_scope, 2);
    N32_CRL("crl-reasons", n32_crl_reasons, 2);
    N32_CRL("crl-stale", n32_crl_stale, 2);
    N32_CRL("crl-future", n32_crl_future, 2);
    N32_CRL("crl-issuer", n32_crl_issuer, 3);
#undef N32_CRL
    const bool certReasons = navhttps32_crl_case(n32_crl_good, sizeof(n32_crl_good), 2,
        n32_chain_reasons, sizeof(n32_chain_reasons));
    const bool certIssuer = navhttps32_crl_case(n32_crl_good, sizeof(n32_crl_good), 2,
        n32_chain_issuer, sizeof(n32_chain_issuer));
    navhttps32_line("certificate-reason-partition", certReasons);
    navhttps32_line("certificate-crl-issuer", certIssuer);
    passed = passed && certReasons && certIssuer;
    const bool missing = navhttps32_crl_case(nullptr, 0, 3);
    navhttps32_line("crl-missing", missing);
    passed = passed && missing;
    const bool missingIntermediate = navhttps32_crl_case(n32_crl_good, sizeof(n32_crl_good), 3,
        n32_chain, sizeof(n32_chain), false);
    const bool duplicate = navhttps32_crl_case(n32_crl_good, sizeof(n32_crl_good), 2,
        n32_chain, sizeof(n32_chain), true, true);
    navhttps32_line("crl-missing-intermediate", missingIntermediate);
    navhttps32_line("crl-duplicate-issuer", duplicate);
    passed = passed && missingIntermediate && duplicate;
    mbedtls_platform_set_time(gxos_mbedtls_time_callback);

    static mbedtls_x509_crt root, leaf;
    mbedtls_x509_crt_init(&root);
    mbedtls_x509_crt_init(&leaf);
    const bool parsed = psa_crypto_init() == PSA_SUCCESS &&
        mbedtls_x509_crt_parse_der(&root, n32_restricted, sizeof(n32_restricted)) == 0 &&
        mbedtls_x509_crt_parse_der(&leaf, n32_leaf, sizeof(n32_leaf)) == 0;
    GxosTlsHttpByteStreamSession session{};
    uint32_t rootFlags = 0, leafFlags = 0;
    if (parsed) {
        gxos_tls_controlled_time_verify_callback(&session, &root, 1, &rootFlags);
        gxos_tls_controlled_time_verify_callback(&session, &leaf, 0, &leafFlags);
    }
    const bool rejected = parsed && session.mozillaDistrustAfterPolicySeen &&
        session.mozillaDistrustAfterRejected && (leafFlags & MBEDTLS_X509_BADCERT_OTHER);
    navhttps32_line("restricted-root-callback-no-sct", rejected);
    passed = passed && rejected;
    mbedtls_x509_crt_free(&leaf);
    mbedtls_x509_crt_free(&root);
    kernel::time::DateTime rtcAfter{};
    int64_t wallAfter = 0;
    const bool clockRead = n32_clock_read && kernel::time::get_current_datetime(rtcAfter) &&
        gxos::gxos_wall_clock_unix_seconds(&wallAfter);
    const uint64_t ticksAfter = kernel::pit::ticks();
    const int rtcBefore = n32_rtc_before.hour * 3600 + n32_rtc_before.minute * 60 + n32_rtc_before.second;
    const int rtcNow = rtcAfter.hour * 3600 + rtcAfter.minute * 60 + rtcAfter.second;
    const int rtcDelta = (rtcNow - rtcBefore + 86400) % 86400;
    const int64_t wallDelta = wallAfter - n32_wall_before;
    const uint64_t tickSeconds = (ticksAfter - n32_tick_before) *
        gxos::clockassurance::kTimeEstimatePitTickNanoseconds / 1000000000ULL;
    const bool clockStable = clockRead && ticksAfter >= n32_tick_before &&
        wallDelta >= 0 && wallDelta < 86400 && wallDelta >= rtcDelta - 1 &&
        wallDelta <= rtcDelta + 1 && wallDelta >= static_cast<int64_t>(tickSeconds) - 3 &&
        wallDelta <= static_cast<int64_t>(tickSeconds) + 3;
    kernel::serial::puts("[NAVHTTPS32-CLOCK] read=");
    kernel::serial::puts(clockRead ? "yes" : "no");
    kernel::serial::puts(" wall_before="); kernel::serial::put_hex64(static_cast<uint64_t>(n32_wall_before));
    kernel::serial::puts(" wall_after="); kernel::serial::put_hex64(static_cast<uint64_t>(wallAfter));
    kernel::serial::puts(" ticks_before="); kernel::serial::put_hex64(n32_tick_before);
    kernel::serial::puts(" ticks_after="); kernel::serial::put_hex64(ticksAfter);
    kernel::serial::puts(" rtc_before="); kernel::serial::put_hex32(rtcBefore);
    kernel::serial::puts(" rtc_after="); kernel::serial::put_hex32(rtcNow);
    kernel::serial::puts(" rtc_delta="); kernel::serial::put_hex32(rtcDelta);
    kernel::serial::puts(" wall_delta="); kernel::serial::put_hex64(static_cast<uint64_t>(wallDelta));
    kernel::serial::puts(" tick_seconds="); kernel::serial::put_hex64(tickSeconds);
    kernel::serial::putc('\n');
    navhttps32_line("rtc-wall-monotonic-consistency", clockStable);
    return passed && clockStable;
}

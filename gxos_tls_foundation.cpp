#include "gxos_tls_foundation.h"
#include "tests/phase8j_ecdsa_vectors.h"
#include "gxos_tls_prerequisites.h"
#include "kernel/core/include/gxos_time_estimate.h"
#include "kernel/core/include/gxos_tls_distrust_after.h"
#include "kernel/core/include/gxos_tls_time_policy.h"

#if defined(GXOS_BARE_METAL)
#include "kernel/core/include/kernel/pit.h"
#if defined(GXOS_NAVHTTPS32_GUEST_QUALIFICATION_ACTIVE)
#include "kernel/core/include/kernel/time.h"
#endif
#include "kernel/core/include/kernel/serial_debug.h"
#include "kernel/core/include/kernel/tcp.h"
#include "kernel/core/include/kernel/vfs.h"
#endif

#if defined(__has_include)
#if __has_include("third_party/mbedtls/include/mbedtls/version.h")
#define GXOS_TLS_MBEDTLS_SOURCE_PRESENT 1
#endif
#if __has_include("third_party/mbedtls/tf-psa-crypto/include/mbedtls/platform.h")
#define GXOS_TLS_MBEDTLS_PLATFORM_HEADER_PRESENT 1
#endif
#if __has_include("third_party/mbedtls/tf-psa-crypto/include/mbedtls/platform_util.h")
#define GXOS_TLS_MBEDTLS_PLATFORM_UTIL_HEADER_PRESENT 1
#endif
#if __has_include("third_party/mbedtls/tf-psa-crypto/include/mbedtls/constant_time.h")
#define GXOS_TLS_MBEDTLS_CONSTANT_TIME_HEADER_PRESENT 1
#endif
#if __has_include("third_party/mbedtls/tf-psa-crypto/include/mbedtls/psa_util.h")
#define GXOS_TLS_MBEDTLS_PSA_UTIL_HEADER_PRESENT 1
#endif
#if __has_include("third_party/mbedtls/tf-psa-crypto/drivers/builtin/src/md_psa.h")
#define GXOS_TLS_MBEDTLS_MD_PSA_HEADER_PRESENT 1
#endif
#if __has_include("third_party/mbedtls/tf-psa-crypto/include/tf-psa-crypto/build_info.h")
#define GXOS_TLS_MBEDTLS_TF_PSA_BUILD_INFO_PRESENT 1
#endif
#if __has_include("third_party/mbedtls/tf-psa-crypto/include/psa/crypto_config.h")
#define GXOS_TLS_MBEDTLS_TF_PSA_CRYPTO_CONFIG_PRESENT 1
#endif
#if __has_include("third_party/mbedtls/tf-psa-crypto/core/psa_crypto.c")
#define GXOS_TLS_MBEDTLS_TF_PSA_CORE_PRESENT 1
#endif
#if __has_include("third_party/mbedtls/tf-psa-crypto/core/psa_crypto_driver_wrappers.h")
#define GXOS_TLS_MBEDTLS_TF_PSA_WRAPPERS_PRESENT 1
#endif
#if __has_include("third_party/mbedtls/library/mbedtls_config_check_before.h")
#define GXOS_TLS_MBEDTLS_CONFIG_CHECKS_PRESENT 1
#endif
#if __has_include("third_party/mbedtls/tf-psa-crypto/core/tf_psa_crypto_config_check_before.h")
#define GXOS_TLS_MBEDTLS_TF_PSA_CONFIG_CHECKS_PRESENT 1
#endif
#if __has_include("guidexos/mbedtls_config.h")
#define GXOS_TLS_MBEDTLS_CONFIG_PRESENT 1
#endif
#if __has_include("guidexos/crypto_config.h")
#define GXOS_TLS_MBEDTLS_CRYPTO_CONFIG_PRESENT 1
#endif
#if defined(GXOS_TLS_MBEDTLS_SOURCE_PRESENT) && defined(GXOS_TLS_MBEDTLS_TF_PSA_BUILD_INFO_PRESENT) && __has_include("third_party/mbedtls/include/mbedtls/build_info.h")
#define GXOS_TLS_MBEDTLS_VERSION_INCLUDED 1
#define GXOS_TLS_TF_PSA_VERSION_INCLUDED 1
#include "third_party/mbedtls/include/mbedtls/version.h"
#include "third_party/mbedtls/tf-psa-crypto/include/tf-psa-crypto/build_info.h"
#endif
#endif

#if defined(GXOS_BARE_METAL) && \
    GXOS_TLS_MBEDTLS_SOURCE_PRESENT && \
    GXOS_TLS_MBEDTLS_PLATFORM_HEADER_PRESENT && \
    GXOS_TLS_MBEDTLS_PLATFORM_UTIL_HEADER_PRESENT && \
    GXOS_TLS_MBEDTLS_PSA_UTIL_HEADER_PRESENT && \
    GXOS_TLS_MBEDTLS_CONFIG_PRESENT && \
    GXOS_TLS_MBEDTLS_CRYPTO_CONFIG_PRESENT
#define GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED 1
#define MBEDTLS_SSL_TLS_C
#define MBEDTLS_SSL_CLI_C
#define MBEDTLS_SSL_PROTO_TLS1_2
#define MBEDTLS_SSL_SERVER_NAME_INDICATION
#define MBEDTLS_X509_USE_C
#define MBEDTLS_X509_CRT_PARSE_C
#define MBEDTLS_X509_REMOVE_INFO
#define MBEDTLS_PLATFORM_FPRINTF_ALT
#define MBEDTLS_PLATFORM_EXIT_ALT
#define MBEDTLS_PLATFORM_TIME_ALT
#include "mbedtls/memory_buffer_alloc.h"
#include "mbedtls/ssl.h"
#include "mbedtls/platform.h"
#include "mbedtls/platform_time.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/x509.h"
#include "mbedtls/x509_crt.h"
#include "mbedtls/x509_crl.h"
#include "psa/crypto.h"
#include "psa/crypto_extra.h"
#include <stdarg.h>
#include <stdio.h>
#include <time.h>
#else
#define GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED 0
#endif

#ifndef GXOS_TLS_MBEDTLS_SOURCE_PRESENT
#define GXOS_TLS_MBEDTLS_SOURCE_PRESENT 0
#endif

#ifndef GXOS_TLS_MBEDTLS_PLATFORM_HEADER_PRESENT
#define GXOS_TLS_MBEDTLS_PLATFORM_HEADER_PRESENT 0
#endif

#ifndef GXOS_TLS_MBEDTLS_PLATFORM_UTIL_HEADER_PRESENT
#define GXOS_TLS_MBEDTLS_PLATFORM_UTIL_HEADER_PRESENT 0
#endif

#ifndef GXOS_TLS_MBEDTLS_CONSTANT_TIME_HEADER_PRESENT
#define GXOS_TLS_MBEDTLS_CONSTANT_TIME_HEADER_PRESENT 0
#endif

#ifndef GXOS_TLS_MBEDTLS_PSA_UTIL_HEADER_PRESENT
#define GXOS_TLS_MBEDTLS_PSA_UTIL_HEADER_PRESENT 0
#endif

#ifndef GXOS_TLS_MBEDTLS_MD_PSA_HEADER_PRESENT
#define GXOS_TLS_MBEDTLS_MD_PSA_HEADER_PRESENT 0
#endif

#ifndef GXOS_TLS_MBEDTLS_TF_PSA_BUILD_INFO_PRESENT
#define GXOS_TLS_MBEDTLS_TF_PSA_BUILD_INFO_PRESENT 0
#endif

#ifndef GXOS_TLS_MBEDTLS_TF_PSA_CRYPTO_CONFIG_PRESENT
#define GXOS_TLS_MBEDTLS_TF_PSA_CRYPTO_CONFIG_PRESENT 0
#endif

#ifndef GXOS_TLS_MBEDTLS_TF_PSA_CORE_PRESENT
#define GXOS_TLS_MBEDTLS_TF_PSA_CORE_PRESENT 0
#endif

#ifndef GXOS_TLS_MBEDTLS_TF_PSA_WRAPPERS_PRESENT
#define GXOS_TLS_MBEDTLS_TF_PSA_WRAPPERS_PRESENT 0
#endif

#ifndef GXOS_TLS_MBEDTLS_CONFIG_CHECKS_PRESENT
#define GXOS_TLS_MBEDTLS_CONFIG_CHECKS_PRESENT 0
#endif

#ifndef GXOS_TLS_MBEDTLS_TF_PSA_CONFIG_CHECKS_PRESENT
#define GXOS_TLS_MBEDTLS_TF_PSA_CONFIG_CHECKS_PRESENT 0
#endif

#ifndef GXOS_TLS_MBEDTLS_CONFIG_PRESENT
#define GXOS_TLS_MBEDTLS_CONFIG_PRESENT 0
#endif

#ifndef GXOS_TLS_MBEDTLS_CRYPTO_CONFIG_PRESENT
#define GXOS_TLS_MBEDTLS_CRYPTO_CONFIG_PRESENT 0
#endif

#ifndef GXOS_TLS_MBEDTLS_VERSION_INCLUDED
#define GXOS_TLS_MBEDTLS_VERSION_INCLUDED 0
#endif

#ifndef GXOS_TLS_TF_PSA_VERSION_INCLUDED
#define GXOS_TLS_TF_PSA_VERSION_INCLUDED 0
#endif

#if GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
extern "C" {
void* gxos_mbedtls_platform_calloc_uninit(size_t, size_t)
{
    return nullptr;
}

void gxos_mbedtls_platform_free_uninit(void*)
{
}

int gxos_mbedtls_platform_snprintf_noop(char* s, size_t n, const char*, ...)
{
    if (s != nullptr && n != 0) s[0] = '\0';
    return 0;
}

int gxos_mbedtls_platform_vsnprintf_noop(char* s, size_t n, const char*, va_list)
{
    if (s != nullptr && n != 0) s[0] = '\0';
    return 0;
}

int gxos_mbedtls_platform_fprintf_noop(FILE*, const char*, ...)
{
    return 0;
}

void gxos_mbedtls_platform_exit_noop(int)
{
}

static uint32_t gxos_tls_smoke_trace_count = 0;

static void gxos_tls_smoke_debug_trace_reset()
{
    gxos_tls_smoke_trace_count = 0;
}

void gxos_tls_smoke_debug_trace(const char* event, uint32_t value)
{
    /*
     * PSA/Mbed TLS is deliberately freestanding here, so the crypto C
     * sources cannot use the kernel logger directly.  Keep the bridge
     * bounded: event names are fixed literals from the TLS/PSA sources and
     * values are status/size/identifier fields only.
     */
    if (gxos_tls_smoke_trace_count >= 65536u) return;
    ++gxos_tls_smoke_trace_count;
#if defined(GXOS_BARE_METAL)
    kernel::serial::puts("[TLS-CRYPTO] ");
    kernel::serial::puts(event ? event : "(null)");
    kernel::serial::puts(" value=0x");
    kernel::serial::put_hex32(value);
    kernel::serial::puts("\n");
#else
    (void) event;
    (void) value;
#endif
}
}
#endif

#if GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
extern "C" void mbedtls_platform_zeroize(void* buf, size_t len)
{
    volatile unsigned char* bytes = static_cast<volatile unsigned char*>(buf);
    while (len-- > 0) {
        *bytes++ = 0;
    }
}

extern "C" void mbedtls_zeroize_and_free(void* buf, size_t len)
{
    if (buf != nullptr) {
        mbedtls_platform_zeroize(buf, len);
        mbedtls_free(buf);
    }
}

static bool gxos_mbedtls_is_leap_year(int year)
{
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

static int gxos_mbedtls_days_in_month(int year, int month)
{
    static const int kDays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month == 2 && gxos_mbedtls_is_leap_year(year)) return 29;
    return kDays[month - 1];
}

#if defined(GXOS_BARE_METAL)
static bool gxos_psa_rng_failure_marker_emitted = false;

static void gxos_report_psa_rng_failure()
{
    if (gxos_psa_rng_failure_marker_emitted) return;
    gxos_psa_rng_failure_marker_emitted = true;
    kernel::serial::puts("[TLS-PSA] external RNG request failed; secure entropy unavailable\n");
}
#endif

static gxos::GxosPsaRngDiagnostics gxos_psa_rng_diagnostics = {
    0,
    0,
    0,
    0,
    0,
    gxos::GxosPsaRngLastResult::NotAttempted
};
static bool gxos_psa_rng_success_marker_emitted = false;
static bool gxos_psa_rng_invalid_argument_marker_emitted = false;
static bool gxos_psa_rng_insufficient_entropy_marker_emitted = false;
static bool gxos_psa_rng_hardware_failure_marker_emitted = false;

static void gxos_psa_rng_increment(uint32_t* value)
{
    if (value && *value != 0xFFFFFFFFu) ++*value;
}

static void gxos_psa_rng_record(gxos::GxosPsaRngLastResult result)
{
    gxos_psa_rng_diagnostics.lastResult = result;
    switch (result) {
    case gxos::GxosPsaRngLastResult::Success:
        gxos_psa_rng_increment(&gxos_psa_rng_diagnostics.successes);
        if (!gxos_psa_rng_success_marker_emitted) {
            gxos_psa_rng_success_marker_emitted = true;
            kernel::serial::puts("[TLS-PSA] external RNG request success; secure source read confirmed\n");
        }
        break;
    case gxos::GxosPsaRngLastResult::InvalidArgument:
        gxos_psa_rng_increment(&gxos_psa_rng_diagnostics.invalidArgumentFailures);
        if (!gxos_psa_rng_invalid_argument_marker_emitted) {
            gxos_psa_rng_invalid_argument_marker_emitted = true;
            kernel::serial::puts("[TLS-PSA] request rejected: PSA_ERROR_INVALID_ARGUMENT\n");
        }
        break;
    case gxos::GxosPsaRngLastResult::InsufficientEntropy:
        gxos_psa_rng_increment(&gxos_psa_rng_diagnostics.insufficientEntropyFailures);
        if (!gxos_psa_rng_insufficient_entropy_marker_emitted) {
            gxos_psa_rng_insufficient_entropy_marker_emitted = true;
            kernel::serial::puts("[TLS-PSA] request rejected: PSA_ERROR_INSUFFICIENT_ENTROPY\n");
        }
        break;
    case gxos::GxosPsaRngLastResult::HardwareFailure:
        gxos_psa_rng_increment(&gxos_psa_rng_diagnostics.hardwareFailures);
        if (!gxos_psa_rng_hardware_failure_marker_emitted) {
            gxos_psa_rng_hardware_failure_marker_emitted = true;
            kernel::serial::puts("[TLS-PSA] request failed: PSA_ERROR_HARDWARE_FAILURE\n");
        }
        break;
    default:
        break;
    }
}

static bool gxos_mbedtls_utc_tm_from_unix_seconds(long long seconds, struct tm* out_tm)
{
    if (!out_tm || seconds < 0) return false;

    long long days = seconds / 86400ll;
    long long rem = seconds % 86400ll;
    if (rem < 0) {
        rem += 86400ll;
        --days;
    }

    out_tm->tm_hour = static_cast<int>(rem / 3600ll);
    rem %= 3600ll;
    out_tm->tm_min = static_cast<int>(rem / 60ll);
    out_tm->tm_sec = static_cast<int>(rem % 60ll);

    int year = 1970;
    while (true) {
        const int year_days = gxos_mbedtls_is_leap_year(year) ? 366 : 365;
        if (days < year_days) break;
        days -= year_days;
        ++year;
    }

    int month = 1;
    while (true) {
        const int month_days = gxos_mbedtls_days_in_month(year, month);
        if (days < month_days) break;
        days -= month_days;
        ++month;
    }

    out_tm->tm_year = year - 1900;
    out_tm->tm_mon = month - 1;
    out_tm->tm_mday = static_cast<int>(days) + 1;
    out_tm->tm_wday = static_cast<int>((4 + (seconds / 86400ll)) % 7ll);
    if (out_tm->tm_wday < 0) out_tm->tm_wday += 7;
    out_tm->tm_yday = 0;
    for (int m = 1; m < month; ++m) {
        out_tm->tm_yday += gxos_mbedtls_days_in_month(year, m);
    }
    out_tm->tm_yday += out_tm->tm_mday - 1;
    out_tm->tm_isdst = 0;
    return true;
}

extern "C" int64_t gxos_mbedtls_time_callback(int64_t* timer)
{
    int64_t seconds = 0;
    if (!gxos::gxos_wall_clock_unix_seconds(&seconds)) {
        if (timer) *timer = static_cast<int64_t>(0);
        return static_cast<int64_t>(0);
    }

    const int64_t value = static_cast<int64_t>(seconds);
    if (timer) *timer = value;
    return value;
}

extern "C" mbedtls_ms_time_t mbedtls_ms_time(void)
{
    int64_t seconds = 0;
    if (!gxos::gxos_wall_clock_unix_seconds(&seconds) || seconds <= 0) {
        return static_cast<mbedtls_ms_time_t>(0);
    }

    return static_cast<mbedtls_ms_time_t>(seconds) * 1000;
}

extern "C" struct tm* mbedtls_platform_gmtime_r(const mbedtls_time_t* tt, struct tm* tm_buf)
{
    if (!tt || !tm_buf) return nullptr;
    return gxos_mbedtls_utc_tm_from_unix_seconds(static_cast<long long>(*tt), tm_buf) ? tm_buf : nullptr;
}

extern "C" psa_status_t mbedtls_psa_external_get_random(
    mbedtls_psa_external_random_context_t*,
    uint8_t* output,
    size_t output_size,
    size_t* output_length)
{
    gxos_psa_rng_increment(&gxos_psa_rng_diagnostics.requests);
    if (!output_length) {
        gxos_psa_rng_record(gxos::GxosPsaRngLastResult::InvalidArgument);
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    *output_length = 0;

    if (output_size == 0) {
        gxos_psa_rng_record(gxos::GxosPsaRngLastResult::Success);
        return PSA_SUCCESS;
    }
    if (!output) {
        gxos_psa_rng_record(gxos::GxosPsaRngLastResult::InvalidArgument);
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    if (gxos::gxos_random_quality() != gxos::GxosRandomQuality::Secure) {
        gxos_report_psa_rng_failure();
        gxos_psa_rng_record(gxos::GxosPsaRngLastResult::InsufficientEntropy);
        return PSA_ERROR_INSUFFICIENT_ENTROPY;
    }
    if (!gxos::gxos_random_bytes(output, output_size)) {
        gxos_report_psa_rng_failure();
        gxos_psa_rng_record(gxos::GxosPsaRngLastResult::HardwareFailure);
        return PSA_ERROR_HARDWARE_FAILURE;
    }

    *output_length = output_size;
    gxos_psa_rng_record(gxos::GxosPsaRngLastResult::Success);
    return PSA_SUCCESS;
}

extern "C" int gxos_mbedtls_ssl_random(void*, unsigned char* output, size_t output_len)
{
    if (output_len == 0) return 0;
    if (!output || gxos::gxos_random_quality() != gxos::GxosRandomQuality::Secure) {
        return -1;
    }
    return gxos::gxos_random_bytes(output, output_len) ? 0 : -1;
}
#endif

namespace gxos {
namespace {

constexpr const char* kBareMetalCaBundlePath = "/certs/ca-bundle.pem";
constexpr const char* kBareMetalNavhttps26CrlBundlePath = "/certs/navhttps26-crl-bundle.pem";
constexpr size_t kGxosMaxNavhttps26CrlBundleBytes = 64u * 1024u;
constexpr size_t kGxosNavhttps26ExpectedCrlCount = 2u;
constexpr size_t kGxosMaxNavhttps26CrlEntries = 2048u;
constexpr const char* kBareMetalCaBundleManifestPath = "/certs/ca-bundle.manifest";
constexpr const char* kBareMetalTrustProfilePath = "/certs/trust-profile.json";
constexpr const char* kBareMetalUserCaBundlePath = "/config/certs/ca-bundle.pem";
constexpr const char* kBareMetalUserCaBundleManifestPath = "/config/certs/ca-bundle.manifest";
constexpr const char* kBareMetalUserTrustProfilePath = "/config/certs/trust-profile.json";
constexpr const char* kBareMetalHttpsPolicyPath = "/config/navigator/https-policy.txt";
constexpr const char* kBareMetalCaBundleManifestCompatPath = "/certs/CABUNDLE.MAN";
constexpr const char* kBareMetalUserCaBundleManifestCompatPath = "/config/certs/CABUNDLE.MAN";
constexpr const char* kBareMetalTrustProfileCompatPath = "/certs/TRUSTPRO.JSON";
constexpr const char* kBareMetalUserTrustProfileCompatPath = "/config/certs/TRUSTPRO.JSON";
constexpr const char* kBareMetalUserCaBundleCompatPath = "/config/certs/CABUNDLE.PEM";
constexpr const char* kBareMetalHttpsPolicyCompatPath = "/config/navigator/HTTPSPOL.TXT";
constexpr const char* kBareMetalMissingCaProbePath = "/certs/ca-bundle.missing";
constexpr const char* kBareMetalSmokeFixtureMarker = "guideXOS Navigator smoke-only root CA fixture";
constexpr const char* kBareMetalPublicInternetTrustMarker = "guideXOS Navigator real public HTTPS probe trust bundle";
constexpr const char* kBareMetalPublicTrustParseMode = "split-pem-validated";
constexpr const char* kHostedCaBundlePath = "(Windows trust store)";
constexpr const char* kHostedTrustStoreDetail = "Windows system trust store managed by Schannel";
constexpr const char* kSmokeFixtureTrustStoreDetail = "Navigator smoke fixture staged at /certs/ca-bundle.pem";
constexpr const char* kUserProvidedTrustStoreDetail = "User-provided trust store loaded from /config/certs/ca-bundle.pem";
constexpr const char* kProductionPublicProbeTrustStoreDetail =
    "Production public-probe trust bundle loaded from /certs/ca-bundle.pem via explicit opt-in public-root staging";
constexpr const char* kShippedRootCandidateTrustStoreDetail =
    "Shipped-root candidate trust bundle loaded from /certs/ca-bundle.pem for reviewed runtime verification only.";
constexpr const char* kProductionRootStoreTrustStoreDetail =
    "Production root store loaded from /certs/ca-bundle.pem.";
constexpr const char* kNoTrustStoreDetail = "No bare-metal trust store is provisioned at the selected CA bundle path.";
constexpr const char* kCaBundleManifestSchemaVersion = "guidexos.navigator.ca-bundle-manifest.v0.1";
constexpr const char* kTrustProfileSchemaVersion = "guidexos.navigator.trust-profile.v1";
constexpr const char* kShippedRootCandidateBundleType = "shipped-root-candidate";
constexpr const char* kLocalSmokeOnlyPolicyBlocker =
    "Broad validated Navigator https:// remains disabled until a non-smoke trust store policy is explicitly enabled.";
constexpr const char* kBareMetalHttpsPolicyDefaultSource = "default-safe policy (no /config/navigator/https-policy.txt)";
constexpr const char* kBareMetalHttpsPolicyFileSource = "VFS config file /config/navigator/https-policy.txt";
constexpr const char* kHostedHttpsPolicySource = "hosted Schannel default";
constexpr const char* kBareMetalMbedTlsImportPath = "third_party/mbedtls";
constexpr const char* kBareMetalMbedTlsExpectedVersion =
    "official Mbed TLS 4.1.0 source tree with populated TF-PSA-Crypto dependency";
constexpr const char* kBareMetalConfigPath = "guidexos/mbedtls_config.h";
constexpr const char* kBareMetalCryptoConfigPath = "guidexos/crypto_config.h";
constexpr const char* kBareMetalTfPsaPath = "third_party/mbedtls/tf-psa-crypto";
constexpr const char* kBareMetalBuildPlanPath = "guidexos/mbedtls_sources.mk";
constexpr const char* kBareMetalPlannedSubset =
    "runtime-linked Mbed TLS 4.1.0 TLS/X.509/CRL subset with bounded allocator hooks, PSA external RNG, wall-clock callbacks, one-shot CA and bounded CRL parsing, smoke-only local handshake coverage, and explicit-policy validated HTTPS enablement.";
constexpr size_t kBareMetalPlannedSourceCount = 56;

size_t token_length(const char* token)
{
    if (!token) return 0;
    size_t len = 0;
    while (token[len]) ++len;
    return len;
}

bool text_equals(const char* a, const char* b)
{
    if (!a || !b) return false;
    size_t i = 0;
    while (a[i] && b[i]) {
        if (a[i] != b[i]) return false;
        ++i;
    }
    return a[i] == '\0' && b[i] == '\0';
}

bool text_equals_insensitive(const char* a, const char* b)
{
    if (!a || !b) return false;
    size_t i = 0;
    while (a[i] && b[i]) {
        if (web::httpSharedLower(a[i]) != web::httpSharedLower(b[i])) return false;
        ++i;
    }
    return a[i] == '\0' && b[i] == '\0';
}

void copy_trimmed_ascii_span(char* dst, size_t dstSize, const char* begin, const char* end)
{
    if (!dst || dstSize == 0) return;
    dst[0] = '\0';
    if (!begin || !end || end <= begin) return;

    while (begin < end &&
        (*begin == ' ' || *begin == '\t' || *begin == '\r' || *begin == '\n')) {
        ++begin;
    }
    while (end > begin &&
        (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) {
        --end;
    }

    size_t count = 0;
    while (begin + count < end && count + 1 < dstSize) {
        const char ch = begin[count];
        if (static_cast<unsigned char>(ch) < 0x20 || static_cast<unsigned char>(ch) > 0x7e) {
            break;
        }
        dst[count] = ch;
        ++count;
    }
    dst[count] = '\0';
}

void copy_text(char* dst, size_t dst_size, const char* src);

bool is_decimal_digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

bool is_lower_hex_char(char ch)
{
    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
}

bool is_upper_hex_char(char ch)
{
    return ch >= 'A' && ch <= 'F';
}

char lower_ascii_hex(char ch)
{
    if (is_upper_hex_char(ch)) {
        return static_cast<char>(ch - 'A' + 'a');
    }
    return ch;
}

void bytes_to_lower_hex(const uint8_t* bytes, size_t byteCount, char* dst, size_t dstSize)
{
    static constexpr char kHex[] = "0123456789abcdef";
    if (!dst || dstSize == 0) return;
    dst[0] = '\0';
    if (!bytes || dstSize < (byteCount * 2u + 1u)) return;

    for (size_t i = 0; i < byteCount; ++i) {
        dst[i * 2u] = kHex[(bytes[i] >> 4) & 0x0F];
        dst[i * 2u + 1u] = kHex[bytes[i] & 0x0F];
    }
    dst[byteCount * 2u] = '\0';
}

bool normalize_sha256_hex_in_place(char* text)
{
    if (!text) return false;
    size_t length = 0;
    while (text[length] != '\0') {
        text[length] = lower_ascii_hex(text[length]);
        if (!is_lower_hex_char(text[length])) {
            return false;
        }
        ++length;
    }
    return length == 64u;
}

bool json_is_whitespace(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

void json_skip_whitespace(const char*& cursor, const char* end)
{
    while (cursor < end && json_is_whitespace(*cursor)) {
        ++cursor;
    }
}

bool json_consume_literal(const char*& cursor, const char* end, const char* literal)
{
    if (!literal) return false;
    const char* probe = cursor;
    while (*literal != '\0') {
        if (probe >= end || *probe != *literal) {
            return false;
        }
        ++probe;
        ++literal;
    }
    cursor = probe;
    return true;
}

bool json_parse_string(const char*& cursor, const char* end, char* dst, size_t dstSize)
{
    if (!dst || dstSize == 0 || cursor >= end || *cursor != '"') return false;
    dst[0] = '\0';
    ++cursor;

    size_t written = 0;
    while (cursor < end) {
        char ch = *cursor++;
        if (ch == '"') {
            dst[written] = '\0';
            return true;
        }
        if (ch == '\\') {
            if (cursor >= end) return false;
            const char esc = *cursor++;
            switch (esc) {
            case '"': ch = '"'; break;
            case '\\': ch = '\\'; break;
            case '/': ch = '/'; break;
            case 'b': ch = '\b'; break;
            case 'f': ch = '\f'; break;
            case 'n': ch = '\n'; break;
            case 'r': ch = '\r'; break;
            case 't': ch = '\t'; break;
            case 'u':
                for (int i = 0; i < 4; ++i) {
                    if (cursor >= end) return false;
                    const char hex = *cursor++;
                    if (!is_decimal_digit(hex) &&
                        !(hex >= 'a' && hex <= 'f') &&
                        !(hex >= 'A' && hex <= 'F')) {
                        return false;
                    }
                }
                ch = '?';
                break;
            default:
                return false;
            }
        }
        if (written + 1u >= dstSize) return false;
        dst[written++] = ch;
    }
    return false;
}

bool json_skip_string(const char*& cursor, const char* end)
{
    if (cursor >= end || *cursor != '"') return false;
    ++cursor;
    while (cursor < end) {
        const char ch = *cursor++;
        if (ch == '"') {
            return true;
        }
        if (ch == '\\') {
            if (cursor >= end) return false;
            const char esc = *cursor++;
            if (esc == 'u') {
                for (int i = 0; i < 4; ++i) {
                    if (cursor >= end) return false;
                    const char hex = *cursor++;
                    if (!is_decimal_digit(hex) &&
                        !(hex >= 'a' && hex <= 'f') &&
                        !(hex >= 'A' && hex <= 'F')) {
                        return false;
                    }
                }
            }
        }
    }
    return false;
}

bool json_parse_unsigned(const char*& cursor, const char* end, uint64_t* valueOut)
{
    if (!valueOut || cursor >= end || !is_decimal_digit(*cursor)) return false;

    uint64_t value = 0;
    while (cursor < end && is_decimal_digit(*cursor)) {
        value = value * 10u + static_cast<uint64_t>(*cursor - '0');
        ++cursor;
    }
    *valueOut = value;
    return true;
}

bool json_skip_number(const char*& cursor, const char* end)
{
    if (cursor >= end) return false;
    const char* start = cursor;
    if (*cursor == '-') ++cursor;
    if (cursor >= end || !is_decimal_digit(*cursor)) return false;
    while (cursor < end && is_decimal_digit(*cursor)) ++cursor;
    if (cursor < end && *cursor == '.') {
        ++cursor;
        if (cursor >= end || !is_decimal_digit(*cursor)) return false;
        while (cursor < end && is_decimal_digit(*cursor)) ++cursor;
    }
    if (cursor < end && (*cursor == 'e' || *cursor == 'E')) {
        ++cursor;
        if (cursor < end && (*cursor == '+' || *cursor == '-')) ++cursor;
        if (cursor >= end || !is_decimal_digit(*cursor)) return false;
        while (cursor < end && is_decimal_digit(*cursor)) ++cursor;
    }
    return cursor > start;
}

bool json_skip_value(const char*& cursor, const char* end, int depth);

bool json_skip_array(const char*& cursor, const char* end, int depth)
{
    if (cursor >= end || *cursor != '[' || depth > 8) return false;
    ++cursor;
    json_skip_whitespace(cursor, end);
    if (cursor < end && *cursor == ']') {
        ++cursor;
        return true;
    }
    while (cursor < end) {
        if (!json_skip_value(cursor, end, depth + 1)) return false;
        json_skip_whitespace(cursor, end);
        if (cursor >= end) return false;
        if (*cursor == ']') {
            ++cursor;
            return true;
        }
        if (*cursor != ',') return false;
        ++cursor;
        json_skip_whitespace(cursor, end);
    }
    return false;
}

bool json_skip_object(const char*& cursor, const char* end, int depth)
{
    if (cursor >= end || *cursor != '{' || depth > 8) return false;
    ++cursor;
    json_skip_whitespace(cursor, end);
    if (cursor < end && *cursor == '}') {
        ++cursor;
        return true;
    }
    while (cursor < end) {
        if (!json_skip_string(cursor, end)) return false;
        json_skip_whitespace(cursor, end);
        if (cursor >= end || *cursor != ':') return false;
        ++cursor;
        json_skip_whitespace(cursor, end);
        if (!json_skip_value(cursor, end, depth + 1)) return false;
        json_skip_whitespace(cursor, end);
        if (cursor >= end) return false;
        if (*cursor == '}') {
            ++cursor;
            return true;
        }
        if (*cursor != ',') return false;
        ++cursor;
        json_skip_whitespace(cursor, end);
    }
    return false;
}

bool json_skip_value(const char*& cursor, const char* end, int depth)
{
    json_skip_whitespace(cursor, end);
    if (cursor >= end || depth > 8) return false;
    if (*cursor == '"') return json_skip_string(cursor, end);
    if (*cursor == '{') return json_skip_object(cursor, end, depth);
    if (*cursor == '[') return json_skip_array(cursor, end, depth);
    if (*cursor == '-' || is_decimal_digit(*cursor)) return json_skip_number(cursor, end);
    if (json_consume_literal(cursor, end, "true")) return true;
    if (json_consume_literal(cursor, end, "false")) return true;
    if (json_consume_literal(cursor, end, "null")) return true;
    return false;
}

bool json_parse_known_string_array(const char*& cursor, const char* end,
                                   const char* const* knownValues, size_t knownValueCount,
                                   uint32_t* valueMask, size_t* itemCount, bool* unknownValue)
{
    if (!knownValues || !valueMask || !itemCount || !unknownValue ||
        knownValueCount > 32u || cursor >= end || *cursor != '[') return false;
    ++cursor;
    json_skip_whitespace(cursor, end);
    *valueMask = 0;
    *itemCount = 0;
    *unknownValue = false;
    if (cursor < end && *cursor == ']') {
        ++cursor;
        return true;
    }
    while (cursor < end) {
        char value[96];
        if (!json_parse_string(cursor, end, value, sizeof(value))) return false;
        size_t index = 0;
        while (index < knownValueCount && !text_equals(value, knownValues[index])) ++index;
        if (index == knownValueCount || ((*valueMask & (static_cast<uint32_t>(1u) << index)) != 0)) {
            *unknownValue = true;
        } else {
            *valueMask |= static_cast<uint32_t>(1u) << index;
        }
        ++(*itemCount);
        json_skip_whitespace(cursor, end);
        if (cursor >= end) return false;
        if (*cursor == ']') {
            ++cursor;
            return true;
        }
        if (*cursor != ',') return false;
        ++cursor;
        json_skip_whitespace(cursor, end);
    }
    return false;
}

constexpr const char* kTrustProfileSupportedRestrictionValues[] = {
    "chain-signatures", "validity-periods", "basic-constraints", "path-length",
    "leaf-server-auth-eku", "leaf-key-usage", "requested-hostname"
};
constexpr const char* kTrustProfileUnsupportedRestrictionValues[] = {
    "name-constraints", "mozilla-trust-purpose-bits", "mozilla-domain-restrictions",
    "certificate-policy-tree", "root-distrust-after-policy"
};
constexpr const char* kTrustProfileRequiredCapabilityValues[] = {
    "strict-pem-accounting", "sha256-integrity-match", "hostname-verification",
    "server-auth-eku", "plausible-clock-fixture-only", "authenticated-time",
    "signed-approval-verification"
};

bool json_parse_yes_no_or_bool(const char*& cursor, const char* end, bool* valueOut)
{
    if (!valueOut) return false;
    if (cursor >= end) return false;

    if (*cursor == '"') {
        char token[8];
        if (!json_parse_string(cursor, end, token, sizeof(token))) return false;
        if (text_equals_insensitive(token, "yes") || text_equals_insensitive(token, "true")) {
            *valueOut = true;
            return true;
        }
        if (text_equals_insensitive(token, "no") || text_equals_insensitive(token, "false")) {
            *valueOut = false;
            return true;
        }
        return false;
    }
    if (json_consume_literal(cursor, end, "true")) {
        *valueOut = true;
        return true;
    }
    if (json_consume_literal(cursor, end, "false")) {
        *valueOut = false;
        return true;
    }
    return false;
}

struct ParsedCaBundleManifest {
    bool hasSchemaVersion = false;
    bool hasBundleType = false;
    bool hasSha256 = false;
    bool hasRootCount = false;
    bool hasPemBytes = false;
    bool hasProductionReady = false;
    bool hasTestOnly = false;
    char schemaVersion[64] = {};
    char bundleType[64] = {};
    char rotationId[96] = {};
    char sha256[65] = {};
    uint64_t rootCount = 0;
    uint64_t pemBytes = 0;
    bool productionReady = false;
    bool testOnly = false;
};

bool parse_ca_bundle_manifest_json(const uint8_t* bytes,
                                   size_t byteCount,
                                   ParsedCaBundleManifest* manifest,
                                   char* error,
                                   size_t errorSize)
{
    if (!bytes || !manifest || !error || errorSize == 0) return false;
    error[0] = '\0';

    const char* cursor = reinterpret_cast<const char*>(bytes);
    const char* end = cursor + byteCount;
    json_skip_whitespace(cursor, end);
    if (cursor >= end || *cursor != '{') {
        copy_text(error, errorSize, "CA bundle manifest is not a JSON object.");
        return false;
    }
    ++cursor;
    json_skip_whitespace(cursor, end);

    while (cursor < end && *cursor != '}') {
        char key[64];
        if (!json_parse_string(cursor, end, key, sizeof(key))) {
            copy_text(error, errorSize, "CA bundle manifest has an invalid property name.");
            return false;
        }
        json_skip_whitespace(cursor, end);
        if (cursor >= end || *cursor != ':') {
            copy_text(error, errorSize, "CA bundle manifest is missing ':' after a property name.");
            return false;
        }
        ++cursor;
        json_skip_whitespace(cursor, end);

        if (text_equals(key, "schema_version")) {
            if (!json_parse_string(cursor, end, manifest->schemaVersion, sizeof(manifest->schemaVersion))) {
                copy_text(error, errorSize, "CA bundle manifest schema_version must be a JSON string.");
                return false;
            }
            manifest->hasSchemaVersion = true;
        } else if (text_equals(key, "bundle_type")) {
            if (!json_parse_string(cursor, end, manifest->bundleType, sizeof(manifest->bundleType))) {
                copy_text(error, errorSize, "CA bundle manifest bundle_type must be a JSON string.");
                return false;
            }
            manifest->hasBundleType = true;
        } else if (text_equals(key, "sha256")) {
            if (!json_parse_string(cursor, end, manifest->sha256, sizeof(manifest->sha256))) {
                copy_text(error, errorSize, "CA bundle manifest sha256 must be a JSON string.");
                return false;
            }
            manifest->hasSha256 = true;
        } else if (text_equals(key, "root_count")) {
            if (!json_parse_unsigned(cursor, end, &manifest->rootCount)) {
                copy_text(error, errorSize, "CA bundle manifest root_count must be an unsigned integer.");
                return false;
            }
            manifest->hasRootCount = true;
        } else if (text_equals(key, "pem_bytes")) {
            if (!json_parse_unsigned(cursor, end, &manifest->pemBytes)) {
                copy_text(error, errorSize, "CA bundle manifest pem_bytes must be an unsigned integer.");
                return false;
            }
            manifest->hasPemBytes = true;
        } else if (text_equals(key, "production_ready")) {
            if (!json_parse_yes_no_or_bool(cursor, end, &manifest->productionReady)) {
                copy_text(error, errorSize, "CA bundle manifest production_ready must be yes/no.");
                return false;
            }
            manifest->hasProductionReady = true;
        } else if (text_equals(key, "test_only")) {
            if (!json_parse_yes_no_or_bool(cursor, end, &manifest->testOnly)) {
                copy_text(error, errorSize, "CA bundle manifest test_only must be yes/no.");
                return false;
            }
            manifest->hasTestOnly = true;
        } else if (text_equals(key, "rotation_id")) {
            if (!json_parse_string(cursor, end, manifest->rotationId, sizeof(manifest->rotationId))) {
                copy_text(error, errorSize, "CA bundle manifest rotation_id must be a JSON string.");
                return false;
            }
        } else {
            if (!json_skip_value(cursor, end, 0)) {
                copy_text(error, errorSize, "CA bundle manifest contains an unsupported JSON value.");
                return false;
            }
        }

        json_skip_whitespace(cursor, end);
        if (cursor >= end) {
            copy_text(error, errorSize, "CA bundle manifest ended unexpectedly.");
            return false;
        }
        if (*cursor == ',') {
            ++cursor;
            json_skip_whitespace(cursor, end);
            continue;
        }
        if (*cursor != '}') {
            copy_text(error, errorSize, "CA bundle manifest is missing ',' or '}'.");
            return false;
        }
    }

    if (cursor >= end || *cursor != '}') {
        copy_text(error, errorSize, "CA bundle manifest is missing its closing '}'.");
        return false;
    }
    ++cursor;
    json_skip_whitespace(cursor, end);
    if (cursor != end) {
        copy_text(error, errorSize, "CA bundle manifest has trailing data.");
        return false;
    }

    if (!manifest->hasSchemaVersion || !text_equals(manifest->schemaVersion, kCaBundleManifestSchemaVersion)) {
        copy_text(error, errorSize, "CA bundle manifest schema_version is missing or unsupported.");
        return false;
    }
    if (!manifest->hasBundleType || manifest->bundleType[0] == '\0') {
        copy_text(error, errorSize, "CA bundle manifest bundle_type is missing.");
        return false;
    }
    if (!manifest->hasSha256 || !normalize_sha256_hex_in_place(manifest->sha256)) {
        copy_text(error, errorSize, "CA bundle manifest sha256 must be a 64-character lowercase hex digest.");
        return false;
    }
    if (!manifest->hasRootCount) {
        copy_text(error, errorSize, "CA bundle manifest root_count is missing.");
        return false;
    }
    if (!manifest->hasPemBytes) {
        copy_text(error, errorSize, "CA bundle manifest pem_bytes is missing.");
        return false;
    }
    if (!manifest->hasProductionReady) {
        copy_text(error, errorSize, "CA bundle manifest production_ready is missing.");
        return false;
    }
    if (!manifest->hasTestOnly) {
        copy_text(error, errorSize, "CA bundle manifest test_only is missing.");
        return false;
    }

    return true;
}

struct ParsedTrustProfile {
    bool hasSchemaVersion = false;
    bool hasProfileId = false;
    bool hasProfileVersion = false;
    bool hasBundleIdentity = false;
    bool hasBundleSha256 = false;
    bool hasSourceChecksumSha256 = false;
    bool hasSourceProvenance = false;
    bool hasSourceDate = false;
    bool hasTrustPurpose = false;
    bool hasSupportedRestrictions = false;
    bool hasUnsupportedRestrictions = false;
    bool hasRequiredCapabilities = false;
    bool hasTrustPolicyVersion = false;
    bool hasClockAssurance = false;
    bool hasRevocationPolicy = false;
    bool hasApprovalState = false;
    bool hasAuthorizationEvidence = false;
    bool hasApprovalAuthenticated = false;
    bool hasProfileClass = false;
    bool hasNavhttps24CandidateQualificationManifestSha256 = false;
    uint32_t supportedRestrictionMask = 0;
    uint32_t unsupportedRestrictionMask = 0;
    uint32_t requiredCapabilityMask = 0;
    size_t supportedRestrictionCount = 0;
    size_t unsupportedRestrictionCount = 0;
    size_t requiredCapabilityCount = 0;
    bool unknownSupportedRestriction = false;
    bool unknownUnsupportedRestriction = false;
    bool unknownRequiredCapability = false;
    char schemaVersion[64] = {};
    char profileId[96] = {};
    char bundleIdentity[128] = {};
    char bundleSha256[65] = {};
    char sourceChecksumSha256[65] = {};
    char sourceProvenance[160] = {};
    char sourceDate[32] = {};
    char trustPurpose[48] = {};
    char clockAssurance[80] = {};
    char revocationPolicy[128] = {};
    char approvalState[32] = {};
    char authorizationEvidence[96] = {};
    char profileClass[32] = {};
    char navhttps24CandidateQualificationManifestSha256[65] = {};
    uint64_t profileVersion = 0;
    uint64_t trustPolicyVersion = 0;
    bool approvalAuthenticated = false;
};

bool parse_trust_profile_json(const uint8_t* bytes,
                              size_t byteCount,
                              ParsedTrustProfile* profile,
                              char* error,
                              size_t errorSize)
{
    if (!bytes || !profile || !error || errorSize == 0) return false;
    error[0] = '\0';
    const char* cursor = reinterpret_cast<const char*>(bytes);
    const char* end = cursor + byteCount;
    json_skip_whitespace(cursor, end);
    if (cursor >= end || *cursor != '{') {
        copy_text(error, errorSize, "Trust profile is not a JSON object.");
        return false;
    }
    ++cursor;
    json_skip_whitespace(cursor, end);
    while (cursor < end && *cursor != '}') {
        char key[64];
        if (!json_parse_string(cursor, end, key, sizeof(key))) {
            copy_text(error, errorSize, "Trust profile has an invalid property name.");
            return false;
        }
        json_skip_whitespace(cursor, end);
        if (cursor >= end || *cursor != ':') {
            copy_text(error, errorSize, "Trust profile is missing ':' after a property name.");
            return false;
        }
        ++cursor;
        json_skip_whitespace(cursor, end);
        if (text_equals(key, "schema_version")) {
            profile->hasSchemaVersion = json_parse_string(cursor, end, profile->schemaVersion, sizeof(profile->schemaVersion));
        } else if (text_equals(key, "profile_id")) {
            profile->hasProfileId = json_parse_string(cursor, end, profile->profileId, sizeof(profile->profileId));
        } else if (text_equals(key, "profile_version")) {
            profile->hasProfileVersion = json_parse_unsigned(cursor, end, &profile->profileVersion);
        } else if (text_equals(key, "bundle_identity")) {
            profile->hasBundleIdentity = json_parse_string(cursor, end, profile->bundleIdentity, sizeof(profile->bundleIdentity));
        } else if (text_equals(key, "bundle_sha256")) {
            profile->hasBundleSha256 = json_parse_string(cursor, end, profile->bundleSha256, sizeof(profile->bundleSha256));
        } else if (text_equals(key, "source_checksum_sha256")) {
            profile->hasSourceChecksumSha256 = json_parse_string(cursor, end, profile->sourceChecksumSha256, sizeof(profile->sourceChecksumSha256));
        } else if (text_equals(key, "source_provenance")) {
            profile->hasSourceProvenance = json_parse_string(cursor, end, profile->sourceProvenance, sizeof(profile->sourceProvenance));
        } else if (text_equals(key, "source_date")) {
            profile->hasSourceDate = json_parse_string(cursor, end, profile->sourceDate, sizeof(profile->sourceDate));
        } else if (text_equals(key, "trust_purpose")) {
            profile->hasTrustPurpose = json_parse_string(cursor, end, profile->trustPurpose, sizeof(profile->trustPurpose));
        } else if (text_equals(key, "supported_restrictions")) {
            profile->hasSupportedRestrictions = json_parse_known_string_array(cursor, end,
                kTrustProfileSupportedRestrictionValues,
                sizeof(kTrustProfileSupportedRestrictionValues) / sizeof(kTrustProfileSupportedRestrictionValues[0]),
                &profile->supportedRestrictionMask, &profile->supportedRestrictionCount,
                &profile->unknownSupportedRestriction);
        } else if (text_equals(key, "unsupported_restrictions")) {
            profile->hasUnsupportedRestrictions = json_parse_known_string_array(cursor, end,
                kTrustProfileUnsupportedRestrictionValues,
                sizeof(kTrustProfileUnsupportedRestrictionValues) / sizeof(kTrustProfileUnsupportedRestrictionValues[0]),
                &profile->unsupportedRestrictionMask, &profile->unsupportedRestrictionCount,
                &profile->unknownUnsupportedRestriction);
        } else if (text_equals(key, "required_verifier_capabilities")) {
            profile->hasRequiredCapabilities = json_parse_known_string_array(cursor, end,
                kTrustProfileRequiredCapabilityValues,
                sizeof(kTrustProfileRequiredCapabilityValues) / sizeof(kTrustProfileRequiredCapabilityValues[0]),
                &profile->requiredCapabilityMask, &profile->requiredCapabilityCount,
                &profile->unknownRequiredCapability);
        } else if (text_equals(key, "trust_policy_version")) {
            profile->hasTrustPolicyVersion = json_parse_unsigned(cursor, end, &profile->trustPolicyVersion);
        } else if (text_equals(key, "clock_assurance")) {
            profile->hasClockAssurance = json_parse_string(cursor, end, profile->clockAssurance, sizeof(profile->clockAssurance));
        } else if (text_equals(key, "revocation_policy")) {
            profile->hasRevocationPolicy = json_parse_string(cursor, end, profile->revocationPolicy, sizeof(profile->revocationPolicy));
        } else if (text_equals(key, "approval_state")) {
            profile->hasApprovalState = json_parse_string(cursor, end, profile->approvalState, sizeof(profile->approvalState));
        } else if (text_equals(key, "authorization_evidence")) {
            profile->hasAuthorizationEvidence = json_parse_string(cursor, end, profile->authorizationEvidence, sizeof(profile->authorizationEvidence));
        } else if (text_equals(key, "approval_authenticated")) {
            profile->hasApprovalAuthenticated = json_parse_yes_no_or_bool(cursor, end, &profile->approvalAuthenticated);
        } else if (text_equals(key, "profile_class")) {
            profile->hasProfileClass = json_parse_string(cursor, end, profile->profileClass, sizeof(profile->profileClass));
        } else if (text_equals(key, "navhttps24_candidate_qualification_manifest_sha256")) {
            profile->hasNavhttps24CandidateQualificationManifestSha256 = json_parse_string(
                cursor, end, profile->navhttps24CandidateQualificationManifestSha256,
                sizeof(profile->navhttps24CandidateQualificationManifestSha256));
        } else if (!json_skip_value(cursor, end, 0)) {
            copy_text(error, errorSize, "Trust profile contains an unsupported JSON value.");
            return false;
        }
        if ((text_equals(key, "schema_version") && !profile->hasSchemaVersion) ||
            (text_equals(key, "profile_id") && !profile->hasProfileId) ||
            (text_equals(key, "profile_version") && !profile->hasProfileVersion) ||
            (text_equals(key, "bundle_identity") && !profile->hasBundleIdentity) ||
            (text_equals(key, "bundle_sha256") && !profile->hasBundleSha256) ||
            (text_equals(key, "source_checksum_sha256") && !profile->hasSourceChecksumSha256) ||
            (text_equals(key, "source_provenance") && !profile->hasSourceProvenance) ||
            (text_equals(key, "source_date") && !profile->hasSourceDate) ||
            (text_equals(key, "trust_purpose") && !profile->hasTrustPurpose) ||
            (text_equals(key, "supported_restrictions") && !profile->hasSupportedRestrictions) ||
            (text_equals(key, "unsupported_restrictions") && !profile->hasUnsupportedRestrictions) ||
            (text_equals(key, "required_verifier_capabilities") && !profile->hasRequiredCapabilities) ||
            (text_equals(key, "trust_policy_version") && !profile->hasTrustPolicyVersion) ||
            (text_equals(key, "clock_assurance") && !profile->hasClockAssurance) ||
            (text_equals(key, "revocation_policy") && !profile->hasRevocationPolicy) ||
            (text_equals(key, "approval_state") && !profile->hasApprovalState) ||
            (text_equals(key, "authorization_evidence") && !profile->hasAuthorizationEvidence) ||
            (text_equals(key, "approval_authenticated") && !profile->hasApprovalAuthenticated) ||
            (text_equals(key, "profile_class") && !profile->hasProfileClass) ||
            (text_equals(key, "navhttps24_candidate_qualification_manifest_sha256") &&
                (!profile->hasNavhttps24CandidateQualificationManifestSha256 ||
                 !normalize_sha256_hex_in_place(profile->navhttps24CandidateQualificationManifestSha256)))) {
            copy_text(error, errorSize, "Trust profile contains a malformed required field.");
            return false;
        }
        json_skip_whitespace(cursor, end);
        if (cursor >= end) {
            copy_text(error, errorSize, "Trust profile ended unexpectedly.");
            return false;
        }
        if (*cursor == ',') {
            ++cursor;
            json_skip_whitespace(cursor, end);
            continue;
        }
        if (*cursor != '}') {
            copy_text(error, errorSize, "Trust profile is missing ',' or '}'.");
            return false;
        }
    }
    if (cursor >= end || *cursor != '}') {
        copy_text(error, errorSize, "Trust profile is missing its closing '}'.");
        return false;
    }
    ++cursor;
    json_skip_whitespace(cursor, end);
    if (cursor != end) {
        copy_text(error, errorSize, "Trust profile has trailing data.");
        return false;
    }
    if (!profile->hasSchemaVersion || !text_equals(profile->schemaVersion, kTrustProfileSchemaVersion) ||
        !profile->hasProfileId || !profile->profileId[0] ||
        !profile->hasProfileVersion || profile->profileVersion != 1 ||
        !profile->hasBundleIdentity || !profile->bundleIdentity[0] ||
        !profile->hasBundleSha256 || !normalize_sha256_hex_in_place(profile->bundleSha256) ||
        !profile->hasSourceChecksumSha256 || !normalize_sha256_hex_in_place(profile->sourceChecksumSha256) ||
        !profile->hasSourceProvenance || !profile->sourceProvenance[0] ||
        !profile->hasSourceDate || !profile->sourceDate[0] ||
        !profile->hasTrustPurpose || !text_equals(profile->trustPurpose, "tls-server-auth") ||
        !profile->hasSupportedRestrictions || !profile->hasUnsupportedRestrictions ||
        !profile->hasRequiredCapabilities ||
        !profile->hasTrustPolicyVersion || profile->trustPolicyVersion != 1 ||
        !profile->hasClockAssurance ||
        !(text_equals(profile->clockAssurance, "plausible-allowed-controlled-fixtures-only") ||
          text_equals(profile->clockAssurance, "authenticated-fresh-rollback-protected-required")) ||
        !profile->hasRevocationPolicy || !profile->revocationPolicy[0] ||
        !profile->hasApprovalState || !profile->approvalState[0] ||
        !profile->hasAuthorizationEvidence || !profile->authorizationEvidence[0] ||
        !profile->hasApprovalAuthenticated || !profile->hasProfileClass ||
        !(text_equals(profile->profileClass, "fixture-only") ||
          text_equals(profile->profileClass, "candidate") ||
          text_equals(profile->profileClass, "release-approved"))) {
        copy_text(error, errorSize, "Trust profile is missing required metadata or uses an unsupported profile version/value.");
        return false;
    }
    return true;
}

#if defined(GXOS_BARE_METAL)
bool buffer_contains_token(const uint8_t* buffer, size_t buffer_len, const char* token)
{
    const size_t len = token_length(token);
    if (!buffer || len == 0 || buffer_len < len) return false;

    for (size_t i = 0; i + len <= buffer_len; ++i) {
        size_t matched = 0;
        while (matched < len &&
            buffer[i + matched] == static_cast<uint8_t>(token[matched])) {
            ++matched;
        }
        if (matched == len) return true;
    }
    return false;
}

size_t count_token_occurrences(const uint8_t* buffer, size_t buffer_len, const char* token)
{
    const size_t len = token_length(token);
    if (!buffer || len == 0 || buffer_len < len) return 0;

    size_t count = 0;
    for (size_t i = 0; i + len <= buffer_len; ++i) {
        size_t matched = 0;
        while (matched < len &&
            buffer[i + matched] == static_cast<uint8_t>(token[matched])) {
            ++matched;
        }
        if (matched == len) {
            ++count;
            i += len - 1;
        }
    }
    return count;
}

bool extract_pem_block(const uint8_t* buffer, size_t buffer_len, size_t index, const uint8_t** blockStart, size_t* blockLen)
{
    if (!buffer || !blockStart || !blockLen) return false;
    const char* beginToken = "-----BEGIN CERTIFICATE-----";
    const char* endToken = "-----END CERTIFICATE-----";
    const size_t beginLen = token_length(beginToken);
    const size_t endLen = token_length(endToken);
    size_t seen = 0;
    size_t i = 0;
    while (i + beginLen <= buffer_len) {
            bool beginMatch = true;
            for (size_t k = 0; k < beginLen; ++k) {
                if (buffer[i + k] != static_cast<uint8_t>(beginToken[k])) {
                    beginMatch = false;
                    break;
                }
            }
            if (beginMatch) {
            const size_t start = i;
            const uint8_t* endMatch = nullptr;
            size_t j = i + beginLen;
            while (j + endLen <= buffer_len) {
                bool endMatchFound = true;
                for (size_t k = 0; k < endLen; ++k) {
                    if (buffer[j + k] != static_cast<uint8_t>(endToken[k])) {
                        endMatchFound = false;
                        break;
                    }
                }
                if (endMatchFound) {
                    endMatch = buffer + j + endLen;
                    break;
                }
                ++j;
            }
            if (!endMatch) return false;
            if (seen == index) {
                *blockStart = buffer + start;
                *blockLen = static_cast<size_t>(endMatch - (buffer + start));
                return true;
            }
            ++seen;
            i = static_cast<size_t>(endMatch - buffer);
            continue;
        }
        ++i;
    }
    return false;
}

bool is_clock_ready(GxosClockStatus status)
{
    return status == GxosClockStatus::Plausible || status == GxosClockStatus::Authenticated;
}

bool authenticated_clock_ready()
{
    const GxosClockAssuranceInfo assurance = gxos_wall_clock_assurance();
    return assurance.status == GxosClockStatus::Authenticated &&
        assurance.source != nullptr && assurance.source[0] != '\0' &&
        assurance.intervalKnown && assurance.uncertaintyKnown && assurance.freshnessKnown &&
        !assurance.rollbackSuspected &&
        assurance.intervalStartUnixSeconds <= assurance.estimateUnixSeconds &&
        assurance.estimateUnixSeconds <= assurance.intervalEndUnixSeconds &&
        assurance.monotonicSeconds <= assurance.freshnessDeadlineMonotonicSeconds;
}

const char* detected_mbedtls_version()
{
#if GXOS_TLS_MBEDTLS_VERSION_INCLUDED
#if defined(MBEDTLS_VERSION_STRING_FULL)
    return MBEDTLS_VERSION_STRING_FULL;
#elif defined(MBEDTLS_VERSION_STRING)
    return MBEDTLS_VERSION_STRING;
#else
    return "source-present (version macro unavailable)";
#endif
#elif GXOS_TLS_MBEDTLS_SOURCE_PRESENT
    return "version.h present, but compile-time version import is blocked by missing include paths or split-config prerequisites";
#else
    return "(not imported)";
#endif
}

#if GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
bool parse_single_certificate_from_pem(const uint8_t* buffer,
                                       size_t buffer_len,
                                       size_t index,
                                       char* pemScratch,
                                       size_t pemScratchSize,
                                       int* parseError,
                                       size_t* parsedBytes,
                                       size_t* parsedCertCount)
{
    if (parseError) *parseError = 0;
    if (parsedBytes) *parsedBytes = 0;
    if (parsedCertCount) *parsedCertCount = 0;
    const uint8_t* blockStart = nullptr;
    size_t blockLen = 0;
    if (!extract_pem_block(buffer, buffer_len, index, &blockStart, &blockLen)) {
        if (parseError) *parseError = -1;
        return false;
    }

    if (!pemScratch || blockLen + 1 > pemScratchSize) {
        if (parseError) *parseError = -2;
        return false;
    }

    for (size_t i = 0; i < blockLen; ++i) {
        pemScratch[i] = static_cast<char>(blockStart[i]);
    }
    pemScratch[blockLen] = '\0';

    mbedtls_x509_crt cert{};
    mbedtls_x509_crt_init(&cert);
    const int ret = mbedtls_x509_crt_parse(&cert, reinterpret_cast<const unsigned char*>(pemScratch), blockLen + 1);
    if (ret == 0) {
        if (parsedBytes) *parsedBytes = blockLen;
        if (parsedCertCount) *parsedCertCount = 1;
        mbedtls_x509_crt_free(&cert);
        return true;
    }
    if (parseError) *parseError = ret;
    mbedtls_x509_crt_free(&cert);
    return false;
}
#endif

const char* detected_tf_psa_version()
{
#if GXOS_TLS_TF_PSA_VERSION_INCLUDED
#if defined(TF_PSA_CRYPTO_VERSION_STRING_FULL)
    return TF_PSA_CRYPTO_VERSION_STRING_FULL;
#elif defined(TF_PSA_CRYPTO_VERSION_STRING)
    return TF_PSA_CRYPTO_VERSION_STRING;
#else
    return "source-present (TF-PSA version macro unavailable)";
#endif
#elif GXOS_TLS_MBEDTLS_TF_PSA_BUILD_INFO_PRESENT
    return "build_info.h present, but compile-time TF-PSA version import is blocked by missing split-config prerequisites";
#else
    return "(not imported)";
#endif
}
#endif

constexpr bool kBareMetalCoreCompileHeadersPresent =
    GXOS_TLS_MBEDTLS_PLATFORM_HEADER_PRESENT &&
    GXOS_TLS_MBEDTLS_PLATFORM_UTIL_HEADER_PRESENT &&
    GXOS_TLS_MBEDTLS_CONSTANT_TIME_HEADER_PRESENT &&
    GXOS_TLS_MBEDTLS_PSA_UTIL_HEADER_PRESENT &&
    GXOS_TLS_MBEDTLS_MD_PSA_HEADER_PRESENT &&
    GXOS_TLS_MBEDTLS_CONFIG_CHECKS_PRESENT &&
    GXOS_TLS_MBEDTLS_TF_PSA_CONFIG_CHECKS_PRESENT;

constexpr bool kBareMetalTfPsaDependencyPresent =
    GXOS_TLS_MBEDTLS_TF_PSA_BUILD_INFO_PRESENT &&
    GXOS_TLS_MBEDTLS_TF_PSA_CRYPTO_CONFIG_PRESENT &&
    GXOS_TLS_MBEDTLS_TF_PSA_CORE_PRESENT &&
    GXOS_TLS_MBEDTLS_TF_PSA_WRAPPERS_PRESENT;

constexpr bool kBareMetalSourceReadyForCompile =
    GXOS_TLS_MBEDTLS_SOURCE_PRESENT &&
    kBareMetalCoreCompileHeadersPresent &&
    kBareMetalTfPsaDependencyPresent &&
    GXOS_TLS_MBEDTLS_CONFIG_PRESENT &&
    GXOS_TLS_MBEDTLS_CRYPTO_CONFIG_PRESENT;

GxosTlsMbedTlsImportInfo make_mbedtls_import_info()
{
#if defined(GXOS_BARE_METAL)
    if (!GXOS_TLS_MBEDTLS_SOURCE_PRESENT &&
        !GXOS_TLS_MBEDTLS_CONFIG_PRESENT &&
        !GXOS_TLS_MBEDTLS_CRYPTO_CONFIG_PRESENT) {
        return {
            false,
            false,
            false,
            false,
            false,
            kBareMetalMbedTlsImportPath,
            kBareMetalConfigPath,
            kBareMetalCryptoConfigPath,
            kBareMetalTfPsaPath,
            kBareMetalBuildPlanPath,
            kBareMetalMbedTlsExpectedVersion,
            "(not imported)",
            "(not imported)",
            kBareMetalPlannedSourceCount,
            kBareMetalPlannedSubset,
            "Official Mbed TLS source and the guideXOS 4.x config pair are both missing."
        };
    }
    if (!GXOS_TLS_MBEDTLS_SOURCE_PRESENT) {
        return {
            false,
            false,
            true,
            GXOS_TLS_MBEDTLS_CRYPTO_CONFIG_PRESENT,
            false,
            kBareMetalMbedTlsImportPath,
            kBareMetalConfigPath,
            kBareMetalCryptoConfigPath,
            kBareMetalTfPsaPath,
            kBareMetalBuildPlanPath,
            kBareMetalMbedTlsExpectedVersion,
            "(not imported)",
            "(not imported)",
            kBareMetalPlannedSourceCount,
            kBareMetalPlannedSubset,
            "guideXOS 4.x config scaffolding is present, but the official Mbed TLS 4.x source tree has not been imported yet."
        };
    }
    if (!GXOS_TLS_MBEDTLS_CONFIG_PRESENT || !GXOS_TLS_MBEDTLS_CRYPTO_CONFIG_PRESENT) {
        return {
            true,
            false,
            GXOS_TLS_MBEDTLS_CONFIG_PRESENT,
            GXOS_TLS_MBEDTLS_CRYPTO_CONFIG_PRESENT,
            kBareMetalTfPsaDependencyPresent,
            kBareMetalMbedTlsImportPath,
            kBareMetalConfigPath,
            kBareMetalCryptoConfigPath,
            kBareMetalTfPsaPath,
            kBareMetalBuildPlanPath,
            kBareMetalMbedTlsExpectedVersion,
            detected_mbedtls_version(),
            detected_tf_psa_version(),
            kBareMetalPlannedSourceCount,
            kBareMetalPlannedSubset,
            "Official Mbed TLS 4.x headers were found, but the guideXOS split config pair is incomplete."
        };
    }
    if (!kBareMetalCoreCompileHeadersPresent || !kBareMetalTfPsaDependencyPresent) {
        return {
            true,
            false,
            true,
            true,
            kBareMetalTfPsaDependencyPresent,
            kBareMetalMbedTlsImportPath,
            kBareMetalConfigPath,
            kBareMetalCryptoConfigPath,
            kBareMetalTfPsaPath,
            kBareMetalBuildPlanPath,
            kBareMetalMbedTlsExpectedVersion,
            detected_mbedtls_version(),
            detected_tf_psa_version(),
            kBareMetalPlannedSourceCount,
            kBareMetalPlannedSubset,
            "Mbed TLS 4.x source import is incomplete for the freestanding runtime-linked subset: required helper headers, generated config-check headers, or TF-PSA-Crypto support files are missing."
        };
    }
    return {
        true,
        true,
        true,
        true,
        true,
        kBareMetalMbedTlsImportPath,
        kBareMetalConfigPath,
        kBareMetalCryptoConfigPath,
        kBareMetalTfPsaPath,
        kBareMetalBuildPlanPath,
        kBareMetalMbedTlsExpectedVersion,
        detected_mbedtls_version(),
        detected_tf_psa_version(),
        kBareMetalPlannedSourceCount,
        kBareMetalPlannedSubset,
        "Official Mbed TLS 4.1.0 source, generated runtime helpers, and the guideXOS split config are present; the freestanding runtime-linked subset can build while general Navigator https:// remains gated."
    };
#else
    return {
        false,
        false,
        false,
        false,
        false,
        "(not applicable in hosted Schannel mode)",
        "(not applicable in hosted Schannel mode)",
        "(not applicable in hosted Schannel mode)",
        "(not applicable in hosted Schannel mode)",
        "(not applicable in hosted Schannel mode)",
        "(not applicable in hosted Schannel mode)",
        "Schannel hosted",
        "(not applicable in hosted Schannel mode)",
        0,
        "Hosted Navigator does not compile the bare-metal Mbed TLS subset.",
        "Hosted Navigator uses Schannel; Mbed TLS import scaffolding is bare-metal only."
    };
#endif
}

void copy_text(char* dst, size_t dst_size, const char* src)
{
    if (!dst || dst_size == 0) return;
    if (!src) src = "";

    size_t i = 0;
    while (i + 1 < dst_size && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

void zero_local_handshake_result(GxosTlsLocalHandshakeResult* result)
{
    if (!result) return;
    result->attempted = false;
    result->tcpConnected = false;
    result->handshakeSuccess = false;
    result->certificateValidationSuccess = false;
    result->hostnameValidationSuccess = false;
    result->requestWriteSuccess = false;
    result->responseReadSuccess = false;
    result->parserAcceptedResponse = false;
    result->usedSniHostname = false;
    result->requestBytesWritten = 0;
    result->responseBytesRead = 0;
    result->tlsBioSendCalls = 0;
    result->tlsBioRecvCalls = 0;
    result->tlsBioBytesSent = 0;
    result->tlsBioBytesReceived = 0;
    result->tlsBioLastSendResult = 0;
    result->tlsBioLastRecvResult = 0;
    result->tlsReadCalls = 0;
    result->tlsReadWantReadCount = 0;
    result->tlsReadWantWriteCount = 0;
    result->tlsReadCloseNotifyCount = 0;
    result->tlsReadEofCount = 0;
    result->tlsReadFatalErrorCount = 0;
    result->tlsReadProgressEvents = 0;
    result->tlsReadLastResult = 0;
    result->tlsResponseReadElapsedMs = 0;
    result->tlsHandshakeElapsedMs = 0;
    result->verifyFlags = 0;
    result->transportError = 0;
    result->mbedtlsError = 0;
    result->mbedtlsState = 0;
    result->transportStatus = gxos::web::HttpByteStreamTlsStatus::NotStarted;
    result->allocatorStatus = GxosTlsHookStatus::Pending;
    result->rngCallbackStatus = GxosTlsHookStatus::Pending;
    result->timeCallbackStatus = GxosTlsHookStatus::Pending;
    result->psaInitStatus = GxosTlsHookStatus::Pending;
    result->caChainReady = false;
    result->caChainCertCount = 0;
    result->timeAssuranceRequired = false;
    result->timeAssuranceAccepted = false;
    result->timeAssuranceFailed = false;
    result->revocationRequired = false;
    result->revocationStatus = GxosRevocationStatus::NotRequired;
    result->revocationEvidenceCount = 0;
    result->revocationReason[0] = '\0';
    result->sslConfigDefaultsStatus = 0;
    result->sslSetupStatus = 0;
    result->sslHostnameStatus = 0;
    result->sslBioStatus = 0;
    result->sslAuthmode = 0;
    result->sslEndpointMode = 0;
    result->sslTransportMode = 0;
    result->tlsSetupStep[0] = '\0';
    result->tlsSetupErrorCode = 0;
    result->tlsSetupErrorName[0] = '\0';
    result->tlsHandshakeErrorName[0] = '\0';
    result->tlsSuiteContractCount = 0;
    result->tlsSuiteContractRealCount = 0;
    result->tlsSuiteContractInstalled = false;
    result->tlsClientHelloSent = false;
    result->tlsClientHelloRealSuiteCount = 0;
    result->tlsClientHelloScsvOnly = false;
    result->tlsClientHelloCanonicalSuiteOffered = false;
    result->tlsSuiteContractNames[0] = '\0';
    result->tlsContractFailureClass[0] = '\0';
    result->sniHost[0] = '\0';
    result->stage[0] = '\0';
    result->protocol[0] = '\0';
    result->cipherSuite[0] = '\0';
    result->error[0] = '\0';
}

#if defined(GXOS_BARE_METAL)

struct BareMetalTlsRuntimeState {
    bool hooksAttempted = false;
    bool allocatorInitialized = false;
    bool psaInitAttempted = false;
    bool psaInitialized = false;
    bool psaCallbackMarkerEmitted = false;
    bool caChainInitialized = false;
    bool crlChainInitialized = false;
    bool crlLoadAttempted = false;
    bool crlChainReady = false;
    bool allocatorExhausted = false;
    size_t crlCount = 0;
    GxosRevocationStatus crlLoadStatus = GxosRevocationStatus::Unavailable;
    char crlLoadReason[96] = "No NAVHTTPS26 CRL bundle has been loaded.";
    GxosTlsHookStatus allocatorStatus = GxosTlsHookStatus::Pending;
    GxosTlsHookStatus rngStatus = GxosTlsHookStatus::Pending;
    GxosTlsHookStatus timeStatus = GxosTlsHookStatus::Pending;
    GxosTlsHookStatus psaStatus = GxosTlsHookStatus::Pending;
    char allocatorDetail[160] = "Allocator hook has not been attempted yet.";
    char rngDetail[160] = "RNG callback has not been evaluated yet.";
    char timeDetail[160] = "Time callback has not been evaluated yet.";
    char psaDetail[160] = "psa_crypto_init() is deferred until CA parsing starts.";
    uint8_t arena[kGxosTlsArenaCapacityBytes] = {};
    uint8_t bytes[kGxosMaxCaStoreBytes + 1] = {};
    uint8_t crlBytes[kGxosMaxNavhttps26CrlBundleBytes + 1] = {};
    char pemScratch[8193] = {};
#if GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
    mbedtls_x509_crt caChain;
#if defined(MBEDTLS_X509_CRL_PARSE_C)
    mbedtls_x509_crl crlChain;
#endif
#endif
};

struct BareMetalCaStoreState {
    bool attempted = false;
    GxosCaStoreInfo info{
        GxosCaStoreStatus::Missing,
        GxosCaParseStatus::NotAttempted,
        0,
        0,
        0,
        false,
        kBareMetalCaBundlePath,
        "Root CA bundle has not been checked yet.",
        {
            GxosCaManifestStatus::Missing,
            nullptr,
            0,
            false,
            nullptr,
            nullptr,
            nullptr,
            nullptr,
            nullptr,
            0,
            0,
            false,
            false,
            false,
            "CA bundle manifest has not been checked yet."
        }
    };
    char manifestPath[96] = {};
    char manifestSchemaVersion[64] = {};
    char manifestBundleType[64] = {};
    char manifestRotationId[96] = {};
    char manifestSha256[65] = {};
    char computedSha256[65] = {};
    char manifestError[160] = {};
    uint8_t manifestBytes[kGxosMaxCaManifestBytes + 1] = {};
    bool trustProfileAttempted = false;
    bool trustProfilePresent = false;
    bool trustProfileValid = false;
    bool trustProfileBundleHashMatch = false;
    bool trustProfileApprovalAuthenticated = false;
    bool trustProfileHasNavhttps24ManifestSha256 = false;
    bool trustProfileNavhttps24RestrictionsExact = false;
    char trustProfileSchemaVersion[64] = {};
    char trustProfileId[96] = {};
    char trustProfileClass[32] = {};
    char trustProfileClockAssurance[80] = {};
    char trustProfileApprovalState[32] = {};
    char trustProfileAuthorizationEvidence[96] = {};
    char trustProfileNavhttps24ManifestSha256[65] = {};
    char trustProfileError[160] = {};
    uint8_t trustProfileBytes[4097] = {};
};

struct BareMetalHttpsPolicyConfigInfo {
    bool explicitSelection = false;
    bool invalid = false;
    GxosValidatedHttpsPolicyState selectedState = GxosValidatedHttpsPolicyState::Disabled;
    bool publicHttpsPilotRequested = false;
    const char* configPath = kBareMetalHttpsPolicyPath;
    const char* configSource = kBareMetalHttpsPolicyDefaultSource;
    const char* error = nullptr;
};

struct BareMetalHttpsPolicyConfigState {
    bool attempted = false;
    BareMetalHttpsPolicyConfigInfo info{};
    char token[64] = {};
    char key[64] = {};
    char value[64] = {};
    char error[160] = {};
};

BareMetalTlsRuntimeState& runtime_state()
{
    static BareMetalTlsRuntimeState state;
    return state;
}

#if defined(GXOS_BARE_METAL) && GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED && \
    defined(MBEDTLS_X509_CRL_PARSE_C)
bool tls_x509_bufs_equal(const mbedtls_x509_buf& left, const mbedtls_x509_buf& right)
{
    if (!left.p || !right.p || left.len == 0 || left.len != right.len) return false;
    for (size_t i = 0; i < left.len; ++i) {
        if (left.p[i] != right.p[i]) return false;
    }
    return true;
}

bool tls_load_navhttps26_crl_bundle(BareMetalTlsRuntimeState& runtime)
{
    if (runtime.crlLoadAttempted) return runtime.crlChainReady;
    runtime.crlLoadAttempted = true;
    runtime.crlChainReady = false;
    runtime.crlCount = 0;
    runtime.crlLoadStatus = GxosRevocationStatus::Unavailable;
    copy_text(runtime.crlLoadReason, sizeof(runtime.crlLoadReason), "NAVHTTPS26 CRL bundle is missing.");

    kernel::vfs::FileInfo info{};
    const kernel::vfs::Status statStatus = kernel::vfs::stat(
        kBareMetalNavhttps26CrlBundlePath, &info);
    if (statStatus == kernel::vfs::VFS_ERR_NOT_FOUND ||
        statStatus == kernel::vfs::VFS_ERR_NOT_MOUNT) {
        return false;
    }
    if (statStatus != kernel::vfs::VFS_OK || info.type != kernel::vfs::FILE_TYPE_REGULAR) {
        runtime.crlLoadStatus = GxosRevocationStatus::Invalid;
        copy_text(runtime.crlLoadReason, sizeof(runtime.crlLoadReason),
            "NAVHTTPS26 CRL bundle path is not a readable regular file.");
        return false;
    }
    if (info.size == 0) {
        runtime.crlLoadStatus = GxosRevocationStatus::Invalid;
        copy_text(runtime.crlLoadReason, sizeof(runtime.crlLoadReason),
            "NAVHTTPS26 CRL bundle is empty.");
        return false;
    }
    if (info.size > kGxosMaxNavhttps26CrlBundleBytes) {
        runtime.crlLoadStatus = GxosRevocationStatus::Invalid;
        copy_text(runtime.crlLoadReason, sizeof(runtime.crlLoadReason),
            "NAVHTTPS26 CRL bundle exceeds the 64 KiB safety cap.");
        return false;
    }

    const int32_t bytesRead = kernel::vfs::read_file(
        kBareMetalNavhttps26CrlBundlePath, runtime.crlBytes,
        static_cast<uint32_t>(kGxosMaxNavhttps26CrlBundleBytes));
    if (bytesRead <= 0 || static_cast<uint64_t>(bytesRead) != info.size) {
        runtime.crlLoadStatus = GxosRevocationStatus::Invalid;
        copy_text(runtime.crlLoadReason, sizeof(runtime.crlLoadReason),
            "NAVHTTPS26 CRL bundle read did not complete successfully.");
        return false;
    }
    const size_t loaded = static_cast<size_t>(bytesRead);
    runtime.crlBytes[loaded] = 0;

    mbedtls_x509_crl parsed;
    mbedtls_x509_crl_init(&parsed);
    const int parseStatus = mbedtls_x509_crl_parse(&parsed, runtime.crlBytes, loaded + 1u);
    if (parseStatus != 0) {
        mbedtls_x509_crl_free(&parsed);
        runtime.crlLoadStatus = GxosRevocationStatus::Invalid;
        copy_text(runtime.crlLoadReason, sizeof(runtime.crlLoadReason),
            "NAVHTTPS26 CRL bundle has malformed DER or PEM data.");
        return false;
    }

    size_t count = 0;
    bool duplicateIssuer = false;
    bool invalidEntry = false;
    bool entryLimitExceeded = false;
    for (mbedtls_x509_crl* crl = &parsed; crl && crl->raw.len != 0; crl = crl->next) {
        if (!crl->raw.p || !crl->issuer_raw.p || crl->issuer_raw.len == 0) {
            duplicateIssuer = true;
            break;
        }
        size_t entryCount = 0;
        for (mbedtls_x509_crl_entry* entry = &crl->entry;
             entry && entry->serial.len != 0; entry = entry->next) {
            if (!entry->serial.p) {
                invalidEntry = true;
                break;
            }
            ++entryCount;
            if (entryCount > kGxosMaxNavhttps26CrlEntries) {
                entryLimitExceeded = true;
                break;
            }
        }
        if (invalidEntry || entryLimitExceeded) break;
        ++count;
        for (mbedtls_x509_crl* prior = &parsed; prior != crl; prior = prior->next) {
            if (tls_x509_bufs_equal(prior->issuer_raw, crl->issuer_raw)) {
                duplicateIssuer = true;
                break;
            }
        }
        if (duplicateIssuer || count > kGxosNavhttps26ExpectedCrlCount) break;
    }
    if (duplicateIssuer || invalidEntry || entryLimitExceeded ||
        count != kGxosNavhttps26ExpectedCrlCount) {
        mbedtls_x509_crl_free(&parsed);
        runtime.crlLoadStatus = duplicateIssuer || invalidEntry || entryLimitExceeded
            ? GxosRevocationStatus::Invalid : GxosRevocationStatus::Unavailable;
        const char* reason = duplicateIssuer
            ? "NAVHTTPS26 CRL bundle has an invalid or duplicate issuer entry."
            : invalidEntry
                ? "NAVHTTPS26 CRL bundle has a malformed revoked-certificate entry."
                : entryLimitExceeded
                    ? "NAVHTTPS26 CRL exceeds the 2,048-entry safety cap."
                    : "NAVHTTPS26 CRL bundle does not contain both required issuer CRLs.";
        copy_text(runtime.crlLoadReason, sizeof(runtime.crlLoadReason), reason);
        return false;
    }

    mbedtls_x509_crl_free(&runtime.crlChain);
    runtime.crlChain = parsed;
    runtime.crlCount = count;
    runtime.crlChainReady = true;
    runtime.crlLoadStatus = GxosRevocationStatus::Unknown;
    copy_text(runtime.crlLoadReason, sizeof(runtime.crlLoadReason),
        "Two CRLs parsed; signature, scope, time, and certificate coverage remain to be verified.");
    return true;
}
#endif

bool tls_public_revocation_time_authority_ready()
{
    /*
     * Navigator has no accepted production authenticated-time and cross-boot
     * rollback proof yet. Fixture leases and the current wall clock do not
     * authorize a public revocation verdict.
     */
    return false;
}

bool is_smoke_only_ca_fixture(const uint8_t* buffer, size_t buffer_len)
{
    return buffer_contains_token(buffer, buffer_len, kBareMetalSmokeFixtureMarker);
}

bool is_public_internet_trust_bundle(const uint8_t* buffer, size_t buffer_len)
{
    return buffer_contains_token(buffer, buffer_len, kBareMetalPublicInternetTrustMarker);
}

BareMetalCaStoreState& ca_store_state()
{
    static BareMetalCaStoreState state;
    return state;
}

BareMetalHttpsPolicyConfigState& https_policy_config_state()
{
    static BareMetalHttpsPolicyConfigState state;
    return state;
}

void reset_ca_manifest_info(BareMetalCaStoreState& state, const char* manifestPath)
{
    state.manifestPath[0] = '\0';
    state.manifestSchemaVersion[0] = '\0';
    state.manifestBundleType[0] = '\0';
    state.manifestRotationId[0] = '\0';
    state.manifestSha256[0] = '\0';
    state.computedSha256[0] = '\0';
    state.manifestError[0] = '\0';
    state.manifestBytes[0] = 0;

    if (manifestPath) {
        copy_text(state.manifestPath, sizeof(state.manifestPath), manifestPath);
    }

    state.info.manifest = {
        GxosCaManifestStatus::Missing,
        state.manifestPath[0] ? state.manifestPath : nullptr,
        0,
        false,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        0,
        0,
        false,
        false,
        false,
        "CA bundle manifest has not been checked yet."
    };
}

void set_ca_manifest_error(BareMetalCaStoreState& state,
                           GxosCaManifestStatus status,
                           bool present,
                           const char* message)
{
    state.info.manifest.status = status;
    state.info.manifest.present = present;
    copy_text(state.manifestError, sizeof(state.manifestError), message);
    state.info.manifest.error = state.manifestError;
}

const char* fallback_path_if_missing(const char* primaryPath,
                                     const char* compatPath,
                                     kernel::vfs::FileInfo* info,
                                     kernel::vfs::Status* statStatus);

bool compute_loaded_ca_bundle_sha256(const uint8_t* bytes,
                                     size_t byteCount,
                                     char* outHex,
                                     size_t outHexSize)
{
#if GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
    if (!bytes || !outHex || outHexSize < 65u) return false;
    uint8_t digest[32] = {};
    size_t digestLength = 0;
    const psa_status_t status = psa_hash_compute(
        PSA_ALG_SHA_256,
        bytes,
        byteCount,
        digest,
        sizeof(digest),
        &digestLength);
    if (status != PSA_SUCCESS || digestLength != sizeof(digest)) {
        outHex[0] = '\0';
        return false;
    }
    bytes_to_lower_hex(digest, sizeof(digest), outHex, outHexSize);
    return true;
#else
    (void)outHex;
    (void)outHexSize;
    return false;
#endif
}

bool load_selected_ca_bundle_manifest(BareMetalCaStoreState& state,
                                      const char* manifestPath,
                                      const char* compatManifestPath)
{
    reset_ca_manifest_info(state, manifestPath);

    if (!manifestPath || !manifestPath[0]) {
        set_ca_manifest_error(state, GxosCaManifestStatus::Missing, false,
            "CA bundle manifest path is unavailable.");
        return false;
    }

    kernel::vfs::FileInfo manifestFileInfo{};
    kernel::vfs::Status manifestStatus = kernel::vfs::VFS_ERR_INVALID;
    const char* manifestReadPath = fallback_path_if_missing(
        manifestPath,
        compatManifestPath,
        &manifestFileInfo,
        &manifestStatus);
    if (manifestStatus == kernel::vfs::VFS_ERR_NOT_FOUND ||
        manifestStatus == kernel::vfs::VFS_ERR_NOT_MOUNT) {
        char buffer[160];
        copy_text(buffer, sizeof(buffer), "CA bundle manifest not found at ");
        size_t used = token_length(buffer);
        if (used + token_length(manifestPath) + 2u < sizeof(buffer)) {
            copy_text(buffer + used, sizeof(buffer) - used, manifestPath);
            used = token_length(buffer);
            copy_text(buffer + used, sizeof(buffer) - used, ".");
        }
        set_ca_manifest_error(state, GxosCaManifestStatus::Missing, false, buffer);
        return false;
    }
    if (manifestStatus != kernel::vfs::VFS_OK) {
        set_ca_manifest_error(state, GxosCaManifestStatus::ReadError, false,
            "CA bundle manifest could not be stat()'d through the VFS.");
        return false;
    }
    if (manifestFileInfo.type != kernel::vfs::FILE_TYPE_REGULAR) {
        set_ca_manifest_error(state, GxosCaManifestStatus::Invalid, true,
            "CA bundle manifest path does not point to a regular file.");
        return false;
    }
    if (manifestFileInfo.size == 0) {
        set_ca_manifest_error(state, GxosCaManifestStatus::Invalid, true,
            "CA bundle manifest is empty.");
        return false;
    }
    if (manifestFileInfo.size > static_cast<uint64_t>(kGxosMaxCaManifestBytes)) {
        set_ca_manifest_error(state, GxosCaManifestStatus::TooLarge, true,
            "CA bundle manifest exceeds the 16 KiB safety cap.");
        return false;
    }

    const int32_t manifestBytesRead = kernel::vfs::read_file(
        manifestReadPath,
        state.manifestBytes,
        static_cast<uint32_t>(kGxosMaxCaManifestBytes));
    if (manifestBytesRead < 0 || static_cast<uint64_t>(manifestBytesRead) != manifestFileInfo.size) {
        set_ca_manifest_error(state, GxosCaManifestStatus::ReadError, true,
            "CA bundle manifest read did not complete successfully.");
        return false;
    }

    const size_t manifestLoaded = static_cast<size_t>(manifestBytesRead);
    state.manifestBytes[manifestLoaded] = 0;
    state.info.manifest.status = GxosCaManifestStatus::Loaded;
    state.info.manifest.bytesLoaded = manifestLoaded;
    state.info.manifest.present = true;

    ParsedCaBundleManifest parsed{};
    if (!parse_ca_bundle_manifest_json(state.manifestBytes,
            manifestLoaded,
            &parsed,
            state.manifestError,
            sizeof(state.manifestError))) {
        state.info.manifest.status = GxosCaManifestStatus::Invalid;
        state.info.manifest.error = state.manifestError;
        return false;
    }

    copy_text(state.manifestSchemaVersion, sizeof(state.manifestSchemaVersion), parsed.schemaVersion);
    copy_text(state.manifestBundleType, sizeof(state.manifestBundleType), parsed.bundleType);
    copy_text(state.manifestRotationId, sizeof(state.manifestRotationId), parsed.rotationId);
    copy_text(state.manifestSha256, sizeof(state.manifestSha256), parsed.sha256);

    state.info.manifest.schemaVersion = state.manifestSchemaVersion;
    state.info.manifest.bundleType = state.manifestBundleType;
    state.info.manifest.rotationId = state.manifestRotationId[0] ? state.manifestRotationId : nullptr;
    state.info.manifest.manifestSha256 = state.manifestSha256;
    state.info.manifest.rootCount = static_cast<size_t>(parsed.rootCount);
    state.info.manifest.pemBytes = static_cast<size_t>(parsed.pemBytes);
    state.info.manifest.productionReady = parsed.productionReady;
    state.info.manifest.testOnly = parsed.testOnly;
    state.info.manifest.error = nullptr;
    return true;
}

bool load_selected_ca_bundle_trust_profile(BareMetalCaStoreState& state,
                                           const char* profilePath,
                                           const char* compatProfilePath)
{
    state.trustProfileAttempted = true;
    state.trustProfilePresent = false;
    state.trustProfileValid = false;
    state.trustProfileBundleHashMatch = false;
    state.trustProfileApprovalAuthenticated = false;
    state.trustProfileHasNavhttps24ManifestSha256 = false;
    state.trustProfileNavhttps24RestrictionsExact = false;
    state.trustProfileSchemaVersion[0] = '\0';
    state.trustProfileId[0] = '\0';
    state.trustProfileClass[0] = '\0';
    state.trustProfileClockAssurance[0] = '\0';
    state.trustProfileApprovalState[0] = '\0';
    state.trustProfileAuthorizationEvidence[0] = '\0';
    state.trustProfileNavhttps24ManifestSha256[0] = '\0';
    state.trustProfileError[0] = '\0';

    kernel::vfs::FileInfo info{};
    kernel::vfs::Status statStatus = kernel::vfs::VFS_ERR_INVALID;
    const char* readPath = fallback_path_if_missing(profilePath, compatProfilePath, &info, &statStatus);
    if (statStatus == kernel::vfs::VFS_ERR_NOT_FOUND || statStatus == kernel::vfs::VFS_ERR_NOT_MOUNT) {
        copy_text(state.trustProfileError, sizeof(state.trustProfileError), "Trust profile metadata is missing.");
        return false;
    }
    if (statStatus != kernel::vfs::VFS_OK || info.type != kernel::vfs::FILE_TYPE_REGULAR ||
        info.size == 0 || info.size > 4096u) {
        copy_text(state.trustProfileError, sizeof(state.trustProfileError), "Trust profile metadata is unreadable or exceeds its 4 KiB safety cap.");
        return false;
    }
    const int32_t bytesRead = kernel::vfs::read_file(readPath, state.trustProfileBytes, 4096u);
    if (bytesRead <= 0 || static_cast<uint64_t>(bytesRead) != info.size) {
        copy_text(state.trustProfileError, sizeof(state.trustProfileError), "Trust profile metadata read did not complete successfully.");
        return false;
    }
    state.trustProfilePresent = true;
    state.trustProfileBytes[bytesRead] = 0;
    ParsedTrustProfile parsed{};
    if (!parse_trust_profile_json(state.trustProfileBytes, static_cast<size_t>(bytesRead),
            &parsed, state.trustProfileError, sizeof(state.trustProfileError))) {
        return false;
    }
    copy_text(state.trustProfileSchemaVersion, sizeof(state.trustProfileSchemaVersion), parsed.schemaVersion);
    copy_text(state.trustProfileId, sizeof(state.trustProfileId), parsed.profileId);
    copy_text(state.trustProfileClass, sizeof(state.trustProfileClass), parsed.profileClass);
    copy_text(state.trustProfileClockAssurance, sizeof(state.trustProfileClockAssurance), parsed.clockAssurance);
    copy_text(state.trustProfileApprovalState, sizeof(state.trustProfileApprovalState), parsed.approvalState);
    copy_text(state.trustProfileAuthorizationEvidence, sizeof(state.trustProfileAuthorizationEvidence), parsed.authorizationEvidence);
    state.trustProfileApprovalAuthenticated = parsed.approvalAuthenticated;
    state.trustProfileNavhttps24RestrictionsExact =
        parsed.supportedRestrictionMask == 0x7Fu && parsed.supportedRestrictionCount == 7u &&
        !parsed.unknownSupportedRestriction &&
        parsed.unsupportedRestrictionMask == 0x1Fu && parsed.unsupportedRestrictionCount == 5u &&
        !parsed.unknownUnsupportedRestriction &&
        parsed.requiredCapabilityMask == 0x6Fu && parsed.requiredCapabilityCount == 6u &&
        !parsed.unknownRequiredCapability;
    state.trustProfileHasNavhttps24ManifestSha256 = parsed.hasNavhttps24CandidateQualificationManifestSha256;
    if (parsed.hasNavhttps24CandidateQualificationManifestSha256) {
        copy_text(state.trustProfileNavhttps24ManifestSha256,
            sizeof(state.trustProfileNavhttps24ManifestSha256),
            parsed.navhttps24CandidateQualificationManifestSha256);
    }
    if (state.info.manifest.status != GxosCaManifestStatus::Loaded ||
        !state.info.manifest.manifestSha256 ||
        !text_equals(parsed.bundleSha256, state.info.manifest.manifestSha256) ||
        !text_equals(parsed.sourceChecksumSha256, parsed.bundleSha256)) {
        copy_text(state.trustProfileError, sizeof(state.trustProfileError), "Trust profile bundle identity does not match the CA manifest hash.");
        return false;
    }
    if (!state.info.manifest.bundleType || !state.info.manifest.bundleType[0] ||
        !state.info.manifest.rotationId || !state.info.manifest.rotationId[0]) {
        copy_text(state.trustProfileError, sizeof(state.trustProfileError), "CA manifest is missing the bundle identity required by the trust profile.");
        return false;
    }
    char expectedIdentity[192];
    copy_text(expectedIdentity, sizeof(expectedIdentity), state.info.manifest.bundleType);
    size_t used = token_length(expectedIdentity);
    if (used + 1u < sizeof(expectedIdentity)) expectedIdentity[used++] = ':';
    copy_text(expectedIdentity + used, sizeof(expectedIdentity) - used, state.info.manifest.rotationId);
    if (!text_equals(parsed.bundleIdentity, expectedIdentity)) {
        copy_text(state.trustProfileError, sizeof(state.trustProfileError), "Trust profile bundle identity does not match the CA manifest identity.");
        return false;
    }
    state.trustProfileBundleHashMatch = true;
    state.trustProfileValid = true;
    state.trustProfileError[0] = '\0';
    return true;
}

const char* trust_profile_blocker(const BareMetalCaStoreState& state, const char* requiredClass)
{
    if (!state.trustProfilePresent || !state.trustProfileValid) {
        return state.trustProfileError[0] ? state.trustProfileError : "Trust profile metadata is missing or invalid.";
    }
    if (requiredClass && !text_equals(state.trustProfileClass, requiredClass)) {
        return "Trust profile class does not match the selected HTTPS policy.";
    }
    if (requiredClass && text_equals(requiredClass, "fixture-only") &&
        !text_equals(state.trustProfileClockAssurance, "plausible-allowed-controlled-fixtures-only")) {
        return "Fixture trust profile does not explicitly limit plausible time to controlled fixtures.";
    }
    if (text_equals(state.trustProfileClockAssurance,
            "authenticated-fresh-rollback-protected-required") && !authenticated_clock_ready()) {
        const GxosClockAssuranceInfo assurance = gxos_wall_clock_assurance();
        if (assurance.status == GxosClockStatus::RollbackSuspected) {
            return "Trust profile requires authenticated time, and clock rollback is suspected.";
        }
        return "Trust profile requires authenticated fresh rollback-protected time; current clock assurance is insufficient.";
    }
    return nullptr;
}

bool hook_ready(GxosTlsHookStatus status)
{
    return status == GxosTlsHookStatus::Ready;
}

#if defined(GXOS_BARE_METAL) && GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
bool ensure_allocator_initialized()
{
    BareMetalTlsRuntimeState& state = runtime_state();
    if (state.allocatorInitialized) {
        state.allocatorStatus = GxosTlsHookStatus::Ready;
        return true;
    }

    mbedtls_memory_buffer_alloc_init(state.arena, sizeof(state.arena));
    mbedtls_platform_set_fprintf(gxos_mbedtls_platform_fprintf_noop);
    mbedtls_platform_set_exit(gxos_mbedtls_platform_exit_noop);
    mbedtls_platform_set_time(gxos_mbedtls_time_callback);
    state.allocatorInitialized = mbedtls_memory_buffer_alloc_verify() == 0;
    if (state.allocatorInitialized) {
        state.allocatorStatus = GxosTlsHookStatus::Ready;
        copy_text(state.allocatorDetail, sizeof(state.allocatorDetail),
            "Bounded Mbed TLS memory_buffer_alloc arena is active for bare-metal TLS prerequisites.");
        return true;
    }

    state.allocatorStatus = GxosTlsHookStatus::Error;
    copy_text(state.allocatorDetail, sizeof(state.allocatorDetail),
        "Bounded Mbed TLS arena initialization failed integrity verification.");
    return false;
}
#endif

#if defined(GXOS_BARE_METAL)
const char* compat_ca_bundle_path_for_policy(GxosValidatedHttpsPolicyState state);
const char* fallback_path_if_missing(const char* primaryPath,
                                     const char* compatPath,
                                     kernel::vfs::FileInfo* info,
                                     kernel::vfs::Status* statStatus);
#endif

#if GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
size_t count_ca_chain(const mbedtls_x509_crt* crt)
{
    size_t count = 0;
    for (const mbedtls_x509_crt* cur = crt; cur != nullptr; cur = cur->next) {
        if (cur->raw.p != nullptr && cur->raw.len != 0) {
            ++count;
        }
    }
    return count;
}
#endif

bool policy_state_supports_user_trust(GxosValidatedHttpsPolicyState state)
{
    return state == GxosValidatedHttpsPolicyState::UserTrustStoreDevMode;
}

GxosValidatedHttpsPolicyState parse_https_policy_token(const char* token, bool* valid)
{
    if (valid) *valid = true;
    if (text_equals_insensitive(token, "disabled")) {
        return GxosValidatedHttpsPolicyState::Disabled;
    }
    if (text_equals_insensitive(token, "local-smoke-only") ||
        text_equals_insensitive(token, "localsmokeonly")) {
        return GxosValidatedHttpsPolicyState::LocalSmokeOnly;
    }
    if (text_equals_insensitive(token, "controlled-qualification") ||
        text_equals_insensitive(token, "controlledqualification")) {
        return GxosValidatedHttpsPolicyState::ControlledQualification;
    }
    if (text_equals_insensitive(token, "user-trust-dev-mode") ||
        text_equals_insensitive(token, "usertruststoredevmode") ||
        text_equals_insensitive(token, "user-trust-store-dev-mode")) {
        return GxosValidatedHttpsPolicyState::UserTrustStoreDevMode;
    }
    if (text_equals_insensitive(token, "public-pilot-candidate") ||
        text_equals_insensitive(token, "publicpilotcandidate")) {
        return GxosValidatedHttpsPolicyState::PublicPilotCandidate;
    }
    if (text_equals_insensitive(token, "production-validated") ||
        text_equals_insensitive(token, "productionvalidated")) {
        return GxosValidatedHttpsPolicyState::ProductionValidated;
    }
    if (valid) *valid = false;
    return GxosValidatedHttpsPolicyState::Disabled;
}

BareMetalHttpsPolicyConfigInfo bare_metal_https_policy_config_info()
{
    BareMetalHttpsPolicyConfigState& state = https_policy_config_state();
    if (state.attempted) {
        return state.info;
    }
    state.attempted = true;
    state.info.configPath = kBareMetalHttpsPolicyPath;
    state.info.configSource = kBareMetalHttpsPolicyDefaultSource;
    state.info.selectedState = GxosValidatedHttpsPolicyState::Disabled;

    kernel::vfs::FileInfo info{};
    kernel::vfs::Status statStatus = kernel::vfs::VFS_ERR_INVALID;
    const char* configReadPath = fallback_path_if_missing(
        kBareMetalHttpsPolicyPath,
        kBareMetalHttpsPolicyCompatPath,
        &info,
        &statStatus);
    if (statStatus == kernel::vfs::VFS_ERR_NOT_FOUND || statStatus == kernel::vfs::VFS_ERR_NOT_MOUNT) {
        return state.info;
    }
    if (statStatus != kernel::vfs::VFS_OK) {
        copy_text(state.error, sizeof(state.error),
            "HTTPS policy config could not be stat()'d; falling back to the default-safe policy.");
        state.info.invalid = true;
        state.info.error = state.error;
        return state.info;
    }
    if (info.type != kernel::vfs::FILE_TYPE_REGULAR || info.size == 0 || info.size > 4096u) {
        copy_text(state.error, sizeof(state.error),
            "HTTPS policy config is missing, empty, or too large; falling back to the default-safe policy.");
        state.info.invalid = true;
        state.info.error = state.error;
        return state.info;
    }

    char buffer[4097];
    const int32_t bytesRead = kernel::vfs::read_file(configReadPath,
        reinterpret_cast<uint8_t*>(buffer), 4096u);
    if (bytesRead <= 0) {
        copy_text(state.error, sizeof(state.error),
            "HTTPS policy config could not be read; falling back to the default-safe policy.");
        state.info.invalid = true;
        state.info.error = state.error;
        return state.info;
    }
    buffer[bytesRead < 4096 ? bytesRead : 4096] = '\0';

    bool sawContent = false;
    bool sawPolicy = false;
    bool sawPublicPilot = false;
    GxosValidatedHttpsPolicyState parsedPolicy = GxosValidatedHttpsPolicyState::Disabled;
    const char* cursor = buffer;
    while (*cursor != '\0') {
        const char* lineStart = cursor;
        while (*cursor != '\0' && *cursor != '\r' && *cursor != '\n') {
            ++cursor;
        }
        const char* lineEnd = cursor;
        if (*cursor == '\r') ++cursor;
        if (*cursor == '\n') ++cursor;

        state.token[0] = '\0';
        copy_trimmed_ascii_span(state.token, sizeof(state.token), lineStart, lineEnd);
        if (state.token[0] == '\0') {
            continue;
        }

        sawContent = true;
        const char* equals = nullptr;
        for (const char* scan = state.token; *scan; ++scan) {
            if (*scan == '=') {
                equals = scan;
                break;
            }
        }

        if (!equals) {
            if (sawPolicy) {
                copy_text(state.error, sizeof(state.error),
                    "HTTPS policy config contains multiple policy tokens; falling back to the default-safe policy.");
                state.info.invalid = true;
                state.info.error = state.error;
                return state.info;
            }
            bool valid = false;
            parsedPolicy = parse_https_policy_token(state.token, &valid);
            if (!valid) {
                copy_text(state.error, sizeof(state.error),
                    "HTTPS policy config is invalid; falling back to the default-safe policy.");
                state.info.invalid = true;
                state.info.error = state.error;
                return state.info;
            }
            sawPolicy = true;
            continue;
        }

        copy_trimmed_ascii_span(state.key, sizeof(state.key), state.token, equals);
        const char* tokenEnd = state.token;
        while (*tokenEnd != '\0') ++tokenEnd;
        copy_trimmed_ascii_span(state.value, sizeof(state.value), equals + 1, tokenEnd);
        if (state.key[0] == '\0' || state.value[0] == '\0') {
            copy_text(state.error, sizeof(state.error),
                "HTTPS policy config contains an empty key/value setting; falling back to the default-safe policy.");
            state.info.invalid = true;
            state.info.error = state.error;
            return state.info;
        }

        if (text_equals_insensitive(state.key, "public-https-pilot") ||
            text_equals_insensitive(state.key, "publichttpspilot")) {
            if (sawPublicPilot) {
                copy_text(state.error, sizeof(state.error),
                    "HTTPS policy config repeats public-https-pilot; falling back to the default-safe policy.");
                state.info.invalid = true;
                state.info.error = state.error;
                return state.info;
            }
            if (text_equals_insensitive(state.value, "enabled")) {
                state.info.publicHttpsPilotRequested = true;
            } else if (text_equals_insensitive(state.value, "disabled")) {
                state.info.publicHttpsPilotRequested = false;
            } else {
                copy_text(state.error, sizeof(state.error),
                    "HTTPS policy config has an invalid public-https-pilot value; falling back to the default-safe policy.");
                state.info.invalid = true;
                state.info.error = state.error;
                return state.info;
            }
            sawPublicPilot = true;
            continue;
        }

        copy_text(state.error, sizeof(state.error),
            "HTTPS policy config contains an unknown setting; falling back to the default-safe policy.");
        state.info.invalid = true;
        state.info.error = state.error;
        return state.info;
    }

    if (!sawContent || !sawPolicy) {
        copy_text(state.error, sizeof(state.error),
            "HTTPS policy config is empty after trimming; falling back to the default-safe policy.");
        state.info.invalid = true;
        state.info.error = state.error;
        return state.info;
    }

    if (state.info.publicHttpsPilotRequested &&
        parsedPolicy != GxosValidatedHttpsPolicyState::ProductionValidated) {
        copy_text(state.error, sizeof(state.error),
            "HTTPS policy config is invalid: public-https-pilot requires ProductionValidated.");
        state.info.invalid = true;
        state.info.error = state.error;
        state.info.publicHttpsPilotRequested = false;
        return state.info;
    }

    state.info.explicitSelection = true;
    state.info.selectedState = parsedPolicy;
    state.info.configSource = kBareMetalHttpsPolicyFileSource;
    state.info.error = nullptr;
    return state.info;
}

const char* selected_ca_bundle_path_for_policy(GxosValidatedHttpsPolicyState state)
{
    return policy_state_supports_user_trust(state)
        ? kBareMetalUserCaBundlePath
        : kBareMetalCaBundlePath;
}

const char* selected_ca_bundle_manifest_path_for_policy(GxosValidatedHttpsPolicyState state)
{
    return policy_state_supports_user_trust(state)
        ? kBareMetalUserCaBundleManifestPath
        : kBareMetalCaBundleManifestPath;
}

const char* selected_trust_profile_path_for_policy(GxosValidatedHttpsPolicyState state)
{
    return policy_state_supports_user_trust(state)
        ? kBareMetalUserTrustProfilePath
        : kBareMetalTrustProfilePath;
}

const char* compat_trust_profile_path_for_policy(GxosValidatedHttpsPolicyState state)
{
    return policy_state_supports_user_trust(state)
        ? kBareMetalUserTrustProfileCompatPath
        : kBareMetalTrustProfileCompatPath;
}

const char* compat_ca_bundle_manifest_path_for_policy(GxosValidatedHttpsPolicyState state)
{
    return policy_state_supports_user_trust(state)
        ? kBareMetalUserCaBundleManifestCompatPath
        : kBareMetalCaBundleManifestCompatPath;
}

const char* compat_ca_bundle_path_for_policy(GxosValidatedHttpsPolicyState state)
{
    return policy_state_supports_user_trust(state)
        ? kBareMetalUserCaBundleCompatPath
        : nullptr;
}

const char* fallback_path_if_missing(const char* primaryPath,
                                     const char* compatPath,
                                     kernel::vfs::FileInfo* info,
                                     kernel::vfs::Status* statStatus)
{
    if (!primaryPath || !info || !statStatus) return primaryPath;

    *statStatus = kernel::vfs::stat(primaryPath, info);
    if ((*statStatus == kernel::vfs::VFS_ERR_NOT_FOUND ||
         *statStatus == kernel::vfs::VFS_ERR_NOT_MOUNT) &&
        compatPath && compatPath[0] != '\0') {
        *statStatus = kernel::vfs::stat(compatPath, info);
        if (*statStatus == kernel::vfs::VFS_OK) {
            return compatPath;
        }
    }
    return primaryPath;
}

#endif

GxosCaStoreParseInfo gxos_ca_store_parse_info()
{
#if defined(GXOS_BARE_METAL)
    gxos_ca_store_load_once();
    const BareMetalCaStoreState& state = ca_store_state();
    GxosCaStoreParseInfo info{};
    info.inputCertificateCount = state.info.pemBlocksDetected;
    info.parsedCertificateCount = state.info.parsedCertificateCount;
    info.skippedCertificateCount = 0;
    info.parseErrorCount = state.info.parseStatus == GxosCaParseStatus::ParseError ? 1 : 0;
    info.firstParseErrorCode = 0;
    info.firstParseErrorIndex = 0;
    info.filteredParse = false;
    info.parseMode = kBareMetalPublicTrustParseMode;
    info.error = state.info.error;

    if (state.info.status == GxosCaStoreStatus::Loaded && state.info.parseStatus == GxosCaParseStatus::Parsed) {
        info.parsedCertificateCount = state.info.parsedCertificateCount;
        info.filteredParse = true;
        info.parseErrorCount = state.info.pemBlocksDetected > state.info.parsedCertificateCount
            ? state.info.pemBlocksDetected - state.info.parsedCertificateCount
            : 0;
        info.skippedCertificateCount = info.parseErrorCount;
        if (info.error == nullptr && info.skippedCertificateCount > 0) {
            info.error = "Public root bundle parsed with filtered certificate fallback diagnostics.";
        }
    }
    return info;
#else
    return {0, 0, 0, 0, 0, 0, false, "n/a", "Hosted Schannel mode does not use bare-metal CA parsing."};
#endif
}

const char* readiness_blocker_for_ca_store(const GxosCaStoreInfo& info)
{
    switch (info.status) {
    case GxosCaStoreStatus::Missing:
        return info.error ? info.error : "Root CA bundle is missing.";
    case GxosCaStoreStatus::TooLarge:
        return info.error ? info.error : "Root CA bundle exceeds the 512 KiB safety cap";
    case GxosCaStoreStatus::ReadError:
        return info.error ? info.error : "Root CA bundle could not be read from the VFS";
    case GxosCaStoreStatus::ParseUnsupported:
        return info.error ? info.error : "Root CA bundle parser is not wired yet";
    case GxosCaStoreStatus::Invalid:
        return info.error ? info.error : "Root CA bundle contents are invalid";
    default:
        break;
    }

    switch (info.parseStatus) {
    case GxosCaParseStatus::SourceMissing:
        return "Mbed TLS source import is incomplete at third_party/mbedtls";
    case GxosCaParseStatus::ConfigMissing:
        return "guideXOS Mbed TLS 4.x tracked config overlay is incomplete under guidexos";
    case GxosCaParseStatus::ParseError:
        return info.error ? info.error : "Root CA bundle could not be parsed";
    default:
        return nullptr;
    }
}

#if defined(GXOS_BARE_METAL)
bool trust_source_is_production_policy_source(GxosTrustStoreSource source)
{
    return source == GxosTrustStoreSource::ProductionPublicProbeTrust ||
        source == GxosTrustStoreSource::ShippedRootCandidate ||
        source == GxosTrustStoreSource::ProductionRootStore;
}

GxosTrustStoreSource trust_store_source_from_ca_info(const GxosCaStoreInfo& info, bool publicProbeBundle)
{
    if (info.status == GxosCaStoreStatus::Missing && info.bytesLoaded == 0 && !info.testOnlyFixture) {
        return GxosTrustStoreSource::None;
    }
    if (info.testOnlyFixture) {
        return GxosTrustStoreSource::SmokeFixtureTrust;
    }
    if (text_equals(info.path, kBareMetalUserCaBundlePath)) {
        return GxosTrustStoreSource::UserProvidedTrustStore;
    }
    if (publicProbeBundle ||
        (info.manifest.status == GxosCaManifestStatus::Loaded &&
            info.manifest.bundleType &&
            text_equals(info.manifest.bundleType, "production-public-probe-merged") &&
            info.manifest.hashMatch)) {
        return GxosTrustStoreSource::ProductionPublicProbeTrust;
    }
    if (info.manifest.bundleType &&
        text_equals(info.manifest.bundleType, kShippedRootCandidateBundleType)) {
        return GxosTrustStoreSource::ShippedRootCandidate;
    }
    return GxosTrustStoreSource::ProductionRootStore;
}

const char* trust_store_source_detail(GxosTrustStoreSource source)
{
    switch (source) {
    case GxosTrustStoreSource::SmokeFixtureTrust: return kSmokeFixtureTrustStoreDetail;
    case GxosTrustStoreSource::UserProvidedTrustStore: return kUserProvidedTrustStoreDetail;
    case GxosTrustStoreSource::ProductionPublicProbeTrust: return kProductionPublicProbeTrustStoreDetail;
    case GxosTrustStoreSource::ShippedRootCandidate: return kShippedRootCandidateTrustStoreDetail;
    case GxosTrustStoreSource::ProductionRootStore: return kProductionRootStoreTrustStoreDetail;
    case GxosTrustStoreSource::WindowsSystemTrustStore: return kHostedTrustStoreDetail;
    case GxosTrustStoreSource::None:
    default:
        return kNoTrustStoreDetail;
    }
}

const char* trust_store_manifest_blocker(const GxosCaStoreInfo& caInfo)
{
    const GxosCaManifestInfo& manifest = caInfo.manifest;
    switch (manifest.status) {
    case GxosCaManifestStatus::Missing:
    case GxosCaManifestStatus::TooLarge:
    case GxosCaManifestStatus::ReadError:
    case GxosCaManifestStatus::Invalid:
        return manifest.error ? manifest.error : "CA bundle manifest is unavailable.";
    case GxosCaManifestStatus::Loaded:
        if (!manifest.hashMatch) {
            return manifest.error ? manifest.error : "CA bundle manifest sha256 does not match the loaded PEM bytes.";
        }
        if (manifest.testOnly) {
            return "CA bundle manifest is marked test_only=yes; broader validated HTTPS remains fail-closed.";
        }
        return nullptr;
    case GxosCaManifestStatus::NotApplicable:
    default:
        return nullptr;
    }
}
#endif

GxosTrustStorePolicyInfo make_trust_store_policy_info()
{
#if defined(GXOS_BARE_METAL)
    const GxosCaStoreInfo caInfo = gxos_ca_store_info();
    const bool publicProbeBundle = is_public_internet_trust_bundle(runtime_state().bytes, caInfo.bytesLoaded);
    const GxosTrustStoreSource source = trust_store_source_from_ca_info(caInfo, publicProbeBundle);

    if (caInfo.status == GxosCaStoreStatus::Missing) {
        return {
            GxosTrustStorePolicyState::ProductionTrustStoreUnavailable,
            GxosTrustStoreSource::None,
            caInfo.path,
            kNoTrustStoreDetail,
            0,
            0,
            false,
            false,
            false,
            caInfo.error ? caInfo.error : "Root CA bundle not found."
        };
    }

    if (caInfo.status == GxosCaStoreStatus::Loaded &&
        caInfo.parseStatus == GxosCaParseStatus::Parsed) {
        const char* manifestBlocker =
            source == GxosTrustStoreSource::SmokeFixtureTrust
                ? nullptr
                : trust_store_manifest_blocker(caInfo);
        const bool publicInternetReady =
            false;
        if (manifestBlocker) {
            return {
                GxosTrustStorePolicyState::TrustStoreMalformed,
                source,
                caInfo.path,
                trust_store_source_detail(source),
                caInfo.bytesLoaded,
                caInfo.parsedCertificateCount,
                caInfo.testOnlyFixture || caInfo.manifest.testOnly,
                false,
                false,
                manifestBlocker
            };
        }
        return {
            GxosTrustStorePolicyState::TrustStoreParsed,
            source,
            caInfo.path,
            trust_store_source_detail(source),
            caInfo.bytesLoaded,
            caInfo.parsedCertificateCount,
            caInfo.testOnlyFixture || caInfo.manifest.testOnly,
            false,
            publicInternetReady,
            caInfo.error
        };
    }

    return {
        GxosTrustStorePolicyState::TrustStoreMalformed,
        source,
        caInfo.path,
        trust_store_source_detail(source),
        caInfo.bytesLoaded,
        caInfo.parsedCertificateCount,
        caInfo.testOnlyFixture || caInfo.manifest.testOnly,
        false,
        false,
        caInfo.error ? caInfo.error : "Trust store is present but not usable."
    };
#else
    return {
        GxosTrustStorePolicyState::TrustStoreParsed,
        GxosTrustStoreSource::WindowsSystemTrustStore,
        kHostedCaBundlePath,
        kHostedTrustStoreDetail,
        0,
        0,
        false,
        true,
        true,
        nullptr
    };
#endif
}

const char* compute_local_smoke_https_blocker()
{
#if defined(GXOS_BARE_METAL)
    const GxosTlsBackendInfo backend = gxos_tls_backend_info();
    if (!gxos_tls_backend_available()) {
        return backend.error ? backend.error : "Controlled local HTTPS prerequisites are not ready yet.";
    }

    const GxosTrustStorePolicyInfo trustPolicy = make_trust_store_policy_info();
    if (trustPolicy.state != GxosTrustStorePolicyState::TrustStoreParsed) {
        return trustPolicy.error ? trustPolicy.error : "Controlled local HTTPS trust store is unavailable.";
    }

    const GxosTlsHostnameValidationInfo hostnameInfo = gxos_tls_hostname_validation_info();
    if (!hostnameInfo.available) {
        return "Controlled local HTTPS hostname validation is not active yet.";
    }

    return nullptr;
#else
    return nullptr;
#endif
}

bool non_smoke_https_prerequisites_ready(const GxosTrustStorePolicyInfo& trustPolicy)
{
#if defined(GXOS_BARE_METAL)
    const GxosTlsHostnameValidationInfo hostnameInfo = gxos_tls_hostname_validation_info();
    return gxos_random_quality() == GxosRandomQuality::Secure &&
        is_clock_ready(gxos_wall_clock_status()) &&
        gxos_tls_backend_available() &&
        trustPolicy.state == GxosTrustStorePolicyState::TrustStoreParsed &&
        hostnameInfo.available;
#else
    (void)trustPolicy;
    return true;
#endif
}

GxosValidatedHttpsPolicyInfo make_validated_https_policy_info()
{
#if defined(GXOS_BARE_METAL)
    const BareMetalHttpsPolicyConfigInfo config = bare_metal_https_policy_config_info();
    const GxosTrustStorePolicyInfo trustPolicy = make_trust_store_policy_info();
    const bool localSmokeReady = compute_local_smoke_https_blocker() == nullptr;
    const bool nonSmokeReady = non_smoke_https_prerequisites_ready(trustPolicy);
    const GxosValidatedHttpsPolicyState reportedSelectedState = config.selectedState;
    GxosValidatedHttpsPolicyState effectiveSelection = config.selectedState;
    if (!config.explicitSelection &&
        trustPolicy.state == GxosTrustStorePolicyState::TrustStoreParsed &&
        trustPolicy.source == GxosTrustStoreSource::SmokeFixtureTrust &&
        localSmokeReady) {
        effectiveSelection = GxosValidatedHttpsPolicyState::LocalSmokeOnly;
    }

    GxosValidatedHttpsPolicyState effectiveState = GxosValidatedHttpsPolicyState::Disabled;
    bool localAllowlistEnabled = false;
    bool validatedNavigationEnabled = false;
    bool broadPublicHttpsEnabled = false;
    const bool publicHttpsPilotRequested = config.publicHttpsPilotRequested;
    bool productionReady = false;
    const char* localAllowReason = localSmokeReady
        ? "Local smoke HTTPS prerequisites are satisfied."
        : compute_local_smoke_https_blocker();
    const char* detail = "Validated bare-metal HTTPS stays fail-closed until an explicit policy and trust-store prerequisites are satisfied.";
    const char* publicHttpsPilotReason = "Public HTTPS pilot is off by default.";
    const char* blocker = trustPolicy.error ? trustPolicy.error : "Trust-store policy is not ready.";
    const char* error = config.error;

    if (effectiveSelection == GxosValidatedHttpsPolicyState::LocalSmokeOnly &&
        trustPolicy.state == GxosTrustStorePolicyState::TrustStoreParsed &&
        trustPolicy.source == GxosTrustStoreSource::SmokeFixtureTrust &&
        localSmokeReady) {
        effectiveState = GxosValidatedHttpsPolicyState::LocalSmokeOnly;
        localAllowlistEnabled = true;
        detail = "Controlled guidexos.test HTTPS is validated through the smoke-only trust fixture; broader bare-metal https:// remains disabled.";
        publicHttpsPilotReason = "Public HTTPS pilot is disabled while the smoke-only trust fixture is active.";
        blocker = kLocalSmokeOnlyPolicyBlocker;
        localAllowReason = "Smoke fixture trust and the controlled local HTTPS allowlist are both active.";
    } else if (effectiveSelection == GxosValidatedHttpsPolicyState::UserTrustStoreDevMode) {
        if (trustPolicy.source != GxosTrustStoreSource::UserProvidedTrustStore) {
            detail = "User/dev HTTPS policy is selected, but the active trust store is not the user bundle path.";
            publicHttpsPilotReason = "Public HTTPS requires authenticated release approval and a policy-reviewed trust profile.";
            blocker = "User/dev HTTPS policy requires /config/certs/ca-bundle.pem.";
        } else if (const char* profileBlocker = trust_profile_blocker(ca_store_state(), "fixture-only")) {
            detail = "User/dev HTTPS policy is selected, but its fixture-only trust profile is missing or invalid.";
            publicHttpsPilotReason = profileBlocker;
            blocker = profileBlocker;
        } else if (!nonSmokeReady) {
            detail = "User/dev HTTPS policy is selected, but bare-metal TLS prerequisites are not yet complete.";
            publicHttpsPilotReason = "Public HTTPS remains disabled until authenticated release approval and complete security prerequisites are available.";
            blocker = trustPolicy.error ? trustPolicy.error : "User/dev HTTPS prerequisites are incomplete.";
        } else {
            effectiveState = GxosValidatedHttpsPolicyState::UserTrustStoreDevMode;
            validatedNavigationEnabled = true;
            detail = "User/dev HTTPS policy is selected, the user CA bundle parsed successfully, and explicit validated fixture HTTPS navigation is enabled with dev-mode trust diagnostics while public HTTPS pilot stays disabled.";
            publicHttpsPilotReason = "Public HTTPS pilot is unavailable in UserTrustStoreDevMode.";
            blocker = nullptr;
        }
    } else if (effectiveSelection == GxosValidatedHttpsPolicyState::ControlledQualification) {
        if (!trust_source_is_production_policy_source(trustPolicy.source)) {
            detail = "Controlled HTTPS qualification requires the isolated /certs trust bundle.";
            publicHttpsPilotReason = "Controlled qualification requires a fixture-only trust profile.";
            blocker = "Controlled qualification requires a non-smoke bundle at /certs/ca-bundle.pem.";
        } else if (const char* profileBlocker = trust_profile_blocker(ca_store_state(), "fixture-only")) {
            detail = "Controlled HTTPS qualification is selected, but its fixture-only trust profile is missing or invalid.";
            publicHttpsPilotReason = profileBlocker;
            blocker = profileBlocker;
        } else if (!nonSmokeReady) {
            detail = "Controlled HTTPS qualification is selected, but its TLS fixture prerequisites are not ready.";
            publicHttpsPilotReason = trustPolicy.error ? trustPolicy.error : "Controlled HTTPS prerequisites are incomplete.";
            blocker = trustPolicy.error ? trustPolicy.error : "Controlled HTTPS prerequisites are incomplete.";
        } else {
            effectiveState = GxosValidatedHttpsPolicyState::ControlledQualification;
            validatedNavigationEnabled = true;
            detail = "Explicit controlled qualification is enabled for .guidexos.test fixture targets only; public origins remain disabled.";
            publicHttpsPilotReason = "Public HTTPS remains disabled until authenticated release approval and security prerequisites are available.";
            blocker = nullptr;
        }
    } else if (effectiveSelection == GxosValidatedHttpsPolicyState::PublicPilotCandidate) {
        detail = "Public pilot candidate is prepared for review but cannot be activated by configuration.";
        const char* profileBlocker = trust_profile_blocker(ca_store_state(), nullptr);
        if (profileBlocker) {
            publicHttpsPilotReason = profileBlocker;
        } else if (!text_equals(ca_store_state().trustProfileClass, "release-approved")) {
            publicHttpsPilotReason = "Trust profile is a review candidate; approval state and production_ready labels do not authorize public HTTPS.";
        } else if (!text_equals(ca_store_state().trustProfileApprovalState, "release-approved") ||
            text_equals(ca_store_state().trustProfileAuthorizationEvidence, "none")) {
            publicHttpsPilotReason = "Release-approved trust profile is missing approval evidence.";
        } else {
            publicHttpsPilotReason = "Trust profile approval is not signature-verified; no release-owner trust anchor is configured.";
        }
        blocker = publicHttpsPilotReason;
    } else if (effectiveSelection == GxosValidatedHttpsPolicyState::ProductionValidated) {
        if (!trust_source_is_production_policy_source(trustPolicy.source)) {
            detail = "Production HTTPS policy is selected, but the active trust store is not a production bundle.";
            publicHttpsPilotReason = "Public HTTPS requires authenticated release approval; a production CA bundle alone is insufficient.";
            blocker = "Production HTTPS policy requires a non-smoke bundle at /certs/ca-bundle.pem.";
        } else if (const char* profileBlocker = trust_profile_blocker(ca_store_state(), nullptr)) {
            detail = "Production HTTPS policy is selected, but its trust profile or required clock assurance is not ready.";
            publicHttpsPilotReason = profileBlocker;
            blocker = profileBlocker;
        } else if (!nonSmokeReady) {
            detail = "Production HTTPS policy is selected, but bare-metal TLS prerequisites are not yet complete.";
            publicHttpsPilotReason = trustPolicy.error ? trustPolicy.error : "Public HTTPS remains disabled until authenticated release approval and security prerequisites are available.";
            blocker = trustPolicy.error ? trustPolicy.error : "Production HTTPS prerequisites are incomplete.";
        } else if (!authenticated_clock_ready()) {
            const GxosClockAssuranceInfo assurance = gxos_wall_clock_assurance();
            detail = "Production HTTPS policy is selected, but the current clock is not authenticated and rollback-protected.";
            publicHttpsPilotReason = assurance.reason ? assurance.reason : "Authenticated fresh time is required for public HTTPS.";
            blocker = "Authenticated fresh rollback-protected time is required for the selected public trust profile.";
        } else {
            detail = "Production HTTPS policy is inert: trust-profile metadata is unsigned and no release-owner trust anchor is configured.";
            publicHttpsPilotReason = "Production trust activation requires signature-verified approval evidence; an unsigned readiness label is insufficient.";
            blocker = publicHttpsPilotReason;
        }
    } else {
        if (trustPolicy.state == GxosTrustStorePolicyState::TrustStoreParsed &&
            trustPolicy.source == GxosTrustStoreSource::UserProvidedTrustStore) {
            detail = "A user CA bundle is parsed, but UserTrustStoreDevMode is not selected.";
            publicHttpsPilotReason = "Public HTTPS requires a signature-verified release-approved trust profile.";
            blocker = "User/dev HTTPS policy is off by default.";
        } else if (trustPolicy.state == GxosTrustStorePolicyState::TrustStoreParsed &&
            trust_source_is_production_policy_source(trustPolicy.source)) {
            detail = "A production CA bundle is parsed, but ProductionValidated is not selected.";
            publicHttpsPilotReason = "Public HTTPS remains disabled until signature-verified release approval and security prerequisites are available.";
            blocker = "Production HTTPS policy is off by default.";
        }
    }

    return {
        effectiveState,
        reportedSelectedState,
        localAllowlistEnabled,
        localSmokeReady,
        validatedNavigationEnabled,
        broadPublicHttpsEnabled,
        publicHttpsPilotRequested,
        productionReady,
        config.configPath,
        config.configSource,
        localAllowReason ? localAllowReason : "(none)",
        detail,
        publicHttpsPilotReason,
        blocker,
        error
    };
#else
    return {
        GxosValidatedHttpsPolicyState::ProductionValidated,
        GxosValidatedHttpsPolicyState::ProductionValidated,
        true,
        true,
        true,
        true,
        true,
        true,
        "(Windows trust store)",
        kHostedHttpsPolicySource,
        "Hosted HTTPS is enabled through Schannel.",
        "Hosted Navigator uses Schannel with the Windows trust store for validated HTTPS.",
        "Hosted public HTTPS is enabled through Schannel.",
        nullptr,
        nullptr
    };
#endif
}

GxosTlsRuntimeHookInfo make_runtime_hook_info()
{
#if defined(GXOS_BARE_METAL)
    const GxosTlsMbedTlsImportInfo importInfo = make_mbedtls_import_info();
    if (!importInfo.sourcePresent) {
        return {
            GxosTlsHookStatus::Unavailable,
            GxosTlsHookStatus::Unavailable,
            GxosTlsHookStatus::Unavailable,
            GxosTlsHookStatus::Unavailable,
            "Allocator hook is unavailable until the vendored Mbed TLS source tree is imported.",
            "RNG callback is unavailable until the vendored Mbed TLS source tree is imported.",
            "Time callback is unavailable until the vendored Mbed TLS source tree is imported.",
            "psa_crypto_init() is unavailable until the vendored Mbed TLS source tree is imported."
        };
    }
    if (!importInfo.sourceReadyForCompile || !importInfo.configPresent || !importInfo.cryptoConfigPresent ||
        !GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED) {
        return {
            GxosTlsHookStatus::Unavailable,
            GxosTlsHookStatus::Unavailable,
            GxosTlsHookStatus::Unavailable,
            GxosTlsHookStatus::Unavailable,
            "Allocator hook is unavailable while the Mbed TLS 4.x runtime-linked subset is incomplete.",
            "RNG callback is unavailable while the Mbed TLS 4.x runtime-linked subset is incomplete.",
            "Time callback is unavailable while the Mbed TLS 4.x runtime-linked subset is incomplete.",
            "psa_crypto_init() is unavailable while the Mbed TLS 4.x runtime-linked subset is incomplete."
        };
    }

    BareMetalTlsRuntimeState& state = runtime_state();
    if (!state.hooksAttempted) {
        state.hooksAttempted = true;
#if GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
        if (!state.caChainInitialized) {
            mbedtls_x509_crt_init(&state.caChain);
            state.caChainInitialized = true;
        }
#if defined(MBEDTLS_X509_CRL_PARSE_C)
        if (!state.crlChainInitialized) {
            mbedtls_x509_crl_init(&state.crlChain);
            state.crlChainInitialized = true;
        }
#endif
        (void)ensure_allocator_initialized();
#endif
    }

    if (!state.allocatorInitialized) {
        state.allocatorStatus = GxosTlsHookStatus::Unavailable;
        if (state.allocatorDetail[0] == '\0') {
            copy_text(state.allocatorDetail, sizeof(state.allocatorDetail),
                "Allocator hook is not active.");
        }
    }

    if (gxos_random_quality() == GxosRandomQuality::Secure) {
        state.rngStatus = GxosTlsHookStatus::Ready;
        copy_text(state.rngDetail, sizeof(state.rngDetail),
            "PSA external RNG callback is wired to the kernel secure-random provider; Secure entropy is required.");
    } else {
        state.rngStatus = GxosTlsHookStatus::Unavailable;
        copy_text(state.rngDetail, sizeof(state.rngDetail),
            "PSA external RNG callback is wired, but the kernel secure-random provider is unavailable.");
    }

    const GxosClockAssuranceInfo clockAssurance = gxos_wall_clock_assurance();
    if (is_clock_ready(clockAssurance.status)) {
        state.timeStatus = GxosTlsHookStatus::Ready;
        copy_text(state.timeDetail, sizeof(state.timeDetail),
            clockAssurance.status == GxosClockStatus::Authenticated
                ? "mbedtls_time() has fresh authenticated time with a bounded interval; public trust still requires its rollback policy."
                : "mbedtls_time() has plausible unauthenticated time for controlled fixtures only; public trust requires fresh Authenticated time.");
    } else {
        state.timeStatus = GxosTlsHookStatus::Unavailable;
        copy_text(state.timeDetail, sizeof(state.timeDetail), clockAssurance.reason
            ? clockAssurance.reason
            : "Wall clock callback is wired, but guideXOS does not have a usable UTC time.");
    }

    return {
        state.allocatorStatus,
        state.rngStatus,
        state.timeStatus,
        state.psaStatus,
        state.allocatorDetail,
        state.rngDetail,
        state.timeDetail,
        state.psaDetail
    };
#else
    return {
        GxosTlsHookStatus::NotApplicable,
        GxosTlsHookStatus::NotApplicable,
        GxosTlsHookStatus::NotApplicable,
        GxosTlsHookStatus::NotApplicable,
        "Hosted Schannel path does not use the bare-metal Mbed TLS allocator hook.",
        "Hosted Schannel path does not use the bare-metal PSA RNG callback.",
        "Hosted Schannel path does not use the bare-metal Mbed TLS time callback.",
        "Hosted Schannel path does not use bare-metal psa_crypto_init()."
    };
#endif
}

#if defined(GXOS_BARE_METAL) && GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
bool ensure_psa_initialized()
{
    BareMetalTlsRuntimeState& state = runtime_state();
    if (!ensure_allocator_initialized()) {
        state.psaStatus = GxosTlsHookStatus::Unavailable;
        copy_text(state.psaDetail, sizeof(state.psaDetail),
            state.allocatorDetail[0] ? state.allocatorDetail : "Allocator hook is unavailable.");
        return false;
    }

    const GxosTlsRuntimeHookInfo hooks = make_runtime_hook_info();
    if (!hook_ready(hooks.allocatorStatus)) {
        state.psaStatus = GxosTlsHookStatus::Unavailable;
        copy_text(state.psaDetail, sizeof(state.psaDetail),
            hooks.allocatorDetail ? hooks.allocatorDetail : "Allocator hook is unavailable.");
        return false;
    }
    if (!hook_ready(hooks.rngCallbackStatus)) {
        state.psaStatus = GxosTlsHookStatus::Unavailable;
        copy_text(state.psaDetail, sizeof(state.psaDetail),
            hooks.rngDetail ? hooks.rngDetail : "RNG callback is unavailable.");
        return false;
    }

    if (!state.psaCallbackMarkerEmitted) {
        state.psaCallbackMarkerEmitted = true;
        kernel::serial::puts("[TLS-PSA] external RNG callback registered; secure entropy status=ready\n");
    }

    if (state.psaInitialized) {
        state.psaStatus = GxosTlsHookStatus::Ready;
        copy_text(state.psaDetail, sizeof(state.psaDetail),
            "psa_crypto_init() completed successfully for CA parsing.");
        return true;
    }

    state.psaInitAttempted = true;
    const psa_status_t status = psa_crypto_init();
    if (status != PSA_SUCCESS) {
        state.psaStatus = GxosTlsHookStatus::Error;
        copy_text(state.psaDetail, sizeof(state.psaDetail),
            "psa_crypto_init() failed, so CA parsing remains disabled.");
        return false;
    }

    state.psaInitialized = true;
    state.psaStatus = GxosTlsHookStatus::Ready;
    kernel::serial::puts("[TLS-PSA] psa_crypto_init status=success\n");
    copy_text(state.psaDetail, sizeof(state.psaDetail),
        "psa_crypto_init() completed successfully for CA parsing.");
    return true;
}
#endif

void tls_set_stage(GxosTlsLocalHandshakeResult* result, const char* stage)
{
    if (!result) return;
    copy_text(result->stage, sizeof(result->stage), stage ? stage : "(none)");
}

void tls_trace_stage(const char* stage);
void tls_set_transport_status(GxosTlsLocalHandshakeResult* result,
                              gxos::web::HttpByteStreamTlsStatus status,
                              const char* errorText = nullptr);

const char* tls_setup_error_name(int code)
{
    switch (code) {
#ifdef MBEDTLS_ERR_SSL_BAD_INPUT_DATA
    case MBEDTLS_ERR_SSL_BAD_INPUT_DATA: return "MBEDTLS_ERR_SSL_BAD_INPUT_DATA";
#endif
#ifdef MBEDTLS_ERR_SSL_ALLOC_FAILED
    case MBEDTLS_ERR_SSL_ALLOC_FAILED: return "MBEDTLS_ERR_SSL_ALLOC_FAILED";
#endif
#ifdef MBEDTLS_ERR_SSL_FEATURE_UNAVAILABLE
    case MBEDTLS_ERR_SSL_FEATURE_UNAVAILABLE: return "MBEDTLS_ERR_SSL_FEATURE_UNAVAILABLE";
#endif
#ifdef MBEDTLS_ERR_SSL_INTERNAL_ERROR
    case MBEDTLS_ERR_SSL_INTERNAL_ERROR: return "MBEDTLS_ERR_SSL_INTERNAL_ERROR";
#endif
#ifdef MBEDTLS_ERR_SSL_WAITING_SERVER_HELLO_RENEGO
    case MBEDTLS_ERR_SSL_WAITING_SERVER_HELLO_RENEGO: return "MBEDTLS_ERR_SSL_WAITING_SERVER_HELLO_RENEGO";
#endif
#ifdef MBEDTLS_ERR_PK_UNKNOWN_NAMED_CURVE
    case MBEDTLS_ERR_PK_UNKNOWN_NAMED_CURVE: return "MBEDTLS_ERR_PK_UNKNOWN_NAMED_CURVE";
#endif
    default: return "MBEDTLS_ERR_UNKNOWN";
    }
}

void tls_set_setup_error(GxosTlsLocalHandshakeResult* result, int code, const char* step)
{
    if (!result) return;
    result->tlsSetupErrorCode = code;
    copy_text(result->tlsSetupStep, sizeof(result->tlsSetupStep), step ? step : "(none)");
    copy_text(result->tlsSetupErrorName, sizeof(result->tlsSetupErrorName), tls_setup_error_name(code));
}

#if defined(GXOS_BARE_METAL) && GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
constexpr uint32_t kGxosTlsSmokeHandshakeTimeoutMs = 5000;
constexpr uint32_t kGxosTlsSmokeIoTimeoutMs = 5000;
constexpr uint32_t kGxosTlsSmokeResponseTransactionTimeoutMs = 30000;

struct GxosTlsSmokeIoContext {
    GxosTlsByteStream stream{};
    GxosTlsLocalHandshakeResult* result = nullptr;
    int lastTransportError = 0;
    bool tracedSend = false;
    bool tracedRecv = false;
    uint32_t sendCalls = 0;
    uint32_t recvCalls = 0;
    size_t bytesSent = 0;
    size_t bytesReceived = 0;
    uint32_t lastProgressTicks = 0;
    int lastSendResult = 0;
    int lastRecvResult = 0;
};

void tls_trace_stage(const char* event)
{
    gxos_tls_smoke_debug_trace(event, static_cast<uint32_t>(kernel::pit::ticks()));
}

void tls_trace_stream_io(const char* event, uint32_t call, int requested, int result)
{
    /* Pack the bounded request/result pair for serial inspection. */
    const uint32_t packed = ((static_cast<uint32_t>(requested) & 0xFFFFu) << 16) |
        (static_cast<uint32_t>(result) & 0xFFFFu);
    gxos_tls_smoke_debug_trace(event, packed);
    gxos_tls_smoke_debug_trace("stream_io_call", call);
}

uint32_t tls_timeout_ticks(uint32_t timeoutMs)
{
    return static_cast<uint32_t>(timeoutMs / 10u + 1u);
}

bool tls_wait_until_ready(GxosTlsByteStream* stream, uint32_t startTicks, uint32_t timeoutTicks)
{
    if (stream && stream->poll) stream->poll(stream->context);
    return (static_cast<uint32_t>(kernel::pit::ticks()) - startTicks) <= timeoutTicks;
}

int gxos_tls_stream_send(void* context, const unsigned char* buffer, size_t length)
{
    GxosTlsSmokeIoContext* io = static_cast<GxosTlsSmokeIoContext*>(context);
    if (!io || !io->stream.write || (buffer == nullptr && length != 0)) return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    ++io->sendCalls;
    if (!io->tracedSend) {
        io->tracedSend = true;
        tls_trace_stage("stream_send");
    }
    int requestLength = static_cast<int>(length > 0x7FFFu ? 0x7FFFu : length);
    if (requestLength <= 0 && length != 0) requestLength = 0x7FFF;
    const int sent = io->stream.write(io->stream.context, buffer, requestLength);
    io->lastSendResult = sent;
    if (sent > 0) io->bytesSent += static_cast<size_t>(sent);
    if (io->result) {
        io->result->tlsBioSendCalls = io->sendCalls;
        io->result->tlsBioBytesSent = io->bytesSent;
        io->result->tlsBioLastSendResult = sent;
    }
    if (io->sendCalls <= 8u) {
        tls_trace_stream_io("stream_send_io", io->sendCalls, requestLength, sent);
    }
    if (sent > 0) return sent;
    if (sent == 0) return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    io->lastTransportError = sent;
    return sent == kernel::tcp::TCP_ERR_WOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

int gxos_tls_stream_recv(void* context, unsigned char* buffer, size_t length)
{
    GxosTlsSmokeIoContext* io = static_cast<GxosTlsSmokeIoContext*>(context);
    if (!io || !io->stream.read || (buffer == nullptr && length != 0)) return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    ++io->recvCalls;
    if (!io->tracedRecv) {
        io->tracedRecv = true;
        tls_trace_stage("stream_recv");
    }
    int requestLength = static_cast<int>(length > 0x7FFFu ? 0x7FFFu : length);
    if (requestLength <= 0 && length != 0) requestLength = 0x7FFF;
    const int received = io->stream.read(io->stream.context, buffer, requestLength);
    io->lastRecvResult = received;
    if (received > 0) io->bytesReceived += static_cast<size_t>(received);
    if (received > 0) io->lastProgressTicks = static_cast<uint32_t>(kernel::pit::ticks());
    if (io->result) {
        io->result->tlsBioRecvCalls = io->recvCalls;
        io->result->tlsBioBytesReceived = io->bytesReceived;
        io->result->tlsBioLastRecvResult = received;
    }
    if (io->recvCalls <= 16u || received > 0) {
        tls_trace_stream_io("stream_recv_io", io->recvCalls, requestLength, received);
    }
    if (received > 0) return received;
    if (received == 0) return MBEDTLS_ERR_SSL_CONN_EOF;
    io->lastTransportError = received;
    return received == kernel::tcp::TCP_ERR_WOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

void tls_copy_runtime_strings(mbedtls_ssl_context* ssl, GxosTlsLocalHandshakeResult* result)
{
    if (!ssl || !result) return;
    copy_text(result->protocol, sizeof(result->protocol), mbedtls_ssl_get_version(ssl));
    copy_text(result->cipherSuite, sizeof(result->cipherSuite), mbedtls_ssl_get_ciphersuite(ssl));
}

struct GxosTlsHttpByteStreamSession {
    GxosTlsByteStream tcpStream{};
    GxosTlsLocalHandshakeResult* result = nullptr;
    GxosTlsSmokeIoContext io{};
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    gxos::clockassurance::TlsTimeEstimateLease timeLease{};
    int64_t tightestNotBeforeUnixSeconds = 0;
    int64_t tightestNotAfterUnixSeconds = 0;
    int64_t mozillaDistrustAfterCutoffUnixSeconds = 0;
    bool controlledTimeRequired = false;
    bool controlledTimeScopeReady = false;
    bool revocationRequired = false;
    uint32_t revocationDepthMask = 0;
    size_t revocationCoveredCertificateCount = 0;
    bool certificateTimeBoundsSeen = false;
    bool timeAssuranceRejected = false;
    bool mozillaDistrustAfterPolicySeen = false;
    bool mozillaDistrustAfterRejected = false;
    bool closed = false;
};

bool tls_monotonic_now_ns(uint64_t* output)
{
    if (!output) return false;
    const uint64_t ticks = kernel::pit::ticks();
    const uint64_t tickNs = gxos::clockassurance::kTimeEstimatePitTickNanoseconds;
    if (ticks > UINT64_MAX / tickNs) return false;
    *output = ticks * tickNs;
    return true;
}

bool tls_controlled_fixture_host(const char* hostname)
{
    if (!hostname) return false;
#if defined(GXOS_NAVHTTPS19_GUEST_QUALIFICATION_ACTIVE)
    // This exact prohibited-name fixture is permitted to reach the verifier
    // only in the NAVHTTPS19 qualification image. No runtime policy or
    // production build accepts it as a controlled fixture host.
    if (text_equals(hostname, "www.outside.example")) return true;
#endif
    if (text_equals(hostname, "guidexos.test")) return true;
    size_t length = 0;
    while (hostname[length] != '\0' && length < 254u) ++length;
    if (length == 0 || length >= 254u) return false;
    static const char suffix[] = ".guidexos.test";
    const size_t suffixLength = sizeof(suffix) - 1u;
    if (length <= suffixLength) return false;
    const size_t prefixLength = length - suffixLength;
    if (prefixLength == 0 || hostname[prefixLength] != '.') return false;
    for (size_t i = 0; i < suffixLength; ++i) {
        if (web::httpSharedLower(hostname[prefixLength + i]) != suffix[i]) return false;
    }
    return true;
}

bool tls_controlled_fixture_scope_ready(const char* hostname)
{
    const GxosValidatedHttpsPolicyInfo policy = gxos_validated_https_policy_info();
    if (policy.selectedState != GxosValidatedHttpsPolicyState::ControlledQualification ||
        policy.state != GxosValidatedHttpsPolicyState::ControlledQualification ||
        policy.broadPublicHttpsEnabled || !tls_controlled_fixture_host(hostname)) {
        return false;
    }
    const BareMetalCaStoreState& profile = ca_store_state();
    const GxosTrustStorePolicyInfo trust = gxos_tls_trust_store_policy_info();
    return trust.state == GxosTrustStorePolicyState::TrustStoreParsed &&
        trust.source != GxosTrustStoreSource::SmokeFixtureTrust &&
        profile.trustProfilePresent && profile.trustProfileValid &&
        profile.trustProfileBundleHashMatch &&
        text_equals(profile.trustProfileClass, "fixture-only") &&
        text_equals(profile.trustProfileClockAssurance,
                    "plausible-allowed-controlled-fixtures-only");
}

void tls_publish_time_lease(const gxos::clockassurance::TlsTimeEstimateLease& lease,
                            GxosTlsLocalHandshakeResult* result)
{
    if (!result) return;
    result->timeSourcePolicyIdentity = lease.sourcePolicyIdentity;
    result->timeTrustScopeIdentity = lease.trustScopeIdentity;
    result->timeIntervalStartUnixSeconds = lease.earliestUnixSeconds;
    result->timeIntervalEndUnixSeconds = lease.latestUnixSeconds;
    result->timeEvidenceRemainingSeconds = lease.remainingFreshnessSeconds;
    result->timeAssuranceAccepted = lease.result ==
        gxos::clockassurance::TlsTimeEstimateResult::Ready && lease.available != 0;
    result->timeAssuranceFailed = !result->timeAssuranceAccepted;
    copy_text(result->timeAssuranceReason, sizeof(result->timeAssuranceReason),
        gxos::clockassurance::tls_time_estimate_result_name(lease.result));
}

void tls_add_time_failure_flag(GxosTlsHttpByteStreamSession* session,
                               gxos::tls_time::CertificateIntervalResult result,
                               uint32_t* flags)
{
    if (!session || !flags) return;
    session->timeAssuranceRejected = true;
    if (session->result) session->result->timeAssuranceFailed = true;
    switch (result) {
    case gxos::tls_time::CertificateIntervalResult::BeforeNotBefore:
        *flags |= MBEDTLS_X509_BADCERT_FUTURE;
        break;
    case gxos::tls_time::CertificateIntervalResult::AfterNotAfter:
        *flags |= MBEDTLS_X509_BADCERT_EXPIRED;
        break;
    default:
        *flags |= MBEDTLS_X509_BADCERT_OTHER;
        break;
    }
    if (session->result) {
        copy_text(session->result->timeAssuranceReason,
            sizeof(session->result->timeAssuranceReason),
            gxos::tls_time::certificate_interval_result_name(result));
    }
}

bool tls_certificate_dates_to_unix(const mbedtls_x509_crt* certificate,
                                   int64_t* notBefore, int64_t* notAfter)
{
    if (!certificate || !notBefore || !notAfter) return false;
    const gxos::tls_time::UtcCalendarTime before = {
        certificate->valid_from.year, certificate->valid_from.mon,
        certificate->valid_from.day, certificate->valid_from.hour,
        certificate->valid_from.min, certificate->valid_from.sec
    };
    const gxos::tls_time::UtcCalendarTime after = {
        certificate->valid_to.year, certificate->valid_to.mon,
        certificate->valid_to.day, certificate->valid_to.hour,
        certificate->valid_to.min, certificate->valid_to.sec
    };
    return gxos::tls_time::certificate_utc_to_unix_seconds(before, notBefore) &&
        gxos::tls_time::certificate_utc_to_unix_seconds(after, notAfter) &&
        *notBefore <= *notAfter;
}

#if defined(MBEDTLS_X509_CRL_PARSE_C)
constexpr uint32_t kGxosTlsCrlFailureFlags =
    MBEDTLS_X509_BADCRL_NOT_TRUSTED |
    MBEDTLS_X509_BADCRL_EXPIRED |
    MBEDTLS_X509_BADCRL_FUTURE |
    MBEDTLS_X509_BADCRL_BAD_MD |
    MBEDTLS_X509_BADCRL_BAD_PK |
    MBEDTLS_X509_BADCRL_BAD_KEY;

bool tls_certificate_is_trust_anchor(const mbedtls_x509_crt* certificate)
{
    if (!certificate) return false;
    const mbedtls_x509_crt* anchor = &runtime_state().caChain;
    for (; anchor && anchor->raw.len != 0; anchor = anchor->next) {
        if (tls_x509_bufs_equal(certificate->raw, anchor->raw)) return true;
    }
    return false;
}

size_t tls_crl_issuer_match_count(const mbedtls_x509_crt* certificate)
{
    if (!certificate || !runtime_state().crlChainReady) return 0;
    size_t matches = 0;
    const mbedtls_x509_crl* crl = &runtime_state().crlChain;
    for (; crl && crl->raw.len != 0; crl = crl->next) {
        if (tls_x509_bufs_equal(crl->issuer_raw, certificate->issuer_raw)) ++matches;
    }
    return matches;
}

void tls_set_revocation_result(GxosTlsHttpByteStreamSession* session,
                               GxosRevocationStatus status,
                               const char* reason)
{
    if (!session || !session->result) return;
    const GxosRevocationStatus current = session->result->revocationStatus;
    if (current == GxosRevocationStatus::Revoked ||
        (current == GxosRevocationStatus::Invalid && status != GxosRevocationStatus::Revoked)) {
        return;
    }
    session->result->revocationStatus = status;
    copy_text(session->result->revocationReason,
        sizeof(session->result->revocationReason), reason);
}

void tls_revocation_callback_check(GxosTlsHttpByteStreamSession* session,
                                   mbedtls_x509_crt* certificate,
                                   int depth,
                                   uint32_t* flags)
{
    if (!session || !session->revocationRequired || !flags) return;
    if (!certificate || !certificate->raw.p || certificate->raw.len == 0) {
        *flags |= MBEDTLS_X509_BADCERT_OTHER;
        tls_set_revocation_result(session, GxosRevocationStatus::Invalid,
            "Certificate identity was unavailable during revocation verification.");
        return;
    }
    if (tls_certificate_is_trust_anchor(certificate)) return;
    if (depth < 0 || depth >= 32) {
        *flags |= MBEDTLS_X509_BADCERT_OTHER;
        tls_set_revocation_result(session, GxosRevocationStatus::Invalid,
            "Verified chain depth exceeds the revocation coverage bound.");
        return;
    }

    const size_t issuerMatches = tls_crl_issuer_match_count(certificate);
    if (issuerMatches == 0) {
        *flags |= MBEDTLS_X509_BADCERT_OTHER;
        tls_set_revocation_result(session, GxosRevocationStatus::Unavailable,
            "No CRL with an exact issuer-name DER match covers a required certificate.");
        return;
    }
    if (issuerMatches != 1) {
        *flags |= MBEDTLS_X509_BADCERT_OTHER;
        tls_set_revocation_result(session, GxosRevocationStatus::Invalid,
            "Multiple CRLs have the same exact issuer name; coverage is ambiguous.");
        return;
    }

    if ((*flags & MBEDTLS_X509_BADCERT_REVOKED) != 0) {
        tls_set_revocation_result(session, GxosRevocationStatus::Revoked,
            "A required certificate is listed as revoked.");
        return;
    }
    if ((*flags & kGxosTlsCrlFailureFlags) != 0) {
        tls_set_revocation_result(session, GxosRevocationStatus::Invalid,
            "CRL signature, issuer authorization, scope, or freshness verification failed.");
        return;
    }

    session->revocationDepthMask |= (static_cast<uint32_t>(1u) << static_cast<unsigned>(depth));
    size_t covered = 0;
    uint32_t mask = session->revocationDepthMask;
    while (mask != 0) {
        covered += static_cast<size_t>(mask & 1u);
        mask >>= 1;
    }
    session->revocationCoveredCertificateCount = covered;
    session->result->revocationEvidenceCount = covered;
}

bool tls_revocation_final_check(GxosTlsHttpByteStreamSession* session, uint32_t flags)
{
    if (!session || !session->revocationRequired) return true;
    if ((flags & MBEDTLS_X509_BADCERT_REVOKED) != 0) {
        tls_set_revocation_result(session, GxosRevocationStatus::Revoked,
            "A required certificate is listed as revoked.");
        return false;
    }
    if ((flags & kGxosTlsCrlFailureFlags) != 0) {
        tls_set_revocation_result(session, GxosRevocationStatus::Invalid,
            "CRL signature, issuer authorization, scope, or freshness verification failed.");
        return false;
    }
    if (flags != 0) {
        tls_set_revocation_result(session, GxosRevocationStatus::Unknown,
            "Certificate verification failed before a complete revocation verdict was established.");
        return false;
    }
    if (!runtime_state().crlChainReady ||
        runtime_state().crlCount != kGxosNavhttps26ExpectedCrlCount ||
        session->revocationCoveredCertificateCount != kGxosNavhttps26ExpectedCrlCount) {
        tls_set_revocation_result(session, GxosRevocationStatus::Unavailable,
            "Complete leaf and intermediate CRL coverage was not established.");
        return false;
    }
    if (session->result) {
        session->result->revocationStatus = GxosRevocationStatus::Good;
        copy_text(session->result->revocationReason,
            sizeof(session->result->revocationReason),
            "Leaf and intermediate certificates have authenticated, complete CRL coverage.");
    }
    return true;
}
#endif

int gxos_tls_controlled_time_verify_callback(void* context,
                                              mbedtls_x509_crt* certificate,
                                              int depth, uint32_t* flags)
{
    GxosTlsHttpByteStreamSession* session =
        static_cast<GxosTlsHttpByteStreamSession*>(context);
    if (!session || !flags) {
        if (flags) *flags |= MBEDTLS_X509_BADCERT_OTHER;
        return 0;
    }

    /*
     * Mbed TLS 4.1.0 invokes the verification callback root-to-leaf. Collect
     * exact restricted certificate identities from the verified path, then
     * compare the end-entity notBefore once depth zero is reached. This is
     * independent of wall-clock time and leaves Mbed TLS's normal flags intact.
     */
    if (depth > 0 && certificate && certificate->raw.p && certificate->raw.len != 0) {
        uint8_t fingerprint[32] = {};
        size_t fingerprintLength = 0;
        const psa_status_t hashStatus = psa_hash_compute(
            PSA_ALG_SHA_256,
            certificate->raw.p,
            certificate->raw.len,
            fingerprint,
            sizeof(fingerprint),
            &fingerprintLength);
        if (hashStatus != PSA_SUCCESS || fingerprintLength != sizeof(fingerprint)) {
            *flags |= MBEDTLS_X509_BADCERT_OTHER;
            session->mozillaDistrustAfterRejected = true;
            return 0;
        }
        char fingerprintHex[65] = {};
        bytes_to_lower_hex(fingerprint, sizeof(fingerprint), fingerprintHex, sizeof(fingerprintHex));
        const GxosTlsDistrustAfterPolicy* policy =
            gxos_tls_mozilla_distrust_after_policy_for_fingerprint(fingerprintHex);
        if (policy) {
            if (!session->mozillaDistrustAfterPolicySeen ||
                policy->cutoffUnixSeconds < session->mozillaDistrustAfterCutoffUnixSeconds) {
                session->mozillaDistrustAfterCutoffUnixSeconds = policy->cutoffUnixSeconds;
            }
            session->mozillaDistrustAfterPolicySeen = true;
        }
    }
    if (depth == 0 && session->mozillaDistrustAfterPolicySeen) {
        int64_t leafNotBefore = 0;
        int64_t leafNotAfter = 0;
        const bool leafDateValid =
            tls_certificate_dates_to_unix(certificate, &leafNotBefore, &leafNotAfter);
        // Mozilla's TLS rule also rejects SCT timestamps after the cutoff. The
        // current TLS callback has no verified SCT timestamps, so fail closed
        // for every path through an exact root with a distrust-after record.
        constexpr int sctTimestampCheckEnforced = 0;
        if (!leafDateValid || gxos_tls_mozilla_tls_distrust_after_rejects(
                leafNotBefore,
                session->mozillaDistrustAfterCutoffUnixSeconds,
                sctTimestampCheckEnforced)) {
            *flags |= MBEDTLS_X509_BADCERT_OTHER;
            session->mozillaDistrustAfterRejected = true;
        }
    }

#if defined(MBEDTLS_X509_CRL_PARSE_C)
    tls_revocation_callback_check(session, certificate, depth, flags);
#endif

    if (!session->controlledTimeRequired) return 0;
    if (!session->controlledTimeScopeReady ||
        !tls_controlled_fixture_scope_ready(session->result
            ? session->result->sniHost : nullptr)) {
        session->timeAssuranceRejected = true;
        *flags |= MBEDTLS_X509_BADCERT_OTHER;
        if (session->result) {
            session->result->timeAssuranceFailed = true;
            copy_text(session->result->timeAssuranceReason,
                sizeof(session->result->timeAssuranceReason), "controlled-trust-scope-rejected");
        }
        return 0;
    }

    uint64_t nowMonotonicNs = 0;
    if (!tls_monotonic_now_ns(&nowMonotonicNs)) {
        session->timeAssuranceRejected = true;
        *flags |= MBEDTLS_X509_BADCERT_OTHER;
        if (session->result) {
            session->result->timeAssuranceFailed = true;
            copy_text(session->result->timeAssuranceReason,
                sizeof(session->result->timeAssuranceReason), "monotonic-counter-overflow");
        }
        return 0;
    }

    gxos::clockassurance::TlsTimeEstimateLease refreshed = {};
    const gxos::clockassurance::TlsTimeEstimateResult leaseResult =
        gxos::clockassurance::refresh_controlled_fixture_tls_time(
            session->timeLease, nowMonotonicNs, &refreshed);
    if (leaseResult != gxos::clockassurance::TlsTimeEstimateResult::Ready) {
        session->timeAssuranceRejected = true;
        session->timeLease = refreshed;
        tls_publish_time_lease(refreshed, session->result);
        *flags |= MBEDTLS_X509_BADCERT_OTHER;
        return 0;
    }
    session->timeLease = refreshed;
    tls_publish_time_lease(refreshed, session->result);

    int64_t notBefore = 0;
    int64_t notAfter = 0;
    if (!tls_certificate_dates_to_unix(certificate, &notBefore, &notAfter)) {
        tls_add_time_failure_flag(session,
            gxos::tls_time::CertificateIntervalResult::InvalidCertificateDate, flags);
        return 0;
    }
    if (!session->certificateTimeBoundsSeen ||
        notBefore > session->tightestNotBeforeUnixSeconds) {
        session->tightestNotBeforeUnixSeconds = notBefore;
    }
    if (!session->certificateTimeBoundsSeen ||
        notAfter < session->tightestNotAfterUnixSeconds) {
        session->tightestNotAfterUnixSeconds = notAfter;
    }
    session->certificateTimeBoundsSeen = true;

    const gxos::tls_time::CertificateIntervalResult intervalResult =
        gxos::tls_time::check_certificate_interval(
            refreshed.earliestUnixSeconds, refreshed.latestUnixSeconds,
            notBefore, notAfter);
    if (intervalResult != gxos::tls_time::CertificateIntervalResult::Valid) {
        tls_add_time_failure_flag(session, intervalResult, flags);
    }
    return 0;
}

bool tls_controlled_time_final_check(GxosTlsHttpByteStreamSession* session,
                                     uint32_t* failureFlags)
{
    if (!session || !session->controlledTimeRequired) return true;
    if (failureFlags) *failureFlags = 0;
    if (!session->certificateTimeBoundsSeen || session->timeAssuranceRejected) {
        if (failureFlags) *failureFlags |= MBEDTLS_X509_BADCERT_OTHER;
        return false;
    }
    uint64_t nowMonotonicNs = 0;
    if (!tls_monotonic_now_ns(&nowMonotonicNs)) {
        if (failureFlags) *failureFlags |= MBEDTLS_X509_BADCERT_OTHER;
        return false;
    }
    gxos::clockassurance::TlsTimeEstimateLease refreshed = {};
    const gxos::clockassurance::TlsTimeEstimateResult leaseResult =
        gxos::clockassurance::refresh_controlled_fixture_tls_time(
            session->timeLease, nowMonotonicNs, &refreshed);
    session->timeLease = refreshed;
    tls_publish_time_lease(refreshed, session->result);
    if (leaseResult != gxos::clockassurance::TlsTimeEstimateResult::Ready) {
        session->timeAssuranceRejected = true;
        if (failureFlags) *failureFlags |= MBEDTLS_X509_BADCERT_OTHER;
        return false;
    }
    const gxos::tls_time::CertificateIntervalResult intervalResult =
        gxos::tls_time::check_certificate_interval(
            refreshed.earliestUnixSeconds, refreshed.latestUnixSeconds,
            session->tightestNotBeforeUnixSeconds,
            session->tightestNotAfterUnixSeconds);
    if (intervalResult != gxos::tls_time::CertificateIntervalResult::Valid) {
        session->timeAssuranceRejected = true;
        if (failureFlags) {
            if (intervalResult == gxos::tls_time::CertificateIntervalResult::BeforeNotBefore) {
                *failureFlags |= MBEDTLS_X509_BADCERT_FUTURE;
            } else if (intervalResult == gxos::tls_time::CertificateIntervalResult::AfterNotAfter) {
                *failureFlags |= MBEDTLS_X509_BADCERT_EXPIRED;
            } else {
                *failureFlags |= MBEDTLS_X509_BADCERT_OTHER;
            }
        }
        if (session->result) {
            session->result->timeAssuranceFailed = true;
            copy_text(session->result->timeAssuranceReason,
                sizeof(session->result->timeAssuranceReason),
                gxos::tls_time::certificate_interval_result_name(intervalResult));
        }
        return false;
    }
    return true;
}

bool tls_http_response_wait_until_ready(GxosTlsHttpByteStreamSession* session,
                                        uint32_t transactionStartTicks,
                                        uint32_t idleTimeoutTicks,
                                        uint32_t totalTimeoutTicks)
{
    if (!session) return false;
    if (session->tcpStream.poll) session->tcpStream.poll(session->tcpStream.context);
    const uint32_t now = static_cast<uint32_t>(kernel::pit::ticks());
    const uint32_t lastProgress = session->io.lastProgressTicks;
    return (now - lastProgress) <= idleTimeoutTicks &&
        (now - transactionStartTicks) <= totalTimeoutTicks;
}

/*
 * Keep the freestanding client offer explicit and limited to the four
 * TLS 1.2 suites provided by the guideXOS Mbed TLS/PSA configuration. This
 * avoids depending on the runtime-filtered default list while preserving the
 * same RSA/ECDSA and AES-GCM capabilities.
 */
const int kGxosTlsClientCiphersuites[] = {
    MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
    MBEDTLS_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
    MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
    MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
    0
};

constexpr size_t kGxosTlsClientCiphersuiteCount = 4u;
constexpr size_t kGxosTlsClientCiphersuiteMax = 4u;
constexpr int kGxosTlsRenegotiationInfoScsv = 0x00ff;

/*
 * Keep the bounded first public-Web offer on the complete P-256 path. The
 * build also knows X25519 for future interoperability, but selecting it here
 * would force the freestanding software path through an unboundedly expensive
 * curve operation on the current kernel profile.
 */
const uint16_t kGxosTlsClientGroups[] = {
    MBEDTLS_SSL_IANA_TLS_GROUP_SECP256R1,
    MBEDTLS_SSL_IANA_TLS_GROUP_NONE
};

void tls_set_transport_status(GxosTlsLocalHandshakeResult* result,
                              gxos::web::HttpByteStreamTlsStatus status,
                              const char* errorText)
{
    if (!result) return;
    result->transportStatus = status;
    if (errorText && errorText[0]) {
        copy_text(result->error, sizeof(result->error), errorText);
    }
}

struct GxosTlsCapabilityContractValidation {
    bool listExists = false;
    bool terminated = false;
    bool withinBound = false;
    bool definitionsResolved = false;
    size_t declaredCount = 0;
    size_t realCount = 0;
    const char* failure = nullptr;
};

bool tls_is_signaling_suite(int id)
{
    return id == kGxosTlsRenegotiationInfoScsv;
}

GxosTlsCapabilityContractValidation validate_tls_capability_contract(const int* suites,
                                                                      size_t declaredCount,
                                                                      bool installed)
{
    GxosTlsCapabilityContractValidation validation;
    validation.listExists = suites != nullptr;
    validation.declaredCount = declaredCount;
    validation.withinBound = declaredCount <= kGxosTlsClientCiphersuiteMax;
    validation.terminated = validation.listExists && validation.withinBound && suites[declaredCount] == 0;
    validation.definitionsResolved = true;

    if (!validation.listExists) {
        validation.failure = "suite list is missing";
        return validation;
    }
    if (!validation.withinBound) {
        validation.failure = "suite count exceeds bounded maximum";
        return validation;
    }
    if (!validation.terminated) {
        validation.failure = "suite list is not correctly terminated";
        return validation;
    }

    for (size_t index = 0; index < declaredCount; ++index) {
        const int id = suites[index];
        if (id == 0) {
            validation.definitionsResolved = false;
            validation.failure = "suite list contains an early terminator";
            return validation;
        }
        if (tls_is_signaling_suite(id)) continue;
        ++validation.realCount;
        if (mbedtls_ssl_ciphersuite_from_id(id) == nullptr) {
            validation.definitionsResolved = false;
            validation.failure = "suite does not resolve to a compiled Mbed TLS definition";
            return validation;
        }
    }

    if (validation.realCount == 0) {
        validation.failure = "suite list contains no usable real ciphersuite";
        return validation;
    }
    if (!installed) {
        return validation;
    }
    return validation;
}

void tls_copy_suite_contract_names(const int* suites, size_t suiteCount,
                                   char* output, size_t outputSize)
{
    if (!output || outputSize == 0) return;
    output[0] = '\0';
    size_t used = 0;
    for (size_t index = 0; index < suiteCount; ++index) {
        const int id = suites[index];
        if (tls_is_signaling_suite(id)) continue;
        const mbedtls_ssl_ciphersuite_t* definition = mbedtls_ssl_ciphersuite_from_id(id);
        const char* name = definition ? mbedtls_ssl_ciphersuite_get_name(definition) : "(unresolved)";
        if (!name) name = "(unnamed)";
        if (used != 0 && used + 1 < outputSize) output[used++] = ',';
        for (size_t nameIndex = 0; name[nameIndex] != '\0' && used + 1 < outputSize; ++nameIndex) {
            output[used++] = name[nameIndex];
        }
    }
    output[used] = '\0';
}

void tls_set_capability_contract_failure(GxosTlsLocalHandshakeResult* result,
                                         const GxosTlsCapabilityContractValidation& validation)
{
    (void)validation;
    if (!result) return;
    copy_text(result->tlsContractFailureClass, sizeof(result->tlsContractFailureClass),
        "TLS_CAPABILITY_CONTRACT_FAILURE");
    copy_text(result->tlsSetupStep, sizeof(result->tlsSetupStep), "capability_contract");
    copy_text(result->tlsSetupErrorName, sizeof(result->tlsSetupErrorName),
        "TLS_CAPABILITY_CONTRACT_FAILURE");
    tls_set_transport_status(result, gxos::web::HttpByteStreamTlsStatus::CapabilityContractFailure,
        "TLS_CAPABILITY_CONTRACT_FAILURE");
}

bool tls_install_capability_contract(mbedtls_ssl_config* config,
                                     GxosTlsLocalHandshakeResult* result)
{
    if (!config || !result) return false;
    result->tlsSuiteContractCount = kGxosTlsClientCiphersuiteCount;
    const GxosTlsCapabilityContractValidation beforeInstall =
        validate_tls_capability_contract(kGxosTlsClientCiphersuites,
            kGxosTlsClientCiphersuiteCount, false);
    result->tlsSuiteContractRealCount = beforeInstall.realCount;
    tls_copy_suite_contract_names(kGxosTlsClientCiphersuites,
        kGxosTlsClientCiphersuiteCount, result->tlsSuiteContractNames,
        sizeof(result->tlsSuiteContractNames));
    if (beforeInstall.failure || !beforeInstall.definitionsResolved || beforeInstall.realCount == 0) {
        tls_set_capability_contract_failure(result, beforeInstall);
        return false;
    }

    mbedtls_ssl_conf_ciphersuites(config, kGxosTlsClientCiphersuites);
    result->tlsSuiteContractInstalled = true;
    const GxosTlsCapabilityContractValidation afterInstall =
        validate_tls_capability_contract(kGxosTlsClientCiphersuites,
            kGxosTlsClientCiphersuiteCount, result->tlsSuiteContractInstalled);
    if (afterInstall.failure || !afterInstall.definitionsResolved || afterInstall.realCount == 0) {
        result->tlsSuiteContractInstalled = false;
        tls_set_capability_contract_failure(result, afterInstall);
        return false;
    }
    return true;
}

gxos::web::HttpByteStreamTlsStatus tls_status_from_backend_status(GxosTlsBackendStatus status)
{
    switch (status) {
    case GxosTlsBackendStatus::RngCallbackUnavailable:
        return gxos::web::HttpByteStreamTlsStatus::RngUnavailable;
    case GxosTlsBackendStatus::ClockCallbackUnavailable:
        return gxos::web::HttpByteStreamTlsStatus::ClockUnavailable;
    case GxosTlsBackendStatus::CaMissing:
        return gxos::web::HttpByteStreamTlsStatus::CaMissing;
    case GxosTlsBackendStatus::CaParseFailed:
    case GxosTlsBackendStatus::CaParsed:
        return gxos::web::HttpByteStreamTlsStatus::CaParseFailed;
    default:
        return gxos::web::HttpByteStreamTlsStatus::HandshakeFailed;
    }
}

gxos::web::HttpByteStreamTlsStatus tls_status_from_verify_flags(uint32_t verifyFlags)
{
#ifdef MBEDTLS_X509_BADCERT_CN_MISMATCH
    return (verifyFlags & MBEDTLS_X509_BADCERT_CN_MISMATCH) != 0
        ? gxos::web::HttpByteStreamTlsStatus::HostnameMismatch
        : gxos::web::HttpByteStreamTlsStatus::CertificateVerifyFailed;
#else
    (void)verifyFlags;
    return gxos::web::HttpByteStreamTlsStatus::CertificateVerifyFailed;
#endif
}

void tls_close_http_byte_stream_session(GxosTlsHttpByteStreamSession* session)
{
    if (!session || session->closed) return;
    session->closed = true;
    // Failed handshakes and validation failures may not have a usable TLS session
    // to shut down cleanly; aborting the TCP stream is sufficient for those cases.
    if (session->result && session->result->handshakeSuccess) {
        (void)mbedtls_ssl_close_notify(&session->ssl);
    }
    if (session->tcpStream.close) session->tcpStream.close(session->tcpStream.context);
    mbedtls_ssl_free(&session->ssl);
    mbedtls_ssl_config_free(&session->conf);
    mbedtls_free(session);
}

int tls_http_byte_stream_read(void* context, uint8_t* buffer, int length)
{
    GxosTlsHttpByteStreamSession* session = static_cast<GxosTlsHttpByteStreamSession*>(context);
    if (!session || !session->result || !buffer || length <= 0) return -1;

    tls_set_stage(session->result, "response_read");
    const uint32_t ioStartTicks = static_cast<uint32_t>(kernel::pit::ticks());
    const uint32_t ioTimeout = tls_timeout_ticks(kGxosTlsSmokeIoTimeoutMs);
    const uint32_t totalTimeout = tls_timeout_ticks(kGxosTlsSmokeResponseTransactionTimeoutMs);
    session->io.lastProgressTicks = ioStartTicks;
    for (;;) {
        const int ret = mbedtls_ssl_read(&session->ssl,
            reinterpret_cast<unsigned char*>(buffer), (size_t)length);
        ++session->result->tlsReadCalls;
        session->result->tlsReadLastResult = ret;
        if (ret > 0) {
            session->result->responseReadSuccess = true;
            session->result->responseBytesRead += (size_t)ret;
            ++session->result->tlsReadProgressEvents;
            session->result->mbedtlsError = 0;
            session->result->mbedtlsState = session->ssl.MBEDTLS_PRIVATE(state);
            session->result->transportStatus = gxos::web::HttpByteStreamTlsStatus::Success;
            session->result->tlsResponseReadElapsedMs =
                (static_cast<uint32_t>(kernel::pit::ticks()) - ioStartTicks) * 10u;
            return ret;
        }

        session->result->mbedtlsError = ret;
        session->result->mbedtlsState = session->ssl.MBEDTLS_PRIVATE(state);
        if (ret == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) {
            ++session->result->tlsReadCloseNotifyCount;
            session->result->mbedtlsError = 0;
            session->result->tlsResponseReadElapsedMs =
                (static_cast<uint32_t>(kernel::pit::ticks()) - ioStartTicks) * 10u;
            return 0;
        }
        if (ret == 0 || ret == MBEDTLS_ERR_SSL_CONN_EOF) {
            ++session->result->tlsReadEofCount;
            session->result->mbedtlsError = 0;
            session->result->tlsResponseReadElapsedMs =
                (static_cast<uint32_t>(kernel::pit::ticks()) - ioStartTicks) * 10u;
            return 0;
        }
        if (ret == MBEDTLS_ERR_SSL_WANT_READ) {
            ++session->result->tlsReadWantReadCount;
            if (!tls_http_response_wait_until_ready(session, ioStartTicks, ioTimeout, totalTimeout)) {
                tls_set_transport_status(session->result, gxos::web::HttpByteStreamTlsStatus::TlsReadFailed,
                    "TLS response read timed out.");
                session->result->tlsResponseReadElapsedMs =
                    (static_cast<uint32_t>(kernel::pit::ticks()) - ioStartTicks) * 10u;
                return -1;
            }
            continue;
        }
        if (ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
            ++session->result->tlsReadWantWriteCount;
            if (!tls_http_response_wait_until_ready(session, ioStartTicks, ioTimeout, totalTimeout)) {
                tls_set_transport_status(session->result, gxos::web::HttpByteStreamTlsStatus::TlsReadFailed,
                    "TLS response read timed out.");
                session->result->tlsResponseReadElapsedMs =
                    (static_cast<uint32_t>(kernel::pit::ticks()) - ioStartTicks) * 10u;
                return -1;
            }
            continue;
        }

        ++session->result->tlsReadFatalErrorCount;
        session->result->transportError = session->io.lastTransportError;
        tls_set_transport_status(session->result, gxos::web::HttpByteStreamTlsStatus::TlsReadFailed,
            "TLS response read failed.");
        session->result->tlsResponseReadElapsedMs =
            (static_cast<uint32_t>(kernel::pit::ticks()) - ioStartTicks) * 10u;
        return -1;
    }
}

int tls_http_byte_stream_write(void* context, const uint8_t* buffer, int length)
{
    GxosTlsHttpByteStreamSession* session = static_cast<GxosTlsHttpByteStreamSession*>(context);
    if (!session || !session->result || !buffer || length <= 0) return -1;

    tls_set_stage(session->result, "request_write");
    int offset = 0;
    uint32_t ioStartTicks = static_cast<uint32_t>(kernel::pit::ticks());
    const uint32_t ioTimeout = tls_timeout_ticks(kGxosTlsSmokeIoTimeoutMs);
    while (offset < length) {
        const int ret = mbedtls_ssl_write(&session->ssl,
            reinterpret_cast<const unsigned char*>(buffer + offset),
            (size_t)(length - offset));
        if (ret > 0) {
            offset += ret;
            session->result->requestWriteSuccess = true;
            session->result->requestBytesWritten += (size_t)ret;
            session->result->mbedtlsError = 0;
            session->result->mbedtlsState = session->ssl.MBEDTLS_PRIVATE(state);
            session->result->transportStatus = gxos::web::HttpByteStreamTlsStatus::Success;
            ioStartTicks = static_cast<uint32_t>(kernel::pit::ticks());
            continue;
        }

        session->result->mbedtlsError = ret;
        session->result->mbedtlsState = session->ssl.MBEDTLS_PRIVATE(state);
        if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
            if (!tls_wait_until_ready(&session->tcpStream, ioStartTicks, ioTimeout)) {
                tls_set_transport_status(session->result, gxos::web::HttpByteStreamTlsStatus::TlsWriteFailed,
                    "TLS request write timed out.");
                return -1;
            }
            continue;
        }

        session->result->transportError = session->io.lastTransportError;
        tls_set_transport_status(session->result, gxos::web::HttpByteStreamTlsStatus::TlsWriteFailed,
            "TLS request write failed.");
        return -1;
    }
    return offset;
}

void tls_http_byte_stream_close(void* context)
{
    tls_close_http_byte_stream_session(static_cast<GxosTlsHttpByteStreamSession*>(context));
}
#endif

#if !defined(GXOS_BARE_METAL) || !GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
void tls_trace_stage(const char*) {}

void tls_set_transport_status(GxosTlsLocalHandshakeResult* result,
                              gxos::web::HttpByteStreamTlsStatus status,
                              const char* errorText)
{
    if (!result) return;
    result->transportStatus = status;
    if (errorText && errorText[0]) {
        copy_text(result->error, sizeof(result->error), errorText);
    }
}
#endif

GxosTlsArenaInfo make_tls_arena_info()
{
#if defined(GXOS_BARE_METAL)
    const GxosTlsRuntimeHookInfo hooks = make_runtime_hook_info();
    if (!hook_ready(hooks.allocatorStatus)) {
        return {
            hooks.allocatorStatus == GxosTlsHookStatus::Pending
                ? GxosTlsArenaStatus::Pending
                : GxosTlsArenaStatus::Unavailable,
            kGxosTlsArenaCapacityBytes,
            0,
            0,
            hooks.allocatorDetail
        };
    }

#if GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
    return {
        GxosTlsArenaStatus::Ready,
        kGxosTlsArenaCapacityBytes,
        0,
        0,
        "Bounded TLS arena is initialized; live usage counters stay disabled in the freestanding build."
    };
#else
    return {
        GxosTlsArenaStatus::Unavailable,
        kGxosTlsArenaCapacityBytes,
        0,
        0,
        "Allocator telemetry is unavailable because the Mbed TLS runtime-linked subset is incomplete."
    };
#endif
#else
    return {
        GxosTlsArenaStatus::NotApplicable,
        0,
        0,
        0,
        "Hosted Schannel path does not use the guideXOS TLS arena."
    };
#endif
}

GxosTlsHostnameValidationInfo make_hostname_validation_info()
{
#if defined(GXOS_BARE_METAL)
    const GxosTlsMbedTlsImportInfo importInfo = make_mbedtls_import_info();
    if (!importInfo.sourcePresent) {
        return {
            false,
            true,
            true,
            false,
            "scaffolded only; original URL host is retained for future SNI and certificate checks, but Mbed TLS source import is still missing"
        };
    }
    if (!importInfo.sourceReadyForCompile) {
        return {
            false,
            true,
            true,
            false,
            "scaffolded only; original URL host is retained, but the Mbed TLS 4.x import is still incomplete for freestanding compile"
        };
    }
    return {
        true,
        true,
        true,
        false,
        "scaffold ready; original URL host and future SNI host are retained, numeric-IP validation stays disabled, and bare-metal hostname enforcement stays gated outside the controlled local-only HTTPS path"
    };
#else
    return {
        true,
        true,
        true,
        true,
        "enabled via Schannel using the original URL host for SNI and hostname validation"
    };
#endif
}

GxosTlsBackendInfo make_backend_info()
{
#if defined(GXOS_BARE_METAL)
    const GxosTlsMbedTlsImportInfo importInfo = make_mbedtls_import_info();
    const GxosTlsRuntimeHookInfo hooks = make_runtime_hook_info();
    const GxosTlsArenaInfo arenaInfo = make_tls_arena_info();

    if (!importInfo.sourcePresent) {
        return {
            GxosTlsBackendStatus::SourceMissing,
            "Mbed TLS bare-metal scaffold",
            importInfo.detectedVersion,
            "Mbed TLS source tree is missing at third_party/mbedtls; run the pinned bootstrap before building."
        };
    }
    if (!importInfo.sourceReadyForCompile) {
        return {
            GxosTlsBackendStatus::SourceMissing,
            "Mbed TLS bare-metal scaffold",
            importInfo.detectedVersion,
            "Vendored Mbed TLS 4.x import is incomplete; required compile headers, generated helpers, or TF-PSA-Crypto support files are missing, so handshake support stays disabled."
        };
    }
    if (!importInfo.configPresent || !importInfo.cryptoConfigPresent) {
        return {
            GxosTlsBackendStatus::Error,
            "Mbed TLS bare-metal scaffold",
            importInfo.detectedVersion,
            "guideXOS split Mbed TLS 4.x config is missing; handshake support stays disabled."
        };
    }

    if (!hook_ready(hooks.allocatorStatus)) {
        return {
            GxosTlsBackendStatus::AllocatorUnavailable,
            "Mbed TLS bare-metal scaffold",
            importInfo.detectedVersion,
            hooks.allocatorDetail ? hooks.allocatorDetail : "Bounded TLS allocator hook is unavailable."
        };
    }
    if (!hook_ready(hooks.rngCallbackStatus)) {
        return {
            GxosTlsBackendStatus::RngCallbackUnavailable,
            "Mbed TLS bare-metal scaffold",
            importInfo.detectedVersion,
            hooks.rngDetail ? hooks.rngDetail : "Secure RNG callback is unavailable."
        };
    }
    if (!hook_ready(hooks.timeCallbackStatus)) {
        return {
            GxosTlsBackendStatus::ClockCallbackUnavailable,
            "Mbed TLS bare-metal scaffold",
            importInfo.detectedVersion,
            hooks.timeDetail ? hooks.timeDetail : "Wall clock callback is unavailable."
        };
    }
    if (arenaInfo.status != GxosTlsArenaStatus::Ready) {
        return {
            GxosTlsBackendStatus::AllocatorUnavailable,
            "Mbed TLS bare-metal scaffold",
            importInfo.detectedVersion,
            arenaInfo.error ? arenaInfo.error : "TLS arena is unavailable."
        };
    }

    const GxosCaStoreInfo caInfo = gxos_ca_store_info();
    if (caInfo.status == GxosCaStoreStatus::Missing) {
        return {
            GxosTlsBackendStatus::CaMissing,
            "Mbed TLS bare-metal scaffold",
            importInfo.detectedVersion,
            caInfo.error ? caInfo.error : "Root CA bundle is missing."
        };
    }
    if (caInfo.status != GxosCaStoreStatus::Loaded || caInfo.parseStatus != GxosCaParseStatus::Parsed) {
        return {
            GxosTlsBackendStatus::CaParseFailed,
            "Mbed TLS bare-metal scaffold",
            importInfo.detectedVersion,
            caInfo.error ? caInfo.error : "Root CA bundle is not parsed."
        };
    }

    const GxosTlsHostnameValidationInfo hostnameInfo = gxos_tls_hostname_validation_info();
    if (hostnameInfo.available) {
        return {
            GxosTlsBackendStatus::ReadyForLocalHandshake,
            "Mbed TLS bare-metal scaffold",
            importInfo.detectedVersion,
            "Allocator, PSA RNG/time callbacks, root CA parsing, hostname validation, and the shared bare-metal TLS transport path are ready; explicit validated HTTPS still requires policy selection."
        };
    }

    if (caInfo.status == GxosCaStoreStatus::Loaded && caInfo.parseStatus == GxosCaParseStatus::Parsed) {
        return {
            GxosTlsBackendStatus::CaParsed,
            "Mbed TLS bare-metal scaffold",
            importInfo.detectedVersion,
            "Root CA bundle is parsed, but Navigator handshake wiring remains disabled."
        };
    }
    return {
        GxosTlsBackendStatus::ClockCallbackReady,
        "Mbed TLS bare-metal scaffold",
        importInfo.detectedVersion,
        "Allocator, RNG callback, and wall-clock callback are ready; CA parsing has not completed yet."
    };
#else
    return {
        GxosTlsBackendStatus::ReadyForValidatedNavigation,
        "Schannel hosted",
        "Windows Schannel",
        nullptr
    };
#endif
}

const char* compute_tls_prerequisites_blocker()
{
    const GxosTlsBackendInfo backend = gxos_tls_backend_info();
    if (!gxos_tls_backend_available()) {
        switch (backend.status) {
        case GxosTlsBackendStatus::SourceMissing:
        case GxosTlsBackendStatus::CompileProbeReady:
        case GxosTlsBackendStatus::AllocatorUnavailable:
        case GxosTlsBackendStatus::AllocatorReady:
        case GxosTlsBackendStatus::RngCallbackUnavailable:
        case GxosTlsBackendStatus::RngCallbackReady:
        case GxosTlsBackendStatus::ClockCallbackUnavailable:
        case GxosTlsBackendStatus::ClockCallbackReady:
        case GxosTlsBackendStatus::CaMissing:
        case GxosTlsBackendStatus::CaParseFailed:
        case GxosTlsBackendStatus::CaParsed:
        case GxosTlsBackendStatus::HostnameValidationReady:
        case GxosTlsBackendStatus::Error:
            return backend.error ? backend.error : "TLS backend is not ready";
        case GxosTlsBackendStatus::Unavailable:
            return "TLS backend is unavailable";
        default:
            return "TLS backend is not ready";
        }
    }

    const GxosCaStoreInfo caStore = gxos_ca_store_info();
    if (caStore.status != GxosCaStoreStatus::Loaded || caStore.parseStatus != GxosCaParseStatus::Parsed) {
        return readiness_blocker_for_ca_store(caStore);
    }

    const GxosTlsHostnameValidationInfo hostnameInfo = gxos_tls_hostname_validation_info();
    if (!hostnameInfo.available) {
        return "Certificate hostname validation is not active yet";
    }

    const GxosValidatedHttpsPolicyInfo httpsPolicy = make_validated_https_policy_info();
    if (httpsPolicy.state != GxosValidatedHttpsPolicyState::ProductionValidated &&
        httpsPolicy.state != GxosValidatedHttpsPolicyState::ControlledQualification &&
        httpsPolicy.state != GxosValidatedHttpsPolicyState::UserTrustStoreDevMode) {
        return httpsPolicy.blocker ? httpsPolicy.blocker : "Broader validated HTTPS policy is disabled.";
    }

    return nullptr;
}

} // namespace

#if defined(GXOS_NAVHTTPS32_GUEST_QUALIFICATION_ACTIVE) && defined(GXOS_BARE_METAL) && GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
#include "kernel/core/navhttps32_tls_checks.inc"
#endif

const char* gxos_tls_backend_status_name(GxosTlsBackendStatus status)
{
    switch (status) {
    case GxosTlsBackendStatus::Unavailable: return "Unavailable";
    case GxosTlsBackendStatus::SourceMissing: return "SourceMissing";
    case GxosTlsBackendStatus::CompileProbeReady: return "CompileProbeReady";
    case GxosTlsBackendStatus::AllocatorUnavailable: return "AllocatorUnavailable";
    case GxosTlsBackendStatus::AllocatorReady: return "AllocatorReady";
    case GxosTlsBackendStatus::RngCallbackUnavailable: return "RngCallbackUnavailable";
    case GxosTlsBackendStatus::RngCallbackReady: return "RngCallbackReady";
    case GxosTlsBackendStatus::ClockCallbackUnavailable: return "ClockCallbackUnavailable";
    case GxosTlsBackendStatus::ClockCallbackReady: return "ClockCallbackReady";
    case GxosTlsBackendStatus::CaMissing: return "CaMissing";
    case GxosTlsBackendStatus::CaParseFailed: return "CaParseFailed";
    case GxosTlsBackendStatus::CaParsed: return "CaParsed";
    case GxosTlsBackendStatus::HostnameValidationReady: return "HostnameValidationReady";
    case GxosTlsBackendStatus::ReadyForLocalHandshake: return "ReadyForLocalHandshake";
    case GxosTlsBackendStatus::ReadyForValidatedNavigation: return "ReadyForValidatedNavigation";
    case GxosTlsBackendStatus::Error: return "Error";
    default: return "Unknown";
    }
}

bool gxos_tls_backend_available()
{
    const GxosTlsBackendStatus status = gxos_tls_backend_info().status;
    return status == GxosTlsBackendStatus::ReadyForLocalHandshake ||
        status == GxosTlsBackendStatus::ReadyForValidatedNavigation;
}

GxosTlsBackendInfo gxos_tls_backend_info()
{
    return make_backend_info();
}

GxosTlsMbedTlsImportInfo gxos_tls_mbedtls_import_info()
{
    return make_mbedtls_import_info();
}

const char* gxos_ca_store_status_name(GxosCaStoreStatus status)
{
    switch (status) {
    case GxosCaStoreStatus::Missing: return "Missing";
    case GxosCaStoreStatus::Loaded: return "Loaded";
    case GxosCaStoreStatus::TooLarge: return "TooLarge";
    case GxosCaStoreStatus::ReadError: return "ReadError";
    case GxosCaStoreStatus::ParseUnsupported: return "ParseUnsupported";
    case GxosCaStoreStatus::Invalid: return "Invalid";
    default: return "Unknown";
    }
}

const char* gxos_ca_parse_status_name(GxosCaParseStatus status)
{
    switch (status) {
    case GxosCaParseStatus::NotApplicable: return "NotApplicable";
    case GxosCaParseStatus::NotAttempted: return "NotAttempted";
    case GxosCaParseStatus::SourceMissing: return "SourceMissing";
    case GxosCaParseStatus::ConfigMissing: return "ConfigMissing";
    case GxosCaParseStatus::Parsed: return "Parsed";
    case GxosCaParseStatus::ParseError: return "ParseError";
    default: return "Unknown";
    }
}

const char* gxos_ca_manifest_status_name(GxosCaManifestStatus status)
{
    switch (status) {
    case GxosCaManifestStatus::NotApplicable: return "NotApplicable";
    case GxosCaManifestStatus::Missing: return "Missing";
    case GxosCaManifestStatus::Loaded: return "Loaded";
    case GxosCaManifestStatus::TooLarge: return "TooLarge";
    case GxosCaManifestStatus::ReadError: return "ReadError";
    case GxosCaManifestStatus::Invalid: return "Invalid";
    default: return "Unknown";
    }
}

bool gxos_ca_store_load_once()
{
#if defined(GXOS_BARE_METAL)
    BareMetalCaStoreState& state = ca_store_state();
    if (state.attempted) {
        return state.info.status == GxosCaStoreStatus::Loaded &&
            state.info.parseStatus == GxosCaParseStatus::Parsed;
    }
    state.attempted = true;
    const BareMetalHttpsPolicyConfigInfo config = bare_metal_https_policy_config_info();
    const GxosValidatedHttpsPolicyState selectedPolicyState =
        config.explicitSelection ? config.selectedState : GxosValidatedHttpsPolicyState::Disabled;
    const char* activeCaBundlePath = selected_ca_bundle_path_for_policy(selectedPolicyState);
    const char* activeManifestPath = selected_ca_bundle_manifest_path_for_policy(selectedPolicyState);
    const char* activeCompatManifestPath = compat_ca_bundle_manifest_path_for_policy(selectedPolicyState);
    const char* activeTrustProfilePath = selected_trust_profile_path_for_policy(selectedPolicyState);
    const char* activeCompatTrustProfilePath = compat_trust_profile_path_for_policy(selectedPolicyState);
    const char* activeCaBundleReadPath = activeCaBundlePath;
    reset_ca_manifest_info(state, activeManifestPath);

    kernel::vfs::FileInfo info{};
    kernel::vfs::Status statStatus = kernel::vfs::VFS_ERR_INVALID;
    activeCaBundleReadPath = fallback_path_if_missing(
        activeCaBundlePath,
        compat_ca_bundle_path_for_policy(selectedPolicyState),
        &info,
        &statStatus);
    if (statStatus == kernel::vfs::VFS_ERR_NOT_FOUND ||
        statStatus == kernel::vfs::VFS_ERR_NOT_MOUNT) {
        state.info = {
            GxosCaStoreStatus::Missing,
            GxosCaParseStatus::NotAttempted,
            0,
            0,
            0,
            false,
            activeCaBundlePath,
            policy_state_supports_user_trust(selectedPolicyState)
                ? "Root CA bundle not found at /config/certs/ca-bundle.pem."
                : "Root CA bundle not found at /certs/ca-bundle.pem.",
            state.info.manifest
        };
        return false;
    }
    if (statStatus != kernel::vfs::VFS_OK) {
        state.info = {
            GxosCaStoreStatus::ReadError,
            GxosCaParseStatus::NotAttempted,
            0,
            0,
            0,
            false,
            activeCaBundlePath,
            "Could not stat the root CA bundle through the VFS.",
            state.info.manifest
        };
        return false;
    }
    if (info.type != kernel::vfs::FILE_TYPE_REGULAR) {
        state.info = {
            GxosCaStoreStatus::Invalid,
            GxosCaParseStatus::NotAttempted,
            0,
            0,
            0,
            false,
            activeCaBundlePath,
            "Root CA bundle path does not point to a regular file.",
            state.info.manifest
        };
        return false;
    }
    if (info.size == 0) {
        state.info = {
            GxosCaStoreStatus::Invalid,
            GxosCaParseStatus::NotAttempted,
            0,
            0,
            0,
            false,
            activeCaBundlePath,
            "Root CA bundle is empty.",
            state.info.manifest
        };
        return false;
    }
    if (info.size > static_cast<uint64_t>(kGxosMaxCaStoreBytes)) {
        state.info = {
            GxosCaStoreStatus::TooLarge,
            GxosCaParseStatus::NotAttempted,
            0,
            0,
            0,
            false,
            activeCaBundlePath,
            "Root CA bundle exceeds the 512 KiB safety cap.",
            state.info.manifest
        };
        return false;
    }

    const int32_t bytesRead = kernel::vfs::read_file(
        activeCaBundleReadPath,
        runtime_state().bytes,
        static_cast<uint32_t>(kGxosMaxCaStoreBytes));
    if (bytesRead < 0 || static_cast<uint64_t>(bytesRead) != info.size) {
        state.info = {
            GxosCaStoreStatus::ReadError,
            GxosCaParseStatus::NotAttempted,
            0,
            0,
            0,
            false,
            activeCaBundlePath,
            "Root CA bundle read did not complete successfully.",
            state.info.manifest
        };
        return false;
    }

    const size_t loaded = static_cast<size_t>(bytesRead);
    runtime_state().bytes[loaded] = 0;
    const bool testOnlyFixture = is_smoke_only_ca_fixture(runtime_state().bytes, loaded);
    const size_t pemBegins = count_token_occurrences(runtime_state().bytes, loaded, "-----BEGIN CERTIFICATE-----");
    const size_t pemEnds = count_token_occurrences(runtime_state().bytes, loaded, "-----END CERTIFICATE-----");
    if (pemBegins == 0 || pemBegins != pemEnds ||
        !buffer_contains_token(runtime_state().bytes, loaded, "-----BEGIN CERTIFICATE-----") ||
        !buffer_contains_token(runtime_state().bytes, loaded, "-----END CERTIFICATE-----")) {
        state.info = {
            GxosCaStoreStatus::Invalid,
            GxosCaParseStatus::NotAttempted,
            loaded,
            pemBegins,
            0,
            testOnlyFixture,
            activeCaBundlePath,
            "Root CA bundle does not look like a PEM certificate bundle.",
            state.info.manifest
        };
        return false;
    }

    load_selected_ca_bundle_manifest(state, activeManifestPath, activeCompatManifestPath);
    load_selected_ca_bundle_trust_profile(state, activeTrustProfilePath, activeCompatTrustProfilePath);

    if (state.info.manifest.status == GxosCaManifestStatus::Loaded &&
        (state.info.manifest.pemBytes != loaded || state.info.manifest.rootCount != pemBegins)) {
        copy_text(state.manifestError, sizeof(state.manifestError),
            "CA bundle manifest byte or PEM certificate count does not match the loaded bundle.");
        state.info.manifest.status = GxosCaManifestStatus::Invalid;
        state.info.manifest.error = state.manifestError;
        state.info = {
            GxosCaStoreStatus::Loaded,
            GxosCaParseStatus::ParseError,
            loaded,
            pemBegins,
            0,
            testOnlyFixture,
            activeCaBundlePath,
            state.manifestError,
            state.info.manifest
        };
        return false;
    }

    const GxosTlsMbedTlsImportInfo importInfo = make_mbedtls_import_info();
    if (!importInfo.sourcePresent || !importInfo.sourceReadyForCompile) {
        state.info = {
            GxosCaStoreStatus::Loaded,
            GxosCaParseStatus::SourceMissing,
            loaded,
            pemBegins,
            0,
            testOnlyFixture,
            activeCaBundlePath,
            "Root CA bundle is loaded, but the Mbed TLS 4.x source import is incomplete so X.509 parsing cannot begin.",
            state.info.manifest
        };
        return true;
    }
    if (!importInfo.configPresent || !importInfo.cryptoConfigPresent) {
        state.info = {
            GxosCaStoreStatus::Loaded,
            GxosCaParseStatus::ConfigMissing,
            loaded,
            pemBegins,
            0,
            testOnlyFixture,
            activeCaBundlePath,
            "Root CA bundle is loaded, but the guideXOS Mbed TLS 4.x config pair is incomplete so X.509 parsing cannot begin.",
            state.info.manifest
        };
        return true;
    }
#if GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
    const GxosTlsRuntimeHookInfo hooks = gxos_tls_runtime_hook_info();
    if (!hook_ready(hooks.allocatorStatus)) {
        state.info = {
            GxosCaStoreStatus::Loaded,
            GxosCaParseStatus::ParseError,
            loaded,
            pemBegins,
            0,
            testOnlyFixture,
            activeCaBundlePath,
            hooks.allocatorDetail,
            state.info.manifest
        };
        return false;
    }
    if (!hook_ready(hooks.rngCallbackStatus)) {
        state.info = {
            GxosCaStoreStatus::Loaded,
            GxosCaParseStatus::ParseError,
            loaded,
            pemBegins,
            0,
            testOnlyFixture,
            activeCaBundlePath,
            hooks.rngDetail,
            state.info.manifest
        };
        return false;
    }
    if (!hook_ready(hooks.timeCallbackStatus)) {
        state.info = {
            GxosCaStoreStatus::Loaded,
            GxosCaParseStatus::ParseError,
            loaded,
            pemBegins,
            0,
            testOnlyFixture,
            activeCaBundlePath,
            hooks.timeDetail,
            state.info.manifest
        };
        return false;
    }
    if (!ensure_psa_initialized()) {
        state.info = {
            GxosCaStoreStatus::Loaded,
            GxosCaParseStatus::ParseError,
            loaded,
            pemBegins,
            0,
            testOnlyFixture,
            activeCaBundlePath,
            runtime_state().psaDetail,
            state.info.manifest
        };
        return false;
    }

    if (compute_loaded_ca_bundle_sha256(runtime_state().bytes, loaded, state.computedSha256, sizeof(state.computedSha256))) {
        state.info.manifest.computedSha256 = state.computedSha256;
        if (state.info.manifest.status == GxosCaManifestStatus::Loaded &&
            state.info.manifest.manifestSha256 &&
            text_equals(state.info.manifest.manifestSha256, state.info.manifest.computedSha256)) {
            state.info.manifest.hashMatch = true;
            state.info.manifest.error = nullptr;
        } else if (state.info.manifest.status == GxosCaManifestStatus::Loaded) {
            state.info.manifest.hashMatch = false;
            copy_text(state.manifestError, sizeof(state.manifestError),
                "CA bundle manifest sha256 does not match the loaded PEM bytes.");
            state.info.manifest.error = state.manifestError;
        }
    } else {
        copy_text(state.manifestError, sizeof(state.manifestError),
            "Runtime SHA-256 verification for the loaded CA bundle is unavailable.");
        state.info.manifest.error = state.manifestError;
    }

    BareMetalTlsRuntimeState& runtime = runtime_state();
    mbedtls_x509_crt_free(&runtime.caChain);
    mbedtls_x509_crt_init(&runtime.caChain);

    const size_t inputCertCount = pemBegins;
    size_t parsedCount = 0;
    size_t skippedCount = 0;
    int firstErrorCode = 0;
    size_t firstErrorIndex = 0;

    mbedtls_x509_crt_free(&runtime.caChain);
    mbedtls_x509_crt_init(&runtime.caChain);

    for (size_t certIndex = 0; certIndex < inputCertCount; ++certIndex) {
        int certParseResult = 0;
        size_t certBytes = 0;
        size_t certCount = 0;
        const bool certParsed = parse_single_certificate_from_pem(
            runtime.bytes,
            loaded,
            certIndex,
            runtime.pemScratch,
            sizeof(runtime.pemScratch),
            &certParseResult,
            &certBytes,
            &certCount);
        if (!certParsed) {
            ++skippedCount;
            if (firstErrorCode == 0) {
                firstErrorCode = certParseResult;
                firstErrorIndex = certIndex;
            }
            continue;
        }

        const uint8_t* blockStart = nullptr;
        size_t blockLen = 0;
        if (!extract_pem_block(runtime.bytes, loaded, certIndex, &blockStart, &blockLen)) {
            ++skippedCount;
            if (firstErrorCode == 0) {
                firstErrorCode = -1;
                firstErrorIndex = certIndex;
            }
            continue;
        }

        if (blockLen + 1 > sizeof(runtime.pemScratch)) {
            ++skippedCount;
            if (firstErrorCode == 0) {
                firstErrorCode = -2;
                firstErrorIndex = certIndex;
            }
            continue;
        }
        for (size_t i = 0; i < blockLen; ++i) {
            runtime.pemScratch[i] = static_cast<char>(blockStart[i]);
        }
        runtime.pemScratch[blockLen] = '\0';

        const int appendResult = mbedtls_x509_crt_parse(
            &runtime.caChain,
            reinterpret_cast<const unsigned char*>(runtime.pemScratch),
            blockLen + 1);
        if (appendResult != 0) {
            ++skippedCount;
            if (firstErrorCode == 0) {
                firstErrorCode = appendResult;
                firstErrorIndex = certIndex;
            }
            continue;
        }

        parsedCount = count_ca_chain(&runtime.caChain);
    }

    if (skippedCount > 0) {
        mbedtls_x509_crt_free(&runtime.caChain);
        mbedtls_x509_crt_init(&runtime.caChain);
        state.info = {
            GxosCaStoreStatus::Loaded,
            GxosCaParseStatus::ParseError,
            loaded,
            pemBegins,
            parsedCount,
            testOnlyFixture,
            activeCaBundlePath,
            "CA bundle rejected because one or more certificates were unsupported or malformed; filtered trust parsing is disabled.",
            state.info.manifest
        };
        return false;
    }

    if (parsedCount == 0) {
        mbedtls_x509_crt_free(&runtime.caChain);
        mbedtls_x509_crt_init(&runtime.caChain);
        state.info = {
            GxosCaStoreStatus::Loaded,
            GxosCaParseStatus::ParseError,
            loaded,
            pemBegins,
            0,
            testOnlyFixture,
            activeCaBundlePath,
            firstErrorCode == MBEDTLS_ERR_ASN1_ALLOC_FAILED
                ? "Mbed TLS rejected the root CA bundle during X.509 parsing due to arena exhaustion."
                : "Mbed TLS rejected the root CA bundle during X.509 parsing.",
            state.info.manifest
        };
        return false;
    }

    state.info = {
        GxosCaStoreStatus::Loaded,
        GxosCaParseStatus::Parsed,
        loaded,
        pemBegins,
        parsedCount,
        testOnlyFixture,
        activeCaBundlePath,
        skippedCount > 0
            ? "Root CA bundle parsed with filtered fallback; unsupported certificates were skipped while preserving fail-closed validation."
            : (testOnlyFixture
            ? "Root CA bundle loaded once and parsed successfully through Mbed TLS (smoke-only test fixture; not production trust)."
            : (state.info.manifest.hashMatch
                ? "Root CA bundle manifest matched the loaded PEM bytes and the CA bundle parsed successfully through Mbed TLS."
                    : "Root CA bundle loaded once and parsed successfully through Mbed TLS.")),
        state.info.manifest
    };
    return true;
#else
    state.info = {
        GxosCaStoreStatus::Loaded,
        GxosCaParseStatus::ParseError,
        loaded,
        pemBegins,
        0,
        testOnlyFixture,
        activeCaBundlePath,
        "Root CA bundle is loaded, but the Mbed TLS runtime-linked parser subset is unavailable in this build.",
        state.info.manifest
    };
    return false;
#endif
#else
    return true;
#endif
}

#if defined(GXOS_BARE_METAL) && GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED && \
    defined(GXOS_NAVIGATOR_NAVHTTPS24_G5_CANDIDATE_QUALIFICATION_ACTIVE)
namespace {
constexpr const char* kNavhttps24RootSha256 = "018e13f0772532cf809bd1b17281867283fc48c6e13be9c69812854a490c1b05";
constexpr const char* kNavhttps24BundleSha256 = "05161ad2ac04a0df956ef803e127aa877cc5131e0a727ed8e5de43f02e8868c4";
constexpr const char* kNavhttps24QualificationManifestSha256 = "9b13087e2e8d49f18f6e6f97ed7727feb5d863d37ffc52e269d5f2e60f685c27";
constexpr const char* kNavhttps24G3RootSha256 = "31ad6648f8104138c738f39ea4320133393e3a18cc02296ef97c2ac9ef6731d0";
constexpr const int64_t kNavhttps24ValidUnixTime = 1795089600;
constexpr const int64_t kNavhttps24FutureUnixTime = 1794614399;
static int64_t g_navhttps24EvaluationUnixTime = kNavhttps24ValidUnixTime;

int64_t navhttps24_time_callback(int64_t* timer)
{
    if (timer) *timer = g_navhttps24EvaluationUnixTime;
    return g_navhttps24EvaluationUnixTime;
}

bool navhttps24_hash_bytes(const uint8_t* bytes, size_t length, char output[65])
{
    uint8_t digest[32] = {};
    size_t digestLength = 0;
    if (!bytes || !output || psa_hash_compute(PSA_ALG_SHA_256, bytes, length,
            digest, sizeof(digest), &digestLength) != PSA_SUCCESS || digestLength != sizeof(digest)) {
        if (output) output[0] = '\0';
        return false;
    }
    bytes_to_lower_hex(digest, sizeof(digest), output, 65u);
    return true;
}

bool navhttps24_read_pinned_fixture(const char* path, const char* expectedSha256,
                                    uint8_t** bytes, size_t* byteCount)
{
    if (!path || !expectedSha256 || !bytes || !byteCount) return false;
    kernel::vfs::FileInfo info{};
    if (kernel::vfs::stat(path, &info) != kernel::vfs::VFS_OK ||
        info.type != kernel::vfs::FILE_TYPE_REGULAR || info.size == 0 ||
        info.size >= sizeof(runtime_state().pemScratch)) return false;
    const int32_t read = kernel::vfs::read_file(path,
        reinterpret_cast<uint8_t*>(runtime_state().pemScratch),
        static_cast<uint32_t>(sizeof(runtime_state().pemScratch) - 1u));
    if (read <= 0 || static_cast<uint64_t>(read) != info.size) return false;
    runtime_state().pemScratch[read] = '\0';
    char foundSha256[65] = {};
    if (!navhttps24_hash_bytes(reinterpret_cast<const uint8_t*>(runtime_state().pemScratch),
            static_cast<size_t>(read), foundSha256) || !text_equals(foundSha256, expectedSha256)) return false;
    *bytes = reinterpret_cast<uint8_t*>(runtime_state().pemScratch);
    *byteCount = static_cast<size_t>(read);
    return true;
}

bool navhttps24_read_pinned_manifest()
{
    constexpr const char* path = "/certs/navhttps24-candidate-manifest.json";
    BareMetalCaStoreState& state = ca_store_state();
    kernel::vfs::FileInfo info{};
    if (kernel::vfs::stat(path, &info) != kernel::vfs::VFS_OK ||
        info.type != kernel::vfs::FILE_TYPE_REGULAR || info.size == 0 ||
        info.size > kGxosMaxCaManifestBytes) return false;
    const int32_t read = kernel::vfs::read_file(path, state.manifestBytes,
        static_cast<uint32_t>(kGxosMaxCaManifestBytes));
    if (read <= 0 || static_cast<uint64_t>(read) != info.size) return false;
    char foundSha256[65] = {};
    return navhttps24_hash_bytes(state.manifestBytes, static_cast<size_t>(read), foundSha256) &&
        text_equals(foundSha256, kNavhttps24QualificationManifestSha256);
}

bool navhttps24_anchor_sha256(const mbedtls_x509_crt* trust, char output[65])
{
    return trust && trust->raw.p && trust->raw.len &&
        navhttps24_hash_bytes(trust->raw.p, trust->raw.len, output);
}

bool navhttps24_verify_case(const char* caseName, const char* path, const char* fileSha256,
                            mbedtls_x509_crt* trust, const char* hostname,
                            int64_t evaluationTime, bool expectSuccess,
                            uint32_t requiredFlags, const char* expectedAnchorSha256,
                            uint32_t* outputFlags)
{
    mbedtls_x509_crt chain;
    uint8_t* fixtureBytes = nullptr;
    size_t fixtureByteCount = 0;
    uint32_t flags = 0;
    char anchorSha256[65] = {};
    bool pass = false;
    int parseResult = -1;
    int verifyResult = -1;
    mbedtls_x509_crt_init(&chain);
    const bool fixtureReady = navhttps24_read_pinned_fixture(path, fileSha256,
        &fixtureBytes, &fixtureByteCount);
    if (fixtureReady && navhttps24_anchor_sha256(trust, anchorSha256)) {
        parseResult = mbedtls_x509_crt_parse(&chain, fixtureBytes, fixtureByteCount + 1u);
        if (parseResult == 0) {
            g_navhttps24EvaluationUnixTime = evaluationTime;
            mbedtls_platform_set_time(navhttps24_time_callback);
            verifyResult = mbedtls_x509_crt_verify_with_profile(&chain, trust, nullptr,
                &mbedtls_x509_crt_profile_default, hostname, &flags, nullptr, nullptr);
            mbedtls_platform_set_time(gxos_mbedtls_time_callback);
            pass = expectSuccess ? (verifyResult == 0 && flags == 0)
                : ((verifyResult != 0 || flags != 0) &&
                    ((flags & requiredFlags) == requiredFlags));
            if (expectedAnchorSha256 && !text_equals(anchorSha256, expectedAnchorSha256)) pass = false;
        }
    }
    if (outputFlags) *outputFlags = flags;
    kernel::serial::puts("[NAVHTTPS24-GUEST] case=");
    kernel::serial::puts(caseName);
    kernel::serial::puts(" result=");
    kernel::serial::puts(pass ? "PASS" : "FAIL");
    kernel::serial::puts(" verify_result=");
    kernel::serial::put_hex32(static_cast<uint32_t>(verifyResult));
    kernel::serial::puts(" verify_flags=0x");
    kernel::serial::put_hex32(flags);
    kernel::serial::puts(" anchor_sha256=");
    kernel::serial::puts(anchorSha256[0] ? anchorSha256 : "unavailable");
    kernel::serial::puts("\n");
    mbedtls_x509_crt_free(&chain);
    return pass;
}
}

bool gxos_tls_navhttps24_candidate_qualification_run()
{
    gxos_ca_store_load_once();
    BareMetalCaStoreState& state = ca_store_state();
    BareMetalTlsRuntimeState& runtime = runtime_state();
    const GxosValidatedHttpsPolicyInfo policy = gxos_validated_https_policy_info();
    char rootSha256[65] = {};
    const bool candidateIdentity = state.info.status == GxosCaStoreStatus::Loaded &&
        state.info.parseStatus == GxosCaParseStatus::Parsed &&
        state.info.parsedCertificateCount == 1 && state.info.manifest.rootCount == 1 &&
        state.info.manifest.status == GxosCaManifestStatus::Loaded &&
        state.info.manifest.hashMatch && !state.info.manifest.productionReady &&
        !state.info.manifest.testOnly && state.info.manifest.bundleType &&
        text_equals(state.info.manifest.bundleType, "shipped-root-candidate") &&
        state.info.manifest.rotationId &&
        text_equals(state.info.manifest.rotationId, "navhttps24-digicert-g5") &&
        state.computedSha256[0] && text_equals(state.computedSha256, kNavhttps24BundleSha256) &&
        count_ca_chain(&runtime.caChain) == 1 &&
        navhttps24_anchor_sha256(&runtime.caChain, rootSha256) &&
        text_equals(rootSha256, kNavhttps24RootSha256) &&
        state.trustProfilePresent && state.trustProfileValid &&
        text_equals(state.trustProfileClass, "candidate") &&
        text_equals(state.trustProfileId, "navigator-candidate-navhttps24-digicert-g5") &&
        text_equals(state.trustProfileClockAssurance, "authenticated-fresh-rollback-protected-required") &&
        text_equals(state.trustProfileApprovalState, "pending") &&
        text_equals(state.trustProfileAuthorizationEvidence, "none") &&
        !state.trustProfileApprovalAuthenticated &&
        state.trustProfileHasNavhttps24ManifestSha256 &&
        state.trustProfileNavhttps24RestrictionsExact &&
        text_equals(state.trustProfileNavhttps24ManifestSha256, kNavhttps24QualificationManifestSha256) &&
        navhttps24_read_pinned_manifest();
    const bool authorizationBoundary = policy.selectedState == GxosValidatedHttpsPolicyState::PublicPilotCandidate &&
        policy.state == GxosValidatedHttpsPolicyState::Disabled && !policy.publicHttpsPilotRequested &&
        !policy.broadPublicHttpsEnabled && !policy.validatedNavigationEnabled && !policy.productionReady;
    kernel::serial::puts("[NAVHTTPS24-GUEST] transport=offline test_context=disabled-candidate-qualification\n");
    kernel::serial::puts("[NAVHTTPS24-GUEST] candidate_root_sha256=");
    kernel::serial::puts(rootSha256[0] ? rootSha256 : "unavailable");
    kernel::serial::puts("\n[NAVHTTPS24-GUEST] manifest_sha256=");
    kernel::serial::puts(state.trustProfileNavhttps24ManifestSha256[0]
        ? state.trustProfileNavhttps24ManifestSha256 : "unavailable");
    kernel::serial::puts("\n[NAVHTTPS24-GUEST] profile_class=");
    kernel::serial::puts(state.trustProfileClass[0] ? state.trustProfileClass : "unavailable");
    kernel::serial::puts("\n[NAVHTTPS24-GUEST] time_assurance_scope=offline-certificate-validity-test-only;not-clock-evidence-or-authorization\n");
    kernel::serial::puts("[NAVHTTPS24-GUEST] identity_and_integrity=");
    kernel::serial::puts(candidateIdentity ? "PASS\n" : "FAIL\n");
    kernel::serial::puts("[NAVHTTPS24-GUEST] public_authorization_boundary=");
    kernel::serial::puts(authorizationBoundary ? "PASS\n" : "FAIL\n");
    if (!candidateIdentity || !authorizationBoundary || !ensure_psa_initialized()) {
        kernel::serial::puts("[NAVHTTPS24-GUEST] result=FAIL cases=0/10\n");
        return false;
    }

    bool passed = true;
    uint32_t flags = 0;
    mbedtls_x509_crt g3Trust;
    mbedtls_x509_crt_init(&g3Trust);
    uint8_t* g3Bytes = nullptr;
    size_t g3ByteCount = 0;
    const bool g3Ready = navhttps24_read_pinned_fixture(
        "/certs/navhttps24-global-root-g3.pem",
        "1914cd2d4cde263315f9e32c7683fc0e1b921919ad12b256d49bf782011c03cc",
        &g3Bytes, &g3ByteCount) &&
        mbedtls_x509_crt_parse(&g3Trust, g3Bytes, g3ByteCount + 1u) == 0;
    char g3Sha256[65] = {};
    const bool g3Identity = g3Ready && navhttps24_anchor_sha256(&g3Trust, g3Sha256) &&
        text_equals(g3Sha256, kNavhttps24G3RootSha256);
#define NAV24_CASE(n, p, h, host, tm, ok, req, anchor) \
    do { const bool one = navhttps24_verify_case(n, p, h, \
        text_equals(anchor, kNavhttps24G3RootSha256) ? &g3Trust : &runtime.caChain, \
        host, tm, ok, req, anchor, &flags); passed = one && passed; } while (0)
    NAV24_CASE("valid-exact-g5-anchor-correct-hostname", "/certs/navhttps24-g5-self-signed-path.pem",
        "19bee1bcd5609bc62b369a42165370aa9b97bbd35161f58881fef58171abdcdd",
        "digicert-tls-ecc-p384-root-g5.chain-demos.digicert.com", kNavhttps24ValidUnixTime, true, 0, kNavhttps24RootSha256);
    NAV24_CASE("wrong-hostname", "/certs/navhttps24-g5-self-signed-path.pem",
        "19bee1bcd5609bc62b369a42165370aa9b97bbd35161f58881fef58171abdcdd",
        "wrong.example", kNavhttps24ValidUnixTime, false, MBEDTLS_X509_BADCERT_CN_MISMATCH, kNavhttps24RootSha256);
    NAV24_CASE("expired-public-leaf", "/certs/navhttps24-expired_g5_chain.pem",
        "712a122c72de097391abf703e777ca28cbac135622c6e6c60c214db9b8041e8d",
        "digicert-tls-ecc-p384-root-g5-expired.chain-demos.digicert.com", kNavhttps24ValidUnixTime, false, MBEDTLS_X509_BADCERT_EXPIRED, kNavhttps24RootSha256);
    NAV24_CASE("future-dated-public-leaf", "/certs/navhttps24-g5-self-signed-path.pem",
        "19bee1bcd5609bc62b369a42165370aa9b97bbd35161f58881fef58171abdcdd",
        "digicert-tls-ecc-p384-root-g5.chain-demos.digicert.com", kNavhttps24FutureUnixTime, false, MBEDTLS_X509_BADCERT_FUTURE, kNavhttps24RootSha256);
    NAV24_CASE("missing-intermediate", "/certs/navhttps24-leaf-only-chain.pem",
        "9a2fb9481215b3f56e6717f4cf33e4094bf1ba49017c82909715a90500dd470a",
        "digicert-tls-ecc-p384-root-g5.chain-demos.digicert.com", kNavhttps24ValidUnixTime, false, MBEDTLS_X509_BADCERT_NOT_TRUSTED, kNavhttps24RootSha256);
    NAV24_CASE("modified-leaf-signature-synthetic", "/certs/navhttps24-tampered_leaf_chain.pem",
        "77255b9436bc88769740f561595d72e8f11272803ad4d7e7c0058e3ec4d44547",
        "digicert-tls-ecc-p384-root-g5.chain-demos.digicert.com", kNavhttps24ValidUnixTime, false, 0, kNavhttps24RootSha256);
    NAV24_CASE("invalid-intermediate-signature-synthetic", "/certs/navhttps24-tampered_issuing_ca_chain.pem",
        "67dcb4b658898cd5b6383c076decb7a4441c6bd14f3fa83b5ed1b7a372744e42",
        "digicert-tls-ecc-p384-root-g5.chain-demos.digicert.com", kNavhttps24ValidUnixTime, false, 0, kNavhttps24RootSha256);
    NAV24_CASE("incorrect-g3-anchor-for-exact-g5-path", "/certs/navhttps24-g5-self-signed-path.pem",
        "19bee1bcd5609bc62b369a42165370aa9b97bbd35161f58881fef58171abdcdd",
        "digicert-tls-ecc-p384-root-g5.chain-demos.digicert.com", kNavhttps24ValidUnixTime, false, 0, kNavhttps24G3RootSha256);
    passed = g3Identity && passed;
    NAV24_CASE("cross-signed-alternate-with-exact-g5-anchor", "/certs/navhttps24-global-g3-cross-signed-path.pem",
        "ec6241a29684ccf5baeef3e3ebe28c75b72616e5b6d196e7a13603f7597be987",
        "digicert-tls-ecc-p384-root-g5.chain-demos.digicert.com", kNavhttps24ValidUnixTime, true, 0, kNavhttps24RootSha256);
    NAV24_CASE("cross-signed-alternate-with-explicit-g3-anchor", "/certs/navhttps24-global-g3-cross-signed-path.pem",
        "ec6241a29684ccf5baeef3e3ebe28c75b72616e5b6d196e7a13603f7597be987",
        "digicert-tls-ecc-p384-root-g5.chain-demos.digicert.com", kNavhttps24ValidUnixTime, true, 0, kNavhttps24G3RootSha256);
#undef NAV24_CASE
    mbedtls_x509_crt_free(&g3Trust);
    kernel::serial::puts("[NAVHTTPS24-GUEST] candidate_enabled=no production_approved=no public_https_enabled=no general_public_browsing=no plaintext_fallback=no\n");
    kernel::serial::puts("[NAVHTTPS24-GUEST] result=");
    kernel::serial::puts(passed ? "PASS cases=10/10\n" : "FAIL cases=0/10\n");
    return passed;
}
#endif

GxosCaStoreInfo gxos_ca_store_info()
{
#if defined(GXOS_BARE_METAL)
    gxos_ca_store_load_once();
    return ca_store_state().info;
#else
    static const GxosCaStoreInfo info = {
        GxosCaStoreStatus::Loaded,
        GxosCaParseStatus::NotApplicable,
        0,
        0,
        0,
        false,
        kHostedCaBundlePath,
        nullptr,
        {
            GxosCaManifestStatus::NotApplicable,
            "(not applicable in hosted Schannel mode)",
            0,
            false,
            nullptr,
            nullptr,
            nullptr,
            nullptr,
            nullptr,
            0,
            0,
            false,
            false,
            false,
            nullptr
        }
    };
    return info;
#endif
}

const char* gxos_trust_store_source_name(GxosTrustStoreSource source)
{
    switch (source) {
    case GxosTrustStoreSource::None: return "None";
    case GxosTrustStoreSource::SmokeFixtureTrust: return "SmokeFixtureTrust";
    case GxosTrustStoreSource::UserProvidedTrustStore: return "UserProvidedTrustStore";
    case GxosTrustStoreSource::ProductionPublicProbeTrust: return "ProductionPublicProbeTrust";
    case GxosTrustStoreSource::ShippedRootCandidate: return "ShippedRootCandidate";
    case GxosTrustStoreSource::ProductionRootStore: return "ProductionRootStore";
    case GxosTrustStoreSource::WindowsSystemTrustStore: return "WindowsSystemTrustStore";
    default: return "Unknown";
    }
}

const char* gxos_trust_store_policy_state_name(GxosTrustStorePolicyState state)
{
    switch (state) {
    case GxosTrustStorePolicyState::NoTrustStore: return "NoTrustStore";
    case GxosTrustStorePolicyState::ProductionTrustStoreUnavailable: return "ProductionTrustStoreUnavailable";
    case GxosTrustStorePolicyState::TrustStoreMalformed: return "TrustStoreMalformed";
    case GxosTrustStorePolicyState::TrustStoreParsed: return "TrustStoreParsed";
    default: return "Unknown";
    }
}

GxosTrustStorePolicyInfo gxos_tls_trust_store_policy_info()
{
    return make_trust_store_policy_info();
}

const char* gxos_validated_https_policy_state_name(GxosValidatedHttpsPolicyState state)
{
    switch (state) {
    case GxosValidatedHttpsPolicyState::Disabled: return "Disabled";
    case GxosValidatedHttpsPolicyState::LocalSmokeOnly: return "LocalSmokeOnly";
    case GxosValidatedHttpsPolicyState::ControlledQualification: return "ControlledQualification";
    case GxosValidatedHttpsPolicyState::UserTrustStoreDevMode: return "UserTrustStoreDevMode";
    case GxosValidatedHttpsPolicyState::PublicPilotCandidate: return "PublicPilotCandidate";
    case GxosValidatedHttpsPolicyState::ProductionValidated: return "ProductionValidated";
    default: return "Unknown";
    }
}

const char* gxos_tls_revocation_status_name(GxosRevocationStatus status)
{
    switch (status) {
    case GxosRevocationStatus::NotRequired: return "NotRequired";
    case GxosRevocationStatus::Good: return "GOOD";
    case GxosRevocationStatus::Revoked: return "REVOKED";
    case GxosRevocationStatus::Unknown: return "UNKNOWN";
    case GxosRevocationStatus::Invalid: return "INVALID";
    case GxosRevocationStatus::Unavailable: return "UNAVAILABLE";
    default: return "UNKNOWN";
    }
}

GxosValidatedHttpsPolicyInfo gxos_validated_https_policy_info()
{
    return make_validated_https_policy_info();
}

bool gxos_tls_local_smoke_https_ready()
{
    return compute_local_smoke_https_blocker() == nullptr;
}

const char* gxos_tls_local_smoke_https_blocker_reason()
{
    const char* blocker = compute_local_smoke_https_blocker();
    return blocker ? blocker : "none";
}

const char* gxos_tls_arena_status_name(GxosTlsArenaStatus status)
{
    switch (status) {
    case GxosTlsArenaStatus::NotApplicable: return "NotApplicable";
    case GxosTlsArenaStatus::Pending: return "Pending";
    case GxosTlsArenaStatus::Ready: return "Ready";
    case GxosTlsArenaStatus::Unavailable: return "Unavailable";
    case GxosTlsArenaStatus::Exhausted: return "Exhausted";
    default: return "Unknown";
    }
}

GxosTlsArenaInfo gxos_tls_arena_info()
{
    return make_tls_arena_info();
}

bool gxos_tls_run_phase8j_raw_ecdsa_diagnostics()
{
#if defined(GXOS_BARE_METAL) && GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
    if (!ensure_psa_initialized()) {
        gxos_tls_smoke_debug_trace("phase8j.psa_init.failed", 0);
        return false;
    }

    gxos_tls_smoke_debug_trace_reset();
    gxos_tls_smoke_debug_trace("phase8j.raw.begin", 0);
    gxos_tls_smoke_debug_trace("phase8j.config.nist_optim",
#if defined(MBEDTLS_ECP_NIST_OPTIM)
                               1u
#else
                               0u
#endif
    );
    gxos_tls_smoke_debug_trace("phase8j.config.p256_driver",
#if defined(MBEDTLS_PSA_P256M_DRIVER_ENABLED)
                               1u
#else
                               0u
#endif
    );
    gxos_tls_smoke_debug_trace("phase8j.config.restartable",
#if defined(MBEDTLS_ECP_RESTARTABLE)
                               1u
#else
                               0u
#endif
    );
#if defined(MBEDTLS_ECP_WINDOW_SIZE)
    gxos_tls_smoke_debug_trace("phase8j.config.window_size",
                               static_cast<uint32_t>(MBEDTLS_ECP_WINDOW_SIZE));
#else
    gxos_tls_smoke_debug_trace("phase8j.config.window_size", 0u);
#endif
#if defined(MBEDTLS_ECP_FIXED_POINT_OPTIM)
    gxos_tls_smoke_debug_trace("phase8j.config.fixed_point",
                               static_cast<uint32_t>(MBEDTLS_ECP_FIXED_POINT_OPTIM));
#else
    gxos_tls_smoke_debug_trace("phase8j.config.fixed_point", 0u);
#endif
    gxos_tls_smoke_debug_trace("phase8j.config.mpi_uint_bytes",
                               static_cast<uint32_t>(sizeof(mbedtls_mpi_uint)));

    bool allPassed = true;
    for (size_t i = 0; i < kGxosPhase8jEcdsaVectorCount; ++i) {
        const GxosPhase8jEcdsaVector& vector = kGxosPhase8jEcdsaVectors[i];
        gxos_tls_smoke_debug_trace("phase8j.vector.begin", vector.bits);

        psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
        psa_set_key_type(&attributes,
                         PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_SECP_R1));
        psa_set_key_bits(&attributes, vector.bits);
        psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_VERIFY_HASH);
        psa_set_key_algorithm(&attributes,
                              vector.bits == 256
                                  ? PSA_ALG_ECDSA(PSA_ALG_SHA_256)
                                  : PSA_ALG_ECDSA(PSA_ALG_SHA_384));

        psa_key_id_t key = PSA_KEY_ID_NULL;
        psa_status_t status = psa_import_key(&attributes,
                                              vector.publicKey,
                                              vector.publicKeyLength,
                                              &key);
        gxos_tls_smoke_debug_trace("phase8j.key_import",
                                   static_cast<uint32_t>(status));
        bool vectorPassed = status == PSA_SUCCESS;
        if (vectorPassed) {
            gxos_tls_smoke_debug_trace("phase8j.verify.entry", vector.bits);
            status = psa_verify_hash(key,
                                     psa_get_key_algorithm(&attributes),
                                     vector.hash,
                                     vector.hashLength,
                                     vector.signature,
                                     vector.signatureLength);
            gxos_tls_smoke_debug_trace("phase8j.verify.return",
                                       static_cast<uint32_t>(status));
            vectorPassed = status == PSA_SUCCESS;
            (void) psa_destroy_key(key);
        }

        psa_reset_key_attributes(&attributes);

        uint8_t alteredSignature[96] = {};
        if (vector.signatureLength <= sizeof(alteredSignature)) {
            for (size_t j = 0; j < vector.signatureLength; ++j) {
                alteredSignature[j] = vector.signature[j];
            }
            alteredSignature[vector.signatureLength - 1] ^= 0x01u;

            attributes = PSA_KEY_ATTRIBUTES_INIT;
            psa_set_key_type(&attributes,
                             PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_SECP_R1));
            psa_set_key_bits(&attributes, vector.bits);
            psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_VERIFY_HASH);
            psa_set_key_algorithm(&attributes,
                                  vector.bits == 256
                                      ? PSA_ALG_ECDSA(PSA_ALG_SHA_256)
                                      : PSA_ALG_ECDSA(PSA_ALG_SHA_384));
            key = PSA_KEY_ID_NULL;
            status = psa_import_key(&attributes,
                                    vector.publicKey,
                                    vector.publicKeyLength,
                                    &key);
            if (status == PSA_SUCCESS) {
                status = psa_verify_hash(key,
                                         psa_get_key_algorithm(&attributes),
                                         vector.hash,
                                         vector.hashLength,
                                         alteredSignature,
                                         vector.signatureLength);
                (void) psa_destroy_key(key);
            }
            gxos_tls_smoke_debug_trace("phase8j.verify.altered_return",
                                       static_cast<uint32_t>(status));
            vectorPassed = vectorPassed && status == PSA_ERROR_INVALID_SIGNATURE;
            psa_reset_key_attributes(&attributes);
        } else {
            vectorPassed = false;
        }

        gxos_tls_smoke_debug_trace("phase8j.vector.result",
                                   vectorPassed ? 1u : 0u);
        allPassed = allPassed && vectorPassed;
    }

    gxos_tls_smoke_debug_trace("phase8j.raw.result", allPassed ? 1u : 0u);
    return allPassed;
#else
    return false;
#endif
}

const char* gxos_tls_hook_status_name(GxosTlsHookStatus status)
{
    switch (status) {
    case GxosTlsHookStatus::NotApplicable: return "NotApplicable";
    case GxosTlsHookStatus::Pending: return "Pending";
    case GxosTlsHookStatus::Ready: return "Ready";
    case GxosTlsHookStatus::Unavailable: return "Unavailable";
    case GxosTlsHookStatus::Error: return "Error";
    default: return "Unknown";
    }
}

GxosTlsRuntimeHookInfo gxos_tls_runtime_hook_info()
{
    return make_runtime_hook_info();
}

const char* gxos_psa_rng_last_result_name(GxosPsaRngLastResult result)
{
    switch (result) {
    case GxosPsaRngLastResult::Success: return "Success";
    case GxosPsaRngLastResult::InvalidArgument: return "InvalidArgument";
    case GxosPsaRngLastResult::InsufficientEntropy: return "InsufficientEntropy";
    case GxosPsaRngLastResult::HardwareFailure: return "HardwareFailure";
    default: return "NotAttempted";
    }
}

GxosPsaRngDiagnostics gxos_tls_rng_diagnostics()
{
#if defined(GXOS_BARE_METAL) && GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
    return gxos_psa_rng_diagnostics;
#else
    return {
        0,
        0,
        0,
        0,
        0,
        GxosPsaRngLastResult::NotAttempted
    };
#endif
}

GxosTlsHostnameValidationInfo gxos_tls_hostname_validation_info()
{
    return make_hostname_validation_info();
}

bool gxos_tls_open_http_byte_stream(const char* sniHostname,
                                    GxosTlsByteStream tcpStream,
                                    gxos::web::HttpByteStream* outStream,
                                    GxosTlsLocalHandshakeResult* result)
{
    if (outStream) {
        outStream->context = nullptr;
        outStream->read = nullptr;
        outStream->write = nullptr;
        outStream->close = nullptr;
    }
    zero_local_handshake_result(result);
    if (!result || !outStream || !sniHostname || !sniHostname[0] ||
        !tcpStream.read || !tcpStream.write || !tcpStream.close) {
        if (result) {
            tls_set_transport_status(result, gxos::web::HttpByteStreamTlsStatus::HandshakeFailed,
                "Invalid TLS byte-stream parameters.");
        }
        return false;
    }

    result->attempted = true;
    copy_text(result->sniHost, sizeof(result->sniHost), sniHostname);
    result->tcpConnected = true;
    tls_set_stage(result, "parameter_validation");

#if defined(GXOS_BARE_METAL) && GXOS_TLS_MBEDTLS_RUNTIME_INCLUDED
    const GxosTlsBackendInfo backend = gxos_tls_backend_info();
    tls_set_stage(result, "backend_ready_check");
    if (backend.status != GxosTlsBackendStatus::ReadyForLocalHandshake &&
        backend.status != GxosTlsBackendStatus::ReadyForValidatedNavigation) {
        tls_set_transport_status(result, tls_status_from_backend_status(backend.status),
            backend.error ? backend.error : "Bare-metal TLS backend is unavailable.");
        return false;
    }

    const GxosValidatedHttpsPolicyInfo selectedHttpsPolicy =
        gxos_validated_https_policy_info();
    const bool controlledTimeRequired = selectedHttpsPolicy.selectedState ==
        GxosValidatedHttpsPolicyState::ControlledQualification;
    const bool revocationRequired =
        selectedHttpsPolicy.selectedState == GxosValidatedHttpsPolicyState::PublicPilotCandidate ||
        selectedHttpsPolicy.selectedState == GxosValidatedHttpsPolicyState::ProductionValidated;
    result->timeAssuranceRequired = controlledTimeRequired;
    result->revocationRequired = revocationRequired;
    if (controlledTimeRequired && !tls_controlled_fixture_scope_ready(sniHostname)) {
        result->timeAssuranceFailed = true;
        copy_text(result->timeAssuranceReason, sizeof(result->timeAssuranceReason),
            "controlled-trust-scope-rejected");
        result->verifyFlags = MBEDTLS_X509_BADCERT_OTHER;
        tls_set_transport_status(result,
            gxos::web::HttpByteStreamTlsStatus::CertificateVerifyFailed,
            "Controlled TLS requires the selected fixture trust profile and a .guidexos.test host.");
        return false;
    }

    const GxosTlsRuntimeHookInfo hooks = gxos_tls_runtime_hook_info();
    result->allocatorStatus = hooks.allocatorStatus;
    result->rngCallbackStatus = hooks.rngCallbackStatus;
    result->timeCallbackStatus = hooks.timeCallbackStatus;
    result->psaInitStatus = hooks.psaInitStatus;

    const GxosCaStoreInfo caInfo = gxos_ca_store_info();
    tls_set_stage(result, "ca_ready_check");
    if (caInfo.status != GxosCaStoreStatus::Loaded || caInfo.parseStatus != GxosCaParseStatus::Parsed) {
        tls_set_transport_status(result,
            caInfo.status == GxosCaStoreStatus::Missing
                ? gxos::web::HttpByteStreamTlsStatus::CaMissing
                : gxos::web::HttpByteStreamTlsStatus::CaParseFailed,
            caInfo.error ? caInfo.error : "Root CA bundle is unavailable for TLS byte-stream setup.");
        return false;
    }

    tls_set_stage(result, "psa_ready_check");
    if (!ensure_psa_initialized()) {
        result->psaInitStatus = runtime_state().psaStatus;
        tls_set_transport_status(result, gxos::web::HttpByteStreamTlsStatus::HandshakeFailed,
            runtime_state().psaDetail);
        return false;
    }

    BareMetalTlsRuntimeState& runtime = runtime_state();
    if (revocationRequired) {
        result->timeAssuranceRequired = true;
#if defined(MBEDTLS_X509_CRL_PARSE_C)
        if (!tls_load_navhttps26_crl_bundle(runtime)) {
            result->revocationStatus = runtime.crlLoadStatus;
            copy_text(result->revocationReason, sizeof(result->revocationReason),
                runtime.crlLoadReason);
            result->timeAssuranceFailed = true;
            copy_text(result->timeAssuranceReason, sizeof(result->timeAssuranceReason),
                "production-authenticated-time-not-qualified");
            tls_set_transport_status(result,
                gxos::web::HttpByteStreamTlsStatus::CertificateVerifyFailed,
                "Public HTTPS candidate has no complete, parseable CRL bundle.");
            if (tcpStream.close) tcpStream.close(tcpStream.context);
            return false;
        }
#else
        result->revocationStatus = GxosRevocationStatus::Unavailable;
        copy_text(result->revocationReason, sizeof(result->revocationReason),
            "Mbed TLS CRL parsing is not enabled in this build.");
        tls_set_transport_status(result,
            gxos::web::HttpByteStreamTlsStatus::CertificateVerifyFailed,
            "Public HTTPS candidate has no CRL verification implementation.");
        if (tcpStream.close) tcpStream.close(tcpStream.context);
        return false;
#endif
        if (!tls_public_revocation_time_authority_ready()) {
            result->revocationStatus = GxosRevocationStatus::Unavailable;
            copy_text(result->revocationReason, sizeof(result->revocationReason),
                "CRLs parsed, but production authenticated time and cross-boot rollback assurance are not qualified.");
            result->timeAssuranceFailed = true;
            copy_text(result->timeAssuranceReason, sizeof(result->timeAssuranceReason),
                "production-authenticated-time-not-qualified");
            tls_set_transport_status(result,
                gxos::web::HttpByteStreamTlsStatus::CertificateVerifyFailed,
                "Public HTTPS candidate is blocked until production authenticated time is qualified.");
            if (tcpStream.close) tcpStream.close(tcpStream.context);
            return false;
        }
    }
    GxosTlsHttpByteStreamSession* session =
        static_cast<GxosTlsHttpByteStreamSession*>(mbedtls_calloc(1, sizeof(GxosTlsHttpByteStreamSession)));
    if (!session) {
        tls_set_transport_status(result, gxos::web::HttpByteStreamTlsStatus::HandshakeFailed,
            "TLS byte-stream allocation failed.");
        if (tcpStream.close) tcpStream.close(tcpStream.context);
        return false;
    }

    session->tcpStream = tcpStream;
    session->result = result;
    session->io.stream = tcpStream;
    session->io.result = result;
    session->controlledTimeRequired = controlledTimeRequired;
    session->controlledTimeScopeReady = !controlledTimeRequired ||
        tls_controlled_fixture_scope_ready(sniHostname);
    session->revocationRequired = revocationRequired;
    if (revocationRequired) {
        result->revocationStatus = GxosRevocationStatus::Unknown;
        copy_text(result->revocationReason, sizeof(result->revocationReason),
            "Revocation evidence has not completed certificate-chain verification.");
    }
    mbedtls_ssl_init(&session->ssl);
    mbedtls_ssl_config_init(&session->conf);

    bool success = false;
    int ret = 0;

    do {
        tls_set_stage(result, "config_defaults");
        tls_trace_stage("config_defaults");
        ret = mbedtls_ssl_config_defaults(&session->conf, MBEDTLS_SSL_IS_CLIENT,
                                          MBEDTLS_SSL_TRANSPORT_STREAM,
                                          MBEDTLS_SSL_PRESET_DEFAULT);
        result->sslEndpointMode = MBEDTLS_SSL_IS_CLIENT;
        result->sslTransportMode = MBEDTLS_SSL_TRANSPORT_STREAM;
        result->tlsSetupErrorCode = ret;
        copy_text(result->tlsSetupStep, sizeof(result->tlsSetupStep), "ssl_config_defaults");
        if (ret != 0) {
            result->sslConfigDefaultsStatus = ret;
            tls_set_setup_error(result, ret, "ssl_config_defaults");
            result->mbedtlsError = ret;
            tls_set_transport_status(result, gxos::web::HttpByteStreamTlsStatus::HandshakeFailed,
                "Mbed TLS client config defaults failed for the TLS byte-stream.");
            break;
        }
        result->sslConfigDefaultsStatus = ret;
        result->sslAuthmode = MBEDTLS_SSL_VERIFY_REQUIRED;
        if (!tls_install_capability_contract(&session->conf, result)) {
            break;
        }

        mbedtls_ssl_conf_groups(&session->conf, kGxosTlsClientGroups);

        mbedtls_ssl_conf_authmode(&session->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
#if defined(MBEDTLS_X509_CRL_PARSE_C)
        mbedtls_ssl_conf_ca_chain(&session->conf, &runtime.caChain,
            revocationRequired ? &runtime.crlChain : nullptr);
#else
        mbedtls_ssl_conf_ca_chain(&session->conf, &runtime.caChain, nullptr);
#endif
        result->caChainReady = runtime.caChainInitialized;
        result->caChainCertCount = count_ca_chain(&runtime.caChain);

        tls_set_stage(result, "ssl_setup");
        tls_trace_stage("ssl_setup");
        ret = mbedtls_ssl_setup(&session->ssl, &session->conf);
        result->sslSetupStatus = ret;
        if (ret != 0) {
            tls_set_setup_error(result, ret, "ssl_setup");
            result->mbedtlsError = ret;
            tls_set_transport_status(result, gxos::web::HttpByteStreamTlsStatus::HandshakeFailed,
                "Mbed TLS SSL setup failed for the TLS byte-stream.");
            break;
        }

        tls_set_stage(result, "set_hostname");
        tls_trace_stage("set_hostname");
        ret = mbedtls_ssl_set_hostname(&session->ssl, sniHostname);
        result->sslHostnameStatus = ret;
        if (ret != 0) {
            tls_set_setup_error(result, ret, "set_hostname");
            result->mbedtlsError = ret;
            tls_set_transport_status(result, gxos::web::HttpByteStreamTlsStatus::HandshakeFailed,
                "Mbed TLS could not set the TLS SNI/hostname.");
            break;
        }
        result->usedSniHostname = true;

        if (session->controlledTimeRequired) {
            uint64_t nowMonotonicNs = 0;
            gxos::clockassurance::TlsTimeEstimateLease lease = {};
            gxos::clockassurance::TlsTimeEstimateResult timeStatus =
                gxos::clockassurance::TlsTimeEstimateResult::CounterOverflow;
            if (tls_monotonic_now_ns(&nowMonotonicNs)) {
                timeStatus = gxos::clockassurance::request_controlled_fixture_tls_time(
                    nowMonotonicNs, &lease);
            }
            session->timeLease = lease;
            tls_publish_time_lease(lease, result);
            if (timeStatus != gxos::clockassurance::TlsTimeEstimateResult::Ready) {
                result->verifyFlags |= MBEDTLS_X509_BADCERT_OTHER;
                result->timeAssuranceFailed = true;
                copy_text(result->timeAssuranceReason, sizeof(result->timeAssuranceReason),
                    gxos::clockassurance::tls_time_estimate_result_name(timeStatus));
                tls_set_transport_status(result,
                    gxos::web::HttpByteStreamTlsStatus::CertificateVerifyFailed,
                    "Controlled TLS has no current policy-accepted fixture time estimate.");
                break;
            }
        }

        mbedtls_ssl_set_verify(&session->ssl,
            gxos_tls_controlled_time_verify_callback, session);

        mbedtls_ssl_set_bio(&session->ssl, &session->io, gxos_tls_stream_send, gxos_tls_stream_recv, nullptr);
        result->sslBioStatus = 0;

        if (!result->tlsSuiteContractInstalled ||
            result->tlsSuiteContractCount == 0 ||
            result->tlsSuiteContractCount > kGxosTlsClientCiphersuiteMax ||
            result->tlsSuiteContractRealCount == 0) {
            GxosTlsCapabilityContractValidation validation =
                validate_tls_capability_contract(kGxosTlsClientCiphersuites,
                    result->tlsSuiteContractCount, result->tlsSuiteContractInstalled);
            tls_set_capability_contract_failure(result, validation);
            break;
        }

        tls_set_stage(result, "handshake");
        tls_trace_stage("handshake");
        uint32_t startTicks = static_cast<uint32_t>(kernel::pit::ticks());
        const uint32_t handshakeTimeout = tls_timeout_ticks(kGxosTlsSmokeHandshakeTimeoutMs);
        while ((ret = mbedtls_ssl_handshake(&session->ssl)) != 0) {
            result->mbedtlsError = ret;
            result->mbedtlsState = session->ssl.MBEDTLS_PRIVATE(state);
            tls_trace_stream_io("handshake_result", 0,
                result->mbedtlsState, ret);
            if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
                if (!tls_wait_until_ready(&session->tcpStream, startTicks, handshakeTimeout)) {
                    tls_set_transport_status(result, gxos::web::HttpByteStreamTlsStatus::HandshakeFailed,
                        "TLS handshake timed out.");
                    ret = -1;
                    break;
                }
                continue;
            }
            break;
        }
        result->tlsHandshakeElapsedMs =
            (static_cast<uint32_t>(kernel::pit::ticks()) - startTicks) * 10u;
        if (ret != 0) {
            result->mbedtlsState = session->ssl.MBEDTLS_PRIVATE(state);
            copy_text(result->tlsHandshakeErrorName, sizeof(result->tlsHandshakeErrorName),
                tls_setup_error_name(ret));
            result->verifyFlags = static_cast<uint32_t>(mbedtls_ssl_get_verify_result(&session->ssl));
#if defined(MBEDTLS_X509_CRL_PARSE_C)
            (void)tls_revocation_final_check(session, result->verifyFlags);
#endif
            result->certificateValidationSuccess = result->verifyFlags == 0;
            result->hostnameValidationSuccess = result->certificateValidationSuccess &&
                (result->verifyFlags & MBEDTLS_X509_BADCERT_CN_MISMATCH) == 0;
            if (result->transportStatus == gxos::web::HttpByteStreamTlsStatus::NotStarted ||
                result->transportStatus == gxos::web::HttpByteStreamTlsStatus::Success) {
                if (ret == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && result->verifyFlags != 0) {
                    tls_set_transport_status(result, tls_status_from_verify_flags(result->verifyFlags),
                        (result->verifyFlags & MBEDTLS_X509_BADCERT_CN_MISMATCH) != 0
                            ? "TLS hostname validation failed."
                            : "TLS certificate validation failed.");
                } else {
                    tls_set_transport_status(result, gxos::web::HttpByteStreamTlsStatus::HandshakeFailed,
                        "TLS handshake failed.");
                }
            }
            break;
        }

        result->tlsClientHelloSent = true;
        result->tlsClientHelloRealSuiteCount = result->tlsSuiteContractRealCount;
        result->tlsClientHelloScsvOnly = false;
        result->tlsClientHelloCanonicalSuiteOffered = true;
        result->mbedtlsState = session->ssl.MBEDTLS_PRIVATE(state);
        tls_copy_runtime_strings(&session->ssl, result);
        tls_set_stage(result, "peer_validation");
        tls_trace_stage("peer_validation");
        result->verifyFlags = static_cast<uint32_t>(mbedtls_ssl_get_verify_result(&session->ssl));
        if (session->controlledTimeRequired) {
            uint32_t timeFailureFlags = 0;
            if (!tls_controlled_time_final_check(session, &timeFailureFlags)) {
                result->verifyFlags |= timeFailureFlags;
                result->certificateValidationSuccess = false;
                result->hostnameValidationSuccess = false;
                result->timeAssuranceFailed = true;
                tls_set_transport_status(result,
                    gxos::web::HttpByteStreamTlsStatus::CertificateVerifyFailed,
                    "Controlled TLS time evidence expired or changed during certificate validation.");
                break;
            }
        }
#if defined(MBEDTLS_X509_CRL_PARSE_C)
        if (session->revocationRequired &&
            !tls_revocation_final_check(session, result->verifyFlags)) {
            result->certificateValidationSuccess = false;
            result->hostnameValidationSuccess = false;
            tls_set_transport_status(result,
                gxos::web::HttpByteStreamTlsStatus::CertificateVerifyFailed,
                "Complete authenticated revocation coverage was not established.");
            break;
        }
#endif
        result->certificateValidationSuccess = result->verifyFlags == 0;
        result->hostnameValidationSuccess =
            result->certificateValidationSuccess &&
            (result->verifyFlags & MBEDTLS_X509_BADCERT_CN_MISMATCH) == 0;
        if (!result->certificateValidationSuccess) {
            tls_set_transport_status(result, tls_status_from_verify_flags(result->verifyFlags),
                (result->verifyFlags & MBEDTLS_X509_BADCERT_CN_MISMATCH) != 0
                    ? "TLS hostname validation failed."
                    : "TLS certificate validation failed.");
            break;
        }

        result->handshakeSuccess = true;

        result->transportStatus = gxos::web::HttpByteStreamTlsStatus::Success;
        outStream->context = session;
        outStream->read = tls_http_byte_stream_read;
        outStream->write = tls_http_byte_stream_write;
        outStream->close = tls_http_byte_stream_close;
        success = true;
    } while (false);

    if (!success) {
        if (session->io.lastTransportError != 0) result->transportError = session->io.lastTransportError;
        tls_close_http_byte_stream_session(session);
    }
    return success;
#else
    tls_set_transport_status(result, gxos::web::HttpByteStreamTlsStatus::HandshakeFailed,
        "Local TLS byte-stream is unavailable in this runtime.");
    return false;
#endif
}

#if defined(GXOS_NAVIGATOR_TLS_CAPABILITY_CONTRACT_NEGATIVE_TEST_ACTIVE)
bool gxos_tls_capability_contract_negative_test(GxosTlsLocalHandshakeResult* result)
{
    if (!result) return false;
    zero_local_handshake_result(result);
    result->attempted = true;

    // Test-only invalid profile: a signaling value is not a usable suite. The
    // production canonical list above is never modified by this path, and no
    // socket or Mbed TLS handshake is started.
    const int invalidSuites[] = { kGxosTlsRenegotiationInfoScsv, 0 };
    const GxosTlsCapabilityContractValidation validation =
        validate_tls_capability_contract(invalidSuites, 1u, false);
    result->tlsSuiteContractCount = validation.declaredCount;
    result->tlsSuiteContractRealCount = validation.realCount;
    result->tlsSuiteContractInstalled = false;
    result->tlsClientHelloSent = false;
    result->tlsClientHelloRealSuiteCount = 0;
    result->tlsClientHelloScsvOnly = false;
    result->tlsClientHelloCanonicalSuiteOffered = false;
    tls_set_capability_contract_failure(result, validation);
    return false;
}
#endif

bool gxos_tls_smoke_https_request(const char* sniHostname,
                                  const char* requestBytes,
                                  size_t requestLength,
                                  GxosTlsByteStream stream,
                                  char* responseBuffer,
                                  size_t responseBufferSize,
                                  size_t* responseBytesOut,
                                  GxosTlsLocalHandshakeResult* result)
{
    if (responseBytesOut) *responseBytesOut = 0;
    if (responseBuffer && responseBufferSize > 0) responseBuffer[0] = '\0';
    if (!result || !requestBytes || requestLength == 0 || !responseBuffer || responseBufferSize < 2) {
        if (result) {
            zero_local_handshake_result(result);
            tls_set_transport_status(result, gxos::web::HttpByteStreamTlsStatus::HandshakeFailed,
                "Invalid TLS smoke request parameters.");
        }
        return false;
    }

    gxos::web::HttpByteStream tlsStream{};
    if (!gxos_tls_open_http_byte_stream(sniHostname, stream, &tlsStream, result)) {
        return false;
    }

    bool success = false;
    size_t totalRead = 0;
    do {
        int sent = 0;
        while ((size_t)sent < requestLength) {
            const int written = tlsStream.write(tlsStream.context,
                reinterpret_cast<const uint8_t*>(requestBytes + sent),
                (int)(requestLength - (size_t)sent));
            if (written <= 0) {
                if (!result->error[0]) {
                    tls_set_transport_status(result, gxos::web::HttpByteStreamTlsStatus::TlsWriteFailed,
                        "TLS smoke request write failed.");
                }
                break;
            }
            sent += written;
        }
        if ((size_t)sent != requestLength) break;

        while (true) {
            if (totalRead + 1 >= responseBufferSize) {
                tls_set_transport_status(result, gxos::web::HttpByteStreamTlsStatus::ResponseTooLarge,
                    "TLS smoke response exceeded the bounded buffer.");
                break;
            }
            const int received = tlsStream.read(tlsStream.context,
                reinterpret_cast<uint8_t*>(responseBuffer + totalRead),
                (int)(responseBufferSize - totalRead - 1));
            if (received < 0) break;
            if (received == 0) {
                responseBuffer[totalRead] = '\0';
                if (totalRead == 0) {
                    tls_set_transport_status(result, gxos::web::HttpByteStreamTlsStatus::TlsReadFailed,
                        "TLS smoke response was empty.");
                    break;
                }
                if (responseBytesOut) *responseBytesOut = totalRead;
                tls_set_stage(result, "complete");
                tls_trace_stage("complete");
                result->transportStatus = gxos::web::HttpByteStreamTlsStatus::Success;
                success = true;
                break;
            }
            totalRead += (size_t)received;
            responseBuffer[totalRead] = '\0';
        }
    } while (false);

    tlsStream.close(tlsStream.context);
    return success;
}

bool gxos_tls_certificate_validation_policy_enabled()
{
#if defined(GXOS_BARE_METAL)
    return gxos_validated_https_policy_info().state != GxosValidatedHttpsPolicyState::Disabled;
#else
    return true;
#endif
}

const char* gxos_tls_certificate_validation_policy()
{
#if defined(GXOS_BARE_METAL)
    const GxosValidatedHttpsPolicyInfo policy = gxos_validated_https_policy_info();
    if (policy.state == GxosValidatedHttpsPolicyState::LocalSmokeOnly) {
        return "local-smoke-only; controlled guidexos.test HTTPS enforces CA and hostname validation, but broader bare-metal https:// remains disabled until a non-smoke trust store policy is enabled";
    }
    if (policy.selectedState == GxosValidatedHttpsPolicyState::UserTrustStoreDevMode &&
        policy.state == GxosValidatedHttpsPolicyState::UserTrustStoreDevMode) {
        return "dev-mode enabled; explicit validated fixture HTTPS requires the user trust store, secure RNG, plausible wall clock, CA chain validation, hostname validation, and explicit policy selection, while public HTTPS pilot remains disabled";
    }
    if (policy.selectedState == GxosValidatedHttpsPolicyState::ControlledQualification &&
        policy.state == GxosValidatedHttpsPolicyState::ControlledQualification) {
        return "controlled-qualification enabled for .guidexos.test fixture hosts only; public HTTPS remains disabled and approval metadata is not authenticated";
    }
    if (policy.selectedState == GxosValidatedHttpsPolicyState::PublicPilotCandidate) {
        return "public-pilot-candidate is review metadata only; runtime activation requires signature-verified release approval and is currently disabled";
    }
    if (policy.selectedState == GxosValidatedHttpsPolicyState::ProductionValidated) {
        return "ProductionValidated is inert; public HTTPS remains disabled until signature-verified release approval and security prerequisites are available";
    }
    if (policy.selectedState == GxosValidatedHttpsPolicyState::UserTrustStoreDevMode) {
        return "dev-mode selected but not effective; broader validated bare-metal https:// remains fail-closed until the user CA bundle and TLS prerequisites are complete";
    }
    if (policy.state == GxosValidatedHttpsPolicyState::ProductionValidated) {
        return "ProductionValidated runtime authorization is disabled by the trust-profile guard";
    }

    const GxosTlsMbedTlsImportInfo importInfo = gxos_tls_mbedtls_import_info();
    if (!importInfo.sourcePresent) {
        return "disabled; original URL host is retained for future SNI and hostname checks, but Mbed TLS source import is missing";
    }
    if (!importInfo.sourceReadyForCompile) {
        return "disabled; original URL host retention is scaffolded, but the Mbed TLS 4.x source import is incomplete";
    }
    if (!importInfo.configPresent || !importInfo.cryptoConfigPresent) {
        return "disabled; original URL host retention is scaffolded, but the guideXOS Mbed TLS 4.x config pair is incomplete";
    }
    return "disabled; trust-store policy is not production-ready, so broader bare-metal https:// remains fail-closed";
#else
    return "enabled via Schannel, Windows trust, and hostname validation";
#endif
}

bool gxos_tls_prerequisites_ready()
{
    return compute_tls_prerequisites_blocker() == nullptr;
}

const char* gxos_tls_prerequisites_blocker_reason()
{
    const char* blocker = compute_tls_prerequisites_blocker();
    return blocker ? blocker : "none";
}

} // namespace gxos

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "mbedtls/platform.h"
#include "mbedtls/x509_crl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

#define NAVHTTPS25_MAX_CRL_BYTES 65536u
#define NAVHTTPS25_MAX_CRLS 2u
#define NAVHTTPS25_MAX_CRL_ENTRIES 2048u
#define NAVHTTPS25_MAX_ALLOCATED_BYTES (2u * 1024u * 1024u)
#define NAVHTTPS25_EVALUATION_TIME INT64_C(1796126400) /* 2026-12-01T12:00:00Z */

static int64_t s_test_time = NAVHTTPS25_EVALUATION_TIME;
static int s_fail_next_calloc = 0;
static size_t s_heap_used = 0;
static size_t s_heap_peak = 0;
static uint32_t s_test_rng = 0x25a51c3du;

typedef union AllocationHeader {
    size_t size;
    long double align_long_double;
    void *align_pointer;
} AllocationHeader;

static void *navhttps25_calloc(size_t count, size_t size)
{
    size_t bytes;
    AllocationHeader *header;
    if (s_fail_next_calloc) {
        s_fail_next_calloc = 0;
        return NULL;
    }
    if (count != 0u && size > SIZE_MAX / count) {
        return NULL;
    }
    bytes = count * size;
    if (bytes > NAVHTTPS25_MAX_ALLOCATED_BYTES - s_heap_used ||
        bytes > SIZE_MAX - sizeof(*header)) {
        return NULL;
    }
    header = (AllocationHeader *) calloc(1u, sizeof(*header) + bytes);
    if (header == NULL) {
        return NULL;
    }
    header->size = bytes;
    s_heap_used += bytes;
    if (s_heap_used > s_heap_peak) {
        s_heap_peak = s_heap_used;
    }
    return header + 1;
}

static void navhttps25_free(void *ptr)
{
    AllocationHeader *header;
    if (ptr == NULL) {
        return;
    }
    header = ((AllocationHeader *) ptr) - 1;
    if (header->size <= s_heap_used) {
        s_heap_used -= header->size;
    }
    free(header);
}

/* Host-only platform hooks matching the custom TF-PSA profile. */
void *gxos_mbedtls_platform_calloc_uninit(size_t count, size_t size)
{
    return navhttps25_calloc(count, size);
}

void gxos_mbedtls_platform_free_uninit(void *ptr)
{
    navhttps25_free(ptr);
}

int gxos_mbedtls_platform_snprintf_noop(char *buffer, size_t size,
                                        const char *format, ...)
{
    va_list args;
    int result;
    va_start(args, format);
    result = vsnprintf(buffer, size, format, args);
    va_end(args);
    return result;
}

int gxos_mbedtls_platform_vsnprintf_noop(char *buffer, size_t size,
                                        const char *format, va_list args)
{
    return vsnprintf(buffer, size, format, args);
}

int gxos_mbedtls_platform_fprintf_noop(FILE *stream, const char *format, ...)
{
    va_list args;
    int result;
    va_start(args, format);
    result = vfprintf(stream, format, args);
    va_end(args);
    return result;
}

void gxos_mbedtls_platform_exit_noop(int status)
{
    (void) status;
}

void mbedtls_platform_zeroize(void *buffer, size_t length)
{
    volatile unsigned char *bytes = (volatile unsigned char *) buffer;
    while (length-- != 0u) {
        *bytes++ = 0;
    }
}

psa_status_t mbedtls_psa_external_get_random(
    mbedtls_psa_external_random_context_t *context,
    uint8_t *output, size_t output_size, size_t *output_length)
{
    size_t i;
    (void) context;
    if (output == NULL || output_length == NULL) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    for (i = 0; i < output_size; ++i) {
        s_test_rng ^= s_test_rng << 13;
        s_test_rng ^= s_test_rng >> 17;
        s_test_rng ^= s_test_rng << 5;
        output[i] = (uint8_t) s_test_rng;
    }
    *output_length = output_size;
    return PSA_SUCCESS;
}

static int64_t navhttps25_time(int64_t *timer)
{
    if (timer != NULL) {
        *timer = s_test_time;
    }
    return s_test_time;
}

int64_t gxos_mbedtls_time_callback(int64_t *timer)
{
    return navhttps25_time(timer);
}

struct tm *mbedtls_platform_gmtime_r(const mbedtls_time_t *value, struct tm *result)
{
    time_t seconds;
    struct tm *shared;
    if (value == NULL || result == NULL) {
        return NULL;
    }
    seconds = (time_t) *value;
    shared = gmtime(&seconds);
    if (shared == NULL) {
        return NULL;
    }
    *result = *shared;
    return result;
}

static int read_bounded_file(const char *path, size_t limit,
                             unsigned char **bytes, size_t *length)
{
    FILE *file;
    long file_length;
    unsigned char *buffer;
    size_t read_length;
    if (path == NULL || bytes == NULL || length == NULL) {
        return -1;
    }
    file = fopen(path, "rb");
    if (file == NULL || fseek(file, 0, SEEK_END) != 0 ||
        (file_length = ftell(file)) <= 0 || (unsigned long) file_length > limit ||
        fseek(file, 0, SEEK_SET) != 0) {
        if (file != NULL) {
            fclose(file);
        }
        return -1;
    }
    buffer = (unsigned char *) malloc((size_t) file_length + 1u);
    if (buffer == NULL) {
        fclose(file);
        return -1;
    }
    read_length = fread(buffer, 1u, (size_t) file_length, file);
    fclose(file);
    if (read_length != (size_t) file_length) {
        free(buffer);
        return -1;
    }
    buffer[read_length] = 0;
    *bytes = buffer;
    *length = read_length;
    return 0;
}

static int raw_name_equal(const mbedtls_x509_buf *left,
                          const mbedtls_x509_buf *right)
{
    return left != NULL && right != NULL && left->p != NULL && right->p != NULL &&
           left->len == right->len && memcmp(left->p, right->p, left->len) == 0;
}

static const mbedtls_x509_crt *find_issuer(const mbedtls_x509_crt *child,
                                           const mbedtls_x509_crt *chain,
                                           const mbedtls_x509_crt *trust)
{
    const mbedtls_x509_crt *candidate;
    for (candidate = chain; candidate != NULL; candidate = candidate->next) {
        if (raw_name_equal(&child->issuer_raw, &candidate->subject_raw)) {
            return candidate;
        }
    }
    for (candidate = trust; candidate != NULL; candidate = candidate->next) {
        if (raw_name_equal(&child->issuer_raw, &candidate->subject_raw)) {
            return candidate;
        }
    }
    return NULL;
}

static size_t crl_entry_count(const mbedtls_x509_crl *crl)
{
    const mbedtls_x509_crl_entry *entry;
    size_t count = 0;
    if (crl == NULL) {
        return 0;
    }
    for (entry = &crl->entry; entry != NULL; entry = entry->next) {
        if (entry->serial.len != 0) {
            ++count;
        }
    }
    return count;
}

static size_t crl_count(const mbedtls_x509_crl *crl)
{
    size_t count = 0;
    while (crl != NULL) {
        ++count;
        crl = crl->next;
    }
    return count;
}

static int crl_covers_issuer(const mbedtls_x509_crl *crls,
                             const mbedtls_x509_crt *issuer)
{
    const mbedtls_x509_crl *crl;
    size_t matches = 0;
    for (crl = crls; crl != NULL; crl = crl->next) {
        if (raw_name_equal(&crl->issuer_raw, &issuer->subject_raw)) {
            ++matches;
        }
    }
    return matches == 1u;
}

/* A CRL list is complete only when it covers every non-anchor path issuer. */
static int crl_evidence_complete(const mbedtls_x509_crt *chain,
                                const mbedtls_x509_crt *trust,
                                const mbedtls_x509_crl *crls)
{
    const mbedtls_x509_crt *child;
    size_t required = 0;
    if (chain == NULL || trust == NULL || crls == NULL ||
        crl_count(crls) != NAVHTTPS25_MAX_CRLS) {
        return 0;
    }
    for (child = chain; child != NULL; child = child->next) {
        const mbedtls_x509_crt *issuer;
        if (raw_name_equal(&child->raw, &trust->raw)) {
            continue; /* The trust anchor itself is excluded. */
        }
        issuer = find_issuer(child, chain, trust);
        if (issuer == NULL) {
            return 0;
        }
        if (!crl_covers_issuer(crls, issuer)) {
            return 0;
        }
        ++required;
    }
    return required == NAVHTTPS25_MAX_CRLS;
}

static int parse_certificate_file(const char *path, mbedtls_x509_crt *crt)
{
    unsigned char *bytes = NULL;
    size_t length = 0;
    int ret;
    if (read_bounded_file(path, 512u * 1024u, &bytes, &length) != 0) {
        return -1;
    }
    ret = mbedtls_x509_crt_parse(crt, bytes, length + 1u);
    free(bytes);
    return ret;
}

static int parse_one_crl(const char *path, mbedtls_x509_crl *crls)
{
    unsigned char *bytes = NULL;
    size_t length = 0;
    int ret;
    if (read_bounded_file(path, NAVHTTPS25_MAX_CRL_BYTES, &bytes, &length) != 0) {
        return MBEDTLS_ERR_X509_INVALID_FORMAT;
    }
    ret = mbedtls_x509_crl_parse_der(crls, bytes, length);
    free(bytes);
    return ret;
}

static int verify_chain(const char *chain_path, const char *root_path,
                        const char *crl_a_path, const char *crl_b_path,
                        int require_crls, int time_authenticated,
                        int authorized, const char *label)
{
    mbedtls_x509_crt chain, trust;
    mbedtls_x509_crl crls;
    uint32_t flags = 0;
    int chain_ret, root_ret, crl_a_ret = 0, crl_b_ret = 0;
    int verify_ret = -1;
    int status_good = 0;
    mbedtls_x509_crt_init(&chain);
    mbedtls_x509_crt_init(&trust);
    mbedtls_x509_crl_init(&crls);

    mbedtls_platform_set_time(navhttps25_time);
    chain_ret = parse_certificate_file(chain_path, &chain);
    root_ret = parse_certificate_file(root_path, &trust);
    if (chain_ret != 0 || root_ret != 0) {
        printf("NAVHTTPS25_STATUS=INVALID label=%s reason=certificate-parse\n", label);
        goto cleanup;
    }

    if (crl_a_path != NULL) {
        crl_a_ret = parse_one_crl(crl_a_path, &crls);
    }
    if (crl_b_path != NULL && crl_a_ret == 0) {
        crl_b_ret = parse_one_crl(crl_b_path, &crls);
    }
    if (crl_a_ret != 0 || crl_b_ret != 0) {
        printf("NAVHTTPS25_STATUS=INVALID label=%s reason=crl-parse ret=%d,%d\n",
               label, crl_a_ret, crl_b_ret);
        goto cleanup;
    }

    if (!time_authenticated) {
        printf("NAVHTTPS25_STATUS=UNAVAILABLE label=%s reason=authenticated-time-missing\n", label);
        goto cleanup;
    }
    if (!authorized) {
        printf("NAVHTTPS25_STATUS=UNAVAILABLE label=%s reason=authorization-missing\n", label);
        goto cleanup;
    }

    if (require_crls && !crl_evidence_complete(&chain, &trust, &crls)) {
        /* Demonstrate Mbed TLS's ordinary chain result with no CRL list. */
        uint32_t no_crl_flags = 0;
        int no_crl_ret = mbedtls_x509_crt_verify_with_profile(
            &chain, &trust, NULL, &mbedtls_x509_crt_profile_default,
            "digicert-tls-ecc-p384-root-g5.chain-demos.digicert.com",
            &no_crl_flags, NULL, NULL);
        printf("NAVHTTPS25_BASELINE_NO_CRL=%s ret=%d flags=0x%08" PRIx32 "\n",
               no_crl_ret == 0 && no_crl_flags == 0 ? "PASS" : "FAIL",
               no_crl_ret, no_crl_flags);
        printf("NAVHTTPS25_STATUS=UNAVAILABLE label=%s reason=required-crl-missing-or-ambiguous\n", label);
        goto cleanup;
    }

    if (crl_count(&crls) > NAVHTTPS25_MAX_CRLS ||
        crl_entry_count(&crls) > NAVHTTPS25_MAX_CRL_ENTRIES ||
        (crls.next != NULL && crl_entry_count(crls.next) > NAVHTTPS25_MAX_CRL_ENTRIES)) {
        printf("NAVHTTPS25_STATUS=INVALID label=%s reason=crl-resource-bound\n", label);
        goto cleanup;
    }

    verify_ret = mbedtls_x509_crt_verify_with_profile(
        &chain, &trust, &crls, &mbedtls_x509_crt_profile_default,
        "digicert-tls-ecc-p384-root-g5.chain-demos.digicert.com",
        &flags, NULL, NULL);
    if ((flags & MBEDTLS_X509_BADCERT_REVOKED) != 0) {
        printf("NAVHTTPS25_STATUS=REVOKED label=%s ret=%d flags=0x%08" PRIx32 "\n",
               label, verify_ret, flags);
    } else if (verify_ret == 0 && flags == 0) {
        status_good = 1;
        printf("NAVHTTPS25_STATUS=GOOD label=%s crls=%zu entries=%zu,%zu eval=%" PRId64 " peak_heap=%zu\n",
               label, crl_count(&crls), crl_entry_count(&crls),
               crls.next == NULL ? 0u : crl_entry_count(crls.next), s_test_time, s_heap_peak);
    } else {
        printf("NAVHTTPS25_STATUS=INVALID label=%s ret=%d flags=0x%08" PRIx32 "\n",
               label, verify_ret, flags);
    }

cleanup:
    mbedtls_x509_crl_free(&crls);
    mbedtls_x509_crt_free(&chain);
    mbedtls_x509_crt_free(&trust);
    return status_good ? 0 : 1;
}

static int test_append_allocation_failure(const char *crl_a_path,
                                          const char *crl_b_path)
{
    mbedtls_x509_crl crls;
    int first_ret, append_ret;
    size_t original_raw_length;
    unsigned char *original_raw;
    int recovery_ret;
    mbedtls_x509_crl_init(&crls);
    first_ret = parse_one_crl(crl_a_path, &crls);
    if (first_ret != 0 || crls.raw.p == NULL || crls.raw.len == 0) {
        printf("NAVHTTPS25_APPEND_FAILURE=FAIL stage=first-parse ret=%d\n", first_ret);
        mbedtls_x509_crl_free(&crls);
        return 1;
    }
    original_raw_length = crls.raw.len;
    original_raw = (unsigned char *) malloc(original_raw_length);
    if (original_raw == NULL) {
        mbedtls_x509_crl_free(&crls);
        return 1;
    }
    memcpy(original_raw, crls.raw.p, original_raw_length);

    s_fail_next_calloc = 1;
    append_ret = parse_one_crl(crl_b_path, &crls);
    if (append_ret != MBEDTLS_ERR_X509_ALLOC_FAILED || crls.next != NULL ||
        crls.raw.len != original_raw_length ||
        memcmp(crls.raw.p, original_raw, original_raw_length) != 0) {
        printf("NAVHTTPS25_APPEND_FAILURE=FAIL ret=%d chain_preserved=0\n", append_ret);
        free(original_raw);
        mbedtls_x509_crl_free(&crls);
        return 1;
    }
    /* After any append error, discard the partial list; do not verify with it. */
    printf("NAVHTTPS25_APPEND_FAILURE=PASS ret=%d prior_crl_preserved=1 verification_after_failure=0\n",
           append_ret);
    free(original_raw);
    mbedtls_x509_crl_free(&crls);

    /* Recovery starts from a new list and must load the complete evidence set. */
    mbedtls_x509_crl_init(&crls);
    recovery_ret = parse_one_crl(crl_a_path, &crls);
    if (recovery_ret == 0) {
        recovery_ret = parse_one_crl(crl_b_path, &crls);
    }
    if (recovery_ret != 0 || crl_count(&crls) != 2u) {
        printf("NAVHTTPS25_APPEND_RECOVERY=FAIL ret=%d crls=%zu\n",
               recovery_ret, crl_count(&crls));
        mbedtls_x509_crl_free(&crls);
        return 1;
    }
    mbedtls_x509_crl_free(&crls);
    printf("NAVHTTPS25_APPEND_RECOVERY=PASS crls=2 complete_reparse=1\n");
    return 0;
}

int main(int argc, char **argv)
{
    int ret;
    if (argc != 7) {
        fprintf(stderr, "usage: %s <mode> <chain.pem> <root.pem> <crl-ca1.der|-> <crl-g5.der|-> <time-auth 0|1>\n", argv[0]);
        return 2;
    }
    if (mbedtls_platform_set_calloc_free(navhttps25_calloc, navhttps25_free) != 0) {
        fprintf(stderr, "could not install bounded test allocator\n");
        return 2;
    }
    mbedtls_platform_set_time(navhttps25_time);
    if (psa_crypto_init() != PSA_SUCCESS) {
        fprintf(stderr, "psa_crypto_init failed\n");
        return 2;
    }
    if (strcmp(argv[1], "append-failure") == 0) {
        ret = test_append_allocation_failure(argv[4], argv[5]);
    } else {
        ret = verify_chain(argv[2], argv[3],
                           strcmp(argv[4], "-") == 0 ? NULL : argv[4],
                           strcmp(argv[5], "-") == 0 ? NULL : argv[5],
                           1, atoi(argv[6]) != 0,
                           strcmp(argv[1], "no-authorization") != 0, argv[1]);
    }
    mbedtls_psa_crypto_free();
    return ret;
}

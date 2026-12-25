/*
 * SHA-256 for the bootloader's boot-image check (docs/CPU_IMPROVEMENTS_CPU7D6.md).
 *
 * This compiles the pinned Mbed TLS source that the kernel already uses
 * (guidexos/mbedtls.lock) with a configuration that enables nothing else. The
 * bootloader links without a C runtime; memcpy and memset come from
 * intrinsics.cpp and the one platform helper is defined here.
 */
#define TF_PSA_CRYPTO_CONFIG_FILE "boot_sha256_config.h"

#include "sha256.c"

#include "boot_sha256.h"

void mbedtls_platform_zeroize(void* buffer, size_t bytes)
{
    volatile unsigned char* p = (volatile unsigned char*)buffer;
    while (bytes--) *p++ = 0;
}

int gxos_boot_sha256(const void* data, unsigned long long bytes, unsigned char digest[32])
{
    mbedtls_sha256_context context;
    int ok;
    mbedtls_sha256_init(&context);
    ok = mbedtls_sha256_starts(&context, 0) == 0 &&
         mbedtls_sha256_update(&context, (const unsigned char*)data, (size_t)bytes) == 0 &&
         mbedtls_sha256_finish(&context, digest) == 0;
    mbedtls_sha256_free(&context);
    return ok;
}

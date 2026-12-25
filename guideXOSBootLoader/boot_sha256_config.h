// Mbed TLS configuration for the bootloader: SHA-256 only.
#pragma once
#define PSA_WANT_ALG_SHA_256 1
#define MBEDTLS_PSA_CRYPTO_C
#define MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG

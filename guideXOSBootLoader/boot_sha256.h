#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// Returns nonzero on success. `digest` is only meaningful on success.
int gxos_boot_sha256(const void* data, unsigned long long bytes, unsigned char digest[32]);

#ifdef __cplusplus
}
#endif

#ifndef NAVHTTPS25_MBEDTLS_CONFIG_H
#define NAVHTTPS25_MBEDTLS_CONFIG_H

#include "../../guidexos/mbedtls_config.h"

/* Qualification-only build of the pinned CRL parser and bounded allocator. */
#define MBEDTLS_X509_CRL_PARSE_C
#define MBEDTLS_HAVE_TIME
#define MBEDTLS_HAVE_TIME_DATE
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_PLATFORM_TIME_ALT

#endif /* NAVHTTPS25_MBEDTLS_CONFIG_H */

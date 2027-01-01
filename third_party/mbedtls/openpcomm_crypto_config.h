// SPDX-License-Identifier: AGPL-3.0-only
// The changes to the default settings of the cryptography library of mbedTLS.

// The program keeps no keys on the disk.
#undef MBEDTLS_PSA_CRYPTO_STORAGE_C
#undef MBEDTLS_PSA_ITS_FILE_C
#undef MBEDTLS_LMS_C
#undef MBEDTLS_NIST_KW_C
#undef MBEDTLS_SELF_TEST
#undef PSA_WANT_KEY_TYPE_ARIA
#undef PSA_WANT_KEY_TYPE_CAMELLIA
#undef PSA_WANT_ALG_JPAKE
#undef PSA_WANT_ALG_TLS12_ECJPAKE_TO_PMS
#undef PSA_WANT_ALG_RIPEMD160

// The DNS lookup and the trace of other sessions can use a different thread,
// but TLS always operates in the thread of the windows. Thus mbedTLS needs no
// locks.

#ifdef _WIN32
// tls_platform.cpp has these functions. The ones of mbedTLS do not operate on
// Windows before Vista.
#undef MBEDTLS_PSA_BUILTIN_GET_ENTROPY
#define MBEDTLS_PSA_DRIVER_GET_ENTROPY
#define MBEDTLS_PLATFORM_GMTIME_R_ALT
#endif

// The headers of Mac OS X 10.4 hide gmtime_r from mbedTLS. Thus
// tls/src/system_posix.cpp has the function.
#ifdef __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__
#if __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__ < 1060
#define MBEDTLS_PLATFORM_GMTIME_R_ALT
#endif
#endif

#ifdef macintosh
// tls/src/system_classic.cpp has these functions for the classic Mac OS.
#undef MBEDTLS_PSA_BUILTIN_GET_ENTROPY
#define MBEDTLS_PSA_DRIVER_GET_ENTROPY
#define MBEDTLS_PLATFORM_MS_TIME_ALT
#endif

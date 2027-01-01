// SPDX-License-Identifier: AGPL-3.0-only
// The functions that mbedTLS needs on the classic Mac OS.
#ifdef macintosh

#include <mbedtls/platform_time.h>
#include <psa/crypto.h>
#include <psa/crypto_driver_random.h>
#include <unistd.h>

#include <algorithm>
#include <cstddef>
#include <ctime>

/// Get random numbers for mbedTLS. The Mac has no generator. The C library
/// makes the numbers from the clock, the mouse and the memory.
/// The parameters are in the documentation of mbedTLS.
extern "C" int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags, std::size_t* estimate_bits,
                                            unsigned char* output, std::size_t output_size) {
  constexpr std::size_t kMaximum = 256;  // For each call of getentropy.
  if (flags != PSA_DRIVER_GET_ENTROPY_FLAGS_NONE) {
    return PSA_ERROR_NOT_SUPPORTED;
  }
  for (std::size_t done = 0; done < output_size; done += kMaximum) {
    if (getentropy(output + done, std::min(kMaximum, output_size - done)) != 0) {
      return PSA_ERROR_INSUFFICIENT_ENTROPY;
    }
  }
  *estimate_bits = output_size * 8;
  return 0;
}

/// Return the milliseconds from a fixed point in time.
extern "C" mbedtls_ms_time_t mbedtls_ms_time() {
  timespec now{};
  clock_gettime(CLOCK_MONOTONIC, &now);
  return mbedtls_ms_time_t{now.tv_sec} * 1000 + now.tv_nsec / 1000000;
}

#endif

/*
 * mbedtls_ms_time() for the native program's Mbed TLS.
 *
 * picoruby-mbedtls's configuration (include/mbedtls_config.h) defines
 * MBEDTLS_HAVE_TIME and MBEDTLS_PLATFORM_MS_TIME_ALT, so the port supplies
 * the millisecond clock. Upstream's ports do not, because only PSA uses it
 * and upstream does not turn PSA on; the native program does
 * (native/net/mbedtls_tls13.h, for TLS 1.3), and psa_crypto_random.c then
 * calls it. Elapsed milliseconds from a monotonic clock, as Mbed TLS's own
 * mbedtls_ms_time() for POSIX.
 */
#include <stdint.h>
#include <time.h>

int64_t mbedtls_ms_time(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

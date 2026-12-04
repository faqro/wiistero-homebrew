// mbedTLS glue shared by the console ports (Wii, 3DS); see mbedtls_config_console.h.
#include <psa/crypto.h>

#include "common/console.h"
#include "wiistero/spi/platform.h"

extern "C" void wiistero_console_mbedtls_init(void) {}

// PSA Crypto's random source (MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG): Wiistero's CSPRNG.
extern "C" psa_status_t mbedtls_psa_external_get_random(mbedtls_psa_external_random_context_t*, uint8_t* output,
                                                        size_t outputSize, size_t* outputLength) {
    wsp_core_random(output, outputSize);
    *outputLength = outputSize;
    return PSA_SUCCESS;
}

#include <guidexos/scheduler.h>

static uint32_t pixels[320 * 200];

// Cooperative diagnostic fixture. Only completed frame presentations count
// as progress. Every waiting loop has an iteration bound.
extern "C" gx_result GX_CALL gx_main(gx_app_context* context) {
    if (!context || !context->host) return GX_ERROR_INVALID_ARGUMENT;
    const gx_host_calls* host = context->host;
    if (!host->request_window || !host->present_frame || !host->get_ticks_ms)
        return GX_ERROR_UNSUPPORTED;
    gx_handle window = 0;
    gx_result result = host->request_window(context, "SECURITY3H Health Fixture",
                                            320, 200, &window);
    if (result != GX_OK) return result;
    const uint32_t colors[] = {0x00112233u, 0x00224466u, 0x00336699u,
                               0x004488ccu, 0x0055aaeeu};
    for (unsigned phase = 0; phase < 5; ++phase) {
        for (unsigned n = 0; n < 320 * 200; ++n) pixels[n] = colors[phase];
        result = host->present_frame(context, window, 0, 0, 320, 200,
                                     320 * 4, 1u, pixels, sizeof(pixels));
        if (result != GX_OK) return result;
        if (phase == 4) break;
        const uint64_t start = host->get_ticks_ms(context);
        const uint64_t delay = phase == 2 ? 3500u : 300u;
        unsigned attempts = 0;
        while (host->get_ticks_ms(context) - start < delay && attempts < 100000u) {
            ++attempts;
            result = gx_app_yield(context);
            if (result != GX_OK) return result;
        }
        if (attempts == 100000u) return GX_ERROR_TIMEOUT;
    }
    return GX_OK;
}

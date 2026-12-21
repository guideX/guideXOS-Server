#include <guidexos/scheduler.h>

static uint32_t pixels[320 * 200];
extern "C" gx_result GX_CALL gx_main(gx_app_context* ctx) {
    if (!ctx || !ctx->host) return GX_ERROR_INVALID_ARGUMENT;
    const gx_host_calls* h = ctx->host;
    if (h->size < offsetof(gx_host_calls, recovery_ack) + sizeof(h->recovery_ack) ||
        !h->recovery_enable || !h->recovery_poll || !h->recovery_ack ||
        !h->request_window || !h->present_frame || !h->get_ticks_ms)
        return GX_ERROR_UNSUPPORTED;
    gx_handle window = 0;
    gx_result r = h->request_window(ctx, "Cooperative Recovery", 320, 200, &window);
    if (r != GX_OK) return r;
    r = h->recovery_enable(ctx, GX_RECOVERY_VERSION);
    if (r != GX_OK) return r;
    r = h->present_frame(ctx, window, 0, 0, 320, 200, 1280, 1, pixels, sizeof(pixels));
    if (r != GX_OK) return r;
    unsigned acknowledgements = 0;
    const uint64_t start = h->get_ticks_ms(ctx);
    for (unsigned n = 0; n < 1000000 && h->get_ticks_ms(ctx) - start < 15000; ++n) {
        gx_recovery_request_v1 request{};
        request.size = sizeof(request);
        request.version = GX_RECOVERY_VERSION;
        r = h->recovery_poll(ctx, &request);
        if (r == GX_OK) {
            if (request.action != GX_RECOVERY_SAFE_CHECKPOINT) return GX_ERROR_UNSUPPORTED;
            // All drawing has returned and no transient host state is held here.
            r = h->recovery_ack(ctx, request.token,
                acknowledgements == 0 ? GX_RECOVERY_DECLINE : GX_RECOVERY_ACCEPT);
            if (r != GX_OK) return r;
            if (++acknowledgements == 2) {
                for (unsigned i = 0; i < 320 * 200; ++i) pixels[i] = 0x00336699;
                r = h->present_frame(ctx, window, 0, 0, 320, 200, 1280, 1, pixels, sizeof(pixels));
                if (r != GX_OK) return r;
                for (unsigned i = 0; i < 4; ++i) {
                    r = gx_app_yield(ctx);
                    if (r != GX_OK) return r;
                }
                return GX_OK;
            }
        } else if (r != GX_ERROR_NOT_FOUND) return r;
        r = gx_app_yield(ctx);
        if (r != GX_OK) return r;
    }
    return GX_ERROR_TIMEOUT;
}

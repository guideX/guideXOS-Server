#include <guidexos/scheduler.h>

static uint32_t pixels[320 * 200];
// The fixture waits at cooperative boundaries and always has a time and
// iteration bound. Only the desktop may create requests in this test.
extern "C" gx_result GX_CALL gx_main(gx_app_context* ctx) {
    if (!ctx || !ctx->host) return GX_ERROR_INVALID_ARGUMENT;
    const gx_host_calls* h = ctx->host;
    if (h->size < offsetof(gx_host_calls, recovery_ack) + sizeof(h->recovery_ack) ||
        !h->recovery_enable || !h->recovery_poll || !h->recovery_ack ||
        !h->request_window || !h->present_frame || !h->get_ticks_ms)
        return GX_ERROR_UNSUPPORTED;
    gx_handle window = 0;
    gx_result result = h->request_window(ctx, "Recovery UI Fixture", 320, 200, &window);
    if (result != GX_OK) return result;
    result = h->recovery_enable(ctx, GX_RECOVERY_VERSION);
    if (result != GX_OK) return result;
    result = h->present_frame(ctx, window, 0, 0, 320, 200, 1280, 1, pixels, sizeof(pixels));
    if (result != GX_OK) return result;
    const uint64_t start = h->get_ticks_ms(ctx);
    unsigned declined = 0;
    bool accepted = false;
    uint64_t acceptedAt = 0;
    uint64_t lastFrame = start;
    for (unsigned n = 0; n < 50000000; ++n) {
        const uint64_t now = h->get_ticks_ms(ctx);
        if (now < start || now - start >= 180000) return GX_ERROR_TIMEOUT;
        if (now - start < 15000 && now - lastFrame >= 300) {
            result = h->present_frame(ctx, window, 0, 0, 320, 200, 1280, 1, pixels, sizeof(pixels));
            if (result != GX_OK) return result;
            lastFrame = now;
        }
        if (!accepted && now - start >= 15000) {
            gx_recovery_request_v1 request{};
            request.size = sizeof(request); request.version = GX_RECOVERY_VERSION;
            result = h->recovery_poll(ctx, &request);
            if (result == GX_OK) {
                if (request.action != GX_RECOVERY_SAFE_CHECKPOINT) return GX_ERROR_UNSUPPORTED;
                result = h->recovery_ack(ctx, request.token,
                    declined ? GX_RECOVERY_ACCEPT : GX_RECOVERY_DECLINE);
                if (result != GX_OK) return result;
                if (declined++) { accepted = true; acceptedAt = now; }
            } else if (result != GX_ERROR_NOT_FOUND) return result;
        }
        if (accepted && now >= acceptedAt && now - acceptedAt >= 2000) {
            for (unsigned i = 0; i < 320 * 200; ++i) pixels[i] = 0x00336699;
            result = h->present_frame(ctx, window, 0, 0, 320, 200, 1280, 1, pixels, sizeof(pixels));
            if (result != GX_OK) return result;
            return GX_OK;
        }
        result = gx_app_yield(ctx);
        if (result != GX_OK) return result;
    }
    return GX_ERROR_TIMEOUT;
}

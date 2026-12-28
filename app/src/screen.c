#include "screen.h"
#include "session_ipc.h"
#include "session_metrics.h"

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <string.h>
#include <SDL3/SDL.h>
#include <libavutil/pixdesc.h>

#include "events.h"
#include "icon.h"
#include "options.h"
#include "ocr/frame.h"
#include "ocr/host.h"
#include "ocr/result_window.h"
#include "present_samples.h"
#include "presentation/presentation.h"
#include "telemetry_frame.h"
#include "util/log.h"
#include "util/sdl.h"

#define DISPLAY_MARGINS 96

#define DOWNCAST(SINK) container_of(SINK, struct sc_screen, frame_sink)

static bool
sc_screen_render(struct sc_screen *screen, bool update_content_rect);

static void
sc_screen_ocr_reset(struct sc_screen *screen, bool lose_frame) {
    if (++screen->ocr_revision == 0) ++screen->ocr_revision;
    screen->ocr_expected = (struct sc_ocr_identity) {0};
    screen->ocr_action_pending = false;
    screen->ocr_selecting = screen->ocr_dragging = false;
    screen->ocr_drag_valid = screen->ocr_roi_valid = false;
    if (lose_frame) screen->ocr_frame_valid = false;
    if (screen->ocr_host) sc_ocr_host_cancel(screen->ocr_host);
    if (screen->ocr_window) sc_ocr_result_window_hide(screen->ocr_window);
    // Preserve swallowed mouse presses until their physical release, even if
    // an interrupted selection has already been canceled.
}

static void
sc_screen_ocr_destroy(struct sc_screen *screen) {
    sc_screen_ocr_reset(screen, true);
    if (screen->ocr_window) {
        sc_ocr_result_window_destroy(screen->ocr_window);
        screen->ocr_window = NULL;
    }
    if (screen->ocr_host) {
        sc_ocr_host_destroy(screen->ocr_host);
        screen->ocr_host = NULL;
    }
}

static bool
sc_screen_ocr_epoch_current(struct sc_screen *screen, uint32_t epoch) {
    sc_mutex_lock(&screen->mutex);
    bool current = screen->ocr_source_epoch == epoch;
    sc_mutex_unlock(&screen->mutex);
    return current;
}

static void
sc_screen_presentation_close(struct sc_screen *screen) {
    if (screen->presentation) {
        sc_presentation_close(screen->presentation);
        screen->presentation = NULL;
    }
    screen->presentation_epoch_valid = false;
}

static void
sc_screen_presentation_invalidate(struct sc_screen *screen) {
    if (screen->presentation) {
        sc_presentation_invalidate(screen->presentation);
        screen->presentation_epoch_valid = false;
    }
}

static void
sc_screen_presentation_open(struct sc_screen *screen) {
    if (!screen->presentation_allowed || !screen->window_shown
            || screen->disconnected || screen->presentation_display > INT_MAX) {
        LOGW("Presentation not available in this session (requires display "
             "video playback without raw recording or V4L2)");
        return;
    }
    assert(!screen->presentation);
    // The two modes are mutually exclusive. Revoke all OCR requests/results
    // before any audience window is created, even if its creation later fails.
    bool outline = screen->ocr_selecting || screen->ocr_roi_valid;
    sc_screen_ocr_reset(screen, true);
    if (screen->ocr_window) {
        sc_ocr_result_window_destroy(screen->ocr_window);
        screen->ocr_window = NULL;
    }
    if (outline) sc_screen_render(screen, false);
    screen->presentation_epoch_valid = false;
    // A failed creation may still leave queued events for destroyed windows.
    screen->presentation_used = true;
    screen->presentation = sc_presentation_open(screen->presentation_display,
                                                 screen->window);
    // Audience starts black. Only fresh successful video submissions provide
    // source data; opening never reuses the control window's existing texture.
    if (!screen->presentation) {
        LOGW("Could not open presentation mode; control session continues");
    }
}

static void
set_aspect_ratio(struct sc_screen *screen, struct sc_size content_size) {
    assert(content_size.width && content_size.height);

    if (screen->window_aspect_ratio_lock) {
        float ar = (float) content_size.width / content_size.height;
        bool ok = SDL_SetWindowAspectRatio(screen->window, ar, ar);
        if (!ok) {
            LOGW("Could not set window aspect ratio: %s", SDL_GetError());
        }
    }
}

static inline struct sc_size
get_oriented_size(struct sc_size size, enum sc_orientation orientation) {
    struct sc_size oriented_size;
    if (sc_orientation_is_swap(orientation)) {
        oriented_size.width = size.height;
        oriented_size.height = size.width;
    } else {
        oriented_size.width = size.width;
        oriented_size.height = size.height;
    }
    return oriented_size;
}

static inline bool
is_windowed(struct sc_screen *screen) {
    return !(SDL_GetWindowFlags(screen->window) & (SDL_WINDOW_FULLSCREEN
                                                 | SDL_WINDOW_MINIMIZED
                                                 | SDL_WINDOW_MAXIMIZED));
}

static struct sc_size
sc_screen_get_window_size(struct sc_screen *screen) {
    return sc_sdl_get_window_size_in_pixels(screen->window);
}

static void
sc_screen_set_window_size(struct sc_screen *screen, struct sc_size size) {
    float density = sc_sdl_get_window_pixel_density(screen->window);
    // Round to the nearest integer
    size.width = MAX(1, size.width / density + 0.5f);
    size.height = MAX(1, size.height / density + 0.5f);

    sc_sdl_set_window_size(screen->window, size);
}

// get the preferred display bounds (i.e. the screen bounds with some margins)
static bool
sc_screen_get_preferred_display_bounds(struct sc_screen *screen,
                                       struct sc_size *bounds) {
    SDL_Rect rect;
    SDL_DisplayID display = SDL_GetPrimaryDisplay();
    if (!display) {
        LOGW("Could not get primary display: %s", SDL_GetError());
        return false;
    }

    bool ok = SDL_GetDisplayUsableBounds(display, &rect);
    if (!ok) {
        LOGW("Could not get display usable bounds: %s", SDL_GetError());
        return false;
    }

    float scale = sc_sdl_get_window_pixel_density(screen->window);
    bounds->width = MAX(0, (rect.w - DISPLAY_MARGINS) * scale);
    bounds->height = MAX(0, (rect.h - DISPLAY_MARGINS) * scale);

    return true;
}

static bool
is_optimal_size(struct sc_size current_size, struct sc_size content_size) {
    // The size is optimal if we can recompute one dimension of the current
    // size from the other
    return current_size.height == (uint32_t) current_size.width
                                * content_size.height / content_size.width
        || current_size.width == (uint32_t) current_size.height
                               * content_size.width / content_size.height;
}

// return the optimal size of the window, with the following constraints:
//  - it attempts to keep at least one dimension of the current_size (i.e. it
//    crops the black borders)
//  - it keeps the aspect ratio
//  - it scales down to make it fit in the display_size
static struct sc_size
sc_screen_get_optimal_size(struct sc_screen *screen,
                           struct sc_size current_size,
                           struct sc_size content_size,
                           bool within_display_bounds) {
    if (content_size.width == 0 || content_size.height == 0) {
        // avoid division by 0
        return current_size;
    }

    struct sc_size window_size;

    struct sc_size display_size;
    if (!within_display_bounds ||
            !sc_screen_get_preferred_display_bounds(screen, &display_size)) {
        // do not constraint the size
        window_size = current_size;
    } else {
        window_size.width = MIN(current_size.width, display_size.width);
        window_size.height = MIN(current_size.height, display_size.height);
    }

    if (is_optimal_size(window_size, content_size)) {
        return window_size;
    }

    bool keep_width = (uint32_t) content_size.width * window_size.height
                    > (uint32_t) content_size.height * window_size.width;
    if (keep_width) {
        // remove black borders on top and bottom
        window_size.height = (uint32_t) content_size.height * window_size.width
                           / content_size.width;
    } else {
        // remove black borders on left and right (or none at all if it already
        // fits)
        window_size.width = (uint32_t) content_size.width * window_size.height
                          / content_size.height;
    }

    return window_size;
}

// initially, there is no current size, so use the frame size as current size
// req_width and req_height, if not 0, are the sizes requested by the user
static inline struct sc_size
sc_screen_get_initial_optimal_size(struct sc_screen *screen) {
    struct sc_size content_size = screen->content_size;
    uint16_t req_width = screen->req.width;
    uint16_t req_height = screen->req.height;

    struct sc_size window_size;
    if (!req_width && !req_height) {
        window_size = sc_screen_get_optimal_size(screen, content_size,
                                                 content_size, true);
    } else {
        if (req_width) {
            window_size.width = req_width;
        } else {
            // compute from the requested height
            window_size.width = (uint32_t) req_height * content_size.width
                              / content_size.height;
        }
        if (req_height) {
            window_size.height = req_height;
        } else {
            // compute from the requested width
            window_size.height = (uint32_t) req_width * content_size.height
                               / content_size.width;
        }
    }
    return window_size;
}

static inline void
sc_screen_track_resize(struct sc_screen *screen, struct sc_size size) {
    LOGV("Track resize: %" PRIu16 "x%" PRIu16, size.width, size.height);
    screen->resize_tracker.time = sc_tick_now();
    screen->resize_tracker.size = size;
}

static bool
sc_screen_set_texture_from_surface(struct sc_screen *screen,
                                   SDL_Surface *surface) {
    // The current "frame" texture can be discarded
    sc_texture_reset(&screen->tex);

    if (screen->icon_tex) {
        SDL_DestroyTexture(screen->icon_tex);
    }

    screen->icon_tex = SDL_CreateTextureFromSurface(screen->renderer, surface);
    if (!screen->icon_tex) {
        LOGE("Could not create texture from surface: %s", SDL_GetError());
        return false;
    }

    // Once is_icon_active is true, it may never become false again
    screen->is_icon_active = true;

    return true;
}

static inline bool
sc_screen_is_relative_mode(struct sc_screen *screen) {
    // screen->im.mp may be NULL if --no-control
    return screen->im.mp && screen->im.mp->relative_mode;
}

static void
compute_content_rect(struct sc_size window_size, struct sc_size content_size,
                     bool is_icon, enum sc_render_fit render_fit,
                     SDL_FRect *rect) {
    // Only upscale video frames, not icon
    if (is_icon) {
        if (content_size.width <= window_size.width
                && content_size.height <= window_size.height) {
            // Center without upscaling
            rect->x = (window_size.width - content_size.width) / 2.f;
            rect->y = (window_size.height - content_size.height) / 2.f;
            rect->w = content_size.width;
            rect->h = content_size.height;
            return;
        }
    } else if (render_fit == SC_RENDER_FIT_UNSCALED) {
        // Cast to float first because input sizes are unsigned
        float x = ((float) window_size.width - content_size.width) / 2.f;
        float y = ((float) window_size.height - content_size.height) / 2.f;
        rect->x = MAX(0, x);
        rect->y = MAX(0, y);
        rect->w = content_size.width;
        rect->h = content_size.height;
        return;
    } else if (render_fit == SC_RENDER_FIT_STRETCHED) {
        rect->x = 0;
        rect->y = 0;
        rect->w = window_size.width;
        rect->h = window_size.height;
        return;
    }

    assert(is_icon || render_fit == SC_RENDER_FIT_LETTERBOX);

    if (is_optimal_size(window_size, content_size)) {
        rect->x = 0;
        rect->y = 0;
        rect->w = window_size.width;
        rect->h = window_size.height;
        return;
    }

    bool keep_width = (uint32_t) content_size.width * window_size.height
                    > (uint32_t) content_size.height * window_size.width;
    if (keep_width) {
        rect->x = 0;
        rect->w = window_size.width;
        rect->h = (float) window_size.width * content_size.height
                                            / content_size.width;
        rect->y = (window_size.height - rect->h) / 2.f;
    } else {
        rect->y = 0;
        rect->h = window_size.height;
        rect->w = (float) window_size.height * content_size.width
                                             / content_size.height;
        rect->x = (window_size.width - rect->w) / 2.f;
    }
}

static void
sc_screen_update_content_rect(struct sc_screen *screen) {
    struct sc_size window_size = sc_screen_get_window_size(screen);
    compute_content_rect(window_size, screen->content_size,
                         screen->is_icon_active, screen->render_fit,
                         &screen->rect);
}

static bool
sc_screen_ocr_source_geometry(struct sc_screen *screen,
                              const AVFrame *frame, struct sc_pg_geometry *g) {
    if (!frame || frame->width <= 0 || frame->height <= 0
            || frame->crop_left >= (size_t) frame->width
            || frame->crop_right >= (size_t) frame->width - frame->crop_left
            || frame->crop_top >= (size_t) frame->height
            || frame->crop_bottom >= (size_t) frame->height - frame->crop_top) {
        return false;
    }
    *g = (struct sc_pg_geometry) {
        .source_width = frame->width, .source_height = frame->height,
        .crop_x = frame->crop_left, .crop_y = frame->crop_top,
        .crop_width = frame->width - frame->crop_left - frame->crop_right,
        .crop_height = frame->height - frame->crop_top - frame->crop_bottom,
        .orientation = screen->orientation, .fit = SC_PG_FIT,
        // Source identity only. Actual drawable DPI is queried on interaction,
        // not on each decoded frame when OCR is idle.
        .window_width = 1, .window_height = 1,
        .drawable_width = 1, .drawable_height = 1,
        .revision = screen->ocr_revision,
    };
    return sc_pg_geometry_valid(g);
}

static bool
sc_screen_ocr_same_source(const struct sc_pg_geometry *a,
                          const struct sc_pg_geometry *b) {
    return a->source_width == b->source_width && a->source_height == b->source_height
        && a->crop_x == b->crop_x && a->crop_y == b->crop_y
        && a->crop_width == b->crop_width && a->crop_height == b->crop_height
        && a->orientation == b->orientation;
}

// The legacy control renderer displays the AVFrame's whole pixel rectangle.
// D02 geometry works in post-crop coordinates. First fit the full frame for
// the exact control transform, then subtract/validate the actual source crop.
static bool
sc_screen_ocr_window_geometry(struct sc_screen *screen, struct sc_pg_geometry *full,
                              struct sc_pg_rect *d02_rect) {
    if (!screen->ocr_frame_valid || screen->rect.w <= 0 || screen->rect.h <= 0) {
        return false;
    }
    int ww, wh, dw, dh;
    if (!SDL_GetWindowSize(screen->window, &ww, &wh)
            || !SDL_GetRenderOutputSize(screen->renderer, &dw, &dh)
            || ww <= 0 || wh <= 0 || dw <= 0 || dh <= 0) {
        return false;
    }
    *full = screen->ocr_geometry;
    full->crop_x = full->crop_y = 0;
    full->crop_width = full->source_width;
    full->crop_height = full->source_height;
    full->window_width = ww;
    full->window_height = wh;
    full->drawable_width = dw;
    full->drawable_height = dh;
    full->fit = screen->render_fit == SC_RENDER_FIT_STRETCHED ? SC_PG_STRETCH
              : screen->render_fit == SC_RENDER_FIT_UNSCALED ? SC_PG_UNSCALED
              : SC_PG_FIT;
    return sc_pg_content_rect(full, d02_rect);
}

static bool
sc_screen_ocr_point(struct sc_screen *screen, float x, float y,
                     struct sc_pg_point *crop_point) {
    struct sc_pg_geometry full;
    struct sc_pg_rect rect;
    if (!isfinite(x) || !isfinite(y)
            || !sc_screen_ocr_window_geometry(screen, &full, &rect)) {
        return false;
    }
    if (x < 0 || y < 0 || x > full.window_width || y > full.window_height) return false;
    double px = x * (double) full.drawable_width / full.window_width;
    double py = y * (double) full.drawable_height / full.window_height;
    double ux = (px - screen->rect.x) / screen->rect.w;
    double uy = (py - screen->rect.y) / screen->rect.h;
    if (ux < 0 || uy < 0 || ux > 1 || uy > 1) return false;
    // Account for minor legacy integer/float fit rounding before applying
    // the shared orientation/mirror inverse. Black/unscaled clipped areas
    // are rejected by both checks.
    struct sc_pg_point win = {
        (rect.x0 + ux * (rect.x1 - rect.x0)) * full.window_width / full.drawable_width,
        (rect.y0 + uy * (rect.y1 - rect.y0)) * full.window_height / full.drawable_height,
    };
    struct sc_pg_point source;
    if (!sc_pg_inverse(&full, win, &source)) return false;
    const struct sc_pg_geometry *g = &screen->ocr_geometry;
    double sx = (source.x * full.source_width - g->crop_x) / g->crop_width;
    double sy = (source.y * full.source_height - g->crop_y) / g->crop_height;
    if (sx < 0 || sy < 0 || sx > 1 || sy > 1) return false;
    *crop_point = (struct sc_pg_point) {sx, sy};
    return true;
}

static bool
sc_screen_ocr_draw_point(struct sc_screen *screen,
                          const struct sc_pg_geometry *full, struct sc_pg_rect r,
                          struct sc_pg_point crop, struct sc_pg_point *pixel) {
    const struct sc_pg_geometry *g = &screen->ocr_geometry;
    struct sc_pg_point point = {
        (g->crop_x + crop.x * g->crop_width) / full->source_width,
        (g->crop_y + crop.y * g->crop_height) / full->source_height,
    };
    struct sc_pg_point win;
    if (!sc_pg_forward(full, point, &win)) return false;
    double px = win.x * full->drawable_width / full->window_width;
    double py = win.y * full->drawable_height / full->window_height;
    pixel->x = screen->rect.x + ((px - r.x0) / (r.x1 - r.x0)) * screen->rect.w;
    pixel->y = screen->rect.y + ((py - r.y0) / (r.y1 - r.y0)) * screen->rect.h;
    return true;
}

static void
sc_screen_ocr_outline(struct sc_screen *screen) {
    if (screen->presentation || !screen->ocr_frame_valid) {
        return;
    }
    if (!screen->ocr_roi_valid && !screen->ocr_drag_valid) {
        if (screen->ocr_selecting) {
            // Visible, local-only affordance while awaiting the drag.
            SDL_SetRenderDrawColor(screen->renderer, 35, 220, 235, 255);
            SDL_RenderRect(screen->renderer, &screen->rect);
        }
        return;
    }
    struct sc_pg_geometry full;
    struct sc_pg_rect rect;
    struct sc_pg_point a, b;
    struct sc_pg_rect roi = screen->ocr_roi;
    if (!sc_screen_ocr_window_geometry(screen, &full, &rect)
            || !sc_screen_ocr_draw_point(screen, &full, rect,
                     (struct sc_pg_point) {roi.x0, roi.y0}, &a)
            || !sc_screen_ocr_draw_point(screen, &full, rect,
                     (struct sc_pg_point) {roi.x1, roi.y1}, &b)) {
        return;
    }
    SDL_FRect box = {fmin(a.x, b.x), fmin(a.y, b.y),
                     fabs(a.x - b.x), fabs(a.y - b.y)};
    if (box.w > 0 && box.h > 0) {
        SDL_SetRenderDrawColor(screen->renderer, 35, 220, 235, 255);
        SDL_RenderRect(screen->renderer, &box); // main-only, never uploaded
    }
}

// render the texture to the renderer
//
// Set the update_content_rect flag if the window or content size may have
// changed, so that the content rectangle is recomputed
static bool
sc_screen_render(struct sc_screen *screen, bool update_content_rect) {
    assert(screen->window_shown);

    if (update_content_rect) {
        sc_screen_update_content_rect(screen);
    }

    SDL_Renderer *renderer = screen->renderer;
    struct sc_screen_bg_color bg = screen->bg;
    SDL_SetRenderDrawColor(renderer, bg.r, bg.g, bg.b, 0);
    sc_sdl_render_clear(renderer);

    SDL_Texture *texture = screen->is_icon_active
                         ? screen->icon_tex
                         : sc_texture_get(&screen->tex);
    bool ok = false;
    if (!texture) {
        goto end;
    }

    SDL_FRect geometry = screen->rect;
    enum sc_orientation orientation = screen->orientation;

    const SDL_FRect *srcrect = NULL;
    SDL_FRect frame_rect;
    if (!screen->is_icon_active) {
        struct sc_size frame_size = sc_texture_get_frame_size(&screen->tex);
        frame_rect.x = 0;
        frame_rect.y = 0;
        frame_rect.w = frame_size.width;
        frame_rect.h = frame_size.height;
        srcrect = &frame_rect;
    }

    if (orientation == SC_ORIENTATION_0) {
        // always align to a physical pixel
        geometry.x = (int32_t) geometry.x;
        geometry.y = (int32_t) geometry.y;
        ok = SDL_RenderTexture(renderer, texture, srcrect, &geometry);
    } else {
        unsigned cw_rotation = sc_orientation_get_rotation(orientation);
        double angle = 90 * cw_rotation;

        SDL_FRect *dstrect = NULL;
        SDL_FRect rect;
        if (sc_orientation_is_swap(orientation)) {
            rect.x = geometry.x + (geometry.w - geometry.h) / 2.f;
            rect.y = geometry.y + (geometry.h - geometry.w) / 2.f;
            rect.w = geometry.h;
            rect.h = geometry.w;
            dstrect = &rect;
        } else {
            dstrect = &geometry;
        }

        SDL_FlipMode flip = sc_orientation_is_mirror(orientation)
                              ? SDL_FLIP_HORIZONTAL : 0;

        // always align to a physical pixel
        dstrect->x = (int32_t) dstrect->x;
        dstrect->y = (int32_t) dstrect->y;
        ok = SDL_RenderTextureRotated(renderer, texture, srcrect, dstrect,
                                      angle, NULL, flip);
    }

    if (!ok) {
        LOGE("Could not render texture: %s", SDL_GetError());
    }

end:
    if (ok && screen->ocr_worker && SDL_IsMainThread()) sc_screen_ocr_outline(screen);
    bool presented = sc_sdl_render_present(renderer) && ok;
    // Resize event watches may be called from another thread; presentation
    // objects and SDL windows are strictly main-thread-owned.
    if (!presented && SDL_IsMainThread()) {
        sc_screen_presentation_invalidate(screen);
        if (screen->ocr_worker) sc_screen_ocr_reset(screen, true);
    }
    return presented;
}

static void
sc_screen_request_resize_display(struct sc_screen *screen, uint16_t width,
                                 uint16_t height) {
    assert(screen->flex_display);
    assert(!screen->camera);
    if (sc_orientation_is_swap(screen->orientation)) {
        uint16_t tmp = width;
        width = height;
        height = tmp;
    }

    LOGV("resize_display(%" PRIu16 ", %" PRIu16 ")", width, height);
    sc_controller_resize_display(screen->controller, width, height);
}

static void
sc_screen_on_resize(struct sc_screen *screen, const SDL_WindowEvent *event) {
    // This event can be triggered before the window is shown
    if (!screen->window_shown) {
        return;
    }

    assert(event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED
            || event->type == SDL_EVENT_WINDOW_RESIZED);

    if (event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
        sc_screen_render(screen, true);

        if (screen->flex_display) {
            assert(!(event->data1 & ~0xFFFF));
            assert(!(event->data2 & ~0xFFFF));
            uint16_t width = event->data1;
            uint16_t height = event->data2;

            struct sc_resize_tracker *tracker = &screen->resize_tracker;
            if (tracker->time
                    && sc_tick_now() >= tracker->time + SC_TICK_FROM_MS(3000)) {
                // Remove obsolete request
                tracker->time = 0;
            }
            if (tracker->time && tracker->size.width == width
                              && tracker->size.height == height) {
                // This resize event is the result of a previous (recent) resize
                // request triggered by a change in the frame's dimensions.
                LOGV("Ignore local resize: %" PRIu16 "x%" PRIu16,
                     width, height);
                tracker->time = 0;
            } else {
                sc_screen_request_resize_display(screen, width, height);
            }
        }
    }
}

#if defined(__APPLE__) || defined(_WIN32)
# define CONTINUOUS_RESIZING_WORKAROUND
#endif

#ifdef CONTINUOUS_RESIZING_WORKAROUND
// On Windows and MacOS, resizing blocks the event loop, so resizing events are
// not triggered. As a workaround, handle them in an event handler.
//
// <https://bugzilla.libsdl.org/show_bug.cgi?id=2077>
// <https://stackoverflow.com/a/40693139/1987178>
static bool
event_watcher(void *data, SDL_Event *event) {
    struct sc_screen *screen = data;
    assert(screen->video);

    if ((event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED
            || event->type == SDL_EVENT_WINDOW_RESIZED)
            && event->window.windowID == SDL_GetWindowID(screen->window)) {
        // In practice, it seems to always be called from the same thread in
        // that specific case. Anyway, it's just a workaround.
        sc_screen_on_resize(screen, &event->window);
    }

    return true;
}
#endif

static bool
sc_screen_frame_sink_open(struct sc_frame_sink *sink,
                          const AVCodecContext *ctx,
                          const struct sc_stream_session *session) {
    assert(ctx->pix_fmt == AV_PIX_FMT_YUV420P);

    struct sc_screen *screen = DOWNCAST(sink);

    if (ctx->width <= 0 || ctx->width > 0xFFFF
            || ctx->height <= 0 || ctx->height > 0xFFFF) {
        LOGE("Invalid video size: %dx%d", ctx->width, ctx->height);
        return false;
    }

    screen->current_session = *session;
    if (screen->ocr_worker) {
        sc_mutex_lock(&screen->mutex);
        screen->ocr_source_epoch = session->telemetry_epoch;
        sc_mutex_unlock(&screen->mutex);
    }

    assert(session->video.width && session->video.height);
    if (session->video.width > 0xFFFF || session->video.height > 0xFFFF) {
        LOGE("Size too large: %" PRIu32 "x%" PRIu32, session->video.width,
                                                     session->video.height);
        return false;
    }

    struct sc_size *size = malloc(sizeof(*size));
    if (!size) {
        LOG_OOM();
        return false;
    }
    size->width = session->video.width;
    size->height = session->video.height;

    bool ok = sc_push_event_with_data(SC_EVENT_OPEN_WINDOW, size);
    if (!ok) {
        free(size);
        return false;
    }

#ifndef NDEBUG
    screen->open = true;
#endif

    if (screen->session_metrics) {
        sc_session_metrics_codec(screen->session_metrics, ctx->codec_id);
    }

    // nothing to do, the screen is already open on the main thread
    return true;
}

static void
sc_screen_frame_sink_close(struct sc_frame_sink *sink) {
    struct sc_screen *screen = DOWNCAST(sink);
    (void) screen;
#ifndef NDEBUG
    screen->open = false;
#endif

    // nothing to do, the screen lifecycle is not managed by the frame producer
}

static enum sc_sink_result
sc_screen_frame_sink_push(struct sc_frame_sink *sink, const AVFrame *frame) {
    struct sc_screen *screen = DOWNCAST(sink);
    assert(screen->video);

    sc_mutex_lock(&screen->mutex);
    bool previous_skipped = sc_frame_buffer_has_frame(&screen->fb);
    int64_t skipped_pts = SC_TELEMETRY_NO_PTS;
    uint32_t skipped_epoch = 0;
    if (screen->telemetry && previous_skipped) {
        skipped_pts = sc_telemetry_frame_pts_us(screen->fb.pending_frame);
        skipped_epoch = screen->pending_epoch;
    }
    bool ok = sc_frame_buffer_push(&screen->fb, frame);
    sc_tick push_time = 0;
    if (ok && (screen->telemetry || screen->present_samples
                || screen->presentation_allowed || screen->ocr_worker)) {
        screen->pending_epoch = screen->current_session.telemetry_epoch;
        if (screen->telemetry) {
            push_time = sc_tick_now();
        }
    }
    screen->prevent_auto_resize = screen->current_session.video.client_resized;
    sc_mutex_unlock(&screen->mutex);
    if (!ok) {
        return SC_SINK_KO;
    }

    if (screen->telemetry) {
        sc_telemetry_record_at(screen->telemetry, SC_TELEMETRY_FRAME_ACCEPT,
                               1, screen->current_session.telemetry_epoch,
                               sc_telemetry_frame_pts_us(frame), 0, false,
                               push_time);
    }

    if (previous_skipped) {
        if (screen->telemetry) {
            sc_telemetry_record_at(screen->telemetry, SC_TELEMETRY_FRAME_DROP,
                                   1, skipped_epoch, skipped_pts, 0, false,
                                   push_time);
        }
        sc_fps_counter_add_skipped_frame(&screen->fps_counter);
        // The SC_EVENT_NEW_FRAME triggered for the previous frame will consume
        // this new frame instead
    } else {
        // Post the event on the UI thread
        bool ok = sc_push_event(SC_EVENT_NEW_FRAME);
        if (!ok) {
            return SC_SINK_KO;
        }
    }

    return SC_SINK_OK;
}

static enum sc_sink_result
sc_screen_frame_sink_push_session(struct sc_frame_sink *sink,
                                  const struct sc_stream_session *session) {
    struct sc_screen *screen = DOWNCAST(sink);
    screen->current_session = *session;
    if (screen->ocr_worker) {
        sc_mutex_lock(&screen->mutex);
        bool changed = screen->ocr_source_epoch != session->telemetry_epoch;
        screen->ocr_source_epoch = session->telemetry_epoch;
        sc_mutex_unlock(&screen->mutex);
        if (changed) {
            // No source frame or text crosses this notification.
            (void) sc_push_event(SC_EVENT_OCR_INVALIDATE);
        }
    }
    return SC_SINK_OK;
}

bool
sc_screen_init(struct sc_screen *screen,
               const struct sc_screen_params *params) {
    screen->controller = params->controller;
    screen->telemetry = NULL;
    screen->present_samples = NULL;
    screen->session_ready = NULL;
    screen->session_metrics = NULL;
    screen->pending_epoch = screen->resume_epoch = 0;
    screen->ocr_source_epoch = 0;
    screen->presentation = NULL;
    screen->presentation_allowed = params->presentation_allowed;
    screen->presentation_open_requested = params->presentation_open;
    screen->presentation_used = false;
    screen->presentation_display = params->presentation_display;
    screen->presentation_epoch = 0;
    screen->presentation_epoch_valid = false;
    screen->presentation_shortcut_keys = 0;
    static uint64_t ocr_session_counter;
    if (++ocr_session_counter == 0) ++ocr_session_counter;
    screen->ocr_worker = params->ocr_worker;
    screen->ocr_host = NULL;
    screen->ocr_window = NULL;
    screen->ocr_expected = (struct sc_ocr_identity) {0};
    screen->ocr_geometry = (struct sc_pg_geometry) {0};
    screen->ocr_roi = (struct sc_pg_rect) {0};
    screen->ocr_start = (struct sc_pg_point) {0};
    screen->ocr_session = ocr_session_counter;
    screen->ocr_revision = 1;
    screen->ocr_request = 0;
    screen->ocr_epoch = 0;
    screen->ocr_swallow_buttons = 0;
    screen->ocr_action = 0;
    screen->ocr_action_pending = false;
    screen->ocr_frame_valid = screen->ocr_selecting = screen->ocr_dragging = false;
    screen->ocr_drag_valid = screen->ocr_roi_valid = false;
    screen->ocr_shortcut_held = screen->ocr_escape_held = false;
    screen->ocr_settings_shortcut_held = false;

    screen->resize_pending = false;
    screen->window_shown = false;
    screen->paused = false;
    screen->resume_frame = NULL;
    screen->orientation = SC_ORIENTATION_0;
    screen->disconnected = false;
    screen->disconnect_started = false;

    screen->video = params->video;
    screen->camera = params->camera;
    screen->window_aspect_ratio_lock = params->window_aspect_ratio_lock;
    screen->render_fit = params->render_fit;
    screen->flex_display = params->flex_display;

    screen->bg.r = (params->background_color >> 16) & 0xFF;
    screen->bg.g = (params->background_color >> 8) & 0xFF;
    screen->bg.b = params->background_color & 0xFF;

    screen->req.x = params->window_x;
    screen->req.y = params->window_y;
    screen->req.width = params->window_width;
    screen->req.height = params->window_height;
    screen->req.fullscreen = params->fullscreen;
    screen->req.start_fps_counter = params->start_fps_counter;

    screen->prevent_auto_resize = false;

    screen->resize_tracker.time = 0;
    screen->resize_tracker.size.width = 0;
    screen->resize_tracker.size.height = 0;

    bool ok = sc_mutex_init(&screen->mutex);
    if (!ok) {
        return false;
    }

    ok = sc_frame_buffer_init(&screen->fb);
    if (!ok) {
        goto error_destroy_mutex;
    }

    if (!sc_fps_counter_init(&screen->fps_counter)) {
        goto error_destroy_frame_buffer;
    }

    if (screen->video) {
        screen->orientation = params->orientation;
        if (screen->orientation != SC_ORIENTATION_0) {
            LOGI("Initial display orientation set to %s",
                 sc_orientation_get_name(screen->orientation));
        }
    }

    // Always create the window hidden to prevent blinking during initialization
    uint32_t window_flags = SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
    if (params->always_on_top) {
        window_flags |= SDL_WINDOW_ALWAYS_ON_TOP;
    }
    if (params->window_borderless) {
        window_flags |= SDL_WINDOW_BORDERLESS;
    }
    if (params->video) {
        // The window will be shown on first frame
        window_flags |= SDL_WINDOW_RESIZABLE;
    }

    const char *title = params->window_title;
    assert(title);

    int x = SDL_WINDOWPOS_UNDEFINED;
    int y = SDL_WINDOWPOS_UNDEFINED;
    int width = 256;
    int height = 256;
    if (params->window_x != SC_WINDOW_POSITION_UNDEFINED) {
        x = params->window_x;
    }
    if (params->window_y != SC_WINDOW_POSITION_UNDEFINED) {
        y = params->window_y;
    }
    if (params->window_width) {
        width = params->window_width;
    }
    if (params->window_height) {
        height = params->window_height;
    }

    // The window will be positioned and sized on first video frame
    screen->window =
        sc_sdl_create_window(title, x, y, width, height, window_flags);
    if (!screen->window) {
        LOGE("Could not create window: %s", SDL_GetError());
        goto error_destroy_fps_counter;
    }

    // The window has been created with a size in logical units
    struct sc_size size = {
        .width = width,
        .height = height,
    };
    sc_screen_set_window_size(screen, size);

    screen->renderer = SDL_CreateRenderer(screen->window, NULL);
    if (!screen->renderer) {
        LOGE("Could not create renderer: %s", SDL_GetError());
        goto error_destroy_window;
    }

#ifdef SC_DISPLAY_FORCE_OPENGL_CORE_PROFILE
    screen->gl_context = NULL;

    // starts with "opengl"
    const char *renderer_name = SDL_GetRendererName(screen->renderer);
    bool use_opengl = renderer_name && !strncmp(renderer_name, "opengl", 6);
    if (use_opengl) {
        // Persuade macOS to give us something better than OpenGL 2.1.
        // If we create a Core Profile context, we get the best OpenGL version.
        bool ok = SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
                                      SDL_GL_CONTEXT_PROFILE_CORE);
        if (!ok) {
            LOGW("Could not set a GL Core Profile Context");
        }

        LOGD("Creating OpenGL Core Profile context");
        screen->gl_context = SDL_GL_CreateContext(screen->window);
        if (!screen->gl_context) {
            LOGE("Could not create OpenGL context: %s", SDL_GetError());
            goto error_destroy_renderer;
        }
    }
#endif

    bool mipmaps = params->video && params->mipmaps;
    ok = sc_texture_init(&screen->tex, screen->renderer, mipmaps,
                         params->hwdec_mode);
    if (!ok) {
        goto error_destroy_renderer;
    }

    if (params->text_input) {
        assert(params->kp && params->kp->ops->process_text);
        ok = SDL_StartTextInput(screen->window);
        if (!ok) {
            LOGE("Could not enable text input: %s", SDL_GetError());
            goto error_destroy_texture;
        }
    }

    screen->icon_tex = NULL;
    screen->is_icon_active = false;
    SDL_Surface *icon = sc_icon_load(SC_ICON_FILENAME_SCRCPY);
    if (icon) {
        if (!SDL_SetWindowIcon(screen->window, icon)) {
            LOGW("Could not set window icon: %s", SDL_GetError());
        }

        if (!params->video) {
            screen->content_size.width = icon->w;
            screen->content_size.height = icon->h;
            ok = sc_screen_set_texture_from_surface(screen, icon);
            if (!ok) {
                LOGE("Could not set icon: %s", SDL_GetError());
            }
        }

        sc_icon_destroy(icon);
    } else {
        // not fatal
        LOGE("Could not load icon");

        if (!params->video) {
            // Make sure the content size is initialized
            screen->content_size.width = 256;
            screen->content_size.height = 256;
        }
    }

    screen->frame = av_frame_alloc();
    if (!screen->frame) {
        LOG_OOM();
        goto error_destroy_texture;
    }

    struct sc_input_manager_params im_params = {
        .controller = params->controller,
        .fp = params->fp,
        .screen = screen,
        .kp = params->kp,
        .mp = params->mp,
        .gp = params->gp,
        .camera = params->camera,
        .mouse_bindings = params->mouse_bindings,
        .legacy_paste = params->legacy_paste,
        .clipboard_autosync = params->clipboard_autosync,
        .shortcut_mods = params->shortcut_mods,
    };

    sc_input_manager_init(&screen->im, &im_params);

    // Initialize even if not used for simplicity
    sc_mouse_capture_init(&screen->mc, screen->window, params->shortcut_mods);

#ifdef CONTINUOUS_RESIZING_WORKAROUND
    if (screen->video) {
        ok = SDL_AddEventWatch(event_watcher, screen);
        if (!ok) {
            LOGW("Could not add event watcher for continuous resizing: %s",
                 SDL_GetError());
        }
    }
#endif

    memset(&screen->current_session, 0, sizeof(screen->current_session));

    static const struct sc_frame_sink_ops ops = {
        .open = sc_screen_frame_sink_open,
        .close = sc_screen_frame_sink_close,
        .push = sc_screen_frame_sink_push,
        .push_session = sc_screen_frame_sink_push_session,
    };

    screen->frame_sink.ops = &ops;

#ifndef NDEBUG
    screen->open = false;
#endif

    if (!screen->video) {
        // Show the window immediately
        screen->window_shown = true;
        sc_sdl_show_window(screen->window);

        if (sc_screen_is_relative_mode(screen)) {
            // Capture mouse immediately if video mirroring is disabled
            sc_mouse_capture_set_active(&screen->mc, true);
        }
    }

    return true;

error_destroy_texture:
    sc_texture_destroy(&screen->tex);
error_destroy_renderer:
#ifdef SC_DISPLAY_FORCE_OPENGL_CORE_PROFILE
    if (screen->gl_context) {
        SDL_GL_DestroyContext(screen->gl_context);
    }
#endif
    SDL_DestroyRenderer(screen->renderer);
error_destroy_window:
    SDL_DestroyWindow(screen->window);
error_destroy_fps_counter:
    sc_fps_counter_destroy(&screen->fps_counter);
error_destroy_frame_buffer:
    sc_frame_buffer_destroy(&screen->fb);
error_destroy_mutex:
    sc_mutex_destroy(&screen->mutex);

    return false;
}

static void
sc_screen_show_initial_window(struct sc_screen *screen) {
    int x = screen->req.x != SC_WINDOW_POSITION_UNDEFINED
          ? screen->req.x : (int) SDL_WINDOWPOS_CENTERED;
    int y = screen->req.y != SC_WINDOW_POSITION_UNDEFINED
          ? screen->req.y : (int) SDL_WINDOWPOS_CENTERED;
    struct sc_point position = {
        .x = x,
        .y = y,
    };

    struct sc_size window_size = sc_screen_get_initial_optimal_size(screen);

    if (screen->flex_display
            && window_size.width == screen->content_size.width
            && window_size.height == screen->content_size.height) {
        // Avoid sending an unnecessary initial "resize display" request to the
        // server if the size has not changed.
        sc_screen_track_resize(screen, window_size);
    }

    assert(is_windowed(screen));
    set_aspect_ratio(screen, screen->content_size);
    sc_screen_set_window_size(screen, window_size);
    sc_sdl_set_window_position(screen->window, position);

    if (screen->req.fullscreen) {
        sc_screen_toggle_fullscreen(screen);
    }

    if (screen->req.start_fps_counter) {
        sc_fps_counter_start(&screen->fps_counter);
    }

    screen->window_shown = true;
    sc_sdl_show_window(screen->window);
    sc_screen_update_content_rect(screen);
}

void
sc_screen_hide_window(struct sc_screen *screen) {
    sc_screen_presentation_close(screen);
    sc_screen_ocr_reset(screen, true);
    sc_sdl_hide_window(screen->window);
    screen->window_shown = false;
}

void
sc_screen_interrupt(struct sc_screen *screen) {
    // Quit/error paths leave the event loop before joining background threads.
    // Close the audience synchronously on the UI thread, not after joining.
    sc_screen_presentation_close(screen);
    sc_screen_ocr_reset(screen, true);
    sc_fps_counter_interrupt(&screen->fps_counter);
}

static void
sc_screen_interrupt_disconnect(struct sc_screen *screen) {
    if (screen->disconnect_started) {
        sc_disconnect_interrupt(&screen->disconnect);
    }
}

void
sc_screen_join(struct sc_screen *screen) {
    sc_fps_counter_join(&screen->fps_counter);
    if (screen->disconnect_started) {
        sc_disconnect_join(&screen->disconnect);
    }
}

void
sc_screen_destroy(struct sc_screen *screen) {
#ifndef NDEBUG
    assert(!screen->open);
#endif
    sc_screen_presentation_close(screen);
    sc_screen_ocr_destroy(screen);
#ifdef CONTINUOUS_RESIZING_WORKAROUND
    if (screen->video) {
        SDL_RemoveEventWatch(event_watcher, screen);
    }
#endif
    if (screen->disconnect_started) {
        sc_disconnect_destroy(&screen->disconnect);
    }
    sc_texture_destroy(&screen->tex);
    av_frame_free(&screen->frame);
    if (screen->resume_frame) {
        av_frame_free(&screen->resume_frame);
    }
    sc_frame_buffer_destroy(&screen->fb);
#ifdef SC_DISPLAY_FORCE_OPENGL_CORE_PROFILE
    SDL_GL_DestroyContext(screen->gl_context);
#endif
    // Hardware frames may depend on resources owned by the renderer, so all
    // frames must be released before this point
    SDL_DestroyRenderer(screen->renderer);
    SDL_DestroyWindow(screen->window);
    sc_fps_counter_destroy(&screen->fps_counter);
    sc_mutex_destroy(&screen->mutex);

    SDL_Event event;
    bool has_event =
        sc_dequeue_event(SC_EVENT_DISCONNECTED_ICON_LOADED, &event);
    if (has_event) {
        assert(event.type == SC_EVENT_DISCONNECTED_ICON_LOADED);
        // The event was posted, but not handled, the icon must be freed
        SDL_Surface *dangling_icon = event.user.data1;
        sc_icon_destroy(dangling_icon);
    }

    has_event = sc_dequeue_event(SC_EVENT_OPEN_WINDOW, &event);
    if (has_event) {
        assert(event.type == SC_EVENT_OPEN_WINDOW);
        // The event was posted, but not handled, the size must be freed
        struct sc_size * size = event.user.data1;
        free(size);
    }
}

static void
resize_for_content(struct sc_screen *screen, struct sc_size old_content_size,
                   struct sc_size new_content_size) {
    assert(screen->video);

    struct sc_size target_size = new_content_size;
    if (!screen->flex_display) {
        struct sc_size window_size = sc_screen_get_window_size(screen);
        // Scale proportionally
        target_size.width = (uint32_t) window_size.width * target_size.width
                          / old_content_size.width;
        target_size.height = (uint32_t) window_size.height * target_size.height
                           / old_content_size.height;
    }
    target_size = sc_screen_get_optimal_size(screen, target_size,
                                             new_content_size, true);
    assert(is_windowed(screen));
    set_aspect_ratio(screen, new_content_size);
    sc_screen_set_window_size(screen, target_size);
}

static void
set_content_size(struct sc_screen *screen, struct sc_size new_content_size,
                 bool resize) {
    assert(screen->video);

    if (resize) {
        if (is_windowed(screen)) {
            resize_for_content(screen, screen->content_size, new_content_size);
        } else if (screen->flex_display) {
            // Force a display resize, the client cannot resize in fullscreen
            struct sc_size size = sc_screen_get_window_size(screen);
            sc_screen_request_resize_display(screen, size.width, size.height);
        } else if (!screen->resize_pending) {
            // Store the windowed size to be able to compute the optimal size
            // once fullscreen/maximized/minimized are disabled
            screen->windowed_content_size = screen->content_size;
            screen->resize_pending = true;
        }
    }

    screen->content_size = new_content_size;
}

static void
apply_pending_resize(struct sc_screen *screen) {
    assert(screen->video);

    assert(is_windowed(screen));
    if (screen->resize_pending) {
        resize_for_content(screen, screen->windowed_content_size,
                                   screen->content_size);
        screen->resize_pending = false;
    }
}

void
sc_screen_set_orientation(struct sc_screen *screen,
                          enum sc_orientation orientation) {
    assert(screen->video);

    if (orientation == screen->orientation) {
        return;
    }
    // Never present stale geometry/masks across an orientation transition.
    sc_screen_presentation_invalidate(screen);
    sc_screen_ocr_reset(screen, true);

    struct sc_size new_content_size =
        get_oriented_size(screen->frame_size, orientation);

    set_content_size(screen, new_content_size, true);

    screen->orientation = orientation;
    LOGI("Display orientation set to %s", sc_orientation_get_name(orientation));

    sc_screen_render(screen, true);
}

static bool
sc_screen_apply_frame(struct sc_screen *screen, bool can_resize,
                      uint32_t epoch) {
    assert(screen->video);
    assert(screen->window_shown);

    sc_fps_counter_add_rendered_frame(&screen->fps_counter);

    AVFrame *frame = screen->frame;
    struct sc_size new_frame_size = {frame->width, frame->height};

    if (!new_frame_size.width || !new_frame_size.height) {
        LOGE("Invalid frame size: %" PRIu32 "x%" PRIu32,
             new_frame_size.width, new_frame_size.height);
        sc_screen_presentation_invalidate(screen);
        sc_screen_ocr_reset(screen, true);
        return false;
    }
    struct sc_pg_geometry ocr_geometry;
    bool ocr_valid = screen->ocr_worker && !screen->presentation
        && sc_screen_ocr_source_geometry(screen, frame, &ocr_geometry);
    if (screen->ocr_frame_valid && (!ocr_valid || epoch != screen->ocr_epoch
            || !sc_screen_ocr_same_source(&screen->ocr_geometry, &ocr_geometry))) {
        sc_screen_ocr_reset(screen, true);
    }
    if (screen->presentation_epoch_valid && epoch != screen->presentation_epoch) {
        sc_screen_presentation_invalidate(screen);
    }

    if (screen->frame_size.width != new_frame_size.width
            || screen->frame_size.height != new_frame_size.height) {

        // frame dimension changed
        sc_screen_presentation_invalidate(screen);
        screen->frame_size = new_frame_size;

        struct sc_size new_content_size =
            get_oriented_size(new_frame_size, screen->orientation);

        if (screen->flex_display) {
            sc_screen_track_resize(screen, new_content_size);
        }

        set_content_size(screen, new_content_size, can_resize);
        sc_screen_update_content_rect(screen);
    }

    bool ok = sc_texture_prepare(&screen->tex, frame);
    if (!ok) {
        sc_screen_presentation_invalidate(screen);
        sc_screen_ocr_reset(screen, true);
        return false;
    }

    ok = sc_texture_update(&screen->tex, frame);
    if (!ok) {
        // The texture creation or update may fail in some cases, for example on
        // Windows with D3D9 when the window is minimized:
        // <https://github.com/Genymobile/scrcpy/issues/3947>
        //
        // This is not a fatal error.
        LOGW("Could not update the texture");
        sc_screen_presentation_invalidate(screen);
        sc_screen_ocr_reset(screen, true);
        return true;
    }

    bool presented = sc_screen_render(screen, false);
    if (presented && !screen->is_icon_active) {
        if (ocr_valid && !screen->disconnected
                && sc_screen_ocr_epoch_current(screen, epoch)) {
            screen->ocr_geometry = ocr_geometry;
            screen->ocr_geometry.revision = screen->ocr_revision;
            screen->ocr_epoch = epoch;
            screen->ocr_frame_valid = true;
        }
        if (screen->session_metrics) {
            sc_session_metrics_presented(screen->session_metrics);
        }
        if (screen->session_ready) {
            sc_session_ready(&screen->session_ready, false);
        }
        // Only new, successfully submitted video frames. Repaints, icons
        // and failed texture updates are not additional video frames.
        // The independent observer samples first, identically in A/B runs.
        if (screen->present_samples) {
            sc_present_samples_record(screen->present_samples, epoch);
        }
        if (screen->telemetry) {
            sc_telemetry_record(screen->telemetry, SC_TELEMETRY_PRESENT, 1, epoch,
                                sc_telemetry_frame_pts_us(frame), 0, false);
        }
        // Secondary output is independent and cannot block/control input routing.
        // Ignore paused resume snapshots, repaints and any failed main render.
        if (screen->presentation && !screen->paused && !screen->disconnected) {
            sc_presentation_submit(screen->presentation, frame,
                                   screen->orientation, epoch);
            screen->presentation_epoch = epoch;
            screen->presentation_epoch_valid = true;
        }
    }
    return true;
}

static bool
sc_screen_update_frame(struct sc_screen *screen) {
    assert(screen->video);

    if (screen->paused) {
        if (!screen->resume_frame) {
            screen->resume_frame = av_frame_alloc();
            if (!screen->resume_frame) {
                LOG_OOM();
                return false;
            }
        } else {
            av_frame_unref(screen->resume_frame);
        }
        sc_mutex_lock(&screen->mutex);
        sc_frame_buffer_consume(&screen->fb, screen->resume_frame);
        screen->resume_epoch = screen->pending_epoch;
        sc_mutex_unlock(&screen->mutex);
        return true;
    }

    av_frame_unref(screen->frame);
    sc_mutex_lock(&screen->mutex);
    sc_frame_buffer_consume(&screen->fb, screen->frame);
    // read with lock held
    bool can_resize = !screen->prevent_auto_resize;
    uint32_t epoch = screen->pending_epoch;
    sc_mutex_unlock(&screen->mutex);
    return sc_screen_apply_frame(screen, can_resize, epoch);
}

void
sc_screen_set_paused(struct sc_screen *screen, bool paused) {
    assert(screen->video);

    if (!paused && !screen->paused) {
        // nothing to do
        return;
    }
    // Both pause and resume require a fresh private preview + confirmation.
    sc_screen_presentation_invalidate(screen);
    sc_screen_ocr_reset(screen, true);

    if (screen->paused && screen->resume_frame) {
        // If display screen was paused, refresh the frame immediately, even if
        // the new state is also paused.
        av_frame_free(&screen->frame);
        screen->frame = screen->resume_frame;
        screen->resume_frame = NULL;
        bool ok = sc_screen_apply_frame(screen, true, screen->resume_epoch);
        if (!ok) {
            LOGE("Resume frame update failed");
        }
    }

    if (!paused) {
        LOGI("Display screen unpaused");
    } else if (!screen->paused) {
        LOGI("Display screen paused");
    } else {
        LOGI("Display screen re-paused");
    }

    screen->paused = paused;
}

void
sc_screen_toggle_fullscreen(struct sc_screen *screen) {
    assert(screen->video);

    bool req_fullscreen =
        !(SDL_GetWindowFlags(screen->window) & SDL_WINDOW_FULLSCREEN);

    bool ok = SDL_SetWindowFullscreen(screen->window, req_fullscreen);
    if (!ok) {
        LOGW("Could not switch fullscreen mode: %s", SDL_GetError());
        return;
    }

    LOGD("Requested %s mode", req_fullscreen ? "fullscreen" : "windowed");
}

void
sc_screen_resize_to_fit(struct sc_screen *screen) {
    assert(screen->video);

    if (!is_windowed(screen)) {
        return;
    }

    if (screen->render_fit == SC_RENDER_FIT_STRETCHED) {
        // nothing to do
        return;
    }

    struct sc_size window_size = sc_screen_get_window_size(screen);

    if (screen->render_fit == SC_RENDER_FIT_UNSCALED) {
        struct sc_size content_size = screen->content_size;
        set_aspect_ratio(screen, content_size);
        sc_screen_set_window_size(screen, content_size);

        float x_offset = 0;
        if (content_size.width < window_size.width) {
            x_offset = (window_size.width - content_size.width) / 2.f;
        }
        float y_offset = 0;
        if (content_size.height < window_size.height) {
            y_offset = (window_size.height - content_size.height) / 2.f;
        }
        assert(x_offset >= 0 && y_offset >= 0);
        if (x_offset || y_offset) {
            // The window position is always expressed in SDL window
            // coordinates
            float scale = sc_sdl_get_window_pixel_density(screen->window);

            struct sc_point pos = sc_sdl_get_window_position(screen->window);
            pos.x += (int32_t) ((x_offset / scale) + 0.5f);
            pos.y += (int32_t) ((y_offset / scale) + 0.5f);
            sc_sdl_set_window_position(screen->window, pos);
        }

        LOGD("Resized to content size: %ux%u", content_size.width,
                                               content_size.height);
        return;
    }

    assert(screen->render_fit == SC_RENDER_FIT_LETTERBOX);

    struct sc_size optimal_size =
        sc_screen_get_optimal_size(screen, window_size, screen->content_size,
                                   false);

    // Center the window related to the device screen
    assert(optimal_size.width <= window_size.width);
    assert(optimal_size.height <= window_size.height);

    float x_offset = (window_size.width - optimal_size.width) / 2.f;
    float y_offset = (window_size.height - optimal_size.height) / 2.f;

    // The window position is always expressed in SDL window coordinates
    float scale = sc_sdl_get_window_pixel_density(screen->window);

    struct sc_point pos = sc_sdl_get_window_position(screen->window);
    pos.x += (int32_t) ((x_offset / scale) + 0.5f);
    pos.y += (int32_t) ((y_offset / scale) + 0.5f);

    set_aspect_ratio(screen, screen->content_size);
    sc_screen_set_window_size(screen, optimal_size);
    sc_sdl_set_window_position(screen->window, pos);
    LOGD("Resized to optimal size: %ux%u", optimal_size.width,
                                           optimal_size.height);
}

void
sc_screen_resize_to_pixel_perfect(struct sc_screen *screen) {
    assert(screen->video);

    if (!is_windowed(screen)) {
        return;
    }

    struct sc_size content_size = screen->content_size;
    set_aspect_ratio(screen, content_size);
    sc_screen_set_window_size(screen, content_size);
    LOGD("Resized to pixel-perfect: %ux%u", content_size.width,
                                            content_size.height);
}

static void
sc_disconnect_on_icon_loaded(struct sc_disconnect *d, SDL_Surface *icon,
                             void *userdata) {
    (void) d;
    (void) userdata;

    bool ok = sc_push_event_with_data(SC_EVENT_DISCONNECTED_ICON_LOADED, icon);
    if (!ok) {
        sc_icon_destroy(icon);
    }
}

static void
sc_disconnect_on_timeout(struct sc_disconnect *d, void *userdata) {
    (void) d;
    (void) userdata;

    bool ok = sc_push_event(SC_EVENT_DISCONNECTED_TIMEOUT);
    (void) ok; // ignore failure
}

static bool
sc_screen_event_window_id(const SDL_Event *event, SDL_WindowID *id) {
    if (event->type >= SDL_EVENT_WINDOW_FIRST
            && event->type <= SDL_EVENT_WINDOW_LAST) {
        *id = event->window.windowID;
        return true;
    }
    switch (event->type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            *id = event->key.windowID;
            return true;
        case SDL_EVENT_TEXT_EDITING:
            *id = event->edit.windowID;
            return true;
        case SDL_EVENT_TEXT_INPUT:
            *id = event->text.windowID;
            return true;
        case SDL_EVENT_MOUSE_MOTION:
            *id = event->motion.windowID;
            return true;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            *id = event->button.windowID;
            return true;
        case SDL_EVENT_MOUSE_WHEEL:
            *id = event->wheel.windowID;
            return true;
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_MOTION:
            *id = event->tfinger.windowID;
            return true;
        case SDL_EVENT_DROP_FILE:
        case SDL_EVENT_DROP_TEXT:
        case SDL_EVENT_DROP_BEGIN:
        case SDL_EVENT_DROP_COMPLETE:
        case SDL_EVENT_DROP_POSITION:
            *id = event->drop.windowID;
            return true;
        default:
            return false; // Gamepad and other global events have no window.
    }
}

static bool
sc_screen_presentation_shortcut(struct sc_screen *screen,
                                const SDL_KeyboardEvent *key) {
    // Unmodified F11 is the existing fullscreen key. Reserve only these
    // fixed Alt+Shift chords, independent of --shortcut-mod, and consume
    // their release even when modifiers were released first or focus changed.
    unsigned bit;
    switch (key->key) {
        case SDLK_F11: bit = 1; break;
        case SDLK_F12: bit = 2; break;
        default: return false;
    }
    bool chord = (key->mod & SDL_KMOD_ALT) && (key->mod & SDL_KMOD_SHIFT)
                && !(key->mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI));
    bool held = screen->presentation_shortcut_keys & bit;
    if (key->type == SDL_EVENT_KEY_UP) {
        screen->presentation_shortcut_keys &= ~bit;
        return chord || held;
    }
    if (key->repeat) {
        return chord || held;
    }
    screen->presentation_shortcut_keys &= ~bit;
    if (!chord) {
        return false;
    }
    screen->presentation_shortcut_keys |= bit;
    if (sc_screen_is_relative_mode(screen)) {
        // Suppress toggling capture on release of the shortcut modifier.
        screen->mc.mouse_capture_key_pressed = SDLK_UNKNOWN;
    }
    if (bit == 1) {
        if (screen->presentation) {
            sc_screen_presentation_close(screen);
        } else {
            sc_screen_presentation_open(screen);
        }
    } else if (screen->presentation) {
        sc_presentation_blackout(screen->presentation);
    }
    return true;
}

static bool
sc_screen_consume_presentation_event(struct sc_screen *screen,
                                     const SDL_Event *event) {
    if (!screen->presentation) {
        // Keep the normal decoded-frame hot path unchanged, including after
        // closing presentation mode. No accessory can post scrcpy main frames.
        if (event->type == SC_EVENT_NEW_FRAME) {
            return false;
        }
        if (!screen->presentation_used) {
            if ((event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP)
                    && (event->key.key == SDLK_F11 || event->key.key == SDLK_F12)
                    && (!event->key.windowID
                        || event->key.windowID == SDL_GetWindowID(screen->window))) {
                return sc_screen_presentation_shortcut(screen, &event->key);
            }
            return false;
        }
    }
    SDL_WindowID main_id = SDL_GetWindowID(screen->window);
    if (screen->presentation
            && sc_presentation_is_closed(screen->presentation)) {
        sc_screen_presentation_close(screen);
    }
    if ((event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP)
            && (event->key.windowID == main_id || screen->presentation)
            && sc_screen_presentation_shortcut(screen, &event->key)) {
        return true;
    }
    if (event->type == SDL_EVENT_RENDER_TARGETS_RESET
            || event->type == SDL_EVENT_RENDER_DEVICE_RESET
            || event->type == SDL_EVENT_RENDER_DEVICE_LOST) {
        // A global/main renderer failure invalidates the source too.
        // Secondary renderer resets are handled by the presentation module.
        if (!event->render.windowID || event->render.windowID == main_id) {
            sc_screen_presentation_invalidate(screen);
        }
    }
    if (screen->presentation) {
        bool consumed = sc_presentation_handle_event(screen->presentation, event);
        if (sc_presentation_is_closed(screen->presentation)) {
            sc_screen_presentation_close(screen);
        }
        if (consumed) {
            return true;
        }
    }

    // All remaining window-targeted events must belong to the main control
    // window. This also covers queued events from an accessory just closed.
    // If its ID cannot be established, deny ambiguous input after creating
    // any presentation window. Preserve legacy zero-ID behavior otherwise.
    SDL_WindowID id;
    return sc_screen_event_window_id(event, &id) && id != main_id
        && (id || screen->presentation_used);
}

static void
sc_screen_presentation_click(struct sc_screen *screen, const SDL_Event *event) {
    // Only ordinary PC left-clicks reaching the control input path qualify.
    // Never issue an additional Android input event for annotations.
    if (!screen->presentation || !screen->window_shown || !screen->video
            || screen->paused || screen->disconnected || !screen->im.controller
            || !screen->im.mp || screen->im.mp->relative_mode
            || event->type != SDL_EVENT_MOUSE_BUTTON_DOWN
            || event->button.button != SDL_BUTTON_LEFT
            || event->button.which == SDL_TOUCH_MOUSEID
            || event->button.windowID != SDL_GetWindowID(screen->window)
            || (SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_SHIFT))
            || !screen->rect.w || !screen->rect.h
            || !screen->frame_size.width || !screen->frame_size.height
            || !sc_screen_content_contains(screen, event->button.x,
                                           event->button.y)) {
        return;
    }
    struct sc_point point = sc_screen_convert_window_to_frame_coords(
        screen, event->button.x, event->button.y);
    const AVFrame *frame = screen->frame;
    size_t w = screen->frame_size.width;
    size_t h = screen->frame_size.height;
    if (point.x < 0 || point.y < 0 || frame->crop_left >= w
            || frame->crop_right >= w - frame->crop_left
            || frame->crop_top >= h || frame->crop_bottom >= h - frame->crop_top) {
        return;
    }
    size_t left = frame->crop_left;
    size_t top = frame->crop_top;
    size_t right = w - frame->crop_right;
    size_t bottom = h - frame->crop_bottom;
    size_t x = point.x;
    size_t y = point.y;
    if (x < left || x > right || y < top || y > bottom) {
        return; // Click outside the presentation's source crop.
    }
    sc_presentation_click(screen->presentation,
                          (double) (x - left) / (right - left),
                          (double) (y - top) / (bottom - top));
}

static void
sc_screen_ocr_action(void *userdata, enum sc_ocr_result_action action) {
    struct sc_screen *screen = userdata;
    if (action != SC_OCR_RESULT_RETRY) {
        // Privacy revocation takes effect even if posting a UI event fails.
        // Do not destroy the native HWND from inside its own window procedure.
        screen->ocr_expected = (struct sc_ocr_identity) {0};
        if (screen->ocr_host) sc_ocr_host_cancel(screen->ocr_host);
    }
    if (action == SC_OCR_RESULT_LANGUAGES_CHANGED) {
        // A result in the previous language is no longer reviewable. Keep
        // the selected ROI, if any, until the operator explicitly retries.
        if (++screen->ocr_revision == 0) ++screen->ocr_revision;
    }
    screen->ocr_action = action;
    screen->ocr_action_pending = true;
    (void) sc_push_event(SC_EVENT_OCR_RESULT);
}

static bool
sc_screen_ocr_show(struct sc_screen *screen, const char *original,
                    const char *translation, const char *status) {
    if (screen->presentation || screen->disconnected) return false;
    if (!screen->ocr_window) {
        screen->ocr_window = sc_ocr_result_window_create(sc_screen_ocr_action, screen);
    }
    if (!screen->ocr_window) {
        // Never send recognized text to the log or another fallback surface.
        LOGW("Local OCR result window unavailable");
        return false;
    }
    return sc_ocr_result_window_show(screen->ocr_window, original, translation, status);
}

static bool
sc_screen_ocr_submit(struct sc_screen *screen) {
    if (!screen->ocr_worker || screen->presentation || screen->disconnected
            || screen->paused || !screen->ocr_frame_valid || !screen->ocr_roi_valid) {
        return false;
    }
    if (!sc_screen_ocr_epoch_current(screen, screen->ocr_epoch)) {
        sc_screen_ocr_reset(screen, true);
        return false;
    }
    if (screen->ocr_host) sc_ocr_host_cancel(screen->ocr_host);
    screen->ocr_expected = (struct sc_ocr_identity) {0};
    if (!sc_screen_ocr_show(screen, NULL, NULL, "Đang nhận dạng cục bộ…")) {
        return false;
    }
    const char *source_tag, *target_code;
    if (!sc_ocr_result_window_languages(screen->ocr_window, &source_tag, &target_code)) {
        sc_screen_ocr_show(screen, NULL, NULL, "Chọn mã ngôn ngữ nguồn và đích hợp lệ.");
        return false;
    }
    struct sc_pg_geometry current;
    if (!sc_screen_ocr_source_geometry(screen, screen->frame, &current)
            || !sc_screen_ocr_same_source(&screen->ocr_geometry, &current)) {
        sc_screen_ocr_reset(screen, true);
        return false;
    }
    struct sc_ocr_image image;
    enum sc_ocr_copy_result copied =
        sc_ocr_copy_roi(screen->frame, &current, screen->ocr_roi, &image);
    if (copied != SC_OCR_COPY_OK) {
        const char *message = copied == SC_OCR_COPY_UNSUPPORTED
            ? "Không hỗ trợ đọc khung hình GPU hoặc định dạng ảnh này. Bộ giải mã không bị thay đổi."
            : copied == SC_OCR_COPY_OOM
            ? "Không đủ bộ nhớ để đọc vùng đã chọn."
            : "Vùng đã chọn không hợp lệ. Hãy kéo chọn lại.";
        sc_screen_ocr_show(screen, NULL, NULL, message);
        return false;
    }
    if (!screen->ocr_host) screen->ocr_host = sc_ocr_host_create(screen->ocr_worker);
    if (!screen->ocr_host) {
        sc_ocr_image_destroy(&image);
        sc_screen_ocr_show(screen, NULL, NULL, "Không mở được bộ nhận dạng cục bộ.");
        return false;
    }
    if (++screen->ocr_request == 0) ++screen->ocr_request;
    struct sc_ocr_identity id = {screen->ocr_session,
        (uint64_t) screen->ocr_epoch + 1, screen->ocr_revision, screen->ocr_request};
    if (!sc_ocr_host_submit_languages(screen->ocr_host, id, image.pixels, image.width,
                                      image.height, source_tag, target_code)) {
        sc_ocr_image_destroy(&image);
        sc_screen_ocr_show(screen, NULL, NULL, "Không gửi được yêu cầu nhận dạng.");
        return false;
    }
    // Only the independent ROI buffer was transferred; never retain AVFrames.
    screen->ocr_expected = id;
    return true;
}

static void
sc_screen_ocr_toggle(struct sc_screen *screen);

static void
sc_screen_ocr_results(struct sc_screen *screen) {
    if (screen->ocr_action_pending) {
        enum sc_ocr_result_action action = screen->ocr_action;
        screen->ocr_action_pending = false;
        if (action == SC_OCR_RESULT_LANGUAGES_CHANGED) {
            // Callback already cleared the view and revoked the job. Do not
            // hide the chooser, discard a valid ROI, or implicitly translate.
        } else if (action == SC_OCR_RESULT_SELECT) {
            if (!screen->presentation && !screen->disconnected) {
                SDL_RaiseWindow(screen->window);
                sc_screen_ocr_toggle(screen);
            }
        } else if (action == SC_OCR_RESULT_RETRY && !screen->presentation
                && !screen->disconnected && !screen->paused
                && screen->ocr_frame_valid && screen->ocr_roi_valid) {
            sc_screen_ocr_submit(screen);
        } else if (action == SC_OCR_RESULT_RETRY && !screen->presentation
                   && !screen->disconnected) {
            sc_screen_ocr_show(screen, NULL, NULL,
                "Chưa có vùng hợp lệ để thử lại. Bấm Chọn vùng.");
        } else {
            sc_screen_ocr_reset(screen, false);
            if (screen->window_shown) sc_screen_render(screen, false);
        }
    }
    if (!screen->ocr_host) return;
    struct sc_ocr_result result;
    while (sc_ocr_host_take_result(screen->ocr_host, &result)) {
        // Validate every scope/version, including a queued result that arrives
        // after a geometry/privacy transition or explicit clear.
        if (!screen->presentation && !screen->disconnected && !screen->paused
                && screen->ocr_frame_valid && screen->ocr_roi_valid
                && sc_screen_ocr_epoch_current(screen, screen->ocr_epoch)
                && sc_ocr_id_valid(screen->ocr_expected)
                && sc_ocr_id_equal(result.id, screen->ocr_expected)) {
            const char *status;
            switch (result.status) {
                case SC_OCR_OK:
                    switch (result.translation_status) {
                        case SC_OCR_TRANSLATED:
                            status = "Ảnh tại thời điểm chọn. Kiểm tra lại mã/URL.";
                            break;
                        case SC_OCR_NO_MODEL:
                            status = "Chưa có mô hình dịch cục bộ. Văn bản OCR gốc vẫn có.";
                            break;
                        case SC_OCR_TRANSLATION_UNSUPPORTED:
                            status = "Mô hình không hỗ trợ cặp ngôn ngữ này. Văn bản OCR gốc vẫn có.";
                            break;
                        case SC_OCR_TRANSLATION_TIMEOUT:
                            status = "Dịch cục bộ quá thời gian. Văn bản OCR gốc vẫn có.";
                            break;
                        case SC_OCR_TRANSLATION_INVALID:
                            status = "Bản dịch không hợp lệ. Văn bản OCR gốc vẫn có.";
                            break;
                        default:
                            status = "Không có bản dịch cục bộ. Văn bản OCR gốc vẫn có.";
                            break;
                    }
                    break;
                case SC_OCR_NO_TEXT: status = "Không nhận dạng được chữ trong vùng."; break;
                case SC_OCR_UNAVAILABLE: status = "OCR Windows hoặc gói ngôn ngữ nguồn đã chọn chưa có hoặc không khả dụng."; break;
                case SC_OCR_TIMEOUT: status = "Nhận dạng quá thời gian. Hãy thử lại."; break;
                case SC_OCR_UNSUPPORTED: status = "Không hỗ trợ ảnh, vùng chọn hoặc ngôn ngữ này."; break;
                default: status = "Không nhận dạng được vùng đã chọn. Hãy thử lại."; break;
            }
            sc_screen_ocr_show(screen,
                result.status == SC_OCR_OK ? result.original : NULL,
                result.status == SC_OCR_OK && result.translation_status == SC_OCR_TRANSLATED
                    ? result.translation : NULL, status);
            screen->ocr_expected = (struct sc_ocr_identity) {0};
        }
        sc_ocr_result_destroy(&result);
    }
}

static void
sc_screen_ocr_toggle(struct sc_screen *screen) {
    if (screen->presentation) {
        LOGW("Local OCR is disabled during presentation");
        return;
    }
    if (screen->ocr_selecting) {
        sc_screen_ocr_reset(screen, false);
        sc_screen_render(screen, false);
        return;
    }
    // A new selection revokes the previous job and its private result.
    bool redraw = screen->ocr_roi_valid;
    sc_screen_ocr_reset(screen, false);
    if (redraw && screen->window_shown) sc_screen_render(screen, false);
    if (!screen->ocr_worker) {
        sc_screen_ocr_show(screen, NULL, NULL, "Chưa cấu hình bộ nhận dạng cục bộ.");
        return;
    }
    const char *source_tag, *target_code;
    if (!sc_ocr_result_window_languages(screen->ocr_window, &source_tag, &target_code)) {
        sc_screen_ocr_show(screen, NULL, NULL, "Chọn mã ngôn ngữ nguồn và đích hợp lệ.");
        return;
    }
    if (!screen->video || !screen->window_shown || screen->camera
            || screen->disconnected || screen->paused || !screen->ocr_frame_valid) {
        sc_screen_ocr_show(screen, NULL, NULL, "Cần khung video màn hình đang hiển thị.");
        return;
    }
    if (!sc_screen_ocr_epoch_current(screen, screen->ocr_epoch)) {
        sc_screen_ocr_reset(screen, true);
        sc_screen_ocr_show(screen, NULL, NULL, "Nguồn video đã đổi. Hãy đợi khung mới.");
        return;
    }
    if (sc_screen_is_relative_mode(screen) || screen->im.mouse_buttons_state) {
        sc_screen_ocr_show(screen, NULL, NULL, "Hãy dùng chuột tuyệt đối và thả các nút chuột trước khi chọn vùng.");
        return;
    }
    const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(screen->frame->format);
    if (!desc || screen->frame->hw_frames_ctx || (desc->flags & AV_PIX_FMT_FLAG_HWACCEL)) {
        sc_screen_ocr_show(screen, NULL, NULL,
            "Chưa hỗ trợ đọc khung hình GPU. Bộ giải mã không bị thay đổi.");
        return;
    }
    screen->ocr_selecting = true;
    LOGI("Local OCR: drag a rectangle with the left mouse button (Escape to cancel)");
    sc_screen_render(screen, false);
}

static void
sc_screen_ocr_settings(struct sc_screen *screen) {
    if (screen->presentation || screen->disconnected) {
        LOGW("Local OCR is disabled during presentation or disconnection");
        return;
    }
    // Settings opens privately without taking a sample or arming a drag.
    bool redraw = screen->ocr_selecting || screen->ocr_roi_valid;
    sc_screen_ocr_reset(screen, false);
    if (redraw && screen->window_shown) sc_screen_render(screen, false);
    sc_screen_ocr_show(screen, NULL, NULL,
        screen->ocr_worker
            ? "Chọn ngôn ngữ nguồn và đích, sau đó bấm Chọn vùng để nhận dạng."
            : "Chưa cấu hình bộ nhận dạng cục bộ.");
}

static void
sc_screen_ocr_drag_to(struct sc_screen *screen, float x, float y) {
    struct sc_pg_point point;
    if (!screen->ocr_drag_valid || !sc_screen_ocr_point(screen, x, y, &point)) {
        screen->ocr_drag_valid = false;
        return;
    }
    screen->ocr_roi = (struct sc_pg_rect) {
        fmin(screen->ocr_start.x, point.x), fmin(screen->ocr_start.y, point.y),
        fmax(screen->ocr_start.x, point.x), fmax(screen->ocr_start.y, point.y),
    };
}

static bool
sc_screen_ocr_handle_event(struct sc_screen *screen, const SDL_Event *event) {
    bool active = screen->ocr_selecting || screen->ocr_roi_valid;
    if ((active || event->type == SC_EVENT_OCR_INVALIDATE) && screen->ocr_frame_valid
            && !sc_screen_ocr_epoch_current(screen, screen->ocr_epoch)) {
        sc_screen_ocr_reset(screen, true);
        if (screen->window_shown) sc_screen_render(screen, false);
    }
    if (event->type == SC_EVENT_OCR_INVALIDATE) return true;
    if (event->type == SC_EVENT_OCR_RESULT) {
        sc_screen_ocr_results(screen);
        return true;
    }
    if (event->type == SDL_EVENT_RENDER_TARGETS_RESET
            || event->type == SDL_EVENT_RENDER_DEVICE_RESET
            || event->type == SDL_EVENT_RENDER_DEVICE_LOST) {
        if (!event->render.windowID
                || event->render.windowID == SDL_GetWindowID(screen->window)) {
            sc_screen_ocr_reset(screen, true);
        }
        return false;
    }
    SDL_WindowID id;
    if (!sc_screen_event_window_id(event, &id)) {
        return false;
    }
    if (id != SDL_GetWindowID(screen->window)) {
        // Unattributed events must not accidentally enter Android input
        // during local ROI selection or complete a swallowed press.
        if (id) return false;
        if (event->type == SDL_EVENT_KEY_UP) {
            if (event->key.key == SDLK_F10 && screen->ocr_shortcut_held) {
                screen->ocr_shortcut_held = false;
                return true;
            }
            if (event->key.key == SDLK_F9 && screen->ocr_settings_shortcut_held) {
                screen->ocr_settings_shortcut_held = false;
                return true;
            }
            if (event->key.key == SDLK_ESCAPE && screen->ocr_escape_held) {
                screen->ocr_escape_held = false;
                return true;
            }
        }
        if (event->type == SDL_EVENT_MOUSE_BUTTON_UP && event->button.button > 0
                && event->button.button <= 32) {
            uint32_t bit = UINT32_C(1) << (event->button.button - 1);
            bool swallowed = screen->ocr_swallow_buttons & bit;
            screen->ocr_swallow_buttons &= ~bit;
            if (swallowed || screen->ocr_selecting) {
                sc_screen_ocr_reset(screen, false);
                if (screen->window_shown) sc_screen_render(screen, false);
                return true;
            }
        }
        if (!screen->ocr_selecting) return false;
        switch (event->type) {
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                if (event->button.button > 0 && event->button.button <= 32)
                    screen->ocr_swallow_buttons |= UINT32_C(1) << (event->button.button - 1);
                screen->ocr_drag_valid = false;
                return true;
            case SDL_EVENT_MOUSE_MOTION:
            case SDL_EVENT_MOUSE_WHEEL:
            case SDL_EVENT_FINGER_DOWN:
            case SDL_EVENT_FINGER_UP:
            case SDL_EVENT_FINGER_MOTION:
                return true;
            default:
                return false;
        }
    }
    // Only a fixed local chord activates OCR; a release remains local even
    // when the activation failed or modifier keys have been released first.
    if (event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP) {
        const SDL_KeyboardEvent *key = &event->key;
        bool down = event->type == SDL_EVENT_KEY_DOWN;
        if (key->key == SDLK_F10 || key->key == SDLK_F9) {
            bool settings = key->key == SDLK_F9;
            bool *shortcut_held = settings ? &screen->ocr_settings_shortcut_held
                                           : &screen->ocr_shortcut_held;
            bool chord = (key->mod & SDL_KMOD_ALT) && (key->mod & SDL_KMOD_SHIFT)
                        && !(key->mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI));
            bool held = *shortcut_held;
            if (!down) {
                *shortcut_held = false;
                return chord || held;
            }
            if (key->repeat) return chord || held;
            *shortcut_held = chord;
            if (chord) {
                if (sc_screen_is_relative_mode(screen)) {
                    screen->mc.mouse_capture_key_pressed = SDLK_UNKNOWN;
                }
                if (settings) sc_screen_ocr_settings(screen);
                else sc_screen_ocr_toggle(screen);
                return true;
            }
        }
        if (key->key == SDLK_ESCAPE) {
            if (!down && screen->ocr_escape_held) {
                screen->ocr_escape_held = false;
                return true;
            }
            if (down && (screen->ocr_selecting || screen->ocr_escape_held)) {
                screen->ocr_escape_held = true;
                sc_screen_ocr_reset(screen, false);
                sc_screen_render(screen, false);
                return true;
            }
        }
        return false;
    }

    if (screen->ocr_selecting && (event->type == SDL_EVENT_WINDOW_FOCUS_LOST
            || event->type == SDL_EVENT_WINDOW_MINIMIZED
            || event->type == SDL_EVENT_WINDOW_HIDDEN
            || event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED
            || event->type == SDL_EVENT_WINDOW_RESIZED
            || event->type == SDL_EVENT_WINDOW_DISPLAY_CHANGED
            || event->type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED
            || (screen->ocr_dragging && event->type == SDL_EVENT_WINDOW_MOUSE_LEAVE))) {
        sc_screen_ocr_reset(screen, false);
        if (screen->window_shown) sc_screen_render(screen, true);
        return false;
    }
    if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN || event->type == SDL_EVENT_MOUSE_BUTTON_UP) {
        const SDL_MouseButtonEvent *button = &event->button;
        uint32_t bit = button->button > 0 && button->button <= 32
                     ? UINT32_C(1) << (button->button - 1) : 0;
        bool down = event->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        if (down) {
            if (!screen->ocr_selecting) {
                // A new ordinary press clears any stale consumed release.
                screen->ocr_swallow_buttons &= ~bit;
                return false;
            }
            screen->ocr_swallow_buttons |= bit;
            if (button->button == SDL_BUTTON_LEFT && button->which != SDL_TOUCH_MOUSEID) {
                screen->ocr_dragging = true;
                screen->ocr_drag_valid = sc_screen_ocr_point(screen, button->x,
                                                button->y, &screen->ocr_start);
                if (screen->ocr_drag_valid) {
                    screen->ocr_roi = (struct sc_pg_rect) {
                        screen->ocr_start.x, screen->ocr_start.y,
                        screen->ocr_start.x, screen->ocr_start.y,
                    };
                }
            }
            return true;
        }
        bool swallowed = screen->ocr_swallow_buttons & bit;
        screen->ocr_swallow_buttons &= ~bit;
        if (!screen->ocr_selecting) return swallowed;
        if (button->button == SDL_BUTTON_LEFT && button->which != SDL_TOUCH_MOUSEID
                && screen->ocr_dragging) {
            sc_screen_ocr_drag_to(screen, button->x, button->y);
            screen->ocr_roi_valid = screen->ocr_drag_valid
                && screen->ocr_roi.x1 > screen->ocr_roi.x0
                && screen->ocr_roi.y1 > screen->ocr_roi.y0;
            screen->ocr_dragging = screen->ocr_drag_valid = screen->ocr_selecting = false;
            if (screen->ocr_roi_valid) {
                sc_screen_ocr_submit(screen);
            } else {
                sc_screen_ocr_show(screen, NULL, NULL, "Vùng chọn bị gián đoạn hoặc nằm ngoài video. Hãy chọn lại.");
            }
            sc_screen_render(screen, false);
        }
        return true;
    }
    if (!screen->ocr_selecting) return false;
    switch (event->type) {
        case SDL_EVENT_MOUSE_MOTION:
            if (screen->ocr_dragging && event->motion.which != SDL_TOUCH_MOUSEID) {
                sc_screen_ocr_drag_to(screen, event->motion.x, event->motion.y);
                sc_screen_render(screen, false);
            }
            return true;
        case SDL_EVENT_MOUSE_WHEEL:
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_MOTION:
            return true; // only local left-drag, never Android touch from ROI
        default:
            return false;
    }
}

bool
sc_screen_handle_event(struct sc_screen *screen, const SDL_Event *event) {
    if (sc_screen_consume_presentation_event(screen, event)) {
        return true;
    }
    if (sc_screen_ocr_handle_event(screen, event)) {
        return true;
    }
    switch (event->type) {
        case SC_EVENT_OPEN_WINDOW: {
            struct sc_size *size = event->user.data1;
            assert(size);

            screen->frame_size = *size;
            free(size);
            screen->content_size = get_oriented_size(screen->frame_size,
                                                     screen->orientation);
            sc_screen_show_initial_window(screen);

            if (sc_screen_is_relative_mode(screen)) {
                // Capture mouse on start
                sc_mouse_capture_set_active(&screen->mc, true);
            }

            sc_screen_render(screen, false);
            if (screen->presentation_open_requested) {
                screen->presentation_open_requested = false;
                sc_screen_presentation_open(screen);
            }
            return true;
        }
        case SC_EVENT_NEW_FRAME: {
            bool ok = sc_screen_update_frame(screen);
            if (!ok) {
                LOGE("Frame update failed");
                return false;
            }
            return true;
        }
        case SDL_EVENT_WINDOW_EXPOSED:
            sc_screen_render(screen, true);
            return true;
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            // The main window must still quit even when other SDL windows
            // exist (SDL sends QUIT automatically only for the last one).
            sc_screen_presentation_close(screen);
            sc_screen_ocr_reset(screen, true);
            return sc_push_event(SDL_EVENT_QUIT);
// If defined, then the actions are already performed by the event watcher
#ifndef CONTINUOUS_RESIZING_WORKAROUND
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            sc_screen_on_resize(screen, &event->window);
            return true;
#endif
        case SDL_EVENT_WINDOW_RESTORED:
            if (screen->video && is_windowed(screen)) {
                apply_pending_resize(screen);
                sc_screen_render(screen, true);
            }
            return true;
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
            LOGD("Switched to fullscreen mode");
            assert(screen->video);
            return true;
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
            LOGD("Switched to windowed mode");
            assert(screen->video);
            if (is_windowed(screen)) {
                apply_pending_resize(screen);
                sc_screen_render(screen, true);
            }
            return true;
        case SC_EVENT_DEVICE_DISCONNECTED:
            assert(!screen->disconnected);
            screen->disconnected = true;
            sc_screen_presentation_invalidate(screen);
            sc_screen_ocr_reset(screen, true);
            if (!screen->window_shown) {
                // No window open
                return true;
            }

            sc_input_manager_handle_event(&screen->im, event);

            sc_texture_reset(&screen->tex);
            sc_screen_render(screen, true);

            sc_tick deadline = sc_tick_now() + SC_TICK_FROM_SEC(2);
            static const struct sc_disconnect_callbacks cbs = {
                .on_icon_loaded = sc_disconnect_on_icon_loaded,
                .on_timeout = sc_disconnect_on_timeout,
            };
            bool ok =
                sc_disconnect_start(&screen->disconnect, deadline, &cbs, NULL);
            if (ok) {
                screen->disconnect_started = true;
            }

            return true;
    }

    if (sc_screen_is_relative_mode(screen)
            && sc_mouse_capture_handle_event(&screen->mc, event)) {
        // The mouse capture handler consumed the event
        return true;
    }

    sc_input_manager_handle_event(&screen->im, event);
    sc_screen_presentation_click(screen, event);
    return true;
}

void
sc_screen_handle_disconnection(struct sc_screen *screen) {
    if (!screen->window_shown) {
        // No window open, quit immediately
        return;
    }

    if (!screen->disconnect_started) {
        // If sc_disconnect_start() failed, quit immediately
        return;
    }

    SDL_Event event;
    while (SDL_WaitEvent(&event)) {
        if (sc_screen_consume_presentation_event(screen, &event)
                || sc_screen_ocr_handle_event(screen, &event)) {
            continue;
        }
        switch (event.type) {
            case SDL_EVENT_WINDOW_EXPOSED:
                sc_screen_render(screen, true);
                break;
            case SC_EVENT_DISCONNECTED_ICON_LOADED: {
                SDL_Surface *icon_disconnected = event.user.data1;
                assert(icon_disconnected);

                bool ok = sc_screen_set_texture_from_surface(screen,
                                                             icon_disconnected);
                if (ok) {
                    screen->content_size.width = icon_disconnected->w;
                    screen->content_size.height = icon_disconnected->h;
                    sc_screen_render(screen, true);
                } else {
                    // not fatal
                    LOGE("Could not set disconnected icon");
                }

                sc_icon_destroy(icon_disconnected);
                break;
            }
            case SC_EVENT_DISCONNECTED_TIMEOUT:
                LOGD("Closing after device disconnection");
                return;
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                LOGD("User requested to quit");
                sc_screen_interrupt_disconnect(screen);
                return;
            default:
                sc_input_manager_handle_event(&screen->im, &event);
        }
    }
}

bool
sc_screen_content_contains(struct sc_screen *screen, float x, float y) {
    // screen->rect is expressed in physical pixels
    float scale = sc_sdl_get_window_pixel_density(screen->window);
    x *= scale;
    y *= scale;

    SDL_FRect *r = &screen->rect;
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

struct sc_point
sc_screen_convert_window_to_frame_coords(struct sc_screen *screen,
                                         float wx, float wy) {
    assert(screen->video);

    enum sc_orientation orientation = screen->orientation;

    float scale = sc_sdl_get_window_pixel_density(screen->window);
    wx *= scale;
    wy *= scale;

    int32_t w = screen->content_size.width;
    int32_t h = screen->content_size.height;

    // screen->rect must be initialized to avoid a division by zero
    assert(screen->rect.w && screen->rect.h);

    int32_t x = (wx - screen->rect.x) * w / screen->rect.w;
    int32_t y = (wy - screen->rect.y) * h / screen->rect.h;

    struct sc_point result;
    switch (orientation) {
        case SC_ORIENTATION_0:
            result.x = x;
            result.y = y;
            break;
        case SC_ORIENTATION_90:
            result.x = y;
            result.y = w - x;
            break;
        case SC_ORIENTATION_180:
            result.x = w - x;
            result.y = h - y;
            break;
        case SC_ORIENTATION_270:
            result.x = h - y;
            result.y = x;
            break;
        case SC_ORIENTATION_FLIP_0:
            result.x = w - x;
            result.y = y;
            break;
        case SC_ORIENTATION_FLIP_90:
            result.x = h - y;
            result.y = w - x;
            break;
        case SC_ORIENTATION_FLIP_180:
            result.x = x;
            result.y = h - y;
            break;
        default:
            assert(orientation == SC_ORIENTATION_FLIP_270);
            result.x = y;
            result.y = x;
            break;
    }

    return result;
}

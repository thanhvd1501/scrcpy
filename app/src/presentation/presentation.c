#include "presentation.h"
#include "geometry.h"

#include <math.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/mem.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>

#define HEADER 112
#define SIDE 8
#define BOTTOM 10
#define FRAME_INTERVAL_MS 80
#define MAX_DIMENSION 4096
#define CLICK_MS 450

enum edit_mode { EDIT_MASK, EDIT_PEN, EDIT_ARROW };
enum edit_type { UNDO_MASK, UNDO_ANNOTATION };
struct edit { enum edit_type type; size_t previous_count; };
struct output {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    SDL_WindowID id;
    uint32_t width, height;
};

struct sc_presentation {
    struct output editor, audience;
    SDL_DisplayID target;
    unsigned presentation_id;
    bool closed, source_valid, live, dragging, edit_error;
    uint32_t epoch;
    uint64_t revision, live_revision, last_frame;
    struct sc_pg_geometry source;
    struct SwsContext *sws;
    AVFrame *software;
    uint8_t *raw, *sanitized;
    size_t raw_size, sanitized_size, raw_stride, sanitized_stride;
    uint32_t output_width, output_height;
    enum edit_mode mode;
    struct sc_pg_point drag_start, drag_last, click;
    struct sc_pg_rect masks[SC_PG_MAX_MASKS];
    size_t mask_count;
    struct sc_pg_annotation annotations[SC_PG_MAX_ANNOTATIONS];
    size_t annotation_count, drag_annotation_start;
    struct edit undo[SC_PG_MAX_MASKS + SC_PG_MAX_ANNOTATIONS];
    size_t undo_count;
    uint64_t click_until;
    SDL_TimerID click_timer;
};

static Uint32 click_event;
#define CLICK_EVENT_CODE 0x50524553

static bool
present(struct output *out) {
#ifdef SC_PRESENTATION_TEST
    extern void sc_presentation_test_before_present(SDL_Window *,
                                                    SDL_Renderer *);
    sc_presentation_test_before_present(out->window, out->renderer);
#endif
    return SDL_RenderPresent(out->renderer);
}

static bool
clear(struct output *out, Uint8 r, Uint8 g, Uint8 b) {
    return out->renderer && SDL_SetRenderDrawColor(out->renderer, r, g, b, 255)
           && SDL_RenderClear(out->renderer);
}

static void
discard_texture(struct output *out) {
    if (out->texture) {
        SDL_DestroyTexture(out->texture);
        out->texture = NULL;
    }
    out->width = out->height = 0;
}

static void
destroy_output(struct output *out) {
    discard_texture(out);
    if (out->renderer) SDL_DestroyRenderer(out->renderer);
    if (out->window) SDL_DestroyWindow(out->window);
    memset(out, 0, sizeof(*out));
}

static void
fail_closed(struct sc_presentation *p) {
    p->source_valid = p->live = false;
    p->closed = true;
    // A hidden window whose renderer cannot be blacked must not remain
    // captureable with the last old texture. Destroy it immediately.
    if (p->audience.window) SDL_HideWindow(p->audience.window);
    if (p->editor.window) SDL_HideWindow(p->editor.window);
    destroy_output(&p->audience);
    destroy_output(&p->editor);
}

static bool
black_audience(struct sc_presentation *p) {
    p->live = false;
    p->live_revision = 0;
    if (p->closed) return false;
    if (!clear(&p->audience, 0, 0, 0) || !present(&p->audience)) {
        fail_closed(p);
        return false;
    }
    return true;
}

static void
cancel_click(struct sc_presentation *p) {
    p->click_until = 0;
    if (p->click_timer) {
        SDL_RemoveTimer(p->click_timer);
        p->click_timer = 0;
    }
}

static bool
display_index(SDL_DisplayID display, int *index, int *count) {
    SDL_DisplayID *displays = SDL_GetDisplays(count);
    if (!displays) return false;
    *index = -1;
    for (int i = 0; i < *count; ++i) {
        if (displays[i] == display) {
            *index = i + 1;
            break;
        }
    }
    SDL_free(displays);
    return *index > 0;
}

static bool
geometry_for_output(struct sc_presentation *p, struct output *out,
                    bool private_editor, struct sc_pg_geometry *geometry) {
    int width, height;
    if (!SDL_GetRenderOutputSize(out->renderer, &width, &height)
            || width <= 0 || height <= 0) {
        return false;
    }
    if (private_editor) {
        width -= 2 * SIDE;
        height -= HEADER + BOTTOM;
    }
    if (width <= 0 || height <= 0) return false;
    *geometry = p->source;
    geometry->window_width = geometry->drawable_width = (uint32_t) width;
    geometry->window_height = geometry->drawable_height = (uint32_t) height;
    geometry->fit = SC_PG_FIT;
    return sc_pg_geometry_valid(geometry);
}

static bool
make_texture(struct output *out, uint32_t width, uint32_t height) {
    if (out->texture && out->width == width && out->height == height) {
        return true;
    }
    discard_texture(out);
    out->texture = SDL_CreateTexture(out->renderer, SDL_PIXELFORMAT_RGBA32,
                                     SDL_TEXTUREACCESS_STREAMING, (int) width,
                                     (int) height);
    if (!out->texture
            || !SDL_SetTextureBlendMode(out->texture, SDL_BLENDMODE_NONE)
            || !SDL_SetTextureScaleMode(out->texture, SDL_SCALEMODE_NEAREST)) {
        discard_texture(out);
        return false;
    }
    out->width = width;
    out->height = height;
    return true;
}

static bool
compose(struct sc_presentation *p) {
    if (!p->source_valid) return false;
    struct sc_pg_rect masks[SC_PG_MAX_MASKS];
    size_t count = p->mask_count;
    memcpy(masks, p->masks, count * sizeof(*masks));
    if (p->dragging && p->mode == EDIT_MASK && count < SC_PG_MAX_MASKS) {
        double x0 = fmin(p->drag_start.x, p->drag_last.x);
        double x1 = fmax(p->drag_start.x, p->drag_last.x);
        double y0 = fmin(p->drag_start.y, p->drag_last.y);
        double y1 = fmax(p->drag_start.y, p->drag_last.y);
        if (x1 > x0 && y1 > y0) {
            masks[count++] = (struct sc_pg_rect) {x0, y0, x1, y1};
        }
    }
    struct sc_pg_annotation annotations[SC_PG_MAX_ANNOTATIONS];
    size_t acount = p->annotation_count;
    memcpy(annotations, p->annotations, acount * sizeof(*annotations));
    if (p->dragging && p->mode == EDIT_ARROW && acount < SC_PG_MAX_ANNOTATIONS) {
        annotations[acount++] = (struct sc_pg_annotation) {
            SC_PG_ARROW, p->drag_start, p->drag_last,
        };
    }
    if (p->click_until > SDL_GetTicks() && acount < SC_PG_MAX_ANNOTATIONS) {
        annotations[acount++] = (struct sc_pg_annotation) {
            SC_PG_CLICK, p->click, p->click,
        };
    }
    return sc_pg_compose(&p->source, p->revision, p->raw, p->raw_stride,
                         p->raw_size, p->sanitized, p->sanitized_stride,
                         p->sanitized_size, p->output_width, p->output_height,
                         masks, count, annotations, acount);
}

static bool
draw_frame(struct sc_presentation *p, struct output *out, bool editor) {
    struct sc_pg_geometry geometry;
    struct sc_pg_rect content;
    if (!geometry_for_output(p, out, editor, &geometry)
            || !sc_pg_content_rect(&geometry, &content)
            || !make_texture(out, p->output_width, p->output_height)) {
        return false;
    }
    // This is the sole upload path for either presentation window. The buffer
    // was rebuilt on CPU, with opaque masks LAST, before calling this function.
    SDL_FRect dest = {
        (float) content.x0 + (editor ? SIDE : 0),
        (float) content.y0 + (editor ? HEADER : 0),
        (float) (content.x1 - content.x0),
        (float) (content.y1 - content.y0),
    };
    return SDL_UpdateTexture(out->texture, NULL, p->sanitized,
                             (int) p->sanitized_stride)
        && SDL_RenderTexture(out->renderer, out->texture, NULL, &dest);
}

static bool
private_ui(struct sc_presentation *p, bool drawn) {
    struct output *out = &p->editor;
    int index = 0, count = 0;
    display_index(p->target, &index, &count);
    const char *mode = p->mode == EDIT_MASK ? "MASK" :
                       p->mode == EDIT_PEN ? "PEN" : "ARROW";
    bool ok = SDL_SetRenderDrawColor(out->renderer, 255, 255, 255, 255)
        && SDL_RenderDebugTextFormat(out->renderer, SIDE, 8,
              "PRIVATE #%u | %s | Display %d/%d | %s | Masks %u",
              p->presentation_id, p->live ? "LIVE" : "BLACKOUT",
              index, count, mode, (unsigned) p->mask_count)
        && SDL_RenderDebugText(out->renderer, SIDE, 23,
              "Share ONLY audience. Original, desktop and audio are NOT masked.")
        && SDL_RenderDebugText(out->renderer, SIDE, 38,
              "Masks are fixed; scrolling can reveal secrets. Review before LIVE.")
        && SDL_RenderDebugText(out->renderer, SIDE, 53,
              "M: mask | P: pen | A: arrow | Left-drag to draw | U: undo | C: clear")
        && SDL_RenderDebugText(out->renderer, SIDE, 68,
              "D: display | SPACE/F12: BLACKOUT now | ESC: exit presentation");
    if (ok) {
        ok = SDL_SetRenderDrawColor(out->renderer, p->live ? 130 : 255,
                                    p->live ? 230 : 205, 80, 255)
            && SDL_RenderDebugText(out->renderer, SIDE, 87,
                 p->edit_error ? "Mask not added. Redraw, undo or clear before going LIVE."
                 : !drawn ? "Waiting for valid source. Audience stays black."
                 : p->live ? "LIVE - use SPACE to black out before scrolling."
                 : "Review target and preview. ENTER: acknowledge and go LIVE.");
    }
    return ok;
}

static void
preview(struct sc_presentation *p) {
    if (p->closed) return;
    bool valid = p->source_valid && compose(p);
    if (p->source_valid && !valid) {
        p->source_valid = false;
        black_audience(p);
        if (p->closed) return;
    }
    if (!clear(&p->editor, 20, 25, 34)) {
        black_audience(p);
        fail_closed(p);
        return;
    }
    bool drawn = valid && draw_frame(p, &p->editor, true);
    if (valid && !drawn) {
        p->source_valid = false;
        black_audience(p);
        if (p->closed) return;
        if (!clear(&p->editor, 20, 25, 34)) {
            fail_closed(p);
            return;
        }
    }
    if (!private_ui(p, drawn) || !present(&p->editor)) {
        black_audience(p);
        fail_closed(p);
        return;
    }
    if (!p->live) return;
    // Revalidate immediately before upload/present. A moved audience window,
    // stale geometry, failed texture upload or unavailable renderer fails black.
    if (!drawn || !p->source_valid || p->dragging
            || p->live_revision != p->revision
            || SDL_GetDisplayForWindow(p->audience.window) != p->target
            || (SDL_GetWindowFlags(p->audience.window)
                & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED))
            || !clear(&p->audience, 0, 0, 0)
            || !draw_frame(p, &p->audience, false)
            || !present(&p->audience)) {
        black_audience(p);
        if (!p->closed) {
            clear(&p->editor, 20, 25, 34);
            private_ui(p, false);
            present(&p->editor);
        }
    }
}

void
sc_presentation_blackout(struct sc_presentation *p) {
    if (!p || p->closed) return;
    cancel_click(p);
    if (black_audience(p)) preview(p);
}

static void
clear_edits(struct sc_presentation *p) {
    p->dragging = false;
    p->edit_error = false;
    p->mask_count = p->annotation_count = p->undo_count = 0;
    cancel_click(p);
}

static void
forget_source(struct sc_presentation *p) {
    p->source_valid = false;
    p->last_frame = 0;
    clear_edits(p);
    if (++p->revision == 0) ++p->revision;
    // Destroy presentation textures only after the audience is black.
    discard_texture(&p->audience);
    discard_texture(&p->editor);
    // A new conversion overwrites these buffers; no old raw image remains
    // available to preview or upload after an invalidation.
    if (p->raw) memset(p->raw, 0, p->raw_size);
    if (p->sanitized) memset(p->sanitized, 0, p->sanitized_size);
}

void
sc_presentation_invalidate(struct sc_presentation *p) {
    if (!p || p->closed || !black_audience(p)) return;
    forget_source(p);
    preview(p);
}

static bool
move_target(struct sc_presentation *p, SDL_DisplayID target) {
    SDL_Rect bounds;
    if (!target || !SDL_GetDisplayUsableBounds(target, &bounds)
            || bounds.w <= 0 || bounds.h <= 0) return false;
    int w, h;
    if (!SDL_GetWindowSize(p->audience.window, &w, &h)) return false;
    p->target = target;
    return SDL_SetWindowPosition(p->audience.window,
                 bounds.x + (bounds.w - w) / 2, bounds.y + (bounds.h - h) / 2)
        || SDL_GetDisplayForWindow(p->audience.window) == target;
}

static bool
create_output(struct output *out, const char *title, int w, int h) {
    out->window = SDL_CreateWindow(title, w, h,
                 SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!out->window) return false;
    out->id = SDL_GetWindowID(out->window);
    // No interop or shared raw texture. Independent software renderers are
    // deliberately used until accelerated paths pass the privacy acceptance.
    out->renderer = SDL_CreateRenderer(out->window, "software");
    return out->id && out->renderer;
}

struct sc_presentation *
sc_presentation_open(int display_index_1, SDL_Window *control) {
    if (display_index_1 < 0) return NULL;
    int count = 0;
    SDL_DisplayID *displays = SDL_GetDisplays(&count);
    if (!displays || count <= 0 || display_index_1 > count) {
        SDL_free(displays);
        return NULL;
    }
    SDL_DisplayID target = display_index_1 ? displays[display_index_1 - 1]
                           : control ? SDL_GetDisplayForWindow(control) : displays[0];
    if (!target) target = displays[0];
    SDL_free(displays);
    struct sc_presentation *p = calloc(1, sizeof(*p));
    if (!p) return NULL;
    p->revision = 1;
    p->software = av_frame_alloc();
#ifdef _WIN32
    p->presentation_id = (unsigned) _getpid();
#else
    p->presentation_id = (unsigned) getpid();
#endif
    char audience_title[112], editor_title[112];
    snprintf(audience_title, sizeof(audience_title),
             "scrcpy - Presentation audience #%u (share this window only)",
             p->presentation_id);
    snprintf(editor_title, sizeof(editor_title),
             "scrcpy - Presentation PRIVATE editor #%u (do not share)",
             p->presentation_id);
    SDL_Rect bounds;
    if (!p->software || !SDL_GetDisplayUsableBounds(target, &bounds)
            || bounds.w <= 0 || bounds.h <= 0) goto error;
    int w = bounds.w > 900 ? 900 : bounds.w;
    int h = bounds.h > 620 ? 620 : bounds.h;
    if (!create_output(&p->audience, audience_title, w, h)
            || !move_target(p, target)
            || !black_audience(p)
            || !create_output(&p->editor, editor_title, 800, 720)) {
        goto error;
    }
    SDL_SetWindowMinimumSize(p->editor.window, 600, 350);
    // Show the already black audience, then the private preview. Prefer the
    // current operator display when the audience uses another display.
    if (control) {
        SDL_DisplayID operator_display = SDL_GetDisplayForWindow(control);
        if (operator_display) {
            SDL_Rect operator_bounds;
            if (SDL_GetDisplayUsableBounds(operator_display, &operator_bounds)) {
                SDL_SetWindowPosition(p->editor.window, operator_bounds.x + 20,
                                      operator_bounds.y + 20);
            }
        }
    }
    preview(p);
    if (p->closed || !SDL_ShowWindow(p->audience.window)
            || !SDL_ShowWindow(p->editor.window)
            || !black_audience(p)) goto error;
    SDL_RaiseWindow(p->editor.window);
    if (!click_event) {
        // scrcpy assigns its own fixed events at SDL_EVENT_USER without
        // registering them. Reserve a block beyond that low event range so
        // even an already queued expiry after close cannot impersonate one.
        Uint32 base = SDL_RegisterEvents(64);
        if (base) click_event = base + 63;
    }
    return p;
error:
    sc_presentation_close(p);
    return NULL;
}

void
sc_presentation_close(struct sc_presentation *p) {
    if (!p) return;
    if (!p->closed && p->audience.window) black_audience(p);
    cancel_click(p);
    if (p->audience.window) SDL_HideWindow(p->audience.window);
    if (p->editor.window) SDL_HideWindow(p->editor.window);
    destroy_output(&p->audience);
    destroy_output(&p->editor);
    sws_freeContext(p->sws);
    av_frame_free(&p->software);
    av_free(p->raw);
    av_free(p->sanitized);
    free(p);
}

bool
sc_presentation_is_closed(const struct sc_presentation *p) {
    return !p || p->closed;
}

static bool
frame_geometry(const AVFrame *frame, unsigned orientation,
               struct sc_pg_geometry *g) {
    if (!frame || frame->width <= 0 || frame->height <= 0
            || frame->width > MAX_DIMENSION || frame->height > MAX_DIMENSION
            || orientation >= 8U || frame->crop_left >= (size_t) frame->width
            || frame->crop_right >= (size_t) frame->width - frame->crop_left
            || frame->crop_top >= (size_t) frame->height
            || frame->crop_bottom >= (size_t) frame->height - frame->crop_top) {
        return false;
    }
    const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(frame->format);
    if (!desc) return false;
    if (desc->flags & AV_PIX_FMT_FLAG_HWACCEL) {
        if (!frame->hw_frames_ctx) return false;
    } else {
        int minimum[4] = {0};
        if (!sws_isSupportedInput(frame->format)
                || av_image_fill_linesizes(minimum, frame->format, frame->width) < 0) return false;
        if ((desc->flags & AV_PIX_FMT_FLAG_PAL) && !frame->data[1]) return false;
        for (unsigned i = 0; i < SDL_arraysize(minimum); ++i) {
            if (minimum[i] > 0 && (!frame->data[i] || frame->linesize[i] == INT_MIN
                    || abs(frame->linesize[i]) < minimum[i])) return false;
        }
    }
    memset(g, 0, sizeof(*g));
    g->source_width = (uint32_t) frame->width;
    g->source_height = (uint32_t) frame->height;
    g->crop_x = (uint32_t) frame->crop_left;
    g->crop_y = (uint32_t) frame->crop_top;
    g->crop_width = (uint32_t) frame->width - g->crop_x -
                    (uint32_t) frame->crop_right;
    g->crop_height = (uint32_t) frame->height - g->crop_y -
                     (uint32_t) frame->crop_bottom;
    g->orientation = orientation;
    g->fit = SC_PG_FIT;
    g->window_width = g->drawable_width = g->crop_width;
    g->window_height = g->drawable_height = g->crop_height;
    g->revision = 1;
    return sc_pg_geometry_valid(g);
}

static bool
same_geometry(const struct sc_pg_geometry *a, const struct sc_pg_geometry *b) {
    return a->source_width == b->source_width && a->source_height == b->source_height
        && a->crop_x == b->crop_x && a->crop_y == b->crop_y
        && a->crop_width == b->crop_width && a->crop_height == b->crop_height
        && a->orientation == b->orientation;
}

static bool
allocate_images(struct sc_presentation *p, const struct sc_pg_geometry *g) {
    if (!sc_pg_oriented_size(g, &p->output_width, &p->output_height)) return false;
    size_t raw_stride = ((size_t) g->source_width * 4 + 63) & ~(size_t) 63;
    size_t out_stride = (size_t) p->output_width * 4;
    size_t raw_size = raw_stride * g->source_height + 64;
    size_t out_size = out_stride * p->output_height;
    if (p->raw_size != raw_size) {
        av_freep(&p->raw);
        p->raw = av_malloc(raw_size);
        if (!p->raw) { p->raw_size = 0; return false; }
        p->raw_size = raw_size;
    }
    if (p->sanitized_size != out_size) {
        av_freep(&p->sanitized);
        p->sanitized = av_malloc(out_size);
        if (!p->sanitized) { p->sanitized_size = 0; return false; }
        p->sanitized_size = out_size;
    }
    p->raw_stride = raw_stride;
    p->sanitized_stride = out_stride;
    return true;
}

static bool
convert(struct sc_presentation *p, const AVFrame *frame) {
    const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(frame->format);
    if (!desc) return false;
    if (desc->flags & AV_PIX_FMT_FLAG_HWACCEL) {
        av_frame_unref(p->software);
        if (!frame->hw_frames_ctx
                || av_hwframe_transfer_data(p->software, frame, 0) < 0) return false;
        frame = p->software;
    }
    if (frame->width != (int) p->source.source_width
            || frame->height != (int) p->source.source_height
            || !sws_isSupportedInput(frame->format)) return false;
    desc = av_pix_fmt_desc_get(frame->format);
    if (!desc || ((desc->flags & AV_PIX_FMT_FLAG_PAL) && !frame->data[1])) {
        return false;
    }
    int minimum[4] = {0};
    if (av_image_fill_linesizes(minimum, frame->format, frame->width) < 0) {
        return false;
    }
    for (unsigned i = 0; i < 4; ++i) {
        if (minimum[i] > 0 && (!frame->data[i]
                || frame->linesize[i] == INT_MIN
                || abs(frame->linesize[i]) < minimum[i])) return false;
    }
    p->sws = sws_getCachedContext(p->sws, frame->width, frame->height, frame->format,
                 frame->width, frame->height, AV_PIX_FMT_RGBA, SWS_POINT,
                 NULL, NULL, NULL);
    if (!p->sws) return false;
    uint8_t *dest[4] = {p->raw, NULL, NULL, NULL};
    int stride[4] = {(int) p->raw_stride, 0, 0, 0};
    return sws_scale(p->sws, (const uint8_t *const *) frame->data,
                     frame->linesize, 0, frame->height, dest, stride)
           == frame->height;
}

void
sc_presentation_submit(struct sc_presentation *p, const AVFrame *frame,
                        unsigned orientation, uint32_t epoch) {
    if (!p || p->closed) return;
    struct sc_pg_geometry g;
    if (!frame_geometry(frame, orientation, &g)) {
        sc_presentation_invalidate(p);
        return;
    }
    bool changed = !p->source_valid || p->epoch != epoch
                   || !same_geometry(&p->source, &g);
    if (changed) {
        if (!black_audience(p)) return;
        forget_source(p);
        p->epoch = epoch;
        p->source = g;
        p->source.revision = p->revision;
        if (!allocate_images(p, &p->source)) {
            preview(p);
            return;
        }
    }
    uint64_t now = SDL_GetTicks();
    if (!changed && now - p->last_frame < FRAME_INTERVAL_MS) return;
    p->last_frame = now;
    if (!convert(p, frame)) {
        sc_presentation_invalidate(p);
        return;
    }
    p->source_valid = true;
    preview(p);
}

static bool
private_point(struct sc_presentation *p, float x, float y,
              struct sc_pg_point *point) {
    int ww, wh, dw, dh;
    struct sc_pg_geometry g;
    if (!p->source_valid || !SDL_GetWindowSize(p->editor.window, &ww, &wh)
            || !SDL_GetRenderOutputSize(p->editor.renderer, &dw, &dh)
            || ww <= 0 || wh <= 0
            || !geometry_for_output(p, &p->editor, true, &g)) return false;
    struct sc_pg_point pixel = {
        x * (double) dw / ww - SIDE,
        y * (double) dh / wh - HEADER,
    };
    // Dragging past the content edge extends the mask to that edge, rather
    // than silently leaving the last (possibly smaller) inside rectangle.
    if (p->dragging) {
        struct sc_pg_rect rect;
        if (!sc_pg_content_rect(&g, &rect) || !isfinite(pixel.x) || !isfinite(pixel.y)) {
            return false;
        }
        pixel.x = fmin(rect.x1, fmax(rect.x0, pixel.x));
        pixel.y = fmin(rect.y1, fmax(rect.y0, pixel.y));
    }
    return sc_pg_inverse(&g, pixel, point);
}

static void
record_undo(struct sc_presentation *p, enum edit_type type, size_t previous) {
    if (p->undo_count < SDL_arraysize(p->undo)) {
        p->undo[p->undo_count++] = (struct edit) {type, previous};
    }
}

static void
add_segment(struct sc_presentation *p, struct sc_pg_point a,
            struct sc_pg_point b, enum sc_pg_annotation_kind kind) {
    if (p->annotation_count < SC_PG_MAX_ANNOTATIONS) {
        p->annotations[p->annotation_count++] = (struct sc_pg_annotation) {
            kind, a, b,
        };
    }
}

static void
finish_drag(struct sc_presentation *p) {
    if (!p->dragging) return;
    p->dragging = false;
    if (p->mode == EDIT_MASK) {
        double x0 = fmin(p->drag_start.x, p->drag_last.x);
        double y0 = fmin(p->drag_start.y, p->drag_last.y);
        double x1 = fmax(p->drag_start.x, p->drag_last.x);
        double y1 = fmax(p->drag_start.y, p->drag_last.y);
        if (p->mask_count < SC_PG_MAX_MASKS && x1 > x0 && y1 > y0) {
            record_undo(p, UNDO_MASK, p->mask_count);
            p->masks[p->mask_count++] = (struct sc_pg_rect) {x0,y0,x1,y1};
            p->edit_error = false;
        } else p->edit_error = true;
    } else if (p->mode != EDIT_MASK) {
        if (p->mode == EDIT_ARROW) {
            add_segment(p, p->drag_start, p->drag_last, SC_PG_ARROW);
        }
        if (p->annotation_count > p->drag_annotation_start) {
            record_undo(p, UNDO_ANNOTATION, p->drag_annotation_start);
        }
    }
}

static void
undo(struct sc_presentation *p) {
    finish_drag(p);
    if (p->edit_error) {
        // An invalid drag never committed an edit; keep earlier masks intact.
        p->edit_error = false;
        return;
    }
    if (!p->undo_count) return;
    struct edit edit = p->undo[--p->undo_count];
    if (edit.type == UNDO_MASK) p->mask_count = edit.previous_count;
    else p->annotation_count = edit.previous_count;
}

static void
cycle_display(struct sc_presentation *p) {
    if (!black_audience(p)) return;
    finish_drag(p);
    cancel_click(p);
    int count = 0;
    SDL_DisplayID *displays = SDL_GetDisplays(&count);
    int next = 0;
    if (displays && count > 0) {
        for (int i = 0; i < count; ++i) {
            if (displays[i] == p->target) { next = (i + 1) % count; break; }
        }
        if (displays[next] != p->target) clear_edits(p);
        if (!move_target(p, displays[next])) forget_source(p);
    } else {
        forget_source(p);
    }
    SDL_free(displays);
    preview(p);
}

static void
confirm_live(struct sc_presentation *p) {
    int index, count;
    struct sc_pg_geometry geometry;
    if (p->closed || !p->source_valid || p->dragging || p->edit_error
            || !display_index(p->target, &index, &count)
            || SDL_GetDisplayForWindow(p->audience.window) != p->target
            || (SDL_GetWindowFlags(p->audience.window)
                & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED))
            || !geometry_for_output(p, &p->audience, false, &geometry)) {
        sc_presentation_blackout(p);
        return;
    }
    p->live_revision = p->revision;
    p->live = true;
    preview(p);
}

static void
close_windows(struct sc_presentation *p) {
    black_audience(p);
    cancel_click(p);
    if (p->audience.window) SDL_HideWindow(p->audience.window);
    if (p->editor.window) SDL_HideWindow(p->editor.window);
    p->closed = true;
}

static Uint32 SDLCALL
click_expired(void *userdata, SDL_TimerID timer, Uint32 interval) {
    (void) interval;
    // Do not dereference the presentation from this worker thread.
    SDL_Event event;
    SDL_zero(event);
    event.type = click_event;
    event.user.code = CLICK_EVENT_CODE;
    event.user.data1 = &click_event;
    event.user.data2 = (void *) (uintptr_t) timer;
    event.user.windowID = (SDL_WindowID) (uintptr_t) userdata;
    SDL_PushEvent(&event);
    return 0;
}

void
sc_presentation_click(struct sc_presentation *p, double x, double y) {
    if (!p || p->closed || !p->live || !p->source_valid || !click_event
            || !isfinite(x) || !isfinite(y) || x < 0 || x > 1 || y < 0 || y > 1) {
        return;
    }
    cancel_click(p);
    p->click = (struct sc_pg_point) {x, y};
    p->click_timer = SDL_AddTimer(CLICK_MS, click_expired,
                                  (void *) (uintptr_t) p->audience.id);
    if (p->click_timer) {
        p->click_until = SDL_GetTicks() + CLICK_MS;
        preview(p);
    }
}

bool
sc_presentation_handle_event(struct sc_presentation *p, const SDL_Event *event) {
    if (!p || !event) return false;
    if (event->type == click_event && click_event
            && event->user.code == CLICK_EVENT_CODE
            && event->user.data1 == &click_event) {
        if (!p->closed && event->user.windowID == p->audience.id
                && p->click_timer
                && (SDL_TimerID) (uintptr_t) event->user.data2 == p->click_timer) {
            p->click_until = 0;
            p->click_timer = 0;
            preview(p);
        }
        return true;
    }
    if (p->closed) return false;
    SDL_Window *window = SDL_GetWindowFromEvent(event);
    bool editor = window == p->editor.window;
    bool audience = window == p->audience.window;
    if (event->type >= SDL_EVENT_DISPLAY_FIRST && event->type <= SDL_EVENT_DISPLAY_LAST) {
        sc_presentation_invalidate(p);
        return false; // The control window still needs global display events.
    }
    if (event->type == SDL_EVENT_RENDER_TARGETS_RESET
            || event->type == SDL_EVENT_RENDER_DEVICE_RESET
            || event->type == SDL_EVENT_RENDER_DEVICE_LOST) {
        sc_presentation_invalidate(p);
        return editor || audience;
    }
    if (!editor && !audience) return false;
    if (event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
        close_windows(p);
    } else if (event->type == SDL_EVENT_WINDOW_DISPLAY_CHANGED
               || event->type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED
               || event->type == SDL_EVENT_WINDOW_MOVED
               || event->type == SDL_EVENT_WINDOW_RESIZED
               || event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED
               || event->type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN
               || event->type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN
               || event->type == SDL_EVENT_WINDOW_HIDDEN
               || event->type == SDL_EVENT_WINDOW_MINIMIZED
               || event->type == SDL_EVENT_WINDOW_RESTORED
               || event->type == SDL_EVENT_WINDOW_MAXIMIZED) {
        if (!black_audience(p)) return true;
        if (p->dragging && p->mode == EDIT_MASK) p->edit_error = true;
        else if (p->dragging) finish_drag(p);
        p->dragging = false;
        if (audience) {
            SDL_DisplayID current = SDL_GetDisplayForWindow(p->audience.window);
            if (current && current != p->target) {
                p->target = current;
                clear_edits(p);
            }
        }
        preview(p);
    } else if (event->type == SDL_EVENT_WINDOW_EXPOSED ||
               event->type == SDL_EVENT_WINDOW_SHOWN) {
        if (!p->live) black_audience(p);
        preview(p);
    } else if (editor && event->type == SDL_EVENT_WINDOW_FOCUS_LOST && p->dragging) {
        finish_drag(p);
        preview(p);
    } else if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat) {
        SDL_Keycode key = event->key.key;
        if (key == SDLK_ESCAPE) {
            close_windows(p);
        } else if (key == SDLK_SPACE || key == SDLK_F12) {
            sc_presentation_blackout(p);
        } else if (editor) {
            if (key == SDLK_RETURN || key == SDLK_KP_ENTER) confirm_live(p);
            else if (key == SDLK_D) cycle_display(p);
            else if (key == SDLK_U || key == SDLK_C) {
                if (black_audience(p)) {
                    if (key == SDLK_U) undo(p); else clear_edits(p);
                    preview(p);
                }
            } else if (key == SDLK_M || key == SDLK_P || key == SDLK_A) {
                finish_drag(p);
                p->mode = key == SDLK_M ? EDIT_MASK : key == SDLK_P ? EDIT_PEN : EDIT_ARROW;
                preview(p);
            }
        }
    } else if (editor && event->type == SDL_EVENT_MOUSE_BUTTON_DOWN
               && event->button.button == SDL_BUTTON_LEFT) {
        struct sc_pg_point pt;
        if (!p->dragging && private_point(p, event->button.x, event->button.y, &pt)
                && black_audience(p)) {
            cancel_click(p);
            p->dragging = true;
            p->drag_start = p->drag_last = pt;
            p->drag_annotation_start = p->annotation_count;
            if (p->mode == EDIT_PEN) add_segment(p, pt, pt, SC_PG_POINT);
            preview(p);
        }
    } else if (editor && event->type == SDL_EVENT_MOUSE_MOTION && p->dragging) {
        struct sc_pg_point pt;
        if (private_point(p, event->motion.x, event->motion.y, &pt)) {
            if (p->mode == EDIT_PEN) add_segment(p, p->drag_last, pt, SC_PG_LINE);
            p->drag_last = pt;
            preview(p);
        }
    } else if (editor && event->type == SDL_EVENT_MOUSE_BUTTON_UP
               && event->button.button == SDL_BUTTON_LEFT && p->dragging) {
        struct sc_pg_point pt;
        if (private_point(p, event->button.x, event->button.y, &pt)) {
            if (p->mode == EDIT_PEN) add_segment(p, p->drag_last, pt, SC_PG_LINE);
            p->drag_last = pt;
        }
        finish_drag(p);
        preview(p);
    }
    // This includes drop, touch, text, wheel, pen and focus events. No input
    // targeted at either presentation window reaches the Android controller.
    return true;
}

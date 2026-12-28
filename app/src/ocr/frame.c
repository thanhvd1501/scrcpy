#include "ocr/frame.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <libavutil/pixdesc.h>

struct pixel_layout {
    unsigned bpp;
    unsigned r, g, b;
};

static struct pixel_layout
pixel_layout(enum AVPixelFormat format) {
    switch (format) {
        // OCR needs only luminance: don't read any chroma planes, nor padding.
        case AV_PIX_FMT_YUV420P:
        case AV_PIX_FMT_NV12:
        case AV_PIX_FMT_GRAY8:
            return (struct pixel_layout) {1, 0, 0, 0};
        case AV_PIX_FMT_RGB24: return (struct pixel_layout) {3, 0, 1, 2};
        case AV_PIX_FMT_BGR24: return (struct pixel_layout) {3, 2, 1, 0};
        case AV_PIX_FMT_RGBA:
        case AV_PIX_FMT_RGB0: return (struct pixel_layout) {4, 0, 1, 2};
        case AV_PIX_FMT_BGRA:
        case AV_PIX_FMT_BGR0: return (struct pixel_layout) {4, 2, 1, 0};
        case AV_PIX_FMT_ARGB:
        case AV_PIX_FMT_0RGB: return (struct pixel_layout) {4, 1, 2, 3};
        case AV_PIX_FMT_ABGR:
        case AV_PIX_FMT_0BGR: return (struct pixel_layout) {4, 3, 2, 1};
        default: return (struct pixel_layout) {0, 0, 0, 0};
    }
}

static bool
valid_pixel_span(const AVFrame *frame, unsigned bpp,
                 uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    if (!frame->data[0] || frame->linesize[0] == INT_MIN
            || abs(frame->linesize[0]) < (int64_t) frame->width * bpp) {
        return false;
    }
    // Decoder frames are reference-counted. Reject malformed/unowned planes,
    // including interior data pointers where the claimed stride would leave
    // the backing allocation. Signed arithmetic supports negative strides.
    AVBufferRef *buffer = av_frame_get_plane_buffer((AVFrame *) frame, 0);
    if (!buffer || !buffer->data || buffer->size > INT64_MAX) {
        return false;
    }
    uintptr_t data = (uintptr_t) frame->data[0];
    uintptr_t base = (uintptr_t) buffer->data;
    if (data < base || data - base > buffer->size) {
        return false;
    }
    int64_t offset = (int64_t) (data - base);
    // All row offsets are bounded by SC_PG_MAX_DIMENSION * INT_MAX.
    int64_t row0 = (int64_t) frame->linesize[0] * y0;
    int64_t row1 = (int64_t) frame->linesize[0] * (y1 - 1);
    int64_t lo = (row0 < row1 ? row0 : row1) + (int64_t) x0 * bpp;
    int64_t hi = (row0 > row1 ? row0 : row1) + (int64_t) x1 * bpp;
    return lo >= PTRDIFF_MIN && hi <= PTRDIFF_MAX
        && lo >= -offset && hi <= (int64_t) buffer->size - offset;
}

enum sc_ocr_copy_result
sc_ocr_copy_roi(const AVFrame *frame, const struct sc_pg_geometry *g,
                struct sc_pg_rect roi, struct sc_ocr_image *out) {
    if (!out) {
        return SC_OCR_COPY_INVALID;
    }
    *out = (struct sc_ocr_image) {0};
    if (!frame || !sc_pg_geometry_valid(g)
            || frame->width != (int) g->source_width
            || frame->height != (int) g->source_height
            || frame->crop_left != g->crop_x || frame->crop_top != g->crop_y
            || frame->crop_right != g->source_width - g->crop_x - g->crop_width
            || frame->crop_bottom != g->source_height - g->crop_y - g->crop_height
            || !isfinite(roi.x0) || !isfinite(roi.y0)
            || !isfinite(roi.x1) || !isfinite(roi.y1)
            || roi.x0 < 0 || roi.y0 < 0 || roi.x1 > 1 || roi.y1 > 1
            || roi.x1 <= roi.x0 || roi.y1 <= roi.y0) {
        return SC_OCR_COPY_INVALID;
    }
    const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(frame->format);
    struct pixel_layout layout = pixel_layout(frame->format);
    if (!desc || (desc->flags & AV_PIX_FMT_FLAG_HWACCEL) || frame->hw_frames_ctx
            || !layout.bpp) {
        return SC_OCR_COPY_UNSUPPORTED; // no GPU readback or decoder switching
    }

    // Inward rounding excludes partially selected edge pixels.
    uint32_t x0 = g->crop_x + (uint32_t) ceil(roi.x0 * g->crop_width);
    uint32_t y0 = g->crop_y + (uint32_t) ceil(roi.y0 * g->crop_height);
    uint32_t x1 = g->crop_x + (uint32_t) floor(roi.x1 * g->crop_width);
    uint32_t y1 = g->crop_y + (uint32_t) floor(roi.y1 * g->crop_height);
    if (x1 <= x0 || y1 <= y0
            || !valid_pixel_span(frame, layout.bpp, x0, y0, x1, y1)) {
        return SC_OCR_COPY_INVALID;
    }
    uint32_t w = x1 - x0;
    uint32_t h = y1 - y0;
    unsigned orientation = g->orientation;
    uint32_t rw = orientation & 1 ? h : w;
    uint32_t rh = orientation & 1 ? w : h;
    uint32_t dw = rw;
    uint32_t dh = rh;
    if (dw > 960) {
        dh = (uint32_t) ((uint64_t) dh * 960 / dw);
        if (!dh) dh = 1;
        dw = 960;
    }
    if (dh > 540) {
        dw = (uint32_t) ((uint64_t) dw * 540 / dh);
        if (!dw) dw = 1;
        dh = 540;
    }
    uint8_t *pixels = malloc((size_t) dw * dh);
    if (!pixels) {
        return SC_OCR_COPY_OOM;
    }
    for (uint32_t y = 0; y < dh; ++y) {
        uint32_t oy = (uint32_t) ((2 * (uint64_t) y + 1) * rh / (2 * dh));
        for (uint32_t x = 0; x < dw; ++x) {
            uint32_t ox = (uint32_t) ((2 * (uint64_t) x + 1) * rw / (2 * dw));
            uint32_t sx, sy;
            // Same inverse quarter-turn/mirror as presentation/geometry.c.
            switch (orientation & 3) {
                case 1: sx = oy;         sy = h - 1 - ox; break;
                case 2: sx = w - 1 - ox; sy = h - 1 - oy; break;
                case 3: sx = w - 1 - oy; sy = ox;         break;
                default: sx = ox;        sy = oy;         break;
            }
            if (orientation & 4) {
                sx = w - 1 - sx;
            }
            ptrdiff_t offset = (ptrdiff_t) ((int64_t) (sy + y0) * frame->linesize[0]
                                        + (int64_t) (sx + x0) * layout.bpp);
            const uint8_t *p = frame->data[0] + offset;
            uint8_t gray = layout.bpp == 1 ? p[0]
                : (uint8_t) ((77 * p[layout.r] + 150 * p[layout.g]
                             + 29 * p[layout.b] + 128) >> 8);
            pixels[(size_t) y * dw + x] = gray;
        }
    }
    *out = (struct sc_ocr_image) {pixels, dw, dh};
    return SC_OCR_COPY_OK;
}

void
sc_ocr_image_destroy(struct sc_ocr_image *image) {
    if (image && image->pixels) {
        // Volatile writes prevent optimization of the privacy-sensitive erase.
        volatile uint8_t *p = image->pixels;
        size_t len = (size_t) image->width * image->height;
        while (len--) *p++ = 0;
        free(image->pixels);
        *image = (struct sc_ocr_image) {0};
    }
}

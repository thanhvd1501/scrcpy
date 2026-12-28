#include "geometry.h"

#include <math.h>
#include <string.h>

static bool
valid_image(uint32_t w, uint32_t h) {
    return w && h && w <= SC_PG_MAX_DIMENSION && h <= SC_PG_MAX_DIMENSION
        && (uint64_t) w * h <= SC_PG_MAX_PIXELS;
}

bool
sc_pg_geometry_valid(const struct sc_pg_geometry *g) {
    return g && g->revision && valid_image(g->source_width, g->source_height)
        && g->crop_width && g->crop_height
        && g->crop_x < g->source_width && g->crop_y < g->source_height
        && g->crop_width <= g->source_width - g->crop_x
        && g->crop_height <= g->source_height - g->crop_y
        && g->orientation <= 7
        && (g->fit == SC_PG_FIT || g->fit == SC_PG_STRETCH
            || g->fit == SC_PG_UNSCALED)
        && g->window_width && g->window_height
        && g->drawable_width && g->drawable_height
        && g->window_width <= SC_PG_MAX_DIMENSION
        && g->window_height <= SC_PG_MAX_DIMENSION
        && g->drawable_width <= SC_PG_MAX_DIMENSION
        && g->drawable_height <= SC_PG_MAX_DIMENSION;
}

bool
sc_pg_oriented_size(const struct sc_pg_geometry *g, uint32_t *width,
                    uint32_t *height) {
    if (!width || !height || !sc_pg_geometry_valid(g)) {
        return false;
    }
    bool swap = g->orientation & 1;
    *width = swap ? g->crop_height : g->crop_width;
    *height = swap ? g->crop_width : g->crop_height;
    return true;
}

bool
sc_pg_content_rect(const struct sc_pg_geometry *g, struct sc_pg_rect *rect) {
    uint32_t iw, ih;
    if (!rect || !sc_pg_oriented_size(g, &iw, &ih)) {
        return false;
    }

    double dw = g->drawable_width;
    double dh = g->drawable_height;
    double w, h;
    if (g->fit == SC_PG_STRETCH) {
        w = dw;
        h = dh;
    } else if (g->fit == SC_PG_UNSCALED) {
        w = iw;
        h = ih;
    } else if ((uint64_t) iw * g->drawable_height
            > (uint64_t) ih * g->drawable_width) {
        w = dw;
        h = dw * ih / iw;
    } else {
        h = dh;
        w = dh * iw / ih;
    }

    // When the unscaled frame exceeds the output, follow the existing SDL
    // screen convention and clip from the top/left rather than shift negatives.
    double x = dw > w ? (dw - w) / 2.0 : 0.0;
    double y = dh > h ? (dh - h) / 2.0 : 0.0;
    *rect = (struct sc_pg_rect) {x, y, x + w, y + h};
    return true;
}

static bool
is_normalized(struct sc_pg_point p) {
    // NaN fails every comparison, Infinity fails bounded comparison.
    return p.x >= 0.0 && p.x <= 1.0 && p.y >= 0.0 && p.y <= 1.0;
}

static struct sc_pg_point
orient(unsigned orientation, struct sc_pg_point p) {
    if (orientation & 4) {
        p.x = 1.0 - p.x;
    }
    switch (orientation & 3) {
        case 1: return (struct sc_pg_point) {1.0 - p.y, p.x};
        case 2: return (struct sc_pg_point) {1.0 - p.x, 1.0 - p.y};
        case 3: return (struct sc_pg_point) {p.y, 1.0 - p.x};
        default: return p;
    }
}

static struct sc_pg_point
unorient(unsigned orientation, struct sc_pg_point p) {
    // Reverse quarter-turn before undoing mirror.
    p = orient((4 - (orientation & 3)) & 3, p);
    if (orientation & 4) {
        p.x = 1.0 - p.x;
    }
    return p;
}

bool
sc_pg_forward(const struct sc_pg_geometry *g, struct sc_pg_point source,
              struct sc_pg_point *window) {
    struct sc_pg_rect r;
    if (!window || !is_normalized(source) || !sc_pg_content_rect(g, &r)) {
        return false;
    }
    struct sc_pg_point p = orient(g->orientation, source);
    double x = r.x0 + p.x * (r.x1 - r.x0);
    double y = r.y0 + p.y * (r.y1 - r.y0);
    if (x > g->drawable_width || y > g->drawable_height) {
        return false;
    }
    *window = (struct sc_pg_point) {
        x * g->window_width / g->drawable_width,
        y * g->window_height / g->drawable_height,
    };
    return true;
}

bool
sc_pg_inverse(const struct sc_pg_geometry *g, struct sc_pg_point window,
              struct sc_pg_point *source) {
    struct sc_pg_rect r;
    if (!source || !sc_pg_content_rect(g, &r)
            || !(window.x >= 0.0 && window.x <= g->window_width
              && window.y >= 0.0 && window.y <= g->window_height)) {
        return false;
    }
    // Compare in the same logical coordinate space returned by forward().
    // This avoids a spurious one-ulp rejection at fractional-DPI bar edges.
    double lx0 = r.x0 * g->window_width / g->drawable_width;
    double ly0 = r.y0 * g->window_height / g->drawable_height;
    double lx1 = r.x1 * g->window_width / g->drawable_width;
    double ly1 = r.y1 * g->window_height / g->drawable_height;
    if (window.x < lx0 || window.x > lx1 || window.y < ly0 || window.y > ly1) {
        return false;
    }
    struct sc_pg_point p = {
        (window.x - lx0) / (lx1 - lx0),
        (window.y - ly0) / (ly1 - ly0),
    };
    p = unorient(g->orientation, p);
    if (!is_normalized(p)) {
        return false;
    }
    *source = p;
    return true;
}

bool
sc_pg_mask_bounds(const struct sc_pg_geometry *g, struct sc_pg_rect normalized,
                  struct sc_pg_bounds *oriented) {
    uint32_t w, h;
    if (!oriented || !sc_pg_oriented_size(g, &w, &h)
            || !is_normalized((struct sc_pg_point) {normalized.x0,
                                                   normalized.y0})
            || !is_normalized((struct sc_pg_point) {normalized.x1,
                                                   normalized.y1})
            || normalized.x0 >= normalized.x1
            || normalized.y0 >= normalized.y1) {
        return false;
    }

    // Axis-aligned rect stays axis-aligned under these 8 transforms.
    struct sc_pg_point a = orient(g->orientation,
        (struct sc_pg_point) {normalized.x0, normalized.y0});
    struct sc_pg_point b = orient(g->orientation,
        (struct sc_pg_point) {normalized.x1, normalized.y1});
    struct sc_pg_bounds r = {
        .x0 = (uint32_t) floor(fmin(a.x, b.x) * w),
        .y0 = (uint32_t) floor(fmin(a.y, b.y) * h),
        .x1 = (uint32_t) ceil(fmax(a.x, b.x) * w),
        .y1 = (uint32_t) ceil(fmax(a.y, b.y) * h),
    };
    if (r.x1 > w) {
        r.x1 = w;
    }
    if (r.y1 > h) {
        r.y1 = h;
    }
    if (r.x0 >= r.x1 || r.y0 >= r.y1) {
        // An extremely small interval may collapse to the same representable
        // oriented edge. Fail closed instead of losing the mask.
        return false;
    }
    *oriented = r;
    return true;
}

static bool
buffer_span(uint32_t w, uint32_t h, size_t stride, size_t len, size_t *span) {
    if (!valid_image(w, h)) {
        return false;
    }
    size_t row = (size_t) w * 4;
    if (stride < row || (size_t) (h - 1) > (SIZE_MAX - row) / stride) {
        return false;
    }
    *span = (size_t) (h - 1) * stride + row;
    return *span <= len;
}

static bool
overlap(const void *a, size_t alen, const void *b, size_t blen) {
    if (!a || !b || !alen || !blen) {
        return false;
    }
    uintptr_t p = (uintptr_t) a;
    uintptr_t q = (uintptr_t) b;
    return p <= q ? q - p < alen : p - q < blen;
}

static void
fill_black(uint8_t *dst, size_t pitch, struct sc_pg_bounds r) {
    for (uint32_t y = r.y0; y < r.y1; ++y) {
        uint8_t *p = dst + (size_t) y * pitch + (size_t) r.x0 * 4;
        for (uint32_t x = r.x0; x < r.x1; ++x, p += 4) {
            p[0] = p[1] = p[2] = 0;
            p[3] = 255;
        }
    }
}

// Copy post-crop pixels exactly (no filtering/resampling at mask edges).
static void
copy_oriented(const struct sc_pg_geometry *g, const uint8_t *src,
              size_t src_stride, uint8_t *dst, size_t dst_stride,
              uint32_t dw, uint32_t dh) {
    uint32_t w = g->crop_width, h = g->crop_height;
    const uint8_t *crop = src + (size_t) g->crop_y * src_stride
                            + (size_t) g->crop_x * 4;
    unsigned o = g->orientation;
    if (!o) {
        for (uint32_t y = 0; y < h; ++y) {
            uint8_t *row = dst + (size_t) y * dst_stride;
            memcpy(row, crop + (size_t) y * src_stride, (size_t) w * 4);
            for (uint32_t x = 0; x < w; ++x) {
                row[(size_t) x * 4 + 3] = 255;
            }
        }
        return;
    }
    // Destination-major writes are contiguous even for quarter turns.
    for (uint32_t y = 0; y < dh; ++y) {
        uint8_t *out = dst + (size_t) y * dst_stride;
        for (uint32_t x = 0; x < dw; ++x, out += 4) {
            uint32_t sx, sy;
            switch (o & 3) {
                case 1: sx = y;         sy = h - 1 - x; break;
                case 2: sx = w - 1 - x; sy = h - 1 - y; break;
                case 3: sx = w - 1 - y; sy = x;         break;
                default: sx = x;        sy = y;         break;
            }
            if (o & 4) {
                sx = w - 1 - sx;
            }
            const uint8_t *p = crop + (size_t) sy * src_stride
                                    + (size_t) sx * 4;
            out[0] = p[0];
            out[1] = p[1];
            out[2] = p[2];
            out[3] = 255;
        }
    }
}

struct canvas {
    uint8_t *pixels;
    size_t stride;
    int w;
    int h;
};

struct ipoint { int x; int y; };

static struct ipoint
annotation_point(unsigned o, struct sc_pg_point p, const struct canvas *c) {
    p = orient(o, p);
    return (struct ipoint) {
        (int) floor(p.x * (c->w - 1) + 0.5),
        (int) floor(p.y * (c->h - 1) + 0.5),
    };
}

static void
color_pixel(struct canvas *c, int x, int y, bool click) {
    if (x < 0 || x >= c->w || y < 0 || y >= c->h) {
        return;
    }
    uint8_t *pixel = c->pixels + (size_t) y * c->stride + (size_t) x * 4;
    // Cyan click emphasis, golden drawing. No user text/keys or transparency.
    pixel[0] = click ? 44 : 255;
    pixel[1] = click ? 224 : 196;
    pixel[2] = click ? 255 : 48;
    pixel[3] = 255;
}

static void
draw_disc(struct canvas *c, struct ipoint p, int radius, bool click) {
    for (int y = -radius; y <= radius; ++y) {
        for (int x = -radius; x <= radius; ++x) {
            if (x * x + y * y <= radius * radius) {
                color_pixel(c, p.x + x, p.y + y, click);
            }
        }
    }
}

static void
draw_line(struct canvas *c, struct ipoint a, struct ipoint b, int radius) {
    int dx = b.x >= a.x ? b.x - a.x : a.x - b.x;
    int dy = b.y >= a.y ? a.y - b.y : b.y - a.y;
    int sx = a.x < b.x ? 1 : -1;
    int sy = a.y < b.y ? 1 : -1;
    int error = dx + dy;
    for (;;) {
        draw_disc(c, a, radius, false);
        if (a.x == b.x && a.y == b.y) {
            break;
        }
        int e2 = 2 * error;
        if (e2 >= dy) {
            error += dy;
            a.x += sx;
        }
        if (e2 <= dx) {
            error += dx;
            a.y += sy;
        }
    }
}

static void
draw_annotation(struct canvas *c, unsigned orientation,
                const struct sc_pg_annotation *item) {
    struct ipoint a = annotation_point(orientation, item->a, c);
    int shorter = c->w < c->h ? c->w : c->h;
    int pen = shorter >= 900 ? 3 : shorter >= 500 ? 2 : 1;
    if (item->kind == SC_PG_POINT) {
        draw_disc(c, a, pen + 1, false);
        return;
    }
    if (item->kind == SC_PG_CLICK) {
        int radius = shorter / 30;
        if (radius < 4) {
            radius = 4;
        } else if (radius > 28) {
            radius = 28;
        }
        int inner = radius - 2;
        for (int y = -radius; y <= radius; ++y) {
            for (int x = -radius; x <= radius; ++x) {
                int sq = x * x + y * y;
                if (sq >= inner * inner && sq <= radius * radius) {
                    color_pixel(c, a.x + x, a.y + y, true);
                }
            }
        }
        draw_disc(c, a, 1, true);
        return;
    }

    struct ipoint b = annotation_point(orientation, item->b, c);
    draw_line(c, a, b, pen);
    if (item->kind == SC_PG_ARROW) {
        double dx = b.x - a.x, dy = b.y - a.y;
        double distance = sqrt(dx * dx + dy * dy);
        if (distance >= 2) {
            double length = fmin(distance * 0.45, 7.0 * pen);
            double backx = -dx / distance * length;
            double backy = -dy / distance * length;
            struct ipoint p = {
                b.x + (int) lround(backx - backy * 0.65),
                b.y + (int) lround(backy + backx * 0.65),
            };
            struct ipoint q = {
                b.x + (int) lround(backx + backy * 0.65),
                b.y + (int) lround(backy - backx * 0.65),
            };
            draw_line(c, b, p, pen);
            draw_line(c, b, q, pen);
        }
    }
}

bool
sc_pg_compose(const struct sc_pg_geometry *g, uint64_t expected_revision,
              const uint8_t *src, size_t src_stride, size_t src_len,
              uint8_t *dst, size_t dst_stride, size_t dst_len,
              uint32_t dst_width, uint32_t dst_height,
              const struct sc_pg_rect *masks, size_t mask_count,
              const struct sc_pg_annotation *annotations,
              size_t annotation_count) {
    size_t dst_span;
    if (!dst || !buffer_span(dst_width, dst_height, dst_stride, dst_len,
                             &dst_span)
            || src == dst || overlap(src, src_len, dst, dst_span)) {
        return false;
    }
    struct sc_pg_bounds entire = {0, 0, dst_width, dst_height};
    fill_black(dst, dst_stride, entire);

    uint32_t dw, dh;
    size_t src_span;
    if (!sc_pg_oriented_size(g, &dw, &dh) || !expected_revision
            || g->revision != expected_revision
            || dw != dst_width || dh != dst_height
            || !src || !buffer_span(g->source_width, g->source_height,
                                   src_stride, src_len, &src_span)
            || mask_count > SC_PG_MAX_MASKS || (mask_count && !masks)
            || annotation_count > SC_PG_MAX_ANNOTATIONS
            || (annotation_count && !annotations)) {
        return false;
    }
    // Validate absolutely all overlay data BEFORE any unmasked pixels are read.
    // The caller must use immutable geometry/revision snapshot on the SDL thread.
    struct sc_pg_bounds bounds[SC_PG_MAX_MASKS];
    for (size_t i = 0; i < mask_count; ++i) {
        if (!sc_pg_mask_bounds(g, masks[i], &bounds[i])) {
            return false;
        }
    }
    for (size_t i = 0; i < annotation_count; ++i) {
        const struct sc_pg_annotation *a = &annotations[i];
        if (!is_normalized(a->a)
                || (a->kind != SC_PG_POINT && a->kind != SC_PG_LINE
                    && a->kind != SC_PG_ARROW && a->kind != SC_PG_CLICK)
                || ((a->kind == SC_PG_LINE || a->kind == SC_PG_ARROW)
                    && !is_normalized(a->b))) {
            return false;
        }
    }

    // Composition order is security-relevant: raw pixels remain CPU-side only.
    copy_oriented(g, src, src_stride, dst, dst_stride, dw, dh);
    struct canvas c = {dst, dst_stride, (int) dw, (int) dh};
    for (size_t i = 0; i < annotation_count; ++i) {
        draw_annotation(&c, g->orientation, &annotations[i]);
    }
    for (size_t i = 0; i < mask_count; ++i) {
        fill_black(dst, dst_stride, bounds[i]);
    }
    return true;
}

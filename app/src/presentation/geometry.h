#ifndef SC_PRESENTATION_GEOMETRY_H
#define SC_PRESENTATION_GEOMETRY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Caps bound allocation/work in the software presentation path.
#define SC_PG_MAX_MASKS 64
#define SC_PG_MAX_ANNOTATIONS 512
#define SC_PG_MAX_DIMENSION 16384u
#define SC_PG_MAX_PIXELS 33554432u

enum sc_pg_fit {
    SC_PG_FIT,
    SC_PG_STRETCH,
    SC_PG_UNSCALED,
};

struct sc_pg_point {
    double x;
    double y;
};

// Rectangles use ordered edges, not origin + size.
struct sc_pg_rect {
    double x0;
    double y0;
    double x1;
    double y1;
};

// Half-open pixel bounds, x1/y1 are excluded.
struct sc_pg_bounds {
    uint32_t x0;
    uint32_t y0;
    uint32_t x1;
    uint32_t y1;
};

struct sc_pg_geometry {
    uint32_t source_width;
    uint32_t source_height;
    uint32_t crop_x;
    uint32_t crop_y;
    uint32_t crop_width;
    uint32_t crop_height;
    // Same values and semantics as enum sc_orientation: mirror horizontally
    // BEFORE the clockwise quarter-turn. Source coordinates are post-crop.
    unsigned orientation;
    enum sc_pg_fit fit;
    uint32_t window_width;
    uint32_t window_height;
    uint32_t drawable_width;
    uint32_t drawable_height;
    uint64_t revision;
};

bool
sc_pg_geometry_valid(const struct sc_pg_geometry *g);

bool
sc_pg_oriented_size(const struct sc_pg_geometry *g, uint32_t *width,
                    uint32_t *height);

// Physical drawable-pixel rectangle (caller uses same rect for texture render).
// UNSCALED follows sc_screen: oversized dimensions anchor at zero and are clipped.
bool
sc_pg_content_rect(const struct sc_pg_geometry *g, struct sc_pg_rect *rect);

// Geometry's source points are normalized [0,1] AFTER crop, BEFORE orientation.
// Window points are logical coordinates; both axes use the actual drawable DPI
// ratios. Endpoints are closed to permit exact geometric rectangle edges.
// Black bars and invisible/clipped source points are never mapped into content.
bool
sc_pg_forward(const struct sc_pg_geometry *g, struct sc_pg_point source,
              struct sc_pg_point *window);

bool
sc_pg_inverse(const struct sc_pg_geometry *g, struct sc_pg_point window,
              struct sc_pg_point *source);

// Transform a normalized source rectangle into oriented crop-pixel bounds.
// Rounds edges outward, clips to the oriented image. Invalid or zero-area
// masks are errors (never silently drop potentially sensitive regions).
bool
sc_pg_mask_bounds(const struct sc_pg_geometry *g, struct sc_pg_rect normalized,
                  struct sc_pg_bounds *oriented);

enum sc_pg_annotation_kind {
    SC_PG_POINT,
    SC_PG_LINE,
    SC_PG_ARROW,
    SC_PG_CLICK,
};

struct sc_pg_annotation {
    enum sc_pg_annotation_kind kind;
    struct sc_pg_point a;
    struct sc_pg_point b; // Used only for line/arrow. Caller owns timing/undo.
};

// Source and destination are separate byte-ordered RGBA buffers, caller-owned.
// Destination dimensions must equal the oriented crop size (before window fit).
// Positive strides/lengths must cover all pixels. Source alpha is discarded;
// all destination pixels are opaque. Annotations are drawn BEFORE solid masks.
// False => caller MUST render black or close, never upload/present this buffer.
// For a valid nonaliasing destination, an error clears all visible pixels black.
// Invalid destination length or overlap with source cannot safely be cleared.
// Renderer must use nearest-neighbor scaling (not linear across mask edges).
bool
sc_pg_compose(const struct sc_pg_geometry *g, uint64_t expected_revision,
              const uint8_t *src, size_t src_stride, size_t src_len,
              uint8_t *dst, size_t dst_stride, size_t dst_len,
              uint32_t dst_width, uint32_t dst_height,
              const struct sc_pg_rect *masks, size_t mask_count,
              const struct sc_pg_annotation *annotations,
              size_t annotation_count);

#endif

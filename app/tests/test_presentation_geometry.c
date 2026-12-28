#include "presentation/geometry.h"

#include <assert.h>
#include <math.h>
#include <string.h>

static struct sc_pg_geometry
geometry(uint32_t w, uint32_t h) {
    return (struct sc_pg_geometry) {
        .source_width = w,
        .source_height = h,
        .crop_width = w,
        .crop_height = h,
        .fit = SC_PG_FIT,
        .window_width = 601,
        .window_height = 319,
        .drawable_width = 902,
        .drawable_height = 511,
        .revision = 1,
    };
}

static void
close_enough(double a, double b) {
    assert(fabs(a - b) < 1e-10);
}

static void
test_coordinates(void) {
    struct sc_pg_geometry g = geometry(400, 300);
    g.crop_x = 60;
    g.crop_y = 31;
    g.crop_width = 260;
    g.crop_height = 170;

    // Independent oracle for mirror-before-turn, not merely a round trip.
    const struct sc_pg_point expected[] = {
        {.1, .2}, {.8, .1}, {.9, .8}, {.2, .9},
        {.9, .2}, {.8, .9}, {.1, .8}, {.2, .1},
    };
    const struct sc_pg_point points[] = {
        {0, 0}, {0, 1}, {1, 0}, {1, 1}, {.5, .5}, {.1, .2}, {.82, .35},
    };
    for (unsigned o = 0; o < 8; ++o) {
        g.orientation = o;
        uint32_t w, h;
        assert(sc_pg_oriented_size(&g, &w, &h));
        assert(w == (o & 1 ? 170u : 260u));
        assert(h == (o & 1 ? 260u : 170u));
        for (int fit = SC_PG_FIT; fit <= SC_PG_UNSCALED; ++fit) {
            g.fit = (enum sc_pg_fit) fit;
            struct sc_pg_rect r;
            assert(sc_pg_content_rect(&g, &r));
            struct sc_pg_point wl;
            assert(sc_pg_forward(&g, (struct sc_pg_point) {.1, .2}, &wl));
            double x = wl.x * g.drawable_width / g.window_width;
            double y = wl.y * g.drawable_height / g.window_height;
            close_enough((x - r.x0) / (r.x1 - r.x0), expected[o].x);
            close_enough((y - r.y0) / (r.y1 - r.y0), expected[o].y);
            for (size_t i = 0; i < sizeof(points) / sizeof(*points); ++i) {
                struct sc_pg_point back;
                assert(sc_pg_forward(&g, points[i], &wl));
                assert(sc_pg_inverse(&g, wl, &back));
                close_enough(back.x, points[i].x);
                close_enough(back.y, points[i].y);
            }
        }
    }

    g = geometry(100, 200);
    g.window_width = g.window_height = 200;
    g.drawable_width = g.drawable_height = 400;
    struct sc_pg_rect fit;
    assert(sc_pg_content_rect(&g, &fit));
    close_enough(fit.x0, 100); close_enough(fit.x1, 300);
    close_enough(fit.y0, 0); close_enough(fit.y1, 400);
    struct sc_pg_point p;
    assert(!sc_pg_inverse(&g, (struct sc_pg_point) {49.999, 100}, &p));
    assert(!sc_pg_inverse(&g, (struct sc_pg_point) {150.001, 100}, &p));
    assert(sc_pg_inverse(&g, (struct sc_pg_point) {50, 100}, &p));
    close_enough(p.x, 0); close_enough(p.y, .5);
    assert(!sc_pg_inverse(&g, (struct sc_pg_point) {NAN, 100}, &p));
    assert(!sc_pg_forward(&g, (struct sc_pg_point) {INFINITY, 0}, &p));

    // Unscaled clips right/bottom when the video is larger than the window.
    g = geometry(1000, 800);
    g.fit = SC_PG_UNSCALED;
    assert(sc_pg_content_rect(&g, &fit));
    close_enough(fit.x0, 0); close_enough(fit.y0, 0);
    close_enough(fit.x1, 1000); close_enough(fit.y1, 800);
    assert(!sc_pg_forward(&g, (struct sc_pg_point) {1, 1}, &p));
    assert(sc_pg_inverse(&g, (struct sc_pg_point) {601, 319}, &p));
    close_enough(p.x, .902); close_enough(p.y, 511.0 / 800);
    assert(!sc_pg_inverse(&g, (struct sc_pg_point) {602, 319}, &p));
}

static bool
black(const uint8_t *p) {
    return p[0] == 0 && p[1] == 0 && p[2] == 0 && p[3] == 255;
}

static void
test_oriented_pixels_and_masks(void) {
    uint8_t src[5 * 32];
    memset(src, 0xee, sizeof(src));
    // Crop a 3x2 label grid ABC / DEF out of a 7x5 padded source.
    struct sc_pg_geometry g = geometry(7, 5);
    g.crop_x = 2; g.crop_y = 1; g.crop_width = 3; g.crop_height = 2;
    for (unsigned i = 0; i < 6; ++i) {
        uint8_t *p = src + (1 + i / 3) * 32 + (2 + i % 3) * 4;
        p[0] = (uint8_t) ('A' + i);
        p[1] = 40; p[2] = 119; p[3] = 0; // raw alpha must never propagate
    }
    uint8_t original[sizeof(src)];
    memcpy(original, src, sizeof(src));
    static const char *const labels[] = {
        "ABCDEF", "DAEBFC", "FEDCBA", "CFBEAD",
        "CBAFED", "FCEBDA", "DEFABC", "ADBECF",
    };
    struct sc_pg_rect m = {.28, .49, .34, .51};
    for (unsigned o = 0; o < 8; ++o) {
        g.orientation = o;
        uint32_t w, h;
        assert(sc_pg_oriented_size(&g, &w, &h));
        uint8_t dst[3 * 16];
        memset(dst, 0xb7, sizeof(dst));
        assert(sc_pg_compose(&g, 1, src, 32, sizeof(src), dst, 16, sizeof(dst),
                              w, h, NULL, 0, NULL, 0));
        for (uint32_t y = 0; y < h; ++y) {
            for (uint32_t x = 0; x < w; ++x) {
                const uint8_t *p = dst + y * 16 + x * 4;
                assert(p[0] == (uint8_t) labels[o][y * w + x]);
                assert(p[1] == 40 && p[2] == 119 && p[3] == 255);
            }
            for (uint32_t x = w * 4; x < 16; ++x) {
                assert(dst[y * 16 + x] == 0xb7); // never touch row padding
            }
        }
        assert(sc_pg_compose(&g, 1, src, 32, sizeof(src), dst, 16, sizeof(dst),
                              w, h, &m, 1, NULL, 0));
        // The tiny normalized mask crosses both a column and a row boundary.
        // Outward rounding must cover A,B,D,E (all 4 touched source pixels).
        for (uint32_t y = 0; y < h; ++y) {
            for (uint32_t x = 0; x < w; ++x) {
                const uint8_t *p = dst + y * 16 + x * 4;
                char expected = labels[o][y * w + x];
                if (strchr("ABDE", expected)) {
                    assert(black(p));
                } else {
                    assert(p[0] == (uint8_t) expected && p[3] == 255);
                }
            }
        }
    }
    assert(memcmp(original, src, sizeof(src)) == 0);
}

static void
test_annotation_order_and_fail_closed(void) {
    enum { W = 16, H = 12, LEN = W * H * 4 };
    struct sc_pg_geometry g = geometry(W, H);
    uint8_t src[LEN], dst[LEN];
    for (size_t i = 0; i < LEN; i += 4) {
        src[i] = 200; src[i + 1] = 67; src[i + 2] = 100; src[i + 3] = 10;
    }
    const struct sc_pg_rect m = {.25, .25, .75, .75};
    const struct sc_pg_annotation annotations[] = {
        {SC_PG_LINE, {0, .5}, {1, .5}},
        {SC_PG_ARROW, {1, 0}, {0, 1}},
        {SC_PG_CLICK, {.5, .5}, {0, 0}},
        {SC_PG_POINT, {.1, .1}, {0, 0}},
    };
    assert(sc_pg_compose(&g, 1, src, W * 4, LEN, dst, W * 4, LEN, W, H,
                         &m, 1, annotations, sizeof(annotations)/sizeof(*annotations)));
    bool visible_annotation = false;
    for (unsigned y = 0; y < H; ++y) {
        for (unsigned x = 0; x < W; ++x) {
            const uint8_t *p = &dst[(y * W + x) * 4];
            if (x >= 4 && x < 12 && y >= 3 && y < 9) {
                assert(black(p)); // includes annotation overlap; solid mask is last
            } else if (p[0] != 200 || p[1] != 67 || p[2] != 100) {
                visible_annotation = true;
            }
            assert(p[3] == 255);
        }
    }
    assert(visible_annotation);

    // Every rejected frame following a previously valid visible composition
    // must erase it, even if geometry, masks, or annotation bounds are stale.
    #define CHECK_ALL_BLACK() do { \
        for (size_t i = 0; i < LEN; i += 4) assert(black(dst + i)); \
    } while (0)
    #define REJECT(G, REV, MASKS, COUNT, ITEMS, ITEM_COUNT) do { \
        memset(dst, 0xab, LEN); \
        assert(!sc_pg_compose((G), (REV), src, W * 4, LEN, dst, W * 4, LEN, \
                               W, H, (MASKS), (COUNT), (ITEMS), (ITEM_COUNT))); \
        CHECK_ALL_BLACK(); \
    } while (0)
    REJECT(&g, 2, &m, 1, NULL, 0); // stale revision
    g.orientation = 8;
    REJECT(&g, 1, &m, 1, NULL, 0);
    g.orientation = 0;
    g.crop_x = UINT32_MAX;
    REJECT(&g, 1, &m, 1, NULL, 0);
    g.crop_x = 0;
    g.crop_width = 0;
    REJECT(&g, 1, &m, 1, NULL, 0);
    g.crop_width = W;
    REJECT(NULL, 1, &m, 1, NULL, 0);
    REJECT(&g, 1, NULL, 1, NULL, 0);
    REJECT(&g, 1, &m, SC_PG_MAX_MASKS + 1, NULL, 0);
    REJECT(&g, 1, &m, 1, annotations, SC_PG_MAX_ANNOTATIONS + 1);
    const struct sc_pg_rect invalid[] = {
        {.1, .1, .1, .8}, {-.01, .1, .9, .9}, {.1, .1, 1.01, .9},
        {.9, .1, .1, .9}, {NAN, .1, .9, .9}, {.1, .1, INFINITY, .9},
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
        REJECT(&g, 1, &invalid[i], 1, NULL, 0);
    }
    const struct sc_pg_annotation bad = {SC_PG_LINE, {0, 0}, {1.1, 1}};
    REJECT(&g, 1, &m, 1, &bad, 1);
    memset(dst, 0xab, LEN);
    assert(!sc_pg_compose(&g, 1, src, W * 4 - 1, LEN, dst, W * 4, LEN,
                          W, H, &m, 1, NULL, 0));
    CHECK_ALL_BLACK();
    memset(dst, 0xab, LEN);
    assert(!sc_pg_compose(&g, 1, src, W * 4, LEN - 1, dst, W * 4, LEN,
                          W, H, &m, 1, NULL, 0));
    CHECK_ALL_BLACK();
    uint8_t original[LEN];
    memcpy(original, src, LEN);
    assert(!sc_pg_compose(&g, 1, src, W * 4, LEN, src, W * 4, LEN,
                          W, H, &m, 1, NULL, 0));
    assert(memcmp(original, src, LEN) == 0);
    assert(!sc_pg_compose(&g, 1, src, W * 4, LEN, dst, W * 4, LEN - 1,
                          W, H, &m, 1, NULL, 0));
    #undef REJECT
    #undef CHECK_ALL_BLACK
}

int
main(void) {
    test_coordinates();
    test_oriented_pixels_and_masks();
    test_annotation_order_and_fail_closed();
    return 0;
}

#include "ocr/frame.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <libavutil/pixfmt.h>

static AVFrame *
frame(enum AVPixelFormat format, int w, int h) {
    AVFrame *f = av_frame_alloc();
    assert(f);
    f->format = format;
    f->width = w; f->height = h;
    assert(!av_frame_get_buffer(f, 32));
    return f;
}

static struct sc_pg_geometry
geometry(const AVFrame *f, unsigned orientation) {
    return (struct sc_pg_geometry) {
        .source_width = f->width, .source_height = f->height,
        .crop_x = f->crop_left, .crop_y = f->crop_top,
        .crop_width = f->width - f->crop_left - f->crop_right,
        .crop_height = f->height - f->crop_top - f->crop_bottom,
        .orientation = orientation, .fit = SC_PG_FIT,
        .window_width = 1, .window_height = 1,
        .drawable_width = 1, .drawable_height = 1, .revision = 1,
    };
}

static void
crop_and_orient(void) {
    AVFrame *f = frame(AV_PIX_FMT_YUV420P, 12, 10);
    f->crop_left = 2; f->crop_right = 2;
    f->crop_top = 1; f->crop_bottom = 1; // 8x8 crop
    // Sentinel outside a precisely selected 3x2 rectangle: no copied output
    // pixel may originate from it or from a chroma plane.
    for (int y = 0; y < f->height; ++y) {
        memset(f->data[0] + y * f->linesize[0], 255, f->linesize[0]);
    }
    const uint8_t expected[] = {11, 12, 13, 21, 22, 23};
    memcpy(f->data[0] + 3 * f->linesize[0] + 4, expected, 3);
    memcpy(f->data[0] + 4 * f->linesize[0] + 4, expected + 3, 3);
    // Non-integral boundaries intentionally encompass partial neighboring
    // pixels; inward rounding must exclude those sentinel pixels.
    struct sc_pg_rect roi = {.20, .20, .66, .52};
    const uint8_t oriented[8][6] = {
        {11,12,13,21,22,23}, {21,11,22,12,23,13},
        {23,22,21,13,12,11}, {13,23,12,22,11,21},
        {13,12,11,23,22,21}, {23,13,22,12,21,11},
        {21,22,23,11,12,13}, {11,21,12,22,13,23},
    };
    for (unsigned o = 0; o < 8; ++o) {
        struct sc_pg_geometry g = geometry(f, o);
        struct sc_ocr_image result;
        assert(sc_ocr_copy_roi(f, &g, roi, &result) == SC_OCR_COPY_OK);
        assert(result.width == (o & 1 ? 2 : 3));
        assert(result.height == (o & 1 ? 3 : 2));
        assert(!memcmp(result.pixels, oriented[o], 6));
        sc_ocr_image_destroy(&result);
        assert(!result.pixels && !result.width && !result.height);
    }
    av_frame_free(&f);
}

static void
formats_and_invalid(void) {
    struct sc_ocr_image result;
    const struct sc_pg_rect whole = {0, 0, 1, 1};
    AVFrame *f = frame(AV_PIX_FMT_RGB24, 4, 2);
    struct sc_pg_geometry g = geometry(f, 0);
    memset(f->data[0], 0, f->linesize[0] * f->height);
    // One RGB triplet, expected integer luminance, alpha/chroma never read.
    f->data[0][0] = 255;
    f->data[0][4] = 255;
    f->data[0][8] = 255;
    assert(sc_ocr_copy_roi(f, &g, whole, &result) == SC_OCR_COPY_OK);
    assert(result.pixels[0] == 77 && result.pixels[1] == 149 && result.pixels[2] == 29);
    sc_ocr_image_destroy(&result);
    int stride = f->linesize[0];
    f->linesize[0] = 1;
    assert(sc_ocr_copy_roi(f, &g, whole, &result) == SC_OCR_COPY_INVALID);
    f->linesize[0] = stride;
    assert(sc_ocr_copy_roi(f, &g, (struct sc_pg_rect) {0,0,1.1,1}, &result) == SC_OCR_COPY_INVALID);
    assert(sc_ocr_copy_roi(f, &g, (struct sc_pg_rect) {.1,.1,.2,.2}, &result) == SC_OCR_COPY_INVALID);
    assert(!result.pixels);
    // Interior data pointer with an impossible second scanline is rejected
    // instead of reading past the decoded allocation.
    uint8_t *old_data = f->data[0];
    f->data[0] = f->buf[0]->data + f->buf[0]->size - 1;
    assert(sc_ocr_copy_roi(f, &g, whole, &result) == SC_OCR_COPY_INVALID);
    f->data[0] = old_data;
    f->format = AV_PIX_FMT_D3D11;
    assert(sc_ocr_copy_roi(f, &g, whole, &result) == SC_OCR_COPY_UNSUPPORTED);
    f->format = AV_PIX_FMT_RGB24;
    av_frame_free(&f);

    f = frame(AV_PIX_FMT_NV12, 8, 4);
    g = geometry(f, 0);
    for (int y = 0; y < f->height; ++y)
        memset(f->data[0] + y * f->linesize[0], 70, 8);
    assert(sc_ocr_copy_roi(f, &g, whole, &result) == SC_OCR_COPY_OK);
    for (unsigned i = 0; i < result.width * result.height; ++i) assert(result.pixels[i] == 70);
    sc_ocr_image_destroy(&result);
    av_frame_free(&f);

    f = frame(AV_PIX_FMT_GRAY8, 4, 2);
    memset(f->data[0], 11, 4);
    memset(f->data[0] + f->linesize[0], 22, 4);
    // Negative-stride software plane remains within the decoder buffer.
    f->data[0] += f->linesize[0];
    f->linesize[0] = -f->linesize[0];
    g = geometry(f, 0);
    assert(sc_ocr_copy_roi(f, &g, whole, &result) == SC_OCR_COPY_OK);
    assert(result.pixels[0] == 22 && result.pixels[4] == 11);
    sc_ocr_image_destroy(&result);
    av_frame_free(&f);
}

static void
bounded(void) {
    AVFrame *f = frame(AV_PIX_FMT_GRAY8, 1920, 1080);
    struct sc_pg_geometry g = geometry(f, 0);
    for (int y = 0; y < f->height; ++y)
        memset(f->data[0] + y * f->linesize[0], 100, f->width);
    struct sc_ocr_image result;
    struct sc_pg_rect whole = {0, 0, 1, 1};
    assert(sc_ocr_copy_roi(f, &g, whole, &result) == SC_OCR_COPY_OK);
    assert(result.width == 960 && result.height == 540 && result.pixels[0] == 100);
    sc_ocr_image_destroy(&result);
    g.orientation = 1;
    assert(sc_ocr_copy_roi(f, &g, whole, &result) == SC_OCR_COPY_OK);
    assert(result.height == 540 && result.width <= 960);
    sc_ocr_image_destroy(&result);
    av_frame_free(&f);
}

int
main(void) {
    crop_and_orient();
    formats_and_invalid();
    bounded();
    puts("OCR frame: crop/8 orientations, formats, bounds, unsupported GPU, cap OK");
    return 0;
}

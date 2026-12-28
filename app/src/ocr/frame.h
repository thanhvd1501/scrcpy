#ifndef SC_OCR_FRAME_H
#define SC_OCR_FRAME_H

#include <stdint.h>
#include <libavutil/frame.h>
#include "presentation/geometry.h"

enum sc_ocr_copy_result {
    SC_OCR_COPY_OK,
    SC_OCR_COPY_INVALID,
    SC_OCR_COPY_UNSUPPORTED,
    SC_OCR_COPY_OOM,
};

struct sc_ocr_image {
    uint8_t *pixels; // malloc-owned, grayscale with stride == width
    uint32_t width;
    uint32_t height;
};

// ROI is normalized post-crop, before orientation, in source coordinates.
// Use inward rounding; never read pixels outside the selected ROI. Output
// is oriented like the displayed video, bounded to 960x540, and independent
// of the decoder. GPU images and unknown software formats are unsupported.
enum sc_ocr_copy_result
sc_ocr_copy_roi(const AVFrame *frame, const struct sc_pg_geometry *geometry,
                struct sc_pg_rect roi, struct sc_ocr_image *out);

// Erase and release the image if ownership has not been passed to the worker.
void sc_ocr_image_destroy(struct sc_ocr_image *image);

#endif

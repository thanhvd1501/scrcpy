#ifndef SC_OCR_HOST_H
#define SC_OCR_HOST_H
#include "protocol.h"

// Private bounded one-active + one-latest job queue. Worker text never reaches logs.
struct sc_ocr_host;
struct sc_ocr_host *sc_ocr_host_create(const char *absolute_worker_path);
bool sc_ocr_host_submit(struct sc_ocr_host *h, struct sc_ocr_identity id,
                        uint8_t *pixels,uint32_t width,uint32_t height);
// Explicit OCR language (Windows BCP47) and M2M100 target (ISO code).
// Old API defaults to en-US and vi; source/target are copied, not retained.
bool sc_ocr_host_submit_languages(struct sc_ocr_host *h, struct sc_ocr_identity id,
                        uint8_t *pixels,uint32_t width,uint32_t height,
                        const char *source,const char *target);
// Cancels pending and running work, drops any result, does not join on the UI thread.
void sc_ocr_host_cancel(struct sc_ocr_host *h);
// Ownership of returned strings transferred to caller.
bool sc_ocr_host_take_result(struct sc_ocr_host *h,struct sc_ocr_result *out);
void sc_ocr_host_destroy(struct sc_ocr_host *h);
#ifdef SC_OCR_TEST
struct sc_ocr_host *sc_ocr_host_create_fixture(const char *absolute_worker_path,
                                               const char *mode);
#endif
#endif

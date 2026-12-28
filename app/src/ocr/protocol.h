#ifndef SC_OCR_PROTOCOL_H
#define SC_OCR_PROTOCOL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// OCR1 is a private pipe protocol, not Rust JSONL and never disk/network.
#define SC_OCR_HEADER 64u
#define SC_OCR_LINE_HEADER 28u
#define SC_OCR_MAX_WIDTH 960u
#define SC_OCR_MAX_HEIGHT 540u
#define SC_OCR_MAX_PIXELS (SC_OCR_MAX_WIDTH * SC_OCR_MAX_HEIGHT)
#define SC_OCR_MAX_REPLY 65536u
#define SC_OCR_MAX_LINES 32u
#define SC_OCR_GRAY8 1u

enum sc_ocr_status {
    SC_OCR_OK = 0, SC_OCR_NO_TEXT = 1, SC_OCR_UNAVAILABLE = 2,
    SC_OCR_INVALID = 3, SC_OCR_TIMEOUT = 4, SC_OCR_WORKER_EXIT = 5,
    SC_OCR_CANCELLED = 6, SC_OCR_UNSUPPORTED = 7,
};
enum sc_ocr_translation_status {
    SC_OCR_TRANSLATED = 0, SC_OCR_TRANSLATION_EMPTY = 1,
    SC_OCR_NO_MODEL = 2, SC_OCR_TRANSLATION_INVALID = 3,
    // Host-only statuses of the separate local translator (not OCR1 wire).
    SC_OCR_TRANSLATION_UNSUPPORTED = 4, SC_OCR_TRANSLATION_TIMEOUT = 5,
};
struct sc_ocr_identity {
    uint64_t session, generation, revision, request;
};
static inline bool
sc_ocr_id_equal(struct sc_ocr_identity a, struct sc_ocr_identity b) {
    return a.session == b.session && a.generation == b.generation
        && a.revision == b.revision && a.request == b.request;
}
static inline bool
sc_ocr_id_valid(struct sc_ocr_identity id) {
    return id.session && id.generation && id.revision && id.request;
}
static inline uint32_t sc_ocr_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
static inline uint64_t sc_ocr_le64(const uint8_t *p) {
    return (uint64_t)sc_ocr_le32(p) | ((uint64_t)sc_ocr_le32(p+4)<<32);
}
static inline void sc_ocr_put32(uint8_t *p, uint32_t v) {
    p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24);
}
static inline void sc_ocr_put64(uint8_t *p, uint64_t v) {
    sc_ocr_put32(p,(uint32_t)v); sc_ocr_put32(p+4,(uint32_t)(v>>32));
}
static inline struct sc_ocr_identity sc_ocr_get_id(const uint8_t *p) {
    struct sc_ocr_identity id = {sc_ocr_le64(p+32),sc_ocr_le64(p+40),sc_ocr_le64(p+48),sc_ocr_le64(p+56)};
    return id;
}
static inline void sc_ocr_put_id(uint8_t *p, struct sc_ocr_identity id) {
    sc_ocr_put64(p+32,id.session); sc_ocr_put64(p+40,id.generation);
    sc_ocr_put64(p+48,id.revision); sc_ocr_put64(p+56,id.request);
}
struct sc_ocr_result {
    struct sc_ocr_identity id;
    enum sc_ocr_status status;
    enum sc_ocr_translation_status translation_status;
    char *original;
    char *translation;
    uint32_t line_count;
};
#ifdef __cplusplus
extern "C" {
#endif
// Shared UTF-8 validation for both OCR1 wire and local translation pipe.
bool sc_ocr_valid_utf8(const uint8_t *data, size_t len);
bool sc_ocr_make_request(uint8_t header[SC_OCR_HEADER], struct sc_ocr_identity id,
                        uint32_t width,uint32_t height);
bool sc_ocr_reply_header(const uint8_t header[SC_OCR_HEADER],struct sc_ocr_identity id,
                         uint32_t *payload_len);
bool sc_ocr_decode_reply(const uint8_t header[SC_OCR_HEADER],const uint8_t *payload,
                          size_t payload_len,struct sc_ocr_identity id,
                          uint32_t width,uint32_t height,struct sc_ocr_result *result);
void sc_ocr_result_destroy(struct sc_ocr_result *r);
#ifdef __cplusplus
}
#endif
#endif

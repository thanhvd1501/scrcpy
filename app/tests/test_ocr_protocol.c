#include "common.h"
#include "ocr/protocol.h"
#include <assert.h>
#include <string.h>

int
main(void) {
    const struct sc_ocr_identity id={8,2,3,4};
    uint8_t h[SC_OCR_HEADER];
    assert(sc_ocr_make_request(h,id,960,540));
    assert(sc_ocr_le32(h+28)==518400);
    assert(!sc_ocr_make_request(h,id,961,540));
    assert(!sc_ocr_make_request(h,(struct sc_ocr_identity){0},16,16));
    assert(sc_ocr_make_request(h,id,16,16));
    // Response contains actual UTF-8 codepoints but no captured/private text.
    const char *src="Fixture", *dst="Tiếng Việt";
    uint8_t payload[64]={0};
    size_t a=strlen(src),b=strlen(dst),len=SC_OCR_LINE_HEADER+a+b;
    h[6]=2;
    sc_ocr_put32(h+12,SC_OCR_OK); sc_ocr_put32(h+16,SC_OCR_TRANSLATED);
    sc_ocr_put32(h+20,1); sc_ocr_put32(h+24,(uint32_t)len); sc_ocr_put32(h+28,0);
    sc_ocr_put32(payload+8,15); sc_ocr_put32(payload+12,15);
    sc_ocr_put32(payload+16,(uint32_t)a); sc_ocr_put32(payload+20,(uint32_t)b);
    sc_ocr_put32(payload+24,UINT32_MAX);
    memcpy(payload+SC_OCR_LINE_HEADER,src,a); memcpy(payload+SC_OCR_LINE_HEADER+a,dst,b);
    struct sc_ocr_result result;
    assert(sc_ocr_decode_reply(h,payload,len,id,16,16,&result));
    assert(!strcmp(result.original,src) && !strcmp(result.translation,dst));
    sc_ocr_result_destroy(&result);
    assert(!sc_ocr_decode_reply(h,payload,len-1,id,16,16,&result));
    struct sc_ocr_identity stale=id; stale.revision++;
    assert(!sc_ocr_decode_reply(h,payload,len,stale,16,16,&result));
    sc_ocr_put32(payload+8,17);
    assert(!sc_ocr_decode_reply(h,payload,len,id,16,16,&result));
    sc_ocr_put32(payload+8,15);
    payload[SC_OCR_LINE_HEADER]=0;
    assert(!sc_ocr_decode_reply(h,payload,len,id,16,16,&result));
    payload[SC_OCR_LINE_HEADER]=0xff;
    assert(!sc_ocr_decode_reply(h,payload,len,id,16,16,&result));
    memcpy(payload+SC_OCR_LINE_HEADER,src,a);
    sc_ocr_put32(h+16,SC_OCR_NO_MODEL);
    assert(!sc_ocr_decode_reply(h,payload,len,id,16,16,&result)); // fake translation forbidden
    sc_ocr_put32(payload+20,0);
    len=SC_OCR_LINE_HEADER+a;sc_ocr_put32(h+24,(uint32_t)len);
    assert(sc_ocr_decode_reply(h,payload,len,id,16,16,&result));
    assert(!strcmp(result.original,src)&&!result.translation&&result.translation_status==SC_OCR_NO_MODEL);
    sc_ocr_result_destroy(&result);
    sc_ocr_put32(h+24,SC_OCR_MAX_REPLY+1);
    uint32_t count;
    assert(!sc_ocr_reply_header(h,id,&count));
    sc_ocr_put32(h+12,SC_OCR_NO_TEXT);
    sc_ocr_put32(h+20,0);sc_ocr_put32(h+24,0);
    assert(sc_ocr_decode_reply(h,NULL,0,id,16,16,&result));
    assert(result.status==SC_OCR_NO_TEXT&&!result.original);
    sc_ocr_result_destroy(&result);
    return 0;
}

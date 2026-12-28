#include "protocol.h"
#include <stdlib.h>
#include <string.h>

static void
wipe(void *data,size_t len) {
    volatile uint8_t *p = data;
    while (len--) *p++ = 0;
}

static bool
header_ok(const uint8_t *h,unsigned type) {
    return h && !memcmp(h,"OCR1",4) && h[4]==1 && h[5]==0
        && h[6]==type && h[7]==0 && sc_ocr_le32(h+8)==SC_OCR_HEADER;
}

bool
sc_ocr_make_request(uint8_t h[SC_OCR_HEADER],struct sc_ocr_identity id,
                    uint32_t w,uint32_t height) {
    if (!h || !sc_ocr_id_valid(id) || !w || !height
            || w>SC_OCR_MAX_WIDTH || height>SC_OCR_MAX_HEIGHT) return false;
    memset(h,0,SC_OCR_HEADER);
    memcpy(h,"OCR1",4); h[4]=1; h[6]=1;
    sc_ocr_put32(h+8,SC_OCR_HEADER); sc_ocr_put32(h+12,w);
    sc_ocr_put32(h+16,height); sc_ocr_put32(h+20,w);
    sc_ocr_put32(h+24,SC_OCR_GRAY8); sc_ocr_put32(h+28,w*height);
    sc_ocr_put_id(h,id);
    return true;
}

bool
sc_ocr_reply_header(const uint8_t h[SC_OCR_HEADER], struct sc_ocr_identity id,
                     uint32_t *payload_len) {
    if (!payload_len || !header_ok(h,2) || !sc_ocr_id_valid(id)
            || !sc_ocr_id_equal(id,sc_ocr_get_id(h))) return false;
    uint32_t status=sc_ocr_le32(h+12), translation=sc_ocr_le32(h+16),
             lines=sc_ocr_le32(h+20), len=sc_ocr_le32(h+24);
    if (status>SC_OCR_UNSUPPORTED || translation>SC_OCR_TRANSLATION_INVALID
            || lines>SC_OCR_MAX_LINES || len>SC_OCR_MAX_REPLY
            || sc_ocr_le32(h+28)!=0) return false;
    if (status==SC_OCR_OK) {
        if (!lines || len<lines*SC_OCR_LINE_HEADER) return false;
    } else if (lines || len || translation==SC_OCR_TRANSLATED) return false;
    *payload_len=len;
    return true;
}

// UTF-8 validation without locale, NUL and invalid scalar values are rejected.
bool
sc_ocr_valid_utf8(const uint8_t *s, size_t n) {
    size_t i=0;
    while (i<n) {
        uint32_t c=s[i++], min=0;
        unsigned remaining=0;
        if (c<0x80) {
            if ((!c || c<0x20) && c!='\t' && c!='\n' && c!='\r') return false;
            if (c==0x7f) return false;
            continue;
        } else if (c>=0xc2 && c<=0xdf) { c&=31; remaining=1; min=0x80; }
        else if (c>=0xe0 && c<=0xef) { c&=15; remaining=2; min=0x800; }
        else if (c>=0xf0 && c<=0xf4) { c&=7; remaining=3; min=0x10000; }
        else return false;
        if (remaining>n-i) return false;
        while (remaining--) {
            uint32_t next=s[i++];
            if ((next&0xc0)!=0x80) return false;
            c=(c<<6)|(next&63);
        }
        if (c<min || c>0x10ffff || (c>=0xd800 && c<=0xdfff)) return false;
    }
    return true;
}

void
sc_ocr_result_destroy(struct sc_ocr_result *r) {
    if (!r) return;
    if (r->original) { wipe(r->original,strlen(r->original)); free(r->original); }
    if (r->translation) { wipe(r->translation,strlen(r->translation)); free(r->translation); }
    memset(r,0,sizeof(*r));
}

bool
sc_ocr_decode_reply(const uint8_t h[SC_OCR_HEADER], const uint8_t *p,
                     size_t n, struct sc_ocr_identity id, uint32_t w,
                     uint32_t height, struct sc_ocr_result *r) {
    uint32_t len;
    if (!r) return false;
    memset(r,0,sizeof(*r));
    if (!w || !height || w>SC_OCR_MAX_WIDTH || height>SC_OCR_MAX_HEIGHT
            || !sc_ocr_reply_header(h,id,&len) || len!=n || (n && !p)) return false;
    r->id=id;
    r->status=(enum sc_ocr_status)sc_ocr_le32(h+12);
    r->translation_status=(enum sc_ocr_translation_status)sc_ocr_le32(h+16);
    r->line_count=sc_ocr_le32(h+20);
    if (!r->line_count) return true;
    size_t cap=n+r->line_count+1, i=0, a=0, b=0;
    r->original=calloc(1,cap);
    if (r->translation_status==SC_OCR_TRANSLATED) r->translation=calloc(1,cap);
    if (!r->original || (r->translation_status==SC_OCR_TRANSLATED && !r->translation)) goto invalid;
    for (uint32_t line=0;line<r->line_count;++line) {
        if (n-i<SC_OCR_LINE_HEADER) goto invalid;
        const uint8_t *q=p+i; i+=SC_OCR_LINE_HEADER;
        uint32_t x=sc_ocr_le32(q),y=sc_ocr_le32(q+4),
                 lw=sc_ocr_le32(q+8),lh=sc_ocr_le32(q+12),
                 sl=sc_ocr_le32(q+16),tl=sc_ocr_le32(q+20),
                 confidence=sc_ocr_le32(q+24);
        if (!lw || !lh || x>=w || y>=height || lw>w-x || lh>height-y
                || (confidence!=UINT32_MAX && confidence>1000)
                || !sl || sl>n-i || tl>n-i-sl
                || (!!tl != (r->translation_status==SC_OCR_TRANSLATED))
                || !sc_ocr_valid_utf8(p+i,sl) || !sc_ocr_valid_utf8(p+i+sl,tl)) goto invalid;
        if (line) r->original[a++]='\n';
        memcpy(r->original+a,p+i,sl); a+=sl;
        if (r->translation) {
            if (line) r->translation[b++]='\n';
            memcpy(r->translation+b,p+i+sl,tl); b+=tl;
        }
        i+=sl+tl;
    }
    if (i!=n) goto invalid;
    return true;
invalid:
    sc_ocr_result_destroy(r);
    return false;
}

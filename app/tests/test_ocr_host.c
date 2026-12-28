#include "common.h"
#include "ocr/host.h"
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static void
submit(struct sc_ocr_host *h,uint64_t n) {
    uint8_t *pixels=calloc(1,32*16);
    assert(pixels);
    assert(sc_ocr_host_submit(h,(struct sc_ocr_identity){1,1,n,n},pixels,32,16));
}

static struct sc_ocr_result
wait_result(struct sc_ocr_host *h) {
    uint64_t end=SDL_GetTicks()+3000;
    struct sc_ocr_result r;
    while (!sc_ocr_host_take_result(h,&r)) {
        assert(SDL_GetTicks()<end);
        SDL_Delay(10);
    }
    return r;
}

// Optional manual acceptance with synthetic Gray8 (640x160). No device,
// clipboard, capture or private data: pixels generated solely by a test script.
static void
submit_real(struct sc_ocr_host *h,const char *file,uint64_t n,const char *source,const char *target) {
    uint8_t *pixels=malloc(640*160);
    assert(pixels);
    FILE *f=fopen(file,"rb");
    assert(f&&fread(pixels,1,640*160,f)==640*160&&fgetc(f)==EOF);
    fclose(f);
    assert(sc_ocr_host_submit_languages(h,(struct sc_ocr_identity){1,1,n,n},
                                        pixels,640,160,source,target));
}
static struct sc_ocr_result
wait_real(struct sc_ocr_host *h,uint64_t *elapsed) {
    uint64_t start=SDL_GetTicks();
    struct sc_ocr_result r;
    while (!sc_ocr_host_take_result(h,&r)) {
        assert(SDL_GetTicks()-start<14000);
        SDL_Delay(10);
    }
    *elapsed=SDL_GetTicks()-start;
    return r;
}
static void
real_fixture(const char *worker,const char *image) {
    // Do not run by default; only explicitly configured local optional worker.
    struct sc_ocr_host *h=sc_ocr_host_create(worker);
    assert(h);
    uint8_t *invalid=calloc(1,32);
    assert(invalid);
    assert(!sc_ocr_host_submit_languages(h,(struct sc_ocr_identity){1,1,9,9},invalid,
            8,4,"../en","vi"));
    assert(!sc_ocr_host_submit_languages(h,(struct sc_ocr_identity){1,1,9,9},invalid,
            8,4,"en-US","../vi"));
    free(invalid);
    bool expect_translation=SDL_getenv("SCRCPY_TEST_OCR_EXPECT_TRANSLATION")!=NULL;
    uint64_t elapsed;
    submit_real(h,image,1,"en-US","vi");
    struct sc_ocr_result r=wait_real(h,&elapsed);
    assert(r.status==SC_OCR_OK&&r.original&&strstr(r.original,"HELLO WORLD"));
    if (expect_translation) {
        assert(r.translation_status==SC_OCR_TRANSLATED&&r.translation&&*r.translation);
        assert(strcmp(r.translation,r.original));
        if (strstr(r.original,"42")) assert(strstr(r.translation,"42"));
        printf("Real synthetic OCR+translation %llu ms; status translated\n",(unsigned long long)elapsed);
        // Same source, target, exact OCR text and session: bounded RAM LRU hit.
        char *saved=malloc(strlen(r.translation)+1);assert(saved);strcpy(saved,r.translation);
        sc_ocr_result_destroy(&r);
        submit_real(h,image,2,"en-US","vi");r=wait_real(h,&elapsed);
        assert(r.status==SC_OCR_OK&&r.translation_status==SC_OCR_TRANSLATED
                &&r.translation&&!strcmp(r.translation,saved));
        memset(saved,0,strlen(saved));free(saved);
        printf("Repeated synthetic request %llu ms; identical translation\n",(unsigned long long)elapsed);
    } else {
        assert(r.translation_status==SC_OCR_NO_MODEL&&!r.translation);
        printf("Real synthetic OCR %llu ms; correct no_model fallback\n",(unsigned long long)elapsed);
    }
    sc_ocr_result_destroy(&r);
    // Valid unsupported source must not silently OCR in English.
    submit_real(h,image,3,"qaa-Qaaa-ZZ","vi");r=wait_real(h,&elapsed);
    assert(r.status==SC_OCR_UNAVAILABLE&&!r.original&&!r.translation);
    sc_ocr_result_destroy(&r);
    const char *chinese=SDL_getenv("SCRCPY_TEST_OCR_IMAGE_ZH");
    if (chinese&&*chinese) {
        submit_real(h,chinese,4,"zh-Hans-CN","vi"); r=wait_real(h,&elapsed);
        assert(r.status==SC_OCR_OK&&r.original&&*r.original);
        if (expect_translation) {
            assert(r.translation_status==SC_OCR_TRANSLATED&&r.translation&&*r.translation
                    &&strcmp(r.translation,r.original));
            printf("Real synthetic Chinese OCR+translation %llu ms; status translated\n",
                   (unsigned long long)elapsed);
        } else assert(r.translation_status==SC_OCR_NO_MODEL&&!r.translation);
        sc_ocr_result_destroy(&r);
    }
    sc_ocr_host_cancel(h);
    assert(!sc_ocr_host_take_result(h,&r));
    sc_ocr_host_destroy(h);
}

int
main(void) {
    const char *worker=SDL_getenv("SCRCPY_TEST_OCR_WORKER");
    if (!worker||!*worker) return 77; // optional local worker is not needed for default CI
    assert(SDL_Init(SDL_INIT_EVENTS));
    struct sc_ocr_host *h=sc_ocr_host_create_fixture(worker,"--fixture");
    assert(h);
    submit(h,1);submit(h,2);submit(h,3);
    struct sc_ocr_result r=wait_result(h);
    assert(r.id.request==3&&r.status==SC_OCR_OK);
    assert(r.original&&!strcmp(r.original,"SYNTHETIC OCR fixture"));
    assert(r.translation_status==SC_OCR_NO_MODEL&&!r.translation);
    sc_ocr_result_destroy(&r);
    sc_ocr_host_cancel(h);assert(!sc_ocr_host_take_result(h,&r));
    sc_ocr_host_destroy(h);
    h=sc_ocr_host_create_fixture(worker,"--fixture-malformed");assert(h);
    submit(h,1);r=wait_result(h);
    assert(r.status==SC_OCR_INVALID&&!r.original);sc_ocr_result_destroy(&r);
    sc_ocr_host_destroy(h);
    h=sc_ocr_host_create_fixture(worker,"--fixture-exit");assert(h);
    submit(h,1);r=wait_result(h);
    assert(r.status==SC_OCR_WORKER_EXIT&&!r.original);sc_ocr_result_destroy(&r);
    sc_ocr_host_destroy(h);
    h=sc_ocr_host_create_fixture(worker,"--fixture-timeout");assert(h);
    submit(h,1);r=wait_result(h);
    assert(r.status==SC_OCR_TIMEOUT&&!r.original);sc_ocr_result_destroy(&r);
    submit(h,2);SDL_Delay(50);sc_ocr_host_cancel(h);
    SDL_Delay(40);assert(!sc_ocr_host_take_result(h,&r));
    uint64_t before=SDL_GetTicks();
    sc_ocr_host_destroy(h);assert(SDL_GetTicks()-before<1000);
    const char *image=SDL_getenv("SCRCPY_TEST_OCR_IMAGE");
    if (image&&*image) real_fixture(worker,image);
    SDL_Quit();
    return 0;
}

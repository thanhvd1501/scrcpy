/* Synthetic pixel-privacy fixture. The production presenter is compiled for
 * this test with SC_PRESENTATION_TEST, which observes the SDL render target
 * immediately BEFORE each present; SDL backbuffer contents after present
 * are undefined. No ADB, real device, capture or recorded content is used. */
#include "presentation/presentation.h"

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <SDL3/SDL.h>
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>

static const char audience_title[] = "scrcpy - Presentation audience #";
static const char private_title[] = "scrcpy - Presentation PRIVATE editor #";

static bool
title_matches(const char *title, const char *prefix) {
    size_t n = strlen(prefix);
    if (!title || strncmp(title,prefix,n)) return false;
    const char *pid = title+n, *tail = pid;
    while (*tail >= '0' && *tail <= '9') ++tail;
    const char *suffix = prefix == audience_title
        ? " (share this window only)" : " (do not share)";
    return tail != pid && !strcmp(tail,suffix);
}

enum expectation {
    EXPECT_BLACK,
    EXPECT_MASKED,
};

static enum expectation expected = EXPECT_BLACK;
static unsigned audience_presents, black_presents, masked_presents, pen_presents,
                private_presents, private_secret_presents;

/* Exact RGB red is not required: YUV conversion varies slightly by the
 * renderer and colorspace. The synthetic solid red patch must never appear. */
static bool
is_secret(const uint8_t *rgba) {
    return rgba[0] > 160 && rgba[1] < 128 && rgba[0] > rgba[1] + 50
                         && rgba[0] > rgba[2] + 50;
}

static bool
is_black(const uint8_t *rgba) {
    return !rgba[0] && !rgba[1] && !rgba[2];
}

static bool
is_saturated(const uint8_t *rgba) {
    unsigned hi = rgba[0], lo = rgba[0];
    for (unsigned i = 1; i < 3; ++i) {
        if (rgba[i] > hi) hi = rgba[i];
        if (rgba[i] < lo) lo = rgba[i];
    }
    return hi > lo + 35;
}

static SDL_FRect
fit(float x, float y, float w, float h, float source_w, float source_h) {
    const float scale = fminf(w / source_w, h / source_h);
    const float fw = source_w * scale, fh = source_h * scale;
    return (SDL_FRect) {x + (w - fw) / 2, y + (h - fh) / 2, fw, fh};
}

void sc_presentation_test_before_present(SDL_Window *window, SDL_Renderer *renderer);

void
sc_presentation_test_before_present(SDL_Window *window, SDL_Renderer *renderer) {
    const char *title = SDL_GetWindowTitle(window);
    assert(title);
    const bool is_private = title_matches(title, private_title);
    if (is_private) ++private_presents;
    else { assert(title_matches(title, audience_title)); ++audience_presents; }

    SDL_Surface *raw = SDL_RenderReadPixels(renderer, NULL);
    assert(raw);
    SDL_Surface *pixels = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(raw);
    assert(pixels && pixels->w > 0 && pixels->h > 0);
    assert(SDL_LockSurface(pixels));
    if (is_private) {
        // Prove the source contains the forbidden color before masking: a
        // broken black-only source could otherwise pass a negative pixel test.
        if (pixels->w>16 && pixels->h>122) {
            const SDL_FRect preview=fit(8,112,pixels->w-16,pixels->h-122,96,64);
            const int x=(int)(preview.x+.375f*preview.w);
            const int y=(int)(preview.y+.375f*preview.h);
            if (x>=0 && y>=0 && x<pixels->w && y<pixels->h) {
                const uint8_t *pixel=(const uint8_t *)pixels->pixels + (size_t)y*pixels->pitch + (size_t)x*4;
                if (is_secret(pixel)) ++private_secret_presents;
            }
        }
        SDL_UnlockSurface(pixels);
        SDL_DestroySurface(pixels);
        return;
    }
    bool all_black = true, decoration = false;
    const SDL_FRect content = fit(0, 0, pixels->w, pixels->h, 96, 64);

    for (int y = 0; y < pixels->h; ++y) {
        const uint8_t *line = (const uint8_t *) pixels->pixels
                            + (size_t) y * pixels->pitch;
        for (int x = 0; x < pixels->w; ++x) {
            const uint8_t *p = line + (size_t) x * 4;
            if (!is_black(p)) all_black = false;
            /* Fail closed: no hidden rectangle can appear even on an
             * unexpected intermediate SDL frame during transitions. */
            if (is_secret(p)) {
                fprintf(stderr,"Forbidden red at audience present %u (%d,%d): RGB %u,%u,%u\n",
                        audience_presents,x,y,p[0],p[1],p[2]);
                assert(!is_secret(p));
            }
            if (expected == EXPECT_BLACK) assert(is_black(p));
            if (expected == EXPECT_MASKED) {
                const float nx = (x + .5f - content.x) / content.w;
                const float ny = (y + .5f - content.y) / content.h;
                /* Across ALL pixels inside the original sensitive patch
                 * (including the edges and where the pen crosses it). */
                if (nx >= .25f && nx <= .50f && ny >= .25f && ny <= .50f)
                    assert(is_black(p));
                if (nx < -.01f || nx > 1.01f || ny < -.01f || ny > 1.01f)
                    assert(is_black(p)); // letterbox
                if (is_saturated(p)) decoration = true;
            }
        }
    }
    if (!all_black) {
        const int x=(int)(content.x+.75f*content.w), y=(int)(content.y+.10f*content.h);
        const uint8_t *safe=(const uint8_t *)pixels->pixels + (size_t)y*pixels->pitch + (size_t)x*4;
        // Outside the mask and all fixture annotations: the real neutral
        // source remains visible, not merely a local marker on a black view.
        assert(safe[0]>30 && safe[1]>30 && safe[2]>30 && !is_saturated(safe));
    }
    SDL_UnlockSurface(pixels);
    SDL_DestroySurface(pixels);
    if (all_black) ++black_presents;
    else {
        assert(expected == EXPECT_MASKED);
        ++masked_presents;
        if (decoration) ++pen_presents;
    }
}

static SDL_Window *
window_with_title(const char *title) {
    int count;
    SDL_Window **windows = SDL_GetWindows(&count);
    assert(windows);
    SDL_Window *found = NULL;
    for (int i = 0; i < count; ++i) {
        if (title_matches(SDL_GetWindowTitle(windows[i]), title)) {
            assert(!found);
            found = windows[i];
        }
    }
    SDL_free(windows);
    return found;
}

static AVFrame *
synthetic_frame(int w, int h) {
    AVFrame *f = av_frame_alloc();
    assert(f);
    f->format = AV_PIX_FMT_YUV420P;
    f->width = w;
    f->height = h;
    f->color_range = AVCOL_RANGE_MPEG;
    f->colorspace = AVCOL_SPC_BT709;
    assert(av_frame_get_buffer(f, 32) == 0);
    /* Neutral background; a red secret at normalized [1/4,1/2] on each
     * axis. All dimensions are divisible by eight for 4:2:0 chroma. */
    for (int y = 0; y < h; ++y) {
        uint8_t *row = f->data[0] + y * f->linesize[0];
        memset(row, 118, w);
        if (y >= h / 4 && y < h / 2) memset(row + w / 4, 81, w / 4);
    }
    for (int c = 1; c <= 2; ++c) {
        for (int y = 0; y < h / 2; ++y) {
            uint8_t *row = f->data[c] + y * f->linesize[c];
            memset(row, 128, w / 2);
            if (y >= h / 8 && y < h / 4)
                memset(row + w / 8, c == 1 ? 90 : 240, w / 8);
        }
    }
    return f;
}

static void
key(struct sc_presentation *p, SDL_Window *window, SDL_Keycode code) {
    SDL_Event ev = {0};
    ev.type = SDL_EVENT_KEY_DOWN;
    ev.key.windowID = SDL_GetWindowID(window);
    ev.key.key = code;
    ev.key.down = true;
    assert(sc_presentation_handle_event(p, &ev));
}

static void
mouse_point(SDL_Window *window, float nx, float ny, float *x, float *y) {
    int ww, wh, dw, dh;
    assert(SDL_GetWindowSize(window, &ww, &wh));
    SDL_Renderer *renderer = SDL_GetRenderer(window);
    assert(renderer);
    assert(SDL_GetRenderOutputSize(renderer, &dw, &dh));
    /* Private editor: 8 drawable-pixel side margins, 112 header, 10 footer.
     * Fit normalized media coordinates through the actual DPI scale. */
    SDL_FRect content = fit(8, 112, dw - 16, dh - 122, 96, 64);
    *x = (content.x + nx * content.w) * ww / dw;
    *y = (content.y + ny * content.h) * wh / dh;
}

static void
drag(struct sc_presentation *p, SDL_Window *editor,
     float nx0, float ny0, float nx1, float ny1) {
    float x0, y0, x1, y1;
    mouse_point(editor, nx0, ny0, &x0, &y0);
    mouse_point(editor, nx1, ny1, &x1, &y1);
    const SDL_WindowID id = SDL_GetWindowID(editor);
    SDL_Event ev = {0};
    ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    ev.button.windowID = id;
    ev.button.button = SDL_BUTTON_LEFT;
    ev.button.down = true;
    ev.button.x = x0; ev.button.y = y0;
    assert(sc_presentation_handle_event(p, &ev));

    memset(&ev, 0, sizeof(ev));
    ev.type = SDL_EVENT_MOUSE_MOTION;
    ev.motion.windowID = id;
    ev.motion.state = SDL_BUTTON_LMASK;
    ev.motion.x = (x0 + x1) / 2; ev.motion.y = (y0 + y1) / 2;
    assert(sc_presentation_handle_event(p, &ev));
    ev.motion.x = x1; ev.motion.y = y1;
    assert(sc_presentation_handle_event(p, &ev));

    memset(&ev, 0, sizeof(ev));
    ev.type = SDL_EVENT_MOUSE_BUTTON_UP;
    ev.button.windowID = id;
    ev.button.button = SDL_BUTTON_LEFT;
    ev.button.x = x1; ev.button.y = y1;
    assert(sc_presentation_handle_event(p, &ev));
}

static void
make_mask(struct sc_presentation *p, SDL_Window *editor) {
    key(p, editor, SDLK_M);
    drag(p, editor, .20f, .20f, .55f, .55f);
}

static void
live_masked(struct sc_presentation *p, SDL_Window *editor,
            const AVFrame *f, uint32_t epoch) {
    const unsigned before = masked_presents;
    expected = EXPECT_MASKED;
    key(p, editor, SDLK_RETURN);
    sc_presentation_submit(p, f, 0, epoch);
    assert(masked_presents > before);
}

static void
assert_blacked(struct sc_presentation *p, SDL_Window *editor,
              SDL_Keycode code) {
    expected = EXPECT_BLACK;
    const unsigned before = black_presents;
    key(p, editor, code);
    /* No new video is submitted before blackout must be presented. */
    assert(black_presents > before);
}

static void
run_fixture(SDL_Window *control) {
    const SDL_WindowID control_id = SDL_GetWindowID(control);
    expected = EXPECT_BLACK;
    unsigned before = black_presents;
    struct sc_presentation *p = sc_presentation_open(0, control);
    assert(p && !sc_presentation_is_closed(p));
    SDL_Window *audience = window_with_title(audience_title);
    SDL_Window *editor = window_with_title(private_title);
    assert(audience && editor && audience != editor && editor != control);
    assert(black_presents > before);
    AVFrame *frame = synthetic_frame(96, 64);

    before = masked_presents;
    sc_presentation_submit(p, frame, 0, 1);
    assert(masked_presents == before);
    assert(private_presents > 0 && private_secret_presents > 0);
    make_mask(p, editor);
    live_masked(p, editor, frame, 1);

    // Presentation events are isolated; even audience clicks cannot be input
    // to the device. A normal control-window click is NOT consumed.
    SDL_Event click = {0};
    click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    click.button.button = SDL_BUTTON_LEFT;
    click.button.down = true;
    click.button.windowID = SDL_GetWindowID(audience);
    assert(sc_presentation_handle_event(p, &click));
    click.button.windowID = control_id;
    assert(!sc_presentation_handle_event(p, &click));

    // Pen stroke deliberately intersects the masked secret. The final mask
    // layer must win and unmasked portions of the stroke must be visible.
    const unsigned pen_before = pen_presents;
    key(p, editor, SDLK_P);
    drag(p, editor, .10f, .375f, .80f, .375f);
    sc_presentation_submit(p, frame, 0, 1);
    if (pen_presents == pen_before) live_masked(p, editor, frame, 1);
    assert(pen_presents > pen_before);
    expected = EXPECT_BLACK;
    key(p, editor, SDLK_U);
    sc_presentation_submit(p, frame, 0, 1);
    const unsigned undo_before = pen_presents;
    live_masked(p, editor, frame, 1);
    assert(pen_presents == undo_before); // whole pen stroke undone, mask retained

    const unsigned arrow_before = pen_presents;
    key(p, editor, SDLK_A);
    drag(p, editor, .12f, .40f, .83f, .40f);
    live_masked(p, editor, frame, 1);
    assert(pen_presents > arrow_before);
    expected = EXPECT_BLACK;
    key(p, editor, SDLK_C); // clear all marks and masks MUST first black
    sc_presentation_submit(p, frame, 0, 1);
    make_mask(p, editor);
    const unsigned clear_before = pen_presents;
    live_masked(p, editor, frame, 1);
    assert(pen_presents == clear_before);

    // Actual controller click uses same local monotonic annotation path.
    const unsigned click_before = pen_presents;
    sc_presentation_click(p, .80, .75);
    assert(pen_presents > click_before);
    const unsigned expiry_before = masked_presents, mark_before = pen_presents;
    // On a paused source the real SDL timer still triggers redraw and removes
    // the click halo. This deliberately pumps only user events: the mock is
    // not moving/resizing windows; all window transitions are tested below.
    SDL_Delay(550);
    SDL_Event timer;
    while (SDL_PollEvent(&timer)) {
        if (timer.type >= SDL_EVENT_USER)
            sc_presentation_handle_event(p, &timer);
    }
    assert(masked_presents > expiry_before && pen_presents == mark_before);

    assert_blacked(p, editor, SDLK_SPACE);
    sc_presentation_submit(p, frame, 0, 1);
    live_masked(p, editor, frame, 1);
    assert_blacked(p, editor, SDLK_F12);
    sc_presentation_submit(p, frame, 0, 1);
    live_masked(p, editor, frame, 1);

    // Same dimensions/orientation but a new generation: never auto-live.
    expected = EXPECT_BLACK;
    before = black_presents;
    sc_presentation_submit(p, frame, 0, 2);
    assert(black_presents > before);
    sc_presentation_submit(p, frame, 0, 2);
    make_mask(p, editor);
    live_masked(p, editor, frame, 2);

    // Editing a mask in live mode MUST immediately blackout, before any
    // new video. Even an edit intended to expand the guard requires review.
    key(p, editor, SDLK_M); // mode selection alone need not black out
    expected = EXPECT_BLACK;
    before = black_presents;
    drag(p, editor, .20f, .20f, .55f, .55f);
    assert(black_presents > before);
    sc_presentation_submit(p, frame, 0, 2);
    live_masked(p, editor, frame, 2);

    // Orientation change and invalid orientation must fail closed.
    expected = EXPECT_BLACK;
    before = black_presents;
    sc_presentation_submit(p, frame, 1, 2);
    assert(black_presents > before);
    sc_presentation_submit(p, frame, 1, 2);
    // Invalid geometry (we are already black) cannot introduce a live image.
    const unsigned masked_before = masked_presents;
    sc_presentation_submit(p, frame, 8, 2);
    assert(masked_presents == masked_before);

    // Recover ONLY via new geometry and explicit acknowledgement.
    assert(!sc_presentation_is_closed(p));
    sc_presentation_submit(p, frame, 0, 2);
    make_mask(p, editor);
    live_masked(p, editor, frame, 2);
    expected = EXPECT_BLACK;
    AVFrame *resized = synthetic_frame(128, 64);
    before = black_presents;
    sc_presentation_submit(p, resized, 0, 2);
    assert(black_presents > before);
    sc_presentation_submit(p, resized, 0, 2);
    av_frame_free(&resized);

    // SDL reset must black the actual audience before creating a new
    // texture. Reset does not mean the current mask remains valid.
    sc_presentation_submit(p, frame, 0, 2);
    make_mask(p, editor);
    live_masked(p, editor, frame, 2);
    expected = EXPECT_BLACK;
    before = black_presents;
    SDL_Event reset = {0};
    reset.type = SDL_EVENT_RENDER_DEVICE_RESET;
    reset.render.windowID = SDL_GetWindowID(audience);
    assert(sc_presentation_handle_event(p, &reset));
    assert(black_presents > before);
    assert(!sc_presentation_is_closed(p));
    sc_presentation_submit(p, frame, 0, 2);
    make_mask(p, editor);
    live_masked(p, editor, frame, 2);

    // A display/scale event while live must black immediately even when
    // the software fixture has only one display and the scale remains 1.
    expected = EXPECT_BLACK;
    before = black_presents;
    SDL_Event display = {0};
    display.type = SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED;
    display.window.windowID = SDL_GetWindowID(audience);
    assert(sc_presentation_handle_event(p, &display));
    assert(black_presents > before);
    sc_presentation_submit(p, frame, 0, 2);
    // Existing source geometry is unchanged; re-mask (if retained this only
    // duplicates the same opaque area), then confirm deliberately.
    make_mask(p, editor);
    live_masked(p, editor, frame, 2);

    expected = EXPECT_BLACK;
    before = black_presents;
    sc_presentation_submit(p, NULL, 0, 2);
    assert(black_presents > before);
    sc_presentation_submit(p, frame, 0, 2);
    make_mask(p, editor);
    live_masked(p, editor, frame, 2);

    // Explicit invalidation is the disconnect/decoder-reset barrier.
    expected = EXPECT_BLACK;
    before = black_presents;
    sc_presentation_invalidate(p);
    assert(black_presents > before);
    sc_presentation_submit(p, frame, 0, 2);

    // Closing audience never closes the controller/main native session.
    SDL_Event close = {0};
    close.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    close.window.windowID = SDL_GetWindowID(audience);
    assert(sc_presentation_handle_event(p, &close));
    assert(sc_presentation_is_closed(p));
    sc_presentation_close(p);
    assert(SDL_GetWindowFromID(control_id) == control);
    assert(!window_with_title(audience_title));
    assert(!window_with_title(private_title));
    av_frame_free(&frame);
}

int
main(void) {
    assert(SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "software", SDL_HINT_OVERRIDE));
    assert(SDL_Init(SDL_INIT_VIDEO));
    SDL_Window *control = SDL_CreateWindow("fake-private-controller", 320, 240,
                                           SDL_WINDOW_HIDDEN);
    assert(control);
    run_fixture(control);
    /* Fresh presenter must not restore prior live state or mask history. */
    expected = EXPECT_BLACK;
    AVFrame *f = synthetic_frame(96, 64);
    for (uint32_t i = 0; i < 19; ++i) { // 20 opens total, including run_fixture
        struct sc_presentation *p = sc_presentation_open(0, control);
        assert(p && !sc_presentation_is_closed(p));
        sc_presentation_submit(p, f, 0, 3 + i);
        sc_presentation_blackout(p);
        sc_presentation_close(p);
        assert(!window_with_title(audience_title));
        assert(!window_with_title(private_title));
        assert(SDL_GetWindowFromID(SDL_GetWindowID(control)) == control);
    }
    av_frame_free(&f);
    SDL_DestroyWindow(control);
    SDL_Quit();
    printf("Presentation renderer checked %u frames (%u black, %u masked, %u annotated).\n",
           audience_presents, black_presents, masked_presents, pen_presents);
    assert(black_presents && masked_presents && pen_presents);
    return 0;
}

#ifndef SC_OCR_RESULT_WINDOW_H
#define SC_OCR_RESULT_WINDOW_H

#include <stdbool.h>

struct sc_ocr_result_window;

enum sc_ocr_result_action {
    SC_OCR_RESULT_RETRY,
    SC_OCR_RESULT_CLEAR,
    SC_OCR_RESULT_CLOSE,
    SC_OCR_RESULT_LANGUAGES_CHANGED,
    SC_OCR_RESULT_SELECT,
};

typedef void (*sc_ocr_result_action_fn)(void *userdata,
                                       enum sc_ocr_result_action action);

// SDL/UI thread only. The Windows private window starts hidden. The action
// callback runs on that same thread inside its native message procedure; defer
// any destruction until after returning. On non-Windows, create returns NULL.
struct sc_ocr_result_window *
sc_ocr_result_window_create(sc_ocr_result_action_fn action, void *userdata);

void sc_ocr_result_window_destroy(struct sc_ocr_result_window *window);

// UTF-8, copied into private UI only. NULL/empty original permits status-only
// use; NULL/empty translation never enables the translation copy button.
// No automatic clipboard operations, network, persistence or logging.
bool sc_ocr_result_window_show(struct sc_ocr_result_window *window,
                               const char *original_utf8,
                               const char *translation_utf8,
                               const char *status_utf8);

// Both remove previous text/selection/undo; hide also hides the entire window.
// These programmatic privacy operations do NOT emit CLEAR/CLOSE callbacks.
void sc_ocr_result_window_clear(struct sc_ocr_result_window *window);
void sc_ocr_result_window_hide(struct sc_ocr_result_window *window);

// Manual selection, not detection. Borrowed bounded ASCII tags remain valid
// until the next UI edit or destroy; host must copy them when submitting.
// NULL window means the default en-US -> vi. False means an invalid edit.
bool sc_ocr_result_window_languages(const struct sc_ocr_result_window *window,
                                    const char **source_tag, const char **target_code);

#endif

#include "result_window.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>

#define MAX_UTF8_BYTES 65536
#define CLASS_NAME L"ScrcpyPrivateOcrResult"

enum child_id {
    ID_STATUS = 2001,
    ID_ORIGINAL_LABEL,
    ID_ORIGINAL,
    ID_TRANSLATION_LABEL,
    ID_TRANSLATION,
    ID_COPY_ORIGINAL,
    ID_COPY_TRANSLATION,
    ID_CLEAR,
    ID_RETRY,
    ID_CLOSE,
    ID_NOTICE,
    ID_SOURCE_LABEL,
    ID_SOURCE,
    ID_TARGET_LABEL,
    ID_TARGET,
    ID_SELECT_REGION,
    ID_LANGUAGE_NOTICE,
    ID_CHILD_END
};

// Manual WinRT OCR tag entry; this is a convenience list, not a statement
// of the packs installed on the current Windows machine.
static const wchar_t *const source_examples[] = {
    L"en-US", L"en-GB", L"vi-VN", L"zh-Hans-CN", L"zh-Hant-TW", L"ja-JP",
    L"ko-KR", L"fr-FR", L"de-DE", L"es-ES", L"pt-BR", L"it-IT", L"ru-RU",
    L"ar-SA", L"th-TH", L"id-ID", L"ms-MY", L"hi-IN", L"nl-NL", L"tr-TR",
    L"uk-UA", L"pl-PL", L"cs-CZ", L"sv-SE", L"da-DK", L"fi-FI", L"he-IL",
    L"ro-RO", L"hu-HU", L"el-GR", L"nb-NO", L"sr-Latn-RS"
};

struct target_language { const char *code; const wchar_t *label; };
// M2M100's 100 exact language codes. A fixed selection cannot inject
// arbitrary command/file/model names or mistake an unsupported code as valid.
static const struct target_language targets[] = {
    {"vi",L"vi — Tiếng Việt"}, {"en",L"en — Tiếng Anh"},
    {"zh",L"zh — Tiếng Trung"}, {"ja",L"ja — Tiếng Nhật"},
    {"ko",L"ko — Tiếng Hàn"}, {"fr",L"fr — Tiếng Pháp"},
    {"de",L"de — Tiếng Đức"}, {"es",L"es — Tiếng Tây Ban Nha"},
    {"pt",L"pt — Tiếng Bồ Đào Nha"}, {"it",L"it — Tiếng Ý"},
    {"ru",L"ru — Tiếng Nga"}, {"th",L"th — Tiếng Thái"},
    {"id",L"id — Tiếng Indonesia"}, {"ar",L"ar — Tiếng Ả Rập"},
    {"hi",L"hi — Tiếng Hindi"}, {"ms",L"ms — Tiếng Mã Lai"},
    {"af",L"af — Afrikaans"}, {"am",L"am — Amharic"},
    {"ast",L"ast — Asturias"}, {"az",L"az — Azerbaijan"},
    {"ba",L"ba — Bashkir"}, {"be",L"be — Belarus"},
    {"bg",L"bg — Bulgaria"}, {"bn",L"bn — Bengal"},
    {"br",L"br — Breton"}, {"bs",L"bs — Bosnia"},
    {"ca",L"ca — Catalan"}, {"ceb",L"ceb — Cebuano"},
    {"cs",L"cs — Séc"}, {"cy",L"cy — Wales"},
    {"da",L"da — Đan Mạch"}, {"el",L"el — Hy Lạp"},
    {"et",L"et — Estonia"}, {"fa",L"fa — Ba Tư"},
    {"ff",L"ff — Fulah"}, {"fi",L"fi — Phần Lan"},
    {"fy",L"fy — Frisia"}, {"ga",L"ga — Ireland"},
    {"gd",L"gd — Gaelic Scotland"}, {"gl",L"gl — Galicia"},
    {"gu",L"gu — Gujarati"}, {"ha",L"ha — Hausa"},
    {"he",L"he — Hebrew"}, {"hr",L"hr — Croatia"},
    {"ht",L"ht — Creole Haiti"}, {"hu",L"hu — Hungary"},
    {"hy",L"hy — Armenia"}, {"ig",L"ig — Igbo"},
    {"ilo",L"ilo — Ilocano"}, {"is",L"is — Iceland"},
    {"jv",L"jv — Java"}, {"ka",L"ka — Georgia"},
    {"kk",L"kk — Kazakhstan"}, {"km",L"km — Khmer"},
    {"kn",L"kn — Kannada"}, {"lb",L"lb — Luxembourg"},
    {"lg",L"lg — Ganda"}, {"ln",L"ln — Lingala"},
    {"lo",L"lo — Tiếng Lào"}, {"lt",L"lt — Litva"},
    {"lv",L"lv — Latvia"}, {"mg",L"mg — Malagasy"},
    {"mk",L"mk — Macedonia"}, {"ml",L"ml — Malayalam"},
    {"mn",L"mn — Mông Cổ"}, {"mr",L"mr — Marathi"},
    {"my",L"my — Myanmar"}, {"ne",L"ne — Nepal"},
    {"nl",L"nl — Hà Lan"}, {"no",L"no — Na Uy"},
    {"ns",L"ns — Sotho Bắc"}, {"oc",L"oc — Occitan"},
    {"or",L"or — Odia"}, {"pa",L"pa — Punjab"},
    {"pl",L"pl — Ba Lan"}, {"ps",L"ps — Pashto"},
    {"ro",L"ro — Romania"}, {"sd",L"sd — Sindhi"},
    {"si",L"si — Sinhala"}, {"sk",L"sk — Slovakia"},
    {"sl",L"sl — Slovenia"}, {"so",L"so — Somali"},
    {"sq",L"sq — Albania"}, {"sr",L"sr — Serbia"},
    {"ss",L"ss — Swati"}, {"su",L"su — Sunda"},
    {"sv",L"sv — Thụy Điển"}, {"sw",L"sw — Swahili"},
    {"ta",L"ta — Tamil"}, {"tl",L"tl — Tagalog"},
    {"tn",L"tn — Tswana"}, {"tr",L"tr — Thổ Nhĩ Kỳ"},
    {"uk",L"uk — Ukraine"}, {"ur",L"ur — Urdu"},
    {"uz",L"uz — Uzbekistan"}, {"wo",L"wo — Wolof"},
    {"xh",L"xh — Xhosa"}, {"yi",L"yi — Yiddish"},
    {"yo",L"yo — Yoruba"}, {"zu",L"zu — Zulu"}
};

struct child {
    HWND hwnd;
    WNDPROC previous_proc;
};

struct sc_ocr_result_window {
    HWND hwnd;
    struct child child[ID_CHILD_END - ID_STATUS];
    HFONT font;
    UINT dpi;
    wchar_t *original, *translation;
    size_t original_capacity, translation_capacity;
    sc_ocr_result_action_fn action;
    void *userdata;
    char source_tag[64];
    const char *target_code;
    bool languages_valid, languages_ready;
};

static HWND
child(const struct sc_ocr_result_window *w, enum child_id id) {
    return w->child[id - ID_STATUS].hwnd;
}

static void
secure_free(wchar_t **ptr, size_t *capacity) {
    if (*ptr) {
        SecureZeroMemory(*ptr, *capacity * sizeof(wchar_t));
        free(*ptr);
    }
    *ptr = NULL;
    *capacity = 0;
}

// Strict UTF-8; maintain line boundaries in a Win32 multiline EDIT (CRLF).
// Reject excessive/invalid input instead of showing guessed text.
static bool
to_utf16(const char *utf8, wchar_t **out, size_t *capacity) {
    *out = NULL;
    *capacity = 0;
    if (!utf8 || !*utf8) return true;
    size_t bytes = 0;
    while (bytes <= MAX_UTF8_BYTES && utf8[bytes]) ++bytes;
    if (bytes > MAX_UTF8_BYTES) return false;
    int chars = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8,
                                    (int) bytes, NULL, 0);
    if (chars <= 0) return false;
    size_t original_capacity = (size_t) chars + 1;
    wchar_t *text = calloc(original_capacity, sizeof(*text));
    if (!text) return false;
    int written = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8,
                                      (int) bytes, text, chars);
    if (written != chars) {
        secure_free(&text, &original_capacity);
        return false;
    }
    size_t expanded_capacity = (size_t) chars * 2 + 1;
    wchar_t *expanded = calloc(expanded_capacity, sizeof(*expanded));
    if (!expanded) {
        secure_free(&text, &original_capacity);
        return false;
    }
    size_t n = 0;
    for (int i = 0; i < chars; ++i) {
        wchar_t c = text[i];
        if (c == L'\r' || c == L'\n') {
            if (c == L'\r' && i + 1 < chars && text[i + 1] == L'\n') ++i;
            expanded[n++] = L'\r';
            expanded[n++] = L'\n';
        } else {
            expanded[n++] = c;
        }
    }
    secure_free(&text, &original_capacity);
    *out = expanded;
    *capacity = expanded_capacity;
    return true;
}

static void
status(struct sc_ocr_result_window *w, const wchar_t *text) {
    if (child(w, ID_STATUS)) SetWindowTextW(child(w, ID_STATUS), text);
}

static bool
clear_edit(HWND edit) {
    if (!edit) return true;
    bool cleared = SetWindowTextW(edit, L"") != 0;
    SendMessageW(edit, EM_SETSEL, 0, 0);
    SendMessageW(edit, EM_EMPTYUNDOBUFFER, 0, 0);
    SendMessageW(edit, EM_SCROLLCARET, 0, 0);
    return cleared && GetWindowTextLengthW(edit) == 0;
}

bool
sc_ocr_result_window_languages(const struct sc_ocr_result_window *w,
                                const char **source_tag, const char **target_code) {
    if (!source_tag || !target_code) return false;
    *source_tag = *target_code = NULL;
    if (!w) {
        *source_tag = "en-US";
        *target_code = "vi";
        return true;
    }
    if (!w->languages_valid) return false;
    *source_tag = w->source_tag;
    *target_code = w->target_code;
    return true;
}

static bool
letter(wchar_t c) {
    return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z');
}

static bool
source_tag_valid(const wchar_t *input, char output[64]) {
    size_t n = wcslen(input);
    if (n < 2 || n >= 64) return false;
    unsigned part = 0, subtag = 0;
    for (size_t i = 0; i < n; ++i) {
        wchar_t c = input[i];
        if (c == L'-') {
            if ((!part && (subtag < 2 || subtag > 3))
                    || (part && (subtag < 1 || subtag > 8))) return false;
            ++part;
            subtag = 0;
        } else {
            if (!letter(c) && (!part || c < L'0' || c > L'9')) return false;
            ++subtag;
        }
        output[i] = (char)c;
    }
    if ((!part && (subtag < 2 || subtag > 3))
            || (part && (subtag < 1 || subtag > 8))) return false;
    output[n] = '\0';
    return true;
}

static bool
populate_sources(struct sc_ocr_result_window *w) {
    HWND source = child(w, ID_SOURCE);
    wchar_t installed[2049];
    DWORD length = GetEnvironmentVariableW(L"SCRCPY_OCR_LANGUAGES",
                     installed, (DWORD)(sizeof(installed)/sizeof(installed[0])));
    bool have_installed = false;
    if (length > 0 && length < sizeof(installed)/sizeof(installed[0])) {
        // Only the launcher-provided, bounded ASCII tags are consumed. Skip
        // invalid entries and duplicates without interpreting any as commands.
        wchar_t *token = installed;
        while (token) {
            wchar_t *end = wcschr(token, L';');
            if (end) *end = L'\0';
            char ascii[64];
            if (source_tag_valid(token, ascii)
                    && SendMessageW(source, CB_FINDSTRINGEXACT, (WPARAM)-1,
                                    (LPARAM) token) == CB_ERR) {
                LRESULT index = SendMessageW(source, CB_ADDSTRING, 0, (LPARAM) token);
                if (index == CB_ERR || index == CB_ERRSPACE) return false;
                have_installed = true;
            }
            token = end ? end + 1 : NULL;
        }
    }
    SecureZeroMemory(installed, sizeof(installed));
    if (!have_installed) {
        for (size_t i = 0; i < sizeof(source_examples)/sizeof(source_examples[0]); ++i) {
            LRESULT result = SendMessageW(source, CB_ADDSTRING, 0, (LPARAM) source_examples[i]);
            if (result == CB_ERR || result == CB_ERRSPACE) return false;
        }
    }
    SetWindowTextW(child(w, ID_LANGUAGE_NOTICE), have_installed
        ? L"Danh sách gói OCR đã cài khi khởi động; chọn tay, không tự nhận diện ngôn ngữ."
        : L"Mã nguồn là ví dụ, không phải gói đã cài; OCR Windows không tự nhận diện ngôn ngữ.");
    LRESULT preferred = SendMessageW(source, CB_FINDSTRINGEXACT, (WPARAM)-1,
                                     (LPARAM) L"en-US");
    if (preferred == CB_ERR) preferred = 0;
    return SendMessageW(source, CB_SETCURSEL, (WPARAM)preferred, 0) != CB_ERR;
}

void
sc_ocr_result_window_clear(struct sc_ocr_result_window *w) {
    if (!w) return;
    bool original_cleared = clear_edit(child(w, ID_ORIGINAL));
    bool translation_cleared = clear_edit(child(w, ID_TRANSLATION));
    secure_free(&w->original, &w->original_capacity);
    secure_free(&w->translation, &w->translation_capacity);
    if (child(w, ID_COPY_ORIGINAL)) EnableWindow(child(w, ID_COPY_ORIGINAL), FALSE);
    if (child(w, ID_COPY_TRANSLATION)) EnableWindow(child(w, ID_COPY_TRANSLATION), FALSE);
    status(w, L"Đã xóa kết quả OCR.");
    if ((!original_cleared || !translation_cleared) && w->hwnd) {
        // Never leave a previous result visible after a failed clear.
        ShowWindow(w->hwnd, SW_HIDE);
    }
}

void
sc_ocr_result_window_hide(struct sc_ocr_result_window *w) {
    if (!w) return;
    sc_ocr_result_window_clear(w);
    if (w->hwnd) ShowWindow(w->hwnd, SW_HIDE);
}

static int
px(const struct sc_ocr_result_window *w, int value) {
    return MulDiv(value, (int) (w->dpi ? w->dpi : 96), 96);
}

static UINT
dpi_for_window(HWND hwnd) {
    HDC dc = GetDC(hwnd);
    if (!dc) return 96;
    int dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(hwnd, dc);
    return dpi > 0 ? (UINT) dpi : 96;
}

static void
set_fonts(struct sc_ocr_result_window *w) {
    HFONT font = CreateFontW(-MulDiv(10, (int) w->dpi, 72), 0, 0, 0,
                            FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                            L"Segoe UI");
    if (!font) return; // Default Windows control font remains usable.
    for (unsigned i = 0; i < ID_CHILD_END - ID_STATUS; ++i) {
        if (w->child[i].hwnd) SendMessageW(w->child[i].hwnd, WM_SETFONT, (WPARAM) font, TRUE);
    }
    if (w->font) DeleteObject(w->font);
    w->font = font;
}

static void
position(HWND hwnd, int x, int y, int width, int height) {
    if (hwnd) MoveWindow(hwnd, x, y, width > 0 ? width : 1,
                        height > 0 ? height : 1, TRUE);
}

static void
layout(struct sc_ocr_result_window *w) {
    RECT rect;
    if (!w->hwnd || !GetClientRect(w->hwnd, &rect)) return;
    int margin = px(w, 16), gap = px(w, 9), label_height = px(w, 22);
    int status_height = px(w, 42), notice_height = px(w, 38);
    int button_height = px(w, 32), language_notice_height = px(w, 22);
    int full = rect.right - rect.left - 2*margin;
    int height = rect.bottom - rect.top;
    int button_width = (full - 4*gap) / 5;
    if (full < 1) full = 1;
    int editor_height = (height - 2*margin - status_height - notice_height
                         - 2*button_height - 3*label_height
                         - language_notice_height - 8*gap) / 2;
    if (editor_height < 1) editor_height = 1;
    int y = margin;
    int select_width = px(w, 112);
    int language_width = (full - select_width - 2*gap) / 2;
    int target_x = margin + language_width + gap;
    int select_x = target_x + language_width + gap;
    position(child(w, ID_SOURCE_LABEL), margin, y, language_width, label_height);
    position(child(w, ID_TARGET_LABEL), target_x, y, language_width, label_height);
    y += label_height;
    // For a Win32 combo the window height includes its popup list.
    position(child(w, ID_SOURCE), margin, y, language_width, px(w, 260));
    position(child(w, ID_TARGET), target_x, y, language_width, px(w, 280));
    position(child(w, ID_SELECT_REGION), select_x, y, select_width, button_height);
    y += button_height + gap;
    position(child(w, ID_LANGUAGE_NOTICE), margin, y, full, language_notice_height);
    y += language_notice_height + gap;
    position(child(w, ID_STATUS), margin, y, full, status_height);
    y += status_height + gap;
    position(child(w, ID_ORIGINAL_LABEL), margin, y, full, label_height);
    y += label_height;
    position(child(w, ID_ORIGINAL), margin, y, full, editor_height);
    y += editor_height + gap;
    position(child(w, ID_TRANSLATION_LABEL), margin, y, full, label_height);
    y += label_height;
    position(child(w, ID_TRANSLATION), margin, y, full, editor_height);
    y += editor_height + gap;
    const enum child_id ids[] = {ID_COPY_ORIGINAL, ID_COPY_TRANSLATION,
                                 ID_CLEAR, ID_RETRY, ID_CLOSE};
    for (unsigned i = 0; i < sizeof(ids)/sizeof(ids[0]); ++i) {
        position(child(w, ids[i]), margin + (int)i*(button_width+gap), y,
                 button_width, button_height);
    }
    y += button_height + gap;
    position(child(w, ID_NOTICE), margin, y, full, notice_height);
}

static void
notify(struct sc_ocr_result_window *w, enum sc_ocr_result_action action) {
    if (w && w->action) w->action(w->userdata, action);
}

static void
update_languages(struct sc_ocr_result_window *w, bool selection_change, bool emit) {
    if (!w->languages_ready) return;
    wchar_t text[64];
    char tag[64] = {0};
    HWND source = child(w, ID_SOURCE), target = child(w, ID_TARGET);
    LRESULT selected = SendMessageW(source, CB_GETCURSEL, 0, 0);
    // During CBN_SELCHANGE, the edit portion might not yet reflect the list
    // selection; query the actual installed/examples model item (bounded).
    if (selection_change && selected != CB_ERR && selected >= 0) {
        LRESULT chars = SendMessageW(source, CB_GETLBTEXTLEN, (WPARAM)selected, 0);
        if (chars <= 0 || chars >= (LRESULT)(sizeof(text)/sizeof(text[0]))
                || SendMessageW(source, CB_GETLBTEXT, (WPARAM)selected, (LPARAM)text) == CB_ERR) {
            text[0] = L'\0';
        }
    } else {
        int length = GetWindowTextLengthW(source);
        if (length >= (int) (sizeof(text)/sizeof(text[0]))) length = 0;
        if (length <= 0 || !GetWindowTextW(source, text, (int) (sizeof(text)/sizeof(text[0])))) {
            text[0] = L'\0';
        }
    }
    LRESULT index = SendMessageW(target, CB_GETCURSEL, 0, 0);
    const char *target_code = index != CB_ERR && index >= 0
            && (size_t)index < sizeof(targets)/sizeof(targets[0]) ? targets[index].code : NULL;
    bool valid = target_code && source_tag_valid(text, tag);
    bool changed = valid != w->languages_valid
        || (valid && (strcmp(tag, w->source_tag) || !w->target_code
                         || strcmp(target_code, w->target_code)));
    w->languages_valid = valid;
    w->target_code = valid ? target_code : NULL;
    if (valid) memcpy(w->source_tag, tag, sizeof(tag));
    else memset(w->source_tag, 0, sizeof(w->source_tag));
    EnableWindow(child(w, ID_RETRY), valid && w->action != NULL);
    EnableWindow(child(w, ID_SELECT_REGION), valid && w->action != NULL);
    if (emit && changed) {
        sc_ocr_result_window_clear(w);
        status(w, valid
            ? L"Đã đổi ngôn ngữ. Bấm Chọn vùng hoặc Thử lại để xử lý; không tự nhận dạng."
            : L"Mã nguồn không hợp lệ. Nhập mã Windows, ví dụ en-US, vi-VN, zh-Hans-CN.");
        notify(w, SC_OCR_RESULT_LANGUAGES_CHANGED);
    }
}

static void
user_close(struct sc_ocr_result_window *w) {
    sc_ocr_result_window_hide(w);
    notify(w, SC_OCR_RESULT_CLOSE);
}

static bool
copy_text(struct sc_ocr_result_window *w, const wchar_t *text) {
    if (!text || !*text) return false;
    size_t bytes = (wcslen(text) + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!memory) return false;
    void *ptr = GlobalLock(memory);
    if (!ptr) {
        GlobalFree(memory);
        return false;
    }
    memcpy(ptr, text, bytes);
    GlobalUnlock(memory);
    bool ok = false;
    if (OpenClipboard(w->hwnd)) {
        if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory)) {
            ok = true;
        }
        CloseClipboard();
    }
    if (!ok) {
        ptr = GlobalLock(memory);
        if (ptr) {
            SecureZeroMemory(ptr, bytes);
            GlobalUnlock(memory);
        }
        GlobalFree(memory);
    }
    // When SetClipboardData succeeds, Windows owns the clipboard allocation.
    // Only this explicit user action mutates PC clipboard; no Android message.
    return ok;
}

static LRESULT CALLBACK
child_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    HWND parent = GetParent(hwnd);
    struct sc_ocr_result_window *w = parent
        ? (struct sc_ocr_result_window *) GetWindowLongPtrW(parent, GWLP_USERDATA)
        : NULL;
    int id = GetDlgCtrlID(hwnd);
    WNDPROC previous = NULL;
    if (w && id >= ID_STATUS && id < ID_CHILD_END) {
        previous = w->child[id - ID_STATUS].previous_proc;
    }
    if (w && msg == WM_KEYDOWN) {
        if (wp == VK_TAB) {
            HWND next = GetNextDlgTabItem(parent, hwnd, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
            if (next) SetFocus(next);
            return 0;
        }
        if (wp == VK_ESCAPE) {
            user_close(w);
            return 0;
        }
    }
    return previous ? CallWindowProcW(previous, hwnd, msg, wp, lp)
                    : DefWindowProcW(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK
window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    struct sc_ocr_result_window *w =
        (struct sc_ocr_result_window *) GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        const CREATESTRUCTW *create = (const CREATESTRUCTW *) lp;
        w = create->lpCreateParams;
        w->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR) w);
    }
    if (!w) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
        case WM_SIZE:
            layout(w);
            return 0;
        case WM_GETMINMAXINFO: {
            MINMAXINFO *info = (MINMAXINFO *) lp;
            info->ptMinTrackSize.x = px(w, 760);
            info->ptMinTrackSize.y = px(w, 520);
            return 0;
        }
#ifdef WM_DPICHANGED
        case WM_DPICHANGED: {
            w->dpi = HIWORD(wp);
            if (!w->dpi) w->dpi = 96;
            set_fonts(w);
            const RECT *r = (const RECT *) lp;
            SetWindowPos(hwnd, NULL, r->left, r->top, r->right - r->left,
                         r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            layout(w);
            return 0;
        }
#endif
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) { user_close(w); return 0; }
            if (wp == VK_TAB) {
                HWND next = GetNextDlgTabItem(hwnd, NULL, FALSE);
                if (next) SetFocus(next);
                return 0;
            }
            break;
        case WM_COMMAND:
            if ((LOWORD(wp) == ID_SOURCE && (HIWORD(wp) == CBN_SELCHANGE
                    || HIWORD(wp) == CBN_EDITCHANGE))
                    || (LOWORD(wp) == ID_TARGET && HIWORD(wp) == CBN_SELCHANGE)) {
                update_languages(w, LOWORD(wp) == ID_SOURCE
                                    && HIWORD(wp) == CBN_SELCHANGE, true);
                return 0;
            }
            if (HIWORD(wp) != BN_CLICKED) break;
            switch (LOWORD(wp)) {
                case ID_COPY_ORIGINAL:
                    status(w, copy_text(w, w->original)
                        ? L"Đã sao chép văn bản gốc vào clipboard máy tính."
                        : L"Không thể sao chép văn bản gốc.");
                    return 0;
                case ID_COPY_TRANSLATION:
                    status(w, copy_text(w, w->translation)
                        ? L"Đã sao chép bản dịch vào clipboard máy tính."
                        : L"Không thể sao chép bản dịch.");
                    return 0;
                case ID_CLEAR:
                    sc_ocr_result_window_clear(w);
                    notify(w, SC_OCR_RESULT_CLEAR);
                    return 0;
                case ID_RETRY:
                    if (!w->languages_valid) return 0;
                    sc_ocr_result_window_clear(w);
                    status(w, L"Đang yêu cầu nhận dạng lại vùng đã chọn…");
                    notify(w, SC_OCR_RESULT_RETRY);
                    return 0;
                case ID_SELECT_REGION:
                    if (!w->languages_valid) return 0;
                    sc_ocr_result_window_hide(w);
                    notify(w, SC_OCR_RESULT_SELECT);
                    return 0;
                case ID_CLOSE:
                    user_close(w);
                    return 0;
            }
            break;
        case WM_CLOSE:
            user_close(w);
            return 0;
        case WM_NCDESTROY:
            w->hwnd = NULL;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            break;
    }
    // Never PostQuitMessage: ownership of the Android/SDL session is separate.
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static bool
create_child(struct sc_ocr_result_window *w, enum child_id id,
             const wchar_t *cls, const wchar_t *label, DWORD style,
             DWORD ex_style) {
    struct child *entry = &w->child[id - ID_STATUS];
    entry->hwnd = CreateWindowExW(ex_style, cls, label, WS_CHILD | WS_VISIBLE | style,
                       0, 0, 1, 1, w->hwnd, (HMENU) (INT_PTR) id,
                       GetModuleHandleW(NULL), NULL);
    if (!entry->hwnd) return false;
    if (style & WS_TABSTOP) {
        SetLastError(0);
        LONG_PTR previous = SetWindowLongPtrW(entry->hwnd, GWLP_WNDPROC,
                                              (LONG_PTR) child_proc);
        if (!previous && GetLastError() != 0) return false;
        entry->previous_proc = (WNDPROC) previous;
    }
    return true;
}

struct sc_ocr_result_window *
sc_ocr_result_window_create(sc_ocr_result_action_fn action, void *userdata) {
    HINSTANCE instance = GetModuleHandleW(NULL);
    WNDCLASSW cls = {0};
    cls.lpfnWndProc = window_proc;
    cls.hInstance = instance;
    cls.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512)); // IDC_ARROW
    cls.hbrBackground = (HBRUSH) (COLOR_WINDOW + 1);
    cls.lpszClassName = CLASS_NAME;
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return NULL;
    struct sc_ocr_result_window *w = calloc(1, sizeof(*w));
    if (!w) return NULL;
    w->action = action;
    w->userdata = userdata;
    w->dpi = dpi_for_window(NULL);
    wchar_t title[100];
    if (swprintf(title, sizeof(title)/sizeof(title[0]),
                 L"scrcpy — PRIVATE OCR #%lu", (unsigned long) GetCurrentProcessId()) < 0) {
        free(w);
        return NULL;
    }
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, CLASS_NAME, title,
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
        px(w, 900), px(w, 640), NULL, NULL, instance, w);
    if (!hwnd) { free(w); return NULL; }
    const DWORD editor_style = WS_TABSTOP | WS_VSCROLL | ES_MULTILINE
                             | ES_AUTOVSCROLL | ES_READONLY | ES_NOHIDESEL;
    const DWORD button_style = WS_TABSTOP | BS_PUSHBUTTON;
    if (!create_child(w, ID_SOURCE_LABEL, L"STATIC", L"Nguồn OCR (mã Windows, chọn tay)",
                      SS_LEFT | SS_NOPREFIX, 0)
        || !create_child(w, ID_SOURCE, L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL
                         | CBS_DROPDOWN | CBS_AUTOHSCROLL, 0)
        || !create_child(w, ID_TARGET_LABEL, L"STATIC", L"Ngôn ngữ đích (M2M100)",
                         SS_LEFT | SS_NOPREFIX, 0)
        || !create_child(w, ID_TARGET, L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL
                         | CBS_DROPDOWNLIST, 0)
        || !create_child(w, ID_SELECT_REGION, L"BUTTON", L"Chọn vùng", button_style, 0)
        || !create_child(w, ID_LANGUAGE_NOTICE, L"STATIC",
                         L"OCR chỉ dùng gói ngôn ngữ đã cài trên Windows; không tự nhận diện ngôn ngữ.",
                         SS_LEFT | SS_NOPREFIX, 0)
        || !create_child(w, ID_STATUS, L"STATIC", L"Chưa có kết quả OCR.",
                      SS_LEFT | SS_NOPREFIX, 0)
        || !create_child(w, ID_ORIGINAL_LABEL, L"STATIC", L"Văn bản gốc (OCR)",
                         SS_LEFT | SS_NOPREFIX, 0)
        || !create_child(w, ID_ORIGINAL, L"EDIT", L"", editor_style, WS_EX_CLIENTEDGE)
        || !create_child(w, ID_TRANSLATION_LABEL, L"STATIC", L"Bản dịch cục bộ",
                         SS_LEFT | SS_NOPREFIX, 0)
        || !create_child(w, ID_TRANSLATION, L"EDIT", L"", editor_style, WS_EX_CLIENTEDGE)
        || !create_child(w, ID_COPY_ORIGINAL, L"BUTTON", L"Sao chép gốc", button_style, 0)
        || !create_child(w, ID_COPY_TRANSLATION, L"BUTTON", L"Sao chép dịch", button_style, 0)
        || !create_child(w, ID_CLEAR, L"BUTTON", L"Xóa", button_style, 0)
        || !create_child(w, ID_RETRY, L"BUTTON", L"Thử lại", button_style, 0)
        || !create_child(w, ID_CLOSE, L"BUTTON", L"Đóng", button_style, 0)
        || !create_child(w, ID_NOTICE, L"STATIC",
             L"Cửa sổ riêng. Không chia sẻ toàn desktop nếu nội dung riêng tư. "
             L"Nút sao chép chỉ ghi vào clipboard PC; dán sang Android là thao tác riêng.",
             SS_LEFT | SS_NOPREFIX, 0)) {
        sc_ocr_result_window_destroy(w);
        return NULL;
    }
    HWND source = child(w, ID_SOURCE), target = child(w, ID_TARGET);
    SendMessageW(source, CB_LIMITTEXT, 63, 0);
    if (!populate_sources(w)) {
        sc_ocr_result_window_destroy(w);
        return NULL;
    }
    for (size_t i = 0; i < sizeof(targets)/sizeof(targets[0]); ++i) {
        if (SendMessageW(target, CB_ADDSTRING, 0, (LPARAM) targets[i].label) != (LRESULT) i) {
            sc_ocr_result_window_destroy(w);
            return NULL;
        }
    }
    SendMessageW(target, CB_SETCURSEL, 0, 0);
    SendMessageW(target, CB_SETDROPPEDWIDTH, px(w, 230), 0);
    w->languages_ready = true;
    update_languages(w, true, false);
    SendMessageW(child(w, ID_ORIGINAL), EM_LIMITTEXT, MAX_UTF8_BYTES * 2, 0);
    SendMessageW(child(w, ID_TRANSLATION), EM_LIMITTEXT, MAX_UTF8_BYTES * 2, 0);
    w->dpi = dpi_for_window(hwnd);
    set_fonts(w);
    layout(w);
    EnableWindow(child(w, ID_COPY_ORIGINAL), FALSE);
    EnableWindow(child(w, ID_COPY_TRANSLATION), FALSE);
    return w;
}

bool
sc_ocr_result_window_show(struct sc_ocr_result_window *w, const char *original_utf8,
                          const char *translation_utf8, const char *status_utf8) {
    if (!w || !w->hwnd) return false;
    sc_ocr_result_window_clear(w);
    wchar_t *status_w = NULL;
    size_t status_capacity = 0;
    bool ok = to_utf16(original_utf8, &w->original, &w->original_capacity)
        && to_utf16(translation_utf8, &w->translation, &w->translation_capacity)
        && to_utf16(status_utf8, &status_w, &status_capacity);
    if (!ok) goto error;
    // A translation without an OCR original is not a valid result.
    if (!w->original && w->translation) {
        secure_free(&w->translation, &w->translation_capacity);
    }
    const wchar_t *translated = w->translation ? w->translation
        : w->original ? (status_w ? L"Chưa có bản dịch. Xem trạng thái phía trên."
                                  : L"Chưa có mô hình dịch cục bộ.")
                      : L"";
    if (!SetWindowTextW(child(w, ID_ORIGINAL), w->original ? w->original : L"")
            || !SetWindowTextW(child(w, ID_TRANSLATION), translated)
            || !SetWindowTextW(child(w, ID_STATUS), status_w ? status_w
                : w->original ? L"Kết quả nhận dạng cục bộ. Kiểm tra trước khi sử dụng."
                              : L"Chưa có kết quả OCR.")) goto error;
    secure_free(&status_w, &status_capacity);
    for (unsigned i = ID_ORIGINAL; i <= ID_TRANSLATION; ++i) {
        if (i != ID_TRANSLATION_LABEL) {
            HWND edit = child(w, (enum child_id)i);
            SendMessageW(edit, EM_SETSEL, 0, 0);
            SendMessageW(edit, EM_EMPTYUNDOBUFFER, 0, 0);
            SendMessageW(edit, EM_SCROLLCARET, 0, 0);
        }
    }
    EnableWindow(child(w, ID_COPY_ORIGINAL), w->original && *w->original);
    EnableWindow(child(w, ID_COPY_TRANSLATION), w->translation && *w->translation);
#ifndef SC_OCR_RESULT_TEST
    // Do not steal Android control-window focus when a worker finishes.
    ShowWindow(w->hwnd, SW_SHOWNOACTIVATE);
#endif
    return true;
error:
    secure_free(&status_w, &status_capacity);
    sc_ocr_result_window_hide(w);
    return false;
}

void
sc_ocr_result_window_destroy(struct sc_ocr_result_window *w) {
    if (!w) return;
    sc_ocr_result_window_hide(w);
    if (w->hwnd) DestroyWindow(w->hwnd);
    if (w->font) DeleteObject(w->font);
    SecureZeroMemory(w, sizeof(*w));
    free(w);
}

#else

struct sc_ocr_result_window *
sc_ocr_result_window_create(sc_ocr_result_action_fn action, void *userdata) {
    (void) action; (void) userdata;
    return 0;
}

void
sc_ocr_result_window_destroy(struct sc_ocr_result_window *window) {
    (void) window;
}

bool
sc_ocr_result_window_show(struct sc_ocr_result_window *window,
                          const char *original_utf8, const char *translation_utf8,
                          const char *status_utf8) {
    (void) window; (void) original_utf8; (void) translation_utf8; (void) status_utf8;
    return false;
}

void
sc_ocr_result_window_clear(struct sc_ocr_result_window *window) {
    (void) window;
}

void
sc_ocr_result_window_hide(struct sc_ocr_result_window *window) {
    (void) window;
}

bool
sc_ocr_result_window_languages(const struct sc_ocr_result_window *window,
                                const char **source_tag, const char **target_code) {
    if (!source_tag || !target_code) return false;
    *source_tag = *target_code = NULL;
    if (window) return false;
    *source_tag = "en-US";
    *target_code = "vi";
    return true;
}

#endif

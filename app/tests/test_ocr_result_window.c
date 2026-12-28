#include "ocr/result_window.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

// This fixture is built with SC_OCR_RESULT_TEST (private HWND stays hidden).
// All text below is synthetic. Clipboard is not read or written.
static unsigned actions[5];

static void
on_action(void *userdata, enum sc_ocr_result_action action) {
    (void) userdata;
    assert((unsigned) action < sizeof(actions)/sizeof(actions[0]));
    ++actions[action];
}

static void
read_equals(HWND hwnd, int id, const wchar_t *expected) {
    wchar_t text[256];
    GetWindowTextW(GetDlgItem(hwnd, id), text, 256);
    assert(wcscmp(text, expected) == 0);
}

static void
click(HWND hwnd, int id) {
    SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED),
                 (LPARAM) GetDlgItem(hwnd, id));
}

static void
language_event(HWND hwnd, int id, int notification) {
    SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(id, notification),
                 (LPARAM) GetDlgItem(hwnd, id));
}

int
main(void) {
    DWORD clipboard_sequence = GetClipboardSequenceNumber();
    // Set only this fixture process's environment. The launched app's real
    // configuration and the Windows machine's language packs are untouched.
    SetEnvironmentVariableW(L"SCRCPY_OCR_LANGUAGES", NULL);
    struct sc_ocr_result_window *window =
        sc_ocr_result_window_create(on_action, NULL);
    assert(window);

    // Scope all inspection to this process's hidden fixture window.
    wchar_t title[100];
    swprintf(title, 100, L"scrcpy — PRIVATE OCR #%lu",
             (unsigned long) GetCurrentProcessId());
    HWND hwnd = FindWindowW(L"ScrcpyPrivateOcrResult", title);
    assert(hwnd && !IsWindowVisible(hwnd));
    DWORD owner = 0;
    GetWindowThreadProcessId(hwnd, &owner);
    assert(owner == GetCurrentProcessId());
    const char *source_tag, *target_code;
    assert(sc_ocr_result_window_languages(window, &source_tag, &target_code));
    assert(!strcmp(source_tag, "en-US") && !strcmp(target_code, "vi"));
    read_equals(hwnd, 2017,
        L"Mã nguồn là ví dụ, không phải gói đã cài; OCR Windows không tự nhận diện ngôn ngữ.");
    assert(SendMessageW(GetDlgItem(hwnd, 2015), CB_GETCOUNT, 0, 0) == 100);

    assert(sc_ocr_result_window_show(window, "Tiếng Việt\nDòng số 2", NULL, NULL));
    assert(!IsWindowVisible(hwnd));
    read_equals(hwnd, 2003, L"Tiếng Việt\r\nDòng số 2");
    read_equals(hwnd, 2005, L"Chưa có mô hình dịch cục bộ.");
    assert(IsWindowEnabled(GetDlgItem(hwnd, 2006)));
    assert(!IsWindowEnabled(GetDlgItem(hwnd, 2007)));

    assert(sc_ocr_result_window_show(window, "Hello", "Xin chào", "Đã nhận dạng"));
    read_equals(hwnd, 2005, L"Xin chào");
    read_equals(hwnd, 2001, L"Đã nhận dạng");
    assert(IsWindowEnabled(GetDlgItem(hwnd, 2007)));

    // Changing a language invalidates the old visible result; it does not
    // emit SELECT or RETRY. Manual source tags are checked, not detected.
    assert(SendMessageW(GetDlgItem(hwnd, 2015), CB_SETCURSEL, 3, 0) == 3);
    language_event(hwnd, 2015, CBN_SELCHANGE);
    assert(actions[SC_OCR_RESULT_LANGUAGES_CHANGED] == 1);
    assert(!actions[SC_OCR_RESULT_SELECT] && !actions[SC_OCR_RESULT_RETRY]);
    assert(sc_ocr_result_window_languages(window, &source_tag, &target_code));
    assert(!strcmp(source_tag, "en-US") && !strcmp(target_code, "ja"));
    read_equals(hwnd, 2003, L"");
    read_equals(hwnd, 2005, L"");
    assert(!IsWindowEnabled(GetDlgItem(hwnd, 2006)));
    assert(!IsWindowEnabled(GetDlgItem(hwnd, 2007)));

    assert(SetWindowTextW(GetDlgItem(hwnd, 2013), L"en_US"));
    language_event(hwnd, 2013, CBN_EDITCHANGE);
    assert(!sc_ocr_result_window_languages(window, &source_tag, &target_code));
    assert(!IsWindowEnabled(GetDlgItem(hwnd, 2016)));
    assert(!IsWindowEnabled(GetDlgItem(hwnd, 2009)));
    click(hwnd, 2016);
    assert(actions[SC_OCR_RESULT_SELECT] == 0);
    assert(SetWindowTextW(GetDlgItem(hwnd, 2013), L"zh-Hans-CN"));
    language_event(hwnd, 2013, CBN_EDITCHANGE);
    assert(sc_ocr_result_window_languages(window, &source_tag, &target_code));
    assert(!strcmp(source_tag, "zh-Hans-CN") && !strcmp(target_code, "ja"));
    assert(IsWindowEnabled(GetDlgItem(hwnd, 2016)));
    click(hwnd, 2016);
    assert(actions[SC_OCR_RESULT_SELECT] == 1 && !IsWindowVisible(hwnd));

    // Repeated show/clear does not overwrite the chosen language pair.
    assert(sc_ocr_result_window_show(window, "Hello", "Xin chào", "Đã nhận dạng"));
    assert(sc_ocr_result_window_languages(window, &source_tag, &target_code));
    assert(!strcmp(source_tag, "zh-Hans-CN") && !strcmp(target_code, "ja"));
    click(hwnd, 2008); // clear (never copy)
    assert(actions[SC_OCR_RESULT_CLEAR] == 1);
    read_equals(hwnd, 2003, L"");
    read_equals(hwnd, 2005, L"");
    assert(!IsWindowEnabled(GetDlgItem(hwnd, 2006)));
    assert(!IsWindowEnabled(GetDlgItem(hwnd, 2007)));

    assert(sc_ocr_result_window_show(window, NULL, NULL, "GPU chưa hỗ trợ"));
    read_equals(hwnd, 2001, L"GPU chưa hỗ trợ");
    read_equals(hwnd, 2005, L"");
    click(hwnd, 2009); // retry
    assert(actions[SC_OCR_RESULT_RETRY] == 1);
    assert(sc_ocr_result_window_show(window, "Test only", NULL, NULL));
    SendMessageW(hwnd, WM_CLOSE, 0, 0);
    assert(actions[SC_OCR_RESULT_CLOSE] == 1);
    read_equals(hwnd, 2003, L"");
    assert(!IsWindowVisible(hwnd));

    // Invalid UTF-8 must fail closed and leave no prior result.
    assert(!sc_ocr_result_window_show(window, "\xff", NULL, NULL));
    read_equals(hwnd, 2003, L"");
    sc_ocr_result_window_destroy(window);
    assert(!IsWindow(hwnd));

    // Installed-language enumeration supplied at launch: exact two codes,
    // no invented English fallback when en-US is absent; an editable field
    // can still request another valid Windows tag (worker validates the pack).
    assert(SetEnvironmentVariableW(L"SCRCPY_OCR_LANGUAGES",
                                   L"ja-JP;en_US;;zh-Hans-CN;ja-JP"));
    window = sc_ocr_result_window_create(on_action, NULL);
    assert(window);
    hwnd = FindWindowW(L"ScrcpyPrivateOcrResult", title);
    assert(hwnd && !IsWindowVisible(hwnd));
    assert(SendMessageW(GetDlgItem(hwnd, 2013), CB_GETCOUNT, 0, 0) == 2);
    read_equals(hwnd, 2017,
        L"Danh sách gói OCR đã cài khi khởi động; chọn tay, không tự nhận diện ngôn ngữ.");
    assert(sc_ocr_result_window_languages(window, &source_tag, &target_code));
    assert(!strcmp(source_tag, "ja-JP") && !strcmp(target_code, "vi"));
    assert(SetWindowTextW(GetDlgItem(hwnd, 2013), L"en-GB"));
    language_event(hwnd, 2013, CBN_EDITCHANGE);
    assert(sc_ocr_result_window_languages(window, &source_tag, &target_code));
    assert(!strcmp(source_tag, "en-GB") && !strcmp(target_code, "vi"));
    sc_ocr_result_window_destroy(window);
    assert(!IsWindow(hwnd));
    assert(SetEnvironmentVariableW(L"SCRCPY_OCR_LANGUAGES", L"ja-JP;en-US"));
    window = sc_ocr_result_window_create(on_action, NULL);
    assert(window);
    assert(sc_ocr_result_window_languages(window, &source_tag, &target_code));
    assert(!strcmp(source_tag, "en-US") && !strcmp(target_code, "vi"));
    sc_ocr_result_window_destroy(window);
    SetEnvironmentVariableW(L"SCRCPY_OCR_LANGUAGES", NULL);

    // Only the metadata sequence is checked, not external clipboard content.
    // Another desktop process may update it during the fixture: do not blame
    // this fixture for an externally changed sequence.
    printf("PASS: hidden OCR Unicode, CRLF, language selection, status, copy state, clear/retry/close, "
           "invalid UTF-8; clipboard sequence %s\n",
           clipboard_sequence == GetClipboardSequenceNumber()
               ? "unchanged" : "changed externally (not inspected)");
    return 0;
}

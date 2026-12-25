#include <Windows.h>
#include <stdio.h>
#include <wchar.h>
#include "layout_tables.h"
#include <io.h>
#include <fcntl.h>

enum {
    HOTKEY_ID = 1,
    TIMER_INTERVAL_MS = 20,
    COPY_TIMEOUT_MS = 1000,
    RESTORE_DELAY_MS = 200,
    RESTORE_TIMEOUT_MS = 1000,
    CLIPBOARD_RETRY = 2
};

enum clipboard_state {
    WAITING_FOR_RELEASE,
    WAITING_FOR_COPY,
    CLIPBOARD_UPDATED,
    WAITING_TO_RESTORE
};

static int report_error(const wchar_t *operation, DWORD error)
{
    wchar_t *message = NULL;
    FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        NULL, error, 0, (LPWSTR)&message, 0, NULL);

    fwprintf(stderr, L"%ls failed (Win32 %lu): %ls\n", operation,
             error, message ? message : L"No description available");
    if (message) {
        LocalFree(message);
    }

    return 1;
}

// dest: 0 is mean en -> ru, 1 is ru -> en
wchar_t swap_symb(wchar_t source, char dest){
    if (dest == 0){
        if (source < 0x21 || source > 0x7e){
            return source;
        }
        wchar_t res = en_to_ru[source - 0x21];
        if (res != 0){
            return res;
        }
        return source;
    }
    else if (dest == 1){
        if (source == 0x2116){
            return '#';
        }
        if (source < 0x21 || (source > 0x5f && source < 0x401) || source > 0x451){
            return source;
        }
        if (source < 0x401){
            wchar_t res = ru_ascii_to_en[source - 0x21];
            if (res != 0){
                return res;
            }
            return source;
        } else {
            wchar_t res = ru_cyrillic_to_en[source - 0x401];
            if (res != 0){
                return res;
            }
            return source;
        }
    } else {
        fwprintf(stderr, L"swap_symb: invalid dest %d\n", dest);
        return source;
    }
}

int swap_string(wchar_t *string, char dest){
    if (string == NULL){
        return 0;
    }
    size_t i = 0;
    while (string[i] != '\0'){
        string[i] = swap_symb(string[i], dest);
        i += 1;
    }
    return 0;
}

static int open_clipboard(HWND window)
{
    if (OpenClipboard(window)) {
        return 0;
    }

    DWORD error = GetLastError();
    if (error == ERROR_ACCESS_DENIED) {
        return CLIPBOARD_RETRY;
    }
    return report_error(L"OpenClipboard", error);
}

static HGLOBAL duplicate_clipboard_text(HGLOBAL source)
{
    const wchar_t *text = GlobalLock(source);
    if (!text) {
        report_error(L"GlobalLock (clipboard text)", GetLastError());
        return NULL;
    }

    size_t capacity = GlobalSize(source) / sizeof(*text);
    const wchar_t *end = wmemchr(text, L'\0', capacity);
    if (!end) {
        GlobalUnlock(source);
        report_error(L"Read clipboard text", ERROR_INVALID_DATA);
        return NULL;
    }

    size_t count = (size_t)(end - text) + 1;
    HGLOBAL copy = GlobalAlloc(GMEM_MOVEABLE, count * sizeof(*text));
    if (!copy) {
        DWORD error = GetLastError();
        GlobalUnlock(source);
        report_error(L"GlobalAlloc", error);
        return NULL;
    }

    wchar_t *destination = GlobalLock(copy);
    if (!destination) {
        DWORD error = GetLastError();
        GlobalUnlock(source);
        GlobalFree(copy);
        report_error(L"GlobalLock (new text)", error);
        return NULL;
    }

    wmemcpy(destination, text, count);
    GlobalUnlock(copy);
    GlobalUnlock(source);
    return copy;
}

static int save_clipboard(HWND window, HGLOBAL *saved_text, DWORD *sequence)
{
    int result = open_clipboard(window);
    if (result != 0) {
        return result;
    }

    HGLOBAL copy = NULL;
    HANDLE source = GetClipboardData(CF_UNICODETEXT);
    if (source) {
        copy = duplicate_clipboard_text(source);
        if (!copy) {
            CloseClipboard();
            return 1;
        }
    } else {
        SetLastError(ERROR_SUCCESS);
        int format_count = CountClipboardFormats();
        DWORD error = GetLastError();
        if (format_count == 0 && error != ERROR_SUCCESS) {
            CloseClipboard();
            return report_error(L"CountClipboardFormats", error);
        }
        if (format_count != 0) {
            CloseClipboard();
            fwprintf(stderr, L"KeyFlip can only preserve a clipboard that contains text.\n");
            return 1;
        }
    }

    *sequence = GetClipboardSequenceNumber();
    if (!CloseClipboard()) {
        DWORD error = GetLastError();
        if (copy) {
            GlobalFree(copy);
        }
        return report_error(L"CloseClipboard", error);
    }

    *saved_text = copy;
    return 0;
}

static int swap_clipboard(HWND window, char dest, DWORD previous_sequence,
                          BOOL *clipboard_replaced, DWORD *restore_sequence)
{
    int result = open_clipboard(window);
    if (result != 0) {
        return result;
    }

    HANDLE data_handle = GetClipboardData(CF_UNICODETEXT);
    DWORD read_error = data_handle ? ERROR_SUCCESS : GetLastError();
    // Reading CF_UNICODETEXT can finish delayed rendering and advance the sequence.
    if (GetClipboardSequenceNumber() == previous_sequence) {
        CloseClipboard();
        return CLIPBOARD_RETRY;
    }
    if (!data_handle) {
        CloseClipboard();
        return report_error(L"GetClipboardData", read_error);
    }

    HGLOBAL block_handle = duplicate_clipboard_text(data_handle);
    if (!block_handle) {
        CloseClipboard();
        return 1;
    }

    wchar_t *block = GlobalLock(block_handle);
    if (!block) {
        DWORD error = GetLastError();
        GlobalFree(block_handle);
        CloseClipboard();
        return report_error(L"GlobalLock (new text)", error);
    }

    swap_string(block, dest);
    GlobalUnlock(block_handle);

    if (!EmptyClipboard()) {
        DWORD error = GetLastError();
        GlobalFree(block_handle);
        CloseClipboard();
        return report_error(L"EmptyClipboard", error);
    }

    HANDLE new_data = SetClipboardData(CF_UNICODETEXT, block_handle);
    DWORD write_error = new_data ? ERROR_SUCCESS : GetLastError();
    if (!new_data) {
        GlobalFree(block_handle);
    }

    if (!CloseClipboard()) {
        return report_error(L"CloseClipboard", GetLastError());
    }

    // Closing can publish additional clipboard formats and advance the sequence.
    *restore_sequence = GetClipboardSequenceNumber();
    *clipboard_replaced = GetClipboardOwner() == window;
    if (!new_data) {
        return report_error(L"SetClipboardData", write_error);
    }
    return 0;
}

static int restore_clipboard(HWND window, HGLOBAL *saved_text, DWORD expected_sequence)
{
    int result = open_clipboard(window);
    if (result != 0) {
        return result;
    }

    // Check while the clipboard is locked so a newer copy cannot race the restore.
    if (GetClipboardOwner() != window || GetClipboardSequenceNumber() != expected_sequence) {
        CloseClipboard();
        return 0;
    }

    if (!EmptyClipboard()) {
        DWORD error = GetLastError();
        CloseClipboard();
        return report_error(L"EmptyClipboard (restore)", error);
    }

    if (*saved_text) {
        if (!SetClipboardData(CF_UNICODETEXT, *saved_text)) {
            DWORD error = GetLastError();
            CloseClipboard();
            return report_error(L"SetClipboardData (restore)", error);
        }
        *saved_text = NULL;
    }

    if (!CloseClipboard()) {
        return report_error(L"CloseClipboard", GetLastError());
    }
    return 0;
}

static int send_ctrl_shortcut(WORD key)
{
    INPUT input[4] = {0};
    input[0].type = INPUT_KEYBOARD;
    input[0].ki.wVk = VK_CONTROL;
    input[1].type = INPUT_KEYBOARD;
    input[1].ki.wVk = key;
    input[2].type = INPUT_KEYBOARD;
    input[2].ki.wVk = key;
    input[2].ki.dwFlags = KEYEVENTF_KEYUP;
    input[3].type = INPUT_KEYBOARD;
    input[3].ki.wVk = VK_CONTROL;
    input[3].ki.dwFlags = KEYEVENTF_KEYUP;

    if (SendInput(ARRAYSIZE(input), input, sizeof(INPUT)) != ARRAYSIZE(input)) {
        return report_error(L"SendInput", GetLastError());
    }
    return 0;
}

int main(void)
{
    _setmode(_fileno(stdout), _O_U16TEXT);
    HWND clipboard_window = CreateWindowExW(
        0,                       // дополнительные стили
        L"STATIC",               // встроенный класс окна
        L"KeyFlip",
        0,                       // стиль окна
        0, 0, 0, 0,              // координаты и размеры
        HWND_MESSAGE,            // окно только для сообщений
        NULL,                    // меню
        GetModuleHandleW(NULL),  // дескриптор текущего модуля
        NULL                     // дополнительные данные
    );

    if (!clipboard_window) {
        return report_error(L"CreateWindowExW", GetLastError());
    }

    if (!AddClipboardFormatListener(clipboard_window)) {
        DWORD error = GetLastError();
        DestroyWindow(clipboard_window);
        return report_error(L"AddClipboardFormatListener", error);
    }

    if (!RegisterHotKey(NULL, HOTKEY_ID,
                        MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'U')) {
        DWORD error = GetLastError();
        RemoveClipboardFormatListener(clipboard_window);
        DestroyWindow(clipboard_window);
        return report_error(L"RegisterHotKey", error);
    }

    MSG message = {0};
    UINT_PTR timer = 0;
    HWND target_window = NULL;
    enum clipboard_state state = WAITING_FOR_RELEASE;
    HGLOBAL saved_text = NULL;
    DWORD previous_sequence = 0;
    DWORD restore_sequence = 0;
    ULONGLONG copy_deadline = 0;
    ULONGLONG restore_after = 0;
    int exit_code = 0;

    for (;;) {
        int result = GetMessage(&message, NULL, 0, 0);
        if (result == -1) {
            exit_code = report_error(L"GetMessage", GetLastError());
            break;
        }
        if (result == 0) {
            break;
        }

        if (message.message == WM_HOTKEY && message.wParam == HOTKEY_ID) {
            if (!timer) {
                target_window = GetForegroundWindow();
                if (target_window) {
                    state = WAITING_FOR_RELEASE;
                    copy_deadline = 0;
                    timer = SetTimer(NULL, 0, TIMER_INTERVAL_MS, NULL);
                    if (!timer) {
                        report_error(L"SetTimer", GetLastError());
                    }
                }
            }
            continue;
        }

        if (message.message == WM_CLIPBOARDUPDATE && message.hwnd == clipboard_window
            && timer && state == WAITING_FOR_COPY) {
            state = CLIPBOARD_UPDATED;
        } else if (message.message != WM_TIMER || !timer || message.wParam != timer) {
            DispatchMessageW(&message);
            continue;
        }

        ULONGLONG now = GetTickCount64();
        if (state == WAITING_TO_RESTORE) {
            if (now < restore_after) {
                continue;
            }
            result = restore_clipboard(clipboard_window, &saved_text, restore_sequence);
            if (result == CLIPBOARD_RETRY && now < restore_after + RESTORE_TIMEOUT_MS) {
                continue;
            }
            goto finish_operation;
        }

        if (GetForegroundWindow() != target_window || (copy_deadline && now >= copy_deadline)) {
            goto finish_operation;
        }

        if (state == WAITING_FOR_RELEASE) {
            if (GetAsyncKeyState(VK_CONTROL) < 0 || GetAsyncKeyState(VK_MENU) < 0) {
                continue;
            }

            if (!copy_deadline) {
                copy_deadline = now + COPY_TIMEOUT_MS;
            }
            result = save_clipboard(clipboard_window, &saved_text, &previous_sequence);
            if (result == CLIPBOARD_RETRY) {
                continue;
            }
            if (result != 0 || GetForegroundWindow() != target_window
                || GetClipboardSequenceNumber() != previous_sequence
                || send_ctrl_shortcut('C') != 0) {
                goto finish_operation;
            }

            state = WAITING_FOR_COPY;
            copy_deadline = GetTickCount64() + COPY_TIMEOUT_MS;
            continue;
        }

        if (state == CLIPBOARD_UPDATED) {
            BOOL clipboard_replaced = FALSE;
            state = WAITING_FOR_RELEASE;
            result = swap_clipboard(clipboard_window, 0, previous_sequence,
                                    &clipboard_replaced, &restore_sequence);
            if (result == CLIPBOARD_RETRY) {
                state = CLIPBOARD_UPDATED;
                continue;
            }

            if (result == 0 && clipboard_replaced && GetForegroundWindow() == target_window
                && GetClipboardOwner() == clipboard_window
                && GetClipboardSequenceNumber() == restore_sequence) {
                send_ctrl_shortcut('V');
            }
            if (clipboard_replaced) {
                // Ctrl+V is queued, so the editor needs time to read the new text.
                restore_after = GetTickCount64() + RESTORE_DELAY_MS;
                state = WAITING_TO_RESTORE;
                continue;
            }
            goto finish_operation;
        }

        continue;

    finish_operation:
        KillTimer(NULL, timer);
        timer = 0;
        if (saved_text) {
            GlobalFree(saved_text);
            saved_text = NULL;
        }
    }

    if (timer) {
        KillTimer(NULL, timer);
    }
    if (state == WAITING_TO_RESTORE && timer) {
        ULONGLONG now = GetTickCount64();
        if (now < restore_after) {
            Sleep((DWORD)(restore_after - now));
        }
        restore_clipboard(clipboard_window, &saved_text, restore_sequence);
    }
    if (saved_text) {
        GlobalFree(saved_text);
    }
    UnregisterHotKey(NULL, HOTKEY_ID);
    RemoveClipboardFormatListener(clipboard_window);
    DestroyWindow(clipboard_window);
    return exit_code;
}

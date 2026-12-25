#include <Windows.h>
#include <stdio.h>
#include <wchar.h>
#include "layout_tables.h"
#include <io.h>
#include <fcntl.h>

enum { HOTKEY_ID = 1 };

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
    int i = 0;
    while (string[i] != '\0'){
        string[i] = swap_symb(string[i], dest);
        i += 1;
    }
    return 0;
}

int swap_clipboard(HWND window, char dest){
    int res = OpenClipboard(window);
    if (!res){
        int err = GetLastError();
        return report_error(L"OpenClipboard: ", err);
    }

    HANDLE data_handle = GetClipboardData(CF_UNICODETEXT);
    if (data_handle == NULL){
        int err = GetLastError();
        CloseClipboard();
        return report_error(L"GetClipboardData: ", err);
    }

    const wchar_t *data = GlobalLock(data_handle);

    if (data == NULL){
        fwprintf(stderr, L"source_text is empty\n");
        CloseClipboard();
        return 1;
    }

    int index = 0;
    while (data[index] != '\0'){
        index += 1;
    }
    int size = (index + 1) * sizeof(wchar_t);

    HANDLE block_handle = GlobalAlloc(GMEM_MOVEABLE, size);
    if (block_handle == NULL){
        int err = GetLastError();
        GlobalUnlock(data_handle);
        CloseClipboard();
        return report_error(L"GlobalAlloc: ", err);
    }

    wchar_t *block = GlobalLock(block_handle);
    if (block == NULL){
        fwprintf(stderr, L"source_text is empty\n");
        GlobalUnlock(data_handle);
        GlobalFree(block_handle);
        CloseClipboard();
        return 1;
    }

    wmemcpy(block, data, index + 1);
    swap_string(block, dest);

    GlobalUnlock(data_handle);
    GlobalUnlock(block_handle);

    if (EmptyClipboard() == 0){
        int err = GetLastError();
        GlobalFree(block_handle);
        CloseClipboard();
        return report_error(L"EmptyClipboard: ", err);
    }

    HANDLE set_cb_handle = SetClipboardData(CF_UNICODETEXT, block_handle);
    if (set_cb_handle == NULL){
        int err = GetLastError();
        GlobalFree(block_handle);
        CloseClipboard();
        return report_error(L"SetClipboardData: ", err);
    }

    CloseClipboard();

    return 0;
}

int copy_to_clipboard(){
    INPUT input[4] = {0};
    input[0].type = INPUT_KEYBOARD;
    input[0].ki.wVk = VK_CONTROL;
    input[0].ki.dwFlags = 0;
    input[1].type = INPUT_KEYBOARD;
    input[1].ki.wVk = 'C';
    input[1].ki.dwFlags = 0;
    input[2].type = INPUT_KEYBOARD;
    input[2].ki.wVk = 'C';
    input[2].ki.dwFlags = KEYEVENTF_KEYUP;
    input[3].type = INPUT_KEYBOARD;
    input[3].ki.wVk = VK_CONTROL;
    input[3].ki.dwFlags = KEYEVENTF_KEYUP;
    int res = SendInput(4, input, sizeof(INPUT));
    if (res != 4){
        DWORD error = GetLastError();
        UnregisterHotKey(NULL, HOTKEY_ID);
        return report_error(L"SendInput", error);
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

    if(clipboard_window == NULL){
        int err = GetLastError();
        return report_error(L"CreateWindowExW: ", err);
    }

    if (!RegisterHotKey(NULL, HOTKEY_ID,
                        MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'U')) {
        DWORD error = GetLastError();
        return report_error(L"RegisterHotKey", error);
    }

    MSG message = {0};
    UINT_PTR timer = 0;

    for (;;) {
        int result = GetMessage(&message, NULL, 0, 0);

        switch (result) {
        case -1: {
            DWORD error = GetLastError();
            UnregisterHotKey(NULL, HOTKEY_ID);
            return report_error(L"GetMessage", error);
        }

        case 0:
            UnregisterHotKey(NULL, HOTKEY_ID);
            DestroyWindow(clipboard_window);
            return 0;

        default:
            if (message.message == WM_HOTKEY && message.wParam == HOTKEY_ID) {
                wprintf(L"Hello, world!\n");
                timer = SetTimer(NULL, 0, 20, NULL);
            }
            if (message.message == WM_TIMER && message.wParam == timer){
                if (GetAsyncKeyState(VK_CONTROL) < 0 || GetAsyncKeyState(VK_MENU) < 0){
                    continue;
                }
                KillTimer(NULL, timer);
                timer = 0;
                // int res = copy_to_clipboard();
                // if (res != 0){
                //     return 1;
                // }
                swap_clipboard(clipboard_window, 0);
            }
            break;
        }
    }
}
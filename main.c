#include <Windows.h>
#include <stdio.h>
#include <wchar.h>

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

int main(void)
{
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
            }
            break;
        }
    }
}

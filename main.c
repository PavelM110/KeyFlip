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
            }
            break;
        }
    }
}

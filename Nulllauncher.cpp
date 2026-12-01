#define UNICODE
#define _UNICODE
#include <windows.h>
#include <uiautomation.h>
#include <commctrl.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")

HHOOK g_mouseHook = NULL;
DWORD g_browserPid = 0;
IUIAutomation* g_pAutomation = NULL;
ULONGLONG g_lastRight = 0;
ULONGLONG g_lastLeft = 0;

// Перевірка через UI Automation: чи є під курсором реальний елемент вкладки (TabItem)
bool IsCursorOverTabItem(POINT pt) {
    HWND hwnd = GetForegroundWindow();
    if (!hwnd) return false;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != g_browserPid) return false;

    if (!g_pAutomation) return false;

    IUIAutomationElement* pElement = NULL;
    if (SUCCEEDED(g_pAutomation->ElementFromPoint(pt, &pElement)) && pElement) {
        CONTROLTYPEID ctrlType = 0;
        pElement->get_CurrentControlType(&ctrlType);
        pElement->Release();
        // 50019 = UIA_TabItemControlTypeId (саме вкладка, а не кнопка '+' чи пусте місце)
        return (ctrlType == UIA_TabItemControlTypeId);
    }
    return false;
}

void SendCombo(WORD modifier, WORD key) {
    INPUT inputs[4] = {};
    inputs[0].type = INPUT_KEYBOARD; inputs[0].ki.wVk = modifier;
    inputs[1].type = INPUT_KEYBOARD; inputs[1].ki.wVk = key;
    inputs[2].type = INPUT_KEYBOARD; inputs[2].ki.wVk = key; inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
    inputs[3].type = INPUT_KEYBOARD; inputs[3].ki.wVk = modifier; inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, inputs, sizeof(INPUT));
}

void SendSingleKey(WORD key) {
    INPUT inputs[2] = {};
    inputs[0].type = INPUT_KEYBOARD; inputs[0].ki.wVk = key;
    inputs[1].type = INPUT_KEYBOARD; inputs[1].ki.wVk = key; inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inputs, sizeof(INPUT));
}

LRESULT CALLBACK MouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0) {
        MSLLHOOKSTRUCT* ms = (MSLLHOOKSTRUCT*)lParam;
        ULONGLONG now = GetTickCount64();

        if (wParam == WM_RBUTTONDOWN && IsCursorOverTabItem(ms->pt)) {
            if (now - g_lastRight < 350) {
                g_lastRight = 0;
                SendSingleKey(VK_ESCAPE);
                SendCombo(VK_CONTROL, 'W');
                return 1; // Блокуємо другий клік, щоб не вилізло контекстне меню
            }
            g_lastRight = now;
        }

        if (wParam == WM_LBUTTONDOWN && IsCursorOverTabItem(ms->pt)) {
            if (now - g_lastLeft < 350) {
                g_lastLeft = 0;
                SendCombo(VK_CONTROL, 'D');
                Sleep(120);
                SendSingleKey(VK_RETURN);
            } else {
                g_lastLeft = now;
            }
        }
    }
    return CallNextHookEx(g_mouseHook, nCode, wParam, lParam);
}

// Фоновий потік, який чекає закриття NullChrome.exe і завершує лаунчер
DWORD WINAPI WatchBrowserThread(LPVOID lpParam) {
    HANDLE hProc = (HANDLE)lpParam;
    WaitForSingleObject(hProc, INFINITE);
    CloseHandle(hProc);
    PostQuitMessage(0);
    return 0;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    CoCreateInstance(CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, IID_IUIAutomation, (void**)&g_pAutomation);

    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    wchar_t cmd[] = L"\"NullChrome.exe\" --user-data-dir=\"UserData\" --load-extension=\"modules\\ublock\"";

    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        MessageBoxW(NULL, L"Не вдалося запустити NullChrome.exe", L"NullChrome Error", MB_ICONERROR);
        return 1;
    }

    g_browserPid = pi.dwProcessId;
    CloseHandle(pi.hThread);

    CreateThread(NULL, 0, WatchBrowserThread, pi.hProcess, 0, NULL);
    g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, MouseProc, hInst, 0);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_mouseHook) UnhookWindowsHookEx(g_mouseHook);
    if (g_pAutomation) g_pAutomation->Release();
    CoUninitialize();
    return 0;
}
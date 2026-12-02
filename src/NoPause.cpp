#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static HWND gameWindow;
static WNDPROC originalWindowProc;
static volatile LONG enabled = 1;

static HWND (WINAPI* realGetForegroundWindow)();
static HWND (WINAPI* realGetActiveWindow)();
static HWND (WINAPI* realGetFocus)();
static BOOL (WINAPI* realIsIconic)(HWND);

static bool isEnabled() { return InterlockedCompareExchange(&enabled, 1, 1) != 0; }
static HWND WINAPI noPauseGetForegroundWindow() { return isEnabled() && gameWindow ? gameWindow : realGetForegroundWindow(); }
static HWND WINAPI noPauseGetActiveWindow() { return isEnabled() && gameWindow ? gameWindow : realGetActiveWindow(); }
static HWND WINAPI noPauseGetFocus() { return isEnabled() && gameWindow ? gameWindow : realGetFocus(); }
static BOOL WINAPI noPauseIsIconic(HWND window) { return isEnabled() && window == gameWindow ? FALSE : realIsIconic(window); }

static void patchMainModuleImports() {
    BYTE* base = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    auto directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!directory.VirtualAddress) return;

    struct Hook { void* original; void* replacement; };
    Hook hooks[] = {
        { reinterpret_cast<void*>(realGetForegroundWindow), reinterpret_cast<void*>(&noPauseGetForegroundWindow) },
        { reinterpret_cast<void*>(realGetActiveWindow), reinterpret_cast<void*>(&noPauseGetActiveWindow) },
        { reinterpret_cast<void*>(realGetFocus), reinterpret_cast<void*>(&noPauseGetFocus) },
        { reinterpret_cast<void*>(realIsIconic), reinterpret_cast<void*>(&noPauseIsIconic) }
    };

    auto descriptor = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress);
    for (; descriptor->Name; ++descriptor) {
        auto thunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + descriptor->FirstThunk);
        for (; thunk->u1.Function; ++thunk) {
            void** slot = reinterpret_cast<void**>(&thunk->u1.Function);
            for (const Hook& hook : hooks) {
                if (*slot != hook.original) continue;
                DWORD protection;
                if (VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &protection)) {
                    *slot = hook.replacement;
                    VirtualProtect(slot, sizeof(void*), protection, &protection);
                }
                break;
            }
        }
    }
}

static LRESULT CALLBACK noPauseWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (!isEnabled()) return CallWindowProcW(originalWindowProc, window, message, wParam, lParam);
    if (message == WM_ACTIVATEAPP && !wParam) {
        wParam = TRUE;
        lParam = 0;
    } else if (message == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE) {
        wParam = WA_ACTIVE;
        lParam = 0;
    } else if (message == WM_KILLFOCUS) {
        return 0;
    } else if (message == WM_NCACTIVATE && !wParam) {
        wParam = TRUE;
    }
    return CallWindowProcW(originalWindowProc, window, message, wParam, lParam);
}

struct WindowSearch {
    HWND window;
    LONG64 area;
};

static BOOL CALLBACK findWindow(HWND window, LPARAM data) {
    DWORD pid;
    GetWindowThreadProcessId(window, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(window) || GetWindow(window, GW_OWNER)) return TRUE;

    RECT rectangle;
    GetClientRect(window, &rectangle);
    LONG64 area = static_cast<LONG64>(rectangle.right) * rectangle.bottom;
    WindowSearch* search = reinterpret_cast<WindowSearch*>(data);
    if (area > search->area) {
        search->window = window;
        search->area = area;
    }
    return TRUE;
}

static DWORD WINAPI startNoPause(void*) {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    realGetForegroundWindow = reinterpret_cast<decltype(realGetForegroundWindow)>(GetProcAddress(user32, "GetForegroundWindow"));
    realGetActiveWindow = reinterpret_cast<decltype(realGetActiveWindow)>(GetProcAddress(user32, "GetActiveWindow"));
    realGetFocus = reinterpret_cast<decltype(realGetFocus)>(GetProcAddress(user32, "GetFocus"));
    realIsIconic = reinterpret_cast<decltype(realIsIconic)>(GetProcAddress(user32, "IsIconic"));

    WindowSearch search{};
    while (!search.window) {
        EnumWindows(findWindow, reinterpret_cast<LPARAM>(&search));
        if (!search.window) Sleep(100);
    }

    gameWindow = search.window;
    originalWindowProc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(gameWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&noPauseWindowProc)));
    patchMainModuleImports();

    PostMessageW(gameWindow, WM_ACTIVATEAPP, TRUE, 0);
    PostMessageW(gameWindow, WM_ACTIVATE, WA_ACTIVE, 0);
    PostMessageW(gameWindow, WM_SETFOCUS, 0, 0);

    bool shortcutWasDown = false;
    for (;;) {
        bool shortcutIsDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
                              (GetAsyncKeyState(VK_F10) & 0x8000);
        if (shortcutIsDown && !shortcutWasDown) {
            bool nowEnabled = InterlockedXor(&enabled, 1) == 0;
            if (nowEnabled) {
                PostMessageW(gameWindow, WM_ACTIVATEAPP, TRUE, 0);
                PostMessageW(gameWindow, WM_ACTIVATE, WA_ACTIVE, 0);
                PostMessageW(gameWindow, WM_SETFOCUS, 0, 0);
            }
        }
        shortcutWasDown = shortcutIsDown;
        Sleep(50);
    }
}

extern "C" BOOL WINAPI DllMain(HINSTANCE dll, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(dll);
        HANDLE thread = CreateThread(nullptr, 0, startNoPause, nullptr, 0, nullptr);
        if (thread) CloseHandle(thread);
    }
    return TRUE;
}

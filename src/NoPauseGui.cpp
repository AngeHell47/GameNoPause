#define WIN32_LEAN_AND_MEAN
#include <windows.h>

bool injectDll(DWORD pid, const wchar_t* dllPath);

static HWND processList;
static wchar_t dll32Path[MAX_PATH];
static wchar_t dll64Path[MAX_PATH];

enum {
    ID_PROCESS_LIST = 100,
    ID_REFRESH = 101,
    ID_INJECT = 102,
    ID_HELPER32 = 103
};

static void getAdjacentPath(const wchar_t* filename, wchar_t* path) {
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    wchar_t* name = path;
    for (wchar_t* character = path; *character; ++character)
        if (*character == L'\\' || *character == L'/') name = character + 1;
    lstrcpyW(name, filename);
}

static bool getProcessInfo(DWORD pid, bool& is64Bit, wchar_t* path = nullptr) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    BOOL wow64 = FALSE;
    bool success = IsWow64Process(process, &wow64) != FALSE;
    if (success && path) {
        DWORD length = MAX_PATH;
        success = QueryFullProcessImageNameW(process, 0, path, &length) != FALSE;
    }
    CloseHandle(process);
    if (success) is64Bit = !wow64;
    return success;
}

static bool isAlreadyListed(DWORD pid) {
    int count = static_cast<int>(SendMessageW(processList, LB_GETCOUNT, 0, 0));
    for (int index = 0; index < count; ++index) {
        if (static_cast<DWORD>(SendMessageW(processList, LB_GETITEMDATA, index, 0)) == pid) return true;
    }
    return false;
}

static BOOL CALLBACK addCandidate(HWND window, LPARAM) {
    if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER)) return TRUE;
    if (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
    if (GetWindowTextLengthW(window) == 0) return TRUE;

    RECT rectangle{};
    GetClientRect(window, &rectangle);
    if (rectangle.right < 320 || rectangle.bottom < 180) return TRUE;

    DWORD pid;
    GetWindowThreadProcessId(window, &pid);
    if (!pid || pid == GetCurrentProcessId() || isAlreadyListed(pid)) return TRUE;

    DWORD processSession;
    DWORD currentSession;
    if (!ProcessIdToSessionId(pid, &processSession) ||
        !ProcessIdToSessionId(GetCurrentProcessId(), &currentSession) ||
        processSession != currentSession) return TRUE;

    wchar_t path[MAX_PATH];
    bool is64Bit;
    if (!getProcessInfo(pid, is64Bit, path)) return TRUE;

    wchar_t windowsDirectory[MAX_PATH];
    GetWindowsDirectoryW(windowsDirectory, MAX_PATH);
    int windowsLength = lstrlenW(windowsDirectory);
    if (lstrlenW(path) > windowsLength && path[windowsLength] == L'\\' &&
        CompareStringOrdinal(path, windowsLength, windowsDirectory, windowsLength, TRUE) == CSTR_EQUAL) return TRUE;

    const wchar_t* executable = path;
    for (const wchar_t* character = path; *character; ++character)
        if (*character == L'\\' || *character == L'/') executable = character + 1;
    if (lstrcmpiW(executable, L"NoPause.exe") == 0) return TRUE;

    wchar_t line[MAX_PATH + 32];
    wsprintfW(line, L"%s    (PID %lu)", executable, pid);
    int index = static_cast<int>(SendMessageW(processList, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line)));
    SendMessageW(processList, LB_SETITEMDATA, index, pid);
    return TRUE;
}

static void refreshProcesses() {
    SendMessageW(processList, LB_RESETCONTENT, 0, 0);
    EnumWindows(addCandidate, 0);
    int count = static_cast<int>(SendMessageW(processList, LB_GETCOUNT, 0, 0));
    if (SendMessageW(processList, LB_GETCURSEL, 0, 0) == LB_ERR && count > 0)
        SendMessageW(processList, LB_SETCURSEL, 0, 0);
}

static bool extractHelper(wchar_t* outputPath) {
    HMODULE executable = GetModuleHandleW(nullptr);
    HRSRC resource = FindResourceW(executable, MAKEINTRESOURCEW(ID_HELPER32), RT_RCDATA);
    if (!resource) return false;
    HGLOBAL loadedResource = LoadResource(executable, resource);
    void* data = LockResource(loadedResource);
    DWORD size = SizeofResource(executable, resource);
    if (!data || !size) return false;

    wchar_t temporaryDirectory[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, temporaryDirectory)) return false;
    wsprintfW(outputPath, L"%sNoPause_%lu_%lu_helper32.exe",
              temporaryDirectory, GetCurrentProcessId(), GetTickCount());

    HANDLE file = CreateFileW(outputPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written;
    bool success = WriteFile(file, data, size, &written, nullptr) && written == size;
    CloseHandle(file);
    if (!success) DeleteFileW(outputPath);
    return success;
}

static bool inject32Bit(DWORD pid, const wchar_t* dllPath) {
    wchar_t helperPath[MAX_PATH];
    if (!extractHelper(helperPath)) return false;

    wchar_t commandLine[MAX_PATH * 2 + 64];
    wsprintfW(commandLine, L"\"%s\" %lu \"%s\"", helperPath, pid, dllPath);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    bool success = false;
    if (CreateProcessW(helperPath, commandLine, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                       nullptr, nullptr, &startup, &process)) {
        if (WaitForSingleObject(process.hProcess, 15000) == WAIT_OBJECT_0) {
            DWORD exitCode;
            success = GetExitCodeProcess(process.hProcess, &exitCode) && exitCode == 0;
        }
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    if (!DeleteFileW(helperPath)) {
        SetFileAttributesW(helperPath, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_TEMPORARY);
        MoveFileExW(helperPath, nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
    }
    return success;
}

static bool inject(DWORD pid) {
    bool is64Bit;
    if (!getProcessInfo(pid, is64Bit)) return false;
    return is64Bit ? injectDll(pid, dll64Path) : inject32Bit(pid, dll32Path);
}

static void injectSelectedProcess(HWND window) {
    int index = static_cast<int>(SendMessageW(processList, LB_GETCURSEL, 0, 0));
    if (index == LB_ERR) {
        MessageBoxW(window, L"Select a process.", L"NoPause", MB_OK | MB_ICONINFORMATION);
        return;
    }

    DWORD pid = static_cast<DWORD>(SendMessageW(processList, LB_GETITEMDATA, index, 0));
    if (inject(pid))
        MessageBoxW(window, L"NoPause was injected successfully.", L"NoPause", MB_OK | MB_ICONINFORMATION);
    else
        MessageBoxW(window, L"Could not inject NoPause into this process.", L"NoPause", MB_OK | MB_ICONERROR);
}

static LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_CREATE) {
        HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        HWND heading = CreateWindowW(L"STATIC", L"Running processes:", WS_CHILD | WS_VISIBLE,
            12, 12, 380, 20, window, nullptr, nullptr, nullptr);
        processList = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", nullptr,
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_SORT,
            12, 34, 380, 205, window, reinterpret_cast<HMENU>(ID_PROCESS_LIST), nullptr, nullptr);
        HWND refresh = CreateWindowW(L"BUTTON", L"Refresh", WS_CHILD | WS_VISIBLE,
            12, 250, 120, 30, window, reinterpret_cast<HMENU>(ID_REFRESH), nullptr, nullptr);
        HWND injectButton = CreateWindowW(L"BUTTON", L"Inject", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            272, 250, 120, 30, window, reinterpret_cast<HMENU>(ID_INJECT), nullptr, nullptr);

        SendMessageW(heading, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        SendMessageW(processList, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        SendMessageW(refresh, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        SendMessageW(injectButton, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        refreshProcesses();
        return 0;
    }

    if (message == WM_COMMAND) {
        int id = LOWORD(wParam);
        if (id == ID_REFRESH) refreshProcesses();
        else if (id == ID_INJECT || (id == ID_PROCESS_LIST && HIWORD(wParam) == LBN_DBLCLK))
            injectSelectedProcess(window);
        return 0;
    }

    if (message == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, wchar_t*, int show) {
    getAdjacentPath(L"NoPause32.dll", dll32Path);
    getAdjacentPath(L"NoPause64.dll", dll64Path);
    if (GetFileAttributesW(dll32Path) == INVALID_FILE_ATTRIBUTES ||
        GetFileAttributesW(dll64Path) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(nullptr, L"NoPause32.dll and NoPause64.dll must be placed next to NoPause.exe.",
                    L"NoPause", MB_OK | MB_ICONERROR);
        return 1;
    }

    WNDCLASSW windowClass{};
    windowClass.hInstance = instance;
    windowClass.lpfnWndProc = windowProcedure;
    windowClass.lpszClassName = L"NoPauseWindow";
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    RegisterClassW(&windowClass);

    HWND window = CreateWindowW(L"NoPauseWindow", L"NoPause",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 420, 325,
        nullptr, nullptr, instance, nullptr);
    ShowWindow(window, show);
    UpdateWindow(window);

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}

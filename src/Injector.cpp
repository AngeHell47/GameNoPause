#define WIN32_LEAN_AND_MEAN
#include <windows.h>

bool injectDll(DWORD pid, const wchar_t* dllPath) {
    HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                                 PROCESS_VM_OPERATION | PROCESS_VM_WRITE, FALSE, pid);
    if (!process) return false;

    SIZE_T size = (lstrlenW(dllPath) + 1) * sizeof(wchar_t);
    void* remotePath = VirtualAllocEx(process, nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    bool success = false;
    if (remotePath && WriteProcessMemory(process, remotePath, dllPath, size, nullptr)) {
        auto loadLibrary = reinterpret_cast<LPTHREAD_START_ROUTINE>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
        HANDLE thread = CreateRemoteThread(process, nullptr, 0, loadLibrary, remotePath, 0, nullptr);
        if (thread) {
            if (WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0) {
                DWORD result;
                success = GetExitCodeThread(thread, &result) && result != 0;
            }
            CloseHandle(thread);
        }
    }

    if (remotePath) VirtualFreeEx(process, remotePath, 0, MEM_RELEASE);
    CloseHandle(process);
    return success;
}

#ifdef NOPAUSE_HELPER
#include <shellapi.h>
#include <stdlib.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, wchar_t*, int) {
    int count;
    wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!arguments || count != 3) return 1;
    DWORD pid = wcstoul(arguments[1], nullptr, 10);
    bool success = pid && injectDll(pid, arguments[2]);
    LocalFree(arguments);
    return success ? 0 : 1;
}
#endif

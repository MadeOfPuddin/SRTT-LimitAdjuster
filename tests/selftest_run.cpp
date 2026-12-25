// selftest_run.cpp -- launcher for selftest_inject.dll (not shipped).
// Usage: selftest_run.exe <game dir> <run dir>
// Copies SaintsRowTheThird_DX11.exe + binkw32.dll + steam_api.dll into <run dir> (no ASI loader
// there), starts the copy suspended, loads selftest_inject.dll (from this exe's folder) in it with
// a remote thread and prints <run dir>\selftest.log. The game's own code never starts.

#include <windows.h>
#include <cstdio>
#include <cstring>

int main(int argc, char** argv)
{
    if (argc < 3) { printf("usage: selftest_run <game dir> <run dir>\n"); return 2; }
    char me[MAX_PATH], dir[MAX_PATH], path[MAX_PATH], src[MAX_PATH], dst[MAX_PATH];
    GetModuleFileNameA(nullptr, me, MAX_PATH);
    strcpy(dir, me); *strrchr(dir, '\\') = 0;
    const char* files[] = {"SaintsRowTheThird_DX11.exe", "binkw32.dll", "steam_api.dll"};
    for (const char* f : files)
    {
        snprintf(src, MAX_PATH, "%s\\%s", argv[1], f);
        snprintf(dst, MAX_PATH, "%s\\%s", argv[2], f);
        if (!CopyFileA(src, dst, FALSE)) { printf("copy %s failed %lu\n", src, GetLastError()); return 1; }
    }
    snprintf(path, MAX_PATH, "%s\\selftest.log", argv[2]); DeleteFileA(path);
    snprintf(dst, MAX_PATH, "%s\\SaintsRowTheThird_DX11.exe", argv[2]);
    STARTUPINFOA si = {sizeof si}; PROCESS_INFORMATION pi;
    if (!CreateProcessA(dst, nullptr, nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, argv[2], &si, &pi))
    { printf("CreateProcess failed %lu\n", GetLastError()); return 1; }

    snprintf(path, MAX_PATH, "%s\\selftest_inject.dll", dir);
    void* remote = VirtualAllocEx(pi.hProcess, nullptr, MAX_PATH, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    WriteProcessMemory(pi.hProcess, remote, path, strlen(path) + 1, nullptr);
    auto loadLib = (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA");
    HANDLE t = CreateRemoteThread(pi.hProcess, nullptr, 0, loadLib, remote, 0, nullptr);
    if (!t) { printf("CreateRemoteThread failed %lu\n", GetLastError()); TerminateProcess(pi.hProcess, 1); return 1; }
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, 120000) == WAIT_TIMEOUT)
    { printf("timeout\n"); TerminateProcess(pi.hProcess, 1); }
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(t); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);

    snprintf(path, MAX_PATH, "%s\\selftest.log", argv[2]);
    FILE* f = fopen(path, "r");
    if (f) { char line[512]; while (fgets(line, sizeof line, f)) fputs(line, stdout); fclose(f); }
    else printf("no selftest.log (the DLL did not run)\n");
    printf("exit code %lu\n", code);
    return (int)code;
}

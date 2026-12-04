// C++20 / Half-Life hl.exe / Windows x86 loader / GoldSrc engine build not specified
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>

class Handle
{
public:
    explicit Handle(HANDLE value = nullptr) : value_(value) {}
    ~Handle() { if (value_ && value_ != INVALID_HANDLE_VALUE) CloseHandle(value_); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HANDLE get() const { return value_; }
    bool valid() const { return value_ && value_ != INVALID_HANDLE_VALUE; }
private:
    HANDLE value_;
};

static bool find_module(DWORD pid, const wchar_t *name, MODULEENTRY32W &result)
{
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid));
    if (!snapshot.valid()) return false;
    MODULEENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    if (!Module32FirstW(snapshot.get(), &entry)) return false;
    do {
        if (_wcsicmp(entry.szModule, name) == 0) { result = entry; return true; }
    } while (Module32NextW(snapshot.get(), &entry));
    return false;
}

static bool is_x86_dll(const wchar_t *path)
{
    Handle file(CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file.valid()) return false;
    IMAGE_DOS_HEADER dos = {};
    DWORD read = 0;
    if (!ReadFile(file.get(), &dos, sizeof(dos), &read, nullptr) || read != sizeof(dos) ||
        dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0 || dos.e_lfanew > 16 * 1024 * 1024) return false;
    LARGE_INTEGER position = {};
    position.QuadPart = dos.e_lfanew;
    if (!SetFilePointerEx(file.get(), position, nullptr, FILE_BEGIN)) return false;
    DWORD signature = 0;
    IMAGE_FILE_HEADER header = {};
    if (!ReadFile(file.get(), &signature, sizeof(signature), &read, nullptr) || read != sizeof(signature) || signature != IMAGE_NT_SIGNATURE ||
        !ReadFile(file.get(), &header, sizeof(header), &read, nullptr) || read != sizeof(header)) return false;
    return header.Machine == IMAGE_FILE_MACHINE_I386 && (header.Characteristics & IMAGE_FILE_DLL) != 0;
}

int wmain(int argc, wchar_t **argv)
{
    if (argc != 3) {
        std::fwprintf(stderr, L"Usage: goldsrc_injector.exe <hl.exe PID> <injectable DLL path>\n");
        return 2;
    }
    wchar_t *end = nullptr;
    unsigned long pid = wcstoul(argv[1], &end, 10);
    if (!*argv[1] || *end || pid == 0 || pid == GetCurrentProcessId()) {
        std::fwprintf(stderr, L"Invalid process ID.\n"); return 2;
    }
    DWORD length = GetFullPathNameW(argv[2], 0, nullptr, nullptr);
    if (!length || length > 32767) { std::fwprintf(stderr, L"Invalid DLL path.\n"); return 2; }
    std::wstring path(length, L'\0');
    DWORD written = GetFullPathNameW(argv[2], length, &path[0], nullptr);
    if (!written || written >= length) { std::fwprintf(stderr, L"Cannot resolve DLL path.\n"); return 2; }
    path.resize(written);
    const wchar_t *file_name = wcsrchr(path.c_str(), L'\\');
    file_name = file_name ? file_name + 1 : path.c_str();
    if (_wcsicmp(file_name, L"client.dll") == 0) {
        std::fwprintf(stderr, L"The SDK client.dll is not an injectable payload.\n"); return 2;
    }
    if (!is_x86_dll(path.c_str())) { std::fwprintf(stderr, L"DLL must be a readable x86 PE DLL.\n"); return 2; }
    MODULEENTRY32W game = {};
    if (!find_module(pid, L"hl.exe", game)) { std::fwprintf(stderr, L"hl.exe not found in the selected process.\n"); return 1; }
    Handle process(OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid));
    if (!process.valid()) { std::fwprintf(stderr, L"OpenProcess failed (%lu).\n", GetLastError()); return 1; }
    BOOL local_wow = FALSE, remote_wow = FALSE;
    if (!IsWow64Process(GetCurrentProcess(), &local_wow) || !IsWow64Process(process.get(), &remote_wow) || local_wow != remote_wow) {
        std::fwprintf(stderr, L"Target architecture does not match this x86 loader.\n"); return 1;
    }
    auto loader = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
    HMODULE owner = nullptr;
    if (!loader || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                       reinterpret_cast<LPCWSTR>(loader), &owner)) {
        std::fwprintf(stderr, L"Cannot locate local LoadLibraryW module.\n"); return 1;
    }
    wchar_t owner_path[MAX_PATH] = {};
    DWORD owner_len = GetModuleFileNameW(owner, owner_path, MAX_PATH);
    if (!owner_len || owner_len >= MAX_PATH) { std::fwprintf(stderr, L"Cannot resolve loader module.\n"); return 1; }
    const wchar_t *owner_name = wcsrchr(owner_path, L'\\');
    owner_name = owner_name ? owner_name + 1 : owner_path;
    MODULEENTRY32W remote_owner = {};
    if (!find_module(pid, owner_name, remote_owner) || _wcsicmp(owner_path, remote_owner.szExePath) != 0) {
        std::fwprintf(stderr, L"Target loader module does not match local module.\n"); return 1;
    }
    uintptr_t offset = reinterpret_cast<uintptr_t>(loader) - reinterpret_cast<uintptr_t>(owner);
    if (offset >= remote_owner.modBaseSize) { std::fwprintf(stderr, L"LoadLibraryW RVA outside module.\n"); return 1; }
    auto remote_loader = reinterpret_cast<LPTHREAD_START_ROUTINE>(reinterpret_cast<uintptr_t>(remote_owner.modBaseAddr) + offset);
    SIZE_T bytes = (path.size() + 1) * sizeof(wchar_t);
    void *remote_path = VirtualAllocEx(process.get(), nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!remote_path) { std::fwprintf(stderr, L"VirtualAllocEx failed (%lu).\n", GetLastError()); return 1; }
    SIZE_T copied = 0;
    if (!WriteProcessMemory(process.get(), remote_path, path.c_str(), bytes, &copied) || copied != bytes) {
        std::fwprintf(stderr, L"WriteProcessMemory failed (%lu).\n", GetLastError());
        VirtualFreeEx(process.get(), remote_path, 0, MEM_RELEASE); return 1;
    }
    Handle thread(CreateRemoteThread(process.get(), nullptr, 0, remote_loader, remote_path, 0, nullptr));
    if (!thread.valid()) {
        std::fwprintf(stderr, L"CreateRemoteThread failed (%lu).\n", GetLastError());
        VirtualFreeEx(process.get(), remote_path, 0, MEM_RELEASE); return 1;
    }
    DWORD wait = WaitForSingleObject(thread.get(), 15000);
    if (wait != WAIT_OBJECT_0) {
        // The loader thread can still be reading the path; retain it rather than free live memory.
        std::fwprintf(stderr, L"Load timed out or wait failed; result unknown.\n"); return 1;
    }
    DWORD module = 0;
    bool ok = GetExitCodeThread(thread.get(), &module) && module != 0;
    VirtualFreeEx(process.get(), remote_path, 0, MEM_RELEASE);
    if (!ok) { std::fwprintf(stderr, L"LoadLibraryW failed in target.\n"); return 1; }
    std::wprintf(L"DLL loaded into PID %lu (module 0x%08lx). Initialization is the DLL's responsibility.\n", pid, module);
    return 0;
}

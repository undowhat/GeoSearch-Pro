#include "CrashHandler.h"

#include <windows.h>
#include <geosearch/geosearch.h>

#include <cstdio>
#include <cwchar>

namespace gsnative {

namespace {

LONG WINAPI unhandled_exception_logger(EXCEPTION_POINTERS* ep) {
    if (!ep || !ep->ExceptionRecord) return EXCEPTION_CONTINUE_SEARCH;

    wchar_t base[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    wchar_t dir[MAX_PATH + 32]{};
    wchar_t log_path[MAX_PATH + 64]{};
    if (n > 0 && n < MAX_PATH) {
        std::swprintf(dir, ARRAYSIZE(dir), L"%s\\GeoSearch", base);
        CreateDirectoryW(dir, nullptr);
        std::swprintf(log_path, ARRAYSIZE(log_path), L"%s\\crash.log", dir);
    } else {
        std::swprintf(log_path, ARRAYSIZE(log_path), L"crash.log");
    }

    HANDLE hf = CreateFileW(
        log_path,
        FILE_APPEND_DATA,
        FILE_SHARE_READ,
        nullptr,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (hf == INVALID_HANDLE_VALUE) return EXCEPTION_CONTINUE_SEARCH;

    SYSTEMTIME st{};
    GetLocalTime(&st);

    void* addr = ep->ExceptionRecord->ExceptionAddress;
    HMODULE mod = nullptr;
    wchar_t mod_name[MAX_PATH]{};
    uintptr_t rva = 0;
    if (GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            static_cast<LPCWSTR>(addr),
            &mod) && mod) {
        GetModuleFileNameW(mod, mod_name, MAX_PATH);
        rva = reinterpret_cast<uintptr_t>(addr) - reinterpret_cast<uintptr_t>(mod);
    }

    const uint32_t abi = gs_get_abi_version();
    char line[1024]{};
    char mod_u8[MAX_PATH * 2]{};
    WideCharToMultiByte(CP_UTF8, 0, mod_name, -1, mod_u8, sizeof(mod_u8), nullptr, nullptr);

    int len = std::snprintf(
        line,
        sizeof(line),
        "[%04u-%02u-%02u %02u:%02u:%02u] EXC=0x%08lX ADDR=0x%p RVA=0x%llX MOD=%s ABI=%u.%u.%u\r\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
        ep->ExceptionRecord->ExceptionCode,
        addr,
        static_cast<unsigned long long>(rva),
        mod_u8[0] ? mod_u8 : "<unknown>",
        (abi >> 16) & 0xFFu, (abi >> 8) & 0xFFu, abi & 0xFFu);

    if (len > 0) {
        DWORD written = 0;
        WriteFile(hf, line, static_cast<DWORD>(len), &written, nullptr);
    }
    CloseHandle(hf);
    return EXCEPTION_CONTINUE_SEARCH;
}

} // namespace

void install_crash_handler() {
    SetUnhandledExceptionFilter(&unhandled_exception_logger);
}

} // namespace gsnative

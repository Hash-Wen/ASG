#include "crash_dump.h"

#if defined(_WIN32)

#include <windows.h>
#include <dbghelp.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <string>

namespace
{

using MiniDumpWriteDumpFn = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
                                          PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);

// 函数指针与目录都在 `install` 时确定：崩溃时再 `LoadLibrary` 可能因为堆已损坏而失败，
// 这是 Windows 上写 minidump 的标准做法（提前解析，之后只用指针）。
MiniDumpWriteDumpFn g_write_dump = nullptr;
std::wstring g_dump_dir;
bool g_installed = false;
bool g_writing = false; // 防重入：写 dump 过程中再次崩溃就不再递归

std::wstring widen(const char* text)
{
    if (text == nullptr || text[0] == '\0')
    {
        return {};
    }
    const int len = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
    if (len <= 0)
    {
        return {};
    }
    std::wstring out(static_cast<std::size_t>(len - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text, -1, out.data(), len);
    return out;
}

std::wstring exe_directory()
{
    wchar_t buffer[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
    {
        return L".";
    }
    std::wstring path(buffer, n);
    const auto pos = path.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? std::wstring(L".") : path.substr(0, pos);
}

std::wstring make_dump_path()
{
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t name[160]{};
    swprintf_s(name, L"crash_%04u%02u%02u_%02u%02u%02u_pid%lu.dmp", st.wYear, st.wMonth, st.wDay, st.wHour,
               st.wMinute, st.wSecond, static_cast<unsigned long>(GetCurrentProcessId()));

    std::wstring path = g_dump_dir;
    if (!path.empty() && path.back() != L'\\' && path.back() != L'/')
    {
        path += L'\\';
    }
    path += name;
    return path;
}

// `info` 为 nullptr ⇒ 只有 terminate / purecall 等「没有 SEH 上下文」的路径会走到。
void write_dump(EXCEPTION_POINTERS* info, const char* reason)
{
    if (g_write_dump == nullptr || g_writing)
    {
        return;
    }
    g_writing = true;

    const std::wstring path = make_dump_path();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        std::fprintf(stderr, "[crash] (%s) cannot create dump file, GetLastError=%lu\n", reason, GetLastError());
        std::fflush(stderr);
        return;
    }

    MINIDUMP_EXCEPTION_INFORMATION mei{};
    mei.ThreadId = GetCurrentThreadId();
    mei.ExceptionPointers = info;
    mei.ClientPointers = FALSE;

    // 只带「需要的东西」：数据段（全局/静态变量）+ 线程信息 + 句柄表。
    // 不加 `MiniDumpWithFullMemory`：倾斜摄影场景动辄几百 MB，dump 会大到没法传。
    const MINIDUMP_TYPE type =
        static_cast<MINIDUMP_TYPE>(MiniDumpWithDataSegs | MiniDumpWithHandleData | MiniDumpWithThreadInfo);

    const BOOL ok = g_write_dump(GetCurrentProcess(), GetCurrentProcessId(), file, type,
                                 (info != nullptr) ? &mei : nullptr, nullptr, nullptr);
    CloseHandle(file);

    if (ok)
    {
        std::fwprintf(stdout, L"[crash] (%hs) dump written: %s\n", reason, path.c_str());
    }
    else
    {
        std::fprintf(stderr, "[crash] (%s) MiniDumpWriteDump failed, GetLastError=%lu\n", reason,
                     GetLastError());
        std::fwprintf(stderr, L"[crash] intended path: %s\n", path.c_str());
    }
    std::fflush(stdout);
    std::fflush(stderr);
}

LONG WINAPI on_unhandled_exception(EXCEPTION_POINTERS* info)
{
    write_dump(info, "unhandled SEH");
    // 交给系统继续默认处理（弹「程序已停止工作」并终止）——已经拿到 dump，不必改变语义。
    return EXCEPTION_CONTINUE_SEARCH;
}

void on_terminate()
{
    write_dump(nullptr, "std::terminate");
    std::abort();
}

void on_purecall()
{
    write_dump(nullptr, "pure virtual call");
    std::abort();
}

void on_invalid_parameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
{
    write_dump(nullptr, "invalid CRT parameter");
    std::abort();
}

} // namespace

void install_crash_dump_handler(const char* dump_dir)
{
    if (g_installed)
    {
        return;
    }
    g_installed = true;

    // 提前解析 dbghelp（崩溃时再 LoadLibrary 可能失败）。
    if (g_write_dump == nullptr)
    {
        if (HMODULE module = LoadLibraryW(L"dbghelp.dll"); module != nullptr)
        {
            g_write_dump =
                reinterpret_cast<MiniDumpWriteDumpFn>(reinterpret_cast<void*>(GetProcAddress(module, "MiniDumpWriteDump")));
        }
    }
    if (g_write_dump == nullptr)
    {
        std::fprintf(stderr, "[crash] dbghelp.dll / MiniDumpWriteDump not available, crash dump disabled\n");
        return;
    }

    // 目录优先级：参数 > 环境变量 > exe 目录。
    if (dump_dir != nullptr && dump_dir[0] != '\0')
    {
        g_dump_dir = widen(dump_dir);
    }
    if (g_dump_dir.empty())
    {
        char env[MAX_PATH * 4]{};
        const DWORD n = GetEnvironmentVariableA("ASG_CRASH_DUMP_DIR", env, static_cast<DWORD>(sizeof(env)));
        if (n > 0 && n < sizeof(env))
        {
            g_dump_dir = widen(env);
        }
    }
    if (g_dump_dir.empty())
    {
        g_dump_dir = exe_directory();
    }

    SetUnhandledExceptionFilter(on_unhandled_exception);
    std::set_terminate(on_terminate);
    _set_purecall_handler(on_purecall);
    _set_invalid_parameter_handler(on_invalid_parameter);
    // 别让 CRT 在断言/参数错误时弹「调试/中止/忽略」对话框把进程挂住。
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);

    std::fwprintf(stdout, L"[crash] dump directory: %s\n", g_dump_dir.c_str());
    std::fflush(stdout);
}

#endif // _WIN32

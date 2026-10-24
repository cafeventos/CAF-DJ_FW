#include "Platform.h"

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <tlhelp32.h>
 #include <shellapi.h>
 #include <string>
 #include <vector>
 #include <algorithm>
 #include <cwctype>
 #pragma comment (lib, "version.lib")
 #pragma comment (lib, "shell32.lib")
#endif

namespace cafdj::platform
{
void forceForeground (void* nativeWindowHandle)
{
   #if defined (_WIN32)
    auto hwnd = static_cast<HWND> (nativeWindowHandle);

    if (hwnd == nullptr)
        return;

    if (IsIconic (hwnd))
        ShowWindow (hwnd, SW_RESTORE);

    // Liga temporariamente a nossa fila de teclado a da janela que esta na frente;
    // assim o Windows aceita entregar o foco para nos.
    const DWORD foregroundThread = GetWindowThreadProcessId (GetForegroundWindow(), nullptr);
    const DWORD ourThread = GetCurrentThreadId();
    const bool attached = foregroundThread != 0 && foregroundThread != ourThread
                          && AttachThreadInput (foregroundThread, ourThread, TRUE);

    SetForegroundWindow (hwnd);
    BringWindowToTop (hwnd);
    SetActiveWindow (hwnd);
    SetFocus (hwnd);

    if (attached)
        AttachThreadInput (foregroundThread, ourThread, FALSE);
   #else
    (void) nativeWindowHandle;
   #endif
}

#if defined (_WIN32)
namespace
{
    std::vector<std::wstring> stoppedPrograms;

    std::wstring lower (std::wstring s)
    {
        std::transform (s.begin(), s.end(), s.begin(), [] (wchar_t c) { return (wchar_t) std::towlower (c); });
        return s;
    }

    /** A "descricao" do arquivo (o que o Gerenciador de Tarefas mostra: "loopback MIDI communication"). */
    std::wstring fileDescription (const std::wstring& path)
    {
        DWORD ignored = 0;
        const DWORD size = GetFileVersionInfoSizeW (path.c_str(), &ignored);

        if (size == 0)
            return {};

        std::vector<unsigned char> data (size);

        if (! GetFileVersionInfoW (path.c_str(), 0, size, data.data()))
            return {};

        struct Lang { WORD language, codePage; }* langs = nullptr;
        UINT langBytes = 0;

        if (! VerQueryValueW (data.data(), L"\\VarFileInfo\\Translation", (void**) &langs, &langBytes) || langBytes < sizeof (Lang))
            return {};

        wchar_t key[64];
        wsprintfW (key, L"\\StringFileInfo\\%04x%04x\\FileDescription", langs[0].language, langs[0].codePage);
        wchar_t* text = nullptr;
        UINT len = 0;

        if (VerQueryValueW (data.data(), key, (void**) &text, &len) && text != nullptr)
            return text;

        return {};
    }
}
#endif

int stopLoopMidi()
{
   #if defined (_WIN32)
    int count = 0;
    HANDLE snap = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);

    if (snap == INVALID_HANDLE_VALUE)
        return 0;

    PROCESSENTRY32W pe {};
    pe.dwSize = sizeof (pe);

    for (BOOL ok = Process32FirstW (snap, &pe); ok; ok = Process32NextW (snap, &pe))
    {
        const auto exe = lower (pe.szExeFile);
        const bool byName = exe == L"loopmidi.exe";

        HANDLE query = OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);

        if (query == nullptr)
            continue;

        wchar_t path[MAX_PATH * 2] = {};
        DWORD pathLen = (DWORD) (sizeof (path) / sizeof (path[0]));
        const bool havePath = QueryFullProcessImageNameW (query, 0, path, &pathLen) != 0;
        CloseHandle (query);

        // Pelo nome do arquivo, ou pela descricao (caso o nome seja outro).
        const bool match = byName || (havePath && lower (fileDescription (path)).find (L"loopback midi") != std::wstring::npos);

        if (! match)
            continue;

        HANDLE proc = OpenProcess (PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);

        if (proc == nullptr)
            continue;

        if (TerminateProcess (proc, 0))
        {
            WaitForSingleObject (proc, 2000);
            ++count;

            if (havePath && std::find (stoppedPrograms.begin(), stoppedPrograms.end(), std::wstring (path)) == stoppedPrograms.end())
                stoppedPrograms.push_back (path);
        }

        CloseHandle (proc);
    }

    CloseHandle (snap);
    return count;
   #else
    return 0;
   #endif
}

void restartLoopMidi()
{
   #if defined (_WIN32)
    for (auto& p : stoppedPrograms)
        ShellExecuteW (nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWMINNOACTIVE);

    stoppedPrograms.clear();
   #endif
}
}


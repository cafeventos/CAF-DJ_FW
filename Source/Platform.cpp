#include "Platform.h"

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <winioctl.h>
 #include <tlhelp32.h>
 #include <shellapi.h>
 #include <string>
 #include <vector>
 #include <algorithm>
 #include <cwctype>
 #pragma comment (lib, "version.lib")
 #pragma comment (lib, "shell32.lib")
 #pragma comment (lib, "advapi32.lib")
 #pragma comment (lib, "user32.lib")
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
    /** Nome do arquivo do programa de um processo ("caf-dj.exe"), em minusculas. */
    std::wstring exeNameOf (DWORD pid)
    {
        std::wstring name;

        if (auto process = OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid))
        {
            wchar_t path[MAX_PATH * 2] = {};
            DWORD size = (DWORD) (sizeof (path) / sizeof (path[0]));

            if (QueryFullProcessImageNameW (process, 0, path, &size))
            {
                name.assign (path, size);
                const auto slash = name.find_last_of (L"\\/");

                if (slash != std::wstring::npos)
                    name = name.substr (slash + 1);
            }

            CloseHandle (process);
        }

        std::transform (name.begin(), name.end(), name.begin(), [] (wchar_t c) { return (wchar_t) std::towlower (c); });
        return name;
    }

    struct OtherWindowSearch
    {
        DWORD ourPid = 0;
        std::wstring ourExe;
        HWND main = nullptr, any = nullptr;
    };

    BOOL CALLBACK findOtherCafDj (HWND hwnd, LPARAM param)
    {
        auto& s = *reinterpret_cast<OtherWindowSearch*> (param);

        if (! IsWindowVisible (hwnd) && ! IsIconic (hwnd))
            return TRUE;

        DWORD pid = 0;
        GetWindowThreadProcessId (hwnd, &pid);

        if (pid == 0 || pid == s.ourPid || exeNameOf (pid) != s.ourExe)
            return TRUE;

        wchar_t title[256] = {};
        GetWindowTextW (hwnd, title, 255);

        if (std::wstring (title) == L"CAF-DJ for Windows")
        {
            s.main = hwnd;
            return FALSE;
        }

        if (s.any == nullptr && title[0] != 0)
            s.any = hwnd;

        return TRUE;
    }
}

int claimSingleInstance()
{
    // A trava fica com este processo ate ele fechar (o Windows solta sozinho, mesmo se o programa cair).
    static HANDLE lock = nullptr;

    if (lock != nullptr)
        return 0;

    lock = CreateMutexW (nullptr, FALSE, L"Local\\CAF-DJ for Windows - um so");

    if (lock == nullptr || GetLastError() != ERROR_ALREADY_EXISTS)
        return 0;

    CloseHandle (lock);
    lock = nullptr;

    OtherWindowSearch s;
    s.ourPid = GetCurrentProcessId();
    s.ourExe = exeNameOf (s.ourPid);
    EnumWindows (&findOtherCafDj, reinterpret_cast<LPARAM> (&s));

    const HWND other = s.main != nullptr ? s.main : s.any;

    if (other == nullptr)
        return 2;

    if (IsIconic (other))
        ShowWindow (other, SW_RESTORE);

    // Este processo acabou de ser aberto pelo DJ: o Windows deixa ele passar o foco para o outro.
    SetForegroundWindow (other);
    return 1;
}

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
#else
int claimSingleInstance() { return 0; }
#endif

bool voicemeeterRunning()
{
   #if defined (_WIN32)
    HANDLE snap = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);

    if (snap == INVALID_HANDLE_VALUE)
        return true;        // sem saber, nao avisa

    PROCESSENTRY32W pe {};
    pe.dwSize = sizeof (pe);
    bool found = false;

    // voicemeeter.exe, voicemeeterpro.exe (Banana), voicemeeter8.exe (Potato) e as versoes _x64/x64.
    for (BOOL ok = Process32FirstW (snap, &pe); ok && ! found; ok = Process32NextW (snap, &pe))
        found = lower (pe.szExeFile).rfind (L"voicemeeter", 0) == 0;

    CloseHandle (snap);
    return found;
   #else
    return true;
   #endif
}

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

int physicalDiskOf (const wchar_t* path)
{
   #if defined (_WIN32)
    if (path == nullptr || path[0] == 0 || path[1] != L':')
        return -1;

    // \\.\D: com acesso 0: o Windows responde o numero do disco sem pedir administrador.
    const wchar_t volume[] = { L'\\', L'\\', L'.', L'\\', path[0], L':', 0 };
    HANDLE h = CreateFileW (volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);

    if (h == INVALID_HANDLE_VALUE)
        return -1;

    STORAGE_DEVICE_NUMBER n {};
    DWORD bytes = 0;
    const BOOL ok = DeviceIoControl (h, IOCTL_STORAGE_GET_DEVICE_NUMBER, nullptr, 0, &n, sizeof (n), &bytes, nullptr);
    CloseHandle (h);
    return ok ? (int) n.DeviceNumber : -1;
   #else
    (void) path;
    return -1;
   #endif
}

bool screenReaderRunning()
{
   #if defined (_WIN32)
    BOOL ligado = FALSE;

    if (SystemParametersInfoW (SPI_GETSCREENREADER, 0, &ligado, 0) && ligado)
        return true;

    // O aviso do Windows as vezes fica desligado: procura o NVDA pelo nome.
    bool achou = false;
    HANDLE foto = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);

    if (foto == INVALID_HANDLE_VALUE)
        return false;

    PROCESSENTRY32W p {};
    p.dwSize = sizeof (p);

    for (BOOL ok = Process32FirstW (foto, &p); ok && ! achou; ok = Process32NextW (foto, &p))
        achou = _wcsicmp (p.szExeFile, L"nvda.exe") == 0;

    CloseHandle (foto);
    return achou;
   #else
    return false;
   #endif
}

std::wstring videoAdapter()
{
   #if defined (_WIN32)
    DISPLAY_DEVICEW d {};
    d.cb = sizeof (d);

    for (DWORD i = 0; EnumDisplayDevicesW (nullptr, i, &d, 0); ++i, d = DISPLAY_DEVICEW {}, d.cb = sizeof (d))
    {
        if ((d.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) == 0)
            continue;

        std::wstring nome (d.DeviceString);

        // A chave da placa no registro: \Registry\Machine\System\...\Video\{...}\0000
        std::wstring chave (d.DeviceKey);
        const std::wstring prefixo = L"\\Registry\\Machine\\";

        if (chave.size() > prefixo.size() && _wcsnicmp (chave.c_str(), prefixo.c_str(), prefixo.size()) == 0)
        {
            chave = chave.substr (prefixo.size());
            wchar_t versao[128] = {};
            DWORD tamanho = sizeof (versao);

            if (RegGetValueW (HKEY_LOCAL_MACHINE, chave.c_str(), L"DriverVersion", RRF_RT_REG_SZ,
                              nullptr, versao, &tamanho) == ERROR_SUCCESS)
                nome += L", driver " + std::wstring (versao);
        }

        return nome;
    }
   #endif
    return {};
}

int diskIsSsd (const wchar_t* path)
{
   #if defined (_WIN32)
    if (path == nullptr || path[0] == 0 || path[1] != L':')
        return -1;

    const wchar_t volume[] = { L'\\', L'\\', L'.', L'\\', path[0], L':', 0 };
    HANDLE h = CreateFileW (volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);

    if (h == INVALID_HANDLE_VALUE)
        return -1;

    // "Tem penalidade de busca" = tem cabeca que se move = HD. Funciona sem pedir administrador.
    STORAGE_PROPERTY_QUERY q {};
    q.PropertyId = StorageDeviceSeekPenaltyProperty;
    q.QueryType = PropertyStandardQuery;
    DEVICE_SEEK_PENALTY_DESCRIPTOR r {};
    DWORD bytes = 0;
    const BOOL ok = DeviceIoControl (h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof (q), &r, sizeof (r), &bytes, nullptr);
    CloseHandle (h);

    if (! ok || bytes < sizeof (r))
        return -1;

    return r.IncursSeekPenalty ? 0 : 1;
   #else
    (void) path;
    return -1;
   #endif
}

void lowerThisThreadPriority()
{
   #if defined (_WIN32)
    SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_LOWEST);
   #endif
}
}

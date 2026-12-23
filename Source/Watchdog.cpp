#include "Watchdog.h"
#include "Settings.h"
#include "SlowLog.h"
#include "Queda.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <dbghelp.h>
 #include <psapi.h>
 #pragma comment (lib, "dbghelp.lib")
 #pragma comment (lib, "psapi.lib")
#endif

namespace cafdj
{
std::atomic<Watchdog*> Watchdog::running { nullptr };
std::atomic<int> Watchdog::pausas { 0 };
std::atomic<juce::uint32> Watchdog::pausaDesde { 0 };
std::atomic<unsigned long> Watchdog::windowThreadId { 0 };

void Watchdog::noteWindowThread()
{
   #if JUCE_WINDOWS
    if (windowThreadId.load (std::memory_order_relaxed) == 0)
        windowThreadId.store ((unsigned long) GetCurrentThreadId());
   #endif
}

juce::String Watchdog::sampleWindowStack()
{
   #if JUCE_WINDOWS && (defined (_M_X64) || defined (__x86_64__))
    const DWORD id = (DWORD) windowThreadId.load();

    if (id == 0 || id == GetCurrentThreadId())     // pausar a si mesmo nunca acabaria
        return {};

    HANDLE th = OpenThread (THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, id);

    if (th == nullptr)
        return {};

    // Tudo alocado antes de pausar a janela: com ela pausada, nada de memoria nova (ela pode estar
    // segurando a trava do heap, e o vigia ficaria preso esperando por ela).
    constexpr size_t bytes = 16 * 1024;
    std::vector<DWORD64> pilha (bytes / sizeof (DWORD64), 0);
    CONTEXT ctx {};
    ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    SIZE_T lidos = 0;
    bool ok = false;

    if (SuspendThread (th) != (DWORD) -1)
    {
        if (GetThreadContext (th, &ctx))
        {
            ok = true;
            ReadProcessMemory (GetCurrentProcess(), (LPCVOID) ctx.Rsp, pilha.data(), bytes, &lidos);

            // A pilha acaba antes dos 16 KB: le o que der, pagina por pagina.
            if (lidos == 0)
                for (size_t n = bytes - 4096; n >= 4096 && lidos == 0; n -= 4096)
                    ReadProcessMemory (GetCurrentProcess(), (LPCVOID) ctx.Rsp, pilha.data(), n, &lidos);
        }

        ResumeThread (th);
    }

    CloseHandle (th);

    if (! ok)
        return {};

    // Agora, com a janela ja solta: em que modulo cai cada endereco.
    struct Modulo { DWORD64 base, fim; juce::String nome; };
    std::vector<Modulo> modulos;
    HMODULE hs[512];
    DWORD precisou = 0;

    if (EnumProcessModules (GetCurrentProcess(), hs, sizeof (hs), &precisou))
    {
        const DWORD n = juce::jmin ((DWORD) (precisou / sizeof (HMODULE)), (DWORD) 512);

        for (DWORD i = 0; i < n; ++i)
        {
            MODULEINFO mi {};
            wchar_t nome[MAX_PATH] = {};

            if (GetModuleInformation (GetCurrentProcess(), hs[i], &mi, sizeof (mi))
                && GetModuleBaseNameW (GetCurrentProcess(), hs[i], nome, MAX_PATH) > 0)
                modulos.push_back ({ (DWORD64) mi.lpBaseOfDll, (DWORD64) mi.lpBaseOfDll + mi.SizeOfImage, juce::String (nome) });
        }
    }

    auto ondeCai = [&modulos] (DWORD64 a) -> juce::String
    {
        for (auto& m : modulos)
            if (a >= m.base && a < m.fim)
                return m.nome + "+0x" + juce::String::toHexString ((juce::int64) (a - m.base));

        return {};
    };

    juce::StringArray achados;
    const auto agora = ondeCai (ctx.Rip);
    juce::String s ("a janela estava em " + (agora.isNotEmpty() ? agora : juce::String ("endereco fora dos modulos")));

    // Enderecos de retorno candidatos (como o Ferramentas/ler-dump.py): os que caem em modulos.
    for (size_t i = 0; i < lidos / sizeof (DWORD64) && achados.size() < 24; ++i)
    {
        const auto onde = ondeCai (pilha[i]);

        if (onde.isNotEmpty() && ! achados.contains (onde))
            achados.add (onde);
    }

    if (! achados.isEmpty())
        s << "; pilha: " << achados.joinIntoString (", ");

    return s;
   #else
    return {};
   #endif
}

std::atomic<int> Watchdog::paradasNaPlaca { 0 };

bool Watchdog::presaNaPlacaDeVideo (const juce::String& amostra)
{
    // Os modulos do desenho pela placa: o Direct2D e o Direct3D do Windows e os drivers das placas
    // (Intel: igd...; NVIDIA: nvwgf...; AMD: atidxx... ou amdxx...).
    const auto s = amostra.toLowerCase();

    for (auto m : { "d3d11.dll", "dxgi.dll", "d2d1.dll", "igd10", "igd12", "nvwgf", "atidxx", "amdxx" })
        if (s.contains (m))
            return true;

    return false;
}

Watchdog::Pausa::Pausa()
{
    if (pausas.fetch_add (1) == 0)
        pausaDesde.store (now());
}

Watchdog::Pausa::~Pausa()
{
    if (pausas.fetch_sub (1) <= 1)
    {
        pausas.store (0);

        if (auto* w = running.load())
            w->beat();      // a janela volta a responder agora: o relogio recomeca daqui
    }
}

bool Watchdog::pausado()
{
    if (pausas.load() <= 0)
        return false;

    // Rede de seguranca: uma caixa que nunca se fecha nao desliga o vigia para sempre.
    return (int) (now() - pausaDesde.load()) < 10 * 60 * 1000;
}

Watchdog::Watchdog (int limitMs, std::function<void (int)> hangHandler, int shortLimitMs, std::function<void (int)> shortHandler)
    : juce::Thread ("CAF-DJ vigia da janela"), limit (limitMs), shortLimit (shortLimitMs),
      onHang (std::move (hangHandler)), onShort (std::move (shortHandler))
{
    beat();
    startThread (juce::Thread::Priority::low);
}

Watchdog::~Watchdog()
{
    stopThread (2000);
}

juce::uint32 Watchdog::now()
{
   #if JUCE_WINDOWS
    // Nao conta o tempo suspenso ou hibernado. Assim, um computador lento demais (por exemplo, sem
    // memoria) conta como travamento, e o vigia anota; antes ele achava que era o computador dormindo.
    ULONGLONG t = 0;
    QueryUnbiasedInterruptTime (&t);
    return (juce::uint32) (t / 10000);
   #else
    return juce::Time::getMillisecondCounter();
   #endif
}

void Watchdog::run()
{
    bool reported = false;
    bool shortTaken = false;
    int step = juce::jmax (50, limit / 8);

    if (shortLimit > 0)
        step = juce::jmin (step, juce::jmax (50, shortLimit / 6));
   #if ! JUCE_WINDOWS
    auto lastCheck = now();
   #endif

    juce::uint32 ultimoReforco = now();

    while (! threadShouldExit())
    {
        wait (step);

        const auto t = now();

        // Algum driver pode trocar o guarda de queda do Windows: a cada 10 s ele volta a ser o do CAF-DJ.
        if ((int) (t - ultimoReforco) >= 10000)
        {
            ultimoReforco = t;
            Queda::reforcar();
        }

       #if ! JUCE_WINDOWS
        // Sem o relogio do Windows: um salto grande do proprio vigia e o computador dormindo.
        if ((int) (t - lastCheck) > juce::jmax (limit / 2, step * 4))
            lastBeat.store (t);

        lastCheck = t;
       #endif

        if (pausado())
        {
            lastBeat.store (t);     // caixa do Windows aberta: a janela calada nao e travamento
            reported = false;
            shortTaken = false;
            continue;
        }

        const int stuck = (int) (t - lastBeat.load());

        // Tela parada curta: olhar onde a janela esta enquanto ela ainda esta parada mostra o que ela
        // esperava (o disco? o NVDA? o desenho?). So uma linha no lentidao.txt; nada da janela.
        if (shortLimit > 0 && stuck >= shortLimit && ! shortTaken)
        {
            shortTaken = true;
            shorts.fetch_add (1);

            if (onShort)
                onShort (stuck);
            else
            {
                const auto onde = sampleWindowStack();

                if (onde.isNotEmpty())
                    SlowLog::write ("tela parada, vista pelo vigia: " + onde, (double) stuck);

                if (presaNaPlacaDeVideo (onde))
                    paradasNaPlaca.fetch_add (1);
            }
        }

        if (stuck < juce::jmax (1, shortLimit))
            shortTaken = false;

        if (stuck < limit)
        {
            reported = false;       // voltou a responder: o proximo travamento e anotado de novo
            continue;
        }

        if (reported)
            continue;

        reported = true;
        hangs.fetch_add (1);

        if (onHang)
        {
            onHang (stuck);
            continue;
        }

        // Daqui nao se mexe em nada da janela (ela esta parada): so arquivos.
        const auto dump = writeDump();
        SlowLog::write ("janela travada (o vigia percebeu)"
                            + (dump.existsAsFile() ? ", foto em " + dump.getFileName() : juce::String()),
                        (double) stuck);
    }
}

juce::File Watchdog::writeDump (const juce::String& prefix)
{
   #if JUCE_WINDOWS
    auto folder = Settings::dataFolder();

    // Guarda so as 3 fotos mais novas (de cada tipo).
    auto old = folder.findChildFiles (juce::File::findFiles, false, prefix + "-*.dmp");
    std::sort (old.begin(), old.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getLastModificationTime() > b.getLastModificationTime(); });

    for (int i = 2; i < old.size(); ++i)
        old.getReference (i).deleteFile();

    auto file = folder.getChildFile (prefix + "-" + juce::Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S") + ".dmp");
    HANDLE h = CreateFileW (file.getFullPathName().toWideCharPointer(), GENERIC_WRITE, 0, nullptr,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    if (h == INVALID_HANDLE_VALUE)
        return {};

    // Pilha de todas as threads, sem a memoria toda (arquivo pequeno, de algumas centenas de KB).
    const auto type = (MINIDUMP_TYPE) (MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
    const BOOL ok = MiniDumpWriteDump (GetCurrentProcess(), GetCurrentProcessId(), h, type, nullptr, nullptr, nullptr);
    CloseHandle (h);

    if (! ok)
    {
        file.deleteFile();
        return {};
    }

    return file;
   #else
    juce::ignoreUnused (prefix);
    return {};
   #endif
}
}

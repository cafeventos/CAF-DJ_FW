#include "Watchdog.h"
#include "Settings.h"
#include "SlowLog.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <dbghelp.h>
 #pragma comment (lib, "dbghelp.lib")
#endif

namespace cafdj
{
std::atomic<Watchdog*> Watchdog::running { nullptr };
std::atomic<int> Watchdog::pausas { 0 };
std::atomic<juce::uint32> Watchdog::pausaDesde { 0 };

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

Watchdog::Watchdog (int limitMs, std::function<void (int)> hangHandler)
    : juce::Thread ("CAF-DJ vigia da janela"), limit (limitMs), onHang (std::move (hangHandler))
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
    const int step = juce::jmax (50, limit / 8);
   #if ! JUCE_WINDOWS
    auto lastCheck = now();
   #endif

    while (! threadShouldExit())
    {
        wait (step);

        const auto t = now();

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
            continue;
        }

        const int stuck = (int) (t - lastBeat.load());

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

juce::File Watchdog::writeDump()
{
   #if JUCE_WINDOWS
    auto folder = Settings::dataFolder();

    // Guarda so as 3 fotos mais novas.
    auto old = folder.findChildFiles (juce::File::findFiles, false, "travou-*.dmp");
    std::sort (old.begin(), old.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getLastModificationTime() > b.getLastModificationTime(); });

    for (int i = 2; i < old.size(); ++i)
        old.getReference (i).deleteFile();

    auto file = folder.getChildFile ("travou-" + juce::Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S") + ".dmp");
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
    return {};
   #endif
}
}

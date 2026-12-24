#include "CaixaArquivo.h"
#include "SlowLog.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace cafdj::CaixaArquivo
{
namespace
{
   #if JUCE_WINDOWS
    /** A caixa do Windows deste programa: janela de cima, visivel, da classe das caixas (#32770). As
        janelas do CAF-DJ sao do JUCE (outra classe), entao nao ha confusao. */
    HWND achaCaixa()
    {
        struct Busca { DWORD pid; HWND achada; } busca { GetCurrentProcessId(), nullptr };

        EnumWindows ([] (HWND h, LPARAM p) -> BOOL
        {
            auto& b = *reinterpret_cast<Busca*> (p);
            DWORD pid = 0;
            GetWindowThreadProcessId (h, &pid);

            if (pid != b.pid || ! IsWindowVisible (h))
                return TRUE;

            wchar_t classe[16] = {};
            GetClassNameW (h, classe, 16);

            if (wcscmp (classe, L"#32770") != 0)
                return TRUE;

            b.achada = h;
            return FALSE;
        }, reinterpret_cast<LPARAM> (&busca));

        return busca.achada;
    }

    /** O CAF-DJ (qualquer janela dele que nao seja a caixa) esta na frente: a caixa ficou para tras. */
    bool caixaFicouAtras (HWND caixa)
    {
        HWND frente = GetForegroundWindow();

        if (frente == nullptr || frente == caixa)
            return false;

        DWORD pid = 0;
        GetWindowThreadProcessId (frente, &pid);

        if (pid != GetCurrentProcessId())
            return false;       // o DJ foi para outro programa (Alt+Tab): nao mexe

        return GetAncestor (frente, GA_ROOTOWNER) != caixa;
    }

    class Vigia final : private juce::Timer
    {
    public:
        explicit Vigia (const char* o) : onde (o), inicio (juce::Time::getMillisecondCounter())
        {
            startTimer (150);
        }

    private:
        void timerCallback() override
        {
            const auto agora = juce::Time::getMillisecondCounter();

            if (caixa == nullptr)
            {
                caixa = achaCaixa();

                if (caixa != nullptr)
                {
                    msParaAbrir = (int) (agora - inicio);
                    abriu = agora;
                }
                else if (agora - inicio > 15000)
                {
                    // Pode ter sido cancelada muito rapido, ou nunca apareceu: anota e para.
                    SlowLog::noteEvent (textoNaoApareceu (onde, 15));
                    delete this;
                    return;
                }
            }

            if (caixa == nullptr)
                return;

            if (! IsWindow (caixa) || ! IsWindowVisible (caixa))
            {
                SlowLog::noteEvent (textoFechou (onde, msParaAbrir, (agora - abriu) / 1000.0, trazidas));
                delete this;
                return;
            }

            if (caixaFicouAtras (caixa))
            {
                ++trazidas;
                SetForegroundWindow (caixa);
            }
        }

        const char* onde;
        const juce::uint32 inicio;
        juce::uint32 abriu = 0;
        HWND caixa = nullptr;
        int msParaAbrir = 0;
        int trazidas = 0;
    };
   #endif
}

void vigiar (const char* onde)
{
   #if JUCE_WINDOWS
    new Vigia (onde);      // apaga a si mesmo quando a caixa fecha
   #else
    juce::ignoreUnused (onde);
   #endif
}

juce::String textoFechou (const char* onde, int msParaAbrir, double segundosAberta, int trazidas)
{
    return "caixa do Windows (" + juce::String (onde) + "): abriu em " + juce::String (msParaAbrir) + " ms, ficou aberta "
           + juce::String (segundosAberta, 1) + " s"
           + (trazidas > 0 ? ", trazida para a frente " + juce::String (trazidas) + (trazidas == 1 ? " vez" : " vezes")
                           : juce::String (", sem precisar trazer para a frente"));
}

juce::String textoNaoApareceu (const char* onde, int segundos)
{
    return "caixa do Windows (" + juce::String (onde) + "): nao apareceu em " + juce::String (segundos)
           + " s (cancelada logo ou nao abriu)";
}
}

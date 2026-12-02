#include "Speech.h"
#include "Lang.h"

namespace cafdj
{
namespace
{
   #if JUCE_WINDOWS
    // Funcoes exportadas pelo nvdaControllerClient.dll (licenca LGPL 2.1, da NV Access).
    using TestFn    = unsigned long (*) ();
    using SpeakFn   = unsigned long (*) (const wchar_t*);
    using CancelFn  = unsigned long (*) ();
    using BrailleFn = unsigned long (*) (const wchar_t*);

    struct NvdaBridge
    {
        NvdaBridge()
        {
            auto dll = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                           .getSiblingFile ("nvdaControllerClient.dll");

            if (dll.existsAsFile() && library.open (dll.getFullPathName()))
            {
                test    = (TestFn)    library.getFunction ("nvdaController_testIfRunning");
                speak   = (SpeakFn)   library.getFunction ("nvdaController_speakText");
                cancel  = (CancelFn)  library.getFunction ("nvdaController_cancelSpeech");
                braille = (BrailleFn) library.getFunction ("nvdaController_brailleMessage");
            }
        }

        bool isRunning() const    { return test != nullptr && speak != nullptr && test() == 0; }

        bool say (const juce::String& text, bool interrupt)
        {
            if (! isRunning())
                return false;

            if (interrupt && cancel != nullptr)
                cancel();

            speak (text.toWideCharPointer());

            if (braille != nullptr)
                braille (text.toWideCharPointer());

            return true;
        }

        juce::DynamicLibrary library;
        TestFn    test    = nullptr;
        SpeakFn   speak   = nullptr;
        CancelFn  cancel  = nullptr;
        BrailleFn braille = nullptr;
    };

    NvdaBridge& nvda()
    {
        static NvdaBridge bridge;
        return bridge;
    }
   #endif

    /** A fala sai numa thread propria.

        Toda chamada ao NVDA (falar, calar, perguntar se esta aberto) e uma conversa com o processo
        do NVDA, e conversa de processo para processo pode demorar - ou nunca responder, se o leitor
        de tela travar. Feita na thread da janela, como era antes, uma dessas chamadas congela o
        CAF-DJ inteiro: num teste de verdade a janela ficou 73 segundos sem responder. Agora a
        thread da janela so deixa o texto na fila e segue a vida; se o NVDA demorar, quem espera e
        esta thread, e o atraso vai para o relatorio de lentidao em vez de travar o programa. */
    class SpeechThread : private juce::Thread
    {
    public:
        SpeechThread() : juce::Thread ("CAF-DJ fala")  { startThread (juce::Thread::Priority::normal); }

        ~SpeechThread() override
        {
            signalThreadShouldExit();
            chegou.signal();
            stopThread (1500);
        }

        void say (const juce::String& text, bool interrupt)
        {
            {
                const juce::ScopedLock sl (lock);

                // Corta a fala anterior: o que estava na fila nao interessa mais.
                if (interrupt)
                {
                    fila.clearQuick();
                    calar = true;
                }

                // Fila curta de proposito: se o NVDA esta engasgado, falar o passado atrasa o
                // presente. Sai o mais antigo.
                while (fila.size() > 16)
                    fila.remove (0);

                fila.add (text);
            }

            chegou.signal();
        }

        void cancelNow()
        {
            {
                const juce::ScopedLock sl (lock);
                fila.clearQuick();
                calar = true;
            }

            chegou.signal();
        }

        bool connected() const      { return ligado.load(); }

        /** Quanto tempo o NVDA esta levando para responder agora (0 se nao esta devendo nada). */
        double waitingMs() const
        {
            const double desde = falandoDesde.load();
            return desde <= 0.0 ? 0.0 : juce::Time::getMillisecondCounterHiRes() - desde;
        }

    private:
        void run() override
        {
            while (! threadShouldExit())
            {
                juce::String texto;
                bool precisaCalar = false;

                {
                    const juce::ScopedLock sl (lock);
                    precisaCalar = calar;
                    calar = false;

                    if (! fila.isEmpty())
                    {
                        texto = fila[0];
                        fila.remove (0);
                    }
                }

                if (precisaCalar || texto.isNotEmpty())
                {
                    falandoDesde.store (juce::Time::getMillisecondCounterHiRes());

                   #if JUCE_WINDOWS
                    auto& n = nvda();

                    if (precisaCalar && n.cancel != nullptr)
                        n.cancel();

                    if (texto.isNotEmpty() && ! n.say (texto, false))
                        semNvda (texto);
                   #else
                    if (texto.isNotEmpty())
                        semNvda (texto);
                   #endif

                    falandoDesde.store (0.0);
                }

                // De tempo em tempo pergunta se o NVDA esta aberto, para ninguem ter que perguntar
                // isso na thread da janela.
                const double agora = juce::Time::getMillisecondCounterHiRes();

                if (agora - ultimaPergunta > 1000.0)
                {
                    ultimaPergunta = agora;
                    falandoDesde.store (agora);
                   #if JUCE_WINDOWS
                    ligado.store (nvda().isRunning());
                   #endif
                    falandoDesde.store (0.0);
                }

                {
                    const juce::ScopedLock sl (lock);

                    if (! fila.isEmpty() || calar)
                        continue;
                }

                chegou.wait (300);
            }
        }

        static void semNvda (const juce::String& texto)
        {
            juce::AccessibilityHandler::postAnnouncement (texto, juce::AccessibilityHandler::AnnouncementPriority::medium);
        }

        juce::CriticalSection lock;
        juce::StringArray fila;
        juce::WaitableEvent chegou;
        bool calar = false;
        std::atomic<bool> ligado { false };
        std::atomic<double> falandoDesde { 0.0 };
        double ultimaPergunta = 0.0;
    };

    SpeechThread& faladora()
    {
        static SpeechThread t;
        return t;
    }
}

void silenceSpeech()
{
    faladora().cancelNow();
}

bool isNvdaConnected()
{
    return faladora().connected();
}

double speechWaitingMs()
{
    return faladora().waitingMs();
}

namespace
{
    std::function<void (const juce::String&)> speechListener;
    juce::String lastSpoken;
    std::atomic<int> spokenCount { 0 };
}

juce::String lastAnnouncement()     { return lastSpoken; }
int announcementCount()             { return spokenCount.load(); }

void setSpeechListener (std::function<void (const juce::String&)> listener)
{
    speechListener = std::move (listener);
}

void announce (const juce::String& text, bool interrupt)
{
    if (text.isEmpty())
        return;     // nada a dizer (ex.: o EQ no modo Stems, que nao fala - beta6)

    DBG ("[fala] " << text);
    lastSpoken = text;
    ++spokenCount;

    if (speechListener)
    {
        speechListener (text);
        return;
    }

    // Nao espera o NVDA: deixa na fila e volta na hora. Quem fala e a thread da fala.
    faladora().say (text, interrupt);
}

juce::String timeForSpeech (double seconds)
{
    const int total = juce::jmax (0, (int) seconds);
    const int m = total / 60;
    const int s = total % 60;

    const auto secs = tr (s == 1 ? Txt::SecondOne : Txt::SecondsMany, s);

    if (m == 0)
        return secs;

    return tr (Txt::TimeAnd, tr (m == 1 ? Txt::MinuteOne : Txt::MinutesMany, m), secs);
}

juce::String durationForSpeech (double seconds)
{
    const int total = juce::jmax (0, juce::roundToInt (seconds));

    if (total < 600)
        return timeForSpeech (total);

    const int h = total / 3600;
    const int m = (total % 3600) / 60;

    const auto mins = tr (m == 1 ? Txt::MinuteOne : Txt::MinutesMany, m);

    if (h == 0)
        return mins;

    const auto hours = tr (h == 1 ? Txt::HourOne : Txt::HoursMany, h);
    return m == 0 ? hours : tr (Txt::TimeAnd, hours, mins);
}

juce::String timeShort (double seconds)
{
    const int total = juce::jmax (0, (int) seconds);
    return juce::String (total / 60) + ":" + juce::String (total % 60).paddedLeft ('0', 2);
}
}

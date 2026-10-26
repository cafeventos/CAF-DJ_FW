#include "Speech.h"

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
}

void silenceSpeech()
{
   #if JUCE_WINDOWS
    auto& n = nvda();

    if (n.isRunning() && n.cancel != nullptr)
        n.cancel();
   #endif
}

bool isNvdaConnected()
{
   #if JUCE_WINDOWS
    return nvda().isRunning();
   #else
    return false;
   #endif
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
    DBG ("[fala] " << text);
    lastSpoken = text;
    ++spokenCount;

    if (speechListener)
    {
        speechListener (text);
        return;
    }

   #if JUCE_WINDOWS
    if (nvda().say (text, interrupt))
        return;
   #endif

    juce::AccessibilityHandler::postAnnouncement (text, interrupt ? juce::AccessibilityHandler::AnnouncementPriority::high
                                                                  : juce::AccessibilityHandler::AnnouncementPriority::medium);
}

juce::String timeForSpeech (double seconds)
{
    const int total = juce::jmax (0, (int) seconds);
    const int m = total / 60;
    const int s = total % 60;

    juce::String secs = juce::String (s) + (s == 1 ? T (" segundo") : T (" segundos"));

    if (m == 0)
        return secs;

    return juce::String (m) + (m == 1 ? T (" minuto e ") : T (" minutos e ")) + secs;
}

juce::String durationForSpeech (double seconds)
{
    const int total = juce::jmax (0, juce::roundToInt (seconds));

    if (total < 600)
        return timeForSpeech (total);

    const int h = total / 3600;
    const int m = (total % 3600) / 60;

    juce::String mins = juce::String (m) + (m == 1 ? T (" minuto") : T (" minutos"));

    if (h == 0)
        return mins;

    juce::String hours = juce::String (h) + (h == 1 ? T (" hora") : T (" horas"));
    return m == 0 ? hours : hours + T (" e ") + mins;
}

juce::String timeShort (double seconds)
{
    const int total = juce::jmax (0, (int) seconds);
    return juce::String (total / 60) + ":" + juce::String (total % 60).paddedLeft ('0', 2);
}
}

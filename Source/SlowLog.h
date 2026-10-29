#pragma once

#include <JuceHeader.h>
#include "Settings.h"

namespace cafdj
{
    /** Registro do que deixa a tela parada (%APPDATA%\CAF-DJ\lentidao.txt).
        Cada operacao demorada da janela (abrir a placa de som, abrir ou fechar a porta MIDI de uma
        controladora...) fica anotada com a hora e quanto tempo levou. O Shift+F2 fala a ultima.
        Serve para achar travamentos que so acontecem no computador do DJ. */
    namespace SlowLog
    {
        /** Texto da ultima vez que a tela ficou parada (vazio = nunca). */
        inline juce::String& last()
        {
            static juce::String text;
            return text;
        }

        /** A ultima coisa que o DJ fez (tecla, janela aberta...), para o registro da tela parada. */
        inline juce::String& lastAction()
        {
            static juce::String text;
            return text;
        }

        /** As ultimas teclas que chegaram a janela, com a hora e os modificadores ("14:10:01 ctrl + Q").
            Vao para o diagnostico.txt (Shift+F2): mostram se as teclas chegaram e como chegaram,
            por exemplo com um Ctrl "preso" que o DJ nao apertou. */
        inline juce::StringArray& recentKeys()
        {
            static juce::StringArray keys;
            return keys;
        }

        inline void noteKey (const juce::String& description)
        {
            auto& keys = recentKeys();
            keys.add (juce::Time::getCurrentTime().formatted ("%H:%M:%S") + " " + description);

            while (keys.size() > 30)
                keys.remove (0);
        }

        inline void write (const juce::String& what, double ms)
        {
            const auto line = juce::Time::getCurrentTime().formatted ("%d/%m %H:%M:%S") + "  " + what
                              + ": " + juce::String (juce::roundToInt (ms)) + " ms"
                              + (lastAction().isNotEmpty() ? "  (antes: " + lastAction() + ")" : juce::String()) + "\r\n";
            auto f = Settings::dataFolder().getChildFile ("lentidao.txt");

            if (f.getSize() > 200 * 1024)
                f.deleteFile();     // nao deixa crescer sem fim

            f.appendText (line, false, false, nullptr);
        }

        /** Mede uma operacao; se passar de limitMs, anota. */
        struct Scope
        {
            explicit Scope (juce::String name, double limitMs = 300.0)
                : what (std::move (name)), limit (limitMs), start (juce::Time::getMillisecondCounterHiRes()) {}

            ~Scope()
            {
                const double ms = juce::Time::getMillisecondCounterHiRes() - start;

                if (ms >= limit)
                {
                    write (what, ms);
                    last() = juce::Time::getCurrentTime().formatted ("%H:%M") + ", " + what + ", "
                             + juce::String (ms / 1000.0, 1).replaceCharacter ('.', ',') + " segundos";
                }
            }

            juce::String what;
            double limit, start;
        };
    }
}

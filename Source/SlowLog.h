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

        /** Os ultimos comandos que chegaram da controladora ("14:22:10 Sync B"), para o diagnostico.
            Mostram o que o DJ fez na controladora, que nao aparece nas teclas. */
        inline juce::StringArray& recentControls()
        {
            static juce::StringArray items;
            return items;
        }

        inline void noteControl (const juce::String& description)
        {
            auto& items = recentControls();
            items.add (juce::Time::getCurrentTime().formatted ("%H:%M:%S") + " " + description);

            while (items.size() > 30)
                items.remove (0);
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

        /** Trabalhos em segundo plano (analise de BPM, tom, volume, preparar a proxima faixa), para o
            registro do som travado dizer o que estava rodando naquela hora. */
        struct BackgroundJob { juce::String what; double start = 0.0, end = -1.0; };

        inline juce::CriticalSection& backgroundLock()     { static juce::CriticalSection c; return c; }
        inline std::vector<BackgroundJob>& backgroundJobs() { static std::vector<BackgroundJob> v; return v; }

        /** Marca um trabalho em segundo plano enquanto existir (use dentro da thread do trabalho). */
        struct Background
        {
            explicit Background (const juce::String& what)
            {
                const juce::ScopedLock sl (backgroundLock());
                auto& jobs = backgroundJobs();
                const double now = juce::Time::getMillisecondCounterHiRes();

                // So os recentes ficam guardados.
                jobs.erase (std::remove_if (jobs.begin(), jobs.end(), [now] (const BackgroundJob& j)
                                            { return j.end >= 0.0 && now - j.end > 10000.0; }),
                            jobs.end());
                id = ++counter();
                jobs.push_back ({ what, now, -1.0 });
                index = jobs.size() - 1;
                jobs.back().what << "#" << juce::String (id);
            }

            ~Background()
            {
                const juce::ScopedLock sl (backgroundLock());
                const auto tag = "#" + juce::String (id);

                for (auto& j : backgroundJobs())
                    if (j.end < 0.0 && j.what.endsWith (tag))
                        j.end = juce::Time::getMillisecondCounterHiRes();
            }

            static int& counter()     { static int c = 0; return c; }
            int id = 0;
            size_t index = 0;
        };

        /** O que rodava em segundo plano nos ultimos windowMs ("" = nada). */
        inline juce::String backgroundAround (double windowMs = 3000.0)
        {
            const juce::ScopedLock sl (backgroundLock());
            const double now = juce::Time::getMillisecondCounterHiRes();
            juce::StringArray names;

            for (auto& j : backgroundJobs())
                if (j.end < 0.0 || now - j.end <= windowMs)
                    names.addIfNotAlreadyThere (j.what.upToLastOccurrenceOf ("#", false, false));

            return names.joinIntoString ("; ");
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

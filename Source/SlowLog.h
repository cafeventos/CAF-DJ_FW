#pragma once

#include <JuceHeader.h>
#include "EscritaFundo.h"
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

            while (items.size() > 50)
                items.remove (0);
        }

        /** As ultimas mensagens MIDI como chegaram de qualquer controladora, reconhecidas ou nao
            ("09:01:59 DDJ-FLX4 CC canal 5 n. 0x02, 37 vezes, de 0 a 127"). Um knob ou o jog mandam
            dezenas de mensagens seguidas do mesmo controle: elas viram uma linha so. Servem para
            mapear uma controladora nova (a Numark, por exemplo) sem adivinhar os numeros. */
        struct MidiLine
        {
            juce::String time, device;
            int status = 0, data1 = 0, count = 0, minValue = 127, maxValue = 0, lastValue = 0;
        };

        inline std::vector<MidiLine>& recentMidi()
        {
            static std::vector<MidiLine> lines;
            return lines;
        }

        inline void noteMidi (const juce::String& device, int status, int data1, int value)
        {
            auto& lines = recentMidi();
            auto same = [&] (const MidiLine& l) { return l.device == device && l.status == status && l.data1 == data1; };

            // Crossfader, faders e knobs de alta resolucao mandam duas mensagens alternadas (a parte
            // grossa e a fina do mesmo controle: 0x1F e 0x3F no crossfader da FLX4). Antes cada uma virava
            // uma linha e o crossfader enchia a lista sozinho (teste25); agora o par vira duas linhas so.
            MidiLine* line = nullptr;

            if (! lines.empty() && same (lines.back()))
                line = &lines.back();
            else if (lines.size() >= 2 && same (lines[lines.size() - 2]))
                line = &lines[lines.size() - 2];

            if (line == nullptr)
            {
                lines.push_back ({ juce::Time::getCurrentTime().formatted ("%H:%M:%S"), device, status, data1 });

                while (lines.size() > 40)
                    lines.erase (lines.begin());

                line = &lines.back();
            }

            auto& l = *line;
            ++l.count;
            l.minValue = juce::jmin (l.minValue, value);
            l.maxValue = juce::jmax (l.maxValue, value);
            l.lastValue = value;
        }

        inline juce::String midiText()
        {
            juce::StringArray out;

            for (auto& l : recentMidi())
            {
                const bool cc = (l.status & 0xF0) == 0xB0;
                juce::String t;
                t << l.time << " " << l.device << (cc ? " CC" : " nota") << " canal " << ((l.status & 0x0F) + 1)
                  << " n. 0x" << juce::String::toHexString (l.data1).toUpperCase().paddedLeft ('0', 2)
                  << " (status 0x" << juce::String::toHexString (l.status).toUpperCase() << ")";

                if (l.count == 1)
                    t << " valor " << l.lastValue;
                else
                    t << ", " << l.count << " vezes, de " << l.minValue << " a " << l.maxValue << ", por ultimo " << l.lastValue;

                out.add (t);
            }

            return out.joinIntoString ("; ");
        }

        /** Jog e Sync, para achar a "leve distorcida" e o "pulo" que o DJ ouve: cada giro do jog vira
            uma linha (quantos dentes, em quanto tempo, quanto empurrou o andamento ou quanto andou pela
            faixa), e cada vez que o Sync mexeu (correcao aos poucos ou salto) tambem. */
        struct JogGesture
        {
            int deck = -1, ticks = 0, messages = 0;
            double startMs = 0.0, lastMs = 0.0, maxBendPct = 0.0, movedSeconds = 0.0;
            juce::String time, how;
        };

        inline std::vector<juce::String>& recentJogLines()
        {
            static std::vector<juce::String> lines;
            return lines;
        }

        inline JogGesture& currentJog()
        {
            static JogGesture g;
            return g;
        }

        inline juce::String decimal (double v, int places)
        {
            return juce::String (v, places).replaceCharacter ('.', ',');
        }

        inline void addJogLine (const juce::String& line)
        {
            auto& lines = recentJogLines();
            lines.push_back (line);

            while (lines.size() > 60)
                lines.erase (lines.begin());
        }

        inline void closeJog()
        {
            auto& g = currentJog();

            if (g.deck < 0)
                return;

            juce::String t;
            t << g.time << " Deck " << (g.deck == 0 ? "A" : "B") << " jog " << (g.ticks > 0 ? "+" : "") << g.ticks
              << " dentes (" << g.messages << " mensagens) em " << decimal ((g.lastMs - g.startMs) / 1000.0, 2) << " s, " << g.how;

            if (g.how.startsWith ("tocando"))
                t << ": empurrou o andamento ate " << (g.maxBendPct > 0 ? "+" : "") << decimal (g.maxBendPct, 2) << "%";
            else
                t << ": andou " << decimal (g.movedSeconds * 1000.0, 1) << " ms pela faixa";

            addJogLine (t);
            g = {};
        }

        /** Um passo do jog. how: "tocando", "parado" ou "parado, vinyl mode" (e a sensibilidade). */
        inline void noteJog (int deck, int delta, const juce::String& how, double bendPct, double movedSeconds)
        {
            const double now = juce::Time::getMillisecondCounterHiRes();
            auto& g = currentJog();

            // Outro deck, outro jeito, ou parou de girar por um quarto de segundo: e outro giro.
            if (g.deck >= 0 && (g.deck != deck || g.how != how || now - g.lastMs > 250.0))
                closeJog();

            if (g.deck < 0)
            {
                g.deck = deck;
                g.how = how;
                g.startMs = now;
                g.time = juce::Time::getCurrentTime().formatted ("%H:%M:%S");
            }

            g.ticks += delta;
            ++g.messages;
            g.lastMs = now;
            g.movedSeconds += movedSeconds;

            if (std::abs (bendPct) > std::abs (g.maxBendPct))
                g.maxBendPct = bendPct;
        }

        /** O Sync mexeu no deck: "salto de 45,2 ms (deck no fone)", "correcao aos poucos de 12,0 ms". */
        inline void noteSync (int deck, const juce::String& what)
        {
            closeJog();
            addJogLine (juce::Time::getCurrentTime().formatted ("%H:%M:%S") + " Deck " + (deck == 0 ? "A" : "B") + " Sync: " + what);
        }

        /** Smart Fader (0.77-beta1): ligado, desligado, inicio, fim e cancelamento de cada passagem. */
        inline void noteSmartFader (const juce::String& what)
        {
            closeJog();
            addJogLine (juce::Time::getCurrentTime().formatted ("%H:%M:%S") + " Smart Fader: " + what);
        }

        /** Alguem mexeu no grid guardado da faixa (teste27): tap, metade/dobro, ajuste fino, o 1 do
            compasso, analise de novo. Para descobrir de onde vem um grid marcado como do DJ. */
        inline void noteGrid (int deck, const juce::String& what)
        {
            closeJog();
            addJogLine (juce::Time::getCurrentTime().formatted ("%H:%M:%S") + " Deck " + (deck == 0 ? "A" : "B") + " grid: " + what);
        }

        inline juce::String jogText()
        {
            closeJog();
            juce::StringArray out;

            for (auto& l : recentJogLines())
                out.add (l);

            return out.joinIntoString ("; ");
        }

        /** Mudancas no Config (beta3): cada opcao que mudou, de que valor para que valor, com a data e
            o ultimo comando antes dela. Fica em config-mudancas.txt, para valer entre uma vez e outra
            de abrir o programa: em 27/11 a "Trava de tom ligada ao abrir" apareceu ligada sem o DJ
            saber quando. O Shift+F2 mostra as ultimas. */
        inline juce::File configChangesFile()   { return Settings::dataFolder().getChildFile ("config-mudancas.txt"); }

        /** simNao: a opcao e uma caixa de marcar (1/0 viram ligado/desligado). Numeros (a ordem da Biblioteca,
            0.82-beta3) ficam como numero: antes "libraryOrder: 5 -> ligado" queria dizer 5 -> 1. */
        inline void noteConfig (const juce::String& opcao, const juce::String& antes, const juce::String& depois,
                                bool simNao = true)
        {
            auto texto = [simNao] (const juce::String& v)
            {
                if (v.isEmpty())             return juce::String ("(padrao)");
                if (simNao && v == "1")      return juce::String ("ligado");
                if (simNao && v == "0")      return juce::String ("desligado");
                return v.length() > 60 ? v.substring (0, 57) + "..." : v;
            };

            auto line = juce::Time::getCurrentTime().formatted ("%d/%m %H:%M:%S") + " " + opcao + ": "
                        + texto (antes) + " -> " + texto (depois);

            if (lastAction().isNotEmpty())
                line << " (antes: " << lastAction() << ")";

            EscritaFundo::acrescentar (configChangesFile(), line + "\r\n", 64 * 1024);   // fora da janela
        }

        /** As ultimas mudancas do Config, da mais antiga para a mais nova. */
        inline juce::StringArray recentConfigChanges (int quantas = 12)
        {
            juce::StringArray linhas;
            EscritaFundo::esperar (1000);
            linhas.addLines (configChangesFile().loadFileAsString());
            linhas.removeEmptyStrings();

            while (linhas.size() > quantas)
                linhas.remove (0);

            return linhas;
        }

        /** Eventos importantes (beta3): placa de som que caiu ou mudou, controladora conectada ou
            desconectada, Show Me que comecou e terminou (e o que houve com o zoom). Ficam em
            eventos.txt, para valer entre uma vez e outra de abrir o programa; o Shift+F2 mostra os
            ultimos. Pedido do DJ (27/11): o diagnostico anotar tudo o que for importante. */
        inline juce::File eventsFile()          { return Settings::dataFolder().getChildFile ("eventos.txt"); }

        inline void noteEvent (const juce::String& what)
        {
            EscritaFundo::acrescentar (eventsFile(), juce::Time::getCurrentTime().formatted ("%d/%m %H:%M:%S")
                                                     + " " + what + "\r\n", 64 * 1024);   // fora da janela
        }

        inline juce::StringArray recentEvents (int quantos = 15)
        {
            juce::StringArray linhas;
            EscritaFundo::esperar (1000);
            linhas.addLines (eventsFile().loadFileAsString());
            linhas.removeEmptyStrings();

            while (linhas.size() > quantos)
                linhas.remove (0);

            return linhas;
        }

        /** Cada faixa carregada (alpha4): deck, arquivo, BPM e o que aconteceu com o Sync. */
        inline juce::StringArray& recentLoads()
        {
            static juce::StringArray items;
            return items;
        }

        inline void noteLoad (const juce::String& description)
        {
            auto& items = recentLoads();
            items.add (juce::Time::getCurrentTime().formatted ("%H:%M:%S") + " " + description);

            while (items.size() > 20)
                items.remove (0);
        }

        /** Completa a ultima faixa carregada (0.81-beta6): quanto o LOAD levou ate a fala. */
        inline void completaUltimaCarga (const juce::String& extra)
        {
            auto& items = recentLoads();

            if (! items.isEmpty())
                items.getReference (items.size() - 1) << extra;
        }

        /** Cada disparo de hot cue: deck, pad, o ponto marcado e o formato do arquivo. O quanto o deck
            esperou o disco e se saiu no ponto vem do proprio deck, na hora do Shift+F2. */
        inline juce::StringArray& recentHotCues()
        {
            static juce::StringArray items;
            return items;
        }

        inline void noteHotCue (const juce::String& description)
        {
            auto& items = recentHotCues();
            items.add (juce::Time::getCurrentTime().formatted ("%H:%M:%S") + " " + description);

            while (items.size() > 20)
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
            // Fora da janela: anotar uma tela parada nao pode parar a tela de novo.
            EscritaFundo::acrescentar (Settings::dataFolder().getChildFile ("lentidao.txt"), line, 200 * 1024);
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

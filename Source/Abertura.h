#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Cronometro da abertura (0.78-beta3, pedido do DJ em 10/12). No notebook do DJ, com HD, o
        CAF-DJ levava ate 7 s para atender o primeiro Tab depois de abrir, e o vigia ainda nao estava
        de pe para dizer onde. Cada parte da abertura marca quanto levou; quando a janela atende o
        primeiro tique do timer, tudo vira uma linha nos Eventos do Shift+F2:
        "abertura em 6,1 s: configuracoes e idioma 0,3 s; ...". */
    namespace Abertura
    {
        struct Estado
        {
            bool ativa = false;
            double inicio = 0.0, ultimo = 0.0;
            juce::StringArray partes;
        };

        inline Estado& estado()
        {
            static Estado e;
            return e;
        }

        inline juce::String segundos (double ms)
        {
            return juce::String (ms / 1000.0, 1).replaceCharacter ('.', ',') + " s";
        }

        inline void comeca()
        {
            auto& e = estado();
            e.ativa = true;
            e.inicio = e.ultimo = juce::Time::getMillisecondCounterHiRes();
            e.partes.clear();
        }

        /** A parte que acabou agora (o tempo conta desde a marca anterior). */
        inline void marca (const juce::String& parte)
        {
            auto& e = estado();

            if (! e.ativa)
                return;

            const auto agora = juce::Time::getMillisecondCounterHiRes();
            e.partes.add (parte + " " + segundos (agora - e.ultimo));
            e.ultimo = agora;
        }

        /** A janela respondeu: devolve a linha para os Eventos (vazio se ja terminou ou nao comecou). */
        inline juce::String termina()
        {
            auto& e = estado();

            if (! e.ativa)
                return {};

            marca ("ate a janela responder");
            e.ativa = false;
            return "abertura em " + segundos (e.ultimo - e.inicio) + ": " + e.partes.joinIntoString ("; ");
        }
    }
}

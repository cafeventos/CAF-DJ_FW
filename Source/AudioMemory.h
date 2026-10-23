#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Lembra a configuracao de cada placa de som (como o VirtualDJ faz).
        - O Windows muda o nome da placa conforme a porta USB: "Linha (2- DDJ-FLX4)",
          "Linha (3- DDJ-FLX4)"... Aqui o numero e ignorado, entao a mesma placa e sempre reconhecida.
        - Para cada placa ficam guardados: tipo de driver, taxa, buffer, par do master e par dos fones.
        - Ao abrir o CAF-DJ, ou ao ligar a placa com o programa aberto, a ultima placa usada volta
          sozinha, com tudo como estava. */
    namespace AudioMemory
    {
        /** "Linha (2- DDJ-FLX4)" -> "Linha (DDJ-FLX4)". */
        juce::String normalise (const juce::String& deviceName);

        /** Guarda a configuracao atual (chamado ao mudar algo na tela Audio). */
        void remember (juce::AudioDeviceManager&);

        /** Aplica o master e os fones guardados para a placa atual (ou o padrao, 1 e 2 / 3 e 4). */
        void applyRouting (juce::AudioDeviceManager&);

        /** Se a ultima placa usada estiver ligada e nao for a atual, volta para ela.
            Devolve o nome dela quando trocou (para avisar), ou vazio. */
        juce::String restorePreferred (juce::AudioDeviceManager&);
    }
}

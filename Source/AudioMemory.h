#pragma once

#include <JuceHeader.h>
#include <vector>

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

        /** Guarda a configuracao da placa atual (chamado ao mudar algo na secao Audio).
            chosenByUser = true quando o DJ escolheu a placa: ela vira a preferida. */
        void remember (juce::AudioDeviceManager&, bool chosenByUser = false);

        /** Aplica o master e os fones guardados para a placa atual (ou o padrao, 1 e 2 / 3 e 4). */
        void applyRouting (juce::AudioDeviceManager&);

        /** Escolhe a placa entre as que estao ligadas: a da controladora ligada (como o VirtualDJ),
            ou, sem controladora, a configurada mais recentemente. Devolve o nome quando trocou, ou vazio. */
        juce::String restorePreferred (juce::AudioDeviceManager&);

        /** Uma placa ligada agora (nome sem numero, tipo de driver, nome real, se e de uma controladora). */
        struct CardInfo { juce::String name, type, realName; bool controller = false; };

        /** A regra da escolha, separada para os testes: devolve o indice da placa a usar, ou -1. */
        int pickCard (const std::vector<CardInfo>& cards, const juce::XmlElement& memory, const juce::String& currentType);

        /** A ultima escolha de placa e o motivo (para o Shift+F2). */
        juce::String lastDecision();

        /** A placa e de uma controladora ligada? ("Alto-falantes (MixTrack Pro)" com a entrada MIDI "MixTrack Pro".) */
        bool belongsToController (const juce::String& cardName);

        /** A entrada de som da mesma placa ("Microfone (DDJ-FLX4)" para "Linha (2- DDJ-FLX4)"), ou vazio. */
        juce::String micInputFor (const juce::StringArray& inputNames, const juce::String& outputName);

        /** Liga (ou desliga) a entrada do microfone da placa atual, conforme o Config. Devolve o erro, se houver. */
        juce::String applyMic (juce::AudioDeviceManager&);
    }
}

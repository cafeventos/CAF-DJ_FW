#pragma once

#include <JuceHeader.h>
#include <functional>

namespace cafdj::KeyDetect
{
    /** Estima o tom da faixa pelo som (para as faixas sem o tom gravado na tag).
        Mede quanto cada uma das 12 notas aparece (cromagrama) e compara com o perfil de cada
        um dos 24 tons (perfis de Krumhansl e Kessler). Acerta a maioria das faixas, nao todas.
        Devolve como as tags: "Am", "F#m", "C", "D#"... (vazio = nao conseguiu). */
    juce::String analyseNow (const juce::File& track);

    /** A mesma analise numa thread separada; o resultado chega na thread da interface e fica guardado. */
    void analyse (const juce::File& track, std::function<void (juce::String)> done);

    /** Guardado por faixa em %APPDATA%\CAF-DJ\tons.xml (para nao analisar de novo). */
    juce::String cached (const juce::File& track);
    /** Guarda um tom ja estimado (Analisar na Biblioteca, 0.77). */
    void remember (const juce::File& track, const juce::String& key);
    void shutdown();
}

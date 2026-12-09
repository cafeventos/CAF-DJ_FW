#pragma once

#include <JuceHeader.h>
#include <functional>

namespace cafdj::Loudness
{
    /** Ganho automatico por faixa (como no CAF-DJ Android): ao carregar, mede o volume medio da musica
        pela norma EBU R128 (LUFS, que escuta parecido com o ouvido e da menos peso ao grave), ignorando
        os trechos de silencio, e o deck recebe o ganho que leva a faixa ao volume de referencia.

        Referencia: -14 LUFS. Ganho entre -12 e +6 dB, sem deixar o pico passar de -1 dB. */
    constexpr double targetLufs = -14.0, minGainDb = -12.0, maxGainDb = 6.0, peakCeilingDb = -1.0;

    struct Result
    {
        double lufs = -100.0;       // volume integrado (LUFS); -100 = sem som / nao mediu
        double peak = 0.0;          // pico de amostra (0 a 1+)
        bool valid() const          { return lufs > -70.0 && peak > 0.0; }
    };

    /** Mede um trecho de audio ja na memoria (para os testes e para arquivos curtos). */
    Result measure (const juce::AudioBuffer<float>&, double sampleRate);
    /** Mede o arquivo inteiro (demora um pouco: nao usar na thread da interface). */
    Result measureFile (const juce::File& track);

    /** O ganho (dB) que o deck recebe, com os limites. 0 se a medida nao valeu. */
    double gainDbFor (const Result&);

    /** Mede numa thread separada; o resultado chega na thread da interface e fica guardado
        em %APPDATA%\CAF-DJ\volume.xml (a faixa nao e medida de novo). */
    void analyse (const juce::File& track, std::function<void (Result)> done);
    bool cached (const juce::File& track, Result& out);
    /** Guarda uma medida ja feita (Analisar na Biblioteca, 0.77). */
    void remember (const juce::File& track, const Result& r);
    void shutdown();

    /** Ganho automatico ligado (Config, secao Efeitos). Lido pelo audio a cada bloco. */
    bool enabled();
    void setEnabled (bool);

    /** Nivel do master em dB (0, -3, -6, -9 ou -12): folga para o volume fisico da controladora. */
    float masterLevelGain();
    void setMasterLevelDb (int db);
}

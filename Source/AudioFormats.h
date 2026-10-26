#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Registra todos os formatos que o CAF-DJ toca: WAV, AIFF, FLAC, OGG, MP3, WMA e,
        no Windows, M4A/AAC (as musicas compradas no iTunes) pelo Media Foundation do proprio Windows.
        Usar no lugar de registerBasicFormats() em todo AudioFormatManager do programa. */
    void registerAudioFormats (juce::AudioFormatManager&);

    /** M4A, MP4 e AAC pelo decodificador do Windows (Media Foundation, ja vem no Windows 10 e 11).
        Arquivos .m4p (com a protecao FairPlay da Apple) nao abrem em nenhum programa alem dos da Apple. */
    class MediaFoundationAudioFormat : public juce::AudioFormat
    {
    public:
        MediaFoundationAudioFormat();

        juce::Array<int> getPossibleSampleRates() override    { return {}; }
        juce::Array<int> getPossibleBitDepths() override      { return {}; }
        bool canDoStereo() override                           { return true; }
        bool canDoMono() override                             { return true; }
        bool isCompressed() override                          { return true; }

        juce::AudioFormatReader* createReaderFor (juce::InputStream*, bool deleteStreamIfOpeningFails) override;

        // So leitura: o CAF-DJ nao grava M4A.
        using juce::AudioFormat::createWriterFor;
        std::unique_ptr<juce::AudioFormatWriter> createWriterFor (std::unique_ptr<juce::OutputStream>&,
                                                                  const juce::AudioFormatWriterOptions&) override  { return nullptr; }
    };
}

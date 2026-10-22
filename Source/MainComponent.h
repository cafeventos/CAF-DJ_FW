#pragma once

#include "DeckPanel.h"
#include "MixerPanel.h"

namespace cafdj
{
    /** A janela principal: Deck A (verde), Mixer (azul e branco), Deck B (amarelo). */
    class MainComponent : public juce::AudioAppComponent,
                          private juce::Timer
    {
    public:
        MainComponent();
        ~MainComponent() override;

        // Audio
        void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
        void getNextAudioBlock (const juce::AudioSourceChannelInfo& bufferToFill) override;
        void releaseResources() override;

        // Interface
        void paint (juce::Graphics&) override;
        void resized() override;
        bool keyPressed (const juce::KeyPress& key) override;

        static juce::String helpText();

    private:
        void timerCallback() override;
        void showHelp();
        void showAudioSettings();
        static juce::File settingsFile();

        juce::AudioFormatManager formatManager;
        juce::TimeSliceThread readAheadThread { "CAF-DJ leitura de disco" };
        juce::MixerAudioSource mixer;

        DeckEngine engineA { formatManager, readAheadThread };
        DeckEngine engineB { formatManager, readAheadThread };

        DeckPanel deckA, deckB;
        MixerPanel mixerPanel;

        juce::TextButton helpButton, settingsButton;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
    };
}

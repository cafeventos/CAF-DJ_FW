#pragma once

#include "DeckPanel.h"
#include "MixerPanel.h"
#include "Widgets.h"
#include "AutoCaf.h"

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
        void showConfig();
        void showAutoCaf();
        void activateWindowAndFocus (bool firstTime);
        static juce::File settingsFile();

        juce::AudioFormatManager formatManager;
        juce::TimeSliceThread readAheadThread { "CAF-DJ leitura de disco" };
        juce::MixerAudioSource mixer;

        DeckEngine engineA { formatManager, readAheadThread };
        DeckEngine engineB { formatManager, readAheadThread };

        AudioMeter meter;
        DeckPanel deckA, deckB;
        MixerPanel mixerPanel;
        AutoCaf autoCaf { deckA, deckB, engineA, engineB, mixerPanel };

        CafButton helpButton, settingsButton, configButton, autoCafButton;
        int timerTicks = 0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
    };
}

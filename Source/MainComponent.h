#pragma once

#include "DeckPanel.h"

namespace cafdj
{
    /** A janela principal: dois decks, crossfader e os atalhos de teclado. */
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
        void applyCrossfader();
        void nudgeCrossfader (double delta);
        juce::String crossfaderText();
        void showHelp();
        void showAudioSettings();
        static juce::File settingsFile();

        juce::AudioFormatManager formatManager;
        juce::TimeSliceThread readAheadThread { "CAF-DJ leitura de disco" };
        juce::MixerAudioSource mixer;

        DeckEngine engineA { formatManager, readAheadThread };
        DeckEngine engineB { formatManager, readAheadThread };

        DeckPanel deckA, deckB;

        juce::Label crossfaderLabel;
        juce::Slider crossfader;
        juce::TextButton helpButton, settingsButton;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
    };
}

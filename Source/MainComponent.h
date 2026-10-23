#pragma once

#include "DeckPanel.h"
#include "MixerPanel.h"
#include "Widgets.h"
#include "AutoCaf.h"
#include "Controller.h"
#include "Sampler.h"
#include "Library.h"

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

        /** Tem algum deck tocando? */
        bool isAnythingPlaying() const      { return engineA.isPlaying() || engineB.isPlaying(); }

        /** Pergunta se quer parar o baile. A musica continua ate o usuario responder. */
        void askToQuit (std::function<void (bool)> answer);

    private:
        void timerCallback() override;
        void showHelp();
        void showAudioSettings();
        void showConfig();
        void showAutoCaf();
        void showLibrary();
        void loadFromLibrary (int deck);
        void activateWindowAndFocus (bool firstTime);
        static juce::File settingsFile();

        juce::AudioFormatManager formatManager;
        juce::TimeSliceThread readAheadThread { "CAF-DJ leitura de disco" };
        juce::AudioBuffer<float> deckBuffers[2], masterBuffer;
        float lastGain[2] = { 0.8f, 0.8f };
        float lastTrim[2] = { 1.0f, 1.0f };
        double deviceRate = 44100.0;
        Sampler sampler;
        LibraryBrowser library;
        std::atomic<float> headMix { 0.0f };
        std::atomic<float> masterVolume { 1.0f }, phonesVolume { 1.0f };   // knobs da Numark e da Hercules
        float lastMasterVolume = 1.0f, lastPhonesVolume = 1.0f;       // -1 = so pre-escuta no fone, +1 = so caixas
        std::atomic<int> outputChannels { 2 };

        DeckEngine engineA { formatManager, readAheadThread };
        DeckEngine engineB { formatManager, readAheadThread };

        AudioMeter meter;
        DeckPanel deckA, deckB;
        MixerPanel mixerPanel;
        AutoCaf autoCaf { deckA, deckB, engineA, engineB, mixerPanel };

        CafButton helpButton, settingsButton, configButton, autoCafButton;
        std::unique_ptr<ControllerHub> controller;
        void setupController();
        juce::String headMixText (double value) const;
        bool hasPhonesOutput() const;
        int timerTicks = 0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
    };
}

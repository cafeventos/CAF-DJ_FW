#pragma once

#include "DeckEngine.h"

namespace cafdj
{
    /** Atalhos de teclado de um deck (so para exibir nas dicas). */
    struct DeckKeys
    {
        juce::String play, cue, load, back, forward, status, tempoDown, tempoUp, volumeDown, volumeUp;
    };

    /** A parte visivel e acessivel de um deck: botoes, controles deslizantes e falas. */
    class DeckPanel : public juce::Component
    {
    public:
        DeckPanel (const juce::String& deckName, DeckEngine& engine, const DeckKeys& keys);

        // Acoes chamadas pelos botoes e pelos atalhos de teclado.
        void chooseFile();
        void togglePlay();
        void cue();
        void seek (double deltaSeconds);
        void nudgeTempo (double deltaPercent);
        void nudgeVolume (double delta);
        void announceStatus();

        /** Chamado algumas vezes por segundo para atualizar o tempo e o aviso de fim de faixa. */
        void refresh();

        void focusFirstControl()                    { loadButton.grabKeyboardFocus(); }

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void playStateChanged();
        void updatePlayButton();
        juce::String volumeText();
        juce::String tempoText();

        juce::String name;
        DeckEngine& engine;

        juce::Label titleLabel, trackLabel, timeLabel, volumeLabel, tempoLabel;
        juce::TextButton loadButton, playButton, cueButton;
        juce::Slider volumeSlider, tempoSlider;

        std::unique_ptr<juce::FileChooser> chooser;
        bool warnedThirtySeconds = false;
        bool userStopped = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeckPanel)
    };
}

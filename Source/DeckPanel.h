#pragma once

#include "DeckEngine.h"
#include "Theme.h"

namespace cafdj
{
    /** Atalhos de teclado de um deck (so para exibir nas dicas). */
    struct DeckKeys
    {
        juce::String play, cue, load, back, forward, status, tempoDown, tempoUp, volumeDown, volumeUp;
    };

    /** Um deck: carregar, Play, Cue, tempo e as falas. O volume fica no mixer. */
    class DeckPanel : public juce::Component
    {
    public:
        DeckPanel (const juce::String& letter, DeckEngine& engine, const DeckKeys& keys, const Palette& palette);

        // Acoes chamadas pelos botoes e pelos atalhos de teclado.
        void chooseFile();
        void togglePlay();
        void cue();
        void seek (double deltaSeconds);
        void nudgeTempo (double deltaPercent);
        void announceStatus();

        /** Chamado algumas vezes por segundo para atualizar o tempo e o aviso de fim de faixa. */
        void refresh();

        void focusFirstControl()                    { loadButton.grabKeyboardFocus(); }

        /** O mixer informa o texto do volume deste deck, para o status falado. */
        std::function<juce::String()> volumeTextProvider;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void playStateChanged();
        void updatePlayButton();
        juce::String tempoText();

        juce::String letter, name;
        DeckEngine& engine;
        Palette palette;

        juce::Label titleLabel, trackLabel, timeLabel, tempoLabel;
        juce::TextButton loadButton, playButton, cueButton;
        juce::Slider tempoSlider;

        std::unique_ptr<juce::FileChooser> chooser;
        bool warnedThirtySeconds = false;
        bool userStopped = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeckPanel)
    };
}

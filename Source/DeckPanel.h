#pragma once

#include "DeckEngine.h"
#include "Theme.h"
#include "Widgets.h"
#include "WaveformView.h"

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
        void resetTempo();
        void unload();
        void toggleEffect (DeckEffects::Effect);
        void nudgeEq (DeckEffects::Band, int direction);
        void backspin();

        // Usados pela controladora: mudam sem falar e devolvem o texto para falar depois.
        juce::String setTempoFromController (double percent);
        juce::String setEqFromController (DeckEffects::Band band, double value01);
        juce::String setFilterFromController (double value);
        juce::String toggleHeadphoneCue (bool hasHeadphoneOutput);
        void jumpToStart();
        /** Volta ao ponto de cue e ja toca (botao Stutter da Numark). */
        void cuePlay();
        juce::String setTrimFromController (double value01);
        /** Liga ou desliga um efeito sem falar (Beat FX da controladora). */
        void setEffect (DeckEffects::Effect, bool on);

        /** Hot cue (pad 0 a 7): vazio marca, marcado pula para ele. erase = apagar (Shift + pad). */
        void hotCue (int index, bool erase);
        // Loops
        void loopIn();
        void loopOut();
        void reloopExit();
        void reloopAndStop();
        void loopResize (double factor);
        void autoLoop (double seconds);

        /** Pula para frente ou para tras, em segundos (pads de Beat Jump). */
        void jump (double seconds);
        /** Carrega uma faixa escolhida na biblioteca (nao carrega se o deck estiver tocando). */
        void loadFromLibrary (const juce::File& file);

        // Usados pelo Auto-CAF
        bool loadFile (const juce::File& file);
        void autoPlay();
        void autoStop();
        bool automixing = false;
        /** Chamado quando o usuario para o deck com Play, Cue ou backspin (o Auto-CAF se desliga). */
        std::function<void()> onUserStop;   // durante o Auto-CAF, sem avisos de 30 segundos e de fim de faixa
        void announceStatus();

        /** Chamado varias vezes por segundo. updateText = false so redesenha a forma de onda. */
        void refresh (bool updateText = true);

        void focusFirstControl()                    { loadButton.grabKeyboardFocus(); }

        /** O mixer informa o texto do volume deste deck, para o status falado. */
        std::function<juce::String()> volumeTextProvider;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void playStateChanged();
        void updatePlayButton();
        juce::String tempoText();
        void updateEffectButtons();
        void updateEqLabel();

        juce::String letter, name;
        DeckEngine& engine;
        Palette palette;

        juce::Label titleLabel, trackLabel, timeLabel, tempoLabel;
        CafButton loadButton, playButton, cueButton;
        juce::Slider tempoSlider;
        WaveformView waveform;
        juce::Label effectsLabel, eqLabel;
        CafButton effectButtons[DeckEffects::numEffects];

        std::unique_ptr<juce::FileChooser> chooser;
        bool warnedThirtySeconds = false;
        double pendingLoopIn = -1.0;
        bool userStopped = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeckPanel)
    };
}

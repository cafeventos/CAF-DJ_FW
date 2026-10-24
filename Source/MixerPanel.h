#pragma once

#include "DeckEngine.h"
#include "Theme.h"
#include "AvatarView.h"

namespace cafdj
{
    /** O mixer no meio da tela: volume de cada deck e crossfader. */
    class MixerPanel : public juce::Component
    {
    public:
        /** O mixer em uso (a secao Controladora aplica a curva do crossfader na hora). */
        static MixerPanel* current();
        void reapplyCrossfaderCurve()       { applyCrossfader(); }
        /** Avisado sempre que o crossfader muda: 0 = todo no A, 1 = todo no B (usado pelo Smart Fader). */
        std::function<void (double)> onCrossfaderMoved;

        MixerPanel (DeckEngine& engineA, DeckEngine& engineB, const AudioMeter& meter);

        void nudgeVolume (int deck, double delta);   // deck 0 = A, 1 = B
        void nudgeCrossfader (double delta);
        void centreCrossfader();
        /** Move o crossfader sem falar nada (usado pelo Auto-CAF). -1 = lado A, +1 = lado B. */
        void setCrossfaderSilently (double value);
        double getCrossfader() const        { return crossfader.getValue(); }
        /** Controladora: muda o volume (0 a 100) sem falar; devolve o texto para falar depois. */
        juce::String setVolumeFromController (int deck, double percent);
        juce::String setCrossfaderFromController (double value);

        juce::String volumeText (int deck);
        juce::String crossfaderText();

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void applyCrossfader();
        juce::Slider& volume (int deck)    { return deck == 0 ? volumeA : volumeB; }

        DeckEngine& a;
        DeckEngine& b;
        Palette palette = Palette::mixer();

        juce::Label titleLabel, volumeALabel, volumeBLabel, crossfaderLabel;
        juce::Slider volumeA, volumeB, crossfader;
        AvatarView avatar;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerPanel)
    };
}

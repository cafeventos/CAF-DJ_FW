#pragma once

#include "DeckEngine.h"
#include "Theme.h"
#include "Tema.h"
#include "AvatarView.h"

namespace cafdj
{
    /** Relogio da tela (como no Serato e no VirtualDJ), para quem enxerga. Fica fora do NVDA:
        quem nao enxerga usa o F12. Assim a troca do minuto nao manda nada para o leitor de tela. */
    class ClockView : public juce::Component, private juce::Timer
    {
    public:
        ClockView()
        {
            setAccessible (false);
            setInterceptsMouseClicks (false, false);
            startTimer (1000);
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (Tema::fundoCtrl);
            g.fillRoundedRectangle (getLocalBounds().toFloat(), Tema::raio);
            g.setColour (Tema::gelo);     // amarelo e so atencao: a hora nao e um aviso
            g.setFont (juce::FontOptions ((float) juce::jmin (34, getHeight() - 4), juce::Font::bold));
            g.drawText (shown, getLocalBounds(), juce::Justification::centred, false);
        }

        /** O texto que esta na tela agora (para os testes). */
        juce::String text() const               { return shown; }

    private:
        void timerCallback() override
        {
            const auto now = juce::Time::getCurrentTime().formatted ("%H:%M");

            if (now != shown)
            {
                shown = now;
                repaint();
            }
        }

        juce::String shown = juce::Time::getCurrentTime().formatted ("%H:%M");
    };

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
        /** O volume de um deck, 0 a 100 (o Show Me baixa este valor no fim das fotos). */
        double volumeValue (int deck) const    { return deck == 0 ? volumeA.getValue() : volumeB.getValue(); }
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
        ClockView clock;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerPanel)
    };
}

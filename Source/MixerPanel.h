#pragma once

#include "DeckEngine.h"
#include "Theme.h"
#include "Tema.h"
#include "AvatarView.h"
#include "TelaMouse.h"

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
        /** Chave da mesa na posicao Off (Inpulse 500, manual): crossfader desligado, os dois decks no volume
            cheio; mixa so pelos faders de volume. Nao fica salvo: e a chave da mesa que manda. */
        void setCrossfaderDesligado (bool d)    { crossfaderDesligado = d; applyCrossfader(); }
        /** Fader Cuts da Mixtrack Pro FX (0.81-beta5, decisao do DJ): enquanto a mesa esta no modo Fader Cuts,
            o crossfader usa a curva de corte, seja qual for a do Config; saindo do modo, volta a dela. */
        void setCorteForcado (bool c)           { corteForcado = c; applyCrossfader(); }
        bool isCorteForcado() const             { return corteForcado; }
        bool isCrossfaderDesligado() const      { return crossfaderDesligado; }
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

        // --- Tela para o mouse (fase 1, beta2): fora do Tab e fora do NVDA ---
        // (quem usa teclado tem os modos Equalizador, Efeitos e Volume, como sempre)
        /** Botao giratorio do EQ: deck (0 = A), banda (DeckEffects::Band), posicao de 0 a 1 (0,5 = 0 dB). */
        std::function<void (int deck, int band, double value01)> onEq;
        /** Botao giratorio do filtro: -1 abafa, 0 desligado, +1 afina. */
        std::function<void (int deck, double value)> onFilter;
        /** Faders Master e Fone: posicao do knob, de 0 a 1 (a mesma curva do knob da controladora). */
        std::function<void (double)> onMaster, onPhones;
        std::function<double()> masterAgora, phonesAgora;
        // --- Fase 3 e 4 da tela (0.75-beta5) ---
        /** Trim de cada deck, knob de 0 a 1 (meio = 0 dB), e onde ele esta agora. */
        std::function<void (int deck, double value01)> onTrim;
        std::function<double (int deck)> trimAgora;
        /** Pre-escuta no fone (como o CUE do fone da controladora) e se esta ligada. */
        std::function<void (int deck)> onCue;
        std::function<bool (int deck)> cueAgora;
        /** Mix do fone: -1 so pre-escuta, +1 so caixas. */
        std::function<void (double)> onHeadMix;
        std::function<double()> headMixAgora;
        /** Microfone: clique = mudo (como o 0 do modo Microfone). Estado: 0 sem microfone, 1 aberto, 2 mudo. */
        std::function<void()> onMic;
        std::function<int()> micEstado;
        /** Volume do microfone em dB (-24 a +12, de 3 em 3). */
        std::function<void (int db)> onMicVolume;
        std::function<int()> micVolumeAgora;

        /** Poe os botoes e faders do mouse em dia (a controladora e o teclado tambem mexem nisso). */
        void atualizaTelaMouse();
        /** So para a foto dos stems (beta7): desenha o deck como se tocasse stems no EQ. */
        void stemsParaFoto (int d)  { stemsNoEq[d] = true; eqKnob[d][1].setAlpha (0.35f); repaint(); }

    private:
        void applyCrossfader();
        bool crossfaderDesligado = false;
        bool corteForcado = false;
        static double knobDoEq (float db);
        juce::Slider& volume (int deck)    { return deck == 0 ? volumeA : volumeB; }

        DeckEngine& a;
        DeckEngine& b;
        Palette palette = Palette::mixer();

        juce::Label titleLabel, volumeALabel, volumeBLabel, crossfaderLabel;
        juce::Slider volumeA, volumeB, crossfader;
        AvatarView avatar;
        ClockView clock;

        juce::Slider eqKnob[2][3], filterKnob[2], masterFader, phonesFader;
        juce::Slider trimKnob[2], headMixKnob, micVolKnob;      // fase 3 e 4 (0.75-beta5)
        CafButton cueButtons[2], micButton;
        juce::Rectangle<int> caixaMic, rotuloMix, divisorias[2];
        NivelView nivelA, nivelB;
        juce::Rectangle<int> rotulosEq[2];      // onde escrever "Agudo, Medio, Grave, Filtro" de cada fileira
        juce::Rectangle<int> rotulosFaders;     // onde escrever o nome de cada fader
        bool stemsNoEq[2] = { false, false };   // beta7: o deck toca stems no EQ (Voz, Instrum.)

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerPanel)
    };
}

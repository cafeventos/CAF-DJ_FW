#pragma once

#include <JuceHeader.h>
#include "Widgets.h"
#include "Theme.h"

namespace cafdj
{
    /** Controles da tela para quem usa o mouse (fase 1, beta2).

        Regra de todos eles: ficam FORA do Tab. Quem usa teclado e leitor de tela continua com o
        mesmo caminho de sempre (modos do F11, atalhos), e o NVDA nao ganha paradas novas. O mesmo
        que os botoes de efeito ja faziam. */
    namespace TelaMouse
    {
        /** Deixa um controle so para o mouse: fora do Tab e sem pegar o foco do teclado ao clicar
            (o foco continua onde o DJ deixou, e as teclas continuam valendo). */
        inline void soMouse (juce::Component& c)
        {
            c.setWantsKeyboardFocus (false);
            c.setMouseClickGrabsKeyboardFocus (false);
            c.getProperties().set ("soMouse", true);    // os testes conferem que ficou fora do Tab
        }
    }

    /** Medidor de nivel de um deck ("Nivel A"): barra que sobe com o som, verde, amarela perto do
        limite e vermelha no estouro. So desenho: o NVDA ignora. */
    class NivelView : public juce::Component,
                      private juce::Timer
    {
    public:
        explicit NivelView (const std::atomic<float>& nivel) : fonte (nivel)
        {
            setAccessible (false);
            setInterceptsMouseClicks (false, false);
            startTimerHz (25);
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            g.setColour (Tema::fundoCtrl);
            g.fillRoundedRectangle (r, 3.0f);

            // Em decibeis, de -48 a 0: e como os medidores de mesa mostram.
            const float db = juce::Decibels::gainToDecibels (mostrado, -48.0f);
            const float t = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f);
            auto barra = r.reduced (2.0f);
            barra = barra.removeFromBottom (barra.getHeight() * t);

            const float amarelo = 0.75f, vermelho = 0.93f;
            const float h = r.getHeight() - 4.0f, base = r.getBottom() - 2.0f;

            g.setColour (Tema::verde);
            g.fillRect (barra.withTop (juce::jmax (barra.getY(), base - h * amarelo)));

            if (t > amarelo)
            {
                g.setColour (Tema::amarelo);
                g.fillRect (barra.withTop (juce::jmax (barra.getY(), base - h * vermelho)).withBottom (base - h * amarelo));
            }

            if (t > vermelho)
            {
                g.setColour (juce::Colour (0xffff5a5a));
                g.fillRect (barra.withBottom (base - h * vermelho));
            }
        }

    private:
        void timerCallback() override
        {
            // Sobe na hora e desce devagar, como o ponteiro de uma mesa: nao fica piscando.
            const float agora = fonte.load();
            mostrado = agora > mostrado ? agora : mostrado * 0.85f;
            repaint();
        }

        const std::atomic<float>& fonte;
        float mostrado = 0.0f;
    };

    /** Botao que age enquanto esta apertado ("+ Empurrar" e "- Frear" do tempo): como empurrar ou
        segurar o prato do vinil. Quem chama ve isDown() a cada quadro. */
    class BotaoSegurar : public CafButton
    {
    public:
        BotaoSegurar()
        {
            TelaMouse::soMouse (*this);
            setTriggeredOnMouseDown (true);
        }
    };
}

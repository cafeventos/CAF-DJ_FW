#pragma once

#include <JuceHeader.h>
#include "Sampler.h"
#include "TelaMouse.h"
#include "Lang.h"
#include "Speech.h"

namespace cafdj
{
    /** Fase 2 da tela (0.75): os 8 pads do sampler da pagina atual e a troca de pagina, na linha de
        cima da Biblioteca. So para o mouse (fora do Tab, como os outros botoes da tela): quem usa
        teclado tem o modo Sampler (Ctrl+1 a Ctrl+8, Ctrl+Page Up e Page Down).

        Clique no pad = Ctrl e o numero (o modo do grupo decide: liga e desliga, segurar, stutter);
        Shift+clique = Ctrl+Shift e o numero. Pad com som tocando fica aceso. */
    class SamplerNaTela : public juce::Component,
                          private juce::Timer
    {
    public:
        explicit SamplerNaTela (Sampler& s) : sampler (s)
        {
            pagina.setJustificationType (juce::Justification::centred);
            pagina.setFont (juce::FontOptions (13.0f, juce::Font::bold));
            pagina.setColour (juce::Label::textColourId, Tema::gelo);
            pagina.setAccessible (false);
            addAndMakeVisible (pagina);

            anterior.setButtonText (juce::String::fromUTF8 ("\xc2\xab"));     // « (as setas nao existem na letra da tela)
            proxima.setButtonText (juce::String::fromUTF8 ("\xc2\xbb"));      // »
            anterior.setTitle (tr (Txt::MouseSamplerPrev));
            proxima.setTitle (tr (Txt::MouseSamplerNext));
            anterior.onClick = [this] { announce (sampler.changePage (-1)); atualiza(); };
            proxima.onClick  = [this] { announce (sampler.changePage (1));  atualiza(); };

            for (auto* b : { &anterior, &proxima })
            {
                TelaMouse::soMouse (*b);
                addAndMakeVisible (*b);
            }

            for (int i = 0; i < Sampler::pageSize; ++i)
            {
                auto& p = pads[(size_t) i];
                p.numero = i;
                p.dono = this;
                p.setHelpText (tr (Txt::MouseSamplerPadHint));
                p.setToggleable (true);
                p.getProperties().set ("letraMiuda", true);
                TelaMouse::soMouse (p);
                addAndMakeVisible (p);
            }

            atualiza();
            startTimerHz (8);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            anterior.setBounds (r.removeFromLeft (28).reduced (1, 0));
            pagina.setBounds (r.removeFromLeft (92));
            proxima.setBounds (r.removeFromLeft (28).reduced (1, 0));
            r.removeFromLeft (6);
            const int w = r.getWidth() / Sampler::pageSize;

            for (auto& p : pads)
                p.setBounds (r.removeFromLeft (w).reduced (2, 0));
        }

    private:
        /** O pad: aperta no mouseDown e solta no mouseUp (o modo Segurar toca enquanto aperta). */
        struct Pad : public CafButton
        {
            int numero = 0;
            SamplerNaTela* dono = nullptr;
            int slotApertado = -1;

            void mouseDown (const juce::MouseEvent& e) override
            {
                CafButton::mouseDown (e);

                if (dono == nullptr || ! isEnabled())
                    return;

                slotApertado = dono->sampler.slotForPad (numero);

                if (dono->sampler.hasSound (slotApertado))
                    dono->sampler.press (slotApertado, e.mods.isShiftDown());
                else
                    slotApertado = -1;
            }

            void mouseUp (const juce::MouseEvent& e) override
            {
                CafButton::mouseUp (e);

                if (dono != nullptr && slotApertado >= 0)
                    dono->sampler.release (slotApertado);

                slotApertado = -1;
            }
        };

        void timerCallback() override       { atualiza(); }

        void atualiza()
        {
            const auto textoPagina = tr (Txt::MouseSamplerPage, sampler.page() + 1, Sampler::pages);

            if (pagina.getText() != textoPagina)
                pagina.setText (textoPagina, juce::dontSendNotification);

            for (int i = 0; i < Sampler::pageSize; ++i)
            {
                auto& p = pads[(size_t) i];
                const int slot = sampler.slotForPad (i);
                const bool tem = sampler.hasSound (slot);
                const auto nome = tem ? sampler.nameOf (slot) : juce::String::fromUTF8 ("\xe2\x80\x94");   // —

                if (p.getButtonText() != nome)
                {
                    p.setButtonText (nome);
                    p.setTitle (tr (Txt::MouseSamplerPadTitle, i + 1, tem ? sampler.nameOf (slot) : tr (Txt::MouseSamplerPadVazio)));
                }

                const bool tocando = tem && sampler.isPlaying (slot);

                if (p.getToggleState() != tocando)
                    p.setToggleState (tocando, juce::dontSendNotification);

                p.setAlpha (tem ? 1.0f : 0.45f);
            }
        }

        Sampler& sampler;
        juce::Label pagina;
        CafButton anterior, proxima;
        std::array<Pad, Sampler::pageSize> pads;
    };
}

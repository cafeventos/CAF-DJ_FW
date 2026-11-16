#pragma once

#include <JuceHeader.h>
#include "Theme.h"

namespace cafdj
{
    /** O desenho de todos os controles: botao chapado com uma borda so, trilho chapado com o
        "botao" branco, e o anel amarelo do foco por fora, sempre visivel. Sem sombra e sem
        degrade em lugar nenhum: o que enche a tela de ruido para quem enxerga pouco. */
    class TemaLookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        TemaLookAndFeel()
        {
            setColour (juce::ResizableWindow::backgroundColourId, Tema::palco);
            setColour (juce::DocumentWindow::textColourId,        Tema::gelo);
            setColour (juce::Label::textColourId,                 Tema::gelo);
            setColour (juce::TextButton::buttonColourId,          Tema::botao);
            setColour (juce::TextButton::buttonOnColourId,        Tema::verde);
            setColour (juce::TextButton::textColourOffId,         Tema::gelo);
            setColour (juce::TextButton::textColourOnId,          Tema::sobreVerde);
            setColour (juce::ComboBox::outlineColourId,           Tema::linha);
            setColour (juce::ListBox::backgroundColourId,         Tema::fundoCtrl);
            setColour (juce::ListBox::outlineColourId,            Tema::linha);
            setColour (juce::ListBox::textColourId,               Tema::gelo);
            setColour (juce::TextEditor::backgroundColourId,      Tema::fundoCtrl);
            setColour (juce::TextEditor::textColourId,            Tema::gelo);
            setColour (juce::TextEditor::outlineColourId,         Tema::linha);
            setColour (juce::TextEditor::focusedOutlineColourId,  Tema::amarelo);
            setColour (juce::TextEditor::highlightColourId,       Tema::amarelo);
            setColour (juce::TextEditor::highlightedTextColourId, Tema::sobreAzul);
            setColour (juce::CaretComponent::caretColourId,       Tema::amarelo);
            setColour (juce::Slider::backgroundColourId,          Tema::fundoCtrl);
            setColour (juce::Slider::trackColourId,               Tema::linha);
            setColour (juce::Slider::thumbColourId,               Tema::gelo);
            setColour (juce::ScrollBar::thumbColourId,            Tema::linha);
            setColour (juce::PopupMenu::backgroundColourId,       Tema::painel);
            setColour (juce::PopupMenu::textColourId,             Tema::gelo);
            setColour (juce::PopupMenu::highlightedBackgroundColourId, Tema::selecao);
            setColour (juce::PopupMenu::highlightedTextColourId,  Tema::gelo);
            setColour (juce::TooltipWindow::backgroundColourId,   juce::Colour (0xff0b1520));
            setColour (juce::TooltipWindow::textColourId,         Tema::gelo);
            setColour (juce::TooltipWindow::outlineColourId,      Tema::linha);
            setColour (juce::AlertWindow::backgroundColourId,     Tema::painel);
            setColour (juce::AlertWindow::textColourId,           Tema::gelo);
            setColour (juce::AlertWindow::outlineColourId,        Tema::linha);
        }

        juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override
        {
            return Tema::fonte (juce::jlimit (13.0f, 19.0f, (float) buttonHeight * 0.38f), buttonHeight >= 44);
        }

        juce::Font getLabelFont (juce::Label& label) override
        {
            return label.getFont().getHeight() > 0.0f ? label.getFont() : Tema::fonte (15.0f);
        }

        void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& backgroundColour,
                                   bool /*highlighted*/, bool down) override
        {
            auto r = b.getLocalBounds().toFloat().reduced (1.0f);
            const bool on = b.getToggleState();
            const bool pode = b.isEnabled();

            auto fundo = on ? b.findColour (juce::TextButton::buttonOnColourId) : backgroundColour;

            if (! pode)
                fundo = Tema::painel.brighter (0.05f);
            else if (down)
                fundo = fundo.brighter (0.12f);

            g.setColour (fundo);
            g.fillRoundedRectangle (r, Tema::raio);

            // Botao ligado nao precisa de borda: o preenchimento ja diz tudo.
            if (! on)
            {
                g.setColour (pode ? Tema::linha : Tema::linha.withAlpha (0.6f));
                g.drawRoundedRectangle (r.reduced (Tema::borda * 0.5f), Tema::raio, Tema::borda);
            }

            desenhaFoco (g, b);
        }

        void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
        {
            const auto id = b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId;
            g.setColour (b.isEnabled() ? b.findColour (id) : Tema::apagado);
            g.setFont (getTextButtonFont (b, b.getHeight()));
            g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (10, 2),
                              juce::Justification::centred, 2, 0.9f);
        }

        void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                               float sliderPos, float min, float max,
                               juce::Slider::SliderStyle style, juce::Slider& s) override
        {
            const bool vertical = style == juce::Slider::LinearVertical || style == juce::Slider::LinearBarVertical;
            auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
            const float espessura = juce::jmin (10.0f, vertical ? area.getWidth() : area.getHeight());
            auto trilho = vertical ? area.withSizeKeepingCentre (espessura, area.getHeight())
                                   : area.withSizeKeepingCentre (area.getWidth(), espessura);

            g.setColour (s.findColour (juce::Slider::backgroundColourId));
            g.fillRoundedRectangle (trilho, espessura * 0.5f);

            // Marca do meio: o zero do tempo e do EQ, e o centro do crossfader.
            if (s.getMinimum() < 0.0 && s.getMaximum() > 0.0)
            {
                g.setColour (Tema::linha.brighter (0.35f));
                const auto meio = vertical ? juce::Rectangle<float> (trilho.getCentreX() - 7.0f, trilho.getCentreY() - 1.0f, 14.0f, 2.0f)
                                           : juce::Rectangle<float> (trilho.getCentreX() - 1.0f, trilho.getCentreY() - 7.0f, 2.0f, 14.0f);
                g.fillRect (meio);
            }

            juce::ignoreUnused (min, max);
            g.setColour (s.isEnabled() ? s.findColour (juce::Slider::thumbColourId) : Tema::apagado);
            const auto botao = vertical ? juce::Rectangle<float> (trilho.getCentreX() - 9.0f, sliderPos - 2.5f, 18.0f, 5.0f)
                                        : juce::Rectangle<float> (sliderPos - 2.5f, trilho.getCentreY() - 9.0f, 5.0f, 18.0f);
            g.fillRoundedRectangle (botao, 2.5f);
            desenhaFoco (g, s);
        }

        void fillTextEditorBackground (juce::Graphics& g, int, int, juce::TextEditor& e) override
        {
            g.setColour (e.findColour (juce::TextEditor::backgroundColourId));
            g.fillRoundedRectangle (e.getLocalBounds().toFloat().reduced (1.0f), Tema::raio);
        }

        void drawTextEditorOutline (juce::Graphics& g, int, int, juce::TextEditor& e) override
        {
            const bool foco = e.hasKeyboardFocus (true);
            g.setColour (foco ? Tema::amarelo : Tema::linha);
            g.drawRoundedRectangle (e.getLocalBounds().toFloat().reduced (1.5f), Tema::raio, foco ? 3.0f : Tema::borda);
        }

    private:
        /** O anel amarelo do foco, por fora do controle: quem enxerga pouco precisa achar o teclado. */
        static void desenhaFoco (juce::Graphics& g, juce::Component& c)
        {
            if (! c.hasKeyboardFocus (false))
                return;

            g.setColour (Tema::amarelo);
            g.drawRoundedRectangle (c.getLocalBounds().toFloat().reduced (1.5f), Tema::raio, 3.0f);
        }
    };
}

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
        /** O nome de toda janelinha de menu, ao nascer (0.82, teste do DJ em 22/12): o submenu Ordem nascia sem nome
            e o NVDA falava "CAF-DJ, Teste" antes do primeiro item. Quem define: a Biblioteca ("Menu"). */
        static std::function<void (juce::Component&)>& aoNascerMenu()
        {
            static std::function<void (juce::Component&)> f;
            return f;
        }

        void preparePopupMenuWindow (juce::Component& janela) override
        {
            if (auto& f = aoNascerMenu())
                f (janela);
        }

        TemaLookAndFeel()
        {
            setColour (juce::ResizableWindow::backgroundColourId, Tema::palco);
            setColour (juce::DocumentWindow::textColourId,        Tema::gelo);
            setColour (juce::Label::textColourId,                 Tema::gelo);
            setColour (juce::TextButton::buttonColourId,          Tema::botao);
            setColour (juce::TextButton::buttonOnColourId,        Tema::verde);
            setColour (juce::TextButton::textColourOffId,         Tema::gelo);
            setColour (juce::TextButton::textColourOnId,          Tema::sobreVerde);
            setColour (juce::ToggleButton::textColourId,          Tema::gelo);
            setColour (juce::ToggleButton::tickColourId,          Tema::gelo);
            setColour (juce::ToggleButton::tickDisabledColourId,  Tema::micro);
            setColour (juce::ComboBox::outlineColourId,           Tema::linha);
            setColour (juce::ListBox::backgroundColourId,         Tema::fundoCtrl);
            setColour (juce::ListBox::outlineColourId,            Tema::linha);
            setColour (juce::ListBox::textColourId,               Tema::gelo);
            setColour (juce::TextEditor::backgroundColourId,      Tema::campo);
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

        juce::Font getTextButtonFont (juce::TextButton& b, int buttonHeight) override
        {
            // Fileiras apertadas da tela (loops do deck, pads do sampler, 0.75): letra miuda.
            if (b.getProperties().contains ("letraMiuda"))
                return Tema::fonte (11.5f);

            return Tema::fonte (juce::jlimit (13.0f, 19.0f, (float) buttonHeight * 0.38f), buttonHeight >= 44);
        }

        // Menus (o de contexto da Biblioteca e as listas dos seletores): a mesma letra do resto da
        // tela, um pouco maior, e uma borda, para o menu nao se misturar com o que esta atras (beta7).
        juce::Font getPopupMenuFont() override
        {
            return Tema::fonte (17.0f);
        }

        void drawPopupMenuBackground (juce::Graphics& g, int width, int height) override
        {
            g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
            g.setColour (Tema::linha);
            g.drawRect (0, 0, width, height, 2);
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

            // "principal": o unico botao preenchido da janela, para o olho achar a acao certa de
            // relance. Em tom neutro de proposito: verde e azul dizem qual deck, nunca importancia.
            const bool principal = (bool) b.getProperties()["principal"];
            auto fundo = on ? b.findColour (juce::TextButton::buttonOnColourId)
                            : (principal ? Tema::gelo : backgroundColour);

            if (! pode)
                fundo = Tema::painel.brighter (0.05f);
            else if (down)
                fundo = fundo.brighter (0.12f);

            g.setColour (fundo);
            g.fillRoundedRectangle (r, Tema::raio);

            // Botao ligado nao precisa de borda: o preenchimento ja diz tudo.
            if (! on && ! principal)
            {
                // Fase 3 da tela (0.75-beta5): os botoes do fone tem a borda na cor do deck (Be My AI).
                const auto& corBorda = b.getProperties()["bordaCor"];
                const auto borda = corBorda.isVoid() ? Tema::linha : juce::Colour ((juce::uint32) (juce::int64) corBorda);
                g.setColour (pode ? borda : borda.withAlpha (0.6f));
                g.drawRoundedRectangle (r.reduced (Tema::borda * 0.5f), Tema::raio, corBorda.isVoid() ? Tema::borda : 1.6f);
            }

            desenhaFoco (g, b);
        }

        void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
        {
            const auto id = b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId;
            const bool principal = (bool) b.getProperties()["principal"] && ! b.getToggleState();
            g.setColour (! b.isEnabled() ? Tema::apagado : (principal ? Tema::palco : b.findColour (id)));
            g.setFont (getTextButtonFont (b, b.getHeight()));

            // Botoes da fileira apertada (letra miuda) tem pouca margem: senao "½" e "Sair" viravam "...".
            auto area = b.getLocalBounds().reduced (b.getProperties().contains ("letraMiuda") ? 2 : 10, 2);
            const auto icone = b.getProperties()["icone"].toString();

            // Desenho so onde ele e conhecido do mundo inteiro (tocar, pausar, cue). Efeitos como
            // Flanger ou Phaser nao tem desenho que alguem reconheca: ali o nome e mais claro.
            if (icone.isNotEmpty())
            {
                const float h = juce::jmin (20.0f, (float) area.getHeight() * 0.5f);
                const auto largura = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), b.getButtonText());
                auto caixa = juce::Rectangle<float> (area.getCentreX() - (largura + h + 9.0f) * 0.5f,
                                                     area.getCentreY() - h * 0.5f, h, h);
                desenhaIcone (g, icone, caixa);
                area = area.withTrimmedLeft ((int) (h + 9.0f));
            }

            g.drawFittedText (b.getButtonText(), area, juce::Justification::centred,
                              b.getProperties().contains ("letraMiuda") ? 1 : 2, b.getProperties().contains ("letraMiuda") ? 0.75f : 0.9f);
        }

        /** A caixa de marcar do V4 ja fica boa no escuro; o que faltava era o anel de foco, sem o
            qual quem navega de Tab e enxerga pouco nao sabe onde esta. */
        void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool down) override
        {
            juce::LookAndFeel_V4::drawToggleButton (g, b, highlighted, down);
            desenhaFoco (g, b);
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
                // O tempo em pe (beta2) tem o zero em verde, grosso e com o "0" escrito: quem enxerga
                // acha o tempo original de longe (pedido do Be My Eyes, 27/11).
                const bool zeroVerde = (bool) s.getProperties()["zeroVerde"];
                const float largo = zeroVerde ? 26.0f : 14.0f, grosso = zeroVerde ? 3.0f : 2.0f;
                g.setColour (zeroVerde ? Tema::verde : Tema::linha.brighter (0.35f));
                const auto meio = vertical ? juce::Rectangle<float> (trilho.getCentreX() - largo * 0.5f, trilho.getCentreY() - grosso * 0.5f, largo, grosso)
                                           : juce::Rectangle<float> (trilho.getCentreX() - grosso * 0.5f, trilho.getCentreY() - largo * 0.5f, grosso, largo);
                g.fillRect (meio);

                if (zeroVerde && vertical)
                {
                    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
                    g.drawText ("0", juce::Rectangle<float> (meio.getX() - 14.0f, meio.getCentreY() - 8.0f, 12.0f, 16.0f),
                                juce::Justification::centredRight, false);
                }
            }

            juce::ignoreUnused (min, max);
            g.setColour (s.isEnabled() ? s.findColour (juce::Slider::thumbColourId) : Tema::apagado);
            const auto botao = vertical ? juce::Rectangle<float> (trilho.getCentreX() - 9.0f, sliderPos - 2.5f, 18.0f, 5.0f)
                                        : juce::Rectangle<float> (sliderPos - 2.5f, trilho.getCentreY() - 9.0f, 5.0f, 18.0f);
            g.fillRoundedRectangle (botao, 2.5f);
            desenhaFoco (g, s);
        }

        /** Botao giratorio (EQ e filtro no mixer, beta2): anel no fundo, arco do centro ate o valor
            na cor do deck, e o risco branco apontando para onde ele esta. */
        void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                               float inicio, float fim, juce::Slider& s) override
        {
            const auto area = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (2.0f);
            const float raio = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f;
            const auto c = area.getCentre();
            const float angulo = inicio + pos * (fim - inicio);
            const float meio = (inicio + fim) * 0.5f;
            const auto cor = s.findColour (juce::Slider::rotarySliderFillColourId);

            g.setColour (Tema::botao.brighter (0.25f));
            g.fillEllipse (juce::Rectangle<float> (raio * 2.0f - 8.0f, raio * 2.0f - 8.0f).withCentre (c));

            juce::Path fundo, valor;
            fundo.addCentredArc (c.x, c.y, raio - 2.0f, raio - 2.0f, 0.0f, inicio, fim, true);
            g.setColour (Tema::linha);
            g.strokePath (fundo, juce::PathStrokeType (3.0f));

            valor.addCentredArc (c.x, c.y, raio - 2.0f, raio - 2.0f, 0.0f, meio, angulo, true);
            g.setColour (cor);
            g.strokePath (valor, juce::PathStrokeType (3.0f));

            // Ponteiro mais grosso e com uma bolinha na ponta (0.75-beta5, Be My AI: "discreto" nos
            // botoes pequenos).
            const auto ponta = c.getPointOnCircumference (raio - 6.0f, angulo);
            const auto base  = c.getPointOnCircumference (raio * 0.15f, angulo);
            g.setColour (Tema::gelo);
            g.drawLine ({ base, ponta }, 3.0f);
            g.fillEllipse (juce::Rectangle<float> (4.5f, 4.5f).withCentre (ponta));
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
        static void desenhaIcone (juce::Graphics& g, const juce::String& nome, juce::Rectangle<float> r)
        {
            if (nome == "play")
            {
                juce::Path p;
                p.addTriangle (r.getX(), r.getY(), r.getX(), r.getBottom(), r.getRight(), r.getCentreY());
                g.fillPath (p);
            }
            else if (nome == "pause")
            {
                const float w = r.getWidth() * 0.32f;
                g.fillRoundedRectangle (r.getX(), r.getY(), w, r.getHeight(), 1.5f);
                g.fillRoundedRectangle (r.getRight() - w, r.getY(), w, r.getHeight(), 1.5f);
            }
            else if (nome == "cue")
            {
                g.drawEllipse (r.reduced (1.5f), 2.4f);
            }
        }

        /** O anel amarelo do foco, por fora do controle: quem enxerga pouco precisa achar o teclado. */
        static void desenhaFoco (juce::Graphics& g, juce::Component& c)
        {
            // "focoDemo" e so para o desenho da tela: sem janela de verdade ninguem tem foco, e e
            // justamente o anel de foco que precisa ser conferido por quem enxerga.
            if (! c.hasKeyboardFocus (false) && ! (bool) c.getProperties()["focoDemo"])
                return;

            g.setColour (Tema::amarelo);
            g.drawRoundedRectangle (c.getLocalBounds().toFloat().reduced (1.5f), Tema::raio, 3.0f);
        }
    };
}

#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Cores da bandeira do Brasil. */
    namespace Brasil
    {
        const juce::Colour verde        { 0xff009c3b };
        const juce::Colour verdeEscuro  { 0xff00702a };
        const juce::Colour amarelo      { 0xffffdf00 };
        const juce::Colour amareloEscuro{ 0xffe0c000 };
        const juce::Colour azul         { 0xff002776 };
        const juce::Colour azulClaro    { 0xff3d5fa8 };
        const juce::Colour branco       { 0xffffffff };
    }

    /** As cores da interface (2026): as da bandeira, escurecidas para a tela de um baile.
        Regras, uma so para o programa inteiro:
          - a cor diz QUAL DECK e (verde = A, azul = B);
          - preenchido diz que esta LIGADO;
          - amarelo e so ATENCAO e FOCO do teclado, nunca enfeite.
        Fundo escuro de proposito: o CAF-DJ fica aceso num salao escuro, horas seguidas. */
    namespace Tema
    {
        const juce::Colour palco        { 0xff0e1826 };   // fundo da janela
        const juce::Colour painel       { 0xff16263a };   // paineis (deck, mixer, biblioteca)
        const juce::Colour fundoCtrl    { 0xff0c1521 };   // trilhos, ondas, grades e listas
        const juce::Colour campo        { 0xff1a2b40 };   // caixa em que se escolhe ou se digita
        const juce::Colour botao        { 0xff1d3150 };   // botao normal
        const juce::Colour linha        { 0xff2a3f5c };   // a unica borda de tudo
        const juce::Colour selecao      { 0xff27476d };   // linha escolhida numa lista
        const juce::Colour gelo         { 0xfff2f6fa };   // texto principal
        const juce::Colour nevoa        { 0xffbccbdc };   // texto secundario
        const juce::Colour micro        { 0xffa8bace };   // rotulos miudos
        const juce::Colour apagado      { 0xff7c8ea5 };   // controle desligado
        const juce::Colour verde        { 0xff27bd64 };   // Deck A
        const juce::Colour azul         { 0xff5a97ff };   // Deck B
        const juce::Colour amarelo      { 0xffffd23f };   // atencao e foco
        const juce::Colour sobreVerde   { 0xff06240f };   // texto em cima do verde cheio
        const juce::Colour sobreAzul    { 0xff04132c };   // texto em cima do azul cheio

        constexpr float raio = 10.0f;        // um unico raio de canto para tudo que e botao
        constexpr float borda = 1.0f;        // uma unica espessura de borda
        constexpr int   gap1 = 8, gap2 = 14; // um unico par de espacamentos

        inline juce::Font fonte (float altura, bool forte = false)
        {
            return juce::Font (juce::FontOptions ("Segoe UI", altura, forte ? juce::Font::bold : juce::Font::plain));
        }
    }

    /** Conjunto de cores de um painel (deck ou mixer). */
    struct Palette
    {
        juce::Colour accent;         // a cor que diz qual deck e (verde = A, azul = B)
        juce::Colour background;     // fundo do painel
        juce::Colour text;           // textos e rotulos
        juce::Colour button;         // fundo dos botoes
        juce::Colour buttonText;     // texto dos botoes
        juce::Colour buttonOn;       // botao ligado (Play tocando)
        juce::Colour buttonOnText;
        juce::Colour track;          // trilho dos controles deslizantes
        juce::Colour thumb;          // "botao" que desliza

        static Palette deckA()
        {
            return { Tema::verde, Tema::painel, Tema::gelo, Tema::botao, Tema::gelo,
                     Tema::verde, Tema::sobreVerde, Tema::fundoCtrl, Tema::gelo };
        }

        static Palette deckB()
        {
            return { Tema::azul, Tema::painel, Tema::gelo, Tema::botao, Tema::gelo,
                     Tema::azul, Tema::sobreAzul, Tema::fundoCtrl, Tema::gelo };
        }

        static Palette mixer()
        {
            return { Tema::nevoa, Tema::painel, Tema::gelo, Tema::botao, Tema::gelo,
                     Tema::selecao, Tema::gelo, Tema::fundoCtrl, Tema::gelo };
        }
    };

    /** Aplica a paleta em todos os botoes, rotulos e controles deslizantes dentro do componente. */
    inline void applyPalette (juce::Component& root, const Palette& p)
    {
        for (auto* child : root.getChildren())
        {
            if (auto* label = dynamic_cast<juce::Label*> (child))
            {
                label->setColour (juce::Label::textColourId, p.text);
            }
            else if (auto* button = dynamic_cast<juce::TextButton*> (child))
            {
                button->setColour (juce::TextButton::buttonColourId, p.button);
                button->setColour (juce::TextButton::buttonOnColourId, p.buttonOn);
                button->setColour (juce::TextButton::textColourOffId, p.buttonText);
                button->setColour (juce::TextButton::textColourOnId, p.buttonOnText);
                button->setColour (juce::ComboBox::outlineColourId, p.text.withAlpha (0.4f));
            }
            else if (auto* slider = dynamic_cast<juce::Slider*> (child))
            {
                slider->setColour (juce::Slider::backgroundColourId, p.track.withAlpha (0.35f));
                slider->setColour (juce::Slider::trackColourId, p.track);
                slider->setColour (juce::Slider::thumbColourId, p.thumb);
                slider->setColour (juce::Slider::textBoxTextColourId, p.text);
                slider->setColour (juce::Slider::textBoxBackgroundColourId, p.button);
                slider->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            }

            applyPalette (*child, p);
        }
    }
}

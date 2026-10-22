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

    /** Conjunto de cores de um painel (deck ou mixer). */
    struct Palette
    {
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
            return { Brasil::verde, Brasil::branco, Brasil::verdeEscuro, Brasil::branco,
                     Brasil::amarelo, Brasil::azul, Brasil::branco, Brasil::amarelo };
        }

        static Palette deckB()
        {
            return { Brasil::amarelo, Brasil::azul, Brasil::amareloEscuro, Brasil::azul,
                     Brasil::azul, Brasil::branco, Brasil::azul, Brasil::verde };
        }

        static Palette mixer()
        {
            return { Brasil::azul, Brasil::branco, Brasil::azulClaro, Brasil::branco,
                     Brasil::branco, Brasil::azul, Brasil::azulClaro, Brasil::branco };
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

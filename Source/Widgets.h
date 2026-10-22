#pragma once

#include <JuceHeader.h>
#include "Speech.h"

namespace cafdj
{
    /** Botao que responde ao Enter e tambem a Barra de Espaco
        (o botao padrao do JUCE so responde ao Enter). */
    class CafButton : public juce::TextButton
    {
    public:
        using juce::TextButton::TextButton;

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key.isKeyCode (juce::KeyPress::spaceKey) && ! key.getModifiers().isAnyModifierKeyDown())
            {
                if (isEnabled())
                    triggerClick();

                return true;
            }

            return juce::TextButton::keyPressed (key);
        }
    };

    /** Caixa de combinacao que fala pelo NVDA.
        - Setas para cima e para baixo trocam o item (quem usa a caixa anuncia a mudanca).
        - Na primeira ou na ultima opcao, a seta repete o item atual, para o usuario saber que chegou ao fim.
        - Alt+Seta e F4 nao abrem o menu (que o NVDA nao le): falam o item atual e quantas opcoes existem. */
    class CafComboBox : public juce::ComboBox
    {
    public:
        using juce::ComboBox::ComboBox;

        juce::String describe()
        {
            const int index = getSelectedItemIndex();
            juce::String s;
            s << getTitle() << ": " << (getText().isNotEmpty() ? getText() : T ("nenhum"));

            if (index >= 0)
                s << ", " << (index + 1) << T (" de ") << getNumItems();

            return s;
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            const bool up   = key.isKeyCode (juce::KeyPress::upKey);
            const bool down = key.isKeyCode (juce::KeyPress::downKey);

            if ((key.getModifiers().isAltDown() && (up || down)) || key.isKeyCode (juce::KeyPress::F4Key))
            {
                announce (describe() + T (". Use as setas para cima e para baixo para escolher."));
                return true;
            }

            if (up || down)
            {
                const int before = getSelectedItemIndex();
                const bool handled = juce::ComboBox::keyPressed (key);

                if (getSelectedItemIndex() == before)
                    announce (describe());

                return handled;
            }

            return juce::ComboBox::keyPressed (key);
        }
    };
}

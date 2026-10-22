#pragma once

#include <JuceHeader.h>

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
            if (key.isKeyCode (juce::KeyPress::spaceKey) && key.getModifiers().isAnyModifierKeyDown() == false)
            {
                if (isEnabled())
                    triggerClick();

                return true;
            }

            return juce::TextButton::keyPressed (key);
        }
    };
}

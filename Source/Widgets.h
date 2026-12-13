#pragma once

#include <JuceHeader.h>
#include "Theme.h"
#include "Speech.h"
#include "Lang.h"

namespace cafdj
{
    /** Botao que responde ao Enter e tambem a Barra de Espaco
        (o botao padrao do JUCE so responde ao Enter). */
    class CafButton : public juce::TextButton
    {
    public:
        using juce::TextButton::TextButton;

        /** Na janela principal, a barra de espaco e o tap (o Enter continua acionando o botao). */
        bool spaceActivates = true;

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (spaceActivates && key.isKeyCode (juce::KeyPress::spaceKey) && ! key.getModifiers().isAnyModifierKeyDown())
            {
                if (isEnabled())
                    triggerClick();

                return true;
            }

            return juce::TextButton::keyPressed (key);
        }
    };

    /** Seletor de opcoes que fala pelo NVDA (substitui a caixa de combinacao do JUCE,
        cujo menu e cuja troca por setas nao funcionavam bem com o NVDA).
        - Setas para cima/baixo (ou esquerda/direita) trocam a opcao; Home e End vao para a primeira e a ultima.
        - Na primeira ou na ultima opcao, a seta nao faz nem fala nada (0.75-beta5, pedido do DJ: igual em
          todas as caixas, sem repetir o item da ponta).
        - Alt+Seta, F4 e Enter falam a opcao atual e quantas existem.
        - Com o mouse, um clique abre a lista de opcoes.
        Quem usa o seletor recebe onChange (na hora, sem atraso) e decide o que falar. */
    class CafSelector : public juce::Component
    {
    public:
        explicit CafSelector (const juce::String& title = {})
        {
            setTitle (title);
            setWantsKeyboardFocus (true);
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
        }

        /** Troca a lista de opcoes sem chamar onChange. */
        void setOptions (const juce::StringArray& newItems, int selectedIndex)
        {
            items = newItems;
            index = items.isEmpty() ? -1 : juce::jlimit (0, items.size() - 1, selectedIndex);
            repaint();
            notifyValueChanged();
        }

        int getSelectedIndex() const        { return index; }
        int getNumOptions() const           { return items.size(); }
        const juce::StringArray& getItems() const   { return items; }
        juce::String getText() const        { return juce::isPositiveAndBelow (index, items.size()) ? items[index] : juce::String(); }

        /** So a opcao escolhida (0.77-beta1, pedido do DJ em 07/12): o que se fala ao trocar com as setas.
            O nome da caixa e a posicao ficam para o describe (Alt + seta para baixo, F4, Enter). */
        juce::String choiceText() const
        {
            return getText().isNotEmpty() ? getText() : tr (Txt::NoOption);
        }

        juce::String describe() const
        {
            juce::String s;
            s << getTitle() << ": " << (getText().isNotEmpty() ? getText() : tr (Txt::NoOption));

            if (index >= 0)
                s << tr (Txt::ItemOf, index + 1, items.size());

            return s;
        }

        std::function<void()> onChange;
        /** Chamado quando o foco sai do seletor (por exemplo, com Tab). */
        std::function<void()> onFocusLost;

        bool keyPressed (const juce::KeyPress& key) override
        {
            const auto mods = key.getModifiers();
            const int code = key.getKeyCode();
            const bool up   = code == juce::KeyPress::upKey   || code == juce::KeyPress::leftKey;
            const bool down = code == juce::KeyPress::downKey || code == juce::KeyPress::rightKey;

            // Alt+F4 fecha a janela (o seletor ficava com ele: teste do DJ de 13/12).
            if (code == juce::KeyPress::F4Key && mods.isAltDown())
                return false;

            if ((mods.isAltDown() && (up || down)) || code == juce::KeyPress::F4Key || code == juce::KeyPress::returnKey)
            {
                announce (describe() + tr (Txt::UseArrows));
                return true;
            }

            if (mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown())
                return false;

            if (up)                                 return choose (index - 1);
            if (down)                               return choose (index + 1);
            if (code == juce::KeyPress::homeKey)    return choose (0);
            if (code == juce::KeyPress::endKey)     return choose (items.size() - 1);

            // Primeira letra (0.76-beta2, lista de mesas): vai para a proxima opcao que comeca com ela,
            // como nas caixas de escolha do Windows.
            const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

            if (juce::CharacterFunctions::isLetterOrDigit (c) && ! items.isEmpty())
            {
                for (int i = 1; i <= items.size(); ++i)
                {
                    const int candidate = (index + i) % items.size();

                    if (juce::CharacterFunctions::toLowerCase (items[candidate][0]) == c)
                        return choose (candidate);
                }

                return true;
            }

            return false;
        }

        void mouseDown (const juce::MouseEvent&) override
        {
            if (items.isEmpty() || ! isEnabled())
                return;

            grabKeyboardFocus();
            juce::PopupMenu menu;

            for (int i = 0; i < items.size(); ++i)
                menu.addItem (i + 1, items[i], true, i == index);

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()),
                                [safe = juce::Component::SafePointer<CafSelector> (this)] (int result)
                                {
                                    if (safe != nullptr && result > 0)
                                        safe->choose (result - 1);
                                });
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            const bool focused = hasKeyboardFocus (false) || (bool) getProperties()["focoDemo"];

            g.setColour (isEnabled() ? Tema::campo : Tema::painel.brighter (0.05f));
            g.fillRoundedRectangle (r, Tema::raio);
            g.setColour (focused ? Tema::amarelo : (isEnabled() ? Tema::linha : Tema::linha.withAlpha (0.6f)));
            g.drawRoundedRectangle (r.reduced (focused ? 1.0f : Tema::borda * 0.5f), Tema::raio,
                                    focused ? 3.0f : Tema::borda);

            g.setColour (isEnabled() ? Tema::gelo : Tema::apagado);
            g.setFont (Tema::fonte (17.0f));
            g.drawText (getText(), getLocalBounds().reduced (12, 0).withTrimmedRight (24),
                        juce::Justification::centredLeft, true);

            // Setinha para baixo
            juce::Path arrow;
            const float x = r.getRight() - 22.0f, y = r.getCentreY();
            arrow.addTriangle (x, y - 4.0f, x + 12.0f, y - 4.0f, x + 6.0f, y + 4.0f);
            g.setColour (isEnabled() ? Tema::nevoa : Tema::apagado);
            g.fillPath (arrow);
        }

        void focusGained (FocusChangeType) override     { repaint(); }
        void focusLost (FocusChangeType) override       { repaint(); if (onFocusLost) onFocusLost(); }
        void enablementChanged() override               { repaint(); }

        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            struct Value : public juce::AccessibilityTextValueInterface
            {
                explicit Value (CafSelector& s) : sel (s) {}
                bool isReadOnly() const override                        { return true; }
                juce::String getCurrentValueAsString() const override   { return sel.getText(); }
                void setValueAsString (const juce::String&) override    {}
                CafSelector& sel;
            };

            return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::comboBox,
                                                                 juce::AccessibilityActions(),
                                                                 juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
        }

    private:
        bool choose (int newIndex)
        {
            if (items.isEmpty() || ! isEnabled())
                return true;

            if (! juce::isPositiveAndBelow (newIndex, items.size()) || newIndex == index)
                return true;             // chegou na ponta: fica quieto (0.75-beta5)

            index = newIndex;
            repaint();
            notifyValueChanged();

            if (onChange)
                onChange();

            return true;
        }

        void notifyValueChanged()
        {
            if (auto* h = getAccessibilityHandler())
                h->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
        }

        juce::StringArray items;
        int index = -1;
    };

    /** Caixa de selecao que responde ao Espaco e ao Enter e fala "marcado" ou "desmarcado". */
    /** Muda um controle deslizante pelo programa (teclado, controladora, Auto-CAF, Sync...) sem mandar
        evento de acessibilidade ao Windows. Com a controladora, sao centenas de mudancas por segundo:
        cada evento ia para o NVDA e podia deixar o NVDA (e o computador) lento. O CAF-DJ ja fala o valor. */
    inline void setSliderQuietly (juce::Slider& s, double value)
    {
        const double before = s.getValue();
        s.setValue (value, juce::dontSendNotification);

        if (! juce::approximatelyEqual (s.getValue(), before) && s.onValueChange)
            s.onValueChange();
    }

    class CafCheckBox : public juce::ToggleButton
    {
    public:
        explicit CafCheckBox (const juce::String& buttonText = {}) : juce::ToggleButton (buttonText)
        {
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key.isKeyCode (juce::KeyPress::spaceKey) && ! key.getModifiers().isAnyModifierKeyDown())
            {
                if (isEnabled())
                    triggerClick();

                return true;
            }

            // So o Espaco marca e desmarca, como no Windows (decisao do DJ, 27/11). O padrao do JUCE
            // era o Enter tambem marcar: a "Trava de tom ligada ao abrir" apareceu ligada sem o DJ
            // saber, provavelmente por um Enter dado para confirmar o Config. O Enter segue adiante
            // para a janela (fica para ela decidir, sem mexer na caixa).
            if (key.isKeyCode (juce::KeyPress::returnKey))
                return false;

            return juce::ToggleButton::keyPressed (key);
        }

        void clicked() override
        {
            juce::ToggleButton::clicked();
            announce (tr (getToggleState() ? Txt::Checked : Txt::Unchecked));
        }

        /** Sem o "somente leitura" no NVDA (0.80-beta3, queixa do voluntario da DDJ-400): o JUCE da a toda
            caixa de marcar um campo de valor "On"/"Off" que nao se edita, e o Windows anuncia isso como
            somente leitura. Aqui a caixa fica so com o que importa: nome, marcada ou nao, Espaco marca. */
        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            return std::make_unique<Acessivel> (*this);
        }

    private:
        class Acessivel : public juce::AccessibilityHandler
        {
        public:
            explicit Acessivel (CafCheckBox& c)
                : juce::AccessibilityHandler (c, juce::AccessibilityRole::toggleButton,
                                              juce::AccessibilityActions()
                                                  .addAction (juce::AccessibilityActionType::press,
                                                              [&c] { if (c.isEnabled()) c.triggerClick(); })
                                                  .addAction (juce::AccessibilityActionType::toggle,
                                                              [&c] { if (c.isEnabled()) c.triggerClick(); })),
                  caixa (c)
            {}

            juce::AccessibleState getCurrentState() const override
            {
                auto estado = juce::AccessibilityHandler::getCurrentState().withCheckable();
                return caixa.getToggleState() ? estado.withChecked() : estado;
            }

            juce::String getTitle() const override
            {
                const auto t = juce::AccessibilityHandler::getTitle();
                return t.isNotEmpty() ? t : caixa.getButtonText();
            }

            juce::String getHelp() const override
            {
                const auto dica = caixa.getTooltip();
                return dica.isNotEmpty() ? dica : juce::AccessibilityHandler::getHelp();
            }

        private:
            CafCheckBox& caixa;
        };
    };

    /** Campo numerico que fala pelo NVDA.
        Setas para cima e para baixo mudam de 1 em 1; Page Up e Page Down de 5 em 5;
        Home e End vao ao minimo e ao maximo; digitar numeros troca o valor direto.
        No Tab, o NVDA le o nome, o valor e a ajuda ("Tempo de transição, 8 segundos"). Nas setas,
        so o valor ("9 segundos"), pelo aviso de valor mudado: o nome a cada seta cansava (DJ, 02/12).
        Sem unidade (unitSingular vazio), so o numero: "2", "4", "38". */
    class CafNumberField : public juce::Component,
                           private juce::Timer
    {
    public:
        CafNumberField (const juce::String& title, int minValue, int maxValue, const juce::String& unitSingular, const juce::String& unitPlural)
            : minV (minValue), maxV (maxValue), unit1 (unitSingular), unitN (unitPlural)
        {
            setTitle (title);
            setWantsKeyboardFocus (true);
        }

        void setValue (int v)               { value = juce::jlimit (minV, maxV, v); repaint(); notify (false); }
        int getValue() const                { return value; }
        std::function<void()> onChange;

        juce::String valueText() const
        {
            const auto& u = value == 1 ? unit1 : unitN;
            return u.isEmpty() ? juce::String (value) : juce::String (value) + " " + u;
        }
        juce::String describe() const       { return getTitle() + ": " + valueText(); }

        bool keyPressed (const juce::KeyPress& key) override
        {
            const int code = key.getKeyCode();
            const auto mods = key.getModifiers();

            if (mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown())
                return false;

            if (code == juce::KeyPress::upKey)        return change (value + 1);
            if (code == juce::KeyPress::downKey)      return change (value - 1);
            if (code == juce::KeyPress::pageUpKey)    return change (value + 5);
            if (code == juce::KeyPress::pageDownKey)  return change (value - 5);
            if (code == juce::KeyPress::homeKey)      return change (minV);
            if (code == juce::KeyPress::endKey)       return change (maxV);

            if (code == juce::KeyPress::returnKey)
            {
                announce (describe());
                return true;
            }

            const auto ch = key.getTextCharacter();

            if (ch >= '0' && ch <= '9')
            {
                // Digitacao: "1" e "2" seguidos viram 12 (o numero e montado por 1,5 segundo).
                typed << juce::String::charToString (ch);
                startTimer (1500);
                return change (typed.getIntValue());
            }

            return false;
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            const bool focused = hasKeyboardFocus (false) || (bool) getProperties()["focoDemo"];
            g.setColour (Tema::campo);
            g.fillRoundedRectangle (r, Tema::raio);
            g.setColour (focused ? Tema::amarelo : Tema::linha);
            g.drawRoundedRectangle (r.reduced (focused ? 1.0f : Tema::borda * 0.5f), Tema::raio,
                                    focused ? 3.0f : Tema::borda);
            g.setColour (Tema::gelo);
            g.setFont (Tema::fonte (17.0f));
            g.drawText (valueText(), getLocalBounds().reduced (12, 0), juce::Justification::centredLeft, true);
        }

        void focusGained (FocusChangeType) override     { repaint(); }
        void focusLost (FocusChangeType) override       { typed.clear(); repaint(); }

        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            struct Value : public juce::AccessibilityTextValueInterface
            {
                explicit Value (CafNumberField& f) : field (f) {}
                bool isReadOnly() const override                        { return true; }
                juce::String getCurrentValueAsString() const override   { return field.valueText(); }
                void setValueAsString (const juce::String&) override    {}
                CafNumberField& field;
            };

            return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider,
                                                                 juce::AccessibilityActions(),
                                                                 juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
        }

    private:
        void timerCallback() override               { stopTimer(); typed.clear(); }

        bool change (int v)
        {
            v = juce::jlimit (minV, maxV, v);

            if (v != value)
            {
                // O NVDA fala o valor novo pelo aviso de valor mudado (como no seletor).
                value = v;
                repaint();
                notify (true);
                return true;
            }

            announce (valueText());     // ja estava na ponta: repete so o valor
            return true;
        }

        void notify (bool callOnChange)
        {
            if (auto* h = getAccessibilityHandler())
                h->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);

            if (callOnChange && onChange)
                onChange();
        }

        int value = 0, minV, maxV;
        juce::String unit1, unitN, typed;
    };
}

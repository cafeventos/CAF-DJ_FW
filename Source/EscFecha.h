#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Quem quer o Esc para si dentro de uma janela (ex.: os Mapeamentos enquanto esperam um botao da mesa). */
    struct EscProprio
    {
        virtual ~EscProprio() = default;
        virtual bool querEsc() const = 0;
    };

    /** Esc fecha a janela de onde o foco estiver (0.80-beta3, teste do DJ de 12/12).

        O DJ: "em todas as janelas do Config o Esc nao tem efeito", e no editor de tags tambem. Quem usa leitor
        de tela aperta Esc para desistir, sem procurar o botao Cancelar. O campo de texto do JUCE fica com o
        Esc para ele, e outros controles podem ficar tambem; por isso o Esc e pego antes de todos: cada
        controle que recebe o foco dentro de uma janela de dialogo ganha um "ouvinte" de teclas, que o JUCE
        consulta antes do proprio controle. Ficam com o Esc: um campo de texto com Esc proprio (o renomear
        do Config) e quem diz que quer (EscProprio). As teclas recebidas nas janelas tambem ficam anotadas
        para o Shift+F2 (antes so as da janela principal). */
    class EscFechaJanelas : private juce::FocusChangeListener, private juce::KeyListener
    {
    public:
        EscFechaJanelas()            { juce::Desktop::getInstance().addFocusChangeListener (this); }

        ~EscFechaJanelas() override
        {
            juce::Desktop::getInstance().removeFocusChangeListener (this);

            if (ultimo != nullptr)
                ultimo->removeKeyListener (this);
        }

        /** O que o Esc faz com o foco em 'c': true = fechou (ou vai fechar) a janela. Separado para os testes. */
        static bool esc (juce::Component* c)
        {
            if (c == nullptr)
                return false;

            auto* janela = c->findParentComponentOfClass<juce::DialogWindow>();

            if (janela == nullptr)
                return false;       // a janela principal (a busca da Biblioteca) tem o Esc dela

            if (auto* campo = dynamic_cast<juce::TextEditor*> (c); campo != nullptr && campo->onEscapeKey != nullptr)
                return false;

            for (auto* p = c; p != nullptr && p != janela; p = p->getParentComponent())
                if (auto* quer = dynamic_cast<EscProprio*> (p); quer != nullptr && quer->querEsc())
                    return false;

            // Depois, fora do aviso de tecla: fechar a janela apaga o controle.
            juce::Component::SafePointer<juce::DialogWindow> seguro (janela);
            juce::MessageManager::callAsync ([seguro]
            {
                if (seguro != nullptr)
                    seguro->escapeKeyPressed();
            });
            return true;
        }

        /** Alt+F4 com o foco em 'c' dentro de uma janela de dialogo: fecha pelo X (closeButtonPressed). */
        static bool altF4 (juce::Component* c)
        {
            auto* janela = c != nullptr ? c->findParentComponentOfClass<juce::DialogWindow>() : nullptr;

            if (janela == nullptr)
                return false;

            juce::Component::SafePointer<juce::DialogWindow> seguro (janela);
            juce::MessageManager::callAsync ([seguro]
            {
                if (auto* janela = static_cast<juce::Component*> (seguro.getComponent()))
                    janela->userTriedToCloseWindow();      // o mesmo que o X (e o Alt+F4 do Windows)
            });
            return true;
        }

        std::function<void (const juce::String&)> anotaTecla;

    private:
        void globalFocusChanged (juce::Component* foco) override
        {
            if (foco == ultimo)
                return;

            if (ultimo != nullptr)
                ultimo->removeKeyListener (this);

            ultimo = nullptr;

            if (foco != nullptr && foco->findParentComponentOfClass<juce::DialogWindow>() != nullptr)
            {
                ultimo = foco;
                foco->addKeyListener (this);
            }
        }

        bool keyPressed (const juce::KeyPress& key, juce::Component* origem) override
        {
            if (anotaTecla)
                anotaTecla ("janela: " + key.getTextDescription());

            if (key.isKeyCode (juce::KeyPress::escapeKey) && ! key.getModifiers().isAnyModifierKeyDown())
                return esc (origem);

            // Alt+F4 (0.81-beta2): antes de qualquer controle ficar com a tecla (o seletor ficava), fecha como o
            // X da janela, que no Config desiste das mudancas.
            if (key.isKeyCode (juce::KeyPress::F4Key) && key.getModifiers().isAltDown())
                return altF4 (origem);

            return false;
        }

        juce::Component::SafePointer<juce::Component> ultimo;
    };
}

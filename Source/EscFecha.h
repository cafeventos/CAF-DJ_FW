#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Esc fecha a janela tambem com o foco num campo de texto (0.80-beta3, teste do DJ de 12/12).

        O campo de texto do JUCE fica com o Esc para ele e a janela nunca recebe a tecla: no editor de tags,
        no Config e em outras janelas o Esc nao fazia nada. Quem usa leitor de tela aperta Esc para desistir,
        sem procurar o botao Cancelar. Aqui, cada campo de texto que recebe o foco dentro de uma janela de
        dialogo (e que nao tem um Esc proprio, como o renomear do Config) passa o Esc para a janela, que
        fecha como se o Esc tivesse chegado a ela. */
    class EscFechaJanelas : private juce::FocusChangeListener
    {
    public:
        EscFechaJanelas()            { juce::Desktop::getInstance().addFocusChangeListener (this); }
        ~EscFechaJanelas() override  { juce::Desktop::getInstance().removeFocusChangeListener (this); }

        /** Separado para os testes: liga o Esc do campo a janela dele, se ele estiver numa. */
        static void ligar (juce::Component* foco)
        {
            auto* campo = dynamic_cast<juce::TextEditor*> (foco);

            if (campo == nullptr || campo->onEscapeKey != nullptr)
                return;

            if (campo->findParentComponentOfClass<juce::DialogWindow>() == nullptr)
                return;     // a janela principal (a busca da Biblioteca) tem o Esc dela

            juce::Component::SafePointer<juce::TextEditor> seguro (campo);
            campo->onEscapeKey = [seguro]
            {
                // Depois, fora do aviso do proprio campo: fechar a janela apaga o campo.
                juce::MessageManager::callAsync ([seguro]
                {
                    if (seguro != nullptr)
                        if (auto* janela = seguro->findParentComponentOfClass<juce::DialogWindow>())
                            janela->escapeKeyPressed();
                });
            };
        }

    private:
        void globalFocusChanged (juce::Component* foco) override   { ligar (foco); }
    };
}

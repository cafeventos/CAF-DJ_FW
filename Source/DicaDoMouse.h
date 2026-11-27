#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** A caixinha que aparece quando o mouse para em cima de um texto cortado (beta2): o nome
        inteiro da faixa no deck, a linha inteira da biblioteca.

        Por que nao a dica comum do JUCE (setTooltip): ela tambem vira a "ajuda" do controle para o
        leitor de tela, e o NVDA leria o nome duas vezes. Esta caixa so existe para quem enxerga:
        o texto vem de quem implementa DicaDoMouse, e o leitor de tela nunca o recebe. */
    struct DicaDoMouse
    {
        virtual ~DicaDoMouse() = default;

        /** O texto para o mouse parado neste ponto (em coordenadas do proprio componente);
            vazio = nenhuma caixa. */
        virtual juce::String dicaEm (juce::Point<int> ponto) = 0;

        /** O texto nao cabe na largura disponivel, com esta fonte? (quando cabe, nada de caixa) */
        static bool naoCabe (const juce::Font& fonte, const juce::String& texto, int largura)
        {
            return texto.isNotEmpty() && juce::GlyphArrangement::getStringWidth (fonte, texto) > (float) largura;
        }
    };

    /** A janela das caixinhas: uma so para o programa inteiro. Procura, do componente que esta
        debaixo do mouse para cima, o primeiro que sabe dar uma dica. */
    class JanelaDasDicas : public juce::TooltipWindow
    {
    public:
        JanelaDasDicas() : juce::TooltipWindow (nullptr, 600) {}

        juce::String getTipFor (juce::Component& c) override
        {
            const auto mouse = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition().roundToInt();

            for (auto* p = &c; p != nullptr; p = p->getParentComponent())
                if (auto* d = dynamic_cast<DicaDoMouse*> (p))
                    if (auto texto = d->dicaEm (p->getLocalPoint (nullptr, mouse)); texto.isNotEmpty())
                        return texto;

            return juce::TooltipWindow::getTipFor (c);
        }
    };
}

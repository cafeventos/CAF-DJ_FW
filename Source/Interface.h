#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Tamanho da interface (Config, secao Avancado, caixa "Interface"; beta2).

        Aumenta ou diminui o desenho de todas as janelas de uma vez: textos, botoes, ondas. E so
        visual - o leitor de tela fala igual. Pedido de quem enxerga (Be My Eyes, 27/11): num monitor
        grande deixado em 100% no Windows tudo fica miudo. A tela e pensada para um notebook de
        1366 por 768; no "Automatica" o programa cresce na proporcao do monitor.

        O telao do Show Me nao muda: as fotos sao desenhadas sempre pixel por pixel da TV. */
    namespace Interface
    {
        /** As opcoes da caixa, na ordem: 0 = Automatica, depois 100%, 125%, 150% e 175%. */
        inline const juce::Array<double>& fixedSizes()
        {
            static const juce::Array<double> sizes { 1.0, 1.25, 1.5, 1.75 };
            return sizes;
        }

        inline int optionCount()        { return fixedSizes().size() + 1; }

        /** A conta do "Automatica": quanto a tela de 1366 por 768 cabe na area livre do monitor
            (em pontos do Windows, sem a barra de tarefas), em passos de 5%, de 100% a 200%.
            Nunca menor que 100%: em tela pequena o programa nao encolhe por conta propria. */
        inline double autoFactor (double freeWidth, double freeHeight)
        {
            // A barra de tarefas come uns 40 pontos da altura: um notebook de 1366 por 768 tem
            // 728 livres e continua em 100%.
            const double cabe = juce::jmin (freeWidth / 1366.0, (freeHeight + 40.0) / 768.0);
            return juce::jlimit (1.0, 2.0, std::floor (cabe * 20.0 + 1.0e-9) / 20.0);
        }

        /** O fator para a opcao escolhida (0 = Automatica, medindo o monitor principal agora). */
        inline double factorFor (int choice)
        {
            if (juce::isPositiveAndBelow (choice - 1, fixedSizes().size()))
                return fixedSizes()[choice - 1];

            auto& desk = juce::Desktop::getInstance();

            if (auto* d = desk.getDisplays().getPrimaryDisplay())
            {
                // As areas do JUCE ja vem divididas pelo fator atual do programa: desfaz, para
                // medir o monitor em pontos do Windows.
                const double atual = desk.getGlobalScaleFactor();
                return autoFactor (d->userArea.getWidth() * atual, d->userArea.getHeight() * atual);
            }

            return 1.0;
        }

        /** Texto de cada opcao da caixa. */
        inline juce::StringArray optionNames (const juce::String& automatica)
        {
            juce::StringArray s { automatica };

            for (auto f : fixedSizes())
                s.add (juce::String (juce::roundToInt (f * 100.0)) + "%");

            return s;
        }

        /** Aplica a opcao a todas as janelas. A janela principal que passar do monitor e trazida
            de volta para dentro dele. */
        inline void apply (int choice)
        {
            auto& desk = juce::Desktop::getInstance();
            const float novo = (float) factorFor (choice);

            if (std::abs (desk.getGlobalScaleFactor() - novo) < 0.001f)
                return;

            desk.setGlobalScaleFactor (novo);

            for (int i = 0; i < desk.getNumComponents(); ++i)
                if (auto* janela = dynamic_cast<juce::ResizableWindow*> (desk.getComponent (i)))
                    if (auto* d = desk.getDisplays().getDisplayForRect (janela->getScreenBounds()))
                        if (! d->userArea.contains (janela->getBounds()))
                        {
                            auto b = janela->getBounds();
                            b.setSize (juce::jmin (b.getWidth(), d->userArea.getWidth()),
                                       juce::jmin (b.getHeight(), d->userArea.getHeight()));
                            janela->setBounds (b.constrainedWithin (d->userArea));
                        }
        }
    }
}

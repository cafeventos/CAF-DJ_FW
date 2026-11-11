#pragma once

#include "AutoCaf.h"
#include "Widgets.h"

struct AutoCafSaveTests;     // teste (Tests.cpp)

namespace cafdj
{
    /** Janela do Auto-CAF.
        - Primeira vez (lista vazia): abre direto o Explorer para escolher varias faixas.
        - "Adicionar faixas" abre o Explorer de novo; as faixas vao para o fim da lista.
        - "Criar" fecha a janela com a lista pronta.
        - Na proxima vez, o botao principal vira "Play" (e "Parar Auto-CAF" enquanto toca).
        Na lista, as setas falam cada faixa e Delete remove a faixa escolhida. */
    class AutoCafPanel : public juce::Component,
                         private juce::ListBoxModel
    {
    public:
        AutoCafPanel (AutoCaf& autoCaf, bool openExplorerNow);

        void focusFirst();
        /** Dentro do Config: o Aplicar do proprio Config fecha a janela, e o Tab passa por aqui. */
        void embedInConfig()
        {
            closeButton.setVisible (false);
            setFocusContainerType (FocusContainerType::none);
        }
        void resized() override;
        void paint (juce::Graphics&) override;

    private:
        class TrackList : public juce::ListBox
        {
        public:
            explicit TrackList (AutoCafPanel& o) : juce::ListBox ("Faixas", &o), owner (o) {}
            bool keyPressed (const juce::KeyPress&) override;
            void focusGained (FocusChangeType) override;
        private:
            AutoCafPanel& owner;
        };

        int getNumRows() override;
        juce::String getNameForRow (int row) override;
        void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
        void selectedRowsChanged (int lastRowSelected) override;
        void deleteKeyPressed (int lastRowSelected) override;

        void speakRow (int row);
        void addTracks();
        void removeSelected();
        void mainAction();
        void openList();
        /** Com "Salvar lista" marcado: grava a lista (playlists\\nome.m3u8). Devolve o que falar. */
        juce::String saveListIfWanted();
        void clearList();
        void updateUi();

        friend struct ::AutoCafSaveTests;

        AutoCaf& ac;
        bool quiet = false;

        juce::Label statusLabel;
        TrackList list { *this };
        CafButton addButton, removeButton, openButton, mainButton, clearButton, closeButton;
        CafCheckBox shuffleBox, saveBox;
        juce::Label nameLabel;
        juce::TextEditor nameEditor;
        std::unique_ptr<juce::FileChooser> chooser;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoCafPanel)
    };
}

#pragma once

#include "Widgets.h"

namespace cafdj
{
    /** Navegador de musicas, a partir da pasta padrao (Config, secao Biblioteca).
        Mostra primeiro as pastas e depois as faixas, em ordem alfabetica.
        Usado pelo knob BROWSE da controladora e pela janela Biblioteca (F5). */
    class LibraryBrowser
    {
    public:
        /** Os textos devolvidos sao o que deve ser falado. */
        juce::String move (int delta);
        juce::String enter();           // entra na pasta escolhida
        juce::String up();              // volta para a pasta de cima
        juce::String describeCurrent();

        int size()                      { ensureScanned(); return entries.size(); }
        int index()                     { ensureScanned(); return current; }
        void setIndex (int i);
        juce::File entry (int i) const  { return entries[i]; }
        bool isFolder (int i) const     { return entries[i].isDirectory(); }
        juce::String nameOf (int i) const;
        juce::File folder()             { ensureScanned(); return dir; }

        /** A faixa escolhida (vazio se o cursor estiver numa pasta ou a lista estiver vazia). */
        juce::File selectedTrack();

        /** Chamado quando a pasta ou o item escolhido muda (a janela F5 acompanha o BROWSE). */
        std::function<void()> onChanged;

        static bool isAudioFile (const juce::File&);

    private:
        void ensureScanned();
        void scan (const juce::File& folder, const juce::File& select = {});
        void changed()                  { if (onChanged) onChanged(); }

        juce::File root, dir;
        juce::Array<juce::File> entries;
        int current = 0;
        bool scanned = false;
    };

    /** Janela Biblioteca (F5): a mesma navegacao do BROWSE, pelo teclado.
        Setas andam e falam, Enter entra na pasta, Backspace volta,
        Ctrl+L carrega no Deck A e Alt+L no Deck B. A janela fica aberta. */
    class LibraryPanel : public juce::Component,
                         private juce::ListBoxModel
    {
    public:
        LibraryPanel (LibraryBrowser&, std::function<void (int deck, const juce::File&)> loadToDeck);
        ~LibraryPanel() override;

        void focusFirst();
        void resized() override;
        void paint (juce::Graphics&) override;
        bool keyPressed (const juce::KeyPress&) override;

    private:
        class EntryList : public juce::ListBox
        {
        public:
            explicit EntryList (LibraryPanel& o) : juce::ListBox (tr (Txt::MusicList), &o), owner (o) {}
            bool keyPressed (const juce::KeyPress&) override;
            void focusGained (FocusChangeType) override;
        private:
            LibraryPanel& owner;
        };

        int getNumRows() override                       { return browser.size(); }
        juce::String getNameForRow (int row) override   { return browser.nameOf (row); }
        void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
        void selectedRowsChanged (int lastRowSelected) override;
        void returnKeyPressed (int) override            { enter(); }
        void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { enter(); }

        void syncFromBrowser();
        void enter();
        void goUp();
        void load (int deck);

        LibraryBrowser& browser;
        std::function<void (int, const juce::File&)> loadCallback;
        bool quiet = false;

        juce::Label folderLabel;
        EntryList list { *this };
        CafButton loadAButton, loadBButton, upButton, closeButton;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LibraryPanel)
    };
}

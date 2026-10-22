#pragma once

#include "Widgets.h"

namespace cafdj
{
    /** Tela "Audio": tipo de driver, saida, taxa de amostragem e buffer.
        Cada mudanca e falada pelo NVDA. Tem botoes Testar som, Default e Salvar e fechar. */
    class AudioSettingsPanel : public juce::Component,
                               private juce::ChangeListener,
                               private juce::Timer
    {
    public:
        AudioSettingsPanel (juce::AudioDeviceManager& manager, juce::File settingsFile);
        ~AudioSettingsPanel() override;

        void focusFirst()       { typeBox.grabKeyboardFocus(); }
        void resized() override;
        void paint (juce::Graphics&) override;

        /** Resumo falado da configuracao atual. */
        static juce::String describe (juce::AudioDeviceManager&);

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void refresh();
        void typeChosen();
        void deviceChosen();
        void rateChosen();
        void bufferChosen();
        void routingChosen();
        static int outputCount (juce::AudioDeviceManager&);
        void restoreDefaults();
        void save();
        juce::String applySetup (juce::AudioDeviceManager::AudioDeviceSetup&);

        // Navegar pelas opcoes e rapido (so fala); a placa de som so e reaberta
        // quando o usuario para numa opcao por um instante ou sai da caixa.
        void schedule (std::function<void()> apply);
        void applyPending();
        void timerCallback() override       { applyPending(); }
        std::function<void()> pendingApply;

        juce::AudioDeviceManager& dm;
        juce::File file;
        bool updating = false;

        juce::Label typeLabel, deviceLabel, masterLabel, phonesLabel, rateLabel, bufferLabel, infoLabel;
        CafSelector typeBox, deviceBox, masterBox, phonesBox, rateBox, bufferBox;
        CafButton testButton, defaultButton, closeButton;

        juce::Array<double> rates;
        juce::Array<int> buffers;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioSettingsPanel)
    };

    /** Ajuda: cada atalho numa linha de uma lista. Setas para cima e para baixo leem linha por linha.
        Tambem pode abrir o mesmo texto no Bloco de Notas. */
    class HelpViewer : public juce::Component,
                       private juce::ListBoxModel
    {
    public:
        explicit HelpViewer (const juce::String& text);

        void focusFirst();
        void resized() override;

    private:
        /** Lista que fala a linha atual pelo NVDA a cada seta. */
        class SpeakingList : public juce::ListBox
        {
        public:
            SpeakingList (HelpViewer& o) : juce::ListBox ("Atalhos", &o), owner (o) {}
            bool keyPressed (const juce::KeyPress&) override;
            void focusGained (FocusChangeType) override;
        private:
            HelpViewer& owner;
        };

        int getNumRows() override                       { return lines.size(); }
        juce::String getNameForRow (int row) override   { return lines[row]; }
        void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
        void selectedRowsChanged (int lastRowSelected) override;
        void speakRow (int row);
        void openInNotepad();

        juce::String fullText;
        juce::StringArray lines;
        bool quiet = false;
        SpeakingList list { *this };
        CafButton notepadButton, closeButton;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HelpViewer)
    };

    /** Tela "Config": um menu de secoes a esquerda (setas para cima e para baixo escolhem)
        e, a direita, os controles da secao (Tab chega neles). Ctrl+Tab tambem troca de secao. */
    class ConfigPanel : public juce::Component,
                        private juce::ListBoxModel
    {
    public:
        ConfigPanel();

        void focusFirst();
        void resized() override;
        void paint (juce::Graphics&) override;
        bool keyPressed (const juce::KeyPress&) override;

    private:
        /** Guia Biblioteca: pasta padrao das musicas. */
        class LibraryPage : public juce::Component
        {
        public:
            LibraryPage();
            void focusFirst()   { folderBox.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
        private:
            void refresh();
            void folderChosen();
            void browse();

            juce::Label folderLabel, infoLabel;
            CafSelector folderBox;
            CafButton browseButton;
            juce::Array<juce::File> folders;
            std::unique_ptr<juce::FileChooser> chooser;
            bool updating = false;
        };

        /** Guia Aparencia: DJ avatar. */
        class AppearancePage : public juce::Component
        {
        public:
            AppearancePage();
            void focusFirst()   { avatarBox.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
        private:
            juce::Label avatarLabel, infoLabel;
            CafSelector avatarBox;
        };

        /** Guia Efeitos: o que zerar ao carregar uma faixa nova. */
        class EffectsPage : public juce::Component
        {
        public:
            EffectsPage();
            void focusFirst()   { resetEffects.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
        private:
            juce::Label titleLabel, infoLabel;
            CafCheckBox resetEffects, resetEq;
        };

        /** Guia Auto-CAF: tempo de transicao, aleatorio, repetir e ultima pasta. */
        class AutoCafPage : public juce::Component
        {
        public:
            AutoCafPage();
            void focusFirst()   { fadeField.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
        private:
            juce::Label infoLabel;
            CafNumberField fadeField { T ("Tempo de transição"), 0, 60, T ("segundo"), T ("segundos") };
            CafCheckBox shuffleBox, repeatBox, folderBox, cueBox;
        };

        /** Secao Controladora: estado e fala dos controles. */
        class ControllerPage : public juce::Component, private juce::Timer
        {
        public:
            ControllerPage();
            void focusFirst()   { speechBox.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
        private:
            void timerCallback() override;
            juce::Label statusLabel, infoLabel;
            CafCheckBox speechBox;
        };

        /** Menu de secoes que fala cada item pelo NVDA. */
        class SectionMenu : public juce::ListBox
        {
        public:
            explicit SectionMenu (ConfigPanel& o) : juce::ListBox ("Menu", &o), owner (o) {}
            bool keyPressed (const juce::KeyPress&) override;
            void focusGained (FocusChangeType) override;
        private:
            ConfigPanel& owner;
        };

        int getNumRows() override                       { return names.size(); }
        juce::String getNameForRow (int row) override   { return names[row]; }
        void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
        void selectedRowsChanged (int lastRowSelected) override;

        void addSection (const juce::String& name, juce::Component* page);
        void showSection (int index, bool speak, bool focusControls);
        void focusCurrentPage();
        juce::String describeSection (int index) const;

        juce::StringArray names;
        juce::OwnedArray<juce::Component> pages;
        int current = 0;
        bool quiet = false;
        SectionMenu menu { *this };
        CafButton closeButton;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ConfigPanel)
    };

    /** Fecha a janela de dialogo que contem este componente. */
    void closeParentDialog (juce::Component&);
}

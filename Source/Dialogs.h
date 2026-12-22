#pragma once

#include "EscFecha.h"
#include "Lang.h"
#include "Widgets.h"
#include "ControllerMap.h"

namespace cafdj
{
    class AutoCaf;

    /** Tela "Audio": tipo de driver, saida, taxa de amostragem e buffer.
        Cada mudanca e falada pelo NVDA. Tem botoes Testar som, Default e Salvar e fechar. */
    class AudioSettingsPanel : public juce::Component,
                               private juce::ChangeListener,
                               private juce::Timer
    {
    public:
        AudioSettingsPanel (juce::AudioDeviceManager& manager, juce::File settingsFile);
        /** Esc no Config: a placa escolhida e ainda nao aplicada fica de fora. */
        void cancelarPendente()         { stopTimer(); pendingApply = nullptr; }
        ~AudioSettingsPanel() override;

        void focusFirst()       { typeBox.grabKeyboardFocus(); }
        /** Dentro do Config: o Aplicar do proprio Config fecha a janela, e o Tab passa por aqui. */
        void embedInConfig()
        {
            closeButton.setVisible (false);
            setFocusContainerType (FocusContainerType::none);
        }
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
        void timerCallback() override       { applyPending(); }     // nao usado desde a 0.80 (so Tab ou fechar)
        std::function<void()> pendingApply;

        juce::AudioDeviceManager& dm;
        juce::File file;
        bool updating = false;

        juce::Label typeLabel, deviceLabel, masterLabel, phonesLabel, rateLabel, bufferLabel, levelLabel, infoLabel;
        CafSelector typeBox, deviceBox, masterBox, phonesBox, rateBox, bufferBox, levelBox;
        CafCheckBox autoGainBox, monoBox;       // microfone foi para a Controladora; NVDA para a guia NVDA (beta8)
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

        /** Grava a lista de atalhos em %APPDATA%\\CAF-DJ\\atalhos.txt (so se o texto mudou). */
        static juce::File writeShortcutsFile (const juce::String& text);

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
        /** As secoes, na ordem do menu. */
        enum Section { library, autoCaf, autoCafOptions, sampler, effects, controller, avisos, mappers, appearance, recording, audio, languages, stems, advanced, nvda, about };

        ConfigPanel (juce::AudioDeviceManager& deviceManager, const juce::File& audioSettingsFile,
                     AutoCaf& autoCaf, bool openAutoCafExplorer, Section startSection = library);

        /** F1 dentro do Config abre o manual geral (beta7, pedido do DJ de 02/12). A janela principal
            liga isto ao abrir; o Config e uma janela a parte e o F1 nao chegava nela. */
        inline static std::function<void()> abrirManual;

        /** Gerar Logs (0.75): junta os registros num .zip dentro de pasta (vazio se falhou). */
        static juce::File gerarLogs (const juce::File& pasta);

        /** "Auto-CAF, 2 de 10" */
        juce::String describeSection (int index) const;
        /** Vai para a secao, como o DJ pelo menu (fala o nome e poe o foco nos controles). */
        void openSection (int index)     { showSection (index, true, true); }

        /** Ja consulta as unidades de disco da secao Biblioteca (fora da janela), para o F3 abrir com a lista pronta. */
        static void prepareDrives();
        int sectionCount() const                        { return names.size(); }

        void focusFirst();
        void resized() override;
        void paint (juce::Graphics&) override;
        bool keyPressed (const juce::KeyPress&) override;

        /** Esc ou Alt+F4 (0.80-beta4, decisao do DJ de 12/12): desfaz as opcoes mudadas desde que o Config
            abriu (placa de som e controladora inclusive). O Aplicar guarda. Acoes em arquivos (sons do
            Sampler renomeados, botoes ensinados nos Mapeamentos, Gerar Logs) nao voltam. Devolve o que mudou. */
        juce::StringArray desistir();
        /** A janela principal religa o que depende das opcoes desfeitas (volume, curva, sampler...). */
        inline static std::function<void (const juce::StringArray& chaves)> aoDesfazer;

        class LibraryPage : public juce::Component
        {
        public:
            LibraryPage();
            void focusFirst()   { folderBox.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
            /** Unidades de disco (C:\, D:\, pen drives...) com o nome de cada uma. Consultadas numa
                thread propria: um leitor de cartao vazio, um DVD ou uma unidade de rede que nao
                responde travava a janela ao abrir o Config. Enquanto a consulta nao volta, vale a
                lista da ultima vez. */
            struct Drive { juce::File root; juce::String text; };
            static std::vector<Drive> knownDrives();
            static void scanDrives (std::function<void()> done);

        private:
            void refresh();
            void folderChosen();
            void browse();

            juce::Label folderLabel, infoLabel;
            CafSelector folderBox;
            CafButton browseButton;
            CafCheckBox clearRequestsBox;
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
            juce::Label avatarLabel, infoLabel, interfaceLabel;
            CafSelector avatarBox;
            CafSelector interfaceBox;       // tamanho da interface (beta2; veio do Avancado na beta8)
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
            CafCheckBox resetEffects, resetEq, startBox;
            CafSelector tempoBox;
            juce::Label tailLabel;
            CafSelector tailBox;            // eco no backspin e no break (veio da Controladora na beta8)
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
            CafNumberField fadeField { tr (Txt::FadeInterval), 0, 60, tr (Txt::Segundo), tr (Txt::Segundos) };
            CafCheckBox shuffleBox, repeatBox, folderBox, cueBox, mergeBox;
            CafCheckBox playOnCreateBox;    // veio do Avancado (beta8)
            juce::Label nextModeLabel;
            CafSelector nextModeBox;    // Modo Desfile: o que o F7 faz com a faixa que sai
        };

        /** Secao Gravacao: pasta das gravacoes e esperar o Play para comecar. */
        class RecordingPage : public juce::Component
        {
        public:
            RecordingPage();
            void focusFirst()   { waitBox.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
        private:
            void updateInfo();
            juce::Label infoLabel, folderLabel;
            CafCheckBox waitBox;
            CafButton changeButton, openButton;
            std::unique_ptr<juce::FileChooser> chooser;
        };

        /** Secao Sobre: nome, versao e a ideia do CAF-DJ. Um texto so de leitura, que o Tab alcanca
            (o NVDA le tudo) e que fica grande e com bom contraste para quem enxerga ou tem baixa visao. */
        class AboutPage : public juce::Component
        {
        public:
            AboutPage();
            void focusFirst()   { text.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
            static juce::String aboutText();
        private:
            struct AboutText : juce::TextEditor
            {
                void focusGained (FocusChangeType) override;
            };
            AboutText text;
        };

        /** Secao Idiomas: o idioma do CAF-DJ e o editor de traducao. */
        class LanguagePage : public juce::Component
        {
        public:
            LanguagePage();
            void focusFirst()   { languageBox.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
        private:
            juce::Label languageLabel, infoLabel;
            CafSelector languageBox;
            juce::StringArray languageCodes;      // "auto", "pt-br", "es"... na ordem da caixa
            CafButton translateButton;
            CafButton atualizarButton;      // "Procurar traducoes atualizadas" (0.75-beta4): baixa do site
            bool procurando = false;        // 0.75-beta5: ignora o segundo clique enquanto procura
        };

        /** Secao Avancado: ajustes para problemas do Windows com algumas controladoras. */
        class AdvancedPage : public juce::Component
        {
        public:
            AdvancedPage();
            void focusFirst()   { loopMidiBox.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
        private:
            juce::Label infoLabel;
            CafCheckBox loopMidiBox;
            CafButton reconnectButton;
            CafButton logsButton;           // "Gerar Logs" (0.75): tudo num .zip, na pasta que o DJ escolher
            CafCheckBox coletaBox;          // "Coletar Dados para Suporte" (0.75): o retrato do Shift+F2 sozinho
        public:
            /** Junta os registros num .zip dentro de pasta; devolve o .zip (vazio se falhou). */
            static juce::File geraLogs (const juce::File& pasta);
        private:
            std::unique_ptr<juce::FileChooser> escolhePasta;
        };

        /** Guia Avisos (beta8, decisao do DJ de 03/12): tudo o que o CAF-DJ informa falando. */
        class AvisosPage : public juce::Component
        {
        public:
            AvisosPage();
            void focusFirst()   { speechBox.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
        private:
            CafCheckBox speechBox, tempoBpmBox, durationBox, bpmBox, folderBox, trackEndBox, thirtyBox, loopBox, jogPosBox, tapBpmBox;
            CafCheckBox keyListBox;         // 0.82: o tom na lista de faixas
            juce::Label orderLabel;
            CafSelector orderBox;           // 0.82 (decisao do DJ, 06/12 e 22/12): mesma ordem em todas as pastas ou a de cada pasta
            juce::Label keyLabel;
            CafSelector keyFormatBox;       // 0.75-beta4: as 5 formas do tom, no lugar da caixa "Informar o tom"
            CafCheckBox yearBox;            // 0.75-beta4: informar o ano da faixa ao carregar
        };

        /** Guia NVDA (beta8): tudo o que tem ligacao com o leitor de tela. */
        class NvdaPage : public juce::Component
        {
        public:
            NvdaPage();
            void focusFirst()   { nvdaVoiceBox.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
        private:
            CafCheckBox nvdaVoiceBox;
            CafSelector knobBox;
            CafButton nvdaButton, addonButton;
        };

        /** Guia Stems (beta6, decisao do DJ de 02/12): tudo dos stems junto. */
        class StemsPage : public juce::Component, private juce::Timer
        {
        public:
            StemsPage();
            void focusFirst()   { eqBox.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
        private:
            void timerCallback() override;
            void atualizaStems();
            CafSelector eqBox;              // "EQ atua como": Isolador / Equalizador (-26 dB) / Stems
            CafSelector stemsOfferBox;      // "Preparar Stems ao Carregar" (beta5)
            CafCheckBox keepQueueBox;       // "Continuar a fila dos stems ao abrir" (beta8)
            CafNumberField tirarField { tr (Txt::StemsTirarVoz), 0, 100, {}, {} };     // so o numero (DJ, 02/12)
            CafNumberField isolarField { tr (Txt::StemsIsolarVoz), 0, 100, {}, {} };
            CafButton stemsA, stemsB;       // teste dos stems, etapa 0 (beta4)
            bool stemsRodando = false;
        };

        /** Secao Controladora: estado e fala dos controles. */
        class ControllerPage : public juce::Component, private juce::Timer
        {
        public:
            void cancelarPendente()     { modeloPendente = false; }   // Esc no Config
            explicit ControllerPage (juce::AudioDeviceManager& deviceManager);
            ~ControllerPage() override;
            void focusFirst()   { deviceBox.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
        private:
            void timerCallback() override;
            juce::AudioDeviceManager& dm;
            juce::Label statusLabel, infoLabel;
            CafCheckBox invertTempoBox, keyLockBox, faderStartBox, quantizeLoopBox, vinylBox, backspinBox, loadCueBox;
            CafCheckBox micBox;             // veio do Audio (beta8)
            juce::Label curveLabel, jogLabel, loadTocandoLabel;
            CafSelector curveBox, jogBox, loadTocandoBox;   // jogBox: peso do pitch bend; loadTocandoBox: LOAD num deck tocando (beta6)
            // Mapa da controladora (0.76-beta2): a mesa (entre as conectadas) e o modelo do mapa dela.
            void refreshDevices();
            void syncModelBox();
            juce::String device() const;
            juce::Label deviceLabel, modelLabel;
            CafSelector deviceBox, modelBox;
            bool modeloPendente = false;    // modelo escolhido, ainda nao aplicado (vale no Tab ou ao fechar)
            void aplicarModelo();
            juce::StringArray devices;
            std::vector<ControllerMap::ModelInfo> models;
        };

        /** Lista que fala a linha atual e chama acoes no Enter e no Delete. */
        class SpeakingList : public juce::ListBox, public juce::ListBoxModel
        {
        public:
            SpeakingList();
            std::function<int()> rows;
            std::function<juce::String (int)> text;
            std::function<void (int)> onEnter, onDelete, onSelectionChanged;
            juce::String emptyText;
            bool quiet = false;
            void speakCurrent();
            void refreshRows();

            int getNumRows() override                       { return rows ? rows() : 0; }
            juce::String getNameForRow (int row) override   { return text ? text (row) : juce::String(); }
            void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool isSelected) override;
            void selectedRowsChanged (int row) override
            {
                if (onSelectionChanged) onSelectionChanged (row);
                if (! quiet) speakCurrent();
            }
            void returnKeyPressed (int row) override        { if (onEnter) onEnter (row); }
            void deleteKeyPressed (int row) override        { if (onDelete) onDelete (row); }
            bool keyPressed (const juce::KeyPress&) override;
            void focusGained (FocusChangeType) override;
        };

        /** Secao Sampler: os sons da pasta Samples (Carregar, Renomear e Remover). */
        class SamplerPage : public juce::Component
        {
        public:
            SamplerPage();
            void focusFirst();
            void resized() override;
            void paint (juce::Graphics&) override;
            bool keyPressed (const juce::KeyPress&) override;
        private:
            void refresh (int selectRow = -1);
            void loadFiles();
            void startRename();
            void finishRename (bool apply);
            void removeSelected();
            void duplicateSelected();
            juce::String rowText (int row) const;

            void slotChosen();
            void syncSlotBox();
            void optionChosen();

            void groupChosen();

            juce::Label infoLabel, nameLabel, slotLabel, modeLabel, groupLabel, chokeLabel, groupVolumeLabel;
            SpeakingList list;
            CafSelector slotBox, modeBox, groupBox, chokeModeBox, groupVolumeBox;   // modo, corte e volume: do grupo escolhido
            CafCheckBox loopBox, syncBox, chokeBox, quantizeBox, sixteenBox;      // Loop, Sync e Corte: do som escolhido
            CafButton loadButton, renameButton, duplicateButton, removeButton;
            juce::TextEditor nameEditor;
            juce::Array<juce::File> files;      // na ordem dos lugares
            juce::Array<int> fileSlots;         // lugar de cada um (-1 = sem lugar)
            juce::Array<double> durations;
            std::unique_ptr<juce::FileChooser> chooser;
            juce::File renaming;
        };

        /** Secao Mappers: o proprio DJ ensina ao CAF-DJ o que cada controle da sua mesa faz. */
        class MappersPage : public juce::Component, private juce::Timer, public EscProprio
        {
        public:
            bool querEsc() const override   { return learningRow >= 0; }   // Esc cancela o aprender
            MappersPage();
            ~MappersPage() override;
            void focusFirst()   { deviceBox.grabKeyboardFocus(); }
            void resized() override;
            void paint (juce::Graphics&) override;
            bool keyPressed (const juce::KeyPress&) override;
        private:
            void timerCallback() override;
            void refreshDevices();
            void startLearning (int row);
            void cancelLearning (const juce::String& message);
            void learned (int status, int data1);
            void candidate (int status, int data1, int value);
            std::map<int, int> learnCounts;
            double learnStartedAt = 0.0;
            ControllerMap::AprendeBotao learnBotao;     // SHIFT + botao (0.81-beta5)
            void clearSelected (int row);
            void clearAll();
            void exportMapper();
            void importMapper();
            double importArmedAt = 0.0;     // Importar com botoes ensinados: avisa e espera o segundo aperto
            std::unique_ptr<juce::FileChooser> mapperChooser;
            juce::String rowText (int row) const;
            juce::String device() const;

            juce::Label deviceLabel, infoLabel;
            CafSelector deviceBox;
            SpeakingList list;
            CafButton learnButton, clearButton, clearAllButton, exportButton, importButton;
            juce::StringArray devices;
            int learningRow = -1;
            int learnTicks = 0;
        };

        /** Menu de secoes que fala cada item pelo NVDA. */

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

        /** A secao so e montada quando for aberta (o Config abre mais rapido). */
        void addSection (const juce::String& name, std::function<juce::Component*()> makePage);
        juce::Component* page (int index);
        void showSection (int index, bool speak, bool focusControls);
        void focusCurrentPage();
        bool startedOnSection = false;      // aberto pelo F2 ou F4: o foco vai direto para os controles

        juce::StringArray names;
        std::vector<std::function<juce::Component*()>> makers;
        std::vector<std::unique_ptr<juce::Component>> pages;      // nullptr = ainda nao montada
        juce::Rectangle<int> pageArea;
        int current = 0;
        bool quiet = false;
        SectionMenu menu { *this };
        CafButton closeButton;
        juce::AudioDeviceManager& placas;
        juce::StringPairArray retratoAntes;     // as opcoes quando o Config abriu (Esc volta a elas)
        juce::String audioAntes;                // a placa de som quando o Config abriu

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ConfigPanel)
    };

    /** Fecha a janela de dialogo que contem este componente. */
    void closeParentDialog (juce::Component&);
}

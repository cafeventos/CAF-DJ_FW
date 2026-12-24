#pragma once

#include "Widgets.h"
#include "DicaDoMouse.h"

namespace cafdj
{
    /** Indice de todas as faixas da biblioteca (a pasta padrao e as de dentro), para a busca.
        Montado numa thread propria e guardado em %APPDATA%\CAF-DJ\indice_biblioteca.txt: ao abrir
        o CAF-DJ, o indice da ultima vez ja vale, e um novo e montado em segundo plano. */
    namespace LibraryIndex
    {
        /** Monta (de novo) o indice da pasta, fora da janela. done e chamado na janela ao terminar. */
        void rebuild (const juce::File& root, std::function<void()> done = {});

        /** Pronto para buscar (da ultima vez ou montado agora). */
        bool ready();

        /** Faixas cujo nome (ou o nome da pasta) contem o texto. Sem diferenca de maiusculas e acentos. */
        juce::Array<juce::File> search (const juce::String& text, int maxResults = 500);

        /** "Beyoncé - Halo" -> "beyonce - halo": minusculas, sem acentos, espacos simples. */
        juce::String normalise (const juce::String&);

        /** Le as faixas da pasta e das de dentro, sem seguir atalhos de pasta, sem repetir pasta e com limites. */
        void walk (const juce::File& root, const std::function<void (const juce::File&)>& found);

        /** O programa vai fechar: a leitura das pastas para na hora. */
        void shutdown();

        /** So para os testes: espera o indice ficar pronto. */
        bool waitUntilReady (int timeoutMs);
    }

    /** Biblioteca em dois paineis, como no VirtualDJ com o MallMuzik:
        - Pastas (a esquerda): uma arvore a partir da pasta padrao. Enter abre a pasta (as subpastas
          aparecem logo abaixo, um nivel para dentro) e Enter de novo fecha.
        - Faixas (a direita): as faixas da pasta escolhida, ou o resultado da busca.
        Setas para a direita e para a esquerda passam de um painel para o outro.
        Usado pela janela Biblioteca (F5) e pelo BROWSE da controladora (girar anda, apertar abre
        e fecha a pasta, Shift + apertar troca de painel). Os textos devolvidos sao o que deve ser falado. */
    class LibraryBrowser
    {
    public:
        enum Pane { folders = 0, tracks };

        struct FolderRow
        {
            juce::File dir;
            int level = 0;              // 0 = a pasta padrao
            bool open = false;
            bool hasSubfolders = false;
            bool requests = false;      // a lista Pedidos (a primeira linha da arvore)
            bool stems = false;         // a lista Meus Stems (a segunda linha, beta5)
            bool computer = false;      // Meu Computador (a segunda linha; abre as unidades)
            bool underComputer = false; // unidade ou pasta aberta a partir de Meu Computador
        };

        // --- Fala ---
        juce::String move (int delta);          // anda no painel atual
        juce::String enter();                   // pastas: abre ou fecha; faixas: diz a faixa escolhida
        juce::String up();                      // pastas: vai para a pasta de cima; faixas: volta para as pastas
        juce::String makeDefault();             // Shift+F: a pasta escolhida vira a pasta padrao
        juce::String switchPane();              // troca de painel (Shift + BROWSE)
        juce::String goToPane (Pane);           // setas direita e esquerda
        juce::String describeCurrent();
        juce::String describePane();            // "Pastas. C, aberta" / "Faixas, 23. Musica X"

        /** Busca: everywhere = pelo indice da biblioteca (a partir do painel de pastas); senao, so nas
            faixas soltas da pasta escolhida. within (so com everywhere): fica so com o que esta dentro
            dessa pasta, nas de dentro dela tambem (Ctrl+F no painel de pastas, fora da pasta padrao). */
        juce::String search (const juce::String& text, bool everywhere, const juce::File& within = {});
        /** A pasta onde o Ctrl+F do painel de pastas procura: a escolhida na arvore, com as de dentro.
            Vazio = a biblioteca inteira (na pasta padrao, em Pedidos, em Meu Computador, ou numa pasta
            de fora da biblioteca, que o indice nao conhece). */
        juce::File searchScope();
        juce::String clearSearch();
        bool isSearching() const                { return searching; }

        // --- Dados para a tela ---
        Pane pane() const                       { return currentPane; }
        int folderCount()                       { ensureScanned(); return (int) rows.size(); }
        const FolderRow& folderRow (int i)      { ensureScanned(); return rows[(size_t) juce::jlimit (0, (int) rows.size() - 1, i)]; }
        int folderIndex()                       { ensureScanned(); return folderPos; }
        void setFolderIndex (int i);

        int trackCount()                        { ensureScanned(); return trackList.size(); }
        juce::File trackAt (int i) const        { return trackList[i]; }
        juce::String trackName (int i) const    { return trackList[i].getFileNameWithoutExtension(); }
        /** O nome e, se a faixa ja tem BPM guardado (ja foi carregada alguma vez), o BPM original:
            "Corona - Rhythm of the Night, 122,8 BPM" (teste27, como as setas do VirtualDJ). */
        juce::String trackLabel (int i) const;
        int trackIndex()                        { ensureScanned(); return trackPos; }
        void setTrackIndex (int i);

        /** A faixa escolhida no painel de faixas (vazio no painel de pastas ou com a lista vazia). */
        juce::File selectedTrack();
        /** A pasta escolhida na arvore. */
        juce::File folder()                     { ensureScanned(); return rows.empty() ? root : rows[(size_t) folderPos].dir; }
        bool showingComputer()                  { ensureScanned(); return ! rows.empty() && rows[(size_t) folderPos].computer; }
        int defaultRow() const;                 // linha da pasta padrao (depois de Pedidos e Meu Computador)
        static juce::Array<juce::File> drives();    // unidades prontas (sem CD vazio nem rede caida)

        // --- Pedidos (como a Sidelist do VirtualDJ): faixas guardadas para tocar mais tarde ---
        /** Shift+P: a faixa escolhida vai para Pedidos ("Musica pedida."). O arquivo nao muda de lugar. */
        juce::String addRequest (const juce::File&);
        /** Delete em Pedidos: tira a faixa escolhida da lista (o arquivo continua no computador). */
        juce::String removeSelectedRequest();
        bool showingRequests();
        int requestCount()                      { ensureScanned(); return requests.size(); }

        // --- Meus Stems (beta5): as faixas com stems prontos e, depois, as da fila ---
        bool showingStems();
        int stemsCount();
        /** A fila mudou: refaz a lista Meus Stems, se ela estiver aberta. */
        void stemsChanged();

        /** Shift+Enter: fecha a pasta atual (ou a de cima, levando o cursor para ela). */
        juce::String closeFolder();
        /** Shift+Enter duas vezes rapido: fecha todas e volta para a pasta padrao. */
        juce::String closeAll();

        /** Chamado quando algo muda (a janela F5 acompanha o BROWSE). */
        std::function<void()> onChanged;

        /** Beta8: as pastas sao lidas em segundo plano ao abrir o CAF-DJ (no HD antigo a janela
            parava ate 15 s). A lista da ultima vez (biblioteca-cache.txt) aparece na hora; a leitura
            por tras so confere o que mudou e atualiza sem falar. */
        void comecaLeitura();
        bool leituraPronta() const              { return pronta; }
        /** Na thread da janela: a primeira leitura terminou, ou a conferencia trouxe mudancas. */
        std::function<void()> onLeituraPronta;

        // ----- Exibicao: a ordem da lista de faixas (0.82, parte 1 do plano de 10/12) -----
        enum Ordem { porNome = 0, porBpm, porTom, porCombina, porArtista, porTitulo, porAno };
        /** Ordena as faixas da pasta (ou da busca) e devolve a fala ("Ordenado por BPM"). A faixa escolhida
            continua escolhida. Pedidos e Meus Stems mantem a ordem deles. */
        juce::String ordenar (int ordem);
        juce::String inverterOrdem();
        int ordem() const                       { return ordemAtual; }
        bool ordemInvertida() const             { return invertida; }
        bool podeOrdenar();                     // pasta ou busca (nao Pedidos, Meus Stems, Meu Computador)
        /** O deck no ar para o "Combina com o que esta tocando": BPM tocando agora, tom e semitons. */
        std::function<bool (double& bpm, juce::String& tom, int& semitons)> deckNoAr;
        /** Busca por letra (0.82, decisao do DJ em 19/12): a proxima faixa, na ordem atual, cujo nome de
            arquivo comeca com a letra; -1 se nenhuma. */
        int proximaComLetra (juce::juce_wchar letra) const;
        /** As tags que faltavam chegaram (leitura em segundo plano): a lista foi reordenada. */
        std::function<void()> onOrdemMudou;
        /** Artista, titulo, ano e tom das tags, ja lidos (memoria; sem disco). Testes e a fala da lista. */
        static bool tagsGuardadas (const juce::File& f, juce::String& artista, juce::String& titulo, int& ano, juce::String& tom);
        /** Testes: le agora, na mesma thread, as tags que faltam. */
        static void leTagsAgora (const juce::Array<juce::File>& faixas);
        /** Testes: ainda ha leitura de tags em segundo plano? */
        static bool lendoTags();
        ~LibraryBrowser();

        static bool isAudioFile (const juce::File&);

        // Compatibilidade: o painel atual.
        int size()                              { return currentPane == folders ? folderCount() : trackCount(); }
        int index()                             { return currentPane == folders ? folderIndex() : trackIndex(); }
        void setIndex (int i)                   { if (currentPane == folders) setFolderIndex (i); else setTrackIndex (i); }

    private:
        void ensureScanned();
        void rebuildRows();
        void loadTracks();
        juce::Array<juce::File> subfoldersOf (const juce::File&);
        void remember();
        void changed()                          { if (onChanged) onChanged(); }
        juce::String folderText (int i, bool withLevel);

        using Mapa = std::map<juce::String, juce::Array<juce::File>>;
        void aplicaLeitura (Mapa subpastas, Mapa arquivos);
        bool carregaCache();
        void gravaCache();

        juce::File root;
        std::vector<FolderRow> rows;
        std::map<juce::String, juce::Array<juce::File>> subfolderCache;
        Mapa filesCache;                // faixas de pastas lidas em segundo plano (usadas uma vez)
        juce::StringArray doArquivo;    // pastas que vieram da lista guardada, ainda nao conferidas
        bool pronta = false;
        std::shared_ptr<std::atomic<bool>> vivo = std::make_shared<std::atomic<bool>> (true);
        std::unique_ptr<juce::Thread> leitor;
        juce::StringArray openFolders;
        juce::Array<juce::File> trackList;
        juce::File tracksOf;            // pasta das faixas mostradas
        bool tracksAreRequests = false;
        bool tracksAreStems = false;
        bool searchInRequests = false;  // a busca na tela foi feita dentro de Pedidos (o Delete vale)
        juce::StringArray requests;     // Pedidos (caminhos completos)
        int folderPos = 0, trackPos = 0;
        int lastSpokenLevel = -1;
        Pane currentPane = folders;
        bool scanned = false, searching = false;
        int ordemAtual = ordemDoConfig();       // 0.82: a ordem da lista de faixas (Config)
        bool invertida = invertidaDoConfig();
        static int ordemDoConfig();
        static bool invertidaDoConfig();
        int aplicaOrdem();              // devolve quantas faixas ainda esperam a leitura das tags
        void reordena();                // de novo, mantendo a faixa escolhida (as tags chegaram)
        void ordemDaPasta();            // "lembrar a ordem de cada pasta": a ordem guardada desta pasta
        void guardaOrdem();
        juce::String searchText;
    };

    /** Janela Biblioteca (F5): os dois paineis, pelo teclado. Setas andam e falam; seta para a direita
        e para a esquerda trocam de painel; Enter abre e fecha a pasta; Ctrl+F busca; Esc limpa a busca;
        Ctrl+L carrega no Deck A e Alt+L no Deck B. */
    class LibraryPanel : public juce::Component
    {
    public:
        /** forwardKey: as teclas que a Biblioteca nao usa vao para a janela principal (Q da o Play,
            A fala o BPM...), sem precisar fechar a Biblioteca, como no VirtualDJ. */
        LibraryPanel (LibraryBrowser&, std::function<void (int deck, const juce::File&)> loadToDeck,
                      std::function<bool (const juce::KeyPress&)> forwardKey = {}, bool embedded = false);

        /** Dentro da janela principal (entre a Ajuda e o Config): sem botoes, e o Tab para so uma
            vez, no painel atual (as setas trocam de painel). As teclas que a Biblioteca nao usa
            sobem para a janela principal sozinhas. */
        bool isEmbedded() const             { return embedded; }

        /** A letra e atalho de deck ou do crossfader na janela principal (Q, W, D, S, A, P, O, J, K, L, G, H, C):
            a busca por letra da lista de faixas deixa passar (0.82-beta4, "atalhos primeiro"). */
        static bool letraDeAtalho (juce::juce_wchar letra);

        /** O foco esta num dos paineis (ou na busca). */
        bool hasFocusInside() const;

        /** Na janela principal, as pastas so sao lidas depois que o CAF-DJ abriu (ou no primeiro uso). */
        void activate();
        ~LibraryPanel() override;

        void focusFirst();
        void resized() override;
        void paint (juce::Graphics&) override;
        bool keyPressed (const juce::KeyPress&) override;

    private:
        /** Lista de um dos paineis: setas direita e esquerda trocam de painel. */
        class PaneList : public juce::ListBox, public juce::ListBoxModel, public DicaDoMouse
        {
        public:
            PaneList (LibraryPanel& o, LibraryBrowser::Pane p);
            /** A linha inteira quando o mouse para em cima de uma linha cortada (beta2). */
            juce::String dicaEm (juce::Point<int> ponto) override;
            /** Arrastar uma faixa ate um deck (beta2): a descricao leva o caminho do arquivo. */
            juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override;
            int getNumRows() override;
            juce::String getNameForRow (int row) override;
            void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
            void selectedRowsChanged (int row) override;
            void returnKeyPressed (int) override;
            void deleteKeyPressed (int) override;
            void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override  { returnKeyPressed (0); }
            bool keyPressed (const juce::KeyPress&) override;
            void focusGained (FocusChangeType) override;
            /** Botao direito numa linha: escolhe a linha e abre o menu de contexto (beta6). */
            void listBoxItemClicked (int row, const juce::MouseEvent&) override;
            /** Menu de contexto (beta6): Shift+F10, tecla de Aplicacao ou botao direito. */
            void abrirMenu();
            /** A tecla de Aplicacao: o JUCE a trata como modificadora (como o Shift) e ela nunca chega
                ao keyPressed; so aparece como mudanca no estado das teclas (beta7). */
            bool keyStateChanged (bool isKeyDown) override;
            /** "Apagar stems": confirma num segundo menu (Cancelar primeiro) antes de apagar (beta8). */
            void confirmarApagar (const juce::File& faixa, bool daFila);
            void nomeiaMenu();
        private:
            LibraryPanel& owner;
            bool menuAberto = false;        // o menu segura as setas para os lados (beta7)
            bool aplicacaoApertada = false;
            const LibraryBrowser::Pane which;
        };

        class SearchBox : public juce::TextEditor
        {
        public:
            explicit SearchBox (LibraryPanel& o) : owner (o) {}
            bool keyPressed (const juce::KeyPress&) override;
        private:
            LibraryPanel& owner;
        };

        void syncFromBrowser();
        void say (const juce::String& text);
        void focusPane (LibraryBrowser::Pane, bool speak);
        void openSearch();
        void runSearch();
        void cancelSearch();
        void load (int deck);
        void updateTabStops();
        /** Menu de contexto, opcao "Preparar stems da pasta": as faixas soltas da pasta vao para a fila. */
        void prepararPasta();

        LibraryBrowser& browser;
        const bool embedded;
        bool active = false;
        double lastShiftEnterMs = 0.0;
        std::function<void (int, const juce::File&)> loadCallback;
        std::function<bool (const juce::KeyPress&)> forward;
        bool quiet = false;
        bool esperandoLeitura = false, avisouLendo = false;     // beta8
    public:
        /** Fase 2 da tela (0.75): a ponta direita da linha de cima fica para os pads do sampler (a
            janela principal poe la). Vazio enquanto a busca esta aberta. */
        void reservaNoTopo (int largura)            { reservaTopo = largura; resized(); }
        juce::Rectangle<int> areaReservada() const  { return areaDoTopo; }
        std::function<void()> onLayout;
    private:
        int reservaTopo = 0;
        juce::Rectangle<int> areaDoTopo;
        bool searchEverywhere = true;
        juce::File searchWithin;        // Ctrl+F no painel de pastas: so dentro desta pasta (vazio = tudo)

        juce::Label folderLabel, foldersTitle, tracksTitle, searchLabel;
        juce::Label dicaArrastar;           // "ou arraste a faixa ate o deck" (so desenho, beta2)
    public:
        /** As colunas da lista de faixas (beta2): Artista, Musica e BPM, em proporcao da largura. */
        static juce::Array<juce::Rectangle<int>> colunasDasFaixas (juce::Rectangle<int> linha);
    private:
        PaneList folderList { *this, LibraryBrowser::folders };
        PaneList trackList  { *this, LibraryBrowser::tracks };
        SearchBox searchBox { *this };
        CafButton loadAButton, loadBButton, searchButton, closeButton;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LibraryPanel)
    };
}

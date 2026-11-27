#pragma once

#include "ShowMeTela.h"
#include "Widgets.h"

namespace cafdj
{
    class ShowMeScreen;

    /** O que o Show Me precisa do resto do programa: por a musica num deck e dar o Play nele.
        O exibidor nao mexe no audio por conta propria - quem toca e o deck, como sempre. */
    struct ShowMeHost
    {
        virtual ~ShowMeHost() = default;
        virtual void showMeLoad (int deck, const juce::File& music) = 0;
        virtual void showMePlay (int deck) = 0;
        virtual bool showMeIsPlaying (int deck) = 0;
        /** A exibicao comecou: o programa fica com ela, porque a janela de preparo vai fechar. */
        virtual void showMeStarted (std::unique_ptr<ShowMeScreen> exibicao) = 0;
        /** Pausa ou volta a musica junto com as fotos (o espaco pausa a exibicao inteira). */
        virtual void showMePauseMusic (int deck, bool pausar) = 0;
        /** Esta musica ja esta no deck e pronta para tocar? (o carregamento e em segundo plano) */
        virtual bool showMeLoaded (int deck, const juce::File& music) = 0;
        /** A faixa chegou ao fim sozinha (nao foi o DJ que pausou): a proxima da trilha pode entrar. */
        virtual bool showMeTrackEnded (int deck) = 0;
        /** Baixa a musica aos poucos neste tanto de segundos e para o deck no fim (o fim das fotos). */
        virtual void showMeFadeOut (int deck, double seconds) = 0;
        /** Desiste de baixar: o DJ voltou fotos, a musica sobe de volta. */
        virtual void showMeFadeCancel (int deck) = 0;
        /** Tecla que o exibidor nao usa: vale no CAF-DJ do mesmo jeito (o DJ continua mixando). */
        virtual bool showMeKey (const juce::KeyPress& key) = 0;
    };

    /** A exibicao em si: a janela sem bordas na TV, as fotos passando e as teclas do DJ.
        Fica por cima de tudo na tela escolhida; o CAF-DJ continua atras, funcionando. */
    class ShowMeScreen : public juce::Component,
                         private juce::Timer
    {
    public:
        ShowMeScreen (const ShowMe::Project& project, const juce::Array<Photo>& photos, ShowMeHost* host);
        ~ShowMeScreen() override;

        /** Abre na tela escolhida e comeca (com a musica no deck, se houver). */
        void begin();
        /** Liga a placa de video para o zoom lento. Chamar so com o telao ja visivel na tela e sem
            nenhuma janela modal aberta (beta2). Sem zoom, nao faz nada. */
        void startVideo();
        void resized() override;
        bool keyPressed (const juce::KeyPress& key) override;
        /** Clique fora do telao nao faz nada e nao apita: apito no meio da festa, nunca. */
        void inputAttemptWhenModal() override {}

        /** Fecha a exibicao (Esc, ou o fim das fotos se o DJ pediu). */
        std::function<void()> onFinish;

    private:
        void timerCallback() override;
        void speakWhere();
        void speakPhoto();

        ShowMe::Project proj;
        ShowMeHost* dono;
        juce::Array<Photo> fotos;
        ShowMe::Show relogio;
        ShowMe::PhotoLoader carregador;
        ShowMe::ShowView tela;
        int lastSpoken = -1;
        int lastPainted = -1;       // a foto que esta desenhada no telao agora
        bool lastReady = false;     // ela estava pronta quando foi desenhada
        bool endDone = false;       // o fim das fotos ja foi avisado
        bool fadeDone = false;      // o pedido para baixar a musica ja foi feito
        int musicAt = 0;            // qual musica da trilha esta no deck
        bool musicOver = false;     // a trilha acabou antes das fotos, e o DJ ja foi avisado
        bool musicPending = false;  // pedida, esperando o carregamento acabar para dar Play
        double lastAlpha = 0.0;     // a mensagem final, na ultima vez que o telao foi desenhado

       #if JUCE_MODULE_AVAILABLE_juce_opengl
        // Zoom lento (0.74-beta1): a foto muda de tamanho a cada quadro, entao o telao e redesenhado
        // 30 vezes por segundo. Desenhar isso no processador ja travou a janela do CAF-DJ (73 s, com
        // a foto parada redesenhada sem parar). Com o zoom ligado, quem desenha e a placa de video
        // (OpenGL). Se ela nao abrir em 2 s, o zoom desliga nesta exibicao e tudo volta como antes.
        //
        // beta2: a placa so e ligada DEPOIS de a janela do telao estar na tela e a janela de preparo
        // ter fechado. Na beta1 ela era ligada antes, com a janela de preparo ainda modal: o Windows
        // apitava (a janelinha da placa contava como "clique fora da janela modal") e o telao ficava
        // preto. E o vigia agora conta quadros desenhados de verdade: abrir nao basta, tem que desenhar.
        struct VigiaDoVideo : juce::OpenGLRenderer
        {
            void newOpenGLContextCreated() override;
            void renderOpenGL() override              { ++quadros; }
            void openGLContextClosing() override      {}

            std::atomic<bool> abriu { false };
            std::atomic<int> quadros { 0 };
            juce::CriticalSection trava;
            juce::String placa;         // fabricante, modelo e versao do OpenGL, para o lentidao.txt
        };

        VigiaDoVideo vigiaDoVideo;
        std::unique_ptr<juce::OpenGLContext> video;
        double videoDesde = 0.0;
        bool videoAnotado = false;      // o resultado da placa ja foi para o lentidao.txt
       #endif

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShowMeScreen)
    };

    /** A janela do Show Me: tres paginas (Fotos, Exibicao e Musica), o projeto salvo e o botao
        que comeca a exibicao. Tudo pelo teclado, com o NVDA dizendo cada linha. */
    class ShowMeWindow : public juce::Component,
                         private juce::ListBoxModel
    {
    public:
        explicit ShowMeWindow (ShowMeHost* host);
        ~ShowMeWindow() override;

        static void open (juce::Component* near, ShowMeHost* host);

        void focusFirst();
        /** Troca de pagina de fora (0 Fotos, 1 Exibicao, 2 Musica): o desenho da tela usa isto. */
        void mostrarPagina (int pagina);
        void resized() override;
        void paint (juce::Graphics&) override;

    private:
        // A pagina que esta na tela.
        enum class Page { fotos, exibicao, musica };

        void showPage (Page p, bool speak);
        void chooseFolder();
        /** Le a pasta de novo, numa thread propria: cada foto tem o seu cabecalho aberto para
            saber tamanho e orientacao, e com a pasta cheia isso travava a janela por segundos. */
        void rescanFolder();
        void folderRead (juce::Array<Photo> lidas);
        /** Refaz a lista do que vai para o telao, sem ler a pasta de novo. */
        void rescan();
        void removeChosen();
        /** Gira a foto escolhida um quarto de volta (1 = direita, -1 = esquerda), guardado no projeto. */
        void rotateChosen (int direction);
        void addMusic();
        void removeMusic();
        /** Guarda por cima do arquivo do projeto, se ele ja tem nome; senao, pergunta o nome. */
        void saveProject();
        /** Pergunta o nome sempre (o "Salvar como" dos editores de texto). */
        void saveProjectAs();
        void loadProject();
        /** Poe na tela um projeto ja aberto (do arquivo escolhido ou do ultimo da vez passada). */
        void fillFromProject (const juce::File& f);
        /** Poe na previa a foto da linha escolhida (ou tira, se nao houver foto). */
        void updatePreview();
        void startShow();
        /** Faz a conta do tempo por foto que encaixa as fotos na trilha, e fala o resultado. */
        void fitToMusic();
        /** Poe o Windows em "Estender" e conta o que aconteceu (o DJ nao ve a TV acender). */
        void extendToTv();
        void applyFromControls();
        juce::String summary() const;

        // Lista: na pagina Fotos mostra as fotos; na pagina Musica, as musicas.
        int getNumRows() override;
        void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
        juce::String getNameForRow (int row) override;
        void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
        void deleteKeyPressed (int row) override;
        void selectedRowsChanged (int row) override;
        bool keyPressed (const juce::KeyPress& key) override;

        /** Mostra a foto escolhida na lista, num canto da janela. O DJ cego nao tem como ver que uma
            foto chegou deitada; quem esta do lado dele - as vezes o proprio contratante - tem. Assim
            da para conferir e consertar a posicao ANTES de o telao abrir, em vez de descobrir no meio
            da exibicao.

            A foto e aberta numa thread propria: num HD que gira, abrir um JPEG de celular leva
            decimos de segundo, e a janela nao pode parar por causa disso. */
        class PhotoPreview : public juce::Component, private juce::Thread
        {
        public:
            PhotoPreview();
            ~PhotoPreview() override;

            /** Pede a foto. Chamar de novo troca o pedido: so a ultima interessa. */
            void show (const Photo& p);
            void clear();

            void paint (juce::Graphics&) override;
            void resized() override;

        private:
            void run() override;

            juce::CriticalSection trava;
            Photo pedida;                   // sob a trava
            juce::Rectangle<int> areaPedida;        // sob a trava
            bool temPedido = false;                 // sob a trava

            juce::Image imagem;                     // so a thread da janela mexe
            juce::File mostrando;
            int mostrandoQuartos = -1;
            bool abrindo = false;
        };

        ShowMeHost* dono;
        ShowMe::Project proj;
        /** A thread que le a pasta, para a janela nao congelar enquanto isso. */
        class Leitora : public juce::Thread
        {
        public:
            Leitora (ShowMeWindow& j, juce::File pasta) : juce::Thread ("Show Me pasta"), janela (&j), onde (pasta) {}
            void run() override;

        private:
            juce::Component::SafePointer<ShowMeWindow> janela;
            juce::File onde;
        };

        std::unique_ptr<Leitora> leitora;
        juce::Array<Photo> todas;       // tudo o que a pasta tem
        juce::Array<Photo> fotos;       // o que vai para o telao (sem as que o DJ tirou)
        juce::Array<ShowMe::Screen> telas;
        juce::File projectFile;
        Page page = Page::fotos;

        CafSelector pageBox { {} }, screenBox { {} }, timeBox { {} }, fadeBox { {} }, endBox { {} },
                     outBox { {} }, deckBox { {} }, styleBox { {} };
        CafCheckBox namesBox, zoomBox;
        juce::TextEditor messageEditor;     // mensagem final, por cima da ultima foto (0.74-beta1)
        juce::Label folderLabel, warningLabel, previewLabel, messageLabel, styleLabel;
        PhotoPreview preview;
        juce::OwnedArray<juce::Label> rotulos;      // o nome de cada caixa, para quem enxerga
        juce::ListBox list { {}, this };
        CafButton folderButton, addButton, fitButton, extendButton, openButton, saveButton, saveAsButton,
                  startButton, closeButton;
        juce::Array<double> temposNaCaixa;      // os valores da caixa "Tempo por foto", na ordem dela
        std::unique_ptr<juce::FileChooser> chooser;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShowMeWindow)
    };
}

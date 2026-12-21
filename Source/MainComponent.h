#pragma once

#include "EscFecha.h"
#include "SmartFader.h"
#include "AnaliseBiblioteca.h"
#include "AvisoSemSom.h"
#include <map>
#include "KeyModes.h"
#include "Recorder.h"

#include "DeckPanel.h"
#include "MixerPanel.h"
#include "Widgets.h"
#include "AutoCaf.h"
#include "Controller.h"
#include "Sampler.h"
#include "NvdaVoice.h"
#include "Mic.h"
#include "Library.h"
#include "ShowMeWindow.h"
#include "Stems.h"
#include "TelaSampler.h"
#include "Abertura.h"

namespace cafdj
{
    /** Marca do cronometro da abertura entre os membros do MainComponent (0.81-beta7): os membros nascem na
        ordem em que estao declarados, entao uma marca entre eles diz quanto cada grupo levou. No notebook
        do voluntario da Inpulse 500, "decks, mixer e partes do programa" levava 11,6 s com o computador frio
        e 1,4 s na segunda abertura, sem dizer qual parte. */
    struct MarcaDaAbertura
    {
        explicit MarcaDaAbertura (const char* parte) { Abertura::marca (parte); }
    };

    /** A janela principal: Deck A (verde), Mixer (azul e branco), Deck B (amarelo). */
    class MainComponent : public juce::AudioAppComponent,
                          public ShowMeHost,
                          public juce::DragAndDropContainer,      // arrastar faixa da biblioteca ate o deck (beta2)
                          private juce::Timer,
                          private juce::ChangeListener,
                          private juce::FocusChangeListener
    {
    public:
        MainComponent();
        ~MainComponent() override;

        // Audio
        void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
        void getNextAudioBlock (const juce::AudioSourceChannelInfo& bufferToFill) override;
        void renderAudio (const juce::AudioSourceChannelInfo& bufferToFill);
        void releaseResources() override;

        // Interface
        void paint (juce::Graphics&) override;
        void resized() override;
        bool keyPressed (const juce::KeyPress& key) override;
        void autoCafPlayStop();
        /** Soltar W ou O (Cue segurado, como no CDJ). */
        bool keyStateChanged (bool isKeyDown) override;

        static juce::String helpText();
        /** O que o F12 fala (e o relogio da tela mostra): "11:40". */
        static juce::String clockText (const juce::Time&);

        /** Tem algum deck tocando? */
        bool isAnythingPlaying() const      { return engineA.isPlaying() || engineB.isPlaying(); }

        /** Pergunta se quer parar o baile. A musica continua ate o usuario responder. */
        void askToQuit (std::function<void (bool)> answer);

    private:
        void timerCallback() override;
        /** A lista de placas mudou (ligou ou desligou uma): a placa preferida volta sozinha. */
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        bool restoringDevice = false;
        bool cardCheckPending = false;      // ja ha uma conferencia de placa marcada (nao marca outra)
        void showHelp();
        void showAudioSettings();
        void showConfig (int section = 0, const juce::String& extra = {});
        void checkPreferredCard();
        /** Ctrl+Shift+B (e Shift + BEAT esquerda da FLX4): analisa de novo o BPM das faixas carregadas. */
        void reanalyseAll();
        void showAutoCaf();
        void showLibrary();
        /** F6: a janela do Show Me (as fotos da festa no telao). */
        void showShowMe();

        // O Show Me pede o deck emprestado para a musica da exibicao; quem toca continua sendo o deck.
        void showMeLoad (int deck, const juce::File& music) override;
        void showMePlay (int deck) override;
        bool showMeIsPlaying (int deck) override;
        bool showMeTrackEnded (int deck) override;
        bool showMeLoaded (int deck, const juce::File& music) override;
        void showMeStarted (std::unique_ptr<ShowMeScreen> exibicao) override;
        void showMePauseMusic (int deck, bool pausar) override;
        bool showMeKey (const juce::KeyPress& key) override;
        void showMeFadeOut (int deck, double seconds) override;
        void showMeFadeCancel (int deck) override;
        void updateShowMeFade();

        std::unique_ptr<ShowMeScreen> showMe;   // a exibicao no telao, enquanto estiver no ar

        // A descida da musica no fim das fotos do Show Me.
        int fadeDeck = -1;
        double fadeFrom = 0.0, fadeTo = 0.0, fadeStartMs = 0.0, fadeEndMs = 0.0;
        double fadeKeep = -1.0, fadeLastSet = -1.0;
        bool fadeStops = false;
        /** Ctrl+L / Alt+L: abre o Explorer depois que o DJ solta o Ctrl ou o Alt (no maximo 1,5 s). */
        void chooseFileWhenKeysReleased (DeckPanel& deck, int triesLeft = 50);
        void loadFromLibrary (int deck);
        void activateWindowAndFocus (bool firstTime);

        // Guarda do foco: se nenhum controle da janela ficar com o foco (o NVDA so ve a janela e para
        // de navegar, e as teclas nao chegam), o foco volta ao ultimo controle (ou ao Deck A).
        void globalFocusChanged (juce::Component* focused) override;
        void guardFocus();
        bool focusIsLost() const;
        juce::Component::SafePointer<juce::Component> lastFocus;
        juce::String lastFocusName;
        int focusLostChecks = 0, focusTicks = 0;
        bool speechWasSlow = false;     // o NVDA esta devendo uma fala e isso ja foi anotado
        bool jaTeveFoco = false;   // enquanto a janela esta abrindo ninguem tem o foco: isso nao e defeito.

        /** Teclas que chegam a janela sem nenhum controle em foco: o foco volta e a tecla vale. */
        struct KeyRescue : public juce::KeyListener
        {
            explicit KeyRescue (MainComponent& m) : owner (m) {}
            bool keyPressed (const juce::KeyPress&, juce::Component*) override;
            bool keyStateChanged (bool isKeyDown, juce::Component*) override;
            MainComponent& owner;
        };
        KeyRescue keyRescue { *this };
        juce::Component* keyRescueWindow = nullptr;
        static juce::File settingsFile();

        juce::AudioFormatManager formatManager;
        juce::TimeSliceThread readAheadThread { "CAF-DJ leitura de disco" };
        MarcaDaAbertura marcaLeitura { "leitura de disco" };
        juce::AudioBuffer<float> deckBuffers[2], masterBuffer;
        float lastGain[2] = { 0.8f, 0.8f };
        float lastTrim[2] = { 1.0f, 1.0f };
        double deviceRate = 44100.0;
        Sampler sampler;
        Mic mic;                                    // microfone da controladora (modo Microfone, Shift+M)
        MarcaDaAbertura marcaSampler { "sampler e microfone" };
        juce::AudioBuffer<float> micIn;             // a entrada, copiada antes de o buffer virar saida
        std::atomic<int> micInputs { 0 };           // entradas abertas agora (0 = sem microfone)
        NvdaVoice nvdaVoice;               // voz do NVDA no fone (complemento cafdjFone)
        MarcaDaAbertura marcaVoz { "voz do NVDA no fone" };
        int nvdaVoiceCheck = 0;
        juce::String voiceCardName;         // placa da ultima conferencia da voz no fone
        bool voiceCardIsController = false;
        int voiceCardRecheck = 0;
        LibraryBrowser library;
        MarcaDaAbertura marcaBiblioteca { "biblioteca" };
        std::atomic<float> headMix { 0.0f };
        std::atomic<float> masterVolume { 1.0f }, phonesVolume { 1.0f };   // knobs da Numark e da Hercules
        std::array<int, 2> bendHeld {};     // pitch bend da controladora seguro: +1, -1 ou 0 (por deck)
        float lastMasterVolume = 1.0f, lastPhonesVolume = 1.0f, lastMasterLevel = 1.0f;       // -1 = so pre-escuta no fone, +1 = so caixas
        std::atomic<int> outputChannels { 2 };

        DeckEngine engineA { formatManager, readAheadThread };
        DeckEngine engineB { formatManager, readAheadThread };
        MarcaDaAbertura marcaMotores { "motores dos decks" };

        AudioMeter meter;
        JanelaDasDicas dicas;       // o nome inteiro de um texto cortado, quando o mouse para em cima (beta2)
        DeckPanel deckA, deckB;
        MarcaDaAbertura marcaDecks { "telas dos decks" };
        MixerPanel mixerPanel;
        MarcaDaAbertura marcaMixer { "mixer" };
        AutoCaf autoCaf { deckA, deckB, engineA, engineB, mixerPanel };
        AnaliseBiblioteca analiseBiblioteca;     // "Analisar faixa" e "Analisar pasta" (0.77)
        MarcaDaAbertura marcaAutoCaf { "Auto-CAF e analise" };

        CafButton helpButton, configButton;
        // Barra de cima, so para o mouse (fase 1, beta2): o teclado tem o F6 e o modo Gravacao.
        CafButton showMeButton, recordButton;
        CafButton autoCafButton, smartFaderButton;      // barra de cima, fase 4 da tela (0.75-beta5)
        juce::String ultimaPlacaAnotada;    // a placa de som do ultimo evento anotado (Shift+F2, beta3)

        // Desenho da tela (beta3): tela leve com leitor de tela, e o desenho pelo processador quando a
        // placa de video trava a janela (o vigia conta as paradas dentro dela).
        int telaTicks = 0;
        int avisoSemSomTicks = 0;
        AvisoSemSom avisoSemSom;            // deck tocando sem chegar as caixas (0.78-beta2)
        bool voicemeeterAvisado = false;    // placa do Voicemeeter com o programa fechado (0.78-beta2)
        void conferirAvisoSemSom();
        void conferirVoicemeeter();
        bool telaLeveAnotada = false;
        void conferirDesenhoDaTela();

        // Stems com IA, etapa 0 (beta4): o teste pedido no Config, Avancado.
        Stems::Separador stems;
        MarcaDaAbertura marcaSeparador { "separador de stems" };
        int stemsFalado = 0;            // ultimo quarto (25, 50, 75%) falado
        void testarStems (int deck);
        void stemsTerminou (const Stems::Resultado&);

        // Etapa 1 (beta5): a fila, o Ctrl+Shift+S / Alt+Shift+S e a oferta ao carregar.
        Stems::Fila filaStems;
        MarcaDaAbertura marcaFilaStems { "fila dos stems" };
        void pedirStems (int deck);
        void oferecerStems (int deck);
        // Etapa 2 (beta6): carregar os stems da faixa de cada deck e marcar a que esta na fila.
        int stemsTicks = 0;
        void atualizaStemsDosDecks();
    /** Fase 2 da tela (0.75): os pads do sampler na linha de cima da Biblioteca. */
    std::unique_ptr<SamplerNaTela> samplerNaTela;
    void posicionaSamplerNaTela();
    /** Grava a fila dos stems (com a caixa da Guia Stems marcada), para continuar ao abrir (beta8). */
    void guardaFilaStems();
    juce::String filaGuardada;
    /** Menu de contexto, "Apagar stems" (beta8, depois da confirmacao). Devolve o que falar. */
    juce::String apagaStems (const juce::File& faixa);
        /** Poe todas as janelas do CAF-DJ para desenhar pelo processador (sem a placa de video). */
        static void desenharPeloProcessador();
        /** Processador, memoria, Windows, placa de video e discos, para os Eventos (configuracao minima). */
        juce::String retratoDoComputador() const;
        juce::Label tituloDaTela;           // "CAF-DJ" no canto da barra (so desenho)
        /** Poe o botao Gravar em dia com o gravador (o teclado e o Config tambem gravam). */
        void atualizaBarraDeCima();
        std::unique_ptr<LibraryPanel> libraryPanel;     // Biblioteca na janela, entre a Ajuda e o Config
        std::unique_ptr<ControllerHub> controller;
        EscFechaJanelas escFecha;                       // Esc fecha a janela mesmo num campo de texto
        void setupController();
        juce::String headMixText (double value) const;
        bool hasPhonesOutput() const;
        /** O deck que esta tocando (com os dois tocando, o que mais se ouve nas caixas); -1 = nenhum. */
        int playingDeck();
        // Modos da fileira de numeros (F11): Loop, Hot Cue, Sampler, Equalizador, Efeitos.
        int keyMode = KeyModes::startMode;     // sempre abre no modo Efeitos
        std::atomic<bool> samplerPhonesOnly { false };   // Alt+9 no modo Sampler: sampler so no fone
        juce::AudioBuffer<float> samplerBuffer;

        // Gravacao do master (modo Gravacao, Shift+R): Ctrl+I inicia, Ctrl+P para, Ctrl+S duracao.
        Recorder recorder;
        juce::AudioBuffer<float> recordBuffer;
        float recordLimiterGain = 1.0f, lastRecordLimiterGain = 1.0f;
    public:
        /** Limitador do master (e da gravacao): abaixa so o necessario e volta devagar; nunca passa de 1.
            Devolve true se precisou abaixar. Publico para os testes. */
        static bool applyLimiter (juce::AudioBuffer<float>&, int numSamples, float& gain, float& lastGain);
    private:
        Recorder::State lastRecorderState = Recorder::State::idle;
        void recordStart();
        void recordStop();
        juce::String recordStatus() const;
        void changeKeyMode (int direction);
        /** Ctrl/Alt + numero ou letra no modo atual. Devolve false se a tecla nao for do modo. */
        void micCommand (const KeyModes::Command&);
        bool handleModeKey (int key, const juce::ModifierKeys&);
    public:
        /** Para a foto da tela nos testes: poe os rotulos e botoes do mouse em dia sem esperar o timer. */
        void refreshForPhoto()      { deckA.refresh(); deckB.refresh(); mixerPanel.atualizaTelaMouse(); atualizaBarraDeCima(); }
        /** So para a foto dos stems (beta7): o Deck A com stems no EQ e o B preparando. */
        void stemsForPhoto()
        {
            deckA.setEtiquetaStems (tr (Txt::StemsTagEq));
            deckB.setEtiquetaStems (tr (Txt::StemsTagPreparando, 40));
            mixerPanel.stemsParaFoto (0);
            // Fase 2 (0.75): hot cues 1, 2 e 5 marcados no Deck A, para a foto mostrar como ficam acesos.
            for (int i : { 0, 1, 4 })
                engineA.setHotCue (i, 2.0 + i * 3.0);
            deckA.refresh();
        }
        /** Fase 3 e 4 da tela (0.75-beta5), so para a foto: o fone do A, o Eco do A, o metronomo do B,
            o Smart Fader e a gravacao ligados, para mostrar como ficam acesos. */
        void ligadosParaFoto()
        {
            engineA.setHeadphoneCue (true);
            deckA.setEffect (DeckEffects::echo, true);
            engineB.setMetronome (true);
            smartFader = true;
            recordButton.setToggleState (true, juce::dontSendNotification);
            recordButton.setButtonText (tr (Txt::MouseRecording));
            deckA.refresh(); deckB.refresh(); mixerPanel.atualizaTelaMouse();
            smartFaderButton.setToggleState (true, juce::dontSendNotification);
        }
        /** Para a foto: uma faixa em cada deck e a biblioteca lida (sem esperar os 2 s do comeco). */
        void loadForPhoto (const juce::File& faixaA, const juce::File& faixaB)
        {
            deckA.loadFile (faixaA);
            deckB.loadFile (faixaB);

            if (libraryPanel != nullptr)
                libraryPanel->activate();
        }
    private:
        /** Faz o comando de um modo (a tecla ja resolvida, ou um botao da tela). */
        bool handleModeCommand (const KeyModes::Command& cmd);
        std::array<bool, 8> keyPadDown {};     // Ctrl+1 a Ctrl+8 segurados (modo Segurar do sampler)
        /** Quantize do sampler: segundos ate a proxima batida da faixa que esta tocando (-1 = nenhuma). */
        double secondsToNextBeat();

        // Smart Fader: ao passar o crossfader de um lado para o outro, o BPM vai junto
        // (a faixa que entra comeca no BPM da que sai e volta aos poucos para o seu).
        void toggleSmartFader();
        void smartFaderFollow (double t);
        bool smartFader = false;
        int lastControllerSlot = 0;         // ultimo som do sampler tocado por uma controladora (volume do grupo, CMD DV-1)
        SmartFader::Passage smartPassage;   // so durante a passagem (0.77-beta1: nao guarda nada entre passagens)
        int tapDeck = -1;
        /** A tecla ja estava apertada (repeticao automatica do Windows)? Barra de espaco, W e O. */
        bool isKeyRepeat (int keyCode);
        std::map<int, double> heldKeys;     // tecla -> ultima vez que chegou, enquanto segurada
        double lastTapMs = 0.0;
        double lastTimerMs = 0.0;
        double lastF1Ms = 0.0;
        int onAirDeck = -1, airCandidate = -1;   // transicoes (o DJ avatar comemora)
        double airSinceMs = 0.0;              // F1 duas vezes seguidas abre a lista completa           // para notar quando a tela fica parada (lentidao.txt)
        int timerTicks = 0;

        // Diagnostico do audio (Shift+F2): quanto cada bloco leva e se a placa ficou esperando.
        std::atomic<double> worstBlockMs { 0.0 }, blockBudgetMs { 0.0 };
        std::atomic<juce::int64> worstBlockAt { 0 };     // hora (ms) do bloco mais demorado
        std::atomic<double> audioStallMs { 0.0 };        // bloco de 200 ms ou mais, para o lentidao.txt
        std::atomic<int> slowBlocks { 0 }, lateCallbacks { 0 }, totalBlocks { 0 }, limiterBlocks { 0 }, invalidFixes { 0 };
        float limiterGain = 1.0f, lastLimiterGain = 1.0f;
        std::atomic<int> phonesLimiterBlocks { 0 };
        float phonesLimiterGain = 1.0f, lastPhonesLimiterGain = 1.0f;
        // Metronomo de cada deck: um "tic" curto em cada batida do grid (mais agudo no 1 do compasso).
        struct Click { int remaining = 0, length = 0; double phase = 0.0, freq = 1000.0; };
        Click clicks[2];
        juce::AudioBuffer<float> clickBuffer;
        void renderClicks (int deck, double pos0, double pos1, int n);

        std::atomic<float> deckPeak[2] { 0.0f, 0.0f }, deckTrimmedPeak[2] { 0.0f, 0.0f }, deckOutPeak[2] { 0.0f, 0.0f };

        // O que estava acontecendo no deck na hora do maior pico (para o Shift+F2 dizer a causa).
        struct PeakMoment
        {
            std::atomic<juce::int64> atMs { 0 };
            std::atomic<int> effects { 0 };         // bit 0 Filtro, 1 Eco, 2 Reverb
            std::atomic<float> eqDb[3] { 0.0f, 0.0f, 0.0f };
            std::atomic<float> filter { 0.0f };
            std::atomic<bool> backspin { false }, scrubbing { false }, looping { false };
            std::atomic<int> extra { 0 };           // bit 0 freada, 1 rastro do eco, 2 deck ja parado
        };
        PeakMoment peakMoment[2];
        juce::String peakCause (int deck) const;
    public:
        /** O texto do Shift+F2 sobre o maior pico do deck (separado para os testes). */
        static juce::String describePeak (float peak, juce::int64 atMs, int effects, const float* eqDb, float filter,
                                          bool backspin, bool scrubbing, bool looping, int extra = 0);
    private:
        double lastCallbackMs = 0.0;
        // Relogio do audio (so a thread do audio mexe): o numero do bloco e o tempo tocado em ms,
        // contado pelas amostras. A trava do Sync usa para saber quanto a musica andou de verdade.
        juce::uint32 playheadBlock = 0;
        double playheadClockMs = 0.0;
        /** Shift+F2. automatico (0.75, "Coletar Dados para Suporte"): so grava, em segundo plano,
            marcado como automatico e tirando do arquivo o que passou de 7 dias. */
        juce::String audioDiagnosis (bool reset, bool automatico = false, bool emSegundoPlano = true);
        /** "Coletar Dados para Suporte": o retrato a cada 10 minutos com musica tocando. */
        void retratoParaSuporte();
        double ultimoRetratoMs = 0.0;
        bool tocouDesdeRetrato = false;
        /** A pergunta da primeira abertura (0.75). */
        void perguntaColetaDeDados();
        /** Para o diagnostico.txt: o jog e o Sync, os hot cues disparados e o ultimo pulo de cada deck. */
        juce::String jogAndHotCueReport();
        juce::String recordingReport();
        juce::String recordingContext() const;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
    };
}

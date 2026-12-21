#pragma once

#include "DeckEngine.h"
#include "Theme.h"
#include "Widgets.h"
#include "WaveformView.h"
#include "GridView.h"
#include "DicaDoMouse.h"
#include "TelaMouse.h"

namespace cafdj
{
    /** Atalhos de teclado de um deck (so para exibir nas dicas). */
    struct DeckKeys
    {
        juce::String play, cue, load, tempo;     // para a dica de cada botao (o NVDA le)
    };

    /** Um deck: carregar, Play, Cue, tempo e as falas. O volume fica no mixer. */
    class DeckPanel : public juce::Component,
                      public DicaDoMouse,
                      public juce::DragAndDropTarget
    {
    public:
        // --- Tela para o mouse (fase 1, beta2) ---
        /** O botao Sync foi clicado com o Sync desligado: a janela faz o mesmo que a tecla S do modo
            Sync (ela sabe qual e o outro deck). */
        std::function<void()> onSyncClicked;
        /** A onda com zoom em volta da agulha. Na tela nova ela mora no alto da janela, empilhada
            com a do outro deck, para quem enxerga ver se as batidas estao juntas. */
        GridView& gradeDoAlto()             { return gridView; }
        /** Etiqueta dos stems ao lado do tempo da faixa (beta7): "Stems no EQ", "Stems prontos",
            "Stems na fila", "Stems 40%". Vazio esconde. So desenho: o NVDA nao le. */
        void setEtiquetaStems (const juce::String& texto);

        // Uma faixa da biblioteca arrastada ate o deck (a descricao e o caminho do arquivo).
        bool isInterestedInDragSource (const SourceDetails&) override;
        void itemDragEnter (const SourceDetails&) override;
        void itemDragExit (const SourceDetails&) override;
        void itemDropped (const SourceDetails&) override;

        /** O nome inteiro da faixa quando o mouse para em cima dele e ele nao coube (beta2). */
        juce::String dicaEm (juce::Point<int> ponto) override;

        DeckPanel (const juce::String& letter, DeckEngine& engine, const DeckKeys& keys, const Palette& palette);

        // Acoes chamadas pelos botoes e pelos atalhos de teclado.
        void chooseFile();
        /** Carrega sem deixar a tela parada: prepara o arquivo fora da tela e depois carrega (Load da
            controladora, Biblioteca, Explorer). */
        void loadInBackground (const juce::File& file, bool peloDj = true);   // peloDj falso: Show Me (nunca troca o que toca)
        void togglePlay();
        void cue();
        /** Soltou o Cue (teclado ou controladora). */
        void cueReleased();
        bool isCuePreviewing() const                { return cuePreviewing; }
        void seek (double deltaSeconds);
        void nudgeTempo (double deltaPercent);
        /** Mexe no tempo pelo BPM, nao pela porcentagem: cada toque anda um decimo de BPM certinho
            e encosta no decimo seguinte. Com 0,1% - o passo antigo - o BPM andava 0,123 por toque,
            entao a fala pulava (123,2 e logo 123,4) e nao dava para encostar no numero do outro
            deck. Sem grid na faixa, volta ao passo antigo. */
        void nudgeTempoBpm (double deltaBpm);
        void resetTempo();

        // Modo Tom (e o botao KEYLOCK da controladora).
        void shiftKey (int semitones);      // meio tom abaixo (-1) ou acima (+1)
        void setKey (int semitones, bool speak);    // tom direto (Keyboard e Key Shift da FLX4)
        void resetKey();                    // tom original
        void toggleKeyLock();               // trava de tom: mudar o tempo nao muda o tom
        void speakKey();                    // o tom de agora (com a mudanca) e se a trava esta ligada
        /** Desliga o sync: o tempo volta ao original devagar (tempoGlideSeconds). */
        void syncOff();
        static constexpr double tempoGlideSeconds = 4.0;
        bool isTempoGliding() const                 { return glideStartMs >= 0.0; }
        /** Anda a volta do tempo (chamado pelo refresh; publico para os testes). */
        void updateTempoGlide();
        void unload();
        /** Carrega de novo a mesma faixa, calado, na mesma posicao e com o mesmo cue (editor de tags, 0.80:
            o arquivo mudou e o deck nao pode continuar lendo o antigo). So com o deck parado. */
        bool recarregar();
        /** Antes de gravar as tags: solta o arquivo (deck parado com esta faixa), guardando posicao e cue para
            o recarregar. */
        bool soltarParaGravar (const juce::File& f);
        bool temRecarga (const juce::File& f) const     { return recargaArquivo != juce::File() && recargaArquivo == f; }
        void toggleEffect (DeckEffects::Effect);
        void nudgeEq (DeckEffects::Band, int direction);
        bool eqSemEfeito() const;      // stems na fila, no modo Stems (beta6)
        /** EQ todo de volta ao 0 (modo Equalizador, tecla 0). */
        void resetEq();
        /** Desliga todos os efeitos deste deck (modo Efeitos, tecla 0). */
        void effectsOff();
        void backspin();
        /** Freada com rastro de eco (modo Efeitos, 8). */
        void brake();
        /** Fade com filtro em 8 batidas (modo Efeitos, 9): liga, ou cancela se ja estiver correndo. */
        void filterFade (int style = 0);     // 0 = Fade com filtro; 1 a 4 = transicoes do DJUCED (0.81-beta4)

        // Usados pela controladora: mudam sem falar e devolvem o texto para falar depois.
        juce::String setTempoFromController (double percent);
        /** O tempo, direto (Smart Fader): sem a espera do fader da controladora. */
        void setTempoDirect (double percent);
        /** Trava do Sync ligada (este deck acompanha o outro)? */
        bool isSyncLocked() const           { return lockWith != nullptr; }
        /** A fase que o DJ escolheu no jog e que a trava esta guardando (segundos; 0 = em cima da batida). */
        double syncLockOffset() const       { return lockWith != nullptr ? lockOffset : 0.0; }
        /** O que falar ao mudar o tempo: "126 BPM" (ou "Tempo A +0,4%" sem BPM). */
        juce::String tempoSpeech();
        juce::String setEqFromController (DeckEffects::Band band, double value01);
        juce::String setFilterFromController (double value);
        juce::String toggleHeadphoneCue (bool hasHeadphoneOutput);
        void jumpToStart();
        /** 30 segundos antes do fim da faixa (botao End da Hercules RMX 2, 0.80). */
        void jumpToEnd();
        /** Faixa do pitch (SHIFT + Pitch Bend - da Mixtrack Pro FX, 0.80): +-8%, +-16% e +-50%, nessa ordem.
            Devolve o que falar. */
        juce::String cycleTempoRange();
        /** SHIFT + Pitch Bend da RMX 2 (manual do VirtualDJ 8): faixa anterior (-1) ou seguinte (+1). */
        juce::String stepTempoRange (int direction);
        int lastCalledCue = -1;     // ultimo hot cue chamado pelo CUE/LOOP CALL ou pelo PARAM (hotCueStep)
        /** Rewind e Forward da RMX 2 (manual do VirtualDJ 8): anda em batidas (4; com SHIFT, 16). Sem BPM,
            meio segundo por batida (120 BPM). */
        void seekBeats (double beats);
        /** Knob PARAM da RMX 2 no modo Hot Cue: o hot cue marcado anterior (-1) ou seguinte (+1), pela
            posicao na faixa. Tocando, continua tocando de la; parado, so vai (e fala onde). */
        void hotCueStep (int direction);
        /** SHIFT + Cue da RMX 2 (manual do VirtualDJ 8): para no ponto de cue; parado no cue ou num hot cue,
            vai para o proximo hot cue marcado (pelo numero) e, depois do ultimo, volta ao cue. */
        void stopAtCueCycle();
        /** CUE/LOOP CALL da FLX4 (0.81-beta5, memory cues do rekordbox): a memoria anterior (-1) ou seguinte
            (+1) pela posicao. Parada, a musica vai para la e o ponto vira o cue (memoria de loop: o loop fica
            pronto); tocando, pula e segue. Faixa sem memorias: anda pelos hot cues, como antes (decisao do DJ). */
        void memoryStep (int direction);
        int lastCalledMemory = -1;  // ultima memoria chamada pelo CUE/LOOP CALL (indice na ordem da musica)
        /** SHIFT + CUE/LOOP CALL direita da FLX4 (manual, rekordbox): guarda uma memoria (onde a agulha esta;
            com o loop ligado, o loop inteiro). Antes da 0.81-beta5 guardava num hot cue livre. */
        void storeCallPoint();
        /** SHIFT + CUE/LOOP CALL esquerda da FLX4 (manual, rekordbox): apaga a memoria chamada por ultimo
            (sem memoria chamada, o hot cue chamado pelo CALL, como antes). */
        void deleteCalledPoint();
        double tempoRange() const               { return tempoRangePercent; }
        /** Censura (SHIFT + Scratch da Mixtrack Pro FX, 0.80): enquanto segura, a musica toca de tras para
            frente; ao soltar, volta tocando onde estaria se nada tivesse acontecido. */
        void censor (bool down);
        /** Volta ao ponto de cue e ja toca (botao Stutter da Numark). */
        void cuePlay();
        juce::String setTrimFromController (double value01);
        /** Liga ou desliga um efeito sem falar (Beat FX da controladora). */
        void setEffect (DeckEffects::Effect, bool on);

        /** Hot cue (0 a 9): vazio marca, marcado pula para ele. erase = apagar (Shift + pad).
            keyboard = pelo teclado: fala "Marcado 3" / "Apagado 3" e, parado, o hot cue ja toca. */
        void hotCue (int index, bool erase, bool keyboard = false);
        // Loops
        void loopIn();
        void loopOut();
        void reloopExit();
        void reloopAndStop();
        /** dicaAutoloop: no limite cortando, fala "Loop no minimo, OUT desliga" (Mixtrack Pro, Autoloop). */
        void loopResize (double factor, bool dicaAutoloop = false);
        /** Loop pelos pads. Com o Quantize dos loops ligado (e BPM conhecido), o valor e em batidas. */
        void autoLoop (double seconds);
        /** Loop pelo teclado (modo Loop): sempre em batidas; precisa do BPM. A mesma tecla de novo sai do loop. */
        void beatLoop (double beats);
        /** Uma tecla so para o loop manual: o primeiro toque e o Loop In, o segundo o Loop Out. */
        void loopInOut();
        /** Liga de novo o ultimo loop (Reloop), sem desligar se ja estiver ligado. */
        void reloopOnly();
        /** Sai do loop (se houver um ligado). */
        void exitLoop();
        /** Loop Roll (0.81-beta5): pad apertado = um trecho de "beats" batidas repete; ao soltar, a musica
            volta onde estaria sem o roll (como o slip do Serato). Deck parado: nada. Outro pad com um roll
            ligado troca o tamanho; vale o soltar do ultimo pad. Havia um loop antes: ao soltar, volta para ele. */
        void loopRoll (bool down, double beats);
        bool rollAtivo() const                  { return roll.ativo; }
        /** Slip (0.81-beta5, como no Serato): ligado, o scratch no jog, o loop e o hot cue segurado na
            controladora deixam a musica "seguir por baixo"; ao soltar o jog, sair do loop ou soltar o pad, ela
            volta onde estaria. Fala "Slip, On, A". */
        void toggleSlip();
        /** Key Sync (0.81-beta7): muda o tom deste deck (no maximo meio oitava) para combinar com o do outro. */
        void keySync (const DeckEngine& outro);
        bool slipOn() const                     { return slip.ligado; }
        /** Mao no jog (sensor de toque). Com o Slip, soltar volta onde a musica estaria. */
        void scratchTouch (bool down);
        /** Soltou o pad do hot cue na controladora (so conta com o Slip ligado). */
        void hotCueRelease (int index);
        /** Ajuste do loop pelo jog (0.81-beta5, manual da FLX4): com o loop ligado, LOOP IN (borda 0) ou LOOP
            OUT (borda 1) entra no ajuste do inicio ou do fim; o mesmo botao de novo sai e fala a posicao.
            Devolve false sem loop ligado (o botao faz o de sempre). */
        bool loopAdjust (int borda);
        bool loopAdjusting() const              { return ajusteLoop.borda >= 0; }
        /** Baby Scratch (0.81-beta5, pads 7 e 8 do modo FX da Inpulse 300): segurando, o disco vai para a
            frente e volta, no ritmo da batida. noHotCue = false: na posicao atual; ao soltar, volta onde a
            musica estaria (como o Slip). noHotCue = true: pula para o primeiro hot cue marcado (sem hot cue,
            o cue) e, ao soltar, segue dali. Parado, ao soltar continua parado. */
        void babyScratch (bool down, bool noHotCue);
        bool babyScratchAtivo() const           { return baby.ativo; }
        /** Vai e voltas por batida: 2 (o DJ escolheu pelo ouvido, entre as amostras de 1 e de 2, em 18/12). */
        static inline double babyPorBatida = 2.0;
        /** O jog, durante o ajuste: move a borda escolhida (segundos da faixa). */
        void loopAdjustMove (double seconds);

        // BPM e grid
        void speakBpm();
        /** ". Tom Lá menor, 8A" (da tag do arquivo), ou vazio. */
        juce::String keyText() const;
        void clearTaps()                            { tapTimes.clearQuick(); tapPositions.clearQuick(); }
        /** Bata no ritmo (4 vezes ou mais): ajusta o BPM e o grid, e liga o metronomo. */
        void tap();
        /** Dobro (2) ou metade (0,5) do BPM. */
        void scaleBpm (double factor);
        void toggleMetronome (bool hasHeadphoneOutput);
        bool isMetronomeOn() const      { return engine.isMetronomeOn(); }
        /** A janela diz se ha saida de fone (o metronomo pelo botao da tela precisa saber). */
        std::function<bool()> temSaidaDeFone;
        /** Modo Grid: o 1 do compasso passa para a batida anterior (-1) ou para a seguinte (+1). */
        void shiftDownbeat (int beats);
        /** Modo Grid: "a batida 1 e aqui" (o 1 do compasso fica onde a agulha esta). */
        void downbeatHere();
        /** Modo Grid: fala onde a agulha esta ("Compasso 12, batida 3"). */
        void speakGridPosition();
        /** Ajuste fino do grid: as batidas ficam alguns milissegundos mais cedo (-) ou mais tarde (+). */
        void nudgeGrid (double milliseconds);
        /** Esquece o BPM e o grid guardados (inclusive os do tap) e analisa a faixa de novo.
            waitForResult = true: na hora, sem thread (para os testes). */
        void reanalyseBpm (bool waitForResult = false, bool speakStart = true);
        /** A ou L sem BPM: "BPM em analise" ou, se a analise ja falhou, "BPM nao detectado. Use o tap". */
        juce::String textoSemBpm() const;
        juce::File bpmFalhouPara;       // a faixa cuja analise terminou sem BPM
        /** "Doubles": carrega a mesma faixa do outro deck, no mesmo ponto e no mesmo tempo
            (e ja tocando, se o outro estiver tocando). */
        void cloneFrom (const DeckEngine& other, double otherTempoPercent, const juce::String& otherLetter);
        double tempoPercent() const                 { return tempoSlider.getValue(); }

        /** Quanto esta faixa precisa andar (segundos da faixa, entre -meia e +meia batida) para as batidas
            cairem junto com as do outro deck. scale = 2: esta faixa tem o dobro do BPM da outra. */
        double beatPhaseOffset (const DeckEngine& other, double scale = 1.0) const;
        /** O mesmo, com as posicoes dadas (as anotadas juntas pela placa, na trava do Sync). */
        double beatPhaseOffsetAt (double myPos, const DeckEngine& other, double theirPos, double scale = 1.0) const;
        /** Encaixa as batidas deste deck nas do outro (o BPM ja deve estar igual). wantedOffset diferente
            de zero guarda a fase que o DJ escolheu no jog, em vez de botar as batidas exatamente em cima
            das do outro. keepKick: o encaixe e o do Play a partir do cue, e por isso nunca anda para
            frente (nao come o kick do ponto onde o DJ deixou a agulha). */
        void alignBeatsWith (const DeckEngine& other, double scale = 1.0, double wantedOffset = 0.0,
                             bool keepKick = false, double measuredPhase = std::numeric_limits<double>::quiet_NaN());

        /** Ajusta o tempo para o BPM deste deck ficar igual ao do outro. */
        void syncTo (const DeckEngine& other, const juce::String& otherLetter);

        /** O outro deck, so para a opcao "igualar ao deck que esta tocando" do Config. */
        void setOtherDeck (const DeckEngine* other)     { outroDeck = other; }
        /** O painel do outro deck: para o Play deste sair no tempo do outro quando o outro esta travado neste. */
        void setOtherPanel (DeckPanel* other)           { outroPainel = other; }
        /** So para os testes: refaz a decisao do tempo sem precisar carregar o arquivo de novo. */
        void applyTempoOnLoadForTests()                 { applyTempoOnLoad(); }

        /** Pula para frente ou para tras, em segundos (pads de Beat Jump). */
        void jump (double seconds);
        /** Move o loop ligado um tamanho dele para a frente (+1) ou para tras (-1), como no rekordbox (CMD DV-1). */
        void loopMove (int direction);
        /** Carrega uma faixa escolhida na biblioteca (nao carrega se o deck estiver tocando). */
        void loadFromLibrary (const juce::File& file);

        // Usados pelo Auto-CAF
        bool loadFile (const juce::File& file);
        void autoPlay();
        void autoStop();
        bool automixing = false;
        /** Chamado quando o usuario para o deck com Play, Cue ou backspin (o Auto-CAF se desliga). */
        std::function<void()> onDjLoaded;   // o DJ carregou uma faixa (biblioteca, Explorer, copia do outro deck); o Auto-CAF nao
        std::function<void()> onUserStop;   // durante o Auto-CAF, sem avisos de 30 segundos e de fim de faixa
        void announceStatus();
        /** "Restando 3 minutos e 20 segundos" (teclas S e K). */
        void speakRemaining();

        /** Chamado varias vezes por segundo. updateText = false so redesenha a forma de onda. */
        void refresh (bool updateText = true);

        void focusFirstControl()                    { loadButton.grabKeyboardFocus(); }

        /** O mixer informa o texto do volume deste deck, para o status falado. */
        std::function<juce::String()> volumeTextProvider;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        double tempoRangePercent = 8.0;         // faixa do fader de tempo (0.80: 8, 16 ou 50)

        struct Censura : juce::Timer
        {
            DeckPanel& dono;
            explicit Censura (DeckPanel& d) : dono (d) {}
            void timerCallback() override       { dono.censorStep(); }
            double inicio = 0.0, desdeMs = 0.0, ultimoMs = 0.0;
            bool ativa = false;
        } censura { *this };
        void censorStep();

        struct Roll
        {
            bool ativo = false;
            double inicio = 0.0, desdeMs = 0.0, beats = 0.0;
            bool tinhaLoop = false;
            double loopIni = 0.0, loopFim = 0.0;
        } roll;
        /** Onde a musica estaria agora se o roll nao tivesse acontecido. */
        double rollPosicaoReal() const;

        struct Slip
        {
            enum Origem { nada, scratch, loop, hotCue };
            bool ligado = false;
            Origem origem = nada;
            int pad = -1;
            double inicio = 0.0, desdeMs = 0.0;
        } slip;
        void slipComeca (Slip::Origem, int pad = -1);
        /** Pula para onde a musica estaria e esquece a referencia. */
        void slipVolta();
        double slipPosicao() const;
        void slipDepoisDoLoop (bool ativoAntes, const juce::String& acao);

        struct AjusteLoop : juce::Timer
        {
            DeckPanel& dono;
            explicit AjusteLoop (DeckPanel& d) : dono (d) {}
            void timerCallback() override       { dono.loopAdjustApply(); }
            int borda = -1;                     // -1 fora do ajuste, 0 inicio, 1 fim
            double pendente = 0.0;              // giro do jog ainda nao aplicado (le o trecho de 80 em 80 ms)
        } ajusteLoop { *this };
        void loopAdjustApply();

        struct Baby : juce::Timer
        {
            DeckPanel& dono;
            explicit Baby (DeckPanel& d) : dono (d) {}
            void timerCallback() override       { dono.babyStep(); }
            bool ativo = false, noHotCue = false, tocava = false;
            double ancora = 0.0, desdeMs = 0.0, periodo = 0.5, amplitude = 0.2, feito = 0.0;
        } baby { *this };
        void babyStep();

        /** Loop Out ligando: cria o loop de 1 batida e acerta o tempo do fade. false = nao deu (deck parado). */
        bool startLoopOut();
        void finishLoopOut();
        void playStateChanged();
        void updatePlayButton();
        juce::String tempoText();
        void updateEffectButtons();
        void updateEqLabel();

        juce::String letter, name;
        DeckEngine& engine;
        Palette palette;

        juce::Label titleLabel, trackLabel, timeLabel, tempoLabel;
        juce::Label etiquetaStems;      // beta7, so desenho
        CafButton loadButton, playButton, cueButton;

        // Fase 1 do mouse (beta2): fora do Tab e invisiveis para o NVDA quando so repetem o que ele
        // ja fala (BPM e porcentagem).
        juce::Label bpmLabel, tempoValueLabel;
        CafButton syncButton, keyLockButton, tempoZeroButton;
        BotaoSegurar bendUpButton, bendDownButton;
        bool arrastandoFaixa = false;       // uma faixa esta sendo arrastada por cima deste deck
        /** Poe os botoes do mouse em dia com o deck (Sync, trava de tom, BPM, empurroes). */
        void atualizaTelaMouse();
        juce::Slider tempoSlider;
        /** Faz o que o Config manda com o tempo quando uma faixa nova entra: manter o que estava,
            zerar, ou igualar ao deck que esta tocando. Chamado ao carregar e, se o grid ainda nao
            era conhecido, de novo quando a analise termina. */
        void applyTempoOnLoad();

        double audioStart = 0.0;            // onde a musica comeca (0 = nao medido); o "inicio" vai para ca
        const DeckEngine* outroDeck = nullptr;
        bool tempoOnLoadPending = false;    // o grid nao era conhecido ainda: refaz quando chegar

        // Com que posicao e com que grid o GridView foi desenhado, para nao desenhar de novo a cada
        // quadro quando nada mexeu.
        double gridAt = -1.0, gridBpm = -1.0, gridAnchor = -1.0;
        WaveformView waveform;
        GridView gridView;
        juce::Label effectsLabel, eqLabel;
        CafButton effectButtons[DeckEffects::numEffects];
        // Fase 2 da tela (0.75): hot cues 1 a 8 e a fileira dos loops e do avanco de 5 s. So mouse.
        static constexpr int hotCuesNaTela = 8;
        CafButton hotCueButtons[hotCuesNaTela];
        enum BotaoLoop { loop4, loopInOutB, reloopB, loopMetade, loopDobro, loopSair, volta5, avanca5, botoesLoop };
        CafButton loopButtons[botoesLoop];

        // Fase 4 da tela (0.75-beta5): Tap, BPM pela metade e em dobro, metronomo (na linha do EQ),
        // e o "Ajuste" do efeito: Forca e tempo do Eco (no lugar vazio ao lado do Loop Out).
        enum BotaoBpm { bTap, bMetade, bDobro, bMetronomo, botoesBpm };
        CafButton bpmButtons[botoesBpm];
        juce::Slider forcaKnob, ecoKnob;
        juce::Rectangle<int> caixaAjuste;
        float forcaDoEfeito() const;

        std::unique_ptr<juce::FileChooser> chooser;
        bool warnedThirtySeconds = false;
        juce::File recargaArquivo;                 // solto para o editor de tags gravar
        double recargaPosicao = 0.0, recargaCue = 0.0;
        double pendingLoopIn = -1.0;

        /** Registro dos loops (%APPDATA%\\CAF-DJ\\loops.txt): cada Loop In, Loop Out, Reloop e pad de loop,
            com o estado antes e depois e o que foi falado. Para achar problemas que so acontecem as vezes. */
        struct LoopLog
        {
            LoopLog (DeckPanel& p, const juce::String& action);
            ~LoopLog();
            DeckPanel& panel;
            juce::String action, before;
            int spokenBefore;
            bool ativoAntes;
        };
        juce::String loopState() const;
        juce::Array<double> tapTimes, tapPositions;
        int tapFalaVez = 0;     // cada batida adia a fala do BPM do tap (so a ultima fala)
        double gridShiftMs = 0.0;
        double glideFrom = 0.0, glideStartMs = -1.0;
        // Sync com o deck parado: no Play, as batidas sao encaixadas de novo (o outro deck andou nesse meio tempo).
        const DeckEngine* syncArmedWith = nullptr;
        double syncArmedScale = 1.0;

        // Trava do Sync: enquanto ligada, este deck segue o tempo do outro e as batidas sao mantidas
        // juntas com correcoes que ninguem ouve. Solta quando o DJ mexe no tempo, no jog ou troca a faixa.
        const DeckEngine* lockWith = nullptr;
        DeckPanel* outroPainel = nullptr;
        /** Se o outro deck segue este (Sync), solta a trava dele e devolve "soltou o Deck B, que o
            seguia" para o "Faixas carregadas" do Shift+F2; senao, vazio. */
        juce::String soltaQuemMeSegue (const juce::String& motivo);   // o painel do outro deck (Play do deck que manda, teste28)
        double lockScale = 1.0, lockMyPct = 0.0, lockTheirRatio = 1.0, lastLockCheckMs = 0.0;
        double lockOffset = 0.0;            // a fase que o DJ escolheu no jog (segundos desta faixa)
        juce::uint32 lockBlock = 0;         // bloco de audio da ultima anotacao usada
        double lockFixStartMs = -1.0;       // quando comecou a correcao pela velocidade (-1 = em tempo)
        double lockFixMaxPct = 0.0;         // o maior ajuste dessa correcao (para o diagnostico)
        // Alpha3 (decisao do DJ, 25/11): o Play foi dado no deck que manda, com este (o que segue)
        // tocando. Quem se acerta pela velocidade e o deck que manda; este, que pode estar no ar, nao
        // e mexido. A trava deste painel faz a conta e aplica a correcao no outro deck ate encaixar.
        bool lockLeaderFixes = false;
        /** Para a correcao do deck que manda (lockLeaderFixes) e tira o ajuste de velocidade dele. */
        void stopLeaderFix();
        /** O deck que manda acabou de sair (Play, previa do Cue): ele se acerta, este nao e mexido. */
        void beginLeaderFix();

        /** Modelo do Mixxx (teste29): quanto este deck precisa andar (segundos desta faixa, entre -meia
            e +meia batida) para, na posicao myPos, cair no tempo do deck com que tem Sync - seja ele o
            que segue (trava) ou o que manda. NaN: sem Sync com um deck tocando. */
        double inTimeShift (double myPos, bool* manda = nullptr, double* theirPos = nullptr) const;
        /** Play com o deck parado (alpha3): sai sempre na hora, do ponto exato, sem esperar e sem pular.
            Com Sync, o deck que recebeu o Play se acerta pela velocidade; o outro nao e mexido. */
        void startInTime (const char* what);
        /** Pulo com o deck tocando (hot cue, Cue Play, procurar): o ponto de chegada ja cai no tempo. */
        void setPositionInTime (double target, const char* what);
        /** Solta a trava e tira o ajuste de velocidade que ela estava fazendo. */
        /** Solta a trava do Sync. why ("faixa nova neste deck"...) vai para o Shift+F2, se havia trava. */
        void dropSyncLock (const juce::String& why = {});

        // As posicoes dos dois decks para a trava: anotadas pela placa no fim do mesmo bloco, ou, sem
        // anotacao valida (antes do primeiro bloco, logo depois de um pulo), lidas agora pela janela.
        struct BothPositions { double mine = 0.0, theirs = 0.0, clockMs = -1.0; juce::uint32 block = 0; };
        BothPositions readBothPositions (const DeckEngine& other) const;
        double lockJogAtMs = 0.0;           // quando a mao mexeu no jog por ultimo
        bool lockTakeOffset = false;        // assim que a mao sair do jog, a trava adota a fase nova
        bool lockJogLa = false;             // o ultimo jog foi no outro deck (so para o diagnostico)
        juce::File lockMyFile, lockTheirFile;
        juce::uint32 lockMyNudge = 0;
        juce::uint32 lockTheirNudge = 0;    // jog do deck que este segue (teste27: tambem vale como ajuste do DJ)
        double lockMyTravel = 0.0, lockTheirTravel = 0.0;   // soma dos empurroes no comeco do gesto
        void startSyncLock (const DeckEngine& other, double scale);
        void updateSyncLock();
    public:
        /** O outro deck fez Sync com este: a trava deste (com aquele) solta, para nao um seguir o outro em roda. */
        void releaseSyncLockWith (const DeckEngine& other)  { if (lockWith == &other) dropSyncLock ("o outro deck ligou o Sync seguindo este"); }
        void releaseSyncLock()                              { dropSyncLock(); }
    private:
        // Fader de tempo da controladora (soft takeover): depois que o Sync ou o teclado mudam o tempo,
        // o fader so volta a valer quando passa pela posicao do tempo atual (um esbarrao nao desfaz o Sync).
        double faderApplied = std::numeric_limits<double>::quiet_NaN(), faderLast = std::numeric_limits<double>::quiet_NaN();
        bool faderDetached = false, faderHintSpoken = false;
        bool cuePreviewing = false, playDuringPreview = false;
    public:
        /** Atraso da placa de som (o MainComponent atualiza), para o tap cair na batida certa. */
        static double outputLatencySeconds;
    private:
        juce::File pendingLoad;     // faixa sendo preparada para carregar (loadInBackground)
        double loadPedidoEm = -1.0, loadPreparadoEm = -1.0;   // medicao do LOAD (beta6)
        bool playWhenLoaded = false;
        double perguntaTrocaEm = -1.0;  // "Aperte LOAD de novo para trocar" (beta6): quando perguntou
        juce::File perguntaTroca;       // a faixa da pergunta (o duplo toque confirma com ela)
        void paraParaTrocar();
        bool liberaTrocaTocando (const juce::File&);
        bool confirmaPerguntaDeTroca();    // Play apertado com a faixa a caminho: toca quando ela entrar
        bool userStopped = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeckPanel)
    };
}

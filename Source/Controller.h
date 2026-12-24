#pragma once

#include <JuceHeader.h>
#include "ControllerMap.h"
#include <set>

namespace cafdj
{
    /** O que a controladora pode pedir ao CAF-DJ. Quem cria o ControllerHub preenche estas funcoes.
        As que devolvem texto devolvem o que deve ser falado quando o controle parar de se mexer. */
    struct ControllerActions
    {
        std::function<void (int deck)> togglePlay, cue, backspin, toStart, load, brake, filterFade;
        /** O fade com filtro esta em curso (os pads do PAD FX1 ligam e desligam). */
        std::function<bool (int deck)> isFilterFading;
        std::function<juce::String (int deck)> toggleHeadphoneCue;
        std::function<juce::String (int deck, double value01)> setVolume;
        std::function<juce::String (int deck, double percent)> setTempo;
        std::function<juce::String (int deck, int band, double value01)> setEq;
        std::function<juce::String (int deck, double value)> setFilter;
        std::function<juce::String (double value)> setCrossfader, setHeadMix;
        /** Jog: delta = quantos "dentes" girou; secondsPerTick = quanto da faixa cada dente vale no
            vinyl mode (o mesmo que um disco de 33 rpm: uma volta inteira = 1,8 segundo). */
        std::function<void (int deck, int delta, double secondsPerTick)> jog;
        std::function<juce::String (int deck, double value01)> setTrim;

        // Pads
        std::function<void (int deck, int pad, bool erase)> hotCue;
        std::function<void (int deck, double seconds)> beatJump;
        /** Pad do sampler apertado (shifted = com Shift) e solto (para o modo Segurar). */
        std::function<void (int slot, bool shifted)> sampler;
        std::function<void (int slot)> samplerRelease;
        /** Rele a pasta Samples; devolve quantos sons carregou. */
        std::function<int()> reloadSampler;
        /** Sampler: 0 = pagina, 1 = tom, 2 = volume, 3 = tom original. Devolve o texto falado. */
        std::function<juce::String (int what, int direction)> samplerControl;
        /** "Página 2, pad 3" do pad (0 a 7) na pagina atual. */
        std::function<juce::String (int pad)> samplerPadName;

        // Loops
        std::function<void (int deck)> loopIn, loopOut, reloopExit, reloopAndStop;
        std::function<void (int deck, double factor)> loopResize;
        std::function<void (int deck, double seconds)> autoLoop;
        std::function<bool (int deck)> isLoopActive;
        /** Mixtrack Pro no modo Autoloop (0.80-beta3): sair do loop ligado, de qualquer tamanho, e cortar
            pela metade avisando, no minimo, que o OUT desliga. */
        std::function<void (int deck)> exitLoop, autoloopHalf;
        /** Inpulse 500 pelo manual (0.81): botao Quant, chave da curva (Mix/Scratch) e posicao Off do crossfader.
            Devolvem o que falar. */
        std::function<juce::String()> toggleQuantize;
        std::function<juce::String (bool scratch)> crossfaderCurva;
        std::function<juce::String (bool ligado)> crossfaderLigado;
        /** Mixtrack Pro FX (0.81-beta5): algum deck entrou ou saiu do modo Fader Cuts (curva de corte forcada). */
        std::function<void (bool faderCuts)> faderCutsModo;

        // Beat FX (efeito 0 = Filtro, 1 = Eco, 2 = Reverb)
        std::function<void (int deck, int effect, bool on)> setEffect;
        std::function<bool (int deck, int effect)> isEffectOn;
        std::function<void (int deck, int effect, float depth)> setEffectDepth;
        /** A intensidade (Level) de um efeito agora, de 0 a 1 (0.76: o CONTROL 1 da Numark parte dela). */
        std::function<float (int deck, int effect)> getEffectDepth;
        /** PAD FX2 da FLX4 (0.76): os efeitos do PadFx2 (Beatgrid, Pan, Noise, Cut, Crush, Gate,
            Distortion, Pitch). Ligar devolve false se o efeito precisa do BPM e a faixa nao tem. */
        std::function<bool (int deck, int effect, bool on)> setPadFx2;
        std::function<bool (int deck, int effect)> isPadFx2On;
        std::function<void (int deck, int effect, float depth)> setPadFx2Depth;
        /** O valor do knob falado ("1/2 batida", "+3 semitons"); vazio = a porcentagem. */
        std::function<juce::String (int deck, int effect)> padFx2ValueText;
        std::function<juce::String (int deck, int direction)> nudgeEchoTime;

        // Biblioteca (knob BROWSE)
        std::function<juce::String (int delta)> browse;
        std::function<juce::String()> browseEnter, browseUp;

        // BPM
        std::function<void (int deck)> tap, sync, metronome, cueRelease;
        /** Jog com a mao em cima (vinyl mode): scratch. Toque: segura o disco; soltar: a musica segue. */
        std::function<void (int deck, int delta, double secondsPerTick)> scratch;
        std::function<void (int deck, bool down)> scratchTouch;
        std::function<void()> smartFader;
        std::function<void()> record;          // RECORD da AIR+: comeca a gravar ou para e salva
        std::function<void()> autoCaf;         // Assistant da Inpulse 500: Play e Stop do Auto-CAF (Ctrl+F4)
        /** Tempo de volta ao original (0%), por exemplo depois do Sync. */
        std::function<void (int deck)> resetTempo;
        std::function<void (int deck)> keyLock;             // botao KEYLOCK: trava de tom
        std::function<bool (int deck)> isKeyLocked;
        std::function<bool (int deck)> isSlipOn;            // luz do SLIP (0.82-beta5)
        /** Tira a faixa do deck (segurar o Load por meio segundo). Nao tira a que esta tocando. */
        std::function<void (int deck)> unload;
        /** Analisa o BPM da faixa de novo. */
        std::function<void (int deck)> reanalyse;
        /** Analisa de novo o BPM de todos os decks com faixa (Shift + BEAT esquerda da FLX4). */
        std::function<void()> reanalyseAll;
        /** "Doubles" (Load duas vezes seguidas): a faixa do outro deck, no mesmo ponto. */
        std::function<void (int deck)> cloneDeck;
        /** Uma controladora acabou de ser ligada (o CAF-DJ confere se deve usar a placa de som dela). */
        std::function<void()> controllerConnected;
        /** Shift + jog: busca rapida. */
        std::function<void (int deck, int delta)> search;
        /** Posicao da faixa para falar: "1:23,4". */
        std::function<juce::String (int deck)> positionText;
        std::function<void (int deck, double factor)> scaleBpm;
        std::function<void (int deck, double milliseconds)> nudgeGrid;

        // Usados pelas outras controladoras e pelos mapeamentos do usuario
        std::function<void (int deck)> cuePlay;
        std::function<void (int deck, double seconds)> seek;
        std::function<juce::String (int deck)> cycleTempoRange;     // devolve o que falar
        // Hercules RMX 2 pelo manual do VirtualDJ 8 (0.81-beta2)
        std::function<juce::String (int deck, int direction)> stepTempoRange;  // SHIFT + Pitch Bend: faixa anterior ou seguinte
        std::function<void (int deck, double beats)> seekBeats;             // Rewind e Forward: em batidas
        std::function<void (int deck)> stopAtCueCycle;                      // SHIFT + Cue
        std::function<juce::String()> autoCafAdd;                           // SHIFT + Load: devolve o que falar
        std::function<juce::String()> requestAdd, requestShow;              // Jogvision LOAD PREPARE: Pedidos
        std::function<void (int deck, int style)> transition;               // transicoes do DJUCED (0.81-beta4)
        std::function<juce::String (int which)> browsePane;                 // LEFT (0) e RIGHT (1)
        std::function<void (int deck, double beats)> beatLoop;              // Auto Loop em batidas
        std::function<void (int deck, int direction)> hotCueStep;           // hot cue anterior ou seguinte
        std::function<void (int deck)> storeCallPoint;                      // SHIFT + CUE/LOOP CALL direita (FLX4)
        std::function<void (int deck)> deleteCalledPoint;                   // SHIFT + CUE/LOOP CALL esquerda (FLX4)
        std::function<bool (int deck)> isMetronomeOn;                       // SHIFT + MASTER CUE da FLX4
        std::function<double (int deck)> tempoRange;                // faixa do fader de tempo, em % (8 sem o deck)
        std::function<void (int deck)> toEnd, loadPrevious, loadNext;
        std::function<juce::String (int deck)> browseOrLoad;     // devolve o que falar (vazio = carregou)
        std::function<void (int deck, bool down)> censor;
        std::function<void (int deck, bool down, double beats)> loopRoll;   // 0.81-beta5
        std::function<void (int deck)> toggleSlip;                          // 0.81-beta5
        std::function<void (int deck)> keySync;                             // 0.81-beta7
        std::function<void (int deck)> ordenarBiblioteca;                   // 0.82: SHIFT + LOAD das Pioneer
        std::function<void (int deck, bool down, bool noHotCue)> babyScratch;   // 0.81-beta5
        std::function<void (int deck, int dir)> memoryStep;                 // 0.81-beta5: CUE/LOOP CALL (memory cues)
        /** Ajuste do loop pelo jog (0.81-beta5, FLX4): borda 0 = inicio (LOOP IN), 1 = fim (LOOP OUT).
            Devolve false sem loop ligado. */
        std::function<bool (int deck, int borda)> loopAdjust;
        std::function<void (int deck, int pad)> hotCueRelease;              // 0.81-beta5: soltou o pad (Slip)
        std::function<void (int deck, double percent)> bend;
        /** Botoes de pitch bend segurados (0.75-beta5): dir +1 acelera, -1 freia, 0 soltou. Enquanto
            seguros, o andamento fica empurrado, como os botoes Empurrar/Frear da tela. */
        std::function<void (int deck, int dir)> bendHold;
        std::function<juce::String (double value01)> setMasterVolume, setPhonesVolume;

        std::function<bool (int deck)> isPlaying, isLoaded, isHeadphoneCue;
        std::function<bool (int deck, int pad)> hasHotCue;
        // Keyboard e Key Shift da FLX4 (0.77-beta1): tom da faixa em semitons, sem mudar o andamento
        // (o mesmo do modo Tom do teclado). speak = fala "Tom A, +2" (Key Shift); o Keyboard fica quieto.
        std::function<void (int deck, int semitones, bool speak)> setKey;
        std::function<void (int deck, int direction)> shiftKey;
        std::function<void (int deck, int direction)> loopMove;   // move o loop ligado um tamanho dele (CMD DV-1)   // um semitom para cima (+1) ou para baixo (-1), falado
        std::function<bool (int slot)> hasSample;
    };

    /** Liga a controladora ao CAF-DJ.
        Por enquanto: Pioneer DDJ-FLX4 (codigos MIDI vindos do mapeamento do Mixxx, licenca GPL).
        - Procura a controladora a cada 2 segundos (pode ligar e desligar o cabo a vontade).
        - Manda o sinal de "estou aqui" a cada 200 ms, que a FLX4 exige, e que tambem faz ela
          informar a posicao de todos os faders e knobs ao conectar.
        - Fala o que foi mexido so quando o controle para (sem metralhadora de falas).
        - Acende as luzes de Play, Cue e pre-escuta (fone) de cada deck. */
    class ControllerHub : private juce::MidiInputCallback,
                          private juce::Timer,
                          private juce::AsyncUpdater
    {
    public:
        /** Uma luz da mesa. what: 0 tocando, 1 carregado e parado (Cue), 2 fone, 3 hot cue (param = pad),
            4 loop ligado, 5 modo apagar, 6 EQ cortado (param = banda), 7 vinyl, 8 trava de tom, 9 slip,
            10 hot cue so no modo CUE dos pads da Pro FX, 11 botao do modo dos pads da Pro FX (param = modo).
            offValue: algumas mesas (Numark Pro FX e Platinum FX) deixam o botao "apagado" com a luz fraca (1). */
        struct Light { int status, data1, onValue; int what, deck, param; int offValue = 0; };

        /** As luzes de cada mesa (0.82-beta5, luzes das mesas com voluntario). Vazio: a mesa nao tem luzes no
            CAF-DJ. A FLX4, a DDJ-400 e a FLX2 tem as delas em updateLights. */
        static std::vector<Light> luzesDaMesa (const juce::String& model);

        /** silentStart = true: se a controladora ja estiver ligada ao abrir, nao fala nada
            (quem criou o ControllerHub inclui o aviso na saudacao). */
        explicit ControllerHub (ControllerActions actions, bool silentStart = true);
        ~ControllerHub() override;

        /** Nome das controladoras conectadas ("DDJ-FLX4", "Numark Mixtrack Pro e DDJ-FLX4"), ou vazio. */
        juce::String connectedName() const;

        /** Todas as entradas MIDI que o Windows mostra (para o Mappers). */
        static juce::StringArray availableDevices();

        /** Mappers: o proximo controle mexido nesta entrada MIDI vai para a funcao, em vez de agir.
            Valor: status (0x90 nota ou 0xB0 controle, com o canal), numero e valor. */
        void startLearning (const juce::String& deviceName, std::function<void (int status, int data1, int value)> callback);
        void stopLearning();
        /** Rele os mapeamentos do usuario (depois de mudar no Mappers). */
        void reloadUserMaps();
        /** Fecha e abre de novo as controladoras (depois de fechar o loopMIDI, por exemplo). */
        void reconnectOthers();

        // So para os testes automaticos (Tests/): uma mensagem como se viesse da controladora com este nome,
        // e as falas pendentes ditas na hora.
        void simulateMessage (const juce::String& deviceName, const juce::MidiMessage&);
        void flushSpeechForTests();
        /** Testes: o que o timer faz (botoes segurados, Load esperando o segundo toque). */
        void tickForTests() { timerCallback(); }
        /** Trata na hora as mensagens que chegaram (sem esperar o timer de 10 ms): pads mais rapidos. */
        void processQueue();
        void handleAsyncUpdate() override     { processQueue(); }
        /** Carrega a faixa dos toques simples no Load que ja esperaram o segundo toque (o timer chama;
            os testes tambem). */
        void runPendingLoads();
        /** SYNC segurado por 1 segundo nas Pioneer (FLX4, DDJ-400, FLX2): o tempo volta a 0%, como no VirtualDJ. */
        void runSyncHold();
        static constexpr double syncHoldMs = 1000.0;

        static constexpr double doubleTapMs = 450.0;
        /** Quantos controles das controladoras conectadas estao com mapeamento do usuario. */
        int userMappingCount() const;
        /** Os controles com mapeamento do usuario: "Smart Fader (nota, canal 7, 0x1E)". */
        juce::StringArray userMappingNames() const;
        /** Para o diagnostico (Shift+F2): o que cada entrada MIDI mandou e se o CAF-DJ reconheceu. */
        juce::String midiReport() const;

        /** O ControllerHub em uso (para a tela Config mostrar o estado). */
        static ControllerHub* current();

    private:
        void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
        void timerCallback() override;

        void scanDevices();

        /** Estado de uma controladora tratada pelos mapas (Numark, Hercules, mapeamento do usuario). */
        struct DeviceState
        {
            std::map<int, int> msb;
            double trim[2] = { 0.5, 0.5 }, depth[2] = { 1.0, 1.0 };
            int focusDeck = 0;                         // deck escolhido nos botoes A e B (CMD DV-1)
            double filterPos[2] = { 0.5, 0.5 };        // filtro em knob sem fim (CMD DV-1): 0,5 = desligado
            int fxChosen[2] = { 2, 2 };                // posicao do knob de efeitos (Mixtrack Pro): 0 a 8 = teclas 1 a 9; 2 = Eco
            bool deleteMode[2] = { false, false };
            bool headMixNoMaster = false;              // MASTER CUE da DDJ-SB3 (0.76): alterna Pre e Master
            int leverFx = 1;                           // DJM-S7: efeito escolhido para as alavancas (1 = Eco; -10 backspin, -11 freada)
            int leverOn[2] = { -1, -1 };               // DJM-S7: efeito que a alavanca de cada canal ligou
            int filterFx = -1;                         // Inpulse 500: efeito no knob Filter (FX1-FX4); -1 = filtro
            bool airOn = false;                        // Hercules AIR+: sensor de proximidade ligado pelo MAGIC
            bool airDeck[2] = { false, false };        // Jogvision: AIR FX de cada deck (filtro pela mao)
            bool multiFx[2] = { false, false };        // Jogvision: MULTI FX (o knob mexe nos 3 efeitos)
            int echoKnob[2] = { -1, -1 };               // Inpulse 300: posicao do knob FX (6 tempos do eco)
            bool faderCuts = false;                    // algum deck da Pro FX no modo Fader Cuts (0.81-beta5)
            int proFxModo[2] = { 1, 1 };               // Mixtrack Pro FX: modo dos pads (1 Cue, 2 Auto Loop, 3 Fader Cuts, 4 Sampler)
            bool autoloopMode[2] = { false, false };   // Mixtrack Pro: botoes de loop no modo Autoloop (MODE)
            bool killed[2][3] = {};
            double eqBefore[2][3] = { { 0.5, 0.5, 0.5 }, { 0.5, 0.5, 0.5 } };
            double loadDownAt[2] = { -1.0, -1.0 };     // quando o Load foi apertado (segurar = tirar a faixa)
            double lastLoadAt[2] = { -1.0, -1.0 };     // ultimo Load rapido (dois seguidos = copiar o outro deck)
            double pendingLoadAt[2] = { -1.0, -1.0 };  // toque simples esperando para ver se vem o segundo
            double syncDownAt[2] = { -1.0, -1.0 };     // FLX4/DDJ-400/FLX2: SYNC apertado (segurado = tempo a 0%, 0.82)
            double lastVolume[2] = { -1.0, -1.0 };     // fader start: onde o fader de volume estava (-1 = ainda nao sabe)
            double jogSecondsPerTick = 0.01;           // quanto da faixa cada dente do jog anda (vinyl mode)
            bool jogTouchSeen[2] = { false, false };   // o jog desta controladora sente a mao (RMX 2)
            bool jogTouched[2] = { false, false };     // mao em cima do jog agora
            double avisoQuatroDecks = -1.0e12;          // ultimo aviso "4 decks ainda nao" (um a cada 5 s)
            std::map<int, double> lastLogged;          // acao -> ultima vez anotada (faders nao enchem o registro)

            // Hercules RMX 2 (manual do VirtualDJ 8, 0.81-beta2)
            bool shiftDown[2] = { false, false };       // SHIFT de cada deck segurado
            bool modePressed[2] = { false, false };     // MODE apertado: falar o modo no proximo pad ou PARAM
            bool modeHeld[2] = { false, false };        // MODE da Jogvision segurado (MODE + pad escolhe o modo)
            std::set<int> shiftedPress;                 // controles apertados com o SHIFT (o soltar vai para o mesmo lado)
            int fxSlot[2][4] = { { 0, 1, 2, 4 }, { 0, 1, 2, 4 } };  // efeito de cada pad no modo Effects (Filtro, Eco, Reverb, Flanger)
            int lastFxSlot[2] = { -1, -1 };             // ultimo pad de efeito ligado (o knob PARAM mexe nele)
            double loopBeats[2] = { 4.0, 4.0 };         // tamanho do Auto Loop escolhido no knob PARAM
            struct Held { int key = -1; MapEntry entry; int status = 0, data1 = 0; double nextAt = 0.0, every = 0.0; };
            Held held;                                  // botao que repete enquanto segurado
            std::map<int, int> padPressure;             // SHIFT + pad de efeito da RMX 2: manda a forca sem parar

            // Knobs sem fim (Eco, nivel do efeito, Gain): um "tremido" de um passo para frente e outro para tras,
            // sem ninguem mexer, nao conta. So vale o giro de verdade (2 passos no mesmo sentido).
            struct Wiggle { int sum = 0; double at = 0.0; };
            std::map<int, Wiggle> wiggle;

            // Faders e knobs comuns (7 bits): o potenciometro "treme" um passo para cima e para baixo
            // sem ninguem mexer. Uma volta de um passo so, no sentido contrario do ultimo movimento, nao conta.
            struct Pot { int value = -1, dir = 0; };
            std::map<int, Pot> pots;
        };


        struct OtherDevice
        {
            juce::String name, model;
            std::unique_ptr<juce::MidiInput> input;
            std::unique_ptr<juce::MidiOutput> output;
            std::vector<MapEntry> map;      // mapeamento do usuario primeiro, depois o mapa pronto
            std::vector<Light> lights;
            std::map<int, int> lastLight;
            DeviceState state;
            bool simulated = false;         // criada pelos testes, sem cabo
            double openedAt = 0.0;
            bool reopened = false;          // ja recebeu mensagem: nao precisa mais reabrir
            int reopenCount = 0;            // quantas vezes foi reaberta por estar muda
        };

        /** Depois do boot, o Windows as vezes entrega uma entrada MIDI "muda" (so volta religando o cabo).
            Uma controladora que ficou 5 s sem mandar nada e reaberta uma vez, em silencio. */
        void reopenSilentInputs();

        void process (OtherDevice* other, juce::MidiInput* source, const juce::MidiMessage&);

        /** Load apertado e solto: rapido carrega, segurado por meio segundo tira a faixa do deck. */
        void loadButton (int deck, bool pressed, DeviceState&);
        /** Botoes que repetem enquanto segurados (setas e Rewind/Forward da RMX 2). */
        void runHeld (DeviceState&);
        bool repeating = false;
        /** Fader start (opcao da Controladora): subir o fader do zero da Play; descer ate o zero volta ao cue. */
        void volumeMoved (int deck, double value01, bool quiet, DeviceState&);

        void openOther (const juce::MidiDeviceInfo&);
        void closeOther (OtherDevice&, bool speak);
        std::vector<MapEntry> buildMap (const juce::String& deviceName);
        const MapEntry* findEntry (const std::vector<MapEntry>&, int status, int data1) const;
        void runEntry (const MapEntry&, int value, DeviceState&, int status, int data1);
        void updateOtherLights (OtherDevice&, bool force);
        bool lightState (int what, int deck, int param, const DeviceState&) const;

        std::vector<std::unique_ptr<OtherDevice>> others;
        std::vector<MapEntry> flx4UserMap;
        DeviceState flx4State;

        struct MidiStats { int received = 0, recognised = 0, lastStatus = 0, lastData1 = 0, lastValue = 0, reopened = 0; bool sourceUnknown = false; };
        std::map<juce::String, MidiStats> midiStats;
        // Mensagens impossiveis (byte de dado acima de 127: o USB embaralhou os bytes). Numark do DJ, 09/12:
        // 40 mensagens assim, nenhum botao respondia. Varias seguidas = aviso falado, uma vez a cada 30 s.
        struct Garbage { int count = 0; bool byteInvalido = false; double windowStart = 0.0, lastWarn = -1.0e12; };
        static bool canalNoMapa (const std::vector<MapEntry>& map, int channel);
        std::map<juce::String, Garbage> garbage;

        // Pads do sampler: quanto o toque esperou a janela para virar som (Shift+F2).
        double messageArrivedMs = 0.0;
        int padHits = 0;
        double padWaitSumMs = 0.0, padWaitMaxMs = 0.0;
        void notePadHit();

        std::map<juce::String, bool> userMapCache;
        std::map<juce::String, double> failedOpen;

        juce::String learnDevice;
        std::function<void (int, int, int)> learnCallback;
        void disconnect (bool speak);
        void handle (juce::MidiInput* source, const juce::MidiMessage&);
        void handleFlx4 (const juce::MidiMessage&);
        void say (const juce::String& key, const juce::String& text);
        /** Como say, mas fala mesmo com "Falar o valor dos faders e knobs" desligado. */
        void sayAlways (const juce::String& key, const juce::String& text);
        void sayTempo (const juce::String& key, const juce::String& text);
        std::set<juce::String> alwaysSpeak, tempoSpeech;
        void flushSpeech();
        void updateLights (bool force);
        void handlePad (int deck, int note, bool shifted);
        void handlePadMode (int deck, int note);
        void handleBeatFx (int status, int note, int value);
        /** Decks que o Beat FX alcanca, conforme a chave CH SELECT. */
        juce::Array<int> beatFxDecks() const;
        juce::String beatFxTarget() const;
        void sendKeepAlive();
        void send (int status, int data1, int data2);

        /** Valores de 14 bits (MSB + LSB), como os faders da FLX4 mandam. */
        int combine14 (int status, int cc, int value, bool isLsb);

        ControllerActions act;

        std::unique_ptr<juce::MidiInput> input;
        std::unique_ptr<juce::MidiOutput> output;
        juce::String connectedDevice;

        juce::CriticalSection queueLock;
        std::vector<std::pair<juce::MidiInput*, juce::MidiMessage>> queue;

        std::map<int, int> msbValues;               // (status << 8 | cc) -> ultimo MSB
        bool shift[2] = { false, false };

        struct Pending { juce::String text; double changedAt = 0.0; };
        std::map<juce::String, Pending> pendingSpeech;
        double quietUntil = 0.0;                    // sem falas logo ao conectar (a mesa manda tudo de uma vez)

        int ticks = 0;
        bool silentConnect = false;
        int lastLights[6] = { -1, -1, -1, -1, -1, -1 };
        int lastPadLights[2][32];                   // 0-7 hot cue, 8-15 sampler, 16-23 PAD FX1, 24-31 PAD FX2
        int lastFxLight = -1;
        int lastLoopLight[2] = { -1, -1 };

        // Beat FX
        int fxSelected = 1;                         // comeca no Eco
        bool fxCh1 = false, fxCh2 = false;          // nenhum dos dois = Master (os dois decks)
        bool samplerLoaded = false;
        int padMode[2] = { -1, -1 };                // ultimo botao de modo apertado em cada deck
        double flx4JumpScale[2] = { 1.0, 1.0 };     // Beat Jump da FLX4: SHIFT + pad 7 e 8 dividem e dobram as batidas
        int keyboardCue[2] = { -1, -1 };            // Keyboard: hot cue escolhido (-1 = escolher no proximo pad)
        int keyboardBase[2] = { 0, 0 };             // Keyboard: semitons do pad 5 (o "zero" da tabela)
        int keyShiftBase[2] = { 0, 0 };             // Key Shift: o mesmo, separado
        void handleKeyPad (int deck, int pad, bool shifted, bool keyboard, bool tonePlay = false);

        // PAD FX1: oito efeitos por deck, o mesmo pad liga e desliga.
        void handleFxPad (int deck, int pad);
        void handleFx2Pad (int deck, int pad);
        void handlePadRelease (int deck, int note);
        /** O knob LEVEL/DEPTH mexe no ultimo efeito ligado: pelo pad (deck e efeito) ou pelo Beat FX
            (knobDeck = -1: o efeito escolhido no SELECT, nos decks da chave CH SELECT). */
        int knobDeck = -1, knobFx = -1;
        bool knobFx2 = false;                       // o knob e de um efeito do PAD FX2 (knobFx = numero no PadFx2)
        bool flx4HeadMaster = false;                // MASTER CUE da FLX4: o Mix do fone esta no Master
        /** Pad que parou o deck (Loop Out, freada, fade com filtro, backspin): o proximo toque nele
            toca de novo. sawStopped: o deck ja parou depois do toque (antes disso, o efeito ainda
            esta acontecendo). */
        struct PadStop { int pad = -1; bool sawStopped = false; };
        PadStop padStop[2];

        /** Hora do relogio do Windows no ultimo tique: um salto grande quer dizer que o computador
            dormiu ou hibernou (bateria no fim, tampa fechada). Ao acordar, a porta MIDI aberta antes
            continua na lista do Windows mas nao entrega mais nada: tem que fechar e abrir de novo. */
        juce::int64 lastTickWallMs = 0;
        void reconnectAfterSleep();

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ControllerHub)
    };
}

#pragma once

#include <JuceHeader.h>
#include <vector>

namespace cafdj
{
    /** O que um botao, fader ou knob de qualquer controladora pode fazer no CAF-DJ.
        Usado pelos mapas prontos (Numark Mixtrack Pro, Hercules DJ Console RMX 2)
        e pelos mapeamentos feitos pelo proprio usuario (Config, secao Mappers). */
    enum class Act
    {
        // Botoes de deck
        play, cue, cuePlay, toStart, backspin, load, pfl, brake, filterFade,
        hotCue, hotCueClear, hotCueDeleteMode,
        loopIn, loopOut, reloop, loopHalf, loopDouble, autoLoop,
        effect, eqKill, seekBack, seekForward, bendDown, bendUp,
        // Faders e knobs de deck
        volume, tempo, eq, filter, trim, effectDepth, echoTime, jog,
        // Gerais
        crossfader, headMix, masterVolume, phonesVolume,
        browse, browseEnter, browseUp, sample, effectsOff,
        samplerPage, samplerPitch, samplerVolume,       // param: direcao (-1 ou +1; tom 0 = original)
        tap, sync, metronome, bpmHalf, bpmDouble, gridNudge, smartFader, tempoReset, unload, reanalyse, cloneDeck,
        vinylMode,      // liga e desliga o vinyl mode (botao Scratch da Numark)
        keyLock,        // trava de tom do deck (botao KEYLOCK da Numark)   // gridNudge: param -1 (mais cedo) ou +1 (mais tarde)
        jogTouch,       // sensor de toque do jog (RMX 2): mao em cima = scratch; sem a mao, o jog empurra de leve
        effectSelect,   // knob sem fim que escolhe o efeito do deck (Mixtrack Pro, beta3); o FX liga o escolhido
        effectPick,     // botao que escolhe o efeito das alavancas (DJM-S7): param = efeito, ou -10 backspin, -11 freada
        effectLever,    // alavanca de efeito do canal (DJM-S7): ligada = o efeito escolhido toca; de volta = desliga
        filterFxPick,   // botoes FX1-FX4 da Inpulse 500: o knob Filter de cada deck passa a ser o efeito (param); de novo = filtro
        record,         // botao RECORD da Hercules AIR+: grava o Master (como o botao Gravar da tela)
        padMode,        // botao de modo dos pads da Inpulse 500 (param = modo 1 a 8): o NVDA fala o modo
        tonePlayPad,    // pad no modo TonePlay da Inpulse 500 (param = pad): como o Keyboard da FLX4
        tonePlayShift,  // SHIFT + pad no modo TonePlay (param = pad)
        sampleStop,     // SHIFT + pad no modo Sampler (param = pad): para o som (manual da Inpulse 500)
        flxPad,         // pad da FLX10 e da DDJ-1000 (param = nota; amount 1 = com SHIFT): o mesmo motor de pads da FLX4
        flxPadMode,     // botao de modo dos pads da FLX10 e da DDJ-1000 (param = nota, a mesma da FLX4)
        autoCaf,        // botao Assistant da Inpulse 500: Play e Stop do Auto-CAF (como o Ctrl+F4; no Serato, o Automix)
        deckFocus,      // botoes A e B da Behringer CMD DV-1: escolhe o deck dos controles marcados com focusDeck
        loopMove,       // knob sem fim que move o loop ligado um tamanho dele (CMD DV-1, como no rekordbox)
        keyNudge,       // knob sem fim do tom (CMD DV-1): um semitom por clique, sem mudar o andamento
        samplerStopAll, // para todos os sons do sampler (CMD DV-1)
        samplerPhones,  // sampler so no fone / no Master e no fone (CMD DV-1; o Alt+9 do modo Sampler)
        samplerGroupVolume, // volume do grupo do ultimo som tocado pela controladora; param = direcao (CMD DV-1)
        airSensor,
        multiFx,        // Jogvision (0.81-beta3): MULTI FX, o knob de efeitos mexe nos 3 efeitos
        proFxPadMode,   // botoes Cue, Auto Loop, Fader Cuts e Sampler da Mixtrack Pro FX (param = modo 1 a 4)
        proFxPad,       // pad da Mixtrack Pro FX (param = 0 a 7; amount 1 = com SHIFT): faz o que o modo escolhido manda
        loopMode,       // botao MODE da Mixtrack Pro: alterna os botoes de loop entre Manual e Autoloop (manual)
        loopButton,     // IN, OUT e RELOOP da Mixtrack Pro (param 0, 1, 2): o que o modo do MODE manda
        tempoRange,     // faixa do pitch: +-8%, +-16%, +-50% (SHIFT + Pitch Bend - da Mixtrack Pro FX)
        toEnd,          // 30 s antes do fim da faixa (End da Hercules RMX 2)
        loadPrevious,   // faixa de cima na lista da Biblioteca, no deck parado (pad Faixa anterior da Pro FX)
        slip,           // 0.81-beta5: liga e desliga o Slip do deck
        keySync,        // 0.81-beta7: Key Sync, o tom do deck igual ao do outro (SHIFT + Sync da Inpulse 500)
        babyScratch,    // 0.81-beta5: segurando, scratch de vai e volta (param 0 = aqui, 1 = no primeiro hot cue)
        loopRoll,       // 0.81-beta5: segurando, Loop Roll de "amount" batidas; soltou, volta onde a musica estaria
        censor,         // segurando: a musica de tras para frente; soltou, volta onde estaria (SHIFT + Scratch da Pro FX)
        loadNext,       // faixa de baixo na lista da Biblioteca, no deck parado (TRACK SEARCH >>| do CDJ-350)
        browseOrLoad,   // SELECT apertado do CDJ-350: na pasta, entra; na faixa, carrega no deck deste CDJ
        speakTime,      // TIME MODE do CDJ-350: o NVDA fala o tempo da faixa      // botao MAGIC da Hercules AIR+: liga e desliga o sensor de proximidade (effectDepth param -3)
        quantize,           // botao Quant da Inpulse 500 (manual): liga e desliga o Quantize dos loops
        crossfaderCurve,    // chave da curva da Inpulse 500 (manual): valor 0 = Mix (Suave), 127 = Scratch (Corte)
        crossfaderOnOff,    // chave da Inpulse 500 na posicao Off (manual, lista MIDI 0x90 0x18): crossfader desligado
        jogBeatJump,        // SHIFT + jog da Inpulse 500 (manual): beatjump, andar bem rapido pela musica
        // Hercules RMX 2 pelo manual do VirtualDJ 8 (0.81-beta2):
        shift,          // botao SHIFT do deck: segurado, Play, Cue, Sync, Load e as setas fazem a outra funcao
        seekBeats,      // Rewind e Forward: anda amount batidas (4; com SHIFT, a mesa manda outro codigo: 16)
        stopAtCue,      // SHIFT + Cue: para no ponto de cue; parado num ponto, vai ao proximo hot cue marcado
        autoCafAdd,     // SHIFT + Load: a faixa escolhida na Biblioteca entra na lista do Auto-CAF
        requestAdd,     // LOAD PREPARE da Jogvision (0.81-beta3): a faixa escolhida vai para Pedidos
        transition,     // 0.81-beta4: transicao automatica do DJUCED (param = DeckEffects::Transition)
        padFxToggle,    // 0.81-beta4: liga e desliga um efeito do PadFx2 (param = PadFx2::Effect), ex. Phonevox
        requestShow,    // SHIFT + LOAD PREPARE da Jogvision: a Biblioteca mostra os Pedidos
        browsePane,     // LEFT (param 0): painel de pastas, e nele abre e fecha; RIGHT (param 1): painel de faixas
        fxSlot,         // pad no modo Effects (param = 0 a 3): liga e desliga o efeito daquele pad
        fxSlotNext,     // SHIFT + pad no modo Effects (param = 0 a 3): troca o efeito daquele pad pelo seguinte
        loopOutExit,    // pad 2 no modo Loops: Loop Out; com o loop ligado, sai dele
        sizedLoop,      // pad 3 no modo Loops: Auto Loop do tamanho escolhido no knob PARAM
        loopSize,       // knob PARAM no modo Loops: tamanho do Auto Loop (com o loop ligado, muda o loop tambem)
        hotCueStep,     // knob PARAM no modo Hot Cue: hot cue marcado anterior ou seguinte
        modeHold,       // MODE da Jogvision (0.81-beta3): segurado + pad 1 a 4 escolhe o modo; o CAF-DJ fala o modo
        modeButton,     // botao MODE: a mesa troca o modo dos pads sozinha e nao conta qual; o CAF-DJ fala o modo
                        // no primeiro pad ou PARAM usado depois (escolha do DJ, 13/12)
        notAvailable
    };

    /** MapEntry::deck com este valor: o deck escolhido na propria controladora (Act::deckFocus; CMD DV-1). */
    constexpr int focusDeck = 9;

    /** Como o controle manda o valor. */
    enum class Style
    {
        button,         // aperta (nota ou CC com valor > 0)
        absolute,       // fader ou knob comum, 0 a 127
        absoluteInvert, // ao contrario (127 = esquerda)
        msb14,          // fader de 14 bits: parte alta neste codigo...
        lsb14,          // ...e parte baixa em outro
        relative,       // knob sem fim ou jog: 1 a 63 para um lado, 65 a 127 para o outro
        relative64      // jog da Pioneer (DDJ-SB3): 64 parado, 65 = um passo para frente, 63 = para tras
    };

    struct MapEntry
    {
        int status = 0;         // 0x90 (nota) ou 0xB0 (CC) com o canal MIDI; notas 0x80 contam como 0x90
        int data1 = 0;
        Act act = Act::notAvailable;
        int deck = 0;           // 0 = A, 1 = B
        int param = 0;          // numero do hot cue, banda do EQ, efeito, sample...
        Style style = Style::button;
        double amount = 0.0;    // tamanho do loop automatico, por exemplo; no lsb14, a distancia ate a parte
                                // alta (1 na RMX 2; 32 na Inpulse 500 e na Mixtrack Pro FX, o padrao MIDI)
        bool user = false;      // ensinado pelo usuario (Mappers)
        // Mesas que mandam o SHIFT como um botao comum (RMX 2): o que o controle faz com o SHIFT segurado.
        Act shiftAct = Act::notAvailable;
        int shiftParam = 0;
        bool repeat = false;    // segurado, repete (setas e Rewind e Forward da RMX 2, como no VirtualDJ)
        int padMode = -1;       // RMX 2: de que modo dos pads e este pad ou PARAM (0 Effects, 1 Samples, 2 HotCues, 3 Loops)
        // Segurado meio segundo, faz outra coisa (Loop In da Inpulse 300: loop automatico de 4 batidas).
        Act holdAct = Act::notAvailable;
        double holdAmount = 0.0;
    };

    /** Uma acao que o usuario pode ensinar no Mappers. */
    struct ActionInfo
    {
        juce::String id;        // nome fixo, usado no arquivo (ex.: "play_A")
        juce::String label;     // o que o NVDA fala (ex.: "Play A")
        Act act;
        int deck;
        int param;
        bool continuous;        // fader/knob (true) ou botao (false)
        bool relative;          // knob sem fim / jog
        double amount = 0.0;
    };

    namespace ControllerMap
    {
        /** Todas as acoes que podem ser ensinadas, na ordem da lista do Mappers. */
        const std::vector<ActionInfo>& actions();
        const ActionInfo* findAction (const juce::String& id);
        /** Nome falado de uma acao ("Sync A"), para o diagnostico dizer o que veio da controladora. */
        juce::String labelFor (Act act, int deck, int param = 0);

        /** Mapa pronto para uma controladora conhecida (vazio se nao houver). */
        std::vector<MapEntry> builtIn (const juce::String& deviceName);
        /** Um modelo da lista "Mapa da controladora" (guia Controladora, 0.76-beta2). */
        struct ModelInfo { juce::String id, label; bool experimental; };
        /** Todos os modelos com mapa pronto (feitos a mao e vindos do Mixxx), em ordem alfabetica. */
        std::vector<ModelInfo> allModels();
        bool isExperimental (const juce::String& model);
        /** O modelo reconhecido pelo nome que o Windows da a mesa (sem olhar a escolha do Config). */
        juce::String autoModel (const juce::String& deviceName);
        /** Nome amigavel se for uma controladora conhecida, ou vazio. */
        juce::String knownModel (const juce::String& deviceName);

        /** Pioneer DDJ-FLX4 ou a irma mais velha, DDJ-400: mesmos codigos MIDI (o mapa da FLX4 no
            Mixxx nasceu do mapa da DDJ-400), entao as duas usam o mapa proprio da FLX4. */
        bool isFlx4Family (const juce::String& deviceName);

        /** Mapeamentos do usuario, guardados em %APPDATA%\CAF-DJ\mapeamentos.xml. */
        struct UserEntry { int status; int data1; juce::String actionId; };
        std::vector<UserEntry> userMap (const juce::String& deviceName);
        /** O nome da mesa sem o numero que o Windows poe na frente ("2- DDJ-FLX4" -> "DDJ-FLX4"). */
        juce::String baseDeviceName (const juce::String& name);
        void setUserMap (const juce::String& deviceName, const std::vector<UserEntry>&);
        bool hasUserMap (const juce::String& deviceName);

        // Exportar e Importar Mapper (0.81-beta3, pedido do DJ de 15/12): os botoes ensinados de uma
        // controladora num arquivo .xml, para guardar e trazer de volta, ou passar a quem tem a mesma mesa.
        /** Nome da mesa gravado no arquivo e conferido ao importar (o modelo conhecido, ou o nome sem numero). */
        juce::String mapperModel (const juce::String& deviceName);
        /** Grava os botoes ensinados. Devolve quantos gravou (0 = nada ensinado, nada gravado; -1 = erro). */
        int exportUserMap (const juce::String& deviceName, const juce::File& file);
        enum class ImportResult { ok, unreadable, otherController, empty };
        /** Le o arquivo e SUBSTITUI os botoes ensinados desta controladora (decisao do DJ). Arquivo de outra
            mesa e recusado. Funcoes que esta versao nao conhece sao puladas. */
        ImportResult importUserMap (const juce::String& deviceName, const juce::File& file, int& imported,
                                    juce::String& fileModel);

        /** Transforma um mapeamento do usuario em entrada pronta para usar. */
        bool toEntry (const UserEntry&, MapEntry& out);

        /** Aprender de um botao no Mappers (0.81-beta5): a nota apertada espera. Se outro botao chega com
            ela segurada, ela era um SHIFT e vale o outro; se ela e solta sozinha, vale ela. CC de botao
            (valor 127) vale na hora. recebe() devolve (status << 8) | data1 do aprendido, ou -1.
            Soltar de nota chega como nota com valor 0. */
        struct AprendeBotao
        {
            int pendente = -1;

            int recebe (int status, int data1, int value)
            {
                const int key = (status << 8) | data1;

                if ((status & 0xF0) == 0xB0)
                {
                    pendente = -1;
                    return value == 0x7F ? key : -1;
                }

                if (value > 0)
                {
                    if (pendente < 0)               { pendente = key; return -1; }
                    if (pendente != key)            { pendente = -1; return key; }
                    return -1;
                }

                if (pendente == key)                { pendente = -1; return key; }
                return -1;
            }
        };

        /** "nota 11, canal 1" ou "controle 19, canal 2". */
        juce::String describeMidi (int status, int data1);
    }
}

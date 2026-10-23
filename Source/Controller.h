#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** O que a controladora pode pedir ao CAF-DJ. Quem cria o ControllerHub preenche estas funcoes.
        As que devolvem texto devolvem o que deve ser falado quando o controle parar de se mexer. */
    struct ControllerActions
    {
        std::function<void (int deck)> togglePlay, cue, backspin, toStart, load;
        std::function<juce::String (int deck)> toggleHeadphoneCue;
        std::function<juce::String (int deck, double value01)> setVolume;
        std::function<juce::String (int deck, double percent)> setTempo;
        std::function<juce::String (int deck, int band, double value01)> setEq;
        std::function<juce::String (int deck, double value)> setFilter;
        std::function<juce::String (double value)> setCrossfader, setHeadMix;
        std::function<void (int deck, int delta)> jog;
        std::function<juce::String (int deck, double value01)> setTrim;

        // Pads
        std::function<void (int deck, int pad, bool erase)> hotCue;
        std::function<void (int deck, double seconds)> beatJump;
        std::function<void (int slot, bool stop)> sampler;
        /** Rele a pasta Samples; devolve quantos sons carregou. */
        std::function<int()> reloadSampler;

        // Loops
        std::function<void (int deck)> loopIn, loopOut, reloopExit, reloopAndStop;
        std::function<void (int deck, double factor)> loopResize;
        std::function<void (int deck, double seconds)> autoLoop;
        std::function<bool (int deck)> isLoopActive;

        // Beat FX (efeito 0 = Filtro, 1 = Eco, 2 = Reverb)
        std::function<void (int deck, int effect, bool on)> setEffect;
        std::function<bool (int deck, int effect)> isEffectOn;
        std::function<void (int deck, int effect, float depth)> setEffectDepth;
        std::function<juce::String (int deck, int direction)> nudgeEchoTime;

        // Biblioteca (knob BROWSE)
        std::function<juce::String (int delta)> browse;
        std::function<juce::String()> browseEnter, browseUp;

        std::function<bool (int deck)> isPlaying, isLoaded, isHeadphoneCue;
        std::function<bool (int deck, int pad)> hasHotCue;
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
                          private juce::Timer
    {
    public:
        /** silentStart = true: se a controladora ja estiver ligada ao abrir, nao fala nada
            (quem criou o ControllerHub inclui o aviso na saudacao). */
        explicit ControllerHub (ControllerActions actions, bool silentStart = true);
        ~ControllerHub() override;

        /** Nome da controladora conectada, ou vazio. */
        juce::String connectedName() const      { return connectedDevice; }

        /** O ControllerHub em uso (para a tela Config mostrar o estado). */
        static ControllerHub* current();

    private:
        void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
        void timerCallback() override;

        void scanDevices();
        void disconnect (bool speak);
        void handle (const juce::MidiMessage&);
        void handleFlx4 (const juce::MidiMessage&);
        void say (const juce::String& key, const juce::String& text);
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
        std::vector<juce::MidiMessage> queue;

        std::map<int, int> msbValues;               // (status << 8 | cc) -> ultimo MSB
        bool shift[2] = { false, false };

        struct Pending { juce::String text; double changedAt = 0.0; };
        std::map<juce::String, Pending> pendingSpeech;
        double quietUntil = 0.0;                    // sem falas logo ao conectar (a mesa manda tudo de uma vez)

        int ticks = 0;
        bool silentConnect = false;
        int lastLights[6] = { -1, -1, -1, -1, -1, -1 };
        int lastPadLights[2][16];
        int lastFxLight = -1;
        int lastLoopLight[2] = { -1, -1 };

        // Beat FX
        int fxSelected = 1;                         // comeca no Eco
        bool fxCh1 = false, fxCh2 = false;          // nenhum dos dois = Master (os dois decks)
        bool samplerLoaded = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ControllerHub)
    };
}

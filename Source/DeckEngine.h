#pragma once

#include <deque>

#include "TempoSource.h"
#include "StemsDeck.h"
#include <JuceHeader.h>
#include "DeckEffects.h"
#include "HotCues.h"
#include "DeckLoop.h"
#include "Beats.h"
#include "Tags.h"
#include "Loudness.h"
#include "ScrubSource.h"
#include "ReadAhead.h"

namespace cafdj
{
    /** A parte de audio de um deck: le a faixa, toca, pausa, cue, volume e tempo.
        Nao tem nada de interface; a interface fica em DeckPanel. */
    class DeckEngine : private juce::ChangeListener
    {
    public:
        DeckEngine (juce::AudioFormatManager& formats, juce::TimeSliceThread& readAheadThread);
        ~DeckEngine() override;

        /** O som deste deck, ja com tempo aplicado, para entrar no mixer. */
        juce::AudioSource& output()                 { return effects; }

        /** Filtro, Eco e Reverb deste deck. */
        DeckEffects& getEffects()                   { return effects; }

        juce::AudioFormatManager& getFormatManager()  { return formatManager; }

        bool load (const juce::File& file);

        // --- Stems (etapa 2, beta6) ---
        /** Carrega a voz e o instrumental desta faixa na memoria (em segundo plano). */
        /** Os stems da faixa do deck foram apagados (beta8): volta a original na hora. */
    void desligaStems()                     { if (stemsEstado != nullptr) stemsEstado->desligar(); }
    void carregaStems (const juce::File& voz, const juce::File& instrumental);
        bool stemsProntos() const               { return stemsEstado != nullptr && stemsEstado->pronto(); }
        bool stemsCarregando() const            { return stemsEstado != nullptr && (stemsEstado->carregando() || stemsEstado->pronto()); }
        /** A faixa esta na fila dos stems: no modo Stems, o EQ dela fica sem efeito (decisao de 28/11). */
        void setStemsPreparando (bool p)        { stemsPreparando.store (p); }
        bool getStemsPreparando() const         { return stemsPreparando.load(); }
        /** O EQ desta faixa e dos stems agora (modo Stems e stems prontos ou chegando): nada fala. */
        bool eqNosStems() const                 { return Stems::modoStems().load() && (stemsCarregando() || stemsPreparando.load()); }
        /** Tira o disco: esvazia o deck. */
        void unload();
        bool isLoaded() const                       { return readerSource != nullptr; }
        /** Testes: espera o trecho do jog ser lido (a leitura e feita fora da janela, 0.81-beta2). */
        bool esperaTrechoDoJog (int maxMs = 5000)   { return scrubber.esperaJanela (maxMs); }
        /** Taxa do arquivo (44100, 48000...), 0 sem faixa. */
        double getFileRate() const
        {
            if (readerSource != nullptr)
                if (auto* r = readerSource->getAudioFormatReader())
                    return r->sampleRate;

            return 0.0;
        }
        juce::String getTrackName() const           { return trackName; }

        void play();
        /** Play no tempo certo (Quantize do Play com Sync, teste26): o DJ apertou um pouquinho antes da
            batida do outro deck, e a musica sai daqui a 'seconds' (tempo real). Quem conta e a placa,
            bloco a bloco (audioBlockStarting), e nao a janela, que atrasa quando a tela para. */
        void playAfter (double seconds);
        /** Como playAfter, mas a placa solta o Play quando a agulha do outro deck chega em 'theirTarget'
            (segundos da faixa dele), conferindo no comeco de cada bloco (0.74-alpha2). Na alpha1 a espera
            era contada em tempo, a partir de uma leitura da janela, e todo Play que esperava saia 13 a
            97 ms fora. Se o outro deck parar no meio, segue a contagem por tempo ('seconds'). */
        void playWhenOtherAt (const DeckEngine& other, double theirTarget, double seconds);
        /** Liga o transporte com o SoundTouch limpo (sem o silencio guardado com o deck parado). */
        void startFresh();
        /** Thread do audio, no comeco de cada bloco: solta o Play que estava esperando, no bloco mais
            perto da hora certa (erro de no maximo meio bloco, uns 5 ms, que a trava acerta depois). */
        void audioBlockStarting (double blockSeconds);
        /** O Play esta esperando a batida (com Sync, no maximo meia batida). */
        bool isStartPending() const                 { return startWait.load() > 0.0; }
        void stop();
        /** Tocando de verdade (o "vinil empurrado" com a faixa parada nao conta). */
        /** Segurando o disco num scratch (vinyl mode), a faixa conta como tocando: ao soltar, segue. */
        /** O Play esperando a batida (playAfter) ja conta como tocando: apertar Play de novo pausa. */
        bool isPlaying() const                      { return (transport.isPlaying() && ! scrubbing) || scratchResume
                                                             || startWait.load() > 0.0; }

        /** Scratch com o deck tocando (vinyl mode): a mao em cima do jog segura o disco, girar arrasta o
            som como num vinil; ao soltar, a musica segue dali. Sem sensor de toque (RMX, Numark), o
            disco "solta" sozinho meio segundo depois do jog parar. */
        void scratchTouch (bool down);
        void scratchMove (double deltaSeconds);
        /** Censura (0.80): segura o disco como a mao no jog, sem marcar o jog como sensivel ao toque.
            false = o deck nao estava tocando. Depois, scratchMove para tras e endCensor. */
        bool startCensor();
        /** Solta a censura: a faixa volta a tocar em 'resumeAt' (onde estaria sem a censura). */
        void endCensor (double resumeAt);
        bool isScratchHolding() const               { return scratchHold; }
        /** Soltou o jog girando para tras: o disco ainda esta voltando sozinho (backspin). */
        bool isSpinningBack() const                 { return spinning && ! motorOnly; }

        /** Vinyl mode com a faixa parada: cada pulso do jog leva a agulha 'deltaSeconds', e o som
            "arrasta" ate la (para a frente ou para tras), como num CDJ. Para sozinho no ponto. */
        void scrubBy (double deltaSeconds);
        /** Chamado varias vezes por segundo: para o arraste quando o jog para no ponto. */
        void updateScrub();
        bool isScrubbing() const                    { return scrubbing; }

        /** Onde o som comeca de verdade (pula o silencio do inicio), em segundos. */
        static double findAudioStart (juce::AudioFormatManager&, const juce::File&);

        /** Prepara uma faixa fora da tela: abre o arquivo uma vez (no HD, a primeira leitura e a lenta) e
            ja calcula onde o som comeca. Depois, carregar a faixa no deck e rapido e a tela nao para.
            done (opcional) e chamado na thread da janela quando terminar. */
        static void warmUp (const juce::File&, std::function<void()> done = {});
        /** A faixa ja foi preparada (ou nao precisa)? */
        static bool isWarm (const juce::File&);
        static void shutdownWarmUp();
        bool hasFinished() const                    { return transport.hasStreamFinished(); }
        /** Onde a faixa recomeca depois de terminar: o cue, ou o comeco se o cue estiver no fim. */
        double restartPoint() const                 { return cuePoint < getLength() - 1.0 ? cuePoint : 0.0; }

        double getPosition() const                  { return scrubbing ? scrubber.positionSeconds()
                                                                       : loop.currentPosition (juce::jmax (0.0, transport.getCurrentPosition() - heardDelay())); }
        /** Tocando com trava de tom, o que se ouve esta um pouco atras do leitor (o SoundTouch guarda
            uns milissegundos). Parado nao: o ponto e exatamente onde o leitor esta. */
        double heardDelay() const                   { return transport.isPlaying() ? tempoStage.latencySeconds() : 0.0; }
        double getLength() const                    { return transport.getLengthInSeconds(); }
        double getRemaining() const                 { return juce::jmax (0.0, getLength() - getPosition()); }
        void setPosition (double seconds);

        /** Thread do audio, no fim de cada bloco: anota onde a agulha esta. O mixer anota os dois decks
            no fim do MESMO bloco; a trava do Sync compara essas anotacoes, e nao duas leituras feitas
            pela janela em instantes diferentes (no meio de um bloco um deck ja andou e o outro nao:
            era o falso desvio de 11 ms, do tamanho de um bloco, que a trava ficava corrigindo). */
        void notePlayhead (juce::uint32 block, double atMs);
        /** A ultima anotacao (numero do bloco, posicao e a hora em ms). false: nenhuma ainda, ou a
            agulha pulou depois dela. */
        bool notedPlayhead (juce::uint32& block, double& pos, double& atMs) const;

        double getCuePoint() const                  { return cuePoint; }
        void setCuePoint (double seconds)           { cuePoint = juce::jlimit (0.0, juce::jmax (0.0, getLength()), seconds); }

        /** 0.0 a 1.0 */
        void setVolume (float newVolume);
        /** Ganho vindo do crossfader, 0.0 a 1.0 */
        void setCrossfadeGain (float gain);
        /** Ajuste de tempo em porcentagem, por exemplo -8 a +8 */
        void setTempoPercent (double percent);

        /** Trava de tom (key lock): mudar o tempo nao muda o tom. */
        void setKeyLock (bool on)                   { tempoStage.setKeyLock (on); }
        bool keyLock() const                        { return tempoStage.keyLock(); }
        /** Tom em semitons a partir do original (Modo Tom), sem mudar a velocidade. */
        void setKeySemitones (int s)                { tempoStage.setSemitones (s); }
        int keySemitones() const                    { return tempoStage.semitones(); }

        /** O fader do canal e o ganho do crossfader para este deck, cada um de 0 a 1 (aviso sem som). */
        float channelVolume() const                 { return volume; }
        float crossfaderGain() const                { return crossfadeGain; }

        /** Ganho para as caixas (volume x crossfader). */
        float getMasterGain() const                 { return masterGain.load(); }

        /** Pre-escuta: este deck vai para o fone (antes do volume e do crossfader). */
        bool isHeadphoneCue() const                 { return headphoneCue.load(); }
        void setHeadphoneCue (bool on)              { headphoneCue.store (on); }

        /** Jog: empurrao temporario no andamento (em %), que volta sozinho. */
        void nudge (double percent);
        void decayNudge();

        /** Sync tocando: alcanca (ou espera) o outro deck acelerando ou freando de leve por um instante,
            sem pular. trackSeconds > 0 = adiantar. Devolve false se precisaria de mais de 3 s
            (quem chamou pula direto). */
        bool startCatchUp (double trackSeconds);
        /** Correcao bem leve (trava do Sync): no maximo 'maxPercent' mais rapido ou mais lento, por
            pelo menos 'minSeconds'. Falso se precisaria de mais de 'maxSeconds'. */
        bool startGentleCatchUp (double trackSeconds, double maxPercent, double minSeconds, double maxSeconds);
        /** O publico ouve este deck (volume e crossfader abertos)? Fora do ar, o Sync encaixa na hora. */
        bool isOnAir() const                { return volume * crossfadeGain > 0.05f; }
        /** Chamado pela tela, 16 vezes por segundo: termina o "alcancar" na hora certa. */
        void updateCatchUp();
        /** Para o "alcancar" agora (o alvo mudou: o DJ ajustou a fase no jog). */
        void stopCatchUp();
        bool isCatchingUp() const                   { return catchUp != 0.0; }
        /** Trava do Sync no modelo do Mixxx (teste29): o ajuste de velocidade que segura as batidas
            juntas, em %, recalculado a cada passada da janela (sem prazo para acabar). 0 = nenhum. */
        void setSyncAdjust (double percent);
        /** Um "alcancar" com hora para acabar (o do botao Sync) esta em curso. */
        bool isTimedCatchUp() const                 { return catchUp != 0.0 && catchUpEndMs > 0.0; }
        /** O ajuste de velocidade do Sync agora (%), para o diagnostico. */
        double syncAdjustPercent() const            { return catchUp; }
        /** Quanto o jog esta empurrando o andamento agora (%), para o diagnostico. */
        double jogBendPercent() const               { return pitchBend; }

        /** O ultimo pulo (hot cue, Cue): quanto o deck esperou o disco entregar o ponto, em ms
            (-1 = nao tocou depois do pulo), e se desistiu de esperar (ReadAhead.h). */
        double lastSeekWaitMs() const               { return readAhead != nullptr ? readAhead->lastSeekWaitMs() : -1.0; }
        bool lastSeekGaveUp() const                 { return readAhead != nullptr && readAhead->lastSeekGaveUp(); }
        int seeksWaited() const                     { return readAhead != nullptr ? readAhead->seeksWaited() : 0; }
        int seeksGaveUp() const                     { return readAhead != nullptr ? readAhead->seeksGaveUp() : 0; }
        void resetSeekStats()                       { if (readAhead != nullptr) readAhead->resetSeekStats(); }
        /** Andamento do deck (1 = original), sem o empurrao do jog nem o alcance do Sync. */
        double getTempoRatio() const                { return tempoRatio; }
        /** Conta as vezes que a mao do DJ mexeu no "prato" (jog, scratch): a trava do Sync solta. */
        juce::uint32 handMoves() const              { return handMoveCount; }
        /** So os empurroes na borda do jog com a faixa tocando (o ajuste fino do DJ com o Sync, como no
            Mixxx). O scratch com a mao em cima e o jog com a faixa parada nao contam (teste29). */
        juce::uint32 nudgeMoves() const             { return nudgeCount; }
        /** A soma dos empurroes (com sinal): um toque de +1 e -1 dente soma zero, e nao e ajuste. */
        double nudgeTravel() const                  { return nudgeSum; }

        /** Backspin: o deck para e o que acabou de tocar volta girando ao contrario. */
        void backspin();

        /** Freada com rastro de eco: a faixa desacelera ate parar (como desligar o toca-discos). */
        void brake();
        bool isBraking() const                      { return tempoStage.isBraking(); }
        /** A freada acabou: para o deck de verdade (chamado pela janela). Devolve true se parou agora. */
        bool finishBrakeIfDone();

        /** Trim (ganho do canal), knob de 0 a 1: esquerda mudo, meio 0 dB, direita +9 dB.
            Devolve o texto em dB. */
        juce::String setTrimKnob (double value01);
        /** Onde o knob do Trim esta (0 a 1, meio = 0 dB), para o botao da tela acompanhar (0.75-beta5). */
        float getTrimKnob() const                   { return trimKnob.load(); }
        /** Ganho automatico da faixa (Loudness), em dB; 0 = sem ajuste. */
        void setAutoGainDb (double db)              { autoGainDb.store ((float) db); }
        float getAutoGainDb() const                 { return autoGainDb.load(); }
        /** Ganho do canal que vai para o som: o Trim vezes o ganho automatico (se estiver ligado). */
        float getChannelGain() const;

        /** Hot cues da faixa carregada (8 pontos, em segundos; -1 = vazio). Ficam guardados por faixa. */
        bool hasHotCue (int index) const            { return juce::isPositiveAndBelow (index, HotCues::count) && hotCues[(size_t) index] >= 0.0; }
        double getHotCue (int index) const          { return hasHotCue (index) ? hotCues[(size_t) index] : -1.0; }
        /** Memory cues da faixa, em ordem na musica (0.81-beta5). */
        const HotCues::Memorias& getMemorias() const { return memorias; }
        /** Guarda (ou acha uma ja guardada no mesmo ponto) e devolve o indice na ordem da musica.
            jaExistia = true quando ja havia uma ali. */
        int addMemoria (double inicio, double fim, bool& jaExistia);
        void removeMemoria (int index);
        void setHotCue (int index, double seconds);
        void clearHotCue (int index);
        juce::File getFile() const                  { return currentFile; }

        // --- BPM e grid ---
        /** Andamento e grid da faixa (BPM original, sem o ajuste de tempo). */
        TrackBeats getBeats() const                 { return { beatBpm.load(), beatAnchor.load(), beatFromTap.load() }; }
        void setBeats (const TrackBeats& b);
        /** BPM e tom gravados no arquivo (tags da Beatport, Rekordbox, Mixed In Key...). */
        const TrackTags& getTags() const            { return tags; }
        /** O tom da faixa: o da tag; sem tag, o estimado pelo som (KeyDetect). Vazio = desconhecido. */
        juce::String getKey() const                 { return tags.key.isNotEmpty() ? tags.key : detectedKey; }
        void setDetectedKey (const juce::String& k) { detectedKey = k; }

        /** BPM que esta saindo agora (com o tempo e o empurrao do jog). */
        double currentBpm() const                   { return beatBpm.load() * playRatio.load(); }
        /** Velocidade atual (1 = original). */
        double getPlayRatio() const                 { return playRatio.load(); }

        /** Metronomo deste deck (toca no fone, no grid da faixa). */
        bool isMetronomeOn() const                  { return metronome.load(); }
        void setMetronome (bool on)                 { metronome.store (on); }

        /** Loops (LOOP IN, LOOP OUT, RELOOP/EXIT, pads de loop, CUE/LOOP CALL). */
        DeckLoop& getLoop()                         { return loop; }

        /** Chamado (na thread da interface) quando o deck comeca ou para de tocar. */
        std::function<void()> onPlayStateChanged;

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void updateGain();
        void applyRatio();
        /** Muda a posicao do leitor e conta o pulo (a anotacao da placa feita antes dele nao vale). */
        void moveNeedle (double seconds);

        juce::AudioFormatManager& formatManager;
        juce::TimeSliceThread& thread;

        juce::AudioTransportSource transport;
        DeckLoop loop { transport, formatManager };
        static constexpr double brakeSeconds = 1.2;
        TempoSource tempoStage { &loop };       // andamento, com ou sem trava de tom
        ScrubSource scrubber { tempoStage };
        DeckEffects effects { scrubber };
        std::unique_ptr<juce::AudioFormatReaderSource> readerSource;
        std::unique_ptr<ReadAheadSource> readAhead;     // destruido antes do readerSource
        // Stems (beta6): entre a leitura adiantada e o transporte. Destruida antes da readAhead.
        std::shared_ptr<Stems::Estado> stemsEstado;
        std::unique_ptr<Stems::Fonte> stemsFonte;
        std::atomic<bool> stemsPreparando { false };
        void soltaStems();

        juce::String trackName;
        juce::File currentFile;
        HotCues::Set hotCues {};
        HotCues::Memorias memorias;
        std::atomic<float> trimGain { 1.0f };
        std::atomic<float> trimKnob { 0.5f };
        std::atomic<float> autoGainDb { 0.0f };
        double cuePoint = 0.0;
        float volume = 0.8f;
        float crossfadeGain = 1.0f;
        std::atomic<float> masterGain { 0.8f };
        std::atomic<bool> headphoneCue { false };
        double pitchBend = 0.0;
        juce::uint32 handMoveCount = 0;
        juce::uint32 nudgeCount = 0;
        double nudgeSum = 0.0;
        double catchUp = 0.0, catchUpEndMs = 0.0;        // Sync tocando: % a mais (ou a menos) por um instante
        double tempoRatio = 1.0;
        std::atomic<double> playRatio { 1.0 };
        std::atomic<double> startWait { 0.0 };     // segundos ate o Play que espera a batida (playAfter)
        std::atomic<const DeckEngine*> waitOther { nullptr };   // playWhenOtherAt: o deck que a espera olha
        std::atomic<double> waitTheirTarget { 0.0 };            // ...e onde a agulha dele solta o Play
        std::atomic<double> beatBpm { 0.0 }, beatAnchor { 0.0 };
        std::atomic<bool> beatFromTap { false }, metronome { false };
        std::atomic<juce::uint32> needleMoves { 0 }, noteSeq { 0 }, noteBlock { 0 }, noteMoves { 0 };
        std::atomic<double> notePos { -1.0 }, noteAtMs { 0.0 };
        TrackTags tags;
        juce::String detectedKey;
        bool scrubbing = false;
        bool scratchHold = false, scratchTouchDown = false, scratchResume = false;
        double lastScratchMs = 0.0;
        double tremor = 0.0, lastTremorMs = 0.0;              // mao parada em cima do jog: tremor nao e movimento
        bool spinning = false, hasTouchSensor = false;
        bool motorOnly = false;                 // o "giro" e so o motor levando de volta a velocidade normal (soltou sem backspin)
        bool handoffArmed = false;              // a faixa ja foi posta mais adiante, esperando o giro chegar
        double handoffArmedMs = 0.0;
        void startMotor (double speed, double accel, bool backspinGesture);     // backspin: o disco solto girando para tras
        std::deque<std::pair<double, double>> scratchPulses;    // (hora em ms, segundos da faixa) dos ultimos pulsos
        /** Velocidade da mao nos ultimos instantes, em segundos da faixa por segundo (negativo = para tras). */
        double recentScratchSpeed (double windowMs) const;
        void startBackspinSpin (double speed);
        void releaseScratch();
        /** Termina o arraste do jog. atTarget: o jog parou no ponto; senao, outro comando interrompeu
            e a agulha fica onde o som esta (o mesmo ponto que o Cue marca). */
        void endScrub (bool atTarget = false);

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeckEngine)
    };
}

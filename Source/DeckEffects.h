#pragma once

#include <JuceHeader.h>
#include "PadFx2.h"

namespace cafdj
{
    /** Processamento de som de um deck, no estilo do Mixxx:

        Equalizador de 3 bandas (grave, medio, agudo), com corte total no fim da escala.

        Efeitos:
        - Filtro LP: abafa a musica (passa-baixa), como um "filtro de DJ".
        - Eco: repete o som; ao desligar, as repeticoes continuam sumindo aos poucos.
        - Reverb: ambiencia de salao; ao desligar, a cauda tambem some aos poucos.
        - Filtro HP: tira o grave (passa-alta), o som fica "fino", de radinho.
        - Flanger: o som "de aviao passando" (atraso curtinho que vai e volta).
        - Phaser: o som que "gira", varrendo as frequencias.
        - Loop Out: o deck faz um loop de 1 batida onde esta e o som vai sumindo (fade out, em 6 batidas); no fim, o deck para.
          O loop e a parada ficam com o DeckPanel; aqui fica so o fade.
        A ordem dos tres primeiros nao muda: os mapeamentos das controladoras usam o numero do efeito.

        Backspin: toca para tras o que acabou de tocar, como quando o DJ gira o vinil
        ao contrario com a mao, e para sozinho.

        Ligar, desligar e mudar o EQ e suave, sem estalos. */
    /** Flanger de verdade: um atraso curtinho que varre de 0,15 a 6 milissegundos, com
        realimentacao, varrendo em escala logaritmica (os pentes do flanger se abrem assim).

        O que havia aqui antes era o chorus do JUCE com os botoes torcidos, e chorus nao vira
        flanger. Dentro do JUCE o atraso do chorus passa por um maximo (1 ms, ...): ele nunca desce
        de um milissegundo, e o "jato" do flanger nasce justamente do atraso mergulhando para
        fracoes de milissegundo. Pior ainda, a profundidade que estava posta pedia 0 ms, entao a
        varredura batia nesse piso e CONGELAVA no fundo de cada ciclo, em vez de deslizar - era isso
        que o voluntario da DDJ-400 ouvia como "nao esta certo". */
    class CafFlanger
    {
    public:
        void prepare (const juce::dsp::ProcessSpec& spec);
        void reset();

        void setRate (float hz)             { rateHz = juce::jmax (0.001f, hz); }
        void setDepth (float d)             { depth = juce::jlimit (0.0f, 1.0f, d); }
        void setFeedback (float f)          { feedback = juce::jlimit (0.0f, 0.9f, f); }
        void setMix (float m)               { mix = juce::jlimit (0.0f, 1.0f, m); }

        /** Os dois extremos da varredura, em milissegundos. Os testes conferem que o fundo mergulha
            bem abaixo de um milissegundo - que e o que o chorus nao conseguia fazer. */
        float delayMsAt (float lfoPhase) const;

        template <typename Context>
        void process (const Context& context)
        {
            auto&& bloco = context.getOutputBlock();
            const int canais = (int) juce::jmin ((size_t) 2, bloco.getNumChannels());
            const int n = (int) bloco.getNumSamples();

            if (context.isBypassed || linha[0].isEmpty())
                return;

            for (int i = 0; i < n; ++i)
            {
                const float passo = (float) (rateHz / taxa);

                for (int ch = 0; ch < canais; ++ch)
                {
                    // O canal direito anda um quarto de ciclo atras: e o que da largura ao flanger.
                    const float f = fase + (ch == 1 ? 0.25f : 0.0f);
                    const float atrasoEmAmostras = delayMsAt (f - std::floor (f)) * 0.001f * (float) taxa;

                    const float seco = bloco.getSample ((size_t) ch, (size_t) i);
                    const float atrasado = leInterpolado (ch, atrasoEmAmostras);

                    escreve (ch, seco + feedback * atrasado);

                    // O som seco fica inteiro e o atrasado e somado por cima - e assim que um
                    // flanger e feito. A primeira versao cruzava os dois (seco vezes 1-mix mais
                    // atrasado vezes mix) e isso derrubava o volume em 3 dB, porque nos vales do
                    // pente os dois se cancelam e nao sobra nada. Somando, o vale so tira do que ja
                    // esta ali. A compensacao de 0,879 traz a media de volta ao volume da musica.
                    bloco.setSample ((size_t) ch, (size_t) i, (seco + atrasado * mix) * compensacao);
                }

                fase += passo;

                if (fase >= 1.0f)
                    fase -= 1.0f;
            }
        }

    private:
        float leInterpolado (int canal, float atraso) const;
        void escreve (int canal, float v);

        static constexpr float minMs = 0.15f, maxMs = 6.0f;

        /** A media ja fica perto do volume da musica com os numeros de hoje, e a comparacao de
            energia do DeckEffects acerta o resto. Fica aqui para quem mexer nos numeros. */
        static constexpr float compensacao = 1.0f;

        double taxa = 44100.0;
        float rateHz = 0.3f, depth = 1.0f, feedback = 0.75f, mix = 0.45f, fase = 0.0f;
        juce::Array<float> linha[2];
        int escrita[2] { 0, 0 };
    };

    class DeckEffects : public juce::AudioSource
    {
    public:
        enum Effect { filter = 0, echo, reverb, highPass, flanger, phaser, loopOut, numEffects };
        enum Band   { high = 0, mid, low, numBands };

        explicit DeckEffects (juce::AudioSource& input);

        // --- Efeitos ---
        /** Liga ou desliga o efeito e devolve o novo estado. */
        bool toggle (Effect);
        bool isOn (Effect e) const              { return enabled[e].load(); }
        void setOn (Effect e, bool on)          { enabled[e].store (on); }
        void allEffectsOff();
        static juce::String nameOf (Effect);

        /** Forca do Flanger e do Phaser para uma intensidade de 0 a 1 (o knob). Medido com o mesmo
            "quanto o som mexe" do teste de forca, num ruido parecido com musica:
            - Flanger, mistura do atrasado: 0 = 0,20 (0,3 dB), 0,5 = 0,72 (2,4 dB), 1 = 1,0 (3,5 dB).
              A teste22 estava em 0,45 (1,2 dB, "leve demais"); a versao que abaixava a musica dava
              3,5 dB. O padrao fica no meio do caminho, e o knob no maximo chega a forca antiga, sem
              abaixar o volume (a comparacao de energia cuida disso).
            - Phaser, ressonancia: 0 = 0,70 (0,4 dB), 0,5 = 0,90 (1,8 dB), 1 = 0,96 (3,1 dB). Era 0,85 (1,3 dB).
              (0,92 no meio passava o volume da musica em 1,8 dB num tom puro: o teste pede menos de 1,5.) */
        static float flangerMixFor (float intensity);
        static float phaserFeedbackFor (float intensity);

        /** Intensidade de cada efeito, de 0 a 1 (knob LEVEL/DEPTH do Beat FX). Padrao: 1.
            No Flanger e no Phaser e a forca do proprio efeito (padrao 0,5, o meio), e nao a mistura
            com a musica: o knob para cima deixa o efeito mais forte, e nao so "mais efeito". */
        void setDepth (Effect e, float d)       { depth[e].store (juce::jlimit (0.0f, 1.0f, d)); }
        float getDepth (Effect e) const         { return depth[e].load(); }

        /** Tempo do Eco (BEAT esquerda e direita). Com o BPM conhecido, em batidas: 1/8, 1/4, 1/2, 3/4,
            1 ou 2 (o eco acompanha a musica); sem BPM, 125 a 1000 ms. */
        juce::String nudgeEchoTime (int direction);
        /** O tempo do Eco como uma das 6 posicoes (0 a 5) do botao giratorio da tela (0.75-beta5): com
            BPM, 1/8 a 2 batidas; sem BPM, 125 a 1000 ms. */
        int echoStep() const;
        void setEchoStep (int step);
        /** Duracao de uma batida agora (60 / BPM tocando), ou 0 sem BPM. A janela atualiza sempre. */
        void setBeatSeconds (double s)          { beatSeconds.store (s > 0.2 && s < 2.0 ? s : 0.0); }
        bool hasBeat() const                    { return beatSeconds.load() > 0.0; }

        /** Os efeitos do PAD FX2 da FLX4 (0.76): Beatgrid, Pan, Noise, Cut, Crush, Gate, Distortion, Pitch. */
        PadFx2& padFx2()                        { return fx2; }
        /** Quantas batidas do grid da faixa ja passaram agora (NaN sem grid); chamado no audio. O
            Beatgrid do PAD FX2 usa para comecar na batida. O DeckEngine liga. */
        void setBeatClock (std::function<double()> f) { beatClock = std::move (f); }
        const PadFx2& padFx2() const            { return fx2; }

        // --- Rastro de eco (backspin e freada): o eco pega o som do giro e continua depois dele ---
        /** Eco que acompanha a freada e o backspin (Config: Eco no backspin e na freada). Normal, leve ou nenhum. */
        void startTail();
        /** O rastro do eco da freada/backspin ainda soando (so na thread do audio). */
        bool tailActive() const                 { return tailSend.load() || tailBoostLeft > 0; }
        void endTail()                          { tailSend.store (false); tailBoostRequested.store (true); }

        // --- Fade com filtro: o filtro de agudos sobe sozinho em 8 batidas e o som some ---
        void startFilterFade()                  { fadeStyle.store (fadeFilter0); fadeRequested.store (true); }

        // --- Transicoes automaticas do modo FX da Inpulse 300 (0.81-beta4, manual do DJUCED) ---
        // Como o Fade com filtro: 8 batidas e o deck para no silencio. O estilo muda o som do caminho.
        enum Transition { fadeFilter0 = 0, fadeToGrey, washOut, transDelay, dubDelay, numTransitions };
        static juce::String nameOf (Transition);
        void startTransition (Transition t)     { fadeStyle.store (juce::jlimit (0, numTransitions - 1, (int) t)); fadeRequested.store (true); }
        int transitionStyle() const             { return fadeStyle.load(); }
        /** O deck parou depois de um efeito que ja tinha chegado ao silencio (Loop Out, fade com filtro):
            0,4 s mudo e o eco e o reverb esquecidos, para nao voltar um pedaco da musica. */
        void silenceAfterStop()                 { fadeCancelSilent.store (true); fadeCancel.store (true); }

        // (So liga o "silencioso": o DeckEngine::stop() e o DeckPanel cancelam um depois do outro.)
        void cancelFilterFade()                 { if (fadeDone.load()) fadeCancelSilent.store (true); fadeRequested.store (false);
                                                  fadeActive.store (false); fadeDone.store (false); fadeCancel.store (true); }
        bool isFilterFading() const             { return fadeActive.load() || fadeRequested.load(); }
        bool filterFadeFinished() const         { return fadeDone.load(); }
        static constexpr double filterFadeBeats = 8.0;

        // --- Equalizador ---
        /** Muda o EQ um passo para baixo (-1) ou para cima (+1); devolve o texto do novo valor. */
        juce::String nudgeEq (Band, int direction);
        /** Knob da controladora, de 0 (corte) a 1 (+6 dB); 0,5 = 0 dB. Devolve o texto falado. */
        juce::String setEqKnob (Band, double value01);
        /** Knob de filtro da controladora, de -1 (abafa) a +1 (afina); 0 = desligado. */
        juce::String setFilterKnob (double value);
        juce::String eqText (Band) const;
        bool isEqFlat() const;
        void resetEq();
        static juce::String nameOf (Band);

        // --- Backspin ---
        static constexpr double backspinSeconds = 1.0;   // era 1,5 s, depois 1,1 s
        /** Comeca o backspin. Devolve quantos segundos da faixa ele "volta". */
        double startBackspin (double tempoRatio);
        bool isBackspinning() const             { return backspinActive.load(); }
        /** Para o diagnostico: o dB de cada banda do EQ e a posicao do filtro (-1 a +1, 0 = desligado). */
        float getEqDb (Band b) const            { return eqDb[b].load(); }
        /** Le do Config a escala do EQ (beta5): isolador (corte total, padrao) ou equalizador ate -26 dB.
            O limite so vale com o EQ atuando como Equalizador; no modo Stems o fim do knob tira a parte toda. */
        static void lerEscalaDoConfig();
        static bool escalaLimitada();
        /** Stems (beta6): o valor de cada banda vira o volume da voz (agudo) e do instrumental
            (grave); enquanto os stems tocam, o EQ de verdade fica plano (eqPlano). */
        const std::atomic<float>& eqDbRef (Band b) const { return eqDb[b]; }
        std::atomic<bool>& eqPlano()                     { return eqPlanoPelosStems; }
        float getFilterSweep() const            { return sweep.load(); }

        /** Tempo que o Filtro LP e o Filtro HP levam para chegar ao ponto (e para voltar). */
        static constexpr double filterSweepSeconds = 2.0;
        /** Loop Out: quanto tempo o som leva para sumir (o DeckPanel usa 6 batidas). */
        void setLoopOutSeconds (double s)       { loopOutSeconds.store (juce::jlimit (0.2, 30.0, s)); }
        /** O fade do Loop Out chegou ao silencio (o DeckPanel para o deck e desliga o efeito). */
        bool loopOutFinished() const            { return isOn (loopOut) && loopOutSilent.load(); }

        /** Zera a memoria dos filtros, do eco e do reverb (usado se aparecer um valor invalido no som). */
        void resetState();

        void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
        void releaseResources() override;
        void getNextAudioBlock (const juce::AudioSourceChannelInfo&) override;

    private:
        void processEq (juce::AudioBuffer<float>&, int start, int n, int channels);
        void processBackspin (juce::AudioBuffer<float>&, int start, int n, int channels);
        void recordHistory (const juce::AudioBuffer<float>&, int start, int n, int channels);
        static float gainForDb (float db);
        static constexpr float limiteEqDb = -26.0f;   // "Equalizador (-26 dB)": o fim do knob para aqui
        static inline std::atomic<bool> eqLimitado { false };
        static constexpr float killDb = -100.0f;
        static constexpr int numSteps = 10;
        static constexpr float steps[numSteps] = { 6.0f, 3.0f, 0.0f, -3.0f, -6.0f, -9.0f, -12.0f, -18.0f, -24.0f, killDb };

        juce::AudioSource& source;
        std::atomic<bool> enabled[numEffects] {};
        // Flanger e Phaser comecam no meio (0,5): ali o knob LEVEL/DEPTH tem para onde subir e descer.
        std::atomic<float> depth[numEffects] { 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.5f, 1.0f };
        std::atomic<int> echoMs { 375 };
        std::atomic<double> beatSeconds { 0.0 };
        std::atomic<int> echoBeatIndex { 3 };          // 3/4 de batida
        static constexpr int numEchoBeats = 6;
        static const double echoBeats[numEchoBeats];
        std::atomic<bool> tailSend { false }, tailBoostRequested { false };
        int tailBoostLeft = 0;                          // amostras com realimentacao maior (rastro longo)
        std::atomic<float> tailFeedback { 0.62f };      // realimentacao do rastro (leve: menor, some mais cedo)
        std::atomic<bool> fadeRequested { false }, fadeCancel { false }, fadeActive { false }, fadeDone { false };
        double fadeProgress = 0.0;
        float fadeGain = 1.0f;
        juce::IIRFilter fadeFilter[2];
        void processFilterFade (juce::AudioBuffer<float>&, int start, int n, int channels);
        void processTransition (juce::AudioBuffer<float>&, int start, int n, int channels, double progressAtStart);
        std::atomic<int> fadeStyle { fadeFilter0 };
        int runningStyle = fadeFilter0;
        juce::AudioBuffer<float> transLine;          // atraso das transicoes (ate 2,5 s)
        int transWrite = 0;
        juce::IIRFilter transHP[2], transLP[2], loopHP[2];
        float dubLow[2] { 0.0f, 0.0f }, dubHigh[2] { 0.0f, 0.0f };
        int fadeMuteBlocks = 0;
        std::atomic<bool> fadeCancelSilent { false };   // cancelado ja no silencio do fim     // so na thread do audio: blocos mudos depois do fim do fade
        static constexpr int numEchoSteps = 6;
        static const int echoSteps[numEchoSteps];

        double sampleRate = 44100.0;

        // Equalizador com crossover Linkwitz-Riley de 4a ordem (como em mixers profissionais):
        // grave ate 250 Hz, medio de 250 Hz a 4 kHz, agudo acima de 4 kHz.
        std::atomic<float> eqDb[numBands] {};   // dB de cada banda; killDb = corte total
        std::atomic<bool> eqPlanoPelosStems { false };

        // Knob de filtro da controladora
        std::atomic<float> sweep { 0.0f };
        juce::IIRFilter sweepFilter[2];
        bool sweepActive = false, sweepWasLowPass = true;

        /** Dois filtros de 2a ordem em sequencia = filtro Linkwitz-Riley de 4a ordem. */
        struct LR4
        {
            juce::IIRFilter a, b;
            void set (const juce::IIRCoefficients& c)   { a.setCoefficients (c); b.setCoefficients (c); a.reset(); b.reset(); }
            float process (float x)                     { return b.processSingleSampleRaw (a.processSingleSampleRaw (x)); }
        };

        LR4 lowLP[2], lowHP[2], highLP[2], highHP[2], alignLP[2], alignHP[2];
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> eqGain[numBands];

        // Filtro LP e Filtro HP: ao ligar, o corte anda devagar (como girar o knob) ate o ponto do efeito;
        // ao desligar, volta devagar e so entao o filtro sai do caminho.
        juce::IIRFilter lowPass[2];
        float lpAmount = 0.0f, hpAmount = 0.0f;     // 0 = aberto (sem efeito), 1 = corte do efeito
        void processSweptFilter (juce::IIRFilter*, float& amount, Effect, bool lowPassType,
                                 juce::AudioBuffer<float>&, int start, int n, int channels);

        // Filtro HP
        juce::IIRFilter highPassFilter[2];

        // Flanger e Phaser (do juce_dsp)
        CafFlanger flangerFx;
        juce::dsp::Phaser<float> phaserFx;
        juce::SmoothedValue<float> flangerMix, phaserMix;
        bool wasModulating[numEffects] {};
        float modulationGain[numEffects] { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };    // Flanger e Phaser: volume igual ao da musica
        float lastModulationGain[numEffects] { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
        int maxFxBlock = 1024;   // o Chorus e o Phaser processam no maximo isso de uma vez
        /** Passa o som por um efeito de modulacao e mistura com o original, com rampa (sem estalos). */
        template <typename Fx>
        void processModulation (Fx&, juce::SmoothedValue<float>& mix, Effect, float level, juce::AudioBuffer<float>&, int start, int n, int channels);

        // Loop Out
        std::atomic<double> loopOutSeconds { 2.0 };
        std::atomic<bool> loopOutSilent { false };
        float loopOutGain = 1.0f;
        void processLoopOut (juce::AudioBuffer<float>&, int start, int n, int channels);

        // Eco
        juce::AudioBuffer<float> delayBuffer;
        int delayWrite = 0, delaySamples = 0;
        juce::SmoothedValue<float> echoSend;

        // Reverb
        juce::Reverb reverbFx;
        juce::SmoothedValue<float> reverbSend;

        // Backspin: guarda os ultimos segundos tocados para poder toca-los ao contrario.
        juce::AudioBuffer<float> history;
        int historyWrite = 0;
        std::atomic<bool> backspinRequested { false }, backspinActive { false };
        double spinReadPos = 0.0;
        int spinSample = 0, spinLength = 0;
        float spinPeakSpeed = 3.6f;   // giro inicial mais forte (era 3,0)
        float spinSmooth[2] = { 0.0f, 0.0f };

        juce::AudioBuffer<float> scratch, bands;

        PadFx2 fx2;
        std::function<double()> beatClock;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeckEffects)
    };
}

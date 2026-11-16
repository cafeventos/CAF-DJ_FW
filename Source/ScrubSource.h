#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Jog com a faixa parada, como num CDJ (a mesma tecnica do CAF-DJ Android): cada pulso do jog
        move um alvo, e o som "arrasta" de verdade ate ele, para a frente ou para tras, com velocidade
        suavizada (ate 6 vezes a normal). Quando chega no alvo e o jog fica parado por 1/8 de segundo,
        o deck para exatamente ali, em silencio.

        Fica entre o tempo (resampler) e os efeitos: enquanto ativo, o som vem daqui; senao, passa direto.
        Le um trecho da faixa (16 segundos em volta) para a memoria, fora da thread do som. */
    class ScrubSource : public juce::AudioSource
    {
    public:
        explicit ScrubSource (juce::AudioSource& input) : source (input) {}

        void setFile (const juce::File&, juce::AudioFormatManager&);

        /** Comeca com a agulha em 'seconds' (o primeiro pulso do jog). */
        void begin (double seconds);
        /** Pulso do jog: o alvo anda 'deltaSeconds' (limitado ao inicio e ao fim da faixa). */
        void moveTarget (double deltaSeconds);
        /** Chegou no alvo e o jog esta parado ha 1/8 de segundo: pode parar. */
        bool readyToStop() const;
        /** Termina; devolve onde a agulha fica, em segundos: o alvo (jog parou no ponto) ou onde o som
            esta agora (outro comando interrompeu). */
        double finish (bool atTarget = true);

        /** Soltou o disco girando para tras (backspin): ele continua girando sozinho, perdendo
            velocidade como um vinil com o motor ligado, ate voltar para a frente na velocidade
            'resumeSpeed' (1 = normal). 'speed' em segundos da faixa por segundo (negativo = para tras);
            'accel' quantas "velocidades normais" o motor recupera por segundo. */
        void startSpin (double speed, double resumeSpeed, double accel);
        /** A mao pegou o disco de novo: para de girar sozinho, fica onde esta. */
        void catchSpin();
        bool isSpinning() const                 { return spinning.load(); }
        /** O giro voltou a velocidade normal para a frente: o deck ja pode tocar dali. */
        bool spinFinished() const               { return spinDone.load(); }
        /** Passagem para a faixa sem buraco: quando o giro (ja na velocidade normal) chega em 'seconds',
            o som passa a vir da faixa, que foi posta ali antes (com tempo para o disco ler o trecho). */
        void handOffAt (double seconds)         { handoffFrame.store (seconds * fileRate); }
        /** A passagem aconteceu: o som ja vem da faixa (este giro terminou). */
        bool handedOff() const                  { return handed.load(); }
        /** Mantem o trecho da faixa na memoria em volta da agulha (chamado pela janela durante o giro). */
        void keepWindow()                       { ensureWindow (position.load()); }

        bool isActive() const                   { return active.load(); }
        double positionSeconds() const          { return position.load() / fileRate; }
        double targetSeconds() const            { return target.load() / fileRate; }

        void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
        void releaseResources() override        { source.releaseResources(); }
        void getNextAudioBlock (const juce::AudioSourceChannelInfo&) override;

        static constexpr double maxSpeed = 6.0, windowSeconds = 16.0, idleStopMs = 125.0;
        /** O som vai atras do jog com este atraso (segundos): perto o bastante para responder na hora,
            longe o bastante para os pulsos do jog virarem um som continuo, como o disco sob a mao. */
        static constexpr double followSeconds = 0.06;

    private:
        void ensureWindow (double frame);

        juce::AudioSource& source;
        std::unique_ptr<juce::AudioFormatReader> reader;
        double fileRate = 44100.0, deviceRate = 44100.0;
        juce::int64 lengthFrames = 0;

        juce::SpinLock lock;
        juce::AudioBuffer<float> window;        // um trecho da faixa na memoria
        juce::int64 windowStart = 0;

        std::atomic<bool> active { false };
        std::atomic<double> target { 0.0 }, position { 0.0 };
        double velocity = 0.0;                  // quadros da faixa por amostra de saida
        std::atomic<bool> spinning { false }, spinDone { false };
        std::atomic<double> spinStart { 0.0 }, spinEnd { 0.0 }, spinAccel { 0.0 };   // em segundos da faixa por segundo
        bool spinStarted = false;               // so a thread de audio
        std::atomic<double> handoffFrame { -1.0 };
        std::atomic<bool> handed { false };
        double lastPulseMs = 0.0;
    };
}

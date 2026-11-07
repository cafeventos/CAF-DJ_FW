#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <memory>

namespace soundtouch { class SoundTouch; }

namespace cafdj
{
    /** Microfone da controladora (a FLX4 manda o microfone pelo USB, sem passar direto para o master:
        quem mistura e o programa). Entra no master com volume, mudo, reverb, eco e tom.
        Modo Microfone (Shift+M): Ctrl ou Alt + 1 reverb, 2 eco, 3 e 4 volume menos e mais,
        5 e 6 tom abaixo e acima, 9 desliga os efeitos, 0 mudo. */
    class Mic
    {
    public:
        Mic();
        ~Mic();

        void prepare (double sampleRate, int maxBlock);

        /** No audio: le as entradas (in[0..numIn)) e soma o microfone nos dois canais do master. */
        void process (const float* const* in, int numIn, float* left, float* right, int n);

        // Comandos (da janela). Devolvem o novo valor.
        bool toggleMute()                       { return ! muted.exchange (! muted.load()); }
        bool toggleReverb()                     { return reverbOn = ! reverbOn.load(); }
        bool toggleEcho()                       { return echoOn = ! echoOn.load(); }
        int nudgeVolume (int steps);            // dB, de 3 em 3, de -24 a +12
        int nudgePitch (int steps);             // semitons, de -6 a +6
        void effectsOff()                       { reverbOn = false; echoOn = false; pitch = 0; }

        bool isMuted() const                    { return muted.load(); }
        bool isReverbOn() const                 { return reverbOn.load(); }
        bool isEchoOn() const                   { return echoOn.load(); }
        int volumeDb() const                    { return gainDb.load(); }
        int pitchSemitones() const              { return pitch.load(); }

        /** Pico do microfone nos ultimos instantes (0 a 1), para o diagnostico. */
        float recentPeak() const                { return peak.load(); }

    private:
        std::atomic<bool> muted { false }, reverbOn { false }, echoOn { false };
        std::atomic<int> gainDb { 0 }, pitch { 0 };
        std::atomic<float> peak { 0.0f };

        double rate = 44100.0;
        float energy[2] { 0.0f, 0.0f };
        int channel = 0;
        float currentGain = 1.0f;

        juce::Reverb reverb;
        juce::AudioBuffer<float> mono, wetL, wetR;
        std::vector<float> echo;
        int echoPos = 0;
        std::unique_ptr<soundtouch::SoundTouch> shifter;
        int shifterPitch = 0;
        bool reverbWasOn = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Mic)
    };
}

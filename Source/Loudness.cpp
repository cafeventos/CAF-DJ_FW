#include "Loudness.h"
#include "SlowLog.h"
#include "AudioFormats.h"
#include "Settings.h"

namespace cafdj::Loudness
{
namespace
{
    std::atomic<bool> autoGainOn { true };
    std::atomic<float> masterGain { 0.70794578f };      // -3 dB

    std::unique_ptr<juce::PropertiesFile> store;
    juce::CriticalSection storeLock;

    juce::PropertiesFile& file()
    {
        if (store == nullptr)
        {
            auto f = Settings::dataFolder().getChildFile ("volume.xml");
            f.getParentDirectory().createDirectory();
            juce::PropertiesFile::Options o;
            o.millisecondsBeforeSaving = 500;
            o.storageFormat = juce::PropertiesFile::storeAsXML;
            store = std::make_unique<juce::PropertiesFile> (f, o);
        }

        return *store;
    }

    juce::String keyFor (const juce::File& track)
    {
        // O caminho, o tamanho e a data: se o arquivo mudar, mede de novo.
        return juce::String::toHexString ((track.getFullPathName().toLowerCase() + juce::String (track.getSize())
                                           + juce::String (track.getLastModificationTime().toMilliseconds())).hashCode64());
    }

    juce::ThreadPool& pool()
    {
        static juce::ThreadPool p (juce::ThreadPoolOptions{}.withThreadName ("CAF-DJ volume").withNumberOfThreads (1));
        return p;
    }

    /** Filtro de 2a ordem (forma direta II transposta). */
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

        float process (float x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return (float) y;
        }
    };

    /** Filtro K da norma ITU-R BS.1770 (o mesmo do EBU R128), para qualquer taxa:
        um "shelf" que reforca os agudos (como a cabeca faz) e um passa-alta que tira o grave profundo. */
    void kWeighting (double fs, Biquad& shelf, Biquad& highPass)
    {
        {
            const double G = 3.999843853973347, Q = 0.7071752369554196, fc = 1681.974450955533;
            const double A = std::pow (10.0, G / 40.0), w0 = juce::MathConstants<double>::twoPi * fc / fs;
            const double cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * Q), sa = 2.0 * std::sqrt (A) * alpha;
            const double a0 = (A + 1) - (A - 1) * cw + sa;
            shelf.b0 = A * ((A + 1) + (A - 1) * cw + sa) / a0;
            shelf.b1 = -2.0 * A * ((A - 1) + (A + 1) * cw) / a0;
            shelf.b2 = A * ((A + 1) + (A - 1) * cw - sa) / a0;
            shelf.a1 = 2.0 * ((A - 1) - (A + 1) * cw) / a0;
            shelf.a2 = ((A + 1) - (A - 1) * cw - sa) / a0;
        }
        {
            const double Q = 0.5003270373238773, fc = 38.13547087602444;
            const double w0 = juce::MathConstants<double>::twoPi * fc / fs;
            const double cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * Q), a0 = 1.0 + alpha;
            highPass.b0 = (1.0 + cw) / 2.0 / a0;
            highPass.b1 = -(1.0 + cw) / a0;
            highPass.b2 = (1.0 + cw) / 2.0 / a0;
            highPass.a1 = -2.0 * cw / a0;
            highPass.a2 = (1.0 - alpha) / a0;
        }
    }

    /** Vai somando o som em pedacos de 100 ms (4 deles formam um bloco de 400 ms, que anda de 100 em 100 ms). */
    struct Meter
    {
        Meter (double fs, int channels) : rate (fs), numChannels (juce::jlimit (1, 2, channels))
        {
            for (int c = 0; c < 2; ++c)
                kWeighting (fs, shelf[c], highPass[c]);

            segmentLength = juce::jmax (1, (int) std::round (fs * 0.1));
        }

        void add (const juce::AudioBuffer<float>& b, int n)
        {
            for (int i = 0; i < n; ++i)
            {
                double sum = 0.0;

                for (int c = 0; c < 2; ++c)
                {
                    // Mono toca nas duas caixas: conta como os dois canais iguais.
                    const float x = b.getSample (juce::jmin (c, b.getNumChannels() - 1), i);
                    peak = juce::jmax (peak, (double) std::abs (x));
                    const float y = highPass[c].process (shelf[c].process (x));
                    sum += (double) y * y;
                }

                current += sum;

                if (++count == segmentLength)
                {
                    segments.push_back (current / segmentLength);
                    current = 0.0;
                    count = 0;
                }
            }
        }

        Result finish() const
        {
            Result r;
            r.peak = peak;
            std::vector<double> blocks;

            for (size_t i = 3; i < segments.size(); ++i)
                blocks.push_back ((segments[i] + segments[i - 1] + segments[i - 2] + segments[i - 3]) / 4.0);

            auto lufsOf = [] (double z) { return z > 0.0 ? -0.691 + 10.0 * std::log10 (z) : -1000.0; };

            // Porta absoluta: ignora o silencio (abaixo de -70 LUFS).
            double sum = 0.0;
            int n = 0;

            for (double z : blocks)
                if (lufsOf (z) > -70.0) { sum += z; ++n; }

            if (n == 0)
                return r;

            // Porta relativa: ignora os trechos 10 LU abaixo da media (intros e finais baixinhos).
            const double relative = lufsOf (sum / n) - 10.0;
            double sum2 = 0.0;
            int n2 = 0;

            for (double z : blocks)
                if (lufsOf (z) > -70.0 && lufsOf (z) > relative) { sum2 += z; ++n2; }

            if (n2 > 0)
                r.lufs = lufsOf (sum2 / n2);

            return r;
        }

        double rate;
        int numChannels;
        Biquad shelf[2], highPass[2];
        int segmentLength = 4410, count = 0;
        double current = 0.0, peak = 0.0;
        std::vector<double> segments;
    };
}

Result measure (const juce::AudioBuffer<float>& b, double sampleRate)
{
    Meter m (sampleRate, b.getNumChannels());
    m.add (b, b.getNumSamples());
    return m.finish();
}

Result measureFile (const juce::File& track)
{
    juce::AudioFormatManager formats;
    registerAudioFormats (formats);
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (track));

    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return {};

    Meter m (reader->sampleRate, (int) reader->numChannels);
    juce::AudioBuffer<float> buf (2, 65536);

    for (juce::int64 pos = 0; pos < reader->lengthInSamples; pos += buf.getNumSamples())
    {
        if (juce::Thread::currentThreadShouldExit())
            return {};

        const int n = (int) juce::jmin ((juce::int64) buf.getNumSamples(), reader->lengthInSamples - pos);
        buf.clear();
        reader->read (&buf, 0, n, pos, true, true);
        m.add (buf, n);
    }

    return m.finish();
}

double gainDbFor (const Result& r)
{
    if (! r.valid())
        return 0.0;

    double g = juce::jlimit (minGainDb, maxGainDb, targetLufs - r.lufs);

    // O pico, ja com o ganho, nao passa de -1 dB.
    const double peakDb = juce::Decibels::gainToDecibels (r.peak, -200.0);
    return juce::jmin (g, peakCeilingDb - peakDb);
}

void analyse (const juce::File& track, std::function<void (Result)> done)
{
    pool().addJob ([track, done]
    {
        const SlowLog::Background working ("medir o volume de " + track.getFileName());
        const auto r = measureFile (track);

        if (r.valid())
        {
            const juce::ScopedLock sl (storeLock);
            file().setValue (keyFor (track), juce::String (r.lufs, 2) + ";" + juce::String (r.peak, 6));
        }

        juce::MessageManager::callAsync ([done, r] { if (done) done (r); });
    });
}

void remember (const juce::File& track, const Result& r)
{
    if (! r.valid())
        return;

    const juce::ScopedLock sl (storeLock);
    file().setValue (keyFor (track), juce::String (r.lufs, 2) + ";" + juce::String (r.peak, 6));
}

bool cached (const juce::File& track, Result& out)
{
    const juce::ScopedLock sl (storeLock);
    const auto v = juce::StringArray::fromTokens (file().getValue (keyFor (track)), ";", "");

    if (v.size() != 2)
        return false;

    out.lufs = v[0].getDoubleValue();
    out.peak = v[1].getDoubleValue();
    return out.valid();
}

void shutdown()
{
    pool().removeAllJobs (true, 3000);
    const juce::ScopedLock sl (storeLock);

    if (store != nullptr)
        store->saveIfNeeded();

    store.reset();
}

bool enabled()                  { return autoGainOn.load(); }
void setEnabled (bool on)       { autoGainOn.store (on); }
float masterLevelGain()         { return masterGain.load(); }
void setMasterLevelDb (int db)  { masterGain.store (juce::Decibels::decibelsToGain ((float) juce::jlimit (-12, 0, db))); }
}

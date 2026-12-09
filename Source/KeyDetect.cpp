#include "KeyDetect.h"
#include "SlowLog.h"
#include "AudioFormats.h"
#include "Settings.h"

namespace cafdj::KeyDetect
{
namespace
{
    std::unique_ptr<juce::PropertiesFile> store;
    juce::CriticalSection storeLock;

    juce::PropertiesFile& file()
    {
        if (store == nullptr)
        {
            auto f = Settings::dataFolder().getChildFile ("tons.xml");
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
        return juce::String::toHexString (track.getFullPathName().toLowerCase().hashCode64());
    }

    juce::ThreadPool& pool()
    {
        static juce::ThreadPool p (juce::ThreadPoolOptions{}.withThreadName ("CAF-DJ tom").withNumberOfThreads (1));
        return p;
    }

    // Perfis de Krumhansl e Kessler: o peso de cada nota num tom maior e num menor (a partir da tonica).
    constexpr double majorProfile[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    constexpr double minorProfile[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    const char* const noteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    double correlation (const double* chroma, const double* profile, int tonic)
    {
        double meanC = 0.0, meanP = 0.0;

        for (int i = 0; i < 12; ++i)
        {
            meanC += chroma[i];
            meanP += profile[i];
        }

        meanC /= 12.0;
        meanP /= 12.0;
        double num = 0.0, dc = 0.0, dp = 0.0;

        for (int i = 0; i < 12; ++i)
        {
            const double c = chroma[(i + tonic) % 12] - meanC;
            const double p = profile[i] - meanP;
            num += c * p;
            dc += c * c;
            dp += p * p;
        }

        return dc > 0.0 && dp > 0.0 ? num / std::sqrt (dc * dp) : 0.0;
    }
}

juce::String analyseNow (const juce::File& track)
{
    juce::AudioFormatManager formats;
    registerAudioFormats (formats);
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (track));

    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return {};

    const double rate = reader->sampleRate;
    const auto length = reader->lengthInSamples;

    // Pula a introducao (ate 30 s, ou 10% da faixa) e ouve ate 2 minutos.
    const auto start = (juce::int64) juce::jmin (30.0 * rate, 0.1 * (double) length);
    const auto end = juce::jmin (length, start + (juce::int64) (120.0 * rate));

    constexpr int order = 14, size = 1 << order, hop = size / 2;
    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann, false);
    std::vector<float> frame ((size_t) size * 2);
    juce::AudioBuffer<float> in (2, size);
    double chroma[12] = {};

    // Cada faixa de frequencia vai para a sua nota (de 80 Hz a 1760 Hz: do Mi grave ao La agudo).
    std::vector<int> binNote ((size_t) size / 2, -1);

    for (int k = 1; k < size / 2; ++k)
    {
        const double f = k * rate / size;

        if (f >= 80.0 && f <= 1760.0)
        {
            const double midi = 69.0 + 12.0 * std::log2 (f / 440.0);
            const double nearest = std::round (midi);

            if (std::abs (midi - nearest) < 0.4)        // longe do meio entre duas notas
                binNote[(size_t) k] = ((int) nearest % 12 + 12) % 12;
        }
    }

    for (auto pos = start; pos + size <= end; pos += hop)
    {
        in.clear();
        reader->read (&in, 0, size, pos, true, true);

        for (int i = 0; i < size; ++i)
            frame[(size_t) i] = 0.5f * (in.getSample (0, i) + in.getSample (juce::jmin (1, in.getNumChannels() - 1), i));

        window.multiplyWithWindowingTable (frame.data(), (size_t) size);
        fft.performFrequencyOnlyForwardTransform (frame.data(), true);

        // Cromagrama deste trecho, normalizado: os trechos altos nao mandam mais que os outros.
        double c[12] = {};

        for (int k = 1; k < size / 2; ++k)
            if (binNote[(size_t) k] >= 0)
                c[binNote[(size_t) k]] += frame[(size_t) k];

        double peak = 0.0;

        for (double v : c)
            peak = juce::jmax (peak, v);

        if (peak <= 1.0e-6)
            continue;       // silencio

        for (int i = 0; i < 12; ++i)
            chroma[i] += c[i] / peak;
    }

    double best = -2.0;
    juce::String result;

    for (int tonic = 0; tonic < 12; ++tonic)
    {
        const double maj = correlation (chroma, majorProfile, tonic);
        const double min = correlation (chroma, minorProfile, tonic);

        if (maj > best) { best = maj; result = noteNames[tonic]; }
        if (min > best) { best = min; result = juce::String (noteNames[tonic]) + "m"; }
    }

    return best > 0.2 ? result : juce::String();
}

void analyse (const juce::File& track, std::function<void (juce::String)> done)
{
    pool().addJob ([track, done]
    {
        const SlowLog::Background working ("detectar o tom de " + track.getFileName());
        const auto key = analyseNow (track);

        if (key.isNotEmpty())
        {
            const juce::ScopedLock sl (storeLock);
            file().setValue (keyFor (track), key);
        }

        juce::MessageManager::callAsync ([done, key] { if (done) done (key); });
    });
}

void remember (const juce::File& track, const juce::String& key)
{
    if (key.isEmpty())
        return;

    const juce::ScopedLock sl (storeLock);
    file().setValue (keyFor (track), key);
}

juce::String cached (const juce::File& track)
{
    const juce::ScopedLock sl (storeLock);
    return file().getValue (keyFor (track));
}

void shutdown()
{
    pool().removeAllJobs (true, 3000);
    const juce::ScopedLock sl (storeLock);

    if (store != nullptr)
        store->saveIfNeeded();

    store.reset();
}
}

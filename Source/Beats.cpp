#include "AudioFormats.h"
#include "Beats.h"
#include "Settings.h"
#include "BPMDetect.h"

namespace cafdj::Beats
{
namespace
{
    std::unique_ptr<juce::PropertiesFile> store;

    juce::PropertiesFile& file()
    {
        if (store == nullptr)
        {
            auto f = Settings::dataFolder().getChildFile ("batidas.xml");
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
        static juce::ThreadPool p (juce::ThreadPoolOptions{}.withThreadName ("CAF-DJ BPM").withNumberOfThreads (1));
        return p;
    }

}

/** Le ate 3 minutos da faixa e calcula BPM e ancora. */
TrackBeats analyseNow (const juce::File& track, double knownBpm)
    {
        TrackBeats result;
        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (track));

        if (reader == nullptr || reader->sampleRate <= 0.0)
            return result;

        const int rate = juce::roundToInt (reader->sampleRate);
        const auto total = juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 180.0));
        soundtouch::BPMDetect detector (2, rate);

        constexpr int block = 8192;
        juce::AudioBuffer<float> buf (2, block);
        std::vector<float> interleaved ((size_t) block * 2);

        for (juce::int64 pos = 0; pos < total; pos += block)
        {
            const int n = (int) juce::jmin ((juce::int64) block, total - pos);
            buf.clear();
            reader->read (&buf, 0, n, pos, true, true);

            for (int i = 0; i < n; ++i)
            {
                interleaved[(size_t) i * 2]     = buf.getSample (0, i);
                interleaved[(size_t) i * 2 + 1] = buf.getSample (1, i);
            }

            detector.inputSamples (interleaved.data(), n);
        }

        double bpm = knownBpm > 0.0 ? knownBpm : (double) detector.getBpm();

        if (bpm <= 0.0)
            return result;

        // Faixa comum de musica de pista; fora disso, provavelmente pegou o dobro ou a metade.
        // (O BPM da tag do arquivo e respeitado como esta.)
        if (knownBpm <= 0.0)
        {
            while (bpm < 70.0)  bpm *= 2.0;
            while (bpm > 180.0) bpm *= 0.5;
        }

        result.bpm = bpm;

        // Ancora: a "fase" media das batidas encontradas (media circular, pesada pela forca).
        const int maxBeats = 2048;
        std::vector<float> pos ((size_t) maxBeats), strength ((size_t) maxBeats);
        const int found = detector.getBeats (pos.data(), strength.data(), maxBeats);
        const double period = 60.0 / bpm;
        double sx = 0.0, sy = 0.0;

        for (int i = 0; i < found; ++i)
        {
            const double angle = juce::MathConstants<double>::twoPi * std::fmod ((double) pos[(size_t) i], period) / period;
            sx += strength[(size_t) i] * std::cos (angle);
            sy += strength[(size_t) i] * std::sin (angle);
        }

        if (found > 0 && (std::abs (sx) + std::abs (sy)) > 0.0)
        {
            double phase = std::atan2 (sy, sx) / juce::MathConstants<double>::twoPi;

            if (phase < 0.0)
                phase += 1.0;

            result.anchor = phase * period;
        }

        return result;
}

bool load (const juce::File& track, TrackBeats& out)
{
    const auto value = file().getValue (keyFor (track));

    if (value.isEmpty())
        return false;

    auto parts = juce::StringArray::fromTokens (value, ";", "");

    if (parts.size() < 2)
        return false;

    out.bpm = parts[0].getDoubleValue();
    out.anchor = parts[1].getDoubleValue();
    out.fromTap = parts.size() > 2 && parts[2] == "tap";
    return out.known();
}

void save (const juce::File& track, const TrackBeats& b)
{
    if (! b.known())
        return;

    file().setValue (keyFor (track), juce::String (b.bpm, 3) + ";" + juce::String (b.anchor, 4) + ";" + (b.fromTap ? "tap" : "auto"));
}

void shutdown()
{
    pool().removeAllJobs (true, 2000);

    if (store != nullptr)
        store->saveIfNeeded();

    store.reset();
}

void analyse (const juce::File& track, double knownBpm, std::function<void (TrackBeats)> done)
{
    pool().addJob ([track, knownBpm, done]
    {
        auto result = analyseNow (track, knownBpm);
        juce::MessageManager::callAsync ([done, result] { if (done) done (result); });
    });
}

double secondsToNextBeat (double position, const TrackBeats& beats, double currentBpm, double lateTolerance)
{
    if (! beats.known() || currentBpm <= 0.0)
        return -1.0;

    const double period = beats.period();
    double phase = std::fmod (position - beats.anchor, period);

    if (phase < 0.0)
        phase += period;

    const double speed = currentBpm / beats.bpm;

    if (phase / speed < lateTolerance)
        return 0.0;

    return (period - phase) / speed;
}

juce::String bpmText (double bpm)
{
    if (bpm <= 0.0)
        return "BPM desconhecido";

    const double rounded = std::round (bpm * 10.0) / 10.0;
    const bool whole = std::abs (rounded - std::round (rounded)) < 0.05;
    return juce::String (rounded, whole ? 0 : 1).replaceCharacter ('.', ',') + " BPM";
}
}

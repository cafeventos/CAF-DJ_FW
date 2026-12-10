#include "AudioFormats.h"
#include "SlowLog.h"
#include "Beats.h"
#include "Settings.h"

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
        // Prioridade baixa de proposito. Num HD que gira (nao SSD), analisar o BPM le o arquivo
        // inteiro, e isso disputava a cabeca do disco com a musica que ja esta tocando: no registro
        // do DJ, ler um trecho da musica chegou a levar 1,4 segundo e um deck falhou. Com prioridade
        // baixa o Windows poe a leitura da analise atras da leitura de quem esta tocando.
        static juce::ThreadPool p (juce::ThreadPoolOptions{}.withThreadName ("CAF-DJ BPM")
                                                            .withNumberOfThreads (1)
                                                            .withDesiredThreadPriority (juce::Thread::Priority::low));
        return p;
    }

}

namespace
{
    constexpr double onsetBias = -0.0185;     // ajuste fino da ancora (medido com bumbos sinteticos)

    /** Envelope de ataques (onde o som "bate"): soma do aumento de energia em cada faixa de
        frequencia, quadro a quadro (fluxo espectral, em escala logaritmica). */
    struct Onsets
    {
        std::vector<float> env;
        double fps = 0.0;           // quadros por segundo
    };

    Onsets onsetsOf (juce::AudioFormatReader& reader, juce::int64 start, double seconds)
    {
        constexpr double targetRate = 11025.0;
        constexpr int fftOrder = 10, fftSize = 1 << fftOrder, hop = 128;

        Onsets out;
        const auto end = juce::jmin (reader.lengthInSamples, start + (juce::int64) (reader.sampleRate * seconds));

        if (end <= start || reader.sampleRate <= 0.0)
            return out;

        // 1. Mono, reamostrado a 11025 Hz.
        std::vector<float> mono;
        mono.reserve ((size_t) ((double) (end - start) * targetRate / reader.sampleRate) + 16);
        juce::LagrangeInterpolator interp;
        const double ratio = reader.sampleRate / targetRate;
        constexpr int block = 8192;
        juce::AudioBuffer<float> buf (2, block);
        std::vector<float> in ((size_t) block), res ((size_t) (block / ratio) + 16);

        for (juce::int64 pos = start; pos < end; pos += block)
        {
            const int n = (int) juce::jmin ((juce::int64) block, end - pos);
            buf.clear();
            reader.read (&buf, 0, n, pos, true, true);

            for (int i = 0; i < n; ++i)
                in[(size_t) i] = 0.5f * (buf.getSample (0, i) + buf.getSample (1, i));

            const int produced = (int) ((double) n / ratio);
            interp.process (ratio, in.data(), res.data(), produced, n, 0);
            mono.insert (mono.end(), res.begin(), res.begin() + produced);
        }

        float peak = 0.0f;
        for (auto v : mono) peak = juce::jmax (peak, std::abs (v));

        if (peak <= 1.0e-4f || mono.size() < (size_t) fftSize * 4)
            return out;

        // 2. Espectro a cada 128 amostras (janela de Hann de 1024), em escala logaritmica.
        juce::dsp::FFT fft (fftOrder);
        std::vector<float> window ((size_t) fftSize), frame ((size_t) fftSize * 2), previous ((size_t) fftSize / 2 + 1, 0.0f);

        for (int i = 0; i < fftSize; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) fftSize);

        const float scale = 1.0f / (peak * (float) fftSize * 0.5f);
        bool first = true;

        for (size_t pos = 0; pos + (size_t) fftSize <= mono.size(); pos += (size_t) hop)
        {
            std::fill (frame.begin(), frame.end(), 0.0f);

            for (int i = 0; i < fftSize; ++i)
                frame[(size_t) i] = mono[pos + (size_t) i] * window[(size_t) i];

            fft.performFrequencyOnlyForwardTransform (frame.data(), true);
            float flux = 0.0f;

            for (int k = 0; k <= fftSize / 2; ++k)
            {
                const float v = std::log1p (100.0f * frame[(size_t) k] * scale);

                if (! first)
                    flux += juce::jmax (0.0f, v - previous[(size_t) k]);

                previous[(size_t) k] = v;
            }

            if (! first)
                out.env.push_back (flux);

            first = false;
        }

        out.fps = targetRate / hop;

        // 3. Tira a "tendencia" (media de 1 segundo): sobram so os ataques.
        const int half = juce::roundToInt (out.fps * 0.5);
        std::vector<float> detrended (out.env.size());
        double sum = 0.0;
        int count = 0, lo = 0, hi = -1;

        for (int i = 0; i < (int) out.env.size(); ++i)
        {
            while (hi < juce::jmin ((int) out.env.size() - 1, i + half)) { sum += out.env[(size_t) ++hi]; ++count; }
            while (lo < i - half)                                      { sum -= out.env[(size_t) lo++]; --count; }
            detrended[(size_t) i] = juce::jmax (0.0f, out.env[(size_t) i] - (float) (sum / juce::jmax (1, count)));
        }

        out.env = std::move (detrended);
        return out;
    }

    /** BPM pela autocorrelacao do envelope, com o pente de 1, 2, 3 e 4 batidas (de 70 a 180).
        Devolve 0 se nao achar nada. */
    double tempoOf (const Onsets& o)
    {
        if (o.env.size() < 200 || o.fps <= 0.0)
            return 0.0;

        const int maxLag = (int) std::ceil (60.0 * o.fps / 70.0 * 4.0) + 2;
        const int n = (int) o.env.size();
        std::vector<double> ac ((size_t) maxLag + 1, 0.0);

        for (int lag = 1; lag <= maxLag && lag < n; ++lag)
        {
            double sum = 0.0;

            for (int i = 0; i + lag < n; ++i)
                sum += (double) o.env[(size_t) i] * o.env[(size_t) (i + lag)];

            ac[(size_t) lag] = sum;
        }

        auto at = [&ac] (double lag)
        {
            const int i = (int) lag;
            const double fr = lag - i;
            return i + 1 < (int) ac.size() ? (1.0 - fr) * ac[(size_t) i] + fr * ac[(size_t) (i + 1)] : 0.0;
        };

        auto score = [&] (double bpm)
        {
            const double lag = 60.0 * o.fps / bpm;
            return at (lag) + 0.5 * at (lag * 2.0) + 0.33 * at (lag * 3.0) + 0.25 * at (lag * 4.0);
        };

        double best = 0.0, bestScore = 0.0;

        for (double bpm = 70.0; bpm <= 180.0; bpm += 0.05)
        {
            const double sc = score (bpm);

            if (sc > bestScore) { bestScore = sc; best = bpm; }
        }

        if (bestScore <= 0.0)
            return 0.0;

        // Refina o pico em passos de 0,01.
        double refined = best, refinedScore = bestScore;

        for (double bpm = best - 0.06; bpm <= best + 0.06; bpm += 0.01)
            if (const double sc = score (bpm); sc > refinedScore) { refinedScore = sc; refined = bpm; }

        return refined;
    }

    /** Soma do envelope nas batidas de uma grade (BPM e fase em quadros), com interpolacao. */
    double gridSum (const Onsets& o, double periodFrames, double phase)
    {
        double sum = 0.0;
        const double last = (double) o.env.size() - 1.0;

        for (double t = phase; t < last; t += periodFrames)
        {
            const int i = (int) t;
            sum += o.env[(size_t) i] + (t - i) * (o.env[(size_t) (i + 1)] - o.env[(size_t) i]);
        }

        return sum;
    }

    /** Acerta o BPM fino e acha a fase: a grade que mais cai em cima dos ataques, em toda a faixa
        analisada (bem mais preciso que a autocorrelacao, que fica presa a quadros de 11,6 ms).
        Devolve a fase em quadros; bpm sai ajustado. */
    /** A fase (em quadros) em que a grade de um periodo mais cai em cima dos ataques; bestSum = a soma. */
    double bestPhaseFor (const Onsets& o, double periodFrames, double& bestSum)
    {
        double best = 0.0;
        bestSum = -1.0;

        for (double phase = 0.0; phase < periodFrames; phase += 0.25)
            if (const double sum = gridSum (o, periodFrames, phase); sum > bestSum) { bestSum = sum; best = phase; }

        return best;
    }

    double fitGrid (const Onsets& o, double& bpm, bool keepBpm)
    {
        auto bestPhaseFor = [&o] (double periodFrames, double& bestSum) { return cafdj::Beats::bestPhaseFor (o, periodFrames, bestSum); };

        double bestBpm = bpm, bestSum = -1.0;
        double phase = bestPhaseFor (60.0 * o.fps / bpm, bestSum);

        if (! keepBpm)
        {
            // Ate 0,6% para cada lado, em passos de 0,01 BPM.
            for (double b = bpm * 0.994; b <= bpm * 1.006; b += 0.01)
            {
                double sum = 0.0;
                const double ph = bestPhaseFor (60.0 * o.fps / b, sum);

                if (sum > bestSum) { bestSum = sum; bestBpm = b; phase = ph; }
            }

            bpm = bestBpm;
        }

        return phase;
    }

    /** BPM inteiro quando ele serve (0.78-beta3, pedido do DJ em 10/12). Musica feita no computador
        quase sempre tem BPM inteiro, e a analise fina dava, por exemplo, 133,1 numa faixa de 133: erro
        de medida, nao a musica. Se o inteiro mais perto (a ate 0,25 BPM) encaixa a grade nos ataques
        praticamente tao bem quanto o numero fino, fica o inteiro. Faixas editadas de verdade (123,35)
        continuam com o numero fino: nelas o inteiro escorrega e encaixa bem pior. */
    void preferInteger (const Onsets& o, double& bpm, double& phase)
    {
        const double whole = std::round (bpm);

        if (std::abs (whole - bpm) > 0.25 || std::abs (whole - bpm) < 1.0e-9)
            return;

        double fineSum = -1.0, wholeSum = -1.0;
        bestPhaseFor (o, 60.0 * o.fps / bpm, fineSum);
        const double wholePhase = bestPhaseFor (o, 60.0 * o.fps / whole, wholeSum);

        if (fineSum > 0.0 && wholeSum >= fineSum * 0.995)
        {
            bpm = whole;
            phase = wholePhase;
        }
    }

    /** Ancora em segundos, a partir da fase da grade (em quadros). */
    double anchorSeconds (const Onsets& o, double phaseFrames, double bpm, double offsetSeconds)
    {
        // O quadro k mede o aumento de energia entre as janelas k e k+1 (de 1024 amostras, a cada 128):
        // o ataque aparece quando ele entra na janela seguinte, perto do fim dela.
        constexpr double hopSeconds = 128.0 / 11025.0, windowSeconds = 1024.0 / 11025.0;
        const double seconds = offsetSeconds + (phaseFrames + 1.0) * hopSeconds + windowSeconds - hopSeconds * 0.5 + onsetBias;
        const double period = 60.0 / bpm;
        return std::fmod (std::fmod (seconds, period) + period, period);
    }

}

/** Le ate 3 minutos da faixa e calcula BPM e ancora.
    O BPM vem do envelope de ataques de todas as frequencias (o detector antigo, do SoundTouch,
    se guiava mais pelo grave e errava musicas com baixo sincopado, como freestyle e funk dos anos 80:
    "Show Me" das Cover Girls dava 101 em vez de 113). */
TrackBeats analyseNow (const juce::File& track, double knownBpm)
{
    TrackBeats result;
    juce::AudioFormatManager formats;
    registerAudioFormats (formats);
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (track));

    if (reader == nullptr || reader->sampleRate <= 0.0)
        return result;

    // Primeiro os 3 primeiros minutos. Se nao achar o andamento (introducao longa, faixa sem ataques
    // marcados no comeco), tenta de novo pelo meio da faixa.
    double offsetSeconds = 0.0;
    auto onsets = onsetsOf (*reader, 0, 180.0);
    double bpm = knownBpm > 0.0 ? knownBpm : tempoOf (onsets);

    if (knownBpm <= 0.0 && bpm <= 0.0 && reader->lengthInSamples > (juce::int64) (reader->sampleRate * 90.0))
    {
        offsetSeconds = (double) reader->lengthInSamples / reader->sampleRate * 0.33;
        onsets = onsetsOf (*reader, (juce::int64) (offsetSeconds * reader->sampleRate), 120.0);
        bpm = tempoOf (onsets);
    }

    if (bpm <= 0.0)
        return result;

    // Faixa comum de musica de pista; fora disso, provavelmente pegou o dobro ou a metade.
    // (O BPM da tag do arquivo e respeitado como esta.)
    if (knownBpm <= 0.0)
    {
        while (bpm < 70.0)  bpm *= 2.0;
        while (bpm > 180.0) bpm *= 0.5;
    }

    // O BPM da tag e so o ponto de partida: as tags quase sempre vem arredondadas ("123" numa faixa
    // de 123,35). Parece nada, mas em 2 minutos o grid ja fica 300 ms fora (mais de meia batida) e o
    // Sync desencontra no meio da mixagem. Entao o BPM fino (ate 0,6% para cada lado) vem da propria
    // musica; a tag so decide a "oitava" (o dobro ou a metade). Medido em faixas reais editadas.
    double phase = fitGrid (onsets, bpm, false);
    preferInteger (onsets, bpm, phase);
    result.bpm = bpm;
    result.anchor = anchorSeconds (onsets, phase, bpm, offsetSeconds);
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

    out.fromTap = parts.size() > 2 && parts[2] == "tap";

    // Analise do detector antigo (versoes ate a 0.72): analisa de novo, uma vez, com o novo.
    // O que o DJ acertou (tap, dobro, metade) fica como esta.
    // auto3 (0.73-teste13): o BPM da tag deixou de ser usado como esta (as tags vem arredondadas).
    // auto4 (0.78-beta3): BPM inteiro quando ele serve. Decisao do DJ (10/12): as analises automaticas
    // antigas sao refeitas uma vez (ao carregar no deck ou pelo Analisar faixa/pasta); o que o DJ
    // ajustou a mao fica. Caso real: uma faixa de 132 guardada como 133,1, e o Analisar pasta pulava.
    if (! out.fromTap && (parts.size() < 3 || parts[2] != "auto4"))
        return false;

    out.bpm = parts[0].getDoubleValue();
    out.anchor = parts[1].getDoubleValue();
    return out.known();
}

void save (const juce::File& track, const TrackBeats& b)
{
    if (! b.known())
        return;

    file().setValue (keyFor (track), juce::String (b.bpm, 3) + ";" + juce::String (b.anchor, 4) + ";" + (b.fromTap ? "tap" : "auto4"));
}

void saveRawForTests (const juce::File& track, const juce::String& text)
{
    file().setValue (keyFor (track), text);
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
        const SlowLog::Background working ("analisar o BPM de " + track.getFileName());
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

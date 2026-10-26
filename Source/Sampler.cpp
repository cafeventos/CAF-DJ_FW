#include "AudioFormats.h"
#include "Sampler.h"
#include "Settings.h"
#include "Speech.h"
#include "SoundTouch.h"
#include "Tags.h"
#include <set>

namespace cafdj
{
namespace
{
    Sampler* currentSampler = nullptr;

    // Lugares escolhidos pelo usuario: "nome do arquivo<TAB>lugar" por linha, nas configuracoes.
    std::map<juce::String, int> loadChoices()
    {
        std::map<juce::String, int> m;
        juce::StringArray lines;
        lines.addLines (Settings::samplerPads());

        for (auto& l : lines)
        {
            const auto name = l.upToFirstOccurrenceOf ("\t", false, false);
            const auto slot = l.fromFirstOccurrenceOf ("\t", false, false).getIntValue();

            if (name.isNotEmpty() && juce::isPositiveAndBelow (slot, Sampler::slots))
                m[name.toLowerCase()] = slot;
        }

        return m;
    }

    void saveChoices (const std::map<juce::String, int>& m)
    {
        juce::StringArray lines;

        for (auto& [name, slot] : m)
            lines.add (name + "\t" + juce::String (slot));

        Settings::setSamplerPads (lines.joinIntoString ("\n"));
    }

    // Loop e Sync: o nome do arquivo (minusculo) de cada som que tem a opcao ligada.
    std::set<juce::String> nameSet (const juce::String& text)
    {
        std::set<juce::String> names;
        juce::StringArray lines;
        lines.addLines (text);

        for (auto& l : lines)
            if (l.trim().isNotEmpty())
                names.insert (l.trim().toLowerCase());

        return names;
    }

    juce::String joinNames (const std::set<juce::String>& names)
    {
        juce::StringArray lines;

        for (auto& n : names)
            lines.add (n);

        return lines.joinIntoString ("\n");
    }

    /** BPM de um loop pela duracao: ele costuma ter 1, 2, 4, 8... batidas. Escolhe o que fica entre 80 e 160. */
    double bpmFromLength (double seconds)
    {
        if (seconds <= 0.05)
            return 0.0;

        for (double beats = 1.0; beats <= 128.0; beats *= 2.0)
        {
            const double bpm = beats * 60.0 / seconds;

            if (bpm >= 80.0 && bpm < 160.0)
                return bpm;
        }

        return 0.0;
    }

    /** O mesmo som, mais rapido (ratio > 1) ou mais lento, sem mudar o tom (SoundTouch).
        Loop: estica tres copias seguidas e fica com a do meio, para a volta do loop nao estalar. */
    juce::AudioBuffer<float> stretch (const juce::AudioBuffer<float>& in, double rate, double ratio, bool loop)
    {
        const int n = in.getNumSamples();
        const int outLength = juce::jmax (1, (int) std::round (n / ratio));
        const int copies = loop ? 3 : 1;

        soundtouch::SoundTouch st;
        st.setChannels (2);
        st.setSampleRate ((unsigned int) juce::roundToInt (rate));
        st.setTempo (ratio);

        std::vector<float> inter ((size_t) n * 2);

        for (int i = 0; i < n; ++i)
        {
            inter[(size_t) i * 2]     = in.getSample (0, i);
            inter[(size_t) i * 2 + 1] = in.getSample (juce::jmin (1, in.getNumChannels() - 1), i);
        }

        for (int c = 0; c < copies; ++c)
            st.putSamples (inter.data(), (unsigned int) n);

        st.flush();

        std::vector<float> all;
        std::vector<float> chunk (8192 * 2);

        for (;;)
        {
            const auto got = st.receiveSamples (chunk.data(), 8192);

            if (got == 0)
                break;

            all.insert (all.end(), chunk.begin(), chunk.begin() + (std::ptrdiff_t) got * 2);
        }

        const int total = (int) (all.size() / 2);
        const int from = loop ? outLength : 0;
        juce::AudioBuffer<float> out (2, outLength);
        out.clear();

        for (int i = 0; i < outLength && from + i < total; ++i)
        {
            out.setSample (0, i, all[(size_t) (from + i) * 2]);
            out.setSample (1, i, all[(size_t) (from + i) * 2 + 1]);
        }

        return out;
    }

    /** Andamento do som em relacao ao da faixa, entre 0,75 e 1,5 (128 com 64 vira o dobro). */
    double foldRatio (double r)
    {
        while (r < 0.75) r *= 2.0;
        while (r >= 1.5) r *= 0.5;
        return r;
    }
}

Sampler::Mode Sampler::mode()             { return (Mode) Settings::samplerMode(); }
void Sampler::setMode (Mode m)            { Settings::setSamplerMode ((int) m); }
bool Sampler::quantize()                  { return Settings::samplerQuantize(); }
void Sampler::setQuantize (bool on)       { Settings::setSamplerQuantize (on); }

bool Sampler::loopOf (const juce::File& f)    { return nameSet (Settings::samplerLoops()).count (f.getFileName().toLowerCase()) > 0; }
bool Sampler::syncOf (const juce::File& f)    { return nameSet (Settings::samplerSyncs()).count (f.getFileName().toLowerCase()) > 0; }

void Sampler::setLoop (const juce::File& f, bool on)
{
    auto names = nameSet (Settings::samplerLoops());
    if (on) names.insert (f.getFileName().toLowerCase()); else names.erase (f.getFileName().toLowerCase());
    Settings::setSamplerLoops (joinNames (names));
}

void Sampler::setSync (const juce::File& f, bool on)
{
    auto names = nameSet (Settings::samplerSyncs());
    if (on) names.insert (f.getFileName().toLowerCase()); else names.erase (f.getFileName().toLowerCase());
    Settings::setSamplerSyncs (joinNames (names));
}

Sampler* Sampler::current()     { return currentSampler; }

Sampler::Sampler()
{
    currentSampler = this;
    streamDelay.fill (-1);
    registerAudioFormats (formats);
    // Tom e volume voltam ao padrao sempre que o CAF-DJ abre (tom original, volume 80%).
    lastVolume = volume.load();
    diskThread.startThread (juce::Thread::Priority::high);
}

Sampler::~Sampler()
{
    if (currentSampler == this)
        currentSampler = nullptr;

    syncPool.removeAllJobs (true, 3000);

    {
        const juce::SpinLock::ScopedLockType sl (lock);

        for (auto& s : sounds)
            if (s.stream != nullptr)
                s.stream->setSource (nullptr);
    }

    diskThread.stopThread (2000);
}

juce::File Sampler::folder() const
{
    return Settings::musicFolder().getChildFile ("Samples");
}

//==============================================================================
juce::Array<juce::File> Sampler::folderFiles() const
{
    auto files = folder().findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false,
                                          "*.wav;*.mp3;*.flac;*.ogg;*.aif;*.aiff;*.m4a;*.aac;*.mp4;*.wma");
    std::sort (files.begin(), files.end(), [] (const juce::File& x, const juce::File& y)
               { return x.getFileName().compareNatural (y.getFileName()) < 0; });
    return files;
}

std::array<juce::File, Sampler::slots> Sampler::layout() const
{
    std::array<juce::File, slots> result;
    const auto files = folderFiles();
    const auto choices = loadChoices();
    juce::Array<juce::File> automatic;

    // Primeiro os sons com lugar escolhido...
    for (auto& f : files)
    {
        auto it = choices.find (f.getFileName().toLowerCase());

        if (it != choices.end() && result[(size_t) it->second] == juce::File())
            result[(size_t) it->second] = f;
        else
            automatic.add (f);
    }

    // ...depois os outros, nos lugares livres, em ordem alfabetica.
    int next = 0;

    for (auto& f : automatic)
    {
        while (next < slots && result[(size_t) next] != juce::File())
            ++next;

        if (next >= slots)
            break;

        result[(size_t) next] = f;
    }

    return result;
}

int Sampler::chosenSlot (const juce::File& f)
{
    const auto choices = loadChoices();
    auto it = choices.find (f.getFileName().toLowerCase());
    return it != choices.end() ? it->second : -1;
}

void Sampler::chooseSlot (const juce::File& f, int slot)
{
    auto choices = loadChoices();
    const auto key = f.getFileName().toLowerCase();

    // Um lugar, um som: quem estava ali volta para o automatico.
    for (auto it = choices.begin(); it != choices.end();)
    {
        if (it->first == key || (slot >= 0 && it->second == slot))
            it = choices.erase (it);
        else
            ++it;
    }

    if (juce::isPositiveAndBelow (slot, slots))
        choices[key] = slot;

    saveChoices (choices);
}

juce::String Sampler::slotName (int slot)
{
    return T ("Página ") + juce::String (slot / pageSize + 1) + ", pad " + juce::String (slot % pageSize + 1);
}

//==============================================================================
void Sampler::prepareSlot (Slot& s)
{
    if (s.stream != nullptr && preparedRate > 0.0)
        s.stream->prepareToPlay (preparedBlock, preparedRate);
}

int Sampler::reload()
{
    std::array<Slot, slots> fresh;
    int loaded = 0;
    const auto places = layout();

    for (int i = 0; i < slots; ++i)
    {
        if (places[(size_t) i] == juce::File())
            continue;

        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (places[(size_t) i]));

        if (reader == nullptr || reader->lengthInSamples <= 0)
            continue;

        auto& s = fresh[(size_t) i];
        s.name = places[(size_t) i].getFileNameWithoutExtension();
        s.fileName = places[(size_t) i].getFileName();
        s.rate = reader->sampleRate;
        s.loop = loopOf (places[(size_t) i]);
        s.sync = syncOf (places[(size_t) i]);

        // BPM do som: o da tag (como nos loops comprados), ou pela duracao.
        s.bpm = Tags::read (places[(size_t) i]).bpm;

        if (s.bpm <= 0.0)
            s.bpm = bpmFromLength ((double) reader->lengthInSamples / reader->sampleRate);

        if (reader->lengthInSamples <= (juce::int64) (reader->sampleRate * memoryLimitSeconds))
        {
            // Curto: fica todo na memoria.
            s.audio.setSize (2, (int) reader->lengthInSamples);
            reader->read (&s.audio, 0, (int) reader->lengthInSamples, 0, true, true);
        }
        else
        {
            // Longo (playback): toca do disco, com leitura antecipada.
            const double rate = reader->sampleRate;
            s.mono = reader->numChannels == 1;
            s.reader = std::make_unique<juce::AudioFormatReaderSource> (reader.release(), true);
            s.stream = std::make_unique<juce::AudioTransportSource>();
            s.reader->setLooping (s.loop);
            s.stream->setSource (s.reader.get(), 65536, &diskThread, rate, 2);
            prepareSlot (s);
        }

        ++loaded;
    }

    {
        const juce::SpinLock::ScopedLockType sl (lock);
        std::swap (sounds, fresh);
        streamDelay.fill (-1);
        ++generation;
    }

    // Os sons antigos sao apagados aqui, fora da trava do audio.
    for (auto& s : fresh)
        if (s.stream != nullptr)
            s.stream->setSource (nullptr);

    return loaded;
}

void Sampler::releaseFiles()
{
    std::array<Slot, slots> empty;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        std::swap (sounds, empty);
    }

    for (auto& s : empty)
        if (s.stream != nullptr)
            s.stream->setSource (nullptr);
}

bool Sampler::hasSound (int slot) const
{
    return juce::isPositiveAndBelow (slot, slots) && sounds[(size_t) slot].loaded();
}

juce::String Sampler::nameOf (int slot) const
{
    return juce::isPositiveAndBelow (slot, slots) ? sounds[(size_t) slot].name : juce::String();
}

bool Sampler::isPlaying (int slot) const
{
    if (! hasSound (slot))
        return false;

    const auto& s = sounds[(size_t) slot];
    return s.stream != nullptr ? (s.stream->isPlaying() || streamDelay[(size_t) slot] >= 0) : s.position >= 0.0;
}

juce::int64 Sampler::quantizeDelaySamples()
{
    if (! quantize() || secondsToNextBeat == nullptr || preparedRate <= 0.0)
        return 0;

    const double wait = secondsToNextBeat();
    return wait > 0.0 ? (juce::int64) std::round (wait * preparedRate) : 0;
}

void Sampler::trigger (int slot)
{
    startSound (slot);
}

void Sampler::startSound (int slot)
{
    if (! hasSound (slot))
        return;

    auto& s = sounds[(size_t) slot];
    const auto delay = quantizeDelaySamples();

    if (s.stream != nullptr)
    {
        s.stream->stop();
        s.stream->setPosition (0.0);

        if (delay <= 0)
        {
            s.stream->start();
            return;
        }

        const juce::SpinLock::ScopedLockType sl (lock);
        streamDelay[(size_t) slot] = delay;      // o audio da o start na batida
        return;
    }

    const juce::SpinLock::ScopedLockType sl (lock);
    s.position = 0.0;
    s.startDelay = delay;
}

void Sampler::press (int slot, bool shifted)
{
    switch (mode())
    {
        case Mode::hold:
            if (! shifted)
                startSound (slot);
            break;

        case Mode::stutter:
            if (shifted)
                stop (slot);         // no Stutter o pad sempre recomeca: Shift + pad e o jeito de parar
            else
                startSound (slot);
            break;

        case Mode::toggle:
        default:
            if (! shifted)
                toggle (slot);
            break;
    }
}

void Sampler::release (int slot)
{
    if (mode() == Mode::hold)
        stop (slot);
}

void Sampler::refreshOptions()
{
    const auto loops = nameSet (Settings::samplerLoops());
    const auto syncs = nameSet (Settings::samplerSyncs());
    const juce::SpinLock::ScopedLockType sl (lock);

    for (auto& s : sounds)
    {
        if (! s.loaded())
            continue;

        s.loop = loops.count (s.fileName.toLowerCase()) > 0;
        s.sync = syncs.count (s.fileName.toLowerCase()) > 0;

        if (s.reader != nullptr)
            s.reader->setLooping (s.loop);
    }
}

double Sampler::bpmOf (int slot) const
{
    return hasSound (slot) ? sounds[(size_t) slot].bpm : 0.0;
}

double Sampler::playLengthSeconds (int slot) const
{
    if (! hasSound (slot))
        return 0.0;

    const auto& s = sounds[(size_t) slot];

    if (s.stream != nullptr)
        return s.stream->getLengthInSeconds();

    return playBuffer (s).getNumSamples() / s.rate;
}

void Sampler::updateSync (double masterBpm)
{
    if (masterBpm <= 0.0)
        return;

    const int gen = generation.load();

    for (int i = 0; i < slots; ++i)
    {
        auto& s = sounds[(size_t) i];

        if (s.stream != nullptr || s.audio.getNumSamples() == 0 || ! s.sync || s.bpm <= 0.0 || s.syncBusy)
            continue;

        const double ratio = foldRatio (masterBpm / s.bpm);
        const bool haveStretch = s.synced.getNumSamples() > 0;

        // Ja esta no andamento certo (ou o som ja esta no BPM da faixa).
        if ((haveStretch && std::abs (ratio - s.syncedRatio) < 0.002) || (! haveStretch && std::abs (ratio - 1.0) < 0.002))
            continue;

        // Estica numa thread separada (ate 10 segundos de som: um instante) e troca na hora certa.
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            s.syncBusy = true;
        }

        auto source = std::make_shared<juce::AudioBuffer<float>> (s.audio);
        const double rate = s.rate;
        const bool loop = s.loop;

        syncPool.addJob ([this, i, gen, source, rate, ratio, loop]
        {
            auto result = std::abs (ratio - 1.0) < 0.002 ? juce::AudioBuffer<float>() : stretch (*source, rate, ratio, loop);
            const juce::SpinLock::ScopedLockType sl (lock);
            auto& slot = sounds[(size_t) i];

            if (generation.load() != gen)
                return;      // a pasta foi relida enquanto isso

            // Se estiver tocando, continua do mesmo ponto do som.
            const int oldLength = playBuffer (slot).getNumSamples();
            std::swap (slot.synced, result);
            slot.syncedRatio = ratio;
            slot.syncBusy = false;
            const int newLength = playBuffer (slot).getNumSamples();

            if (slot.position > 0.0 && oldLength > 0)
                slot.position *= (double) newLength / oldLength;
        });
    }
}

void Sampler::stop (int slot)
{
    if (! juce::isPositiveAndBelow (slot, slots))
        return;

    auto& s = sounds[(size_t) slot];

    if (s.stream != nullptr)
    {
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            streamDelay[(size_t) slot] = -1;
        }

        s.stream->stop();
        s.stream->setPosition (0.0);    // ja deixa o comeco pronto para a proxima vez
        return;
    }

    const juce::SpinLock::ScopedLockType sl (lock);
    s.position = -1.0;
    s.startDelay = 0;
}

void Sampler::toggle (int slot)
{
    if (isPlaying (slot))
        stop (slot);
    else
        trigger (slot);
}

//==============================================================================
int Sampler::soundsOnPage (int p) const
{
    int n = 0;

    for (int i = 0; i < pageSize; ++i)
        if (hasSound (p * pageSize + i))
            ++n;

    return n;
}

juce::String Sampler::changePage (int direction)
{
    const int p = (page() + direction + pages) % pages;
    currentPage.store (p);

    const int n = soundsOnPage (p);
    return T ("Sampler, página ") + juce::String (p + 1) + ": "
           + (n == 0 ? T ("vazia") : (n == 1 ? T ("1 som") : juce::String (n) + T (" sons")));
}

juce::String Sampler::pitchText() const
{
    const int s = semitones.load();

    if (s == 0)
        return T ("Tom do sampler original");

    return T ("Tom do sampler ") + (s > 0 ? "+" : "") + juce::String (s)
           + (std::abs (s) == 1 ? T (" semitom") : T (" semitons"));
}

juce::String Sampler::nudgePitch (int direction)
{
    semitones.store (juce::jlimit (-maxSemitones, maxSemitones, semitones.load() + direction));
    return pitchText();
}

juce::String Sampler::resetPitch()
{
    semitones.store (0);
    return pitchText();
}

juce::String Sampler::nudgeVolume (int direction)
{
    const float v = juce::jlimit (0.0f, 1.0f, std::round (volume.load() * 10.0f + (float) direction) / 10.0f);
    volume.store (v);
    return T ("Volume do sampler ") + juce::String (juce::roundToInt (v * 100.0f)) + "%";
}

//==============================================================================
void Sampler::prepareToPlay (int blockSize, double sampleRate)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    preparedBlock = juce::jmax (64, blockSize);
    preparedRate = sampleRate;
    streamBuffer.setSize (2, preparedBlock * 2);
    mixBuffer.setSize (2, preparedBlock * 2);
    interleaved.assign ((size_t) preparedBlock * 4, 0.0f);

    // Mudanca de tom sem mudar a velocidade (SoundTouch, licenca LGPL).
    pitchShifter = std::make_unique<soundtouch::SoundTouch>();
    pitchShifter->setChannels (2);
    pitchShifter->setSampleRate ((unsigned int) juce::roundToInt (sampleRate));
    pitchShifter->setPitchSemiTones (semitones.load());
    activePitch = semitones.load();
    pitchPrimed = false;

    for (auto& s : sounds)
        prepareSlot (s);
}

void Sampler::mixInto (juce::AudioBuffer<float>& out, int start, int n, int channels, double deviceRate)
{
    const juce::SpinLock::ScopedTryLockType sl (lock);

    if (! sl.isLocked() || deviceRate <= 0.0)
        return;

    if (mixBuffer.getNumSamples() < n)
        mixBuffer.setSize (2, n, false, false, true);

    mixBuffer.clear (0, n);
    bool anyPlaying = false;

    for (size_t idx = 0; idx < sounds.size(); ++idx)
    {
        auto& s = sounds[idx];

        // Som longo: vem do disco.
        if (s.stream != nullptr)
        {
            // Quantize: comeca na batida.
            if (streamDelay[idx] >= 0)
            {
                if (streamDelay[idx] >= n)
                {
                    streamDelay[idx] -= n;
                    continue;
                }

                streamDelay[idx] = -1;
                s.stream->start();
            }

            if (! s.stream->isPlaying() || preparedRate <= 0.0)
                continue;

            if (streamBuffer.getNumSamples() < n)
                streamBuffer.setSize (2, n, false, false, true);

            juce::AudioSourceChannelInfo info (&streamBuffer, 0, n);
            s.stream->getNextAudioBlock (info);

            for (int ch = 0; ch < 2; ++ch)
                mixBuffer.addFrom (ch, 0, streamBuffer, s.mono ? 0 : ch, 0, n);

            anyPlaying = true;
            continue;
        }

        if (s.position < 0.0)
            continue;

        // Quantize: ainda esperando a batida.
        if (s.startDelay >= n)
        {
            s.startDelay -= n;
            continue;
        }

        anyPlaying = true;
        const auto& audio = playBuffer (s);
        const int len = audio.getNumSamples();
        const double step = s.rate / deviceRate;
        int i = (int) s.startDelay;
        s.startDelay = 0;

        for (; i < n && len > 1; ++i)
        {
            // Loop: chegou no fim, volta ao comeco (sem perder a fracao, para nao desafinar).
            if (s.loop)
                while (s.position >= len)
                    s.position -= len;

            const int i0 = (int) s.position;
            int i1 = i0 + 1;

            if (i1 >= len)
            {
                if (! s.loop)
                {
                    s.position = -1.0;
                    break;
                }

                i1 = 0;      // a ultima amostra emenda na primeira
            }

            const float frac = (float) (s.position - i0);

            for (int ch = 0; ch < 2; ++ch)
            {
                const float a = audio.getSample (ch, i0), b = audio.getSample (ch, i1);
                mixBuffer.addSample (ch, i, a + (b - a) * frac);
            }

            s.position += step;
        }
    }

    // Tom: so passa pelo SoundTouch quando estiver fora do original.
    const int p = semitones.load();

    if (pitchShifter != nullptr && p != activePitch)
    {
        if (activePitch == 0)
        {
            pitchShifter->clear();
            pitchPrimed = false;
        }

        pitchShifter->setPitchSemiTones (p);
        activePitch = p;
    }

    if (pitchShifter != nullptr && activePitch != 0)
    {
        if ((int) interleaved.size() < n * 2)
            interleaved.resize ((size_t) n * 2);

        for (int i = 0; i < n; ++i)
        {
            interleaved[(size_t) i * 2]     = mixBuffer.getSample (0, i);
            interleaved[(size_t) i * 2 + 1] = mixBuffer.getSample (1, i);
        }

        pitchShifter->putSamples (interleaved.data(), (unsigned int) n);
        mixBuffer.clear (0, n);

        // Guarda uma folga antes de comecar a tirar o som, para nunca faltar no meio.
        if (! pitchPrimed && (int) pitchShifter->numSamples() >= n + 2048)
            pitchPrimed = true;

        if (pitchPrimed)
        {
            const int got = (int) pitchShifter->receiveSamples (interleaved.data(), (unsigned int) n);

            for (int i = 0; i < got; ++i)
            {
                mixBuffer.setSample (0, n - got + i, interleaved[(size_t) i * 2]);
                mixBuffer.setSample (1, n - got + i, interleaved[(size_t) i * 2 + 1]);
            }
        }
    }
    else if (! anyPlaying)
    {
        lastVolume = volume.load();
        return;
    }

    // Protecao: um valor invalido nao pode travar o sampler (nem o som das caixas).
    for (int ch = 0; ch < 2; ++ch)
    {
        const float* d = mixBuffer.getReadPointer (ch);

        for (int i = 0; i < n; ++i)
            if (! std::isfinite (d[i]))
            {
                mixBuffer.clear (0, n);

                if (pitchShifter != nullptr)
                    pitchShifter->clear();

                pitchPrimed = false;
                ch = 2;
                break;
            }
    }

    const float v = volume.load();

    for (int ch = 0; ch < juce::jmin (2, channels); ++ch)
        out.addFromWithRamp (ch, start, mixBuffer.getReadPointer (ch), n, lastVolume, v);

    lastVolume = v;
}
}

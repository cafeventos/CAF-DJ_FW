#include "DeckEngine.h"
#include "Settings.h"
#include "SlowLog.h"
#include <map>
#include <set>
#include "Tags.h"
#include "AudioFormats.h"
#include "Speech.h"
#include "Lang.h"
#include "KeyDetect.h"
#include "Queda.h"

namespace cafdj
{
DeckEngine::DeckEngine (juce::AudioFormatManager& formats, juce::TimeSliceThread& readAheadThread)
    : formatManager (formats), thread (readAheadThread)
{
    transport.addChangeListener (this);
    hotCues.fill (-1.0);
    updateGain();
    tempoStage.setKeyLock (Settings::keyLockOnStart());     // Config, secao Controladora
    tempoStage.setEffectSemitones (&effects.padFx2().pitchSemitonesRef());   // Pitch do PAD FX2
    effects.setBeatClock ([this]
    {
        // Beatgrid do PAD FX2: comeca na batida do grid, como no VirtualDJ (o metronomo faz a mesma conta).
        const auto b = getBeats();
        return b.known() && isPlaying() ? (getPosition() - b.anchor) / b.period()
                                        : std::numeric_limits<double>::quiet_NaN();
    });
}

DeckEngine::~DeckEngine()
{
    transport.removeChangeListener (this);
    transport.setSource (nullptr);
    soltaStems();
}

void DeckEngine::soltaStems()
{
    // So depois de o transporte soltar a fonte: o audio nao a usa mais.
    loop.setEnvolver (nullptr);
    loop.setStems (nullptr);
    stemsFonte.reset();
    stemsEstado.reset();
    stemsPreparando.store (false);
    effects.eqPlano().store (false);
}

void DeckEngine::carregaStems (const juce::File& voz, const juce::File& instrumental)
{
    if (stemsEstado != nullptr)
        stemsEstado->carregar (voz, instrumental);
}

bool DeckEngine::load (const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));

    if (reader == nullptr)
        return false;

    const double sourceRate = reader->sampleRate;

    endScrub();
    startWait.store (0.0);
    transport.stop();
    transport.setSource (nullptr);
    soltaStems();
    readAhead.reset();
    scratchHold = scratchTouchDown = scratchResume = spinning = motorOnly = handoffArmed = false;
    scratchPulses.clear();
    tempoStage.setSemitones (0);        // faixa nova no tom original (a trava de tom continua como estava)
    tempoStage.flush();
    loop.setFile (file);
    scrubber.setFile (file, formatManager);

    readerSource = std::make_unique<juce::AudioFormatReaderSource> (reader.release(), true);

    // Leitura antecipada de 4 segundos, feita fora da trava do audio: um disco lento faz no maximo
    // o deck falhar um instante, nunca trava o som todo nem a tela (ReadAhead.h).
    // Dez segundos de musica adiantada. Eram quatro, e quatro nao aguentaram a noite de 21/11 no HD
    // do DJ: leituras de ate 1,4 segundo, uma atras da outra, secaram a reserva e o deck falhou.
    readAhead = std::make_unique<ReadAheadSource> (readerSource.get(), thread, (int) (sourceRate * 10.0), 2);

    // Stems (beta6): cada faixa ganha o seu estado (vazio ate a janela pedir para carregar os stems);
    // sem stems, o som passa sem mudar nada. O loop guarda o trecho pelo mesmo caminho.
    stemsEstado = std::make_shared<Stems::Estado> (effects.eqDbRef (DeckEffects::high), effects.eqDbRef (DeckEffects::low),
                                                   effects.eqPlano());
    stemsFonte = std::make_unique<Stems::Fonte> (*readAhead, sourceRate, stemsEstado, true);
    loop.setEnvolver ([estado = stemsEstado, sourceRate] (juce::PositionableAudioSource& s, int saida) -> std::unique_ptr<juce::PositionableAudioSource>
    {
        return std::make_unique<Stems::Fonte> (s, sourceRate, estado, false, saida);
    });
    loop.setStems (stemsEstado);
    transport.setSource (stemsFonte.get(), 0, nullptr, sourceRate, 2);

    trackName = file.getFileNameWithoutExtension();
    currentFile = file;
    hotCues = HotCues::load (file);
    memorias = HotCues::loadMemorias (file);
    cuePoint = 0.0;

    // BPM e tom das tags do arquivo, e o BPM e grid guardados desta faixa (se ja foi analisada antes).
    tags = Tags::read (file);
    detectedKey = tags.key.isEmpty() ? KeyDetect::cached (file) : juce::String();
    TrackBeats b;
    Beats::load (file, b);

    // A correcao do DJ (tap, dobro, metade) vale mais; depois a tag do arquivo; depois a analise.
    if (b.known() && ! b.fromTap && tags.bpm > 0.0 && std::abs (b.bpm - tags.bpm) > 0.05)
        b = TrackBeats();       // a tag mudou ou a analise antiga discordava: analisa de novo com a tag
    beatBpm.store (b.bpm);
    beatAnchor.store (b.anchor);
    beatFromTap.store (b.fromTap);
    return true;
}

int DeckEngine::addMemoria (double inicio, double fim, bool& jaExistia)
{
    jaExistia = false;

    if (! isLoaded())
        return -1;

    inicio = juce::jlimit (0.0, juce::jmax (0.0, getLength()), inicio);

    for (size_t i = 0; i < memorias.size(); ++i)
        if (std::abs (memorias[i].inicio - inicio) < 0.05 && memorias[i].loop() == (fim > inicio))
        {
            jaExistia = true;
            return (int) i;
        }

    HotCues::Memoria m;
    m.inicio = inicio;
    m.fim = fim > inicio ? juce::jmin (fim, getLength()) : -1.0;
    auto pos = std::upper_bound (memorias.begin(), memorias.end(), m,
                                 [] (const HotCues::Memoria& a, const HotCues::Memoria& b) { return a.inicio < b.inicio; });
    const int index = (int) (pos - memorias.begin());
    memorias.insert (pos, m);
    HotCues::saveMemorias (currentFile, memorias);
    return index;
}

void DeckEngine::removeMemoria (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) memorias.size()))
        return;

    memorias.erase (memorias.begin() + index);
    HotCues::saveMemorias (currentFile, memorias);
}

void DeckEngine::unload()
{
    endScrub();
    startWait.store (0.0);
    transport.stop();
    transport.setSource (nullptr);
    soltaStems();
    loop.setFile ({});
    scrubber.setFile ({}, formatManager);
    autoGainDb.store (0.0f);
    readAhead.reset();
    readerSource.reset();
    trackName.clear();
    currentFile = juce::File();
    hotCues.fill (-1.0);
    memorias.clear();
    tags = TrackTags();
    detectedKey.clear();
    beatBpm.store (0.0);
    beatAnchor.store (0.0);
    metronome.store (false);
    cuePoint = 0.0;
}

void DeckEngine::setHotCue (int index, double seconds)
{
    if (! isLoaded() || ! juce::isPositiveAndBelow (index, HotCues::count))
        return;

    hotCues[(size_t) index] = juce::jlimit (0.0, juce::jmax (0.0, getLength()), seconds);
    HotCues::save (currentFile, hotCues);
}

void DeckEngine::clearHotCue (int index)
{
    if (! isLoaded() || ! juce::isPositiveAndBelow (index, HotCues::count))
        return;

    hotCues[(size_t) index] = -1.0;
    HotCues::save (currentFile, hotCues);
}

juce::String DeckEngine::setTrimKnob (double v)
{
    v = juce::jlimit (0.0, 1.0, v);
    trimKnob.store ((float) v);

    // Meio do knob (com uma folguinha) = 0 dB; esquerda ate -24 dB e, no fim, mudo; direita ate +9 dB.
    double db = 0.0;

    if (v < 0.01)
    {
        trimGain.store (0.0f);
        return tr (Txt::TrimMute);
    }

    if (v < 0.49)       db = -24.0 * (0.49 - v) / 0.48;
    else if (v > 0.51)  db = 9.0 * (v - 0.51) / 0.49;

    trimGain.store (juce::Decibels::decibelsToGain ((float) db));

    const int rounded = juce::roundToInt (db);
    return (rounded > 0 ? "+" : "") + juce::String (rounded) + " dB";
}

void DeckEngine::play()
{
    endScrub();     // qualquer comando encerra o arraste do jog; toca de onde a agulha esta

    if (! isLoaded())
        return;

    // Faixa que terminou: Play toca de novo a partir do cue (ou do comeco, se o cue ficou no fim).
    if (hasFinished())
        setPosition (restartPoint());

    startFresh();
}

void DeckEngine::startFresh()
{
    // Com a trava de tom, o SoundTouch continua sendo alimentado com o deck parado (silencio). Esse
    // silencio guardado saia antes da musica no Play: uns 40 a 55 ms de atraso (diagnosticos de
    // 24/11, 0.74-alpha1: todo Play que esperava a batida saia fora do tempo e a trava corrigia em
    // 2 s). O Play que avancava a agulha nao tinha o defeito porque o pulo limpava o SoundTouch.
    // Agora todo Play a partir do deck parado comeca limpo.
    if (! transport.isPlaying())
        tempoStage.flush();

    transport.start();
}

void DeckEngine::playAfter (double seconds)
{
    endScrub();

    if (! isLoaded())
        return;

    if (hasFinished())
        setPosition (restartPoint());

    // Menos de meio milissegundo nao vale a espera.
    if (seconds < 0.0005)
    {
        startWait.store (0.0);
        startFresh();
        return;
    }

    startWait.store (seconds);
}

void DeckEngine::playWhenOtherAt (const DeckEngine& other, double theirTarget, double seconds)
{
    waitTheirTarget.store (theirTarget);
    waitOther.store (&other);
    playAfter (seconds);

    if (startWait.load() <= 0.0)
        waitOther.store (nullptr);      // saiu na hora
}

void DeckEngine::audioBlockStarting (double blockSeconds)
{
    double falta = startWait.load();

    if (falta <= 0.0 || blockSeconds <= 0.0)
        return;

    // Esperando a agulha do outro deck (playWhenOtherAt): a conta e feita aqui, na thread do audio,
    // com a posicao do outro no comeco deste mesmo bloco - nada depende de quando a janela leu.
    if (const auto* o = waitOther.load())
    {
        if (o->transport.isPlaying())
        {
            const double resto = (waitTheirTarget.load() - o->getPosition()) / juce::jmax (0.01, o->getPlayRatio());

            // Chegou (ate meio bloco antes), ou o outro pulou para longe (mais de 2 s de espera): sai agora.
            if (resto <= blockSeconds * 0.5 || resto > 2.0)
            {
                if (startWait.compare_exchange_strong (falta, 0.0))
                {
                    waitOther.store (nullptr);
                    startFresh();
                }
            }
            else
            {
                startWait.compare_exchange_strong (falta, resto);   // so para contar quanto falta
            }

            return;
        }

        waitOther.store (nullptr);      // o outro parou: segue a contagem por tempo
    }

    // Solta no bloco cujo comeco cai mais perto da hora certa. compare_exchange: se a janela parou o
    // deck no meio da espera (stop zera a espera), a placa nao ressuscita o Play.
    if (falta <= blockSeconds * 0.5)
    {
        if (startWait.compare_exchange_strong (falta, 0.0))
            startFresh();
    }
    else
    {
        // Nunca chega a zero ou abaixo sem soltar o Play. Ate a teste28, quando a espera que faltava
        // ficava entre meio e um bloco, a conta passava para baixo de zero: o deck deixava de esperar
        // e o Play nao saia mais (24/11, 17:39:38: "esperou 72,0 ms", e dois segundos depois o B
        // ainda estava parado). Agora o Play sai no bloco seguinte, que e o mais perto da hora certa.
        const double resto = falta - blockSeconds;
        startWait.compare_exchange_strong (falta, resto > 0.0 ? resto : 1.0e-9);
    }
}

void DeckEngine::backspin()
{
    if (! isPlaying() || effects.isBackspinning())
        return;

    const double distance = effects.startBackspin (tempoRatio);
    transport.stop();
    // Depois do backspin, a faixa fica parada onde o "vinil" parou de girar.
    setPosition (getPosition() - distance);
}

void DeckEngine::brake()
{
    if (! isPlaying() || effects.isBackspinning() || tempoStage.isBraking())
        return;

    endScrub();
    loop.cancel();
    effects.startTail();                    // o eco acompanha a freada e continua depois
    tempoStage.startBrake (brakeSeconds);
}

bool DeckEngine::finishBrakeIfDone()
{
    if (! tempoStage.brakeFinished())
        return false;

    tempoStage.deixaOTransporteParar();     // sem isto, o stop() esperava ~1,3 s (veja o TempoSource)
    transport.stop();
    tempoStage.resetBrake();
    effects.endTail();
    return true;
}

void DeckEngine::stop()
{
    // Com trava de tom, o som ouvido vem uns milissegundos atras do leitor. Ao pausar, o deck fica
    // exatamente no ponto que se ouviu (antes, parado, a posicao descontava esse atraso de novo:
    // cada passo do jog andava para tras e o Cue marcava antes do ponto escolhido).
    // Parar no meio de um scratch: o disco nao "solta" depois.
    // Parar durante o Play que esperava a batida: ele nao sai mais.
    startWait.store (0.0);
    waitOther.store (nullptr);
    scratchHold = scratchTouchDown = scratchResume = spinning = motorOnly = handoffArmed = false;
    scratchPulses.clear();

    const bool wasPlaying = transport.isPlaying();
    const double heard = wasPlaying ? getPosition() : 0.0;
    const bool behind = wasPlaying && tempoStage.latencySeconds() > 0.0005 && ! loop.isActive();

    endScrub();
    tempoStage.deixaOTransporteParar();     // parar logo depois de uma freada: o stop() nao espera a toa
    transport.stop();

    if (behind)
    {
        moveNeedle (juce::jmax (0.0, heard));
        tempoStage.flush();
    }

    if (tempoStage.isBraking())
    {
        tempoStage.resetBrake();
        effects.endTail();
    }
}

float DeckEngine::getChannelGain() const
{
    const float trim = trimGain.load();
    return Loudness::enabled() ? trim * juce::Decibels::decibelsToGain (autoGainDb.load()) : trim;
}

void DeckEngine::scrubBy (double deltaSeconds)
{
    if (! isLoaded())
        return;

    if (! scrubbing)
    {
        const double here = getPosition();
        loop.cancel();
        transport.stop();
        scrubber.begin (here);
        scrubbing = true;
    }

    scrubber.moveTarget (deltaSeconds);
}

void DeckEngine::endScrub (bool atTarget)
{
    if (! scrubbing)
        return;

    const double at = scrubber.finish (atTarget);
    scrubbing = false;
    moveNeedle (juce::jlimit (0.0, juce::jmax (0.0, getLength()), at));

    // Outro comando no meio de um backspin solto: o giro acaba ali.
    if (spinning)
    {
        spinning = false;
        motorOnly = handoffArmed = false;
        scratchResume = false;
    }
}

double DeckEngine::recentScratchSpeed (double windowMs) const
{
    if (scratchPulses.empty())
        return 0.0;

    const double now = juce::Time::getMillisecondCounterHiRes();
    double sum = 0.0, first = now;

    for (const auto& p : scratchPulses)
        if (now - p.first <= windowMs)
        {
            sum += p.second;
            first = juce::jmin (first, p.first);
        }

    // Pelo menos 30 ms de conta (um pulso so nao vira uma velocidade absurda).
    return sum / (juce::jmax (30.0, now - first) / 1000.0);
}

void DeckEngine::startBackspinSpin (double speed)
{
    // Como o vinil com o motor ligado: a mao jogou o disco para tras e soltou. Ele continua voltando,
    // perde velocidade (6 velocidades por segundo: de 3 vezes para tras, meio segundo) e o motor o traz
    // de novo para a frente bem rapido. (Na teste12 eram 3 por segundo, e a volta ate a velocidade normal
    // tambem devagar: os voluntarios acharam longo, com um "vinil ligando" antes da musica.)
    startMotor (juce::jmax (-ScrubSource::maxSpeed, speed), 6.0, true);
}

void DeckEngine::startMotor (double speed, double accel, bool backspinGesture)
{
    // O disco solto e o "motor" que o leva a velocidade normal; quando chega, a faixa assume o som
    // (pre-posicionada um pouco adiante, para o disco ja ter lido o trecho: sem silencio na volta).
    spinning = true;
    motorOnly = ! backspinGesture;
    handoffArmed = false;
    scratchHold = false;
    scratchPulses.clear();
    scrubber.startSpin (speed, tempoRatio, accel);
}

void DeckEngine::scratchTouch (bool down)
{
    if (! isLoaded())
        return;

    hasTouchSensor = true;

    if (down)
    {
        scratchTouchDown = true;

        // A mao pegou o disco que voltava sozinho: ele para ali, e o scratch continua.
        if (spinning)
        {
            spinning = false;
            motorOnly = handoffArmed = false;
            scrubber.catchSpin();
            scratchHold = true;
            lastScratchMs = juce::Time::getMillisecondCounterHiRes();
            return;
        }

        // Mao em cima do disco tocando: ele para na hora, como um vinil segurado.
        if (! scratchHold)
        {
            scratchHold = true;
            scratchResume = transport.isPlaying() && ! scrubbing;
            scrubBy (0.0);
        }

        lastScratchMs = juce::Time::getMillisecondCounterHiRes();
        return;
    }

    scratchTouchDown = false;
    releaseScratch();
}

bool DeckEngine::startCensor()
{
    if (! isLoaded() || ! transport.isPlaying() || scrubbing || spinning)
        return false;

    scratchHold = true;
    scratchResume = true;
    scrubBy (0.0);
    return true;
}

void DeckEngine::endCensor (double resumeAt)
{
    // Sem passar pelo releaseScratch: la, soltar andando para tras na velocidade da musica viraria backspin.
    scratchHold = scratchTouchDown = false;
    scratchPulses.clear();
    const bool resume = scratchResume;
    scratchResume = false;
    setPosition (resumeAt);         // termina o arraste e poe a agulha onde a musica estaria

    if (resume)
        play();
}

void DeckEngine::scratchMove (double deltaSeconds)
{
    if (! isLoaded())
        return;

    if (spinning)
    {
        // FLX4: o jog solto continua girando e mandando pulsos; quem manda agora e o "motor".
        if (hasTouchSensor && ! scratchTouchDown)
            return;

        // Sem sensor de toque (Numark, RMX): mexer no jog e a mao pegando o disco de novo.
        spinning = false;
        motorOnly = handoffArmed = false;
        scrubber.catchSpin();
        scratchHold = true;
    }

    if (! scratchHold)
    {
        scratchHold = true;
        scratchResume = transport.isPlaying() && ! scrubbing;
    }

    // Mao parada em cima do jog (FLX4, DDJ-400): o tremor da mao manda um ou dois dentes de vez em
    // quando, e cada um tocava um pedacinho da musica (o "ruido" com o disco segurado). Movimentos
    // menores que 8 ms da musica em 150 ms sao tremor: somados, so andam quando passam disso.
    if (scratchTouchDown)
    {
        const double now = juce::Time::getMillisecondCounterHiRes();

        if (now - lastTremorMs > 150.0)
            tremor = 0.0;

        lastTremorMs = now;
        tremor += deltaSeconds;

        if (std::abs (tremor) < 0.008)
        {
            lastScratchMs = now;
            return;
        }

        deltaSeconds = tremor;
        tremor = 0.0;
    }

    ++handMoveCount;
    scrubBy (deltaSeconds);
    lastScratchMs = juce::Time::getMillisecondCounterHiRes();     // depois: parar o leitor pode demorar um pouco

    scratchPulses.emplace_back (lastScratchMs, deltaSeconds);

    while (! scratchPulses.empty() && lastScratchMs - scratchPulses.front().first > 250.0)
        scratchPulses.pop_front();
}

void DeckEngine::releaseScratch()
{
    if (! scratchHold)
        return;

    // Soltou girando para tras mais rapido que a musica (o gesto do backspin): o disco segue voltando
    // sozinho e so depois a musica segue. Antes, a musica voltava na hora e o backspin nao soava.
    if (scratchResume && scrubbing)
    {
        const double speed = recentScratchSpeed (hasTouchSensor ? 80.0 : 150.0);

        if (speed < -1.0 && Settings::jogBackspin())
        {
            startBackspinSpin (speed);
            return;
        }
    }

    if (scratchResume && scrubbing)
    {
        // Soltou o disco: a musica segue do ponto onde a mao deixou. O motor leva da velocidade da mao
        // ate a normal num instante (12 ms) e a faixa assume em seguida, sem o buraco de silencio que
        // havia enquanto o disco lia o trecho novo.
        startMotor (juce::jlimit (0.0, ScrubSource::maxSpeed, recentScratchSpeed (80.0)), 20.0, false);   // para tras: segue na hora
        return;
    }

    scratchHold = false;
    scratchPulses.clear();

    if (scratchResume)
    {
        scratchResume = false;
        endScrub (false);
        play();
    }
}

void DeckEngine::updateScrub()
{
    // Backspin: o disco solto voltando. Quando o motor o traz de volta a velocidade normal, a musica
    // segue dali (sem degrau: o giro ja esta tocando na velocidade normal nessa hora).
    if (spinning)
    {
        scrubber.keepWindow();

        // A faixa ja assumiu o som (no meio de um bloco, na amostra certa): acabou o giro.
        if (scrubber.handedOff())
        {
            spinning = motorOnly = handoffArmed = false;
            scratchResume = false;
            scrubbing = false;
            return;
        }

        if (scrubber.spinFinished())
        {
            const double now = juce::Time::getMillisecondCounterHiRes();

            if (! handoffArmed)
            {
                // A faixa espera 0,3 s adiante: o disco tem esse tempo para ler o trecho.
                const double at = scrubber.positionSeconds() + 0.3;

                if (at < getLength() - 0.5)
                {
                    moveNeedle (at);
                    tempoStage.flush();
                    transport.start();
                    scrubber.handOffAt (at);
                    handoffArmed = true;
                    handoffArmedMs = now;
                    return;
                }
            }
            else if (now - handoffArmedMs < 1500.0)
                return;

            // Perto do fim da faixa (ou a passagem nao veio): do jeito antigo.
            spinning = motorOnly = handoffArmed = false;
            scratchResume = false;
            endScrub (false);
            play();
        }

        return;
    }

    // Sem sensor de toque: o jog parado por meio segundo solta o disco. Se o ultimo movimento foi um
    // empurrao forte para tras (backspin), solta logo (0,12 s): o disco segue voltando sozinho.
    if (scratchHold && ! scratchTouchDown)
    {
        const double idle = juce::Time::getMillisecondCounterHiRes() - lastScratchMs;
        const bool flungBack = ! hasTouchSensor && scratchResume && Settings::jogBackspin()
                               && recentScratchSpeed (150.0 + idle) < -1.0;

        if (idle > 500.0 || (flungBack && idle > 120.0))
            releaseScratch();
    }

    // Segurando o disco tocando: o scratch continua ate soltar (nao para no alvo).
    if (scratchResume)
        return;

    // Chegou no alvo e o jog parou: o deck fica parado exatamente ali.
    if (scrubbing && scrubber.readyToStop())
        endScrub (true);
}

namespace
{
    /** Faixas ja preparadas (e onde o som comeca em cada uma), pelo caminho, tamanho e data. */
    struct WarmCache
    {
        juce::CriticalSection lock;
        std::map<juce::String, double> audioStart;      // -1 = preparada, inicio ainda nao calculado
        std::set<juce::String> busy;

        static juce::String keyOf (const juce::File& f)
        {
            return f.getFullPathName() + "|" + juce::String (f.getSize()) + "|" + juce::String (f.getLastModificationTime().toMilliseconds());
        }
    };

    WarmCache& warmCache()
    {
        static WarmCache c;
        return c;
    }

    juce::ThreadPool& warmPool()
    {
        static juce::ThreadPool p (juce::ThreadPoolOptions{}.withThreadName ("CAF-DJ preparar faixa").withNumberOfThreads (1));
        return p;
    }
}

void DeckEngine::shutdownWarmUp()
{
    warmPool().removeAllJobs (true, 3000);
}

bool DeckEngine::isWarm (const juce::File& file)
{
    auto& c = warmCache();
    const juce::ScopedLock sl (c.lock);
    return c.audioStart.count (WarmCache::keyOf (file)) > 0;
}

void DeckEngine::warmUp (const juce::File& file, std::function<void()> done)
{
    auto& c = warmCache();
    const auto key = WarmCache::keyOf (file);

    {
        const juce::ScopedLock sl (c.lock);

        if (c.audioStart.count (key) > 0 || c.busy.count (key) > 0)
        {
            if (done && c.busy.count (key) == 0)
                juce::MessageManager::callAsync (done);
            else if (done)
                Queda::depois (50, "Preparar faixa: esperar o outro pedido", [file, done] { warmUp (file, done); });   // outro pedido em andamento
            return;
        }

        c.busy.insert (key);
    }

    warmPool().addJob ([file, key, done]
    {
        const SlowLog::Background working ("preparar a faixa " + file.getFileName());
        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        // findAudioStart abre o arquivo (o MP3 e lido inteiro para achar a duracao) e guarda o inicio do som.
        findAudioStart (formats, file);
        Tags::read (file);

        auto& cache = warmCache();
        {
            const juce::ScopedLock sl (cache.lock);
            cache.busy.erase (key);

            // Nao cresce sem fim; a faixa que acabou de ser preparada fica (senao o Auto-CAF
            // pediria para prepara-la de novo a cada instante).
            const double start = cache.audioStart.count (key) > 0 ? cache.audioStart[key] : -1.0;

            if (cache.audioStart.size() > 400)
                cache.audioStart.clear();

            cache.audioStart[key] = start;
        }

        if (done)
            juce::MessageManager::callAsync (done);
    });
}

double DeckEngine::findAudioStart (juce::AudioFormatManager& formats, const juce::File& file)
{
    const auto key = WarmCache::keyOf (file);

    {
        auto& c = warmCache();
        const juce::ScopedLock sl (c.lock);

        if (auto it = c.audioStart.find (key); it != c.audioStart.end() && it->second >= 0.0)
            return it->second;
    }

    auto remember = [&key] (double seconds)
    {
        auto& c = warmCache();
        const juce::ScopedLock sl (c.lock);
        c.audioStart[key] = seconds;
        return seconds;
    };

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr || reader->sampleRate <= 0.0)
        return remember (0.0);

    // Procura nos primeiros 30 segundos o primeiro trecho de 10 ms com som (acima de -45 dB).
    const int window = juce::jmax (1, (int) (reader->sampleRate * 0.01));
    const auto limit = juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 30.0));
    const float threshold = juce::Decibels::decibelsToGain (-45.0f);
    juce::AudioBuffer<float> buf (2, window * 50);

    for (juce::int64 pos = 0; pos < limit; pos += buf.getNumSamples())
    {
        const int n = (int) juce::jmin ((juce::int64) buf.getNumSamples(), limit - pos);
        buf.clear();
        reader->read (&buf, 0, n, pos, true, true);

        for (int w = 0; w + window <= n; w += window)
            if (buf.getMagnitude (w, window) > threshold)
                return remember (juce::jmax (0.0, (double) (pos + w) / reader->sampleRate - 0.005));
    }

    return remember (0.0);
}

void DeckEngine::setPosition (double seconds)
{
    // Pulo (hot cue, por exemplo) no meio de um backspin solto: o motor esta ligado, a musica segue de la.
    const bool resumeAfterSpin = spinning;
    spinning = false;
    motorOnly = handoffArmed = false;

    if (scrubbing)
    {
        scrubber.finish (false);
        scrubbing = false;
    }

    if (resumeAfterSpin)
    {
        scratchResume = false;
        transport.start();
    }

    // Mudar a posicao da faixa sai do loop (ele fica guardado para o RELOOP).
    loop.cancel();
    moveNeedle (juce::jlimit (0.0, juce::jmax (0.0, getLength()), seconds));
    tempoStage.flush();     // com a trava de tom: o som antigo que estava no SoundTouch nao toca mais
}

void DeckEngine::moveNeedle (double seconds)
{
    transport.setPosition (seconds);
    // Depois de mudar, e nao antes: uma anotacao feita no meio do caminho fica com a contagem velha
    // e e recusada (o pior caso e a trava usar a leitura direta uma vez).
    needleMoves.fetch_add (1);
}

void DeckEngine::notePlayhead (juce::uint32 block, double atMs)
{
    // So a thread do audio escreve. A contagem par/impar (noteSeq) deixa quem le saber que pegou
    // uma anotacao inteira, e nao metade da velha com metade da nova.
    const auto moves = needleMoves.load();
    const double pos = getPosition();

    noteSeq.fetch_add (1);
    noteBlock.store (block);
    notePos.store (pos);
    noteAtMs.store (atMs);
    noteMoves.store (moves);
    noteSeq.fetch_add (1);
}

bool DeckEngine::notedPlayhead (juce::uint32& block, double& pos, double& atMs) const
{
    for (int tentativa = 0; tentativa < 4; ++tentativa)
    {
        const auto antes = noteSeq.load();

        if ((antes & 1u) != 0)
            continue;           // a placa esta escrevendo agora mesmo

        block = noteBlock.load();
        pos = notePos.load();
        atMs = noteAtMs.load();
        const auto moves = noteMoves.load();

        if (noteSeq.load() != antes)
            continue;

        // A agulha pulou depois da anotacao (Cue, hot cue): ela nao vale mais.
        return pos >= 0.0 && moves == needleMoves.load();
    }

    return false;
}

void DeckEngine::setVolume (float newVolume)
{
    volume = juce::jlimit (0.0f, 1.0f, newVolume);
    updateGain();
}

void DeckEngine::setCrossfadeGain (float gain)
{
    crossfadeGain = juce::jlimit (0.0f, 1.0f, gain);
    updateGain();
}

void DeckEngine::setTempoPercent (double percent)
{
    // Acima de 1.0 toca mais rapido. Neste prototipo o tom acompanha o tempo,
    // como num toca-discos; trava de tom (key lock) vem numa proxima etapa.
    tempoRatio = 1.0 + percent / 100.0;
    applyRatio();
}

void DeckEngine::updateGain()
{
    // O volume e o crossfader sao aplicados na mixagem (caixas). O fone recebe o som antes
    // deles, como num mixer de verdade: assim da para ouvir a proxima faixa com o fader baixo.
    masterGain.store (volume * crossfadeGain);
}

void DeckEngine::nudge (double percent)
{
    // Backspin solto: o jog girando sozinho nao empurra nada (quem manda e o "motor").
    if (spinning)
        return;

    // Jog da controladora: acelera ou freia um pouquinho, como empurrar o prato do vinil.
    if (percent != 0.0)
    {
        ++handMoveCount;

        // Para a trava do Sync: so o empurrao com a faixa tocando e ajuste fino (teste29).
        if (isPlaying() && ! scrubbing)
        {
            ++nudgeCount;
            nudgeSum += percent;
        }
    }

    pitchBend = juce::jlimit (-10.0, 10.0, pitchBend + percent);
    applyRatio();
}

void DeckEngine::decayNudge()
{
    if (std::abs (pitchBend) < 0.01)
    {
        if (std::abs (pitchBend) > 0.0)
        {
            pitchBend = 0.0;
            applyRatio();
        }

        return;
    }

    pitchBend *= 0.55;
    applyRatio();
}

bool DeckEngine::startCatchUp (double trackSeconds)
{
    if (std::abs (trackSeconds) < 0.001)
        return true;

    // Como empurrar o prato de leve, por pelo menos 0,4 s. Com Key Lock, ate 8% mais rapido (ou
    // mais lento) em ate 2 s. Sem Key Lock o empurrao muda a afinacao: ate 6%, em ate 3 s.
    // Mais longe que isso, pula direto para a batida certa. (Na teste11 o Key Lock ia ate 16%: o DJ
    // ouvia a faixa no ar dar uma acelerada grande antes de encaixar.)
    const bool locked = tempoStage.keyLock();
    return startGentleCatchUp (trackSeconds, locked ? 8.0 : 6.0, 0.4, locked ? 2.0 : 3.0);
}

bool DeckEngine::startGentleCatchUp (double trackSeconds, double maxPercent, double minSeconds, double maxSeconds)
{
    if (std::abs (trackSeconds) < 0.001)
        return true;

    double seconds = std::abs (trackSeconds) / (tempoRatio * maxPercent / 100.0);

    if (seconds > maxSeconds)
        return false;

    seconds = juce::jmax (minSeconds, seconds);
    catchUp = trackSeconds / (tempoRatio * seconds) * 100.0;
    catchUpEndMs = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
    applyRatio();
    return true;
}

void DeckEngine::stopCatchUp()
{
    if (catchUp == 0.0)
        return;

    catchUp = 0.0;
    catchUpEndMs = 0.0;
    applyRatio();
}

void DeckEngine::setSyncAdjust (double percent)
{
    if (catchUpEndMs > 0.0 && catchUp != 0.0)
        return;     // o "alcancar" do botao Sync termina primeiro

    if (std::abs (percent - catchUp) < 1.0e-9)
        return;

    catchUp = percent;
    catchUpEndMs = 0.0;
    applyRatio();
}

void DeckEngine::updateCatchUp()
{
    if (catchUp != 0.0 && catchUpEndMs > 0.0 && juce::Time::getMillisecondCounterHiRes() >= catchUpEndMs)
    {
        catchUp = 0.0;
        applyRatio();
    }
}

void DeckEngine::applyRatio()
{
    const double ratio = juce::jmax (0.05, tempoRatio * (1.0 + (pitchBend + catchUp) / 100.0));
    playRatio.store (ratio);
    tempoStage.setRatio (ratio);
}

void DeckEngine::setBeats (const TrackBeats& b)
{
    beatBpm.store (b.bpm);
    beatAnchor.store (b.anchor);
    beatFromTap.store (b.fromTap);

    if (b.known() && currentFile != juce::File())
        Beats::save (currentFile, b);
}

void DeckEngine::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (onPlayStateChanged)
        onPlayStateChanged();
}
}

#include "Controller.h"
#include "EscritaFundo.h"
#include "SlowLog.h"
#include "Settings.h"
#include "Speech.h"
#include "Lang.h"
#include "DeckEffects.h"

namespace cafdj
{
    /** Vinyl mode: quanto da faixa cada "dente" do jog anda. Um disco de 33 rpm da uma volta a cada 1,8 s. */
    constexpr double flx4SecondsPerTick = 1.8 / 720.0;     // DDJ-FLX4: 720 dentes por volta
    constexpr double otherSecondsPerTick = 0.01;           // as outras (Hercules, Mappers): como antes
    constexpr double numarkSecondsPerTick = 1.8 / 600.0;   // Numark Mixtrack Pro: 600 dentes por volta (como no Mixxx)

    /** Um disco de vinil a 33 rpm da uma volta em 1,8 s: cada dente do jog anda 1,8 s / dentes por volta. */
    double jogTickFor (const juce::String& model)
    {
        if (model == "Numark Mixtrack Pro")             return numarkSecondsPerTick;
        if (model == "Hercules DJControl Inpulse 500")  return 1.8 / 720.0;    // 720 dentes por volta (Mixxx)
        if (model == "Hercules DJControl Inpulse 300")  return 1.8 / 248.0;    // 248 dentes por volta (Mixxx)
        if (model == "Hercules DJControl Jogvision")    return 1.8 / 400.0;    // 400 dentes por volta (Mixxx)
        if (model == "Numark Mixtrack Pro FX")          return 1.8 / 1024.0;   // 1024 dentes por volta (Mixxx)
        if (model == "Pioneer DDJ-SB3")                 return 1.8 / 720.0;    // 720 dentes por volta (Mixxx)
        if (model == "Numark Mixtrack Platinum FX")     return 1.8 / 1024.0;   // como a Pro FX
        if (model == "Numark Mixtrack Platinum")        return 1.8 / 1240.0;   // 1240 dentes por volta (Mixxx)
        if (model == "Pioneer DDJ-REV1")                return 1.8 / 720.0;    // como a SB3
        if (model == "Numark Mixtrack Go")              return 1.8 / 242.0;    // 242 dentes por volta (Mixxx)
        if (model == "Numark Party Mix MKII")           return 1.8 / 300.0;    // 300 dentes por volta (Mixxx)
        if (model == "Pioneer DDJ-FLX10")               return 1.8 / 5760.0;   // 5760 dentes por volta (mapas da comunidade)
        if (model == "Pioneer DDJ-1000")                return 1.8 / 5760.0;   // o mesmo prato da FLX10 (a conferir)
        if (model == "Pioneer DDJ-RR")                  return 1.8 / 720.0;    // como a SB3 (a conferir)
        if (model == "Pioneer CDJ-350")                 return 1.8 / 2880.0;   // o jog manda velocidade, nao dentes (a conferir)
        return otherSecondsPerTick;
    }

namespace
{
    ControllerHub* currentHub = nullptr;

    /** Mesas de 4 decks virtuais: os decks 3 e 4 vem nos canais MIDI 3 e 4 (e os pads da SB3, no 10 e 11). */
    bool mandaDeck3ou4 (const juce::String& model, int status)
    {
        const int canal = status & 0x0F, tipo = status & 0xF0;

        // DDJ-FLX10 e DDJ-1000: decks 3 e 4 nos canais 3 e 4; os pads deles nos canais 12 a 15.
        if (model == "Pioneer DDJ-FLX10" || model == "Pioneer DDJ-1000")
            return ((tipo == 0x90 || tipo == 0xB0) && (canal == 2 || canal == 3))
                || (tipo == 0x90 && canal >= 11 && canal <= 14);

        if (model == "Pioneer DDJ-SB3" || model == "Pioneer DDJ-RR")
            return ((tipo == 0x90 || tipo == 0xB0) && (canal == 2 || canal == 3))
                || (tipo == 0x90 && (canal == 9 || canal == 10));

        if (model == "Numark Mixtrack Platinum" || model == "Numark Mixtrack Platinum FX")
            return (tipo == 0x90 || tipo == 0xB0) && (canal == 2 || canal == 3);

        return false;
    }

    constexpr double speechDelayMs = 400.0;     // fala quando o controle fica parado por este tempo
    constexpr int timerMs = 10;

    double nowMs()      { return juce::Time::getMillisecondCounterHiRes(); }

    juce::String deckLetter (int deck)  { return deck == 0 ? "A" : "B"; }

    // Mesma ordem do DeckEffects::Effect.
    constexpr int numFx = 7;
    /** Nome do efeito na ordem do Beat FX (a mesma do DeckEffects). */
    juce::String fxName (int i)         { return DeckEffects::nameOf ((DeckEffects::Effect) juce::jlimit (0, numFx - 1, i)); }

    // Knob de efeitos da Mixtrack Pro (beta4): as 9 posicoes na ordem das teclas 1 a 9 do modo Efeitos
    // do teclado. 0 a 6 = efeitos que ligam e desligam; 7 = Freada; 8 = Fade com filtro (acontecem uma vez).
    constexpr int knobPosicoes = 9, knobFreada = 7, knobFade = 8;
    constexpr int knobEfeito[7] = { DeckEffects::filter, DeckEffects::highPass, DeckEffects::echo, DeckEffects::reverb,
                                    DeckEffects::flanger, DeckEffects::phaser, DeckEffects::loopOut };

    // "4 batidas", "1 batida", "1/2 batida" (knob PARAM da RMX 2, tamanho do Auto Loop).
    juce::String textoDeBatidas (double beats)
    {
        if (beats >= 1.0)
        {
            const int n = juce::roundToInt (beats);
            return tr (n == 1 ? Txt::BeatOne : Txt::BeatsMany, n);
        }

        return tr (Txt::BeatFraction, "1/" + juce::String (juce::roundToInt (1.0 / beats)));
    }

    int efeitoDoKnob (int posicao)      { return posicao >= 0 && posicao < 7 ? knobEfeito[posicao] : -1; }

    juce::String nomeDoKnob (int posicao, const juce::String& deck)
    {
        if (posicao == knobFreada)  return tr (Txt::MapBrake, deck);
        if (posicao == knobFade)    return tr (Txt::MapFilterFade, deck);
        return fxName (efeitoDoKnob (posicao)) + " " + deck;
    }

    // Pads dos dois decks: status 0x97 (Deck A) e 0x99 (Deck B); com SHIFT, 0x98 e 0x9A.
    constexpr int padStatus[2] = { 0x97, 0x99 };
    constexpr int hotCueFirst = 0x00, beatJumpFirst = 0x20, samplerFirst = 0x30, beatLoopFirst = 0x60;
    // PAD FX1 (botao 0x1E): os pads mandam 0x10 a 0x17 (diagnostico do DJ, 23/11).
    constexpr int fxPadFirst = 0x10;
    constexpr int fxPadModeButton = 0x1E;
    // PAD FX2 (SHIFT + PAD FX1, botao 0x6B): os pads mandam 0x50 a 0x57, como nas outras paginas
    // "com SHIFT" (Keyboard 0x40, Beat Loop 0x60, Key Shift 0x70). Se a FLX4 mandar outra coisa
    // nesta pagina, o pad vale pela posicao (veja handlePad) e o numero fica no diagnostico.
    constexpr int fx2PadFirst = 0x50;
    constexpr int fx2PadModeButton = 0x6B;
    // Keyboard (SHIFT + HOT CUE, botao 0x69) e Key Shift (SHIFT + SAMPLER, botao 0x6F): pads 0x40 a 0x47 e
    // 0x70 a 0x77 ("List of MIDI messages" oficial da FLX4; 0.77-beta1, pedido do DJ em 07/12).
    constexpr int keyboardPadFirst = 0x40, keyboardModeButton = 0x69;
    constexpr int keyShiftPadFirst = 0x70, keyShiftModeButton = 0x6F;
    // Tons dos pads, como no rekordbox (manual da FLX4): fileira de cima +4 a +7, de baixo 0 a +3.
    constexpr int keyPadSemitones[8] = { 4, 5, 6, 7, 0, 1, 2, 3 };

    // O que cada pad do PAD FX1 faz, na ordem que o DJ escolheu (23/11). Os filtros LP e HP ficaram
    // de fora: a FLX4 tem um knob de filtro em cada canal. -1 = nao e um efeito do DeckEffects.
    enum FxPad { padEcho = 0, padReverb, padFlanger, padPhaser, padLoopOut, padBrake, padFilterFade, padBackspin };
    constexpr int fxPadEffect[8] = { DeckEffects::echo, DeckEffects::reverb, DeckEffects::flanger, DeckEffects::phaser,
                                     DeckEffects::loopOut, -1, -1, -1 };

    /** Pad do sampler: com "16 pads", os do Deck B tocam a pagina seguinte (pads 9 a 16). */
    // Pads do Deck B: 8 a 15 (o Sampler decide a pagina: a seguinte com "16 pads", ou a propria do Deck B).
    int samplerPad (int deck, int i)    { return deck == 1 ? i + 8 : i; }

    // Beat Jump em segundos (o CAF-DJ ainda nao detecta BPM): pads impares voltam, pares avancam.
    constexpr double jumpSeconds[8] = { -1.0, 1.0, -2.0, 2.0, -4.0, 4.0, -8.0, 8.0 };

    // Pads de loop, em segundos (o CAF-DJ ainda nao detecta BPM).
    constexpr double loopSeconds[8] = { 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0 };
}

ControllerHub* ControllerHub::current()     { return currentHub; }

ControllerHub::ControllerHub (ControllerActions actions, bool silentStart)
    : act (std::move (actions))
{
    currentHub = this;
    std::fill (&lastPadLights[0][0], &lastPadLights[0][0] + 64, -1);
    silentConnect = silentStart;
    scanDevices();
    silentConnect = false;
    startTimer (timerMs);
}

ControllerHub::~ControllerHub()
{
    stopTimer();
    disconnect (false);

    for (auto& o : others)
        closeOther (*o, false);

    others.clear();
    cancelPendingUpdate();

    if (currentHub == this)
        currentHub = nullptr;
}

//==============================================================================
void ControllerHub::scanDevices()
{
    const SlowLog::Scope slow ("procurar controladoras");

    // Outras controladoras (Numark, Hercules e as que tem mapeamento do usuario).
    {
        const auto available = juce::MidiInput::getAvailableDevices();

        for (auto it = others.begin(); it != others.end();)
        {
            bool stillThere = (*it)->simulated;

            for (auto& d : available)
                if (d.name == (*it)->name)
                    stillThere = true;

            if (! stillThere)
            {
                closeOther (**it, true);
                it = others.erase (it);
            }
            else
            {
                ++it;
            }
        }

        for (auto& d : available)
        {
            if (ControllerMap::isFlx4Family (d.name))
                continue;

            bool open = false;

            for (auto& o : others)
                if (o->name == d.name)
                    open = true;

            // Nao fica tentando de novo, a cada 2 segundos, uma entrada que o Windows recusou.
            auto failed = failedOpen.find (d.name);

            if (open || (failed != failedOpen.end() && nowMs() < failed->second))
                continue;

            // O arquivo de mapeamentos so e lido uma vez (e de novo quando o Mappers muda algo).
            auto cached = userMapCache.find (d.name);

            if (cached == userMapCache.end())
                cached = userMapCache.emplace (d.name, ControllerMap::hasUserMap (d.name)).first;

            if (ControllerMap::knownModel (d.name).isNotEmpty() || cached->second || d.name == learnDevice)
                openOther (d);
        }
    }

    // Ja conectada: confere se ainda esta la.
    if (input != nullptr)
    {
        bool stillThere = false;

        for (auto& d : juce::MidiInput::getAvailableDevices())
            if (d.name == connectedDevice)
                stillThere = true;

        if (! stillThere)
            disconnect (true);

        return;
    }

    for (auto& d : juce::MidiInput::getAvailableDevices())
    {
        if (! ControllerMap::isFlx4Family (d.name))
            continue;

        input = juce::MidiInput::openDevice (d.identifier, this);

        if (input == nullptr)
            continue;

        for (auto& o : juce::MidiOutput::getAvailableDevices())
            if (ControllerMap::isFlx4Family (o.name))
                output = juce::MidiOutput::openDevice (o.identifier);

        connectedDevice = d.name;
        flx4UserMap = buildMap (d.name);
        flx4State = {};
        input->start();

        // Ao conectar, a mesa informa a posicao de todos os controles: o CAF-DJ se ajusta
        // a ela em silencio, e so depois comeca a falar o que for mexido.
        quietUntil = nowMs() + 2000.0;
        shift[0] = shift[1] = false;
        msbValues.clear();
        std::fill (std::begin (lastLights), std::end (lastLights), -1);
        std::fill (&lastPadLights[0][0], &lastPadLights[0][0] + 64, -1);
        lastFxLight = -1;
        lastLoopLight[0] = lastLoopLight[1] = -1;
        sendKeepAlive();

        SlowLog::noteEvent ("controladora conectada: " + d.name);

        if (! silentConnect)
        {
            const auto modelo = ControllerMap::knownModel (d.name);
            // DDJ-FLX2 (0.77): mesmo caminho da FLX4, mas ainda sem teste de voluntario.
            announce (ControllerMap::isExperimental (modelo) ? tr (Txt::ControllerConnectedExperimental, modelo)
                                                            : tr (Txt::FlxConnected, modelo), false);
        }

        if (act.controllerConnected)
            act.controllerConnected();
        return;
    }
}

void ControllerHub::disconnect (bool speak)
{
    if (input != nullptr)
        input->stop();

    // Apaga as luzes ao sair.
    if (output != nullptr)
    {
        for (int deck = 0; deck < 2; ++deck)
        {
            for (int note : { 0x0B, 0x0C, 0x54, 0x10, 0x11, 0x4D })
                send (0x90 + deck, note, 0x00);

            for (int i = 0; i < 8; ++i)
                for (int layer = 0; layer < 2; ++layer)
                {
                    send (padStatus[deck] + layer, hotCueFirst + i, 0x00);
                    send (padStatus[deck] + layer, samplerFirst + i, 0x00);
                    send (padStatus[deck] + layer, fxPadFirst + i, 0x00);
                    send (padStatus[deck] + layer, fx2PadFirst + i, 0x00);
                }
        }

        send (0x94, 0x47, 0x00);
    }

    input.reset();
    output.reset();

    if (speak && connectedDevice.isNotEmpty())
        announce (tr (Txt::ControllerDisconnected), false);

    // So quando ela some de verdade (o fechar do programa nao conta).
    if (speak && connectedDevice.isNotEmpty())
        SlowLog::noteEvent ("controladora desconectada: " + connectedDevice);

    connectedDevice.clear();
}

//==============================================================================
void ControllerHub::handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message)
{
    // Chega numa thread do MIDI: guarda (com a hora da chegada) e trata na thread da interface.
    {
        const juce::ScopedLock sl (queueLock);
        queue.emplace_back (source, message);
        queue.back().second.setTimeStamp (juce::Time::getMillisecondCounterHiRes());
    }

    // Acorda a thread da interface na hora (antes, a mensagem esperava o timer, ate 10 ms).
    triggerAsyncUpdate();
}

void ControllerHub::processQueue()
{
    std::vector<std::pair<juce::MidiInput*, juce::MidiMessage>> messages;
    {
        const juce::ScopedLock sl (queueLock);
        messages.swap (queue);
    }

    for (auto& m : messages)
    {
        messageArrivedMs = m.second.getTimeStamp();
        handle (m.first, m.second);
    }
}

void ControllerHub::notePadHit()
{
    if (messageArrivedMs <= 0.0)
        return;

    const double wait = juce::jmax (0.0, nowMs() - messageArrivedMs);
    ++padHits;
    padWaitSumMs += wait;
    padWaitMaxMs = juce::jmax (padWaitMaxMs, wait);
}

void ControllerHub::timerCallback()
{
    // O computador dormiu ou hibernou (o relogio pulou mais de 20 s entre dois tiques de 10 ms).
    // A tela parada mais longa ja vista no lentidao.txt foi de 6 s: 20 s nao confunde as duas coisas.
    const auto wall = juce::Time::currentTimeMillis();

    if (lastTickWallMs > 0 && wall - lastTickWallMs > 20000)
        reconnectAfterSleep();

    lastTickWallMs = wall;

    processQueue();

    // Pad que parou o deck: anota quando o deck parou de fato. Se depois disso o deck voltou a tocar
    // por outro caminho (Play, Cue), o pad deixa de ser "o que toca de novo".
    for (int d = 0; d < 2; ++d)
    {
        if (padStop[d].pad < 0)
            continue;

        const bool playing = act.isPlaying && act.isPlaying (d);

        if (! playing)
            padStop[d].sawStopped = true;
        else if (padStop[d].sawStopped)
            padStop[d] = {};
    }

    runPendingLoads();
    runSyncHold();
    runHeld (flx4State);

    for (auto& o : others)
        runHeld (o->state);

    ++ticks;

    if (input != nullptr && ticks % (200 / timerMs) == 0)
        sendKeepAlive();

    if (ticks % (100 / timerMs) == 0)
    {
        updateLights (false);

        for (auto& o : others)
            updateOtherLights (*o, false);
    }

    if (ticks % (2000 / timerMs) == 0)
    {
        scanDevices();
        reopenSilentInputs();
    }

    flushSpeech();
}

void ControllerHub::reconnectAfterSleep()
{
    SlowLog::noteControl ("o computador dormiu: controladoras reabertas");
    SlowLog::noteEvent ("o computador dormiu: controladoras reabertas");
    const SlowLog::Scope slow ("reabrir as controladoras depois de o computador dormir");

    // Fecha tudo sem falar e abre de novo: a DDJ-FLX4 avisa "Controladora DDJ-FLX4 conectada", e as
    // outras que o CAF-DJ conhece tambem dizem o nome. Sem isto, depois da bateria acabar, so o volume
    // do fone funcionava (ele e da placa de som da mesa, nao do MIDI).
    if (input != nullptr)
    {
        input->stop();
        input.reset();
        output.reset();
        connectedDevice.clear();
    }

    // A saida (luzes) fica sem a mensagem de apagar: depois de dormir, a porta antiga pode nao responder.
    for (auto& o : others)
    {
        o->output.reset();
        closeOther (*o, false);
    }

    others.clear();
    failedOpen.clear();
    const juce::ScopedValueSetter<bool> s (silentConnect, false);
    scanDevices();
}

void ControllerHub::sendKeepAlive()
{
    // Mensagem descoberta pela comunidade do Mixxx: mantem a FLX4 ativa e pede a posicao dos controles.
    const juce::uint8 sysex[] = { 0x00, 0x40, 0x05, 0x00, 0x00, 0x04, 0x05, 0x00, 0x50, 0x02 };

    if (output != nullptr)
        output->sendMessageNow (juce::MidiMessage::createSysExMessage (sysex, (int) sizeof (sysex)));
}

void ControllerHub::send (int status, int data1, int data2)
{
    if (output != nullptr)
        output->sendMessageNow (juce::MidiMessage ((juce::uint8) status, (juce::uint8) data1, (juce::uint8) data2));
}

void ControllerHub::updateLights (bool force)
{
    if (output == nullptr)
        return;

    for (int deck = 0; deck < 2; ++deck)
    {
        const bool loaded  = act.isLoaded && act.isLoaded (deck);
        const bool playing = act.isPlaying && act.isPlaying (deck);
        const bool cueFone = act.isHeadphoneCue && act.isHeadphoneCue (deck);

        const int states[3] = { playing ? 0x7F : 0x00,
                                loaded && ! playing ? 0x7F : 0x00,
                                cueFone ? 0x7F : 0x00 };
        const int notes[3] = { 0x0B, 0x0C, 0x54 };

        for (int i = 0; i < 3; ++i)
        {
            int& last = lastLights[deck * 3 + i];

            if (force || last != states[i])
            {
                send (0x90 + deck, notes[i], states[i]);
                last = states[i];
            }
        }

        // Loop ligado: LOOP IN, LOOP OUT e RELOOP acesos.
        const int loopOn = act.isLoopActive && act.isLoopActive (deck) ? 0x7F : 0x00;

        if (force || lastLoopLight[deck] != loopOn)
        {
            for (int note : { 0x10, 0x11, 0x4D })
                send (0x90 + deck, note, loopOn);

            lastLoopLight[deck] = loopOn;
        }

        // Pads: hot cue marcado e sampler com som ficam acesos (tambem na camada do SHIFT).
        for (int i = 0; i < 8; ++i)
        {
            const int cueOn = act.hasHotCue && act.hasHotCue (deck, i) ? 0x7F : 0x00;
            const int smpOn = act.hasSample && act.hasSample (samplerPad (deck, i)) ? 0x7F : 0x00;

            if (force || lastPadLights[deck][i] != cueOn)
            {
                send (padStatus[deck], hotCueFirst + i, cueOn);
                send (padStatus[deck] + 1, hotCueFirst + i, cueOn);
                lastPadLights[deck][i] = cueOn;
            }

            if (force || lastPadLights[deck][8 + i] != smpOn)
            {
                send (padStatus[deck], samplerFirst + i, smpOn);
                send (padStatus[deck] + 1, samplerFirst + i, smpOn);
                lastPadLights[deck][8 + i] = smpOn;
            }

            // PAD FX1: aceso enquanto o efeito do pad esta ligado.
            const bool fxPadOn = fxPadEffect[i] >= 0 ? (act.isEffectOn && act.isEffectOn (deck, fxPadEffect[i]))
                               : i == padFilterFade ? (act.isFilterFading && act.isFilterFading (deck))
                               : false;
            const int fxOnLight = fxPadOn ? 0x7F : 0x00;

            if (force || lastPadLights[deck][16 + i] != fxOnLight)
            {
                send (padStatus[deck], fxPadFirst + i, fxOnLight);
                send (padStatus[deck] + 1, fxPadFirst + i, fxOnLight);
                lastPadLights[deck][16 + i] = fxOnLight;
            }

            // PAD FX2: aceso enquanto o efeito do pad esta ligado.
            const int fx2Light = act.isPadFx2On && act.isPadFx2On (deck, i) ? 0x7F : 0x00;

            if (force || lastPadLights[deck][24 + i] != fx2Light)
            {
                send (padStatus[deck], fx2PadFirst + i, fx2Light);
                send (padStatus[deck] + 1, fx2PadFirst + i, fx2Light);
                lastPadLights[deck][24 + i] = fx2Light;
            }
        }
    }

    // Luz do ON/OFF do Beat FX: acesa quando o efeito escolhido esta ligado.
    bool fxOn = false;

    if (act.isEffectOn)
        for (int d : beatFxDecks())
            fxOn = fxOn || act.isEffectOn (d, fxSelected);

    const int fxLight = fxOn ? 0x7F : 0x00;

    if (force || fxLight != lastFxLight)
    {
        send (0x94, 0x47, fxLight);
        send (0x94, 0x43, fxLight);
        lastFxLight = fxLight;
    }
}

//==============================================================================
void ControllerHub::say (const juce::String& key, const juce::String& text)
{
    if (text.isEmpty())
        return;

    auto& p = pendingSpeech[key];
    p.text = text;
    p.changedAt = nowMs();
}

void ControllerHub::sayTempo (const juce::String& key, const juce::String& text)
{
    say (key, text);
    tempoSpeech.insert (key);
}

void ControllerHub::sayAlways (const juce::String& key, const juce::String& text)
{
    say (key, text);
    alwaysSpeak.insert (key);
}

void ControllerHub::flushSpeech()
{
    const double now = nowMs();

    for (auto it = pendingSpeech.begin(); it != pendingSpeech.end();)
    {
        if (now - it->second.changedAt >= speechDelayMs)
        {
            // A posicao do jog e o BPM do fader de tempo tem opcao propria;
            // o resto segue "Falar o valor dos faders e knobs".
            const bool always = alwaysSpeak.count (it->first) > 0;
            const bool tempo = tempoSpeech.count (it->first) > 0;
            const bool allowed = always || (tempo ? Settings::speakTempoBpm() : Settings::controllerSpeech());

            if (now >= quietUntil && allowed)
                announce (it->second.text);

            alwaysSpeak.erase (it->first);
            tempoSpeech.erase (it->first);

            it = pendingSpeech.erase (it);
        }
        else
        {
            ++it;
        }
    }
}

int ControllerHub::combine14 (int status, int cc, int value, bool isLsb)
{
    const int msbCc = isLsb ? cc - 0x20 : cc;
    const int key = (status << 8) | msbCc;

    if (! isLsb)
    {
        msbValues[key] = value;
        return value << 7;
    }

    auto it = msbValues.find (key);
    return ((it != msbValues.end() ? it->second : 0) << 7) | value;
}

void ControllerHub::handle (juce::MidiInput* source, const juce::MidiMessage& m)
{
    SlowLog::lastAction() = juce::Time::getCurrentTime().formatted ("%H:%M:%S") + " controladora " + m.getDescription();
    // Qual controladora mandou?
    OtherDevice* other = nullptr;

    for (auto& o : others)
        if (o->input != nullptr && o->input.get() == source)
            other = o.get();

    process (other, source, m);
}

void ControllerHub::simulateMessage (const juce::String& deviceName, const juce::MidiMessage& m)
{
    messageArrivedMs = nowMs();
    OtherDevice* other = nullptr;

    if (ControllerMap::isFlx4Family (deviceName))
    {
        if (connectedDevice != deviceName)
        {
            connectedDevice = deviceName;
            flx4UserMap = buildMap (deviceName);
        }
    }
    else
    {
        for (auto& o : others)
            if (o->name == deviceName)
                other = o.get();

        if (other == nullptr)
        {
            auto dev = std::make_unique<OtherDevice>();
            dev->name = deviceName;
            dev->model = ControllerMap::knownModel (deviceName).isNotEmpty() ? ControllerMap::knownModel (deviceName) : deviceName;
            dev->map = buildMap (deviceName);
            dev->state.jogSecondsPerTick = jogTickFor (dev->model);
            dev->simulated = true;
            other = dev.get();
            others.push_back (std::move (dev));
        }
    }

    quietUntil = 0.0;
    process (other, nullptr, m);
}

void ControllerHub::flushSpeechForTests()
{
    for (auto& p : pendingSpeech)
        p.second.changedAt = -1.0e12;

    flushSpeech();
}

void ControllerHub::process (OtherDevice* other, juce::MidiInput* source, const juce::MidiMessage& m)
{
    if (m.isSysEx() || m.getRawDataSize() < 3)
        return;

    const auto* raw = m.getRawData();
    int status = raw[0];
    const int data1 = raw[1];
    int value = raw[2];

    if ((status & 0xF0) == 0x80)
    {
        status = 0x90 | (status & 0x0F);
        value = 0;
    }

    const int type = status & 0xF0;

    if (type != 0x90 && type != 0xB0)
        return;

    const juce::String deviceName = other != nullptr ? other->name : connectedDevice;
    auto& stats = midiStats[deviceName.isNotEmpty() ? deviceName : juce::String ("?")];
    ++stats.received;

    // Como chegou (o status original, com a nota desligada 0x80 do jeito que a mesa mandou): para o
    // diagnostico mostrar tambem o que o CAF-DJ ainda nao usa - um knob novo, uma pagina de pads.
    SlowLog::noteMidi (deviceName.isNotEmpty() ? deviceName : juce::String ("?"), raw[0], data1, raw[2]);
    stats.lastStatus = status; stats.lastData1 = data1; stats.lastValue = value;
    stats.sourceUnknown = other == nullptr && input.get() != source;

    // Mensagem com defeito: 5 em 10 s avisam o DJ com a frase dele (09/12), no maximo uma vez a cada 30 s.
    // Pelo menos uma delas tem que ter byte acima de 127: um canal que o mapa nao usa sozinho nao prova
    // defeito (um mapa da comunidade pode cobrir so parte da mesa), mas byte impossivel prova.
    auto contaDefeito = [this, &deviceName] (const char* motivo, bool byteInvalido)
    {
        auto& g = garbage[deviceName.isNotEmpty() ? deviceName : juce::String ("?")];
        const double now = nowMs();

        if (now - g.windowStart > 10000.0)
        {
            g.windowStart = now;
            g.count = 0;
            g.byteInvalido = false;
        }

        g.byteInvalido = g.byteInvalido || byteInvalido;

        if (++g.count >= 5 && g.byteInvalido && now - g.lastWarn > 30000.0)
        {
            g.lastWarn = now;
            g.count = 0;
            g.byteInvalido = false;
            SlowLog::noteEvent (juce::String ("controladora mandando mensagens com defeito (") + motivo + "): " + deviceName);
            announce (tr (Txt::ControllerGarbage));
        }
    };

    // Byte de dado acima de 127 nao existe em MIDI: a conexao USB embaralhou a mensagem. Nao trata (nao
    // vira comando errado).
    if (data1 > 127 || raw[2] > 127)
    {
        contaDefeito ("byte acima de 127", true);
        return;
    }

    // Mappers aprendendo: o controle vai para a tela, sem agir.
    if (learnCallback != nullptr && deviceName == learnDevice)
    {
        // 0.81-beta5: o soltar das notas tambem vai (valor 0, como nota de apertar), para o Aprender saber se
        // o primeiro botao era um SHIFT segurado.
        if (type == 0x80 || (type == 0x90 && value == 0))
            learnCallback (0x90 | (status & 0x0F), data1, 0);
        else if (type == 0xB0 || value > 0)
            learnCallback (status, data1, value);

        return;
    }

    if (other != nullptr)
    {
        if (const auto* entry = findEntry (other->map, status, data1))
        {
            ++stats.recognised;
            runEntry (*entry, value, other->state, status, data1);
        }
        else if (mandaDeck3ou4 (other->model, status))
        {
            // A mesa foi trocada para o deck 3 ou 4 (DDJ-SB3, Mixtrack Platinum): sem o aviso, os controles
            // "morrem" sem explicacao. Texto do DJ (05/12): esperanca, nao decepcao.
            if ((type == 0xB0 || value > 0) && nowMs() - other->state.avisoQuatroDecks > 5000.0)
            {
                other->state.avisoQuatroDecks = nowMs();
                announce (tr (Txt::QuatroDecksAindaNao));
            }
        }
        else if (! other->map.empty() && ! canalNoMapa (other->map, status & 0x0F))
        {
            // Num canal MIDI que o mapa desta mesa nem usa: tambem e mensagem embaralhada. Caso real (DJ,
            // 11/12, Mixtrack Pro com o notebook recem-ligado): notas soltas nos canais 2 a 7, quase todas com
            // valores validos - so 4 passavam de 127 (uma no meio da rajada), e o aviso nao disparou. Tirar e
            // por o cabo resolveu.
            contaDefeito ("canal que o mapa nao usa", false);
        }

        return;
    }

    // DDJ-FLX4: tudo e tratado pelo mapa proprio dela (ou pelo mapeamento do usuario).
    ++stats.recognised;

    // O mapeamento do usuario tem prioridade sobre o mapa pronto.
    if (const auto* entry = findEntry (flx4UserMap, status, data1))
    {
        if (nowMs() >= quietUntil)
            runEntry (*entry, value, flx4State, status, data1);

        return;
    }

    // Os faders e knobs da FLX4 mandam cada posicao em duas partes (MSB e, 0x20 depois, LSB).
    // Se o usuario ensinou a parte principal a outra funcao, a parte fina tambem e dele:
    // nao pode continuar indo para o mapa pronto (era isso que fazia o crossfader picotar).
    if (type == 0xB0 && data1 >= 0x20 && data1 < 0x40)
        if (const auto* entry = findEntry (flx4UserMap, status, data1 - 0x20))
            if (entry->style != Style::button)
                return;

    handleFlx4 (m);
}

//==============================================================================
void ControllerHub::handleFlx4 (const juce::MidiMessage& m)
{
    const auto* raw = m.getRawData();
    // Nota desligada (0x80) conta como nota com valor 0 (soltar o Cue, por exemplo).
    const bool noteOff = (raw[0] & 0xF0) == 0x80;
    const int status = noteOff ? (0x90 | (raw[0] & 0x0F)) : raw[0];
    const int data1  = raw[1];
    const int value  = noteOff ? 0 : raw[2];
    const int type   = status & 0xF0;
    const int chan   = status & 0x0F;
    const bool pressed = type == 0x90 && value > 0;
    const bool quietTime = nowMs() < quietUntil;

    // ----- Botoes dos decks (canal MIDI 1 = Deck A, 2 = Deck B) -----
    if (type == 0x90 && chan <= 1)
    {
        const int deck = chan;

        // Registro dos loops: cada mensagem dos botoes de loop que chega da mesa (apertar e soltar).
        if (data1 == 0x10 || data1 == 0x11 || data1 == 0x4D || data1 == 0x50 || data1 == 0x51 || data1 == 0x53)
        {
            const char* names[] = { "LOOP IN", "LOOP OUT", "RELOOP", "SHIFT+RELOOP", "CALL esquerda", "CALL direita" };
            const int codes[] = { 0x10, 0x11, 0x4D, 0x50, 0x51, 0x53 };
            juce::String button;

            for (int i = 0; i < 6; ++i)
                if (codes[i] == data1)
                    button = names[i];

            // Fora da janela (0.80-beta3): abrir o arquivo chegou a levar 11 s no notebook do DJ.
            EscritaFundo::acrescentar (Settings::dataFolder().getChildFile ("loops.txt"),
                                       juce::Time::getCurrentTime().formatted ("%d/%m %H:%M:%S") + "  Deck " + deckLetter (deck)
                                       + "  MIDI da FLX4: " + button + (pressed ? " apertado" : " solto")
                                       + (quietTime ? " (ignorado: logo depois de conectar)" : "")
                                       + (shift[deck] ? " com Shift" : "") + "\r\n", 300 * 1024);
        }

        if (data1 == 0x3F)                           // SHIFT
        {
            shift[deck] = value > 0;
            return;
        }

        // Sensor de toque em cima do jog: segura e solta o disco (vinyl mode).
        if (data1 == 0x36)
        {
            if (! quietTime && act.scratchTouch && Settings::vinylModeDeck (deck))
                act.scratchTouch (deck, pressed);
            return;
        }

        // Soltou o CUE: como no CDJ, a musica volta ao cue e pausa (se nao apertou Play junto).
        if (data1 == 0x0C && ! pressed && ! quietTime)
        {
            SlowLog::noteControl ("CUE solto, deck " + deckLetter (deck));
            if (act.cueRelease) act.cueRelease (deck);
            updateLights (false);
            return;
        }

        // SYNC solto antes de 1 segundo: so o Sync, que ja foi feito no aperto (0.82).
        if (data1 == 0x58 && ! pressed)
            flx4State.syncDownAt[deck] = -1.0;

        if (! pressed || quietTime)
            return;

        // Para o diagnostico (Shift+F2): os botoes dos decks, com o deck tocando ou parado no instante
        // do aperto. Ate a teste25 so os pads apareciam, e o Play, o Cue e o Sync da controladora eram
        // invisiveis (diagnostico de 24/11, 11:09: o deck tocou sem nenhum Play registrado).
        {
            juce::String nome;

            switch (data1)
            {
                case 0x0B: nome = "PLAY"; break;
                case 0x0E: nome = "SHIFT+PLAY (stutter)"; break;
                case 0x0C: nome = "CUE apertado"; break;
                case 0x48: nome = "SHIFT+CUE (inicio da faixa)"; break;
                case 0x54: nome = "CUE do fone"; break;
                case 0x10: nome = "LOOP IN"; break;
                case 0x11: nome = "LOOP OUT"; break;
                case 0x4D: nome = "4 BEAT/EXIT"; break;
                case 0x50: nome = "SHIFT+4 BEAT/EXIT (reloop)"; break;
                case 0x3D: nome = "SHIFT+CUE/LOOP CALL direita (guardar)"; break;
                case 0x3E: nome = "SHIFT+CUE/LOOP CALL esquerda (apagar)"; break;
                case 0x4E: nome = "SHIFT+OUT (vinyl mode)"; break;
                case 0x66: nome = "SHIFT+fader subiu (fader start)"; break;
                case 0x52: nome = "SHIFT+fader desceu (back cue)"; break;
                case 0x68: nome = "SHIFT+CUE do fone (tap)"; break;
                case 0x51: nome = "CUE/LOOP CALL esquerda"; break;
                case 0x53: nome = "CUE/LOOP CALL direita"; break;
                case 0x58: nome = "BEAT SYNC"; break;
                case 0x60: nome = "SHIFT+BEAT SYNC (faixa do pitch)"; break;
                default: break;
            }

            if (nome.isNotEmpty())
                SlowLog::noteControl (nome + ", deck " + deckLetter (deck)
                                      + (act.isPlaying && act.isPlaying (deck) ? " (estava tocando)" : " (estava parado)"));
        }

        // DDJ-FLX4 pelo manual (0.81-beta2, decisao do DJ de 13/12): a coluna do rekordbox e, onde o CAF-DJ nao
        // tem a funcao do rekordbox, a do Serato DJ Lite.
        switch (data1)
        {
            case 0x0B: if (act.togglePlay) act.togglePlay (deck); break;     // PLAY/PAUSE
            case 0x0E: if (act.cuePlay) act.cuePlay (deck); break;           // SHIFT + PLAY: Stutter (Serato)
            case 0x0C: if (act.cue) act.cue (deck); break;                   // CUE
            case 0x48: if (act.toStart) act.toStart (deck); break;           // SHIFT + CUE: inicio da faixa
            case 0x54:                                                       // CUE do fone
                if (act.toggleHeadphoneCue)
                    announce (act.toggleHeadphoneCue (deck));
                break;

            // Botoes de modo dos pads
            case 0x1B: case 0x69: case 0x1E: case 0x6B:
            case 0x20: case 0x6D: case 0x22: case 0x6F:
                handlePadMode (deck, data1);
                break;

            // Loops
            // Com o loop ligado (0.81-beta5, manual): IN e OUT entram no ajuste do inicio e do fim pelo jog.
            case 0x10:                                                                  // LOOP IN
                if (! (act.loopAdjust && act.loopAdjust (deck, 0)) && act.loopIn) act.loopIn (deck);
                break;
            case 0x11:                                                                  // LOOP OUT
                if (! (act.loopAdjust && act.loopAdjust (deck, 1)) && act.loopOut) act.loopOut (deck);
                break;
            // 4 BEAT/EXIT: Auto Loop de 4 batidas; com o loop ligado, sai dele.
            case 0x4D:
                if (act.isLoopActive && act.isLoopActive (deck) && act.reloopExit) act.reloopExit (deck);
                else if (act.autoLoop) act.autoLoop (deck, 4.0);
                break;

            // SHIFT + 4 BEAT/EXIT: o Active Loop do rekordbox o CAF-DJ nao tem; no Serato, liga e desliga o
            // loop (o ultimo loop de novo, ou sai).
            case 0x50: if (act.reloopExit) act.reloopExit (deck); break;

            // CUE/LOOP CALL: com o loop ligado, metade e dobro; sem loop, chama o hot cue anterior ou seguinte
            // (o CAF-DJ guarda os pontos como hot cues).
            case 0x51:
            case 0x53:
                if (act.isLoopActive && act.isLoopActive (deck))
                {
                    if (act.loopResize) act.loopResize (deck, data1 == 0x51 ? 0.5 : 2.0);
                }
                else if (act.memoryStep)                    // 0.81-beta5: memory cues (sem memorias, os hot cues)
                    act.memoryStep (deck, data1 == 0x51 ? -1 : 1);
                else if (act.hotCueStep)
                    act.hotCueStep (deck, data1 == 0x51 ? -1 : 1);
                break;

            case 0x3E: if (act.deleteCalledPoint) act.deleteCalledPoint (deck); break;   // SHIFT + CALL esquerda: apaga
            case 0x3D: if (act.storeCallPoint) act.storeCallPoint (deck); break;         // SHIFT + CALL direita: guarda

            case 0x4E:                                                                  // SHIFT + OUT: vinyl mode (Serato)
            {
                const bool on = ! Settings::vinylModeDeck (deck);
                Settings::setVinylModeDeck (deck, on);
                announce (tr (on ? Txt::VinylModeDeckOn : Txt::VinylModeDeckOff, deckLetter (deck)));
                break;
            }

            case 0x58:                                                                  // BEAT SYNC: acompanha o outro deck
                flx4State.syncDownAt[deck] = nowMs();                                   // segurado 1 s: tempo a 0% (0.82)
                if (act.sync) act.sync (deck);
                break;
            case 0x60: if (act.cycleTempoRange) announce (act.cycleTempoRange (deck)); break;   // SHIFT + SYNC: faixa do pitch
            case 0x68: if (act.tap) act.tap (deck); break;                              // SHIFT + CUE do fone: tap

            // SHIFT + fader do canal ou crossfader (Fader Start): subir toca do cue; descer, com a faixa
            // tocando, volta ao cue e para (Back Cue).
            case 0x66:
                if (! (act.isPlaying && act.isPlaying (deck)) && act.cuePlay) act.cuePlay (deck);
                break;
            case 0x52:
                if (act.isPlaying && act.isPlaying (deck) && act.cue) act.cue (deck);
                break;

            default: break;
        }

        updateLights (false);
        return;
    }

    // ----- Botoes de carregar faixa e BROWSE (apertar) -----
    if (type == 0x90 && chan == 6)
    {
        if (quietTime)
            return;

        // LOAD: rapido carrega; segurado por meio segundo, tira a faixa do deck.
        // SHIFT + LOAD (0x68 deck 1, 0x7A deck 2, lista MIDI oficial da FLX4; 0.82, decisao do DJ em 22/12):
        // como no Serato, o deck 1 ordena a Biblioteca por BPM e o deck 2 por artista; de novo, inverte.
        if (data1 == 0x68 || data1 == 0x7A)
        {
            if (pressed)
            {
                SlowLog::noteControl (juce::String ("SHIFT+LOAD, deck ") + deckLetter (data1 == 0x68 ? 0 : 1));
                if (act.ordenarBiblioteca) act.ordenarBiblioteca (data1 == 0x68 ? 0 : 1);
            }

            return;
        }

        if (data1 == 0x46 || data1 == 0x47)
        {
            SlowLog::noteControl (juce::String ("LOAD ") + (pressed ? "apertado" : "solto") + ", deck "
                                  + deckLetter (data1 == 0x46 ? 0 : 1));
            loadButton (data1 == 0x46 ? 0 : 1, pressed, flx4State);
            return;
        }

        if (! pressed)
            return;

        // SMART FADER e MASTER CUE (codigos da "List of MIDI messages" oficial da FLX4; 0.76-beta2, pedido
        // do DJ em 07/12). Antes a mesa mandava e o CAF-DJ ignorava.
        if (data1 == 0x01)
        {
            SlowLog::noteControl ("SMART FADER");
            if (act.smartFader) act.smartFader();
            return;
        }

        // SHIFT + MASTER CUE (0x78; o manual nao da funcao): metronomo (decisao do DJ, 14/12). Desliga o que
        // estiver ligado; nenhum ligado, liga o do deck que esta tocando (o tap liga o metronomo sozinho).
        if (data1 == 0x78)
        {
            SlowLog::noteControl ("SHIFT+MASTER CUE (metronomo)");

            if (! act.metronome)
                return;

            bool desligou = false;

            for (int d = 0; d < 2; ++d)
                if (act.isMetronomeOn && act.isMetronomeOn (d))
                {
                    act.metronome (d);
                    desligou = true;
                }

            if (! desligou)
            {
                for (int d = 0; d < 2; ++d)
                    if (act.isPlaying && act.isPlaying (d))
                    {
                        act.metronome (d);
                        break;
                    }
            }
            return;
        }

        if (data1 == 0x63)
        {
            // Como o MASTER CUE da SB3: alterna o Mix do fone entre Pre (so o CUE) e Master.
            SlowLog::noteControl ("MASTER CUE");
            flx4HeadMaster = ! flx4HeadMaster;
            if (act.setHeadMix) announce (act.setHeadMix (flx4HeadMaster ? 1.0 : -1.0));
            return;
        }

        if (data1 == 0x41) SlowLog::noteControl ("BROWSE apertado (entra na pasta)");
        if (data1 == 0x42) SlowLog::noteControl ("SHIFT+BROWSE (volta uma pasta)");
        // BROWSE apertado (manual, rekordbox): passa das faixas para as pastas; nas pastas, abre a pasta (a
        // pasta sem subpastas ja leva as faixas dela).
        if (data1 == 0x41 && act.browsePane) { announce (act.browsePane (0)); return; }
        if (data1 == 0x41 && act.browseEnter) announce (act.browseEnter());   // entra na pasta
        if (data1 == 0x42 && act.browseUp) announce (act.browseUp());         // SHIFT: volta uma pasta
        return;
    }

    // ----- Pads (0x97 a 0x9A; o soltar vem com velocidade 0, ou como nota desligada 0x87 a 0x8A) -----
    if ((type == 0x90 || type == 0x80) && chan >= 7 && chan <= 10)
    {
        if (pressed && ! quietTime)
            handlePad ((chan - 7) / 2, data1, (chan - 7) % 2 == 1);
        else if (! pressed && ! quietTime && data1 >= samplerFirst && data1 < samplerFirst + 8 && act.samplerRelease)
            act.samplerRelease (samplerPad ((chan - 7) / 2, data1 - samplerFirst));      // modo Segurar: soltou o pad, o som para
        else if (! pressed && ! quietTime)
            handlePadRelease ((chan - 7) / 2, data1);                                   // PAD FX1/FX2: soltou, desliga
        return;
    }

    // ----- Beat FX (botoes) -----
    if (type == 0x90 && (chan == 4 || chan == 5))
    {
        if (pressed && ! quietTime)
            SlowLog::noteControl ("Beat FX, canal " + juce::String (chan + 1) + ", nota 0x"
                                  + juce::String::toHexString (data1).toUpperCase());
        handleBeatFx (status, data1, value);
        return;
    }

    // ----- Beat FX: LEVEL/DEPTH -----
    if (type == 0xB0 && chan == 4 && data1 == 0x02)
    {
        const float depth = (float) value / 127.0f;

        // Efeito ligado pelo pad: o knob e dele (ao conectar, a mesa manda a posicao do knob, e isso
        // nao pode mudar a forca de um efeito que o DJ nem tocou).
        if (knobDeck >= 0)
        {
            if (quietTime)
                return;

            if (knobFx2)
            {
                if (act.setPadFx2Depth)
                    act.setPadFx2Depth (knobDeck, knobFx, depth);

                const auto name = PadFx2::nameOf ((PadFx2::Effect) knobFx);
                const auto value = act.padFx2ValueText ? act.padFx2ValueText (knobDeck, knobFx) : juce::String();
                say ("fxlevel", value.isEmpty() ? tr (Txt::EffectLevelDeck, name, deckLetter (knobDeck), juce::roundToInt (depth * 100.0f))
                                                : tr (Txt::Fx2Value, name, deckLetter (knobDeck), value));
                return;
            }

            if (act.setEffectDepth)
                act.setEffectDepth (knobDeck, knobFx, depth);

            say ("fxlevel", tr (Txt::EffectLevelDeck, fxName (knobFx), deckLetter (knobDeck), juce::roundToInt (depth * 100.0f)));
            return;
        }

        if (act.setEffectDepth)
            for (int d : beatFxDecks())
                act.setEffectDepth (d, fxSelected, depth);

        say ("fxlevel", tr (Txt::EffectLevel, fxName (fxSelected), juce::roundToInt (depth * 100.0f)));
        return;
    }

    if (type != 0xB0)
        return;

    // ----- Faders e knobs dos decks -----
    if (chan <= 1)
    {
        const int deck = chan;
        const juce::String L = deckLetter (deck);

        // Jogs: relativos, centro em 64.
        if (data1 == 0x21 || data1 == 0x22 || data1 == 0x23 || data1 == 0x29)
        {
            if (quietTime)
                return;

            const int delta = value - 64;
            const bool playing = act.isPlaying && act.isPlaying (deck);

            if (data1 == 0x29)
            {
                // SHIFT + jog: busca rapida pela faixa (tocando ou parada).
                if (act.search) act.search (deck, delta);
            }
            else if (data1 == 0x22 && act.scratch && Settings::vinylModeDeck (deck))
            {
                // Mao em cima do jog (sensor de toque): scratch, tocando ou parado.
                act.scratch (deck, delta, flx4SecondsPerTick);
            }
            else if (act.jog)
            {
                // A FLX4 manda 720 dentes por volta (como no Mixxx): cada dente = 1,8 s / 720.
                // Pela borda (0x21): empurra ou segura a musica de leve, como sempre.
                act.jog (deck, delta, flx4SecondsPerTick);
            }

            // Parado (ou na busca rapida): fala onde a faixa esta quando o jog para.
            // (Opcao propria na secao Controladora, independente da fala dos faders e knobs.)
            if ((! playing || data1 == 0x29) && act.positionText && Settings::speakJogPosition())
                sayAlways ("jog" + deckLetter (deck), act.positionText (deck));

            return;
        }

        const bool isLsb = data1 >= 0x20 && data1 < 0x40;
        const int cc = isLsb ? data1 - 0x20 : data1;

        if (cc != 0x00 && cc != 0x13 && cc != 0x07 && cc != 0x0B && cc != 0x0F && cc != 0x04)
            return;

        const double v = combine14 (status, data1, value, isLsb) / 16383.0;

        switch (cc)
        {
            case 0x13:                                   // fader de volume
                if (act.setVolume) say ("vol" + L, act.setVolume (deck, v));
                volumeMoved (deck, v, nowMs() < quietUntil, flx4State);
                break;

            case 0x00:                                   // tempo: para baixo acelera (padrao Pioneer)
            {
                const double sign = Settings::controllerTempoInverted() ? -1.0 : 1.0;
                // A faixa do fader e a do deck (8%, ou 16% e 50% pelo SHIFT + BEAT SYNC, 0.81-beta2).
                const double faixa = act.tempoRange ? act.tempoRange (deck) : 8.0;
                if (act.setTempo) say ("tempo" + L, act.setTempo (deck, sign * (v * 2.0 - 1.0) * faixa));
                break;
            }

            case 0x07: if (act.setEq) say ("hi" + L,  act.setEq (deck, 0, v)); break;   // EQ HI
            case 0x0B: if (act.setEq) say ("mid" + L, act.setEq (deck, 1, v)); break;   // EQ MID
            case 0x0F: if (act.setEq) say ("low" + L, act.setEq (deck, 2, v)); break;   // EQ LOW
            case 0x04: if (act.setTrim) say ("trim" + L, act.setTrim (deck, v)); break;  // TRIM
            default: break;
        }

        return;
    }

    // ----- Mixer (canal MIDI 7) -----
    if (chan == 6)
    {
        // BROWSE girando: relativo (1 a 63 = para baixo, 65 a 127 = para cima). Com SHIFT, de 10 em 10.
        if (data1 == 0x40 || data1 == 0x64)
        {
            if (quietTime || ! act.browse)
                return;

            const int steps = value < 64 ? value : value - 128;
            announce (act.browse (steps * (data1 == 0x64 ? 10 : 1)));
            return;
        }

        const bool isLsb = data1 >= 0x20 && data1 < 0x40;
        const int cc = isLsb ? data1 - 0x20 : data1;

        if (cc != 0x1F && cc != 0x0C && cc != 0x17 && cc != 0x18)
            return;

        const double v = combine14 (status, data1, value, isLsb) / 16383.0;

        switch (cc)
        {
            case 0x1F: if (act.setCrossfader) say ("xf", act.setCrossfader (v * 2.0 - 1.0)); break;
            case 0x0C: if (act.setHeadMix) say ("headmix", act.setHeadMix (v * 2.0 - 1.0)); break;
            case 0x17: if (act.setFilter) say ("filtroA", act.setFilter (0, v * 2.0 - 1.0)); break;
            case 0x18: if (act.setFilter) say ("filtroB", act.setFilter (1, v * 2.0 - 1.0)); break;
            default: break;
        }
    }
}

//==============================================================================
void ControllerHub::handlePadMode (int deck, int note)
{
    // A FLX4 troca sozinha o que os pads mandam; o CAF-DJ so acende o botao e fala o modo.
    send (0x90 + deck, note, 0x7F);
    const int previousMode = padMode[deck];
    juce::ignoreUnused (previousMode);
    const juce::String L = deckLetter (deck);

    switch (note)
    {
        case 0x1B: announce (tr (Txt::PadModeHotCue, L)); break;
        case 0x20: announce (tr (Txt::PadModeBeatJump, L)); break;
        case 0x6D: announce (tr (Txt::PadModeBeatLoop, L)); break;
        case fxPadModeButton: announce (tr (Txt::PadModeFx, L)); break;
        case fx2PadModeButton: announce (tr (Txt::PadModeFx2, L)); break;

        // Keyboard: de novo (ou pela primeira vez), o proximo pad escolhe o hot cue - como no rekordbox.
        case keyboardModeButton:
            keyboardCue[deck] = -1;
            announce (tr (Txt::PadModeKeyboard, L));
            break;

        case keyShiftModeButton: announce (tr (Txt::PadModeKeyShift, L)); break;

        case 0x22:
        {
            // SAMPLER de novo, ja no modo sampler: proxima pagina (4 paginas de 8 sons).
            // Com "16 pads", o Deck A toca uma pagina e o Deck B a seguinte (1 e 2, 3 e 4): o SAMPLER
            // anda de duas em duas, e o aviso fala a pagina dos pads daquele deck. Antes, no Deck B,
            // falava a pagina do Deck A (8 sons) e os pads tocavam a outra (4 loops); e o SAMPLER de
            // novo levava os pads do B para a pagina 3.
            // Sem "16 pads", cada deck tem a sua pagina: o SAMPLER do Deck B troca so a dele.
            const bool sixteen = Settings::samplerSixteenPads();
            const int view = deck == 1 ? 5 : 4;

            if (padMode[deck] == 0x22 && act.samplerControl)
            {
                announce (act.samplerControl (view, sixteen ? 2 : 1));
                break;
            }

            const int n = act.reloadSampler ? act.reloadSampler() : 0;
            samplerLoaded = true;

            if (n == 0)
                announce (tr (Txt::SamplerNoSounds, L));
            else if (act.samplerControl)
                announce (act.samplerControl (view, 0));
            break;
        }

        default:
            announce (tr (Txt::PadModeNotAvailable, L));
            break;
    }

    // Vai para o diagnostico sempre: com a controladora nativa (FLX4) o registro "Ultimos comandos
    // da controladora" ficava vazio, porque so o caminho dos mapeamentos anotava. E justamente nas
    // paginas novas que a gente precisa saber o numero.
    SlowLog::noteControl ("modo de pad, deck " + L + ", nota 0x" + juce::String::toHexString (note).toUpperCase());

    padMode[deck] = note;
}

void ControllerHub::handlePad (int deck, int note, bool shifted)
{
    // Pad de uma pagina que o CAF-DJ ainda nao conhece: nao faz nada, mas deixa o numero no
    // diagnostico. Sem isto, descobrir a faixa de notas de uma pagina nova exigia adivinhacao.
    if (note >= fxPadFirst && note < fxPadFirst + 8)
    {
        handleFxPad (deck, note - fxPadFirst);
        updateLights (false);
        return;
    }

    if (note >= keyboardPadFirst && note < keyboardPadFirst + 8)
    {
        handleKeyPad (deck, note - keyboardPadFirst, shifted, true);
        return;
    }

    if (note >= keyShiftPadFirst && note < keyShiftPadFirst + 8)
    {
        handleKeyPad (deck, note - keyShiftPadFirst, shifted, false);
        return;
    }

    const bool knownPage = (note >= hotCueFirst   && note < hotCueFirst + 8)
                        || (note >= beatJumpFirst && note < beatJumpFirst + 8)
                        || (note >= samplerFirst  && note < samplerFirst + 8)
                        || (note >= beatLoopFirst && note < beatLoopFirst + 8);

    // PAD FX2: as notas 0x50 a 0x57; e, se a pagina PAD FX2 foi a ultima escolhida, qualquer nota que
    // nao seja de outra pagina, pela posicao do pad (ainda sem confirmar o numero na FLX4 do DJ).
    if ((note >= fx2PadFirst && note < fx2PadFirst + 8) || (padMode[deck] == fx2PadModeButton && ! knownPage))
    {
        if (note < fx2PadFirst || note >= fx2PadFirst + 8)
            SlowLog::noteControl ("pad FX2 com nota diferente, deck " + deckLetter (deck)
                                    + ", nota 0x" + juce::String::toHexString (note).toUpperCase());
        handleFx2Pad (deck, note & 0x07);
        updateLights (false);
        return;
    }

    if (! ((note >= hotCueFirst   && note < hotCueFirst + 8)
        || (note >= beatJumpFirst && note < beatJumpFirst + 8)
        || (note >= samplerFirst  && note < samplerFirst + 8)
        || (note >= beatLoopFirst && note < beatLoopFirst + 8)))
    {
        SlowLog::noteControl ("pad sem funcao, deck " + deckLetter (deck)
                                + ", nota 0x" + juce::String::toHexString (note).toUpperCase());
        return;
    }

    if (note >= hotCueFirst && note < hotCueFirst + 8)
    {
        if (act.hotCue) act.hotCue (deck, note - hotCueFirst, shifted);
    }
    else if (note >= beatJumpFirst && note < beatJumpFirst + 8)
    {
        // SHIFT + pad 7 e 8 (manual, rekordbox): menos e mais batidas em todos os pads; os outros SHIFT +
        // pad nao fazem nada.
        const int pad = note - beatJumpFirst;

        if (shifted)
        {
            if (pad == 6 || pad == 7)
            {
                flx4JumpScale[deck] = juce::jlimit (0.125, 64.0, flx4JumpScale[deck] * (pad == 7 ? 2.0 : 0.5));
                announce (tr (Txt::FlxJumpTable, textoDeBatidas (flx4JumpScale[deck]),
                              textoDeBatidas (flx4JumpScale[deck] * 8.0), deckLetter (deck)));
            }
        }
        else if (act.beatJump)
            act.beatJump (deck, jumpSeconds[pad] * flx4JumpScale[deck]);
    }
    else if (note >= samplerFirst && note < samplerFirst + 8)
    {
        const int slot = samplerPad (deck, note - samplerFirst);

        if (! samplerLoaded && act.reloadSampler)
        {
            act.reloadSampler();
            samplerLoaded = true;
        }

        // O que o pad faz depende do modo (Config, secao Sampler). Shift + pad so para no modo Stutter.
        if (! shifted && act.hasSample && ! act.hasSample (slot))
            announce (tr (Txt::SlotEmpty, act.samplerPadName ? act.samplerPadName (slot) : tr (Txt::PadNumber, slot + 1)));
        else if (act.sampler)
        {
            act.sampler (slot, shifted);
            notePadHit();
        }
    }
    else if (note >= beatLoopFirst && note < beatLoopFirst + 8)
    {
        if (act.autoLoop) act.autoLoop (deck, loopSeconds[note - beatLoopFirst]);
    }

    updateLights (false);
}

// Keyboard e Key Shift da FLX4 (0.77-beta1), como no rekordbox (manual da FLX4, paginas 63 a 66):
// - Key Shift: o pad muda o tom da faixa (fileira de cima +4 a +7, de baixo 0 a +3) e o NVDA fala.
// - Keyboard: o primeiro pad escolhe o hot cue (sem ele, marca um ali); depois cada pad dispara esse hot
//   cue num tom, e a musica segue tocando ao soltar. Quieto, para nao falar por cima do que se toca.
// - Nos dois: o tom fica no ultimo pad ate apertar o "0" (pad 5) (decisao do DJ, 07/12). SHIFT + pad 7
//   ou 8 sobe ou desce a tabela um semitom (de -12 a +12 no total) e fala a faixa ("Pads de -1 a +6").
//   No Keyboard, SHIFT + pads 1 a 6 apagam o hot cue daquele numero.
void ControllerHub::handleKeyPad (int deck, int pad, bool shifted, bool keyboard, bool tonePlay)
{
    int& base = keyboard ? keyboardBase[deck] : keyShiftBase[deck];
    auto signedText = [] (int v) { return v > 0 ? "+" + juce::String (v) : juce::String (v); };

    if (shifted)
    {
        if (pad == 6 || pad == 7)
        {
            base = juce::jlimit (-12, 5, base + (pad == 6 ? 1 : -1));
            announce (tr (Txt::PadKeyRange, signedText (base), signedText (base + 7)));
        }
        else if (keyboard && act.hotCue)
        {
            if (keyboardCue[deck] == pad)
                keyboardCue[deck] = -1;
            act.hotCue (deck, pad, true);
        }

        SlowLog::noteControl (juce::String (keyboard ? "Keyboard" : "Key Shift") + ", deck " + deckLetter (deck)
                                + ", SHIFT + pad " + juce::String (pad + 1));
        return;
    }

    if (! keyboard)
    {
        const int semis = juce::jlimit (-12, 12, base + keyPadSemitones[pad]);
        if (act.setKey) act.setKey (deck, semis, true);
        SlowLog::noteControl ("Key Shift, deck " + deckLetter (deck) + ", pad " + juce::String (pad + 1) + ": " + signedText (semis));
        return;
    }

    // Keyboard: escolher o hot cue (o hot cue apagado tambem volta a pedir a escolha).
    if (keyboardCue[deck] < 0 || (act.hasHotCue && ! act.hasHotCue (deck, keyboardCue[deck])))
    {
        if (act.hasHotCue && ! act.hasHotCue (deck, pad) && act.hotCue)
            act.hotCue (deck, pad, false);      // marca aqui ("Marcado 3"), como no rekordbox

        if (act.hasHotCue && ! act.hasHotCue (deck, pad))
            return;                             // deck vazio: o hotCue ja falou

        keyboardCue[deck] = pad;
        // TonePlay (Inpulse 500): o mesmo Keyboard, com o nome da Hercules.
        announce (tr (tonePlay ? Txt::TonePlayCueChosen : Txt::KeyboardCueChosen, pad + 1));
        SlowLog::noteControl ("Keyboard, deck " + deckLetter (deck) + ": hot cue " + juce::String (pad + 1));
        return;
    }

    const int semis = juce::jlimit (-12, 12, base + keyPadSemitones[pad]);
    if (act.setKey) act.setKey (deck, semis, false);
    if (act.hotCue) act.hotCue (deck, keyboardCue[deck], false);
    notePadHit();
    SlowLog::noteControl ("Keyboard, deck " + deckLetter (deck) + ", pad " + juce::String (pad + 1) + ": hot cue "
                            + juce::String (keyboardCue[deck] + 1) + " em " + signedText (semis));
}

void ControllerHub::handleFxPad (int deck, int pad)
{
    const juce::String L = deckLetter (deck);
    const bool playing = act.isPlaying && act.isPlaying (deck);
    const int fx = fxPadEffect[pad];

    // O pad que parou o deck (backspin, freada, fade com filtro, Loop Out): o proximo toque nele toca
    // de novo, do ponto onde o efeito deixou a musica - como o vinil que o DJ solta depois do giro.
    // (O deck estava tocando quando o pad disparou; se agora esta parado, foi o efeito que parou. Se o
    // DJ tocou e parou por outro caminho no meio, o relogio ja esqueceu o pad - timerCallback.)
    if (! playing && padStop[deck].pad == pad)
    {
        padStop[deck] = {};
        if (act.togglePlay) act.togglePlay (deck);
        SlowLog::noteControl ("pad FX, deck " + L + ", pad " + juce::String (pad + 1) + ": toca de novo");
        return;
    }

    juce::String what;

    if (fx >= 0 && fx != DeckEffects::loopOut)
    {
        // Eco, Reverb, Flanger e Phaser: como no rekordbox (decisao do DJ, 07/12, 0.76-beta2), o efeito
        // fica ligado enquanto o pad estiver apertado e desliga ao soltar (handlePadRelease). Ao soltar
        // nao fala: o proprio som diz. O knob continua no efeito depois de soltar: da para deixar o
        // nivel pronto antes do proximo toque.
        if (! act.setEffect)
            return;

        act.setEffect (deck, fx, true);
        announce (tr (Txt::EffectOn, fxName (fx), L));
        knobDeck = deck;
        knobFx = fx;
        knobFx2 = false;
        SlowLog::noteControl ("pad FX, deck " + L + ", pad " + juce::String (pad + 1) + ": " + fxName (fx) + " apertado");
        return;
    }

    if (fx >= 0)
    {
        // Loop Out: o mesmo pad liga e desliga (ele termina sozinho e para o deck).
        if (! act.setEffect || ! act.isEffectOn)
            return;

        const bool on = ! act.isEffectOn (deck, fx);
        act.setEffect (deck, fx, on);

        // O Loop Out so liga com a musica tocando (o proprio deck avisa "parado").
        if (act.isEffectOn (deck, fx) != on)
            return;

        announce (tr (on ? Txt::EffectOn : Txt::EffectOff, fxName (fx), L));
        what = fxName (fx) + (on ? " ligado" : " desligado");

        // O knob LEVEL/DEPTH passa a mexer neste efeito (o Loop Out nao tem intensidade).
        if (on && fx != DeckEffects::loopOut)
        {
            knobDeck = deck;
            knobFx = fx;
            knobFx2 = false;
        }
        else if (! on && knobDeck == deck && knobFx == fx && ! knobFx2)
        {
            knobDeck = knobFx = -1;
        }

        if (fx == DeckEffects::loopOut)
            padStop[deck] = on ? PadStop { pad, false } : PadStop {};
    }
    else if (pad == padFilterFade)
    {
        // O proprio fade com filtro ja liga e cancela no mesmo comando (e avisa).
        const bool wasFading = act.isFilterFading && act.isFilterFading (deck);
        if (act.filterFade) act.filterFade (deck);
        const bool fading = act.isFilterFading && act.isFilterFading (deck);
        padStop[deck] = fading ? PadStop { pad, false } : PadStop {};
        what = juce::String ("fade com filtro ") + (fading ? "ligado" : (wasFading ? "cancelado" : "sem efeito"));
    }
    else
    {
        // Freada com eco e backspin: so com a musica tocando. Sem aviso falado ao disparar: o som diz tudo.
        if (! playing)
        {
            announce (tr (Txt::DeckIdle, L));
            return;
        }

        if (pad == padBrake)
        {
            if (act.brake) act.brake (deck);
            what = "break";
        }
        else
        {
            if (act.backspin) act.backspin (deck);
            what = "backspin";
        }

        padStop[deck] = { pad, false };
    }

    SlowLog::noteControl ("pad FX, deck " + L + ", pad " + juce::String (pad + 1) + ": " + what);
}

void ControllerHub::handlePadRelease (int deck, int note)
{
    const juce::String L = deckLetter (deck);

    // PAD FX1: Eco, Reverb, Flanger e Phaser desligam ao soltar (os outros pads sao acoes que terminam sozinhas).
    if (note >= fxPadFirst && note < fxPadFirst + 8)
    {
        const int pad = note - fxPadFirst;
        const int fx = fxPadEffect[pad];

        if (fx >= 0 && fx != DeckEffects::loopOut && act.setEffect)
        {
            act.setEffect (deck, fx, false);
            SlowLog::noteControl ("pad FX, deck " + L + ", pad " + juce::String (pad + 1) + ": " + fxName (fx) + " solto");
            updateLights (false);
        }

        return;
    }

    const bool knownPage = (note >= hotCueFirst   && note < hotCueFirst + 8)
                        || (note >= beatJumpFirst && note < beatJumpFirst + 8)
                        || (note >= samplerFirst  && note < samplerFirst + 8)
                        || (note >= beatLoopFirst && note < beatLoopFirst + 8)
                        || (note >= keyboardPadFirst && note < keyboardPadFirst + 8)
                        || (note >= keyShiftPadFirst && note < keyShiftPadFirst + 8);

    // PAD FX2: todos desligam ao soltar.
    if (((note >= fx2PadFirst && note < fx2PadFirst + 8) || (padMode[deck] == fx2PadModeButton && ! knownPage)) && act.setPadFx2)
    {
        const auto fx = (PadFx2::Effect) (note & 0x07);

        if (act.isPadFx2On && act.isPadFx2On (deck, fx))
        {
            act.setPadFx2 (deck, fx, false);
            SlowLog::noteControl ("pad FX2, deck " + L + ", pad " + juce::String ((note & 0x07) + 1) + ": " + PadFx2::nameOf (fx) + " solto");
            updateLights (false);
        }
    }
}

void ControllerHub::handleFx2Pad (int deck, int pad)
{
    const juce::String L = deckLetter (deck);
    const auto fx = (PadFx2::Effect) juce::jlimit (0, PadFx2::numEffects - 1, pad);
    const auto name = PadFx2::nameOf (fx);

    if (! act.setPadFx2 || ! act.isPadFx2On)
        return;

    // Como no rekordbox (decisao do DJ, 07/12): liga ao apertar e desliga ao soltar (handlePadRelease).
    const bool on = true;
    const bool now = act.setPadFx2 (deck, fx, on);

    if (on && ! now)
    {
        // Beatgrid, Pan, Cut e Gate seguem as batidas: sem o BPM da faixa nao ligam.
        announce (tr (Txt::Fx2NeedsBpm, name, L));
        SlowLog::noteControl ("pad FX2, deck " + L + ", pad " + juce::String (pad + 1) + ": sem BPM");
        return;
    }

    announce (tr (on ? Txt::EffectOn : Txt::EffectOff, name, L));

    // O knob LEVEL/DEPTH passa a mexer neste efeito.
    if (on)
    {
        knobDeck = deck;
        knobFx = fx;
        knobFx2 = true;
    }
    else if (knobFx2 && knobDeck == deck && knobFx == fx)
    {
        knobDeck = knobFx = -1;
        knobFx2 = false;
    }

    SlowLog::noteControl ("pad FX2, deck " + L + ", pad " + juce::String (pad + 1) + ": " + PadFx2::nameOf (fx)
                          + (on ? " ligado" : " desligado"));
}

juce::Array<int> ControllerHub::beatFxDecks() const
{
    if (fxCh1 && ! fxCh2) return { 0 };
    if (fxCh2 && ! fxCh1) return { 1 };
    return { 0, 1 };
}

juce::String ControllerHub::beatFxTarget() const
{
    const auto decks = beatFxDecks();
    return decks.size() == 2 ? tr (Txt::BothDecks) : deckLetter (decks[0]);
}

void ControllerHub::handleBeatFx (int status, int note, int value)
{
    // A chave CH SELECT manda a posicao tambem ao conectar: guarda sempre, mesmo no silencio inicial.
    // FLX4: CH1 em 0x94/0x10 e CH2 em 0x95/0x11, cada um liga ou desliga (os dois desligados = Master).
    // DDJ-400: as tres posicoes no 0x94: 0x10 CH1, 0x11 CH2, 0x14 MASTER (so a posicao nova chega ligada).
    // Antes o CH2 da DDJ-400 nao era reconhecido: o efeito continuava no Deck A.
    if (status == 0x94 && (note == 0x11 || note == 0x14))
    {
        if (value != 0x7F)
            return;

        fxCh1 = false;
        fxCh2 = note == 0x11;
        say ("fxch", tr (Txt::BeatFxChannel, beatFxTarget()));
        return;
    }

    if (status == 0x94 && note == 0x10)
    {
        // Na DDJ-400 sair do CH1 manda 0x10 desligado e logo a posicao nova: so a ligada importa.
        if (value == 0x7F) { fxCh1 = true; fxCh2 = false; }
        else               fxCh1 = false;
        say ("fxch", tr (Txt::BeatFxChannel, beatFxTarget()));
        return;
    }

    if (status == 0x95 && note == 0x11) { fxCh2 = value == 0x7F; say ("fxch", tr (Txt::BeatFxChannel, beatFxTarget())); return; }

    if (value == 0 || nowMs() < quietUntil)
        return;

    const juce::String selectedName = fxName (fxSelected);

    switch (note)
    {
        case 0x63:      // SELECT: proximo efeito
        case 0x64:      // SHIFT + SELECT: efeito anterior
        {
            fxSelected = (fxSelected + (note == 0x63 ? 1 : numFx - 1)) % numFx;
            knobDeck = knobFx = -1;     // o knob volta a mexer no efeito do Beat FX
            const bool on = act.isEffectOn && act.isEffectOn (beatFxDecks()[0], fxSelected);
            announce (tr (on ? Txt::BeatFxSelectOn : Txt::BeatFxSelectOff, fxName (fxSelected)));
            break;
        }

        case 0x66:      // SHIFT + BEAT esquerda (codigo provavel; tambem vale o Shift segurado com o 0x4A)
            if (act.reanalyseAll) act.reanalyseAll();
            break;

        case 0x6B:      // SHIFT + BEAT direita (manual: BPM Tap): o tap do deck do Beat FX
            if (act.tap)
                for (int d : beatFxDecks())
                    act.tap (d);
            break;

        case 0x4A:      // BEAT esquerda / direita: tempo do Eco
        case 0x4B:
        {
            // SHIFT + BEAT esquerda: analisa o BPM de novo (como no VirtualDJ).
            if (note == 0x4A && (shift[0] || shift[1]) && act.reanalyseAll)
            {
                act.reanalyseAll();
                break;
            }

            if (fxSelected != 1 || ! act.nudgeEchoTime)
            {
                announce (tr (Txt::BeatChangesEcho));
                break;
            }

            juce::String text;

            for (int d : beatFxDecks())
                text = act.nudgeEchoTime (d, note == 0x4B ? 1 : -1);

            announce (tr (Txt::EchoValue, text));
            break;
        }

        case 0x47:      // ON/OFF
        {
            if (! act.setEffect || ! act.isEffectOn)
                break;

            const auto decks = beatFxDecks();
            const bool on = ! act.isEffectOn (decks[0], fxSelected);

            for (int d : decks)
                act.setEffect (d, fxSelected, on);

            knobDeck = knobFx = -1;     // o knob volta a mexer no efeito do Beat FX

            announce (tr (on ? Txt::EffectOn : Txt::EffectOff, selectedName, beatFxTarget()));
            break;
        }

        case 0x43:      // SHIFT + ON/OFF: desliga todos os efeitos
        {
            if (act.setEffect)
                for (int d = 0; d < 2; ++d)
                    for (int fx = 0; fx < numFx; ++fx)
                        act.setEffect (d, fx, false);

            if (act.setPadFx2)
                for (int d = 0; d < 2; ++d)
                    for (int fx = 0; fx < PadFx2::numEffects; ++fx)
                        act.setPadFx2 (d, fx, false);

            announce (tr (Txt::EffectsAllOff));
            break;
        }

        default: break;
    }

    updateLights (false);
}

//==============================================================================
// Outras controladoras e mapeamentos do usuario
//==============================================================================
juce::String ControllerHub::midiReport() const
{
    juce::String s = T ("Entradas MIDI: ");
    const auto inputs = juce::MidiInput::getAvailableDevices();

    if (inputs.isEmpty())
        s << T ("nenhuma. ");

    for (auto& d : inputs)
    {
        bool open = d.name == connectedDevice;
        const OtherDevice* dev = nullptr;

        for (auto& o : others)
            if (o->name == d.name)
            {
                open = true;
                dev = o.get();
            }

        s << d.name << (open ? T (", aberta") : T (", não aberta"));

        if (auto st = midiStats.find (d.name); st != midiStats.end() && st->second.reopened > 0)
            s << T (", reaberta sozinha por estar muda");

        if (dev != nullptr)
            s << ", " << (int) dev->map.size() << T (" controles no mapa") << (dev->output != nullptr ? T (", luzes ok") : T (", sem saída para as luzes"));

        auto it = midiStats.find (d.name);

        if (it == midiStats.end() || it->second.received == 0)
            s << T (", nenhuma mensagem recebida. ");
        else
            s << ", " << it->second.received << T (" mensagens, ") << it->second.recognised << T (" reconhecidas, a última ")
              << ControllerMap::describeMidi (it->second.lastStatus, it->second.lastData1) << T (" valor ") << it->second.lastValue << ". ";
    }

    auto unknown = midiStats.find ("?");

    if (unknown != midiStats.end())
        s << unknown->second.received << T (" mensagens de origem desconhecida. ");

    if (learnCallback != nullptr)
        s << T ("Mappers aprendendo em ") << learnDevice << ". ";

    // Pads: o toque espera a janela antes de virar som (fora isso, so o buffer da placa).
    if (padHits > 0)
        s << T ("Pads do sampler: ") << padHits << T (" toques, espera média de ")
          << juce::String (padWaitSumMs / padHits, 1).replaceCharacter ('.', ',') << T (" ms, maior ")
          << juce::String (padWaitMaxMs, 1).replaceCharacter ('.', ',') << T (" ms. ");

    return s;
}

juce::String ControllerHub::connectedName() const
{
    juce::StringArray names;

    if (connectedDevice.isNotEmpty())
        names.add (connectedDevice.containsIgnoreCase ("DDJ-400") ? "DDJ-400" : "DDJ-FLX4");

    for (auto& o : others)
        names.add (o->model);

    return names.joinIntoString (" e ");
}

int ControllerHub::userMappingCount() const
{
    int n = (int) flx4UserMap.size();

    for (auto& o : others)
        for (auto& e : o->map)
            if (e.user)
                ++n;

    return n;
}

juce::StringArray ControllerHub::userMappingNames() const
{
    juce::StringArray names;

    for (auto& e : flx4UserMap)
        names.add (ControllerMap::labelFor (e.act, e.deck, e.param) + " (" + ControllerMap::describeMidi (e.status, e.data1) + ")");

    for (auto& o : others)
        for (auto& e : o->map)
            if (e.user)
                names.add (ControllerMap::labelFor (e.act, e.deck, e.param) + " (" + o->model + ", " + ControllerMap::describeMidi (e.status, e.data1) + ")");

    return names;
}

juce::StringArray ControllerHub::availableDevices()
{
    juce::StringArray names;

    for (auto& d : juce::MidiInput::getAvailableDevices())
        names.add (d.name);

    return names;
}

std::vector<MapEntry> ControllerHub::buildMap (const juce::String& deviceName)
{
    std::vector<MapEntry> map;

    // Primeiro o que o usuario ensinou: assim ele vale mais que o mapa pronto.
    for (auto& u : ControllerMap::userMap (deviceName))
    {
        MapEntry e;

        if (ControllerMap::toEntry (u, e))
            map.push_back (e);
    }

    if (ControllerMap::isFlx4Family (deviceName))
        return map;

    // Depois o mapa pronto, sem os controles que o usuario tomou para si.
    // Fader de 14 bits: se o usuario ensinou uma das partes, a outra parte tambem sai do mapa pronto.
    auto taken = [&map] (int status, int data1)
    {
        for (auto& u : map)
            if (u.user && u.status == status && u.data1 == data1)
                return true;

        return false;
    };

    for (auto& e : ControllerMap::builtIn (deviceName))
    {
        // A parte baixa do fader de 14 bits: logo depois (RMX 2) ou 32 depois (padrao MIDI).
        const int distancia = e.style == Style::lsb14 && e.amount > 0.0 ? (int) e.amount : 1;
        const bool partnerTaken = (e.style == Style::msb14 && (taken (e.status, e.data1 + 1) || taken (e.status, e.data1 + 32)))
                               || (e.style == Style::lsb14 && taken (e.status, e.data1 - distancia));

        if (! taken (e.status, e.data1) && ! partnerTaken)
            map.push_back (e);
    }

    return map;
}

void ControllerHub::loadButton (int deck, bool pressed, DeviceState& st)
{
    // Carrega no instante do aperto, como o Serato (decisao do DJ, 18/12, 0.81-beta6). Antes o LOAD so
    // agia ao soltar e ainda esperava 450 ms por um segundo toque: uns 0,7 s de nada, e o Play apertado
    // logo depois tocava a faixa antiga. O segundo toque rapido troca pela copia do outro deck ("doubles"),
    // e segurar por meio segundo continua tirando a faixa (o SHIFT + LOAD ja tem funcao em varias mesas).
    if (pressed)
    {
        const double now = nowMs();
        st.loadDownAt[deck] = now;
        st.pendingLoadAt[deck] = -1.0;

        if (st.lastLoadAt[deck] >= 0.0 && now - st.lastLoadAt[deck] < doubleTapMs)
        {
            st.lastLoadAt[deck] = -1.0;
            if (act.cloneDeck) act.cloneDeck (deck);
            return;
        }

        st.lastLoadAt[deck] = now;
        if (act.load) act.load (deck);
        return;
    }

    if (st.loadDownAt[deck] < 0.0)
        return;     // soltou sem ter apertado (ao conectar, por exemplo)

    const double held = nowMs() - st.loadDownAt[deck];
    st.loadDownAt[deck] = -1.0;

    if (held >= 500.0)
    {
        st.lastLoadAt[deck] = -1.0;
        if (act.unload) act.unload (deck);
    }
}

void ControllerHub::runHeld (DeviceState& st)
{
    if (st.held.key < 0 || nowMs() < st.held.nextAt)
        return;

    st.held.nextAt = nowMs() + st.held.every;
    repeating = true;
    runEntry (st.held.entry, 127, st, st.held.status, st.held.data1);
    repeating = false;
}

void ControllerHub::runSyncHold()
{
    // Como o SYNC_LONG do mapa do VirtualDJ para a FLX2 (pitch_reset; decisao do DJ, 22/12, para a 0.82): o
    // aperto faz o Sync na hora, como sempre; segurando 1 segundo, o tempo volta a 0%.
    for (int d = 0; d < 2; ++d)
    {
        auto& desde = flx4State.syncDownAt[d];

        if (desde >= 0.0 && nowMs() - desde >= syncHoldMs)
        {
            desde = -1.0;
            SlowLog::noteControl ("SYNC segurado, deck " + deckLetter (d) + ": tempo a 0%");
            if (act.resetTempo) act.resetTempo (d);
        }
    }
}

void ControllerHub::runPendingLoads()
{
    auto run = [this] (DeviceState& st)
    {
        for (int d = 0; d < 2; ++d)
        {
            if (st.pendingLoadAt[d] >= 0.0 && nowMs() - st.pendingLoadAt[d] >= doubleTapMs)
            {
                st.pendingLoadAt[d] = -1.0;
                if (act.load) act.load (d);
            }
        }
    };

    run (flx4State);

    for (auto& o : others)
        run (o->state);
}

void ControllerHub::volumeMoved (int deck, double v, bool quiet, DeviceState& st)
{
    const double before = st.lastVolume[deck];
    st.lastVolume[deck] = v;

    // Ao conectar (a mesa informa a posicao de tudo) ou com a opcao desligada: so guarda onde esta.
    if (quiet || before < 0.0 || ! Settings::faderStart())
        return;

    // A caixa do Config e para as mesas sem Fader Start de fabrica (decisao do DJ, 14/12). A FLX4 e a DDJ-400 tem
    // o deles (SHIFT + fader, notas 0x66 e 0x52): a caixa nao vale nelas.
    if (&st == &flx4State)
        return;

    constexpr double zero = 0.02;
    const bool wasZero = before <= zero, isZero = v <= zero;
    const bool playing = act.isPlaying && act.isPlaying (deck);
    const bool loaded = act.isLoaded && act.isLoaded (deck);

    if (wasZero && ! isZero && loaded && ! playing)
    {
        if (act.togglePlay) act.togglePlay (deck);
    }
    else if (! wasZero && isZero && playing)
    {
        if (act.cue) act.cue (deck);       // tocando, o Cue volta ao ponto de cue e pausa
    }
}

void ControllerHub::reopenSilentInputs()
{
    for (auto& o : others)
    {
        // A mesa so manda mensagens quando o DJ mexe nela. Enquanto nada chegou, a porta pode estar
        // "muda" (o Windows ligou a porta antes da mesa ficar pronta): reabre aos 5 s, 15 s, 30 s e
        // depois a cada minuto, ate a primeira mensagem chegar. Reabrir uma porta sem uso nao atrapalha nada.
        if (o->simulated || o->reopened || o->input == nullptr)
            continue;

        auto it = midiStats.find (o->name);

        if (it != midiStats.end() && it->second.received > 0)
        {
            o->reopened = true;     // esta funcionando: nao mexe mais
            continue;
        }

        static constexpr double waits[] = { 5000.0, 15000.0, 30000.0 };
        const double wait = o->reopenCount < 3 ? waits[o->reopenCount] : 30000.0 + 60000.0 * (o->reopenCount - 2);

        if (nowMs() - o->openedAt < wait)
            continue;

        ++o->reopenCount;
        const SlowLog::Scope slow ("reabrir a porta muda da controladora " + o->name);

        for (auto& d : juce::MidiInput::getAvailableDevices())
        {
            if (d.name != o->name)
                continue;

            o->input->stop();
            o->input.reset();
            o->input = juce::MidiInput::openDevice (d.identifier, this);

            if (o->input != nullptr)
            {
                o->input->start();
                ++midiStats[o->name].reopened;
            }

            break;
        }
    }

    // Nao conseguiu reabrir: sai da lista, e a busca de 2 em 2 segundos tenta de novo.
    others.erase (std::remove_if (others.begin(), others.end(),
                                  [] (const std::unique_ptr<OtherDevice>& o) { return ! o->simulated && o->input == nullptr; }),
                  others.end());
}

void ControllerHub::reconnectOthers()
{
    for (auto& o : others)
        closeOther (*o, false);

    others.clear();
    failedOpen.clear();
    const juce::ScopedValueSetter<bool> s (silentConnect, true);
    scanDevices();
}

void ControllerHub::reloadUserMaps()
{
    userMapCache.clear();
    failedOpen.clear();

    if (connectedDevice.isNotEmpty())
        flx4UserMap = buildMap (connectedDevice);

    for (auto& o : others)
        o->map = buildMap (o->name);
}

bool ControllerHub::canalNoMapa (const std::vector<MapEntry>& map, int channel)
{
    for (auto& e : map)
        if ((e.status & 0x0F) == channel)
            return true;

    return false;
}

const MapEntry* ControllerHub::findEntry (const std::vector<MapEntry>& map, int status, int data1) const
{
    for (auto& e : map)
        if (e.status == status && e.data1 == data1)
            return &e;

    return nullptr;
}

void ControllerHub::openOther (const juce::MidiDeviceInfo& info)
{
    const SlowLog::Scope slow ("abrir a controladora " + info.name);
    SlowLog::noteEvent ("controladora conectada: " + info.name);

    auto dev = std::make_unique<OtherDevice>();
    dev->name = info.name;
    dev->model = ControllerMap::knownModel (info.name);

    if (dev->model.isEmpty())
        dev->model = info.name;

    dev->state.jogSecondsPerTick = jogTickFor (dev->model);

    dev->input = juce::MidiInput::openDevice (info.identifier, this);

    if (dev->input == nullptr)
    {
        failedOpen[info.name] = nowMs() + 30000.0;
        return;
    }

    // A saida (luzes) costuma ter o mesmo nome, ou quase.
    for (auto& o : juce::MidiOutput::getAvailableDevices())
        if (o.name == info.name || (ControllerMap::knownModel (o.name) == ControllerMap::knownModel (info.name)
                                    && ControllerMap::knownModel (info.name).isNotEmpty()))
        {
            dev->output = juce::MidiOutput::openDevice (o.identifier);
            break;
        }

    dev->map = buildMap (info.name);

    dev->lights = luzesDaMesa (dev->model);

    if (dev->model == "Numark Mixtrack Pro")
    {
        // Comeca com tudo apagado.
        if (dev->output != nullptr)
            for (int n = 0x30; n <= 0x73; ++n)
                dev->output->sendMessageNow (juce::MidiMessage (0x90, n, 0));
    }
    else if (dev->model == "Hercules DJ Console RMX 2")
    {
        // Pede a posicao de todos os faders e knobs (mensagem da definicao do VirtualDJ para a RMX2):
        // assim o volume, o tempo e o EQ ja comecam como estao na mesa.
        if (dev->output != nullptr)
            dev->output->sendMessageNow (juce::MidiMessage (0xB0, 0x7F, 0x00));
    }
    else if (dev->model == "Pioneer DDJ-SB3")
    {
        // A SB3 so acende as luzes depois desta mensagem (Mixxx: Pioneer-DDJ-SB3-scripts.js, init).
        if (dev->output != nullptr)
        {
            const juce::uint8 acorda[] = { 0x00, 0x20, 0x7F, 0x03, 0x01 };
            dev->output->sendMessageNow (juce::MidiMessage::createSysExMessage (acorda, (int) sizeof (acorda)));
        }
    }

    dev->input->start();
    dev->openedAt = nowMs();

    // Ao conectar, as mesas costumam mandar a posicao dos controles: sem falas por 2 segundos.
    quietUntil = nowMs() + 2000.0;

    const bool known = ControllerMap::knownModel (info.name).isNotEmpty();

    if (! silentConnect && known)
        announce (tr (ControllerMap::isExperimental (dev->model) ? Txt::ControllerConnectedExperimental : Txt::ControllerConnectedName,
                      dev->model), false);

    updateOtherLights (*dev, true);
    others.push_back (std::move (dev));

    if (act.controllerConnected)
        act.controllerConnected();
}

void ControllerHub::closeOther (OtherDevice& dev, bool speak)
{
    const SlowLog::Scope slow ("fechar a controladora " + dev.name);
    if (speak)      // so quando ela some de verdade (o fechar do programa nao conta)
        SlowLog::noteEvent ("controladora desconectada: " + dev.name);

    if (dev.input != nullptr)
        dev.input->stop();

    // Apaga as luzes so se a mesa ainda estiver ligada (speak = false: o DJ pediu para reconectar).
    // Com o cabo tirado, mandar mensagem para a porta que sumiu pode prender a tela.
    if (dev.output != nullptr && ! speak)
        for (auto& l : dev.lights)
            dev.output->sendMessageNow (juce::MidiMessage ((juce::uint8) l.status, (juce::uint8) l.data1, (juce::uint8) 0));

    if (speak && ControllerMap::knownModel (dev.name).isNotEmpty())
        announce (tr (Txt::ControllerDisconnectedName, dev.model), false);

    dev.input.reset();
    dev.output.reset();
}

std::vector<ControllerHub::Light> ControllerHub::luzesDaMesa (const juce::String& model)
{
    std::vector<Light> l;

    // Liga a mesma luz no codigo normal e no do SHIFT (a mesa mostra a que estiver valendo).
    auto botao = [&l] (int status, std::initializer_list<int> notas, int on, int what, int deck, int param = 0, int off = 0)
    {
        for (auto n : notas)
            l.push_back ({ status, n, on, what, deck, param, off });
    };

    if (model == "Numark Mixtrack Pro")
    {
        const int play[2] = { 0x3b, 0x42 }, cue[2] = { 0x33, 0x3c }, pfl[2] = { 0x65, 0x66 },
                  hc[2] = { 0x5a, 0x5e }, loop[2] = { 0x53, 0x56 }, del[2] = { 0x59, 0x5d }, scratch[2] = { 0x48, 0x50 }, keylock[2] = { 0x51, 0x52 };

        for (int d = 0; d < 2; ++d)
        {
            botao (0x90, { play[d] }, 0x64, 0, d);
            botao (0x90, { cue[d] }, 0x64, 1, d);
            botao (0x90, { pfl[d] }, 0x64, 2, d);

            for (int i = 0; i < 3; ++i)
                botao (0x90, { hc[d] + i }, 0x64, 3, d, i);

            for (int i = 0; i < 3; ++i)
                botao (0x90, { loop[d] + i }, 0x64, 4, d);

            botao (0x90, { del[d] }, 0x64, 5, d);
            botao (0x90, { scratch[d] }, 0x64, 7, d);     // Scratch aceso = vinyl mode ligado
            botao (0x90, { keylock[d] }, 0x64, 8, d);     // KEYLOCK aceso = trava de tom ligada
        }
    }
    else if (model == "Hercules DJ Console RMX 2")
    {
        const int play[2] = { 0x21, 0x32 }, cue[2] = { 0x22, 0x33 }, pfl[2] = { 0x2e, 0x3f },
                  hc[2] = { 0x09, 0x19 }, kill[2] = { 0x28, 0x39 };

        for (int d = 0; d < 2; ++d)
        {
            botao (0x90, { play[d] }, 0x7f, 0, d);
            botao (0x90, { cue[d] }, 0x7f, 1, d);
            botao (0x90, { pfl[d] }, 0x7f, 2, d);

            for (int i = 0; i < 4; ++i)
                botao (0x90, { hc[d] + i }, 0x7f, 3, d, i);

            for (int i = 0; i < 3; ++i)
                botao (0x90, { kill[d] + i }, 0x7f, 6, d, i);
        }
    }
    else if (model == "Hercules DJControl Inpulse 500" || model == "Hercules DJControl Inpulse 300")
    {
        // Mixxx (Hercules-DJControl-Inpulse-500-script.js e Hercules_DJControl_Inpulse_300.midi.xml): deck A no
        // canal 2, B no 3, o SHIFT 3 canais depois; pads nos canais 7 e 8, hot cues nas notas 0x00 a 0x07 (com
        // SHIFT, 0x08 a 0x0F). Os pads da 500 sao coloridos (0x7F = branco); na 300 o Mixxx usa 0x7E.
        const bool i500 = model.contains ("500");
        const int corDoPad = i500 ? 0x7F : 0x7E;

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x91 + d, NS = 0x94 + d, P = 0x96 + d;

            for (auto st : { N, NS })
            {
                botao (st, { 0x07 }, 0x7F, 0, d);                        // PLAY
                botao (st, { 0x06 }, 0x7F, 1, d);                        // CUE
                botao (st, { 0x01 }, 0x7F, 9, d);                        // SLIP
                botao (st, { 0x03 }, 0x7F, 7, d);                        // VINYL
                botao (st, i500 ? std::initializer_list<int> { 0x09, 0x0A } : std::initializer_list<int> { 0x09 },
                       0x7F, 4, d);                                      // LOOP (In/Out na 500)
            }

            botao (N, { 0x0C }, 0x7F, 2, d);                             // fone

            for (int i = 0; i < 8; ++i)
                botao (P, { i, i + 8 }, corDoPad, 3, d, i);              // hot cues (modo HOT CUE)
        }
    }
    else if (model == "Numark Mixtrack Pro FX" || model == "Numark Mixtrack Platinum FX")
    {
        // Mixxx (Numark-Mixtrack-Pro-FX-scripts.js e ...Platinum-FX-scripts.js): o botao apagado fica com a luz
        // fraca (1) e o aceso forte (0x7F). Deck A no canal 1, B no 2, o SHIFT nas notas + 4; pads nos canais
        // 5 e 6, notas 0x14 a 0x1B (com SHIFT, 0x1C a 0x23).
        const bool platinum = model.contains ("Platinum");

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x90 + d, P = 0x94 + d;

            botao (N, { 0x00, 0x04 }, 0x7F, 0, d, 0, 0x01);              // PLAY
            botao (N, { 0x01, 0x05 }, 0x7F, 1, d, 0, 0x01);              // CUE
            botao (N, { 0x1B }, 0x7F, 2, d, 0, 0x01);                    // fone
            botao (N, { 0x07 }, 0x7F, 7, d, 0, 0x01);                    // SCRATCH

            if (platinum)
                botao (N, { 0x0D }, 0x7F, 8, d);                         // KEY LOCK (Mixxx: luz 0x0D)

            // Pads: a mesa manda as mesmas notas em todo modo, quem lembra o modo e o CAF-DJ. Os hot cues so
            // acendem no modo CUE; o botao do modo escolhido fica aceso (Cue 0x00, Auto Loop 0x0D, Fader Cuts
            // 0x07, Sampler 0x0B).
            for (int i = 0; i < 8; ++i)
                botao (P, { 0x14 + i, 0x1C + i }, 0x7F, 10, d, i, 0x01); // hot cues (modo CUE)

            botao (P, { 0x00 }, 0x7F, 11, d, 1, 0x01);
            botao (P, { 0x0D }, 0x7F, 11, d, 2, 0x01);
            botao (P, { 0x07 }, 0x7F, 11, d, 3, 0x01);
            botao (P, { 0x0B }, 0x7F, 11, d, 4, 0x01);
        }
    }
    else if (model == "Pioneer DDJ-SB3")
    {
        // Mixxx (Pioneer-DDJ-SB3-scripts.js, nonPadLeds e padLedControl): deck A no canal 1, B no 2; cada luz
        // tem um codigo normal e um com SHIFT. Pads nos canais 8 e 9, hot cues 0x00 a 0x07 (SHIFT: 0x08 a 0x0F).
        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x90 + d, P = 0x97 + d;

            botao (N, { 0x0B, 0x47 }, 0x7F, 0, d);                       // PLAY
            botao (N, { 0x0C, 0x48 }, 0x7F, 1, d);                       // CUE
            botao (N, { 0x54, 0x68 }, 0x7F, 2, d);                       // fone
            botao (N, { 0x1A, 0x60 }, 0x7F, 8, d);                       // KEY LOCK
            botao (N, { 0x17 }, 0x7F, 7, d);                             // VINYL
            botao (N, { 0x40 }, 0x7F, 9, d);                             // SHIFT + VINYL = SLIP
            botao (N, { 0x14, 0x50 }, 0x7F, 4, d);                       // AUTO LOOP

            for (int i = 0; i < 8; ++i)
                botao (P, { i, i + 8 }, 0x7F, 3, d, i);                  // hot cues
        }
    }

    return l;
}

bool ControllerHub::lightState (int what, int deck, int param, const DeviceState& st) const
{
    switch (what)
    {
        case 0: return act.isPlaying && act.isPlaying (deck);
        case 1: return act.isLoaded && act.isLoaded (deck) && ! (act.isPlaying && act.isPlaying (deck));
        case 2: return act.isHeadphoneCue && act.isHeadphoneCue (deck);
        case 3: return act.hasHotCue && act.hasHotCue (deck, param);
        case 4: return act.isLoopActive && act.isLoopActive (deck);
        case 5: return st.deleteMode[deck];
        case 6: return st.killed[deck][param];
        case 7: return Settings::vinylModeDeck (deck);
        case 8: return act.isKeyLocked && act.isKeyLocked (deck);
        case 9: return act.isSlipOn && act.isSlipOn (deck);
        case 10: return st.proFxModo[deck] == 1 && act.hasHotCue && act.hasHotCue (deck, param);
        case 11: return st.proFxModo[deck] == param;
        default: return false;
    }
}

void ControllerHub::updateOtherLights (OtherDevice& dev, bool force)
{
    if (dev.output == nullptr)
        return;

    for (auto& l : dev.lights)
    {
        const int value = lightState (l.what, l.deck, l.param, dev.state) ? l.onValue : l.offValue;
        const int key = (l.status << 8) | l.data1;
        auto it = dev.lastLight.find (key);

        if (force || it == dev.lastLight.end() || it->second != value)
        {
            dev.output->sendMessageNow (juce::MidiMessage ((juce::uint8) l.status, (juce::uint8) l.data1, (juce::uint8) value));
            dev.lastLight[key] = value;
        }
    }
}

// Cada switch trata so as acoes do seu tipo (botao, knob sem fim ou fader).
JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wswitch-enum")
void ControllerHub::runEntry (const MapEntry& e, int value, DeviceState& st, int status, int data1)
{
    // Controle do "deck escolhido" (CMD DV-1): vale para o deck que os botoes A e B escolheram.
    if (e.deck == cafdj::focusDeck)
    {
        auto r = e;
        r.deck = juce::jlimit (0, 1, st.focusDeck);
        runEntry (r, value, st, status, data1);
        return;
    }

    // Hercules RMX 2 (manual do VirtualDJ 8, 0.81-beta2): o SHIFT e um botao comum. Segurado, Play, Cue, Sync,
    // Load e as setas da Biblioteca fazem a outra funcao (shiftAct). Os pads, o Rewind e Forward, o Pitch Bend e
    // o knob PARAM com SHIFT a propria mesa manda com outro codigo.
    if (e.act == Act::shift)
    {
        if (juce::isPositiveAndBelow (e.deck, 2))
            st.shiftDown[e.deck] = value > 0;
        return;
    }

    // MODE da RMX 2: a mesa nao conta o modo escolhido. O primeiro pad ou PARAM do deck depois do MODE faz a
    // funcao e, em seguida, o NVDA fala o modo (na fila, sem cortar a fala da funcao).
    if (e.act == Act::modeButton)
    {
        if (value > 0 && juce::isPositiveAndBelow (e.deck, 2))
            st.modePressed[e.deck] = true;
        return;
    }

    // MODE da Jogvision (guia rapido): segurado, o pad 1 a 4 escolhe o modo dos pads na propria mesa. O CAF-DJ
    // so fala o modo escolhido e o pad nao faz a funcao dele.
    if (e.act == Act::modeHold)
    {
        if (juce::isPositiveAndBelow (e.deck, 2))
            st.modeHeld[e.deck] = value > 0;
        return;
    }

    if (e.padMode >= 0 && juce::isPositiveAndBelow (e.deck, 2) && st.modeHeld[e.deck])
    {
        if (value > 0 && e.style == Style::button)
        {
            static const char* const modos[] = { "Hot Cue 1-4", "Samples 1-4", "Hot Cue 5-8", "Samples 5-8" };
            announce (tr (Txt::RmxPadMode, modos[data1 & 3], e.deck == 0 ? "A" : "B"));
        }
        return;
    }

    if (e.padMode >= 0 && juce::isPositiveAndBelow (e.deck, 2) && st.modePressed[e.deck]
        && (value > 0 || e.style == Style::relative))
    {
        st.modePressed[e.deck] = false;
        auto r = e;
        r.padMode = -1;
        runEntry (r, value, st, status, data1);
        static const char* const nomes[] = { "Effects", "Samples", "HotCues", "Loops" };
        announce (tr (Txt::RmxPadMode, nomes[juce::jlimit (0, 3, e.padMode)], e.deck == 0 ? "A" : "B"), false);
        return;
    }

    if (e.shiftAct != Act::notAvailable && e.style == Style::button)
    {
        const int key = (status << 8) | data1;
        const bool global = e.act == Act::browse || e.act == Act::browseEnter || e.act == Act::browseUp
                            || e.act == Act::browsePane;
        bool shifted;

        if (value > 0)
        {
            shifted = global ? (st.shiftDown[0] || st.shiftDown[1])
                             : (juce::isPositiveAndBelow (e.deck, 2) && st.shiftDown[e.deck]);

            if (shifted) st.shiftedPress.insert (key);
            else         st.shiftedPress.erase (key);
        }
        else
        {
            shifted = st.shiftedPress.count (key) > 0;
            st.shiftedPress.erase (key);
        }

        if (shifted)
        {
            auto r = e;
            r.act = e.shiftAct;
            r.param = e.shiftParam;
            r.shiftAct = Act::notAvailable;
            runEntry (r, value, st, status, data1);
            return;
        }
    }

    // Segurado meio segundo, faz outra coisa, uma vez (Loop In da Inpulse 300: loop de 4 batidas, manual).
    if (e.holdAct != Act::notAvailable && e.style == Style::button && ! repeating)
    {
        const int key = (status << 8) | data1;

        if (value > 0)
        {
            st.held.key = key;
            st.held.entry = e;
            st.held.entry.act = e.holdAct;
            st.held.entry.amount = e.holdAmount;
            st.held.entry.holdAct = Act::notAvailable;
            st.held.entry.shiftAct = Act::notAvailable;
            st.held.status = status;
            st.held.data1 = data1;
            st.held.every = 1.0e12;          // uma vez so
            st.held.nextAt = nowMs() + 500.0;
        }
        else if (st.held.key == key)
            st.held.key = -1;
    }

    // Segurado, repete (manual do VirtualDJ 8 da RMX 2: setas e Rewind/Forward), depois de meio segundo.
    if (e.repeat && e.style == Style::button && ! repeating)
    {
        const int key = (status << 8) | data1;

        if (value > 0)
        {
            st.held.key = key;
            st.held.entry = e;
            st.held.status = status;
            st.held.data1 = data1;
            st.held.every = e.act == Act::seekBeats ? 250.0 : 100.0;
            st.held.nextAt = nowMs() + 500.0;
        }
        else if (st.held.key == key)
            st.held.key = -1;
    }

    // Mixtrack Pro FX (0.80, manual que o DJ mandou em 11/12): a mesa manda as mesmas notas nos pads em
    // qualquer modo; quem lembra o modo e o CAF-DJ. Fileira de cima: o que o modo manda. Fileira de baixo,
    // em todos os modos (manual): Stutter, Faixa anterior, Procurar para tras e Procurar para a frente.
    if (e.act == Act::proFxPadMode)
    {
        if (value > 0 && juce::isPositiveAndBelow (e.deck, 2))
        {
            const auto L = deckLetter (e.deck);
            st.proFxModo[e.deck] = e.param;
            SlowLog::noteControl ("Modo dos pads " + L + ": " + juce::String (e.param));

            // Fader Cuts: a propria mesa mexe o crossfader (firmware); o CAF-DJ usa a curva de corte enquanto
            // algum deck estiver nesse modo (0.81-beta5).
            const bool cortes = st.proFxModo[0] == 3 || st.proFxModo[1] == 3;

            if (cortes != st.faderCuts && act.faderCutsModo)
                act.faderCutsModo (cortes);

            st.faderCuts = cortes;

            switch (e.param)
            {
                case 1:  announce (tr (Txt::PadModeHotCue, L)); break;
                case 2:  announce (tr (Txt::PadModeAutoLoop, L)); break;
                case 3:  announce (tr (Txt::PadModeFaderCuts, L)); break;
                default: announce (tr (Txt::PadModeSampler, L)); break;
            }
        }
        return;
    }

    // Mixtrack Pro (0.80, manual que o DJ mandou em 11/12): MODE alterna os tres botoes de loop. Manual: IN,
    // OUT e RELOOP. Autoloop: o IN corta o loop pela metade, o OUT liga um loop de 1 compasso (ou sai dele)
    // e o RELOOP dobra o loop - como o script do Mixxx (NumarkMixTrackPro.loopIn/loopOut/reLoop).
    if (e.act == Act::loopMode)
    {
        if (value > 0 && juce::isPositiveAndBelow (e.deck, 2))
        {
            const bool autoloop = ! st.autoloopMode[e.deck];
            st.autoloopMode[e.deck] = autoloop;
            SlowLog::noteControl (juce::String (autoloop ? "Autoloop " : "Loop manual ") + deckLetter (e.deck));
            announce (tr (autoloop ? Txt::LoopModeAuto : Txt::LoopModeManual, deckLetter (e.deck)));
        }
        return;
    }

    if (e.act == Act::loopButton && juce::isPositiveAndBelow (e.deck, 2))
    {
        auto r = e;
        r.style = Style::button;
        r.amount = 0.0;

        if (st.autoloopMode[e.deck])
        {
            // OUT com um loop ligado sai dele, de qualquer tamanho (0.80-beta3, teste do DJ de 12/12: depois
            // de cortar com o IN ou dobrar com o RELOOP, o OUT fazia outro loop de 4 batidas em vez de sair).
            // IN no minimo avisa que o OUT desliga. So no aperto, como os outros botoes.
            if (value > 0 && nowMs() >= quietUntil && e.param == 1 && act.isLoopActive && act.isLoopActive (e.deck) && act.exitLoop)
            {
                SlowLog::noteControl ("Sair do loop " + deckLetter (e.deck));
                act.exitLoop (e.deck);
                return;
            }

            if (value > 0 && nowMs() >= quietUntil && e.param == 0 && act.autoloopHalf)
            {
                SlowLog::noteControl ("Loop pela metade " + deckLetter (e.deck));
                act.autoloopHalf (e.deck);
                return;
            }

            switch (e.param)
            {
                case 0:  r.act = Act::loopHalf; break;
                case 1:  r.act = Act::autoLoop; r.amount = 4.0; break;     // 1 compasso
                default: r.act = Act::loopDouble; break;
            }
        }
        else
            r.act = e.param == 0 ? Act::loopIn : e.param == 1 ? Act::loopOut : Act::reloop;

        r.param = 0;
        runEntry (r, value, st, status, data1);
        return;
    }

    // Baby Scratch (0.81-beta5): o aperto e o soltar valem.
    if (e.act == Act::babyScratch)
    {
        if (act.babyScratch && juce::isPositiveAndBelow (e.deck, 2))
            act.babyScratch (e.deck, value > 0, e.param == 1);
        return;
    }

    // Loop Roll (0.81-beta5): como a censura, o aperto e o soltar valem.
    if (e.act == Act::loopRoll)
    {
        if (act.loopRoll && juce::isPositiveAndBelow (e.deck, 2))
            act.loopRoll (e.deck, value > 0, e.amount);
        return;
    }

    // Censura: segurar e soltar valem (o resto dos botoes so age no aperto).
    if (e.act == Act::censor)
    {
        if (act.censor && juce::isPositiveAndBelow (e.deck, 2))
            act.censor (e.deck, value > 0);
        return;
    }

    if (e.act == Act::proFxPad && juce::isPositiveAndBelow (e.deck, 2))
    {
        const int d = e.deck, pad = e.param;
        const bool shift = e.amount > 0.5;
        auto r = e;
        r.amount = 0.0;
        r.style = Style::button;

        if (pad >= 4)
        {
            switch (pad)
            {
                case 4:  r.act = Act::cuePlay; break;                       // Stutter
                case 5:  r.act = Act::loadPrevious; break;                  // Faixa anterior
                case 6:  r.act = Act::seekBack; break;
                default: r.act = Act::seekForward; break;
            }
        }
        else
        {
            switch (st.proFxModo[d])
            {
                case 2:
                {
                    const double batidas[4] = { 1.0, 2.0, 4.0, 8.0 };
                    r.act = Act::autoLoop;
                    r.amount = batidas[pad];
                    break;
                }
                case 3:
                    return;     // Fader Cuts: quem corta e a propria mesa, pelo crossfader (0.81-beta5)
                case 4:
                    r.act = shift ? Act::sampleStop : Act::sample;
                    r.deck = 0;
                    r.param = d * 4 + pad;      // deck A: sons 1 a 4; deck B: 5 a 8
                    break;
                default:
                    r.act = shift ? Act::hotCueClear : Act::hotCue;
                    r.param = pad;
                    break;
            }
        }

        runEntry (r, value, st, status, data1);
        return;
    }

    // Knobs sem fim do sampler (CMD DV-1): cada clique vale um aperto, para o lado do giro.
    if ((e.style == Style::relative || e.style == Style::relative64)
        && (e.act == Act::samplerPage || e.act == Act::samplerPitch || e.act == Act::samplerVolume || e.act == Act::samplerGroupVolume))
    {
        const int dlt = e.style == Style::relative64 ? value - 64 : (value < 64 ? value : value - 128);

        if (dlt != 0)
        {
            auto r = e;
            r.style = Style::button;
            r.param = dlt > 0 ? 1 : -1;
            runEntry (r, 127, st, status, data1);
        }
        return;
    }

    // Escolha do efeito em dois botoes (Hercules AIR+: pads FX 2 e 3, como o "effect select -1/+1" do
    // VirtualDJ): cada aperto vale um clique do knob sem fim, para o lado do param.
    if (e.act == Act::effectSelect && e.style == Style::button)
    {
        if (value > 0)
        {
            auto r = e;
            r.style = Style::relative;
            runEntry (r, e.param < 0 ? 127 : 1, st, status, data1);
        }
        return;
    }

    const bool quiet = nowMs() < quietUntil;
    const int d = e.deck;
    const juce::String L = deckLetter (d);
    int delta = e.style == Style::relative64 ? value - 64 : (value < 64 ? value : value - 128);

    // Valor de 0 a 1 para faders e knobs.
    double v = value / 127.0;

    // Fica no diagnostico o que o DJ fez na controladora (as teclas sao anotadas em outro lugar).
    // Botao: todo toque. Fader, knob ou jog: no maximo um por segundo, para nao encher o registro.
    // A escolha do efeito e anotada depois de mudar, com o nome do efeito (abaixo, em Act::effectSelect).
    if (! quiet && e.act != Act::notAvailable && e.act != Act::effectSelect && (e.style != Style::button || value > 0))
    {
        const int key = (int) e.act * 100 + d * 10 + juce::jlimit (0, 9, e.param);
        const double now = nowMs();
        auto& when = st.lastLogged[key];

        if (e.style == Style::button || now - when > 1000.0)
        {
            when = now;
            auto label = ControllerMap::labelFor (e.act, d, e.param);

            // FX da Mixtrack Pro (param -1): o labelFor achava o primeiro efeito da lista e o registro
            // dizia "Filtro LP liga e desliga" com qualquer efeito escolhido (diagnostico de 01/12).
            if (e.act == Act::effect && e.param < 0)
                label = "FX " + L + ": " + nomeDoKnob (st.fxChosen[d], L);

            // O vinyl mode e um so para os dois decks; o Scratch do B saia como "controle 55".
            if (e.act == Act::vinylMode)
                label = "Scratch " + L + " (vinyl mode)";

            // Funcoes do mapa pronto que nao estao na lista do Mappers (beta3): antes saiam como
            // "controle 57" (o toque no jog da Mixtrack Pro em 01/12, que parecia botao sem funcao).
            if (label.isEmpty())
            {
                switch (e.act)
                {
                    case Act::jogTouch:     label = "Mao no jog " + L; break;
                    case Act::slip:         label = "Slip " + L; break;
                    case Act::keySync:      label = "Key Sync " + L; break;
                    case Act::babyScratch:  label = juce::String ("Baby Scratch ") + (e.param == 1 ? "no hot cue " : "") + L; break;
                    case Act::loopRoll:     label = "Loop Roll " + L + " " + juce::String (e.amount, 4); break;
                    case Act::effectDepth:  label = "Forca do efeito " + L; break;
                    case Act::effectSelect: label = "Escolha do efeito " + L; break;
                    case Act::echoTime:     label = "Tempo do eco " + L; break;
                    case Act::cuePlay:      label = "Cue e Play " + L; break;
                    case Act::autoLoop:     label = "Loop automatico " + L; break;
                    case Act::eqKill:       label = "Corte do EQ " + L; break;
                    case Act::effectPick:   label = "Escolha do efeito das alavancas"; break;
                    case Act::effectLever:  label = "Alavanca de efeito " + L; break;
                    case Act::filterFxPick: label = "FX do knob Filter"; break;
                    case Act::airSensor:    label = e.param == 1 ? "AIR FX " + L : juce::String ("Sensor AIR"); break;
                    case Act::multiFx:      label = "MULTI FX " + L; break;
                    case Act::deckFocus:    label = "Escolhe o deck"; break;
                    case Act::keyNudge:     label = "Tom"; break;
                    case Act::loopMove:     label = "Mover o loop"; break;
                    case Act::samplerStopAll: label = "Para os sons do sampler"; break;
                    case Act::samplerPhones:  label = "Sampler no fone"; break;
                    case Act::samplerGroupVolume: label = "Volume do grupo do sampler"; break;
                    case Act::record:       label = "Gravar"; break;
                    case Act::autoCaf:      label = "Auto-CAF"; break;
                    case Act::flxPad:       label = "Pad " + L + ", nota 0x" + juce::String::toHexString (e.param).toUpperCase()
                                                    + (e.amount > 0.5 ? " com SHIFT" : ""); break;
                    case Act::flxPadMode:   label = "Modo dos pads " + L; break;
                    case Act::padMode:      label = "Modo dos pads " + L + ": " + juce::String (e.param); break;
                    case Act::tonePlayPad:  label = "TonePlay " + L + ", pad " + juce::String (e.param + 1); break;
                    case Act::tonePlayShift: label = "TonePlay " + L + ", SHIFT + pad " + juce::String (e.param + 1); break;
                    case Act::sampleStop:   label = "Sampler, SHIFT + pad " + juce::String (e.param + 1); break;
                    // Acoes novas da 0.81 (diagnostico do voluntario da Inpulse 500, 15/12: o Quant e o
                    // SHIFT + Quant saiam como "controle 88" e "controle 81").
                    case Act::quantize:     label = "Quantize (Quant)"; break;
                    case Act::tempoRange:   label = "Faixa do pitch " + L; break;
                    case Act::shift:        label = "SHIFT " + L; break;
                    case Act::seekBeats:    label = "Pular batidas " + L; break;
                    case Act::stopAtCue:    label = "Parar no cue " + L; break;
                    case Act::autoCafAdd:   label = "Faixa para o Auto-CAF"; break;
                    case Act::requestAdd:   label = "Faixa para Pedidos"; break;
                    case Act::transition:   label = "Transicao " + DeckEffects::nameOf ((DeckEffects::Transition) e.param) + " " + L; break;
                    case Act::padFxToggle:  label = PadFx2::nameOf ((PadFx2::Effect) e.param) + " " + L; break;
                    case Act::requestShow:  label = "Mostra os Pedidos"; break;
                    case Act::browsePane:   label = "Biblioteca, painel " + juce::String (e.param); break;
                    case Act::fxSlot:       label = "Efeito do botao " + juce::String (e.param + 1) + " " + L; break;
                    case Act::fxSlotNext:   label = "Troca o efeito do botao " + juce::String (e.param + 1) + " " + L; break;
                    case Act::loopOutExit:  label = "Loop Out ou sair " + L; break;
                    case Act::sizedLoop:    label = "Loop do tamanho escolhido " + L; break;
                    case Act::loopSize:     label = "Tamanho do loop " + L; break;
                    case Act::hotCueStep:   label = "Hot cue anterior ou seguinte " + L; break;
                    case Act::modeHold:     label = "MODE " + L; break;
                    case Act::modeButton:   label = "MODE " + L; break;
                    case Act::jogBeatJump:  label = "SHIFT + jog " + L; break;
                    case Act::crossfaderCurve: label = "Curva do crossfader"; break;
                    case Act::crossfaderOnOff: label = "Crossfader liga e desliga"; break;
                    default:                label = "controle " + juce::String ((int) e.act); break;
                }
            }

            // Knob sem fim do loop (Inpulse 500): "Loop pela metade B 1%" confundia; o valor e a direcao.
            if (e.act == Act::loopHalf && e.style == Style::relative)
                label = "Knob do loop " + L + (delta > 0 ? ": dobro" : ": metade");

            SlowLog::noteControl (e.style == Style::button || (e.act == Act::loopHalf && e.style == Style::relative) ? label
                                                           : label + " " + juce::String (juce::roundToInt (v * 100.0)) + "%");
        }
    }

    if (e.style == Style::absoluteInvert)
        v = 1.0 - v;
    else if (e.style == Style::msb14)
    {
        st.msb[(status << 8) | data1] = value;
        v = (value << 7) / 16383.0;
    }
    else if (e.style == Style::lsb14)
    {
        const int distancia = e.amount > 0.0 ? (int) e.amount : 1;
        auto it = st.msb.find ((status << 8) | (data1 - distancia));
        v = (((it != st.msb.end() ? it->second : 0) << 7) | value) / 16383.0;
    }

    // Botoes: so ao apertar (o Cue tambem ao soltar, como no CDJ).
    if (e.style == Style::button)
    {
        // Registro dos loops: os botoes de loop de qualquer controladora (apertar e soltar).
        if (e.act == Act::loopIn || e.act == Act::loopOut || e.act == Act::reloop || e.act == Act::autoLoop
            || e.act == Act::loopHalf || e.act == Act::loopDouble)
        {
            const char* name = e.act == Act::loopIn ? "LOOP IN" : e.act == Act::loopOut ? "LOOP OUT"
                             : e.act == Act::reloop ? "RELOOP" : e.act == Act::autoLoop ? "PAD DE LOOP"
                             : e.act == Act::loopHalf ? "LOOP PELA METADE" : "LOOP EM DOBRO";
            // Fora da janela (0.80-beta3): esta linha travou a tela de 1,3 s a 11 s a cada Loop Out
            // da Mixtrack Pro do DJ (logs de 12/12).
            EscritaFundo::acrescentar (Settings::dataFolder().getChildFile ("loops.txt"),
                                       juce::Time::getCurrentTime().formatted ("%d/%m %H:%M:%S") + "  Deck " + L
                                       + "  MIDI da controladora: " + name + " (" + ControllerMap::describeMidi (status, data1) + ")"
                                       + (value > 0 ? " apertado" : " solto") + (quiet ? " (ignorado: logo depois de conectar)" : "")
                                       + (e.user ? ", mapeamento do usuario" : "") + "\r\n", 300 * 1024);
        }

        // SHIFT + pad de efeito da RMX 2 (lista MIDI oficial: "Analog"): enquanto o dedo aperta, a mesa manda a
        // forca sem parar. So vale o comeco do toque.
        if (e.act == Act::fxSlotNext)
        {
            auto& antes = st.padPressure[(status << 8) | data1];
            const bool jaApertado = antes > 0;
            antes = value;

            if (jaApertado && value > 0)
                return;
        }

        if (e.act == Act::load && ! quiet)
        {
            loadButton (d, value > 0, st);
            return;
        }

        if (value == 0 && e.act == Act::cue && ! quiet && act.cueRelease)
        {
            act.cueRelease (d);
            return;
        }

        // Sensor de toque do jog (RMX 2): pega e solta o disco, como na FLX4.
        if (e.act == Act::jogTouch)
        {
            if (! quiet)
            {
                st.jogTouchSeen[d] = true;
                st.jogTouched[d] = value > 0;

                if (Settings::vinylModeDeck (d) && act.scratchTouch)
                    act.scratchTouch (d, value > 0);
            }

            return;
        }

        // Pitch bend (0.75-beta5, relato dos voluntarios da Numark): age enquanto o botao esta apertado
        // e volta ao soltar. Antes era um empurrao unico de 3% que sumia em 0,3 s: nao se ouvia nada.
        if ((e.act == Act::bendUp || e.act == Act::bendDown) && act.bendHold)
        {
            if (! quiet)
                act.bendHold (d, value > 0 ? (e.act == Act::bendUp ? 1 : -1) : 0);

            return;
        }

        // Chave do crossfader da Inpulse 500 (manual): Mix / Scratch (CC 0x0B) e a posicao Off (nota 0x18,
        // "crossfaderEnable" no Mixxx: 127 = ligado, 0 = desligado). Vale o aperto e o solto.
        if (e.act == Act::crossfaderCurve || e.act == Act::crossfaderOnOff)
        {
            if (quiet)
                return;

            if (e.act == Act::crossfaderCurve && act.crossfaderCurva)
                announce (act.crossfaderCurva (value > 63));
            else if (e.act == Act::crossfaderOnOff && act.crossfaderLigado)
                announce (act.crossfaderLigado (value > 0));

            return;
        }

        // Alavanca de efeito (DJM-S7): ligada, toca o efeito escolhido no canal; de volta ao meio, desliga.
        if (e.act == Act::effectLever)
        {
            if (quiet)
                return;

            const int fx = st.leverFx;

            if (value > 0)
            {
                if (fx == -10)      { if (act.backspin) act.backspin (d); }
                else if (fx == -11) { if (act.brake) act.brake (d); }
                else if (act.setEffect)
                {
                    act.setEffect (d, fx, true);
                    st.leverOn[d] = fx;
                    announce (tr (Txt::EffectOn, fxName (fx), L));
                }
            }
            else if (st.leverOn[d] >= 0 && act.setEffect)
            {
                act.setEffect (d, st.leverOn[d], false);
                st.leverOn[d] = -1;
            }

            return;
        }

        // Pads da FLX10 e da DDJ-1000: o motor de pads da FLX4 (as notas sao as mesmas). Soltar: o sampler no
        // modo Segurar para o som, e o PAD FX desliga.
        if (e.act == Act::flxPad)
        {
            if (quiet)
                return;

            const int note = e.param;

            if (value > 0)
                handlePad (d, note, e.amount > 0.5);
            else if (note >= samplerFirst && note < samplerFirst + 8 && act.samplerRelease)
                act.samplerRelease (samplerPad (d, note - samplerFirst));
            else
                handlePadRelease (d, note);

            return;
        }

        if (value == 0 && e.act == Act::sample && ! quiet && act.samplerRelease)
        {
            act.samplerRelease (e.param);
            return;
        }

        // Slip (0.81-beta5): soltar o pad do hot cue volta onde a musica estaria.
        if (value == 0 && e.act == Act::hotCue && ! quiet && act.hotCueRelease)
        {
            act.hotCueRelease (d, e.param);
            return;
        }

        if (value == 0 || quiet)
            return;

        switch (e.act)
        {
            case Act::play:         if (act.togglePlay) act.togglePlay (d); break;
            case Act::cue:          if (act.cue) act.cue (d); break;
            case Act::cuePlay:      if (act.cuePlay) act.cuePlay (d); break;
            case Act::toStart:      if (act.toStart) act.toStart (d); break;
            case Act::backspin:     if (act.backspin) act.backspin (d); break;
            case Act::brake:        if (act.brake) act.brake (d); break;
            case Act::filterFade:   if (act.filterFade) act.filterFade (d); break;
            case Act::keyLock:      if (act.keyLock) act.keyLock (d); break;
            case Act::slip:         if (act.toggleSlip) act.toggleSlip (d); break;
            case Act::keySync:      if (act.keySync) act.keySync (d); break;
            case Act::quantize:     if (act.toggleQuantize) announce (act.toggleQuantize()); break;
            case Act::vinylMode:
                // Botao Scratch da Numark: liga e desliga o vinyl mode SO do deck dele (beta4; antes valia
                // para os dois e o Config gravava). O que foi ensinado no Mappers (param -1) muda os dois.
                if (e.param < 0)
                {
                    const bool on = ! (Settings::vinylModeDeck (0) && Settings::vinylModeDeck (1));
                    Settings::setVinylModeDeck (0, on);
                    Settings::setVinylModeDeck (1, on);
                    announce (tr (on ? Txt::VinylModeOn : Txt::VinylModeOff));
                }
                else
                {
                    const bool on = ! Settings::vinylModeDeck (d);
                    Settings::setVinylModeDeck (d, on);
                    announce (tr (on ? Txt::VinylModeDeckOn : Txt::VinylModeDeckOff, L));
                }
                break;
            case Act::load:         if (act.load) act.load (d); break;
            case Act::pfl:          if (act.toggleHeadphoneCue) announce (act.toggleHeadphoneCue (d)); break;

            case Act::hotCue:
                if (act.hotCue) act.hotCue (d, e.param, st.deleteMode[d]);
                st.deleteMode[d] = false;
                break;

            case Act::hotCueClear:  if (act.hotCue) act.hotCue (d, e.param, true); break;

            case Act::filterFxPick:
            {
                // Inpulse 500 (lista MIDI oficial da Hercules, 07/12): FX1 a FX4 escolhem o efeito que o knob
                // Filter de cada deck controla; o mesmo botao de novo devolve o filtro. Ao trocar, o efeito
                // de antes desliga nos dois decks.
                const int antes = st.filterFx;

                if (antes >= 0 && act.setEffect)
                    for (int dk = 0; dk < 2; ++dk)
                        act.setEffect (dk, antes, false);

                st.filterFx = antes == e.param ? -1 : e.param;
                announce (st.filterFx >= 0 ? tr (Txt::FilterKnobEffect, fxName (st.filterFx)) : tr (Txt::FilterKnobFilter));
                break;
            }

            case Act::effectPick:
                // DJM-S7: escolhe o efeito das alavancas (fala so o nome).
                st.leverFx = e.param;
                announce (e.param == -10 ? tr (Txt::MapBackspin, juce::String()).trim()
                        : e.param == -11 ? tr (Txt::MapBrake, juce::String()).trim()
                                         : fxName (e.param));
                break;

            case Act::hotCueDeleteMode:
                st.deleteMode[d] = ! st.deleteMode[d];
                announce (tr (st.deleteMode[d] ? Txt::DeleteModeOn : Txt::DeleteModeOff, L));
                break;

            case Act::loopIn:       if (act.loopIn) act.loopIn (d); break;
            case Act::loopOut:      if (act.loopOut) act.loopOut (d); break;
            case Act::reloop:       if (act.reloopExit) act.reloopExit (d); break;
            case Act::loopHalf:     if (act.loopResize) act.loopResize (d, 0.5); break;
            case Act::loopDouble:   if (act.loopResize) act.loopResize (d, 2.0); break;
            case Act::autoLoop:     if (act.autoLoop) act.autoLoop (d, e.amount); break;

            case Act::effect:
                // param -1: o escolhido no knob ao lado (Mixtrack Pro). Freada e Fade com filtro acontecem
                // uma vez (o proprio deck fala), como as teclas 8 e 9 do modo Efeitos.
                if (e.param < 0 && st.fxChosen[d] == knobFreada)
                {
                    if (act.brake) act.brake (d);
                }
                else if (e.param < 0 && st.fxChosen[d] == knobFade)
                {
                    if (act.filterFade) act.filterFade (d);
                }
                else if (act.setEffect && act.isEffectOn)
                {
                    const int fx = e.param < 0 ? efeitoDoKnob (st.fxChosen[d]) : e.param;
                    const bool on = ! act.isEffectOn (d, fx);
                    act.setEffect (d, fx, on);
                    announce (tr (on ? Txt::EffectOn : Txt::EffectOff, fxName (fx), L));
                }
                break;

            // MASTER CUE da DDJ-SB3 (0.76, como no VirtualDJ): o Mix do fone vai todo para o Master e,
            // no aperto seguinte, volta todo para a pre-escuta.
            // param -1 ou +1 (Hercules AIR+, botoes CUE e MIX do fone): vai direto para so pre-escuta ou
            // so Master, como o headphone_mix 0% e 100% do VirtualDJ.
            case Act::headMix:
                st.headMixNoMaster = e.param != 0 ? e.param > 0 : ! st.headMixNoMaster;
                if (act.setHeadMix) announce (act.setHeadMix (st.headMixNoMaster ? 1.0 : -1.0));
                break;

            // MAGIC da Hercules AIR+ (pacote de mapeamentos do VirtualDJ que o DJ mandou): liga e desliga o
            // sensor AIR, que entao mexe no Level dos efeitos ligados (effectDepth param -3).
            // Jogvision (guia rapido e lista MIDI oficial da Hercules): AIR FX de cada deck liga a mao no
            // filtro; ao desligar, o filtro volta ao centro (a mao saindo nao pode deixar o som abafado).
            case Act::airSensor:
                if (e.param == 1)
                {
                    st.airDeck[d] = ! st.airDeck[d];
                    announce (tr (st.airDeck[d] ? Txt::AirFxOn : Txt::AirFxOff, L));

                    if (! st.airDeck[d])
                    {
                        st.filterPos[d] = 0.5;
                        if (act.setFilter) act.setFilter (d, 0.5);
                    }
                    break;
                }

                st.airOn = ! st.airOn;
                announce (tr (st.airOn ? Txt::AirSensorOn : Txt::AirSensorOff));
                break;

            // MULTI FX da Jogvision: ligado, o knob DRY > WET mexe nos 3 efeitos; desligado, so no FX1.
            case Act::multiFx:
                st.multiFx[d] = ! st.multiFx[d];
                announce (tr (st.multiFx[d] ? Txt::MultiFxOn : Txt::MultiFxOff, L));
                break;

            case Act::smartFader:   if (act.smartFader) act.smartFader(); break;
            case Act::record:       if (act.record) act.record(); break;
            case Act::autoCaf:      if (act.autoCaf) act.autoCaf(); break;
            case Act::flxPadMode:   handlePadMode (d, e.param); break;

            // Botoes de modo dos pads da Inpulse 500 (0.77, pedido do DJ em 09/12): a mesa troca sozinha o
            // que os pads mandam; o CAF-DJ so fala o modo (quem nao enxerga nao ve a luz do botao).
            // Os nomes seguem o DJUCED, o programa da Hercules (decisao do DJ, 13/12); onde o CAF-DJ ainda nao
            // tem a funcao do DJUCED, o Serato.
            case Act::padMode:
                switch (e.param)
                {
                    case 1: announce (tr (Txt::PadModeHotCue, L)); break;
                    // 2: Loop Roll, como no DJUCED (0.81-beta5; antes Auto Loop, que ficou no modo 7).
                    case 2: announce (tr (Txt::PadModeLoopRoll, L)); break;
                    case 3: announce (tr (Txt::PadModeNamedNotAvailable, "Slicer", L)); break;
                    case 4: announce (tr (Txt::PadModeSampler, L)); break;
                    case 5:
                        keyboardCue[d] = -1;        // como o Keyboard da FLX4: o proximo pad escolhe o hot cue
                        announce (tr (Txt::PadModeTonePlay, L));
                        break;
                    // 0.81 (DJUCED): 6 = FX; 7 = Slicer Loop, que o CAF-DJ ainda nao tem: Auto Loop, como no
                    // Serato DJ Pro.
                    case 6: announce (tr (Txt::PadModeFx, L)); break;
                    case 7: announce (tr (Txt::PadModeAutoLoop, L)); break;
                    case 8: announce (tr (Txt::PadModeBeatJump, L)); break;
                    default: break;
                }
                break;

            case Act::tonePlayPad:   handleKeyPad (d, e.param, false, true, true); break;
            case Act::tonePlayShift: handleKeyPad (d, e.param, true, true, true); break;

            // SHIFT + pad do Sampler: para o som, como diz o manual da Inpulse 500 (o mesmo SHIFT + pad
            // da FLX4: para nos modos Um toque e Stutter).
            case Act::sampleStop:
                if (act.sampler)
                    act.sampler (e.param, true);
                break;
            case Act::tempoReset:   if (act.resetTempo) act.resetTempo (d); break;
            case Act::unload:       if (act.unload) act.unload (d); break;
            case Act::reanalyse:    if (act.reanalyse) act.reanalyse (d); break;
            case Act::cloneDeck:    if (act.cloneDeck) act.cloneDeck (d); break;
            case Act::effectsOff:
                if (act.setEffect)
                    for (int dd = 0; dd < 2; ++dd)
                        for (int fx = 0; fx < numFx; ++fx)
                            act.setEffect (dd, fx, false);
                announce (tr (Txt::EffectsAllOff));
                break;

            case Act::eqKill:
                if (act.setEq)
                {
                    auto& killed = st.killed[d][e.param];
                    killed = ! killed;
                    announce (act.setEq (d, e.param, killed ? 0.0 : st.eqBefore[d][e.param]));
                }
                break;

            case Act::seekBack:     if (act.seek) act.seek (d, -5.0); break;
            case Act::seekForward:  if (act.seek) act.seek (d, 5.0); break;
            case Act::bendDown:     if (act.bend) act.bend (d, -3.0); break;
            case Act::bendUp:       if (act.bend) act.bend (d, 3.0); break;
            case Act::browse:       if (act.browse) announce (act.browse (e.param != 0 ? e.param : 1)); break;
            case Act::browseEnter:  if (act.browseEnter) announce (act.browseEnter()); break;
            case Act::browseUp:     if (act.browseUp) announce (act.browseUp()); break;

            case Act::tap:          if (act.tap) act.tap (d); break;
            case Act::sync:         if (act.sync) act.sync (d); break;
            case Act::metronome:    if (act.metronome) act.metronome (d); break;
            case Act::bpmHalf:      if (act.scaleBpm) act.scaleBpm (d, 0.5); break;
            case Act::bpmDouble:    if (act.scaleBpm) act.scaleBpm (d, 2.0); break;
            case Act::gridNudge:    if (act.nudgeGrid) act.nudgeGrid (d, e.param * 5.0); break;
            case Act::samplerPage:   if (act.samplerControl) announce (act.samplerControl (0, e.param)); break;
            case Act::samplerPitch:  if (act.samplerControl) announce (act.samplerControl (e.param == 0 ? 3 : 1, e.param)); break;
            case Act::samplerVolume: if (act.samplerControl) announce (act.samplerControl (2, e.param)); break;
            case Act::samplerStopAll: if (act.samplerControl) announce (act.samplerControl (6, 0)); break;
            case Act::samplerPhones:  if (act.samplerControl) announce (act.samplerControl (7, 0)); break;
            case Act::samplerGroupVolume: if (act.samplerControl) announce (act.samplerControl (8, e.param)); break;

            case Act::deckFocus:
                st.focusDeck = juce::jlimit (0, 1, e.param);
                announce (tr (Txt::DeckName, deckLetter (st.focusDeck)));
                break;

            case Act::sample:
                if (act.hasSample && ! act.hasSample (e.param))
                    announce (tr (Txt::SlotEmpty, act.samplerPadName ? act.samplerPadName (e.param) : tr (Txt::PadNumber, e.param + 1)));
                else if (act.sampler)
                {
                    act.sampler (e.param, false);
                    notePadHit();
                }
                break;

            case Act::tempoRange:
                // param -1 e +1 (SHIFT + Pitch Bend da RMX 2, manual do VirtualDJ 8): faixa anterior ou seguinte.
                if (e.param != 0 && act.stepTempoRange) announce (act.stepTempoRange (d, e.param));
                else if (act.cycleTempoRange)           announce (act.cycleTempoRange (d));
                break;

            // ----- Hercules RMX 2 pelo manual do VirtualDJ 8 (0.81-beta2) -----
            case Act::seekBeats:    if (act.seekBeats) act.seekBeats (d, e.amount); break;
            case Act::stopAtCue:    if (act.stopAtCueCycle) act.stopAtCueCycle (d); break;
            case Act::autoCafAdd:   if (act.autoCafAdd) announce (act.autoCafAdd()); break;
            case Act::requestAdd:   if (act.requestAdd) announce (act.requestAdd()); break;
            case Act::transition:   if (act.transition) act.transition (d, e.param); break;

            // Phonevox (Inpulse 300, modo FX, pad 6): liga num toque e desliga no outro, como o Flanger do pad 5.
            case Act::padFxToggle:
                if (act.setPadFx2 && act.isPadFx2On && juce::isPositiveAndBelow (e.param, (int) PadFx2::numEffects))
                {
                    const bool on = ! act.isPadFx2On (d, e.param);
                    const bool now = act.setPadFx2 (d, e.param, on);
                    announce (tr (now ? Txt::EffectOn : Txt::EffectOff, PadFx2::nameOf ((PadFx2::Effect) e.param), L));
                }
                break;
            case Act::requestShow:  if (act.requestShow) announce (act.requestShow()); break;
            case Act::browsePane:   if (act.browsePane) announce (act.browsePane (e.param)); break;

            case Act::fxSlot:
            {
                // Cada pad liga e desliga o efeito dele; da para somar varios (manual: "chain effect").
                const int slot = juce::jlimit (0, 3, e.param);
                const int fx = st.fxSlot[d][slot];

                if (act.setEffect && act.isEffectOn)
                {
                    const bool on = ! act.isEffectOn (d, fx);
                    act.setEffect (d, fx, on);
                    if (on) st.lastFxSlot[d] = slot;
                    announce (tr (on ? Txt::EffectOn : Txt::EffectOff, fxName (fx), L));
                }
                break;
            }

            case Act::fxSlotNext:
            {
                // SHIFT + pad: o efeito seguinte para aquele pad (sem repetir o de outro pad e sem o Loop Out,
                // que para o deck). Ligado, a troca vale na hora, como no VirtualDJ.
                const int slot = juce::jlimit (0, 3, e.param);
                const int antes = st.fxSlot[d][slot];
                int agora = antes;

                for (int passo = 0; passo < numFx; ++passo)
                {
                    agora = (agora + 1) % numFx;

                    if (agora == (int) DeckEffects::loopOut)
                        continue;

                    bool usado = false;

                    for (int outro = 0; outro < 4; ++outro)
                        if (outro != slot && st.fxSlot[d][outro] == agora)
                            usado = true;

                    if (! usado)
                        break;
                }

                st.fxSlot[d][slot] = agora;

                if (act.isEffectOn && act.setEffect && act.isEffectOn (d, antes))
                {
                    act.setEffect (d, antes, false);
                    act.setEffect (d, agora, true);
                }

                announce (tr (Txt::RmxFxPad, slot + 1, fxName (agora), L));
                break;
            }

            case Act::loopOutExit:
                if (act.isLoopActive && act.isLoopActive (d) && act.exitLoop) act.exitLoop (d);
                else if (act.loopOut) act.loopOut (d);
                break;

            case Act::sizedLoop:
                // param 1 (LOOP ON da Jogvision): com um loop ligado, de qualquer tamanho, sai dele.
                if (e.param == 1 && act.isLoopActive && act.isLoopActive (d))
                {
                    if (act.reloopExit) act.reloopExit (d);
                }
                else if (act.beatLoop)
                    act.beatLoop (d, st.loopBeats[d]);
                break;

            case Act::toEnd:        if (act.toEnd) act.toEnd (d); break;
            case Act::loadPrevious: if (act.loadPrevious) act.loadPrevious (d); break;
            case Act::loadNext:     if (act.loadNext) act.loadNext (d); break;
            case Act::browseOrLoad: if (act.browseOrLoad) announce (act.browseOrLoad (d)); break;
            case Act::speakTime:    if (act.positionText) announce (tr (Txt::TimeOfDeck, L, act.positionText (d))); break;

            case Act::notAvailable:
            {
                const Txt what[3] = { Txt::NotAvailableSync, Txt::NotAvailableKeyLock, Txt::NotAvailableEnd };
                announce (tr (what[juce::jlimit (0, 2, e.param)]));
                break;
            }

            default: break;
        }

        return;
    }

    // Knobs sem fim e jogs.
    if (e.style == Style::relative || e.style == Style::relative64)
    {
        if (quiet)
            return;

        // Eco, nivel do efeito e Gain: ignora o tremido do knob (um passo solto, ou ida e volta).
        // A escolha do efeito nao passa por aqui: o knob dela "trava" a cada passo, como o Browser, e
        // manda uma mensagem por clique; o DJ gira devagar, um efeito de cada vez (na beta3 este
        // filtro jogava fora quase todo giro e o efeito nao mudava - teste do DJ de 01/12).
        if (e.act == Act::echoTime || e.act == Act::effectDepth || e.act == Act::trim)
        {
            auto& w = st.wiggle[(status << 8) | data1];
            const double now = nowMs();

            if (now - w.at > 400.0 || (w.sum != 0 && (w.sum > 0) != (delta > 0)))
                w.sum = 0;      // parado ha um tempo, ou mudou de sentido: comeca a contar de novo

            w.at = now;
            w.sum += delta;

            if (std::abs (w.sum) < 2)
                return;

            delta = w.sum;      // os passos guardados contam juntos
            w.sum = 0;
        }

        switch (e.act)
        {
            case Act::jog:
                // Com o Scratch (vinyl mode) ligado, o jog faz scratch tambem com a faixa tocando. Jog que sente
                // a mao (RMX 2): so com a mao em cima; sem a mao, empurra a musica de leve (acertar a batida).
                if (Settings::vinylModeDeck (d) && act.scratch && (! st.jogTouchSeen[d] || st.jogTouched[d]))
                    act.scratch (d, delta, st.jogSecondsPerTick);
                else if (act.jog)                          act.jog (d, delta, st.jogSecondsPerTick);
                if (act.isPlaying && ! act.isPlaying (d) && act.positionText && Settings::speakJogPosition())
                    sayAlways ("jog" + L, act.positionText (d));
                break;
            case Act::browse:   if (act.browse) announce (act.browse (delta)); break;

            // SHIFT + jog da Inpulse 500 (manual: "beatjump = very fast movement"): cada passo anda 0,1 s,
            // dez vezes o jog sozinho parado. Calibrar com o voluntario.
            case Act::jogBeatJump:
                if (act.seek) act.seek (d, delta * 0.1);
                break;

            // Knob sem fim do loop (Inpulse 500): para a direita dobra, para a esquerda corta pela metade.
            case Act::loopHalf:
            case Act::loopDouble:
                if (act.loopResize) act.loopResize (d, delta > 0 ? 2.0 : 0.5);
                break;

            case Act::trim:
                st.trim[d] = juce::jlimit (0.0, 1.0, st.trim[d] + delta / 100.0);
                if (act.setTrim) say ("trim" + L, act.setTrim (d, st.trim[d]));
                break;

            case Act::effectDepth:
            {
                // param -1 (0.76, CONTROL 1 da Mixtrack Pro, como no VirtualDJ): o Level dos efeitos
                // ligados do deck; sem nenhum ligado, o do efeito escolhido no SELECT (ou o Eco).
                juce::Array<int> alvos;

                if (e.param >= 0)
                    alvos.add (e.param);
                else if (e.param == -4)
                {
                    // Jogvision (guia rapido): com MULTI FX, os efeitos dos botoes FX1 a FX3; sem, so o do FX1.
                    for (int s2 = 0; s2 < (st.multiFx[d] ? 3 : 1); ++s2)
                        alvos.add (st.fxSlot[d][s2]);
                }
                else if (e.param == -2)
                {
                    // RMX 2 (manual do VirtualDJ 8): o efeito do ultimo pad ligado que ainda esta ligado; nenhum
                    // ligado, o do pad 1.
                    int slot = st.lastFxSlot[d];

                    if (slot < 0 || ! (act.isEffectOn && act.isEffectOn (d, st.fxSlot[d][slot])))
                    {
                        slot = 0;

                        for (int s2 = 3; s2 >= 0; --s2)
                            if (act.isEffectOn && act.isEffectOn (d, st.fxSlot[d][s2])) { slot = s2; break; }
                    }

                    alvos.add (st.fxSlot[d][slot]);
                }
                else
                {
                    for (int fx = 0; fx < numFx; ++fx)
                        if (act.isEffectOn && act.isEffectOn (d, fx))
                            alvos.add (fx);

                    if (alvos.isEmpty())
                        alvos.add (juce::jmax (0, efeitoDoKnob (st.fxChosen[d]) >= 0 ? efeitoDoKnob (st.fxChosen[d]) : (int) DeckEffects::echo));
                }

                // Le o nivel atual do efeito (0.77: tambem com efeito fixo, porque a CMD DV-1 tem um knob para
                // cada efeito do deck e eles nao podem dividir um nivel guardado).
                if (act.getEffectDepth)
                    st.depth[d] = act.getEffectDepth (d, alvos[0]);

                st.depth[d] = juce::jlimit (0.0, 1.0, st.depth[d] + delta / 50.0);

                for (auto fx : alvos)
                    if (act.setEffectDepth) act.setEffectDepth (d, fx, (float) st.depth[d]);

                say ("depth" + L, tr (Txt::EffectLevelDeck, fxName (alvos[0]), L, juce::roundToInt (st.depth[d] * 100.0)));
                break;
            }

            case Act::effectSelect:
            {
                // Uma posicao por clique, para um lado ou para o outro, dando a volta nas 9.
                const int antes = st.fxChosen[d];
                const int agora = (antes + (delta > 0 ? 1 : knobPosicoes - 1)) % knobPosicoes;
                st.fxChosen[d] = agora;
                SlowLog::noteControl ("Escolha do efeito " + L + ": " + nomeDoKnob (agora, L));
                const int fxAntes = efeitoDoKnob (antes), fxAgora = efeitoDoKnob (agora);
                const bool estavaLigado = fxAntes >= 0 && act.isEffectOn && act.isEffectOn (d, fxAntes);

                // Com o efeito ligado, a troca vale na hora (como no VirtualDJ): desliga o de antes e liga o
                // novo. Loop Out, Freada e Fade com filtro nao comecam sozinhos (param ou somem com o deck):
                // so ficam escolhidos para o FX.
                if (estavaLigado && act.setEffect)
                {
                    act.setEffect (d, fxAntes, false);

                    if (fxAgora >= 0 && fxAgora != (int) DeckEffects::loopOut)
                    {
                        act.setEffect (d, fxAgora, true);
                        announce (tr (Txt::EffectOn, fxName (fxAgora), L));
                        break;
                    }
                }

                // Fala na hora, a cada clique, como o Browser.
                announce (nomeDoKnob (agora, L));
                break;
            }

            case Act::echoTime:
                if (act.nudgeEchoTime) say ("echo" + L, tr (Txt::EchoDeckValue, L, act.nudgeEchoTime (d, delta > 0 ? 1 : -1)));
                break;

            // Filtro em knob sem fim (CMD DV-1): 2% por clique; passando pelo meio, para no desligado.
            case Act::filter:
            {
                const double antes = st.filterPos[d];
                double agora = juce::jlimit (0.0, 1.0, antes + delta / 50.0);

                if ((antes - 0.5) * (agora - 0.5) < 0.0 || std::abs (agora - 0.5) < 0.005)
                    agora = 0.5;

                st.filterPos[d] = agora;
                if (act.setFilter) say ("filtro" + L, act.setFilter (d, agora));
                break;
            }

            // ----- Knob PARAM da Hercules RMX 2 (manual do VirtualDJ 8, 0.81-beta2) -----
            case Act::loopSize:
            {
                // Tamanho do Auto Loop do pad 3, de 1/8 a 32 batidas. Com o loop ligado, o loop muda junto.
                const double antes = st.loopBeats[d];
                st.loopBeats[d] = juce::jlimit (0.125, 32.0, antes * (delta > 0 ? 2.0 : 0.5));

                if (act.isLoopActive && act.isLoopActive (d) && act.loopResize)
                {
                    if (st.loopBeats[d] != antes)
                        act.loopResize (d, delta > 0 ? 2.0 : 0.5);
                }
                else
                    announce (tr (Txt::RmxAutoLoopSize, textoDeBatidas (st.loopBeats[d]), L));
                break;
            }

            case Act::hotCueStep:   if (act.hotCueStep) act.hotCueStep (d, delta > 0 ? 1 : -1); break;
            case Act::samplerVolume: if (act.samplerControl) announce (act.samplerControl (2, delta > 0 ? 1 : -1)); break;
            case Act::gridNudge:    if (act.nudgeGrid) act.nudgeGrid (d, (delta > 0 ? 1 : -1) * 5.0); break;

            // Mover o loop (CMD DV-1): um tamanho do loop por clique.
            case Act::loopMove:
                if (act.loopMove) act.loopMove (d, delta > 0 ? 1 : -1);
                break;

            // Tom em knob sem fim (CMD DV-1): um semitom por clique.
            case Act::keyNudge:
                if (act.shiftKey) act.shiftKey (d, delta > 0 ? 1 : -1);
                break;

            default: break;
        }

        return;
    }

    // Faders e knobs comuns: ignora o tremido do potenciometro (ida e volta de um passo).
    if (e.style == Style::absolute || e.style == Style::absoluteInvert)
    {
        auto& p = st.pots[(status << 8) | data1];

        if (p.value >= 0)
        {
            const int diff = value - p.value;

            if (diff == 0)
                return;

            const int dir = diff > 0 ? 1 : -1;

            if (std::abs (diff) == 1 && p.dir != 0 && dir != p.dir)
                return;     // tremido: o valor guardado continua o de antes

            p.dir = dir;
        }

        p.value = value;
    }

    // Faders e knobs comuns.
    switch (e.act)
    {
        case Act::volume:
            if (act.setVolume) say ("vol" + L, act.setVolume (d, v));
            volumeMoved (d, v, quiet, st);
            break;

        case Act::tempo:
        {
            // param 1: o fader desta mesa e ao contrario (Mixtrack Pro FX, como o "invert" do Mixxx).
            const double sign = (Settings::controllerTempoInverted() ? -1.0 : 1.0) * (e.param == 1 ? -1.0 : 1.0);
            // O fader de tempo tem a sua propria opcao de fala (o BPM), separada dos outros faders.
            // A faixa do fader e a do deck (8%, ou 16% e 50% pela faixa do pitch, 0.80).
            const double faixa = act.tempoRange ? act.tempoRange (d) : 8.0;
            if (act.setTempo) sayTempo ("tempo" + L, act.setTempo (d, sign * (v * 2.0 - 1.0) * faixa));
            break;
        }

        case Act::eq:
            st.eqBefore[d][e.param] = v;
            st.killed[d][e.param] = false;
            if (act.setEq) say ("eq" + juce::String (e.param) + L, act.setEq (d, e.param, v));
            break;

        case Act::filter:
            // Sensor de proximidade da Jogvision (AIR FX ligado no deck): sem mao (0), filtro no centro; a mao
            // chegando perto abafa (passa-baixas), como no Serato DJ Intro e no Mixxx.
            if (e.param == -4)
            {
                if (! st.airDeck[d])
                    break;

                const double pos = 0.5 - 0.5 * v;
                st.filterPos[d] = pos;
                if (act.setFilter) say ("filtro" + L, act.setFilter (d, pos));
                break;
            }

            if (st.filterFx >= 0)
            {
                // Inpulse 500 com um FX escolhido: o knob e o efeito (centro = desligado; para qualquer
                // lado, mais efeito).
                const float depth = (float) juce::jlimit (0.0, 1.0, std::abs (v - 0.5) * 2.0);
                const bool on = depth > 0.05f;

                if (act.setEffectDepth) act.setEffectDepth (d, st.filterFx, depth);
                if (act.setEffect && act.isEffectOn && act.isEffectOn (d, st.filterFx) != on)
                    act.setEffect (d, st.filterFx, on);

                say ("filtro" + L, tr (Txt::EffectLevelDeck, fxName (st.filterFx), L, juce::roundToInt (depth * 100.0f)));
                break;
            }

            if (act.setFilter) say ("filtro" + L, act.setFilter (d, v * 2.0 - 1.0));
            break;
        case Act::trim:         if (act.setTrim) say ("trim" + L, act.setTrim (d, v)); break;

        // Knob FX da Inpulse 300 (FX_LVL na lista MIDI da Hercules; no DJUCED, o knob muda o jeito do efeito,
        // como a velocidade do eco): o knob de 0 a 127 escolhe um dos 6 tempos do Eco. So fala quando muda
        // de tempo; o teclado pode ter mexido no eco, por isso vai ao primeiro tempo e sobe ate o escolhido.
        case Act::echoTime:
        {
            const int alvo = juce::jlimit (0, 5, juce::roundToInt (v * 5.0));

            if (alvo == st.echoKnob[d] || ! act.nudgeEchoTime)
                break;

            st.echoKnob[d] = alvo;
            juce::String texto;

            for (int i = 0; i < 6; ++i)
                texto = act.nudgeEchoTime (d, -1);

            for (int i = 0; i < alvo; ++i)
                texto = act.nudgeEchoTime (d, 1);

            say ("echo" + L, tr (Txt::EchoDeckValue, L, texto));
            break;
        }
        case Act::effectDepth:
        {
            // param -3 (sensor AIR da Hercules AIR+): so com o MAGIC ligado; o Level dos efeitos ligados
            // nos dois decks. Sem efeito ligado, nao faz nada (a mao passando por cima nao fala sozinha).
            if (e.param == -3)
            {
                if (! st.airOn)
                    break;

                int primeiro = -1;

                for (int dk = 0; dk < 2; ++dk)
                    for (int fx = 0; fx < numFx; ++fx)
                        if (act.isEffectOn && act.isEffectOn (dk, fx))
                        {
                            if (act.setEffectDepth) act.setEffectDepth (dk, fx, (float) v);
                            if (primeiro < 0) primeiro = fx;
                        }

                if (primeiro >= 0)
                    say ("depth", tr (Txt::EffectLevel, fxName (primeiro), juce::roundToInt (v * 100.0)));
                break;
            }

            // param -2 (DJM-S7): o Level do efeito escolhido para as alavancas, nos dois decks.
            if (e.param == -2)
            {
                const int fx = st.leverFx >= 0 ? st.leverFx : (int) DeckEffects::echo;

                for (int dk = 0; dk < 2; ++dk)
                    if (act.setEffectDepth) act.setEffectDepth (dk, fx, (float) v);

                say ("depth", tr (Txt::EffectLevel, fxName (fx), juce::roundToInt (v * 100.0)));
                break;
            }

            // param -1 (0.76, knob de efeito da DDJ-SB3): o Level dos efeitos ligados; sem nenhum, o do Eco.
            int primeiro = e.param;

            if (e.param < 0)
            {
                primeiro = -1;

                for (int fx = 0; fx < numFx; ++fx)
                    if (act.isEffectOn && act.isEffectOn (d, fx))
                    {
                        if (act.setEffectDepth) act.setEffectDepth (d, fx, (float) v);
                        if (primeiro < 0) primeiro = fx;
                    }

                if (primeiro < 0)
                {
                    primeiro = (int) DeckEffects::echo;
                    if (act.setEffectDepth) act.setEffectDepth (d, primeiro, (float) v);
                }
            }
            else if (act.setEffectDepth)
                act.setEffectDepth (d, e.param, (float) v);

            say ("depth" + L, tr (Txt::EffectLevelDeck, fxName (primeiro), L, juce::roundToInt (v * 100.0)));
            break;
        }
        case Act::crossfader:   if (act.setCrossfader) say ("xf", act.setCrossfader (v * 2.0 - 1.0)); break;
        case Act::headMix:      if (act.setHeadMix) say ("headmix", act.setHeadMix (v * 2.0 - 1.0)); break;
        case Act::masterVolume: if (act.setMasterVolume) say ("master", act.setMasterVolume (v)); break;
        case Act::phonesVolume: if (act.setPhonesVolume) say ("phones", act.setPhonesVolume (v)); break;
        default: break;
    }
}

JUCE_END_IGNORE_WARNINGS_GCC_LIKE

void ControllerHub::startLearning (const juce::String& deviceName, std::function<void (int, int, int)> callback)
{
    learnDevice = deviceName;
    learnCallback = std::move (callback);

    // Abre a entrada, se ainda nao estiver aberta.
    if (! ControllerMap::isFlx4Family (deviceName))
    {
        bool open = false;

        for (auto& o : others)
            if (o->name == deviceName)
                open = true;

        if (! open)
            for (auto& d : juce::MidiInput::getAvailableDevices())
                if (d.name == deviceName)
                    openOther (d);
    }
}

void ControllerHub::stopLearning()
{
    learnCallback = nullptr;
    learnDevice.clear();
}
}

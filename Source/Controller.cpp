#include "Controller.h"
#include "Settings.h"
#include "Speech.h"

namespace cafdj
{
namespace
{
    ControllerHub* currentHub = nullptr;

    constexpr double speechDelayMs = 400.0;     // fala quando o controle fica parado por este tempo
    constexpr int timerMs = 10;

    double nowMs()      { return juce::Time::getMillisecondCounterHiRes(); }

    juce::String deckLetter (int deck)  { return deck == 0 ? "A" : "B"; }

    const char* const fxNames[3] = { "Filtro", "Eco", "Reverb" };

    // Pads dos dois decks: status 0x97 (Deck A) e 0x99 (Deck B); com SHIFT, 0x98 e 0x9A.
    constexpr int padStatus[2] = { 0x97, 0x99 };
    constexpr int hotCueFirst = 0x00, beatJumpFirst = 0x20, samplerFirst = 0x30, beatLoopFirst = 0x60;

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
    std::fill (&lastPadLights[0][0], &lastPadLights[0][0] + 32, -1);
    silentConnect = silentStart;
    scanDevices();
    silentConnect = false;
    startTimer (timerMs);
}

ControllerHub::~ControllerHub()
{
    stopTimer();
    disconnect (false);

    if (currentHub == this)
        currentHub = nullptr;
}

//==============================================================================
void ControllerHub::scanDevices()
{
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
        if (! d.name.containsIgnoreCase ("DDJ-FLX4"))
            continue;

        input = juce::MidiInput::openDevice (d.identifier, this);

        if (input == nullptr)
            continue;

        for (auto& o : juce::MidiOutput::getAvailableDevices())
            if (o.name.containsIgnoreCase ("DDJ-FLX4"))
                output = juce::MidiOutput::openDevice (o.identifier);

        connectedDevice = d.name;
        input->start();

        // Ao conectar, a mesa informa a posicao de todos os controles: o CAF-DJ se ajusta
        // a ela em silencio, e so depois comeca a falar o que for mexido.
        quietUntil = nowMs() + 2000.0;
        shift[0] = shift[1] = false;
        msbValues.clear();
        std::fill (std::begin (lastLights), std::end (lastLights), -1);
        std::fill (&lastPadLights[0][0], &lastPadLights[0][0] + 32, -1);
        lastFxLight = -1;
        lastLoopLight[0] = lastLoopLight[1] = -1;
        sendKeepAlive();

        if (! silentConnect)
            announce (T ("Controladora DDJ-FLX4 conectada"), false);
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
                }
        }

        send (0x94, 0x47, 0x00);
    }

    input.reset();
    output.reset();

    if (speak && connectedDevice.isNotEmpty())
        announce (T ("Controladora desconectada"), false);

    connectedDevice.clear();
}

//==============================================================================
void ControllerHub::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    // Chega numa thread do MIDI: guarda e trata na thread da interface.
    const juce::ScopedLock sl (queueLock);
    queue.push_back (message);
}

void ControllerHub::timerCallback()
{
    std::vector<juce::MidiMessage> messages;
    {
        const juce::ScopedLock sl (queueLock);
        messages.swap (queue);
    }

    for (auto& m : messages)
        handle (m);

    ++ticks;

    if (input != nullptr && ticks % (200 / timerMs) == 0)
        sendKeepAlive();

    if (ticks % (100 / timerMs) == 0)
        updateLights (false);

    if (ticks % (2000 / timerMs) == 0)
        scanDevices();

    flushSpeech();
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
            const int smpOn = act.hasSample && act.hasSample (i) ? 0x7F : 0x00;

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

void ControllerHub::flushSpeech()
{
    const double now = nowMs();

    for (auto it = pendingSpeech.begin(); it != pendingSpeech.end();)
    {
        if (now - it->second.changedAt >= speechDelayMs)
        {
            if (now >= quietUntil && Settings::controllerSpeech())
                announce (it->second.text);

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

void ControllerHub::handle (const juce::MidiMessage& m)
{
    if (m.isSysEx() || m.getRawDataSize() < 3)
        return;

    handleFlx4 (m);
}

//==============================================================================
void ControllerHub::handleFlx4 (const juce::MidiMessage& m)
{
    const auto* raw = m.getRawData();
    const int status = raw[0];
    const int data1  = raw[1];
    const int value  = raw[2];
    const int type   = status & 0xF0;
    const int chan   = status & 0x0F;
    const bool pressed = type == 0x90 && value > 0;
    const bool quietTime = nowMs() < quietUntil;

    // ----- Botoes dos decks (canal MIDI 1 = Deck A, 2 = Deck B) -----
    if (type == 0x90 && chan <= 1)
    {
        const int deck = chan;

        if (data1 == 0x3F)                           // SHIFT
        {
            shift[deck] = value > 0;
            return;
        }

        if (! pressed || quietTime)
            return;

        switch (data1)
        {
            case 0x0B: if (act.togglePlay) act.togglePlay (deck); break;     // PLAY/PAUSE
            case 0x0E: if (act.backspin) act.backspin (deck); break;         // SHIFT + PLAY: backspin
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
            case 0x10: if (act.loopIn) act.loopIn (deck); break;                        // LOOP IN
            case 0x11: if (act.loopOut) act.loopOut (deck); break;                      // LOOP OUT
            case 0x4D: if (act.reloopExit) act.reloopExit (deck); break;                // RELOOP/EXIT
            case 0x50: if (act.reloopAndStop) act.reloopAndStop (deck); break;          // SHIFT + RELOOP: volta ao loop parado
            case 0x51: if (act.loopResize) act.loopResize (deck, 0.5); break;           // CUE/LOOP CALL esquerda: metade
            case 0x53: if (act.loopResize) act.loopResize (deck, 2.0); break;           // CUE/LOOP CALL direita: dobro

            default: break;
        }

        updateLights (false);
        return;
    }

    // ----- Botoes de carregar faixa e BROWSE (apertar) -----
    if (type == 0x90 && chan == 6)
    {
        if (! pressed || quietTime)
            return;

        if (data1 == 0x46 && act.load) act.load (0);
        if (data1 == 0x47 && act.load) act.load (1);
        if (data1 == 0x41 && act.browseEnter) announce (act.browseEnter());   // entra na pasta
        if (data1 == 0x42 && act.browseUp) announce (act.browseUp());         // SHIFT: volta uma pasta
        return;
    }

    // ----- Pads (0x97 a 0x9A) -----
    if (type == 0x90 && chan >= 7 && chan <= 10)
    {
        if (pressed && ! quietTime)
            handlePad ((chan - 7) / 2, data1, (chan - 7) % 2 == 1);
        return;
    }

    // ----- Beat FX (botoes) -----
    if (type == 0x90 && (chan == 4 || chan == 5))
    {
        handleBeatFx (status, data1, value);
        return;
    }

    // ----- Beat FX: LEVEL/DEPTH -----
    if (type == 0xB0 && chan == 4 && data1 == 0x02)
    {
        const float depth = (float) value / 127.0f;

        if (act.setEffectDepth)
            for (int d : beatFxDecks())
                act.setEffectDepth (d, fxSelected, depth);

        say ("fxlevel", juce::String::fromUTF8 ("Nível do ") + fxNames[fxSelected] + " " + juce::String (juce::roundToInt (depth * 100.0f)) + "%");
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
            if (act.jog && ! quietTime)
                act.jog (deck, (value - 64) * (data1 == 0x29 ? 8 : 1));   // SHIFT + jog: busca rapida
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
                break;

            case 0x00:                                   // tempo: para baixo acelera (padrao Pioneer)
                if (act.setTempo) say ("tempo" + L, act.setTempo (deck, (v * 2.0 - 1.0) * 8.0));
                break;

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
    const juce::String L = ", " + deckLetter (deck);

    switch (note)
    {
        case 0x1B: announce ("Hot Cue" + L); break;
        case 0x20: announce ("Beat Jump" + L); break;
        case 0x6D: announce ("Beat Loop" + L); break;

        case 0x22:
        {
            const int n = act.reloadSampler ? act.reloadSampler() : 0;
            samplerLoaded = true;
            announce ("Sampler" + L + ", "
                      + (n == 0 ? juce::String::fromUTF8 ("nenhum som na pasta Samples")
                                : (n == 1 ? juce::String ("1 som") : juce::String (n) + " sons")));
            break;
        }

        default:
            announce (juce::String::fromUTF8 ("Modo ainda não disponível no CAF-DJ") + L);
            break;
    }
}

void ControllerHub::handlePad (int deck, int note, bool shifted)
{
    if (note >= hotCueFirst && note < hotCueFirst + 8)
    {
        if (act.hotCue) act.hotCue (deck, note - hotCueFirst, shifted);
    }
    else if (note >= beatJumpFirst && note < beatJumpFirst + 8)
    {
        if (act.beatJump) act.beatJump (deck, jumpSeconds[note - beatJumpFirst] * (shifted ? 4.0 : 1.0));
    }
    else if (note >= samplerFirst && note < samplerFirst + 8)
    {
        const int slot = note - samplerFirst;

        if (! samplerLoaded && act.reloadSampler)
        {
            act.reloadSampler();
            samplerLoaded = true;
        }

        if (! shifted && act.hasSample && ! act.hasSample (slot))
            announce ("Sample " + juce::String (slot + 1) + " vazio");
        else if (act.sampler)
            act.sampler (slot, shifted);
    }
    else if (note >= beatLoopFirst && note < beatLoopFirst + 8)
    {
        if (act.autoLoop) act.autoLoop (deck, loopSeconds[note - beatLoopFirst]);
    }

    updateLights (false);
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
    return decks.size() == 2 ? juce::String ("A e B") : deckLetter (decks[0]);
}

void ControllerHub::handleBeatFx (int status, int note, int value)
{
    // A chave CH SELECT manda a posicao tambem ao conectar: guarda sempre, mesmo no silencio inicial.
    if (status == 0x94 && note == 0x10) { fxCh1 = value == 0x7F; say ("fxch", "Beat FX " + beatFxTarget()); return; }
    if (status == 0x95 && note == 0x11) { fxCh2 = value == 0x7F; say ("fxch", "Beat FX " + beatFxTarget()); return; }

    if (value == 0 || nowMs() < quietUntil)
        return;

    const juce::String fxName = fxNames[fxSelected];

    switch (note)
    {
        case 0x63:      // SELECT: proximo efeito
        case 0x64:      // SHIFT + SELECT: efeito anterior
        {
            fxSelected = (fxSelected + (note == 0x63 ? 1 : 2)) % 3;
            const bool on = act.isEffectOn && act.isEffectOn (beatFxDecks()[0], fxSelected);
            announce (juce::String ("Beat FX: ") + fxNames[fxSelected] + (on ? ", On" : ", Off"));
            break;
        }

        case 0x4A:      // BEAT esquerda / direita: tempo do Eco
        case 0x4B:
        {
            if (fxSelected != 1 || ! act.nudgeEchoTime)
            {
                announce (juce::String::fromUTF8 ("BEAT muda o tempo do Eco"));
                break;
            }

            juce::String text;

            for (int d : beatFxDecks())
                text = act.nudgeEchoTime (d, note == 0x4B ? 1 : -1);

            announce ("Eco " + text);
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

            announce (fxName + ", " + beatFxTarget() + (on ? ", On" : ", Off"));
            break;
        }

        case 0x43:      // SHIFT + ON/OFF: desliga todos os efeitos
        {
            if (act.setEffect)
                for (int d = 0; d < 2; ++d)
                    for (int fx = 0; fx < 3; ++fx)
                        act.setEffect (d, fx, false);

            announce (juce::String ("Efeitos Off"));
            break;
        }

        default: break;
    }

    updateLights (false);
}
}

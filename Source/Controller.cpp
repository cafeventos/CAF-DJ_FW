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
}

ControllerHub* ControllerHub::current()     { return currentHub; }

ControllerHub::ControllerHub (ControllerActions actions, bool silentStart)
    : act (std::move (actions))
{
    currentHub = this;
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
        for (int deck = 0; deck < 2; ++deck)
            for (int note : { 0x0B, 0x0C, 0x54 })
                send (0x90 + deck, note, 0x00);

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
            default: break;
        }

        updateLights (false);
        return;
    }

    // ----- Botoes de carregar faixa -----
    if (type == 0x90 && chan == 6 && pressed && ! quietTime)
    {
        if (data1 == 0x46 && act.load) act.load (0);
        if (data1 == 0x47 && act.load) act.load (1);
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

        if (cc != 0x00 && cc != 0x13 && cc != 0x07 && cc != 0x0B && cc != 0x0F)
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
            default: break;
        }

        return;
    }

    // ----- Mixer (canal MIDI 7) -----
    if (chan == 6)
    {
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
}

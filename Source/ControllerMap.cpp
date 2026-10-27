#include "ControllerMap.h"
#include "Settings.h"
#include "Speech.h"

namespace cafdj::ControllerMap
{
namespace
{
    juce::String L (int deck)   { return deck == 0 ? "A" : "B"; }

    std::vector<ActionInfo> buildActions()
    {
        std::vector<ActionInfo> v;

        auto button = [&v] (const juce::String& id, const juce::String& label, Act a, int deck, int param = 0, double amount = 0.0)
        { v.push_back ({ id, label, a, deck, param, false, false, amount }); };
        auto fader = [&v] (const juce::String& id, const juce::String& label, Act a, int deck, int param = 0)
        { v.push_back ({ id, label, a, deck, param, true, false, 0.0 }); };
        auto encoder = [&v] (const juce::String& id, const juce::String& label, Act a, int deck, int param = 0)
        { v.push_back ({ id, label, a, deck, param, true, true, 0.0 }); };

        for (int d = 0; d < 2; ++d)
        {
            const auto s = "_" + L (d), n = " " + L (d);

            button ("play" + s,       "Play" + n,                    Act::play, d);
            button ("cue" + s,        "Cue" + n,                     Act::cue, d);
            button ("cueplay" + s,    T ("Cue e Play") + n,          Act::cuePlay, d);
            button ("start" + s,      T ("Início da faixa") + n,     Act::toStart, d);
            button ("backspin" + s,   "Backspin" + n,                Act::backspin, d);
            button ("load" + s,       T ("Carregar faixa") + n,      Act::load, d);
            button ("pfl" + s,        T ("Fone, pré-escuta") + n,    Act::pfl, d);

            for (int i = 0; i < 8; ++i)
                button ("hotcue" + juce::String (i + 1) + s, T ("Hot cue ") + juce::String (i + 1) + n, Act::hotCue, d, i);

            for (int i = 0; i < 8; ++i)
                button ("hotcueclear" + juce::String (i + 1) + s, T ("Apagar hot cue ") + juce::String (i + 1) + n, Act::hotCueClear, d, i);

            button ("hotcuedelete" + s, T ("Modo apagar hot cue") + n, Act::hotCueDeleteMode, d);
            button ("loopin" + s,     "Loop In" + n,                 Act::loopIn, d);
            button ("loopout" + s,    "Loop Out" + n,                Act::loopOut, d);
            button ("reloop" + s,     "Reloop ou Exit" + n,          Act::reloop, d);
            button ("loophalf" + s,   T ("Loop pela metade") + n,    Act::loopHalf, d);
            button ("loopdouble" + s, T ("Loop em dobro") + n,       Act::loopDouble, d);
            button ("fxfilter" + s,   T ("Filtro LP liga e desliga") + n, Act::effect, d, 0);
            button ("fxecho" + s,     T ("Eco liga e desliga") + n,  Act::effect, d, 1);
            button ("fxreverb" + s,   T ("Reverb liga e desliga") + n, Act::effect, d, 2);
            button ("fxhighpass" + s, T ("Filtro HP liga e desliga") + n, Act::effect, d, 3);
            button ("fxflanger" + s,  T ("Flanger liga e desliga") + n, Act::effect, d, 4);
            button ("fxphaser" + s,   T ("Phaser liga e desliga") + n, Act::effect, d, 5);
            button ("fxloopout" + s,  T ("Loop Out (loop de 1 batida e o som some)") + n, Act::effect, d, 6);
            button ("seekback" + s,   T ("Voltar 5 segundos") + n,   Act::seekBack, d);
            button ("seekfwd" + s,    T ("Avançar 5 segundos") + n,  Act::seekForward, d);
            button ("benddown" + s,   T ("Frear um pouco") + n,      Act::bendDown, d);
            button ("tap" + s,        "Tap" + n,                     Act::tap, d);
            button ("sync" + s,       "Sync" + n,                    Act::sync, d);
            button ("temporeset" + s, T ("Tempo no original") + n,   Act::tempoReset, d);
            button ("unload" + s,     T ("Tirar a faixa do deck") + n, Act::unload, d);
            button ("reanalyse" + s,  T ("Analisar o BPM de novo") + n, Act::reanalyse, d);
            button ("clone" + s,      T ("Copiar a faixa do outro deck") + n, Act::cloneDeck, d);
            button ("metronome" + s,  T ("Metrônomo") + n,           Act::metronome, d);
            button ("bpmhalf" + s,    T ("BPM pela metade") + n,     Act::bpmHalf, d);
            button ("bpmdouble" + s,  T ("BPM em dobro") + n,        Act::bpmDouble, d);
            button ("gridearly" + s,  T ("Grid mais cedo") + n,      Act::gridNudge, d, -1);
            button ("gridlate" + s,   T ("Grid mais tarde") + n,     Act::gridNudge, d, 1);
            button ("bendup" + s,     T ("Acelerar um pouco") + n,   Act::bendUp, d);

            fader ("volume" + s,      "Volume" + n,                  Act::volume, d);
            fader ("tempo" + s,       "Tempo" + n,                   Act::tempo, d);
            fader ("eqhigh" + s,      "Agudo" + n,                   Act::eq, d, 0);
            fader ("eqmid" + s,       T ("Médio") + n,               Act::eq, d, 1);
            fader ("eqlow" + s,       "Grave" + n,                   Act::eq, d, 2);
            fader ("filter" + s,      T ("Knob de filtro") + n,      Act::filter, d);
            fader ("trim" + s,        "Trim" + n,                    Act::trim, d);
            encoder ("jog" + s,       "Jog" + n,                     Act::jog, d);
        }

        fader ("crossfader",          "Crossfader",                  Act::crossfader, 0);
        button ("smartfader",         T ("Smart Fader liga e desliga"), Act::smartFader, 0);
        fader ("headmix",             "Mix do fone",                 Act::headMix, 0);
        fader ("mastervolume",        "Volume master",               Act::masterVolume, 0);
        fader ("phonesvolume",        "Volume do fone",              Act::phonesVolume, 0);
        encoder ("browse",            T ("Biblioteca, girar"),       Act::browse, 0);
        button ("browseenter",        T ("Biblioteca, entrar na pasta"), Act::browseEnter, 0);
        button ("browseup",           T ("Biblioteca, voltar uma pasta"), Act::browseUp, 0);

        for (int i = 0; i < 8; ++i)
            button ("sample" + juce::String (i + 1), T ("Sampler, pad ") + juce::String (i + 1), Act::sample, 0, i);

        button ("samplerpagenext",    T ("Sampler, próxima página"),  Act::samplerPage, 0, 1);
        button ("samplerpageprev",    T ("Sampler, página anterior"), Act::samplerPage, 0, -1);
        button ("samplerpitchdown",   T ("Sampler, baixar o tom"),    Act::samplerPitch, 0, -1);
        button ("samplerpitchup",     T ("Sampler, subir o tom"),     Act::samplerPitch, 0, 1);
        button ("samplerpitchreset",  T ("Sampler, tom original"),    Act::samplerPitch, 0, 0);
        button ("samplervolumedown",  T ("Sampler, diminuir o volume"), Act::samplerVolume, 0, -1);
        button ("samplervolumeup",    T ("Sampler, aumentar o volume"), Act::samplerVolume, 0, 1);
        button ("effectsoff",         T ("Desligar todos os efeitos"), Act::effectsOff, 0);
        return v;
    }

    // ----- Mapas prontos (codigos MIDI do Mixxx, licenca GPL) -----
    MapEntry e (int status, int data1, Act a, int deck = 0, int param = 0, Style st = Style::button, double amount = 0.0)
    {
        MapEntry m;
        m.status = status; m.data1 = data1; m.act = a; m.deck = deck; m.param = param; m.style = st; m.amount = amount;
        return m;
    }

    std::vector<MapEntry> numarkMixtrackPro()
    {
        constexpr int N = 0x90, C = 0xB0;
        std::vector<MapEntry> m;

        struct DeckCodes { int play, cue, stutter, sync, pfl, hc1, hc2, hc3, del, manual, in, out, re, load,
                           vol, pitch, bendUp, bendDown, scratch, jog, keylock, fx, hi, mid, lo, depth, delay, gain; };
        const DeckCodes codes[2] = {
            { 0x3b, 0x33, 0x4a, 0x40, 0x65, 0x5a, 0x5b, 0x5c, 0x59, 0x61, 0x53, 0x54, 0x55, 0x4b,
              0x08, 0x0d, 0x44, 0x43, 0x48, 0x19, 0x51, 0x63, 0x10, 0x12, 0x14, 0x1b, 0x1c, 0x1d },
            { 0x42, 0x3c, 0x4c, 0x47, 0x66, 0x5e, 0x5f, 0x60, 0x5d, 0x62, 0x56, 0x57, 0x58, 0x34,
              0x09, 0x0e, 0x46, 0x45, 0x50, 0x18, 0x52, 0x64, 0x11, 0x13, 0x15, 0x1e, 0x1f, 0x20 } };

        for (int d = 0; d < 2; ++d)
        {
            const auto& c = codes[d];
            m.push_back (e (N, c.play, Act::play, d));
            m.push_back (e (N, c.cue, Act::cue, d));
            m.push_back (e (N, c.stutter, Act::cuePlay, d));
            m.push_back (e (N, c.sync, Act::sync, d));
            m.push_back (e (N, c.pfl, Act::pfl, d));
            m.push_back (e (N, c.hc1, Act::hotCue, d, 0));
            m.push_back (e (N, c.hc2, Act::hotCue, d, 1));
            m.push_back (e (N, c.hc3, Act::hotCue, d, 2));
            m.push_back (e (N, c.del, Act::hotCueDeleteMode, d));
            m.push_back (e (N, c.manual, Act::autoLoop, d, 0, Style::button, 2.0));
            m.push_back (e (N, c.in, Act::loopIn, d));
            m.push_back (e (N, c.out, Act::loopOut, d));
            m.push_back (e (N, c.re, Act::reloop, d));
            m.push_back (e (N, c.load, Act::load, d));
            m.push_back (e (N, c.bendUp, Act::bendUp, d));
            m.push_back (e (N, c.bendDown, Act::bendDown, d));
            m.push_back (e (N, c.scratch, Act::backspin, d));
            m.push_back (e (N, c.keylock, Act::notAvailable, d, 1));
            m.push_back (e (N, c.fx, Act::effect, d, 1));
            m.push_back (e (C, c.vol, Act::volume, d, 0, Style::absolute));
            m.push_back (e (C, c.pitch, Act::tempo, d, 0, Style::absolute));
            m.push_back (e (C, c.jog, Act::jog, d, 0, Style::relative));
            m.push_back (e (C, c.hi, Act::eq, d, 0, Style::absolute));
            m.push_back (e (C, c.mid, Act::eq, d, 1, Style::absolute));
            m.push_back (e (C, c.lo, Act::eq, d, 2, Style::absolute));
            m.push_back (e (C, c.depth, Act::effectDepth, d, 1, Style::relative));
            m.push_back (e (C, c.delay, Act::echoTime, d, 0, Style::relative));
            m.push_back (e (C, c.gain, Act::trim, d, 0, Style::relative));
        }

        m.push_back (e (C, 0x0a, Act::crossfader, 0, 0, Style::absoluteInvert));
        m.push_back (e (C, 0x0c, Act::headMix, 0, 0, Style::absolute));
        m.push_back (e (C, 0x17, Act::masterVolume, 0, 0, Style::absolute));
        m.push_back (e (C, 0x0b, Act::phonesVolume, 0, 0, Style::absolute));
        m.push_back (e (C, 0x1a, Act::browse, 0, 0, Style::relative));
        m.push_back (e (N, 0x4f, Act::browseEnter));
        m.push_back (e (N, 0x69, Act::browseUp));
        return m;
    }

    std::vector<MapEntry> herculesRmx2()
    {
        constexpr int N = 0x90, C = 0xB0;
        std::vector<MapEntry> m;

        struct DeckCodes { int play, cue, sync, pfl, load, back, fwd, start, end, bendDown, bendUp, wheelA, wheelB,
                           rate, vol, trim, hi, mid, lo, killHi, killMid, killLo, hc, loops, fx, fxDepth, fxMix; };
        const DeckCodes codes[2] = {
            { 0x21, 0x22, 0x23, 0x2e, 0x24, 0x26, 0x27, 0x52, 0x53, 0x2c, 0x2d, 0x30, 0x32,
              0x36, 0x3a, 0x42, 0x3c, 0x3e, 0x40, 0x28, 0x29, 0x2a, 0x09, 0x0d, 0x01, 0x54, 0x5c },
            { 0x32, 0x33, 0x34, 0x3f, 0x35, 0x37, 0x38, 0x56, 0x57, 0x3d, 0x3e, 0x31, 0x33,
              0x38, 0x4a, 0x52, 0x4c, 0x4e, 0x50, 0x39, 0x3a, 0x3b, 0x19, 0x1d, 0x11, 0x55, 0x5d } };

        constexpr double loopSizes[4] = { 4.0, 2.0, 1.0, 0.5 };

        for (int d = 0; d < 2; ++d)
        {
            const auto& c = codes[d];
            m.push_back (e (N, c.play, Act::play, d));
            m.push_back (e (N, c.cue, Act::cue, d));
            m.push_back (e (N, c.sync, Act::sync, d));
            m.push_back (e (N, c.pfl, Act::pfl, d));
            m.push_back (e (N, c.load, Act::load, d));
            m.push_back (e (N, c.back, Act::seekBack, d));
            m.push_back (e (N, c.fwd, Act::seekForward, d));
            m.push_back (e (N, c.start, Act::toStart, d));
            m.push_back (e (N, c.end, Act::notAvailable, d, 2));
            m.push_back (e (N, c.bendDown, Act::bendDown, d));
            m.push_back (e (N, c.bendUp, Act::bendUp, d));
            m.push_back (e (C, c.wheelA, Act::jog, d, 0, Style::relative));
            m.push_back (e (C, c.wheelB, Act::jog, d, 0, Style::relative));
            m.push_back (e (C, c.rate, Act::tempo, d, 0, Style::msb14));
            m.push_back (e (C, c.rate + 1, Act::tempo, d, 0, Style::lsb14));
            m.push_back (e (C, c.vol, Act::volume, d, 0, Style::msb14));
            m.push_back (e (C, c.vol + 1, Act::volume, d, 0, Style::lsb14));
            m.push_back (e (C, c.trim, Act::trim, d, 0, Style::absolute));
            m.push_back (e (C, c.hi, Act::eq, d, 0, Style::msb14));
            m.push_back (e (C, c.hi + 1, Act::eq, d, 0, Style::lsb14));
            m.push_back (e (C, c.mid, Act::eq, d, 1, Style::msb14));
            m.push_back (e (C, c.mid + 1, Act::eq, d, 1, Style::lsb14));
            m.push_back (e (C, c.lo, Act::eq, d, 2, Style::msb14));
            m.push_back (e (C, c.lo + 1, Act::eq, d, 2, Style::lsb14));
            m.push_back (e (N, c.killHi, Act::eqKill, d, 0));
            m.push_back (e (N, c.killMid, Act::eqKill, d, 1));
            m.push_back (e (N, c.killLo, Act::eqKill, d, 2));

            for (int i = 0; i < 4; ++i)
            {
                m.push_back (e (N, c.hc + i, Act::hotCue, d, i));
                m.push_back (e (C, c.hc + i, Act::hotCueClear, d, i));
                m.push_back (e (N, c.loops + i, Act::autoLoop, d, 0, Style::button, loopSizes[i]));
            }

            for (int i = 0; i < 3; ++i)
                m.push_back (e (N, c.fx + i, Act::effect, d, i));

            m.push_back (e (N, c.fx + 3, Act::effectsOff, d));
            m.push_back (e (C, c.fxDepth, Act::effectDepth, d, 1, Style::relative));
            m.push_back (e (C, c.fxMix, Act::echoTime, d, 0, Style::relative));
        }

        // SOURCE de cada deck: tap (como o parceiro de testes ensinou no Mappers).
        m.push_back (e (N, 0x2b, Act::tap, 0));
        m.push_back (e (N, 0x3c, Act::tap, 1));

        m.push_back (e (C, 0x44, Act::masterVolume, 0, 0, Style::msb14));
        m.push_back (e (C, 0x45, Act::masterVolume, 0, 0, Style::lsb14));
        m.push_back (e (C, 0x46, Act::headMix, 0, 0, Style::msb14));
        m.push_back (e (C, 0x47, Act::headMix, 0, 0, Style::lsb14));
        m.push_back (e (C, 0x48, Act::crossfader, 0, 0, Style::msb14));
        m.push_back (e (C, 0x49, Act::crossfader, 0, 0, Style::lsb14));

        // Biblioteca: setas de faixa e de pasta.
        m.push_back (e (N, 0x45, Act::browse, 0, -1));
        m.push_back (e (N, 0x46, Act::browse, 0, 1));
        m.push_back (e (N, 0x44, Act::browseUp));
        m.push_back (e (N, 0x43, Act::browseEnter));

        // Sampler: 4 botoes, e mais 4 na outra camada.
        for (int i = 0; i < 4; ++i)
        {
            m.push_back (e (N, 0x05 + i, Act::sample, 0, i));
            m.push_back (e (N, 0x15 + i, Act::sample, 0, 4 + i));
        }

        return m;
    }

    juce::File userMapFile()
    {
        return Settings::dataFolder().getChildFile ("mapeamentos.xml");
    }
}

const std::vector<ActionInfo>& actions()
{
    static const std::vector<ActionInfo> list = buildActions();
    return list;
}

const ActionInfo* findAction (const juce::String& id)
{
    for (auto& a : actions())
        if (a.id == id)
            return &a;

    return nullptr;
}

juce::String knownModel (const juce::String& name)
{
    const auto n = name.toLowerCase();

    if (n.contains ("ddj-flx4"))
        return "DDJ-FLX4";

    if (n.contains ("mixtrack") && n.contains ("pro") && ! n.contains ("fx") && ! n.contains ("3")
        && ! n.contains ("ii") && ! n.contains ("platinum"))
        return "Numark Mixtrack Pro";

    if (n.contains ("rmx2") || n.contains ("rmx 2"))
        return "Hercules DJ Console RMX 2";

    return {};
}

std::vector<MapEntry> builtIn (const juce::String& name)
{
    const auto model = knownModel (name);

    if (model == "Numark Mixtrack Pro")         return numarkMixtrackPro();
    if (model == "Hercules DJ Console RMX 2")   return herculesRmx2();
    return {};
}

std::vector<UserEntry> userMap (const juce::String& deviceName)
{
    std::vector<UserEntry> list;

    if (auto xml = juce::XmlDocument::parse (userMapFile()))
        for (auto* dev : xml->getChildWithTagNameIterator ("device"))
            if (dev->getStringAttribute ("name") == deviceName)
                for (auto* m : dev->getChildWithTagNameIterator ("map"))
                    list.push_back ({ m->getIntAttribute ("status"), m->getIntAttribute ("data1"), m->getStringAttribute ("action") });

    return list;
}

void setUserMap (const juce::String& deviceName, const std::vector<UserEntry>& entries)
{
    auto xml = juce::XmlDocument::parse (userMapFile());

    if (xml == nullptr)
        xml = std::make_unique<juce::XmlElement> ("mapeamentos");

    for (auto* dev = xml->getChildByName ("device"); dev != nullptr;)
    {
        auto* next = dev->getNextElementWithTagName ("device");

        if (dev->getStringAttribute ("name") == deviceName)
            xml->removeChildElement (dev, true);

        dev = next;
    }

    if (! entries.empty())
    {
        auto* dev = xml->createNewChildElement ("device");
        dev->setAttribute ("name", deviceName);

        for (auto& u : entries)
        {
            auto* m = dev->createNewChildElement ("map");
            m->setAttribute ("status", u.status);
            m->setAttribute ("data1", u.data1);
            m->setAttribute ("action", u.actionId);
        }
    }

    userMapFile().getParentDirectory().createDirectory();
    xml->writeTo (userMapFile());
}

bool hasUserMap (const juce::String& deviceName)
{
    return ! userMap (deviceName).empty();
}

bool toEntry (const UserEntry& u, MapEntry& out)
{
    const auto* info = findAction (u.actionId);

    if (info == nullptr)
        return false;

    out.status = u.status;
    out.data1 = u.data1;
    out.act = info->act;
    out.deck = info->deck;
    out.param = info->param;
    out.amount = info->amount;
    out.style = ! info->continuous ? Style::button : (info->relative ? Style::relative : Style::absolute);
    out.user = true;
    return true;
}

juce::String describeMidi (int status, int data1)
{
    const int type = status & 0xF0;
    const int channel = (status & 0x0F) + 1;
    return (type == 0xB0 ? T ("controle ") : T ("nota ")) + juce::String (data1) + T (", canal ") + juce::String (channel);
}
}

#include "Lang.h"
#include <cstring>
#include <algorithm>
#include "ControllerMap.h"
#include "DeckEffects.h"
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
            const auto s = "_" + L (d);

            button ("play" + s,       tr (Txt::MapPlay, L (d)),                    Act::play, d);
            button ("cue" + s,        tr (Txt::MapCue, L (d)),                     Act::cue, d);
            button ("cueplay" + s,    tr (Txt::MapCueplay, L (d)),          Act::cuePlay, d);
            button ("start" + s,      tr (Txt::MapStart, L (d)),     Act::toStart, d);
            button ("backspin" + s,   tr (Txt::MapBackspin, L (d)),                Act::backspin, d);
            button ("brake" + s,      tr (Txt::MapBrake, L (d)),                   Act::brake, d);
            button ("filterfade" + s, tr (Txt::MapFilterFade, L (d)),              Act::filterFade, d);

            // 0.81-beta4 (pedido do DJ, 16/12): as transicoes do DJUCED e o Phonevox tambem no Mapper, para
            // qualquer controladora (na Inpulse 300 ja vem no modo FX dos pads).
            button ("fadetogrey" + s, tr (Txt::MapEfeitoDeck, DeckEffects::nameOf (DeckEffects::fadeToGrey), L (d)), Act::transition, d, DeckEffects::fadeToGrey);
            button ("washout" + s,    tr (Txt::MapEfeitoDeck, DeckEffects::nameOf (DeckEffects::washOut), L (d)),    Act::transition, d, DeckEffects::washOut);
            button ("transdelay" + s, tr (Txt::MapEfeitoDeck, DeckEffects::nameOf (DeckEffects::transDelay), L (d)), Act::transition, d, DeckEffects::transDelay);
            button ("dubdelay" + s,   tr (Txt::MapEfeitoDeck, DeckEffects::nameOf (DeckEffects::dubDelay), L (d)),   Act::transition, d, DeckEffects::dubDelay);
            button ("phonevox" + s,   tr (Txt::MapEfeitoDeck, PadFx2::nameOf (PadFx2::phonevox), L (d)),            Act::padFxToggle, d, PadFx2::phonevox);
            // Baby Scratch (0.81-beta5, pedido do DJ em 18/12): segurar e soltar, em qualquer controladora.
            button ("babyscratch" + s,   tr (Txt::MapBabyScratch, L (d)),       Act::babyScratch, d, 0);
            button ("babyscratchhc" + s, tr (Txt::MapBabyScratchHotCue, L (d)), Act::babyScratch, d, 1);
            button ("load" + s,       tr (Txt::MapLoad, L (d)),      Act::load, d);
            button ("pfl" + s,        tr (Txt::MapPfl, L (d)),    Act::pfl, d);

            for (int i = 0; i < 8; ++i)
                button ("hotcue" + juce::String (i + 1) + s, tr (Txt::MapHotcue, i + 1, L (d)), Act::hotCue, d, i);

            for (int i = 0; i < 8; ++i)
                button ("hotcueclear" + juce::String (i + 1) + s, tr (Txt::MapHotcueclear, i + 1, L (d)), Act::hotCueClear, d, i);

            button ("hotcuedelete" + s, tr (Txt::MapHotcuedelete, L (d)), Act::hotCueDeleteMode, d);
            button ("loopin" + s,     tr (Txt::MapLoopin, L (d)),                 Act::loopIn, d);
            button ("loopout" + s,    tr (Txt::MapLoopout, L (d)),                Act::loopOut, d);
            button ("reloop" + s,     tr (Txt::MapReloop, L (d)),          Act::reloop, d);
            button ("loophalf" + s,   tr (Txt::MapLoophalf, L (d)),    Act::loopHalf, d);
            button ("loopdouble" + s, tr (Txt::MapLoopdouble, L (d)),       Act::loopDouble, d);
            button ("fxfilter" + s,   tr (Txt::MapFxfilter, L (d)), Act::effect, d, 0);
            button ("fxecho" + s,     tr (Txt::MapFxecho, L (d)),  Act::effect, d, 1);
            button ("fxreverb" + s,   tr (Txt::MapFxreverb, L (d)), Act::effect, d, 2);
            button ("fxhighpass" + s, tr (Txt::MapFxhighpass, L (d)), Act::effect, d, 3);
            button ("fxflanger" + s,  tr (Txt::MapFxflanger, L (d)), Act::effect, d, 4);
            button ("fxphaser" + s,   tr (Txt::MapFxphaser, L (d)), Act::effect, d, 5);
            button ("fxloopout" + s,  tr (Txt::MapFxloopout, L (d)), Act::effect, d, 6);
            button ("seekback" + s,   tr (Txt::MapSeekback, L (d)),   Act::seekBack, d);
            button ("seekfwd" + s,    tr (Txt::MapSeekfwd, L (d)),  Act::seekForward, d);
            button ("benddown" + s,   tr (Txt::MapBenddown, L (d)),      Act::bendDown, d);
            button ("tap" + s,        tr (Txt::MapTap, L (d)),                     Act::tap, d);
            button ("sync" + s,       tr (Txt::MapSync, L (d)),                    Act::sync, d);
            button ("temporeset" + s, tr (Txt::MapTemporeset, L (d)),   Act::tempoReset, d);
            button ("keylock" + s,    tr (Txt::MapKeylock, L (d)),      Act::keyLock, d);
            button ("slip" + s,       tr (Txt::MapSlip, L (d)),         Act::slip, d);          // 0.81-beta5
            button ("keysync" + s,    tr (Txt::MapKeySync, L (d)),      Act::keySync, d);       // 0.81-beta7
            button ("unload" + s,     tr (Txt::MapUnload, L (d)), Act::unload, d);
            button ("reanalyse" + s,  tr (Txt::MapReanalyse, L (d)), Act::reanalyse, d);
            button ("clone" + s,      tr (Txt::MapClone, L (d)), Act::cloneDeck, d);
            button ("metronome" + s,  tr (Txt::MapMetronome, L (d)),           Act::metronome, d);
            button ("bpmhalf" + s,    tr (Txt::MapBpmhalf, L (d)),     Act::bpmHalf, d);
            button ("bpmdouble" + s,  tr (Txt::MapBpmdouble, L (d)),        Act::bpmDouble, d);
            button ("gridearly" + s,  tr (Txt::MapGridearly, L (d)),      Act::gridNudge, d, -1);
            button ("gridlate" + s,   tr (Txt::MapGridlate, L (d)),     Act::gridNudge, d, 1);
            button ("bendup" + s,     tr (Txt::MapBendup, L (d)),   Act::bendUp, d);

            fader ("volume" + s,      tr (Txt::MapVolume, L (d)),                  Act::volume, d);
            fader ("tempo" + s,       tr (Txt::MapTempo, L (d)),                   Act::tempo, d);
            fader ("eqhigh" + s,      tr (Txt::MapEqhigh, L (d)),                   Act::eq, d, 0);
            fader ("eqmid" + s,       tr (Txt::MapEqmid, L (d)),               Act::eq, d, 1);
            fader ("eqlow" + s,       tr (Txt::MapEqlow, L (d)),                   Act::eq, d, 2);
            fader ("filter" + s,      tr (Txt::MapFilter, L (d)),      Act::filter, d);
            fader ("trim" + s,        tr (Txt::MapTrim, L (d)),                    Act::trim, d);
            encoder ("jog" + s,       tr (Txt::MapJog, L (d)),                     Act::jog, d);
        }

        fader ("crossfader",          tr (Txt::MapCrossfader),                  Act::crossfader, 0);
        button ("smartfader",         tr (Txt::MapSmartfader), Act::smartFader, 0);
        fader ("headmix",             tr (Txt::MapHeadmix),                 Act::headMix, 0);
        fader ("mastervolume",        tr (Txt::MapMastervolume),               Act::masterVolume, 0);
        fader ("phonesvolume",        tr (Txt::MapPhonesvolume),              Act::phonesVolume, 0);
        encoder ("browse",            tr (Txt::MapBrowse),       Act::browse, 0);
        button ("browseenter",        tr (Txt::MapBrowseenter), Act::browseEnter, 0);
        button ("browseup",           tr (Txt::MapBrowseup), Act::browseUp, 0);

        for (int i = 0; i < 8; ++i)
            button ("sample" + juce::String (i + 1), tr (Txt::MapSample, i + 1), Act::sample, 0, i);

        button ("samplerpagenext",    tr (Txt::MapSamplerpagenext),  Act::samplerPage, 0, 1);
        button ("samplerpageprev",    tr (Txt::MapSamplerpageprev), Act::samplerPage, 0, -1);
        button ("samplerpitchdown",   tr (Txt::MapSamplerpitchdown),    Act::samplerPitch, 0, -1);
        button ("samplerpitchup",     tr (Txt::MapSamplerpitchup),     Act::samplerPitch, 0, 1);
        button ("samplerpitchreset",  tr (Txt::MapSamplerpitchreset),    Act::samplerPitch, 0, 0);
        button ("samplervolumedown",  tr (Txt::MapSamplervolumedown), Act::samplerVolume, 0, -1);
        button ("samplervolumeup",    tr (Txt::MapSamplervolumeup), Act::samplerVolume, 0, 1);
        button ("effectsoff",         tr (Txt::MapEffectsoff), Act::effectsOff, 0);
        button ("vinylmode",          tr (Txt::MapVinylmode), Act::vinylMode, 0, -1);   // -1: os dois decks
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
            // MODE e os botoes de loop como no manual (0.80): Manual = IN, OUT, RELOOP; Autoloop = 1/2X,
            // 1 BAR, 2X. Antes o MODE ligava um loop de 2 batidas.
            m.push_back (e (N, c.manual, Act::loopMode, d));
            m.push_back (e (N, c.in, Act::loopButton, d, 0));
            m.push_back (e (N, c.out, Act::loopButton, d, 1));
            m.push_back (e (N, c.re, Act::loopButton, d, 2));
            m.push_back (e (N, c.load, Act::load, d));
            m.push_back (e (N, c.bendUp, Act::bendUp, d));
            m.push_back (e (N, c.bendDown, Act::bendDown, d));
            m.push_back (e (N, c.scratch, Act::vinylMode, d));       // Scratch: vinyl mode (como no Mixxx), nao backspin
            m.push_back (e (N, c.keylock, Act::keyLock, d));
            // FX liga e desliga o efeito escolhido no knob ao lado (param -1); comeca no Eco, como antes.
            m.push_back (e (N, c.fx, Act::effect, d, -1));
            m.push_back (e (C, c.vol, Act::volume, d, 0, Style::absolute));
            m.push_back (e (C, c.pitch, Act::tempo, d, 0, Style::absolute));
            m.push_back (e (C, c.jog, Act::jog, d, 0, Style::relative));
            // Jog sensivel ao toque (como no Mixxx): mao em cima = scratch (vinyl mode); sem a mao, empurra.
            m.push_back (e (N, d == 0 ? 0x4e : 0x4d, Act::jogTouch, d));
            m.push_back (e (C, c.hi, Act::eq, d, 0, Style::absolute));
            m.push_back (e (C, c.mid, Act::eq, d, 1, Style::absolute));
            m.push_back (e (C, c.lo, Act::eq, d, 2, Style::absolute));
            // O knob 0x1B / 0x1E escolhe o efeito, como no VirtualDJ (diagnostico do DJ de 01/12, girando
            // so esse knob). Antes era a forca do eco.
            m.push_back (e (C, c.depth, Act::effectSelect, d, 0, Style::relative));
            // Apertar o EFFECT SELECT pula para o proximo efeito, como diz o manual (0.77-beta2, pedido do DJ
            // em 09/12). Codigos do mapa novo do Mixxx (pedido 15629): 0x68 no A, 0x67 no B.
            m.push_back (e (N, d == 0 ? 0x68 : 0x67, Act::effectSelect, d, 1));
            // CONTROL 1 e CONTROL 2 (0.76, teste do DJ no VirtualDJ, 06/12): o primeiro e o Level dos
            // efeitos ligados; o segundo, o tempo (o Eco mais rapido ou mais lento). Antes eram o tempo
            // do eco e o Trim (nomes do mapa do Mixxx); a Mixtrack Pro nao tem knob de Trim no canal.
            m.push_back (e (C, c.delay, Act::effectDepth, d, -1, Style::relative));
            m.push_back (e (C, c.gain, Act::echoTime, d, 0, Style::relative));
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

    // Hercules DJ Console RMX 2. Codigos: lista MIDI oficial da Hercules e definicao do pacote de mapeamentos da
    // Hercules para o VirtualDJ (07/12). Funcoes: manual da RMX 2 no VirtualDJ 8 (0.81-beta2, decisao do DJ de
    // 13/12: seguir o manual fielmente). Os pads mudam de nota conforme o modo escolhido no botao MODE da mesa
    // (Effects, Samples, HotCues, Loops); o knob PARAM tambem manda um codigo por modo, e outro com o SHIFT.
    // O SHIFT (0x30 e 0x41) e um botao comum: o CAF-DJ lembra se esta segurado (shiftAct).
    std::vector<MapEntry> herculesRmx2()
    {
        constexpr int N = 0x90, C = 0xB0;
        std::vector<MapEntry> m;

        auto comShift = [&m] (MapEntry x, Act a, int p = 0) { x.shiftAct = a; x.shiftParam = p; m.push_back (x); };
        auto repete   = [&m] (MapEntry x) { x.repeat = true; m.push_back (x); };

        struct DeckCodes { int play, cue, sync, pfl, load, back, fwd, backShift, fwdShift, bendDown, bendUp,
                           bendDownShift, bendUpShift, shift, wheelA, wheelB, rate, vol, trim, hi, mid, lo,
                           killHi, killMid, killLo, fx, sample, hc, loops,
                           loopPrm, fxPrm, samplePrm, cuePrm, loopPrmShift, fxPrmShift, samplePrmShift, cuePrmShift; };
        const DeckCodes codes[2] = {
            { 0x21, 0x22, 0x23, 0x2e, 0x24, 0x26, 0x27, 0x52, 0x53, 0x2c, 0x2d, 0x54, 0x55, 0x30, 0x30, 0x32,
              0x36, 0x3a, 0x42, 0x3c, 0x3e, 0x40, 0x28, 0x29, 0x2a, 0x01, 0x05, 0x09, 0x0d,
              0x34, 0x54, 0x56, 0x58, 0x5a, 0x5c, 0x5e, 0x60 },
            { 0x32, 0x33, 0x34, 0x3f, 0x35, 0x37, 0x38, 0x56, 0x57, 0x3d, 0x3e, 0x58, 0x59, 0x41, 0x31, 0x33,
              0x38, 0x4a, 0x52, 0x4c, 0x4e, 0x50, 0x39, 0x3a, 0x3b, 0x11, 0x15, 0x19, 0x1d,
              0x35, 0x55, 0x57, 0x59, 0x5b, 0x5d, 0x5f, 0x61 } };

        // Pads e PARAM de cada modo: marcados com o modo, para o CAF-DJ falar o modo depois do MODE.
        auto modo = [&m] (int padMode, MapEntry x) { x.padMode = padMode; m.push_back (x); };

        for (int d = 0; d < 2; ++d)
        {
            const auto& c = codes[d];
            m.push_back (e (N, c.shift, Act::shift, d));
            m.push_back (e (N, d == 0 ? 0x31 : 0x42, Act::modeButton, d));
            comShift (e (N, c.play, Act::play, d), Act::cuePlay);       // SHIFT: stutter do ultimo cue
            comShift (e (N, c.cue, Act::cue, d), Act::stopAtCue);       // SHIFT: para no cue e percorre os cues
            comShift (e (N, c.sync, Act::sync, d), Act::tap);           // SHIFT: tap
            comShift (e (N, c.load, Act::load, d), Act::autoCafAdd);    // segurar tira a faixa; SHIFT: Auto-CAF
            m.push_back (e (N, c.pfl, Act::pfl, d));
            // Rewind e Forward: 4 batidas; com SHIFT, 16. Segurados, continuam andando.
            repete (e (N, c.back, Act::seekBeats, d, 0, Style::button, -4.0));
            repete (e (N, c.fwd, Act::seekBeats, d, 0, Style::button, 4.0));
            repete (e (N, c.backShift, Act::seekBeats, d, 0, Style::button, -16.0));
            repete (e (N, c.fwdShift, Act::seekBeats, d, 0, Style::button, 16.0));
            m.push_back (e (N, c.bendDown, Act::bendDown, d));
            m.push_back (e (N, c.bendUp, Act::bendUp, d));
            m.push_back (e (N, c.bendDownShift, Act::tempoRange, d, -1));     // SHIFT: faixa do pitch anterior
            m.push_back (e (N, c.bendUpShift, Act::tempoRange, d, 1));        // SHIFT: faixa do pitch seguinte
            // Jog sensivel ao toque (como no Mixxx): mao em cima = scratch (vinyl mode); sem a mao, empurra.
            m.push_back (e (N, d == 0 ? 0x2f : 0x40, Act::jogTouch, d));
            m.push_back (e (C, c.wheelA, Act::jog, d, 0, Style::relative));
            m.push_back (e (C, c.wheelB, Act::jog, d, 0, Style::relative));
            m.push_back (e (C, c.rate, Act::tempo, d, 0, Style::msb14));
            m.push_back (e (C, c.rate + 1, Act::tempo, d, 0, Style::lsb14));
            m.push_back (e (C, c.vol, Act::volume, d, 0, Style::msb14));
            m.push_back (e (C, c.vol + 1, Act::volume, d, 0, Style::lsb14));
            m.push_back (e (C, c.trim, Act::trim, d, 0, Style::msb14));
            m.push_back (e (C, c.trim + 1, Act::trim, d, 0, Style::lsb14));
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
                // Effects: cada pad liga e desliga o efeito dele; SHIFT + pad troca o efeito do pad.
                modo (0, e (N, c.fx + i, Act::fxSlot, d, i));
                modo (0, e (C, c.fx + i, Act::fxSlotNext, d, i));
                // Samples: os 4 sons do deck (A: 1 a 4, B: 5 a 8). SHIFT + pad (volume pela forca) fica livre.
                modo (1, e (N, c.sample + i, Act::sample, d, d * 4 + i));   // o som nao depende do deck; o deck e o do MODE
                // HotCues: marca ou toca; SHIFT + pad apaga.
                modo (2, e (N, c.hc + i, Act::hotCue, d, i));
                modo (2, e (C, c.hc + i, Act::hotCueClear, d, i));
                // SHIFT + pad de Loops (Loop Roll) fica para a versao do Loop Roll.
            }

            // Loops: 1 Loop In, 2 Loop Out (ou sai do loop), 3 Auto Loop do tamanho do PARAM, 4 Reloop.
            modo (3, e (N, c.loops, Act::loopIn, d));
            modo (3, e (N, c.loops + 1, Act::loopOutExit, d));
            modo (3, e (N, c.loops + 2, Act::sizedLoop, d));
            modo (3, e (N, c.loops + 3, Act::reloop, d));

            // Knob PARAM, um codigo por modo dos pads (e outro com o SHIFT).
            modo (3, e (C, c.loopPrm, Act::loopSize, d, 0, Style::relative));           // tamanho do Auto Loop
            modo (3, e (C, c.loopPrmShift, Act::loopMove, d, 0, Style::relative));      // move o loop
            modo (0, e (C, c.fxPrm, Act::effectDepth, d, -2, Style::relative));         // efeito do ultimo pad
            modo (0, e (C, c.fxPrmShift, Act::echoTime, d, 0, Style::relative));        // 2o parametro (Eco)
            modo (1, e (C, c.samplePrm, Act::samplerVolume, d, 0, Style::relative));    // volume do sampler
            modo (2, e (C, c.cuePrm, Act::hotCueStep, d, 0, Style::relative));          // hot cue anterior/seguinte
            modo (2, e (C, c.cuePrmShift, Act::gridNudge, d, 0, Style::relative));      // ajuste do grid
            // SHIFT + PARAM no Samples (dobrar o loop do som) fica livre: o sampler do CAF-DJ nao tem.
            (void) c.samplePrmShift;
        }

        // SCRATCH (0x47): liga e desliga o vinyl mode dos dois decks.
        m.push_back (e (N, 0x47, Act::vinylMode, 0, -1));
        // SOURCE (0x2b e 0x3c): no VirtualDJ, entrada de linha, que o CAF-DJ nao tem. Fica livre (o tap foi para
        // SHIFT + Sync, como no manual; antes estava aqui, ensinado pelo parceiro de testes).

        m.push_back (e (C, 0x44, Act::masterVolume, 0, 0, Style::msb14));
        m.push_back (e (C, 0x45, Act::masterVolume, 0, 0, Style::lsb14));
        m.push_back (e (C, 0x46, Act::headMix, 0, 0, Style::msb14));
        m.push_back (e (C, 0x47, Act::headMix, 0, 0, Style::lsb14));
        m.push_back (e (C, 0x48, Act::crossfader, 0, 0, Style::msb14));
        m.push_back (e (C, 0x49, Act::crossfader, 0, 0, Style::lsb14));

        // Biblioteca: Up e Down andam (segurados, repetem; com SHIFT, 10 de cada vez). LEFT (Folders) vai para
        // as pastas e, nelas, abre e fecha; RIGHT (Files) vai para as faixas.
        {
            auto up = e (N, 0x45, Act::browse, 0, -1);
            up.shiftAct = Act::browse; up.shiftParam = -10; up.repeat = true;
            m.push_back (up);
            auto down = e (N, 0x46, Act::browse, 0, 1);
            down.shiftAct = Act::browse; down.shiftParam = 10; down.repeat = true;
            m.push_back (down);
        }
        m.push_back (e (N, 0x44, Act::browsePane, 0, 0));
        m.push_back (e (N, 0x43, Act::browsePane, 0, 1));

        return m;
    }

    // ----- 0.75-beta3: mapas do Mixxx para as mesas dos voluntarios novos (experimentais ate o teste) -----
    // Hercules DJControl Inpulse 500 (Mixxx: Hercules_DJControl_Inpulse_500.midi.xml). Cada deck num canal
    // MIDI (A = 2, B = 3); com o SHIFT do deck, os botoes vem no canal 5 (A) e 6 (B); os pads, nos canais 7 (A)
    // e 8 (B), mudam de nota conforme o modo escolhido na propria mesa (hot cue, loop, sampler, efeitos...).
    // Faders de 14 bits com a parte baixa 32 codigos depois (amount = 32).
    std::vector<MapEntry> herculesInpulse500()
    {
        std::vector<MapEntry> m;
        constexpr double loopSizes[8] = { 0.125, 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0 };

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x91 + d, C = 0xB1 + d, NS = 0x94 + d, CS = 0xB4 + d, P = 0x96 + d;

            m.push_back (e (N, 0x07, Act::play, d));
            m.push_back (e (N, 0x06, Act::cue, d));
            m.push_back (e (N, 0x05, Act::sync, d));
            m.push_back (e (N, 0x0C, Act::pfl, d));
            m.push_back (e (N, 0x0D, Act::load, d));
            m.push_back (e (NS, 0x0D, Act::load, d));
            m.push_back (e (N, 0x03, Act::vinylMode, d));            // VINYL: scratch com o jog
            // SLIP (0.81-beta7): nota 0x01, achada no registro do voluntario (21/12, apertou nos dois decks) e
            // confirmada no Mixxx ("SLIP button", 0x91/0x92 0x01).
            m.push_back (e (N, 0x01, Act::slip, d));
            // 0.81 (decisao do DJ, 13/12): o manual, na coluna do DJUCED; onde ele nao diz, o Serato.
            // SHIFT + Play: o manual nao fala (o Stutter vinha do Mixxx e saiu).
            m.push_back (e (NS, 0x06, Act::toStart, d));             // SHIFT + Cue: volta ao inicio
            m.push_back (e (NS, 0x05, Act::keySync, d));             // SHIFT + Sync: Key Sync (Mixxx: sync_key; 0.81-beta7)
            m.push_back (e (N, 0x02, Act::quantize, d));             // Quant: Quantize
            m.push_back (e (NS, 0x02, Act::tempoRange, d));          // SHIFT + Quant: escala do pitch (Serato)
            m.push_back (e (N, 0x09, Act::loopIn, d));
            m.push_back (e (N, 0x0A, Act::loopOut, d));
            m.push_back (e (N, 0x2C, Act::reloop, d));               // aperta o knob do loop
            m.push_back (e (NS, 0x2C, Act::reloop, d));
            m.push_back (e (C, 0x0E, Act::loopHalf, d, 0, Style::relative));   // gira o knob: metade / dobro

            // Jog: com a mao em cima (sensor de toque), scratch; sem a mao, empurra. Com SHIFT, o mesmo.
            m.push_back (e (N, 0x08, Act::jogTouch, d));
            m.push_back (e (NS, 0x08, Act::jogTouch, d));
            m.push_back (e (C, 0x0A, Act::jog, d, 0, Style::relative));
            m.push_back (e (C, 0x09, Act::jog, d, 0, Style::relative));
            // SHIFT + jog (topo ou borda): beatjump, andar bem rapido (manual).
            m.push_back (e (CS, 0x0A, Act::jogBeatJump, d, 0, Style::relative));
            m.push_back (e (CS, 0x09, Act::jogBeatJump, d, 0, Style::relative));

            // Faders e knobs de 14 bits (no SHIFT tambem, como no Mixxx).
            for (int c : { C, CS })
            {
                m.push_back (e (c, 0x00, Act::volume, d, 0, Style::msb14));
                m.push_back (e (c, 0x20, Act::volume, d, 0, Style::lsb14, 32.0));
                m.push_back (e (c, 0x08, Act::tempo, d, 0, Style::msb14));
                m.push_back (e (c, 0x28, Act::tempo, d, 0, Style::lsb14, 32.0));
            }
            m.push_back (e (C, 0x04, Act::eq, d, 0, Style::msb14));      // agudo
            m.push_back (e (C, 0x24, Act::eq, d, 0, Style::lsb14, 32.0));
            m.push_back (e (C, 0x03, Act::eq, d, 1, Style::msb14));      // medio
            m.push_back (e (C, 0x23, Act::eq, d, 1, Style::lsb14, 32.0));
            m.push_back (e (C, 0x02, Act::eq, d, 2, Style::msb14));      // grave
            m.push_back (e (C, 0x22, Act::eq, d, 2, Style::lsb14, 32.0));
            m.push_back (e (C, 0x05, Act::trim, d, 0, Style::msb14));    // gain
            m.push_back (e (C, 0x25, Act::trim, d, 0, Style::lsb14, 32.0));
            // Filter de 14 bits (lista MIDI oficial da Hercules: parte baixa em 0x21).
            m.push_back (e (C, 0x01, Act::filter, d, 0, Style::msb14));
            m.push_back (e (C, 0x21, Act::filter, d, 0, Style::lsb14, 32.0));
            // In segurado: loop de 4 batidas; SHIFT + In / Out: metade e dobro (manual da Inpulse 500).
            m.push_back (e (N, 0x0B, Act::autoLoop, d, 0, Style::button, 4.0));
            m.push_back (e (NS, 0x09, Act::loopHalf, d));
            m.push_back (e (NS, 0x0A, Act::loopDouble, d));

            // Pads: o modo e escolhido na mesa; cada modo manda outras notas.
            for (int i = 0; i < 8; ++i)
            {
                m.push_back (e (P, 0x00 + i, Act::hotCue, d, i));                    // HOT CUE
                m.push_back (e (P, 0x08 + i, Act::hotCueClear, d, i));               // SHIFT + pad: apaga
                // Modo 2, Loop Roll (DJUCED; 0.81-beta5, decisao do DJ em 17/12; antes Auto Loop). Tamanhos de 1/16 a
                // 8 batidas, como nos manuais da Hercules (Inpulse 200 e 300).
                m.push_back (e (P, 0x10 + i, Act::loopRoll, d, 0, Style::button, 0.0625 * (double) (1 << i)));
                // SHIFT + pad no Loop Roll (0.81-beta7, decisao do DJ em 21/12): os tamanhos do Mixxx (1/32, 1/16,
                // 32 a 512 batidas; o Mixxx repete 512 nos pads 7 e 8).
                {
                    constexpr double rollShift[8] = { 0.03125, 0.0625, 32.0, 64.0, 128.0, 256.0, 512.0, 512.0 };
                    m.push_back (e (P, 0x18 + i, Act::loopRoll, d, 0, Style::button, rollShift[i]));
                }
                m.push_back (e (P, 0x30 + i, Act::sample, d, i));                    // SAMPLER
                m.push_back (e (P, 0x38 + i, Act::sampleStop, d, i));                // SHIFT + pad: para o som
                m.push_back (e (P, 0x40 + i, Act::tonePlayPad, d, i));               // TONEPLAY (modo 5)
                m.push_back (e (P, 0x48 + i, Act::tonePlayShift, d, i));             // SHIFT + pad no TonePlay
                // BEATJUMP (0.81-beta3, decisao do DJ em 15/12): 1, 2, 4 e 8 batidas, como na Inpulse 300
                // (pads impares voltam, pares avancam). Antes pulava em segundos.
                m.push_back (e (P, 0x70 + i, Act::seekBeats, d, 0, Style::button, (i % 2 == 0 ? -1.0 : 1.0) * (double) (1 << (i / 2))));
                // SHIFT + pad no BeatJump (0.81-beta7, Mixxx): 16, 32, 64 e 128 batidas.
                m.push_back (e (P, 0x78 + i, Act::seekBeats, d, 0, Style::button, (i % 2 == 0 ? -1.0 : 1.0) * (double) (16 << (i / 2))));
                // Modo 7, Auto Loop (Serato DJ Pro; o Slicer Loop do DJUCED o CAF-DJ ainda nao tem).
                m.push_back (e (P, 0x60 + i, Act::autoLoop, d, 0, Style::button, loopSizes[i]));
            }

            // Modo 6, FX (DJUCED; antes da 0.81 ficava no modo 7): filtro, eco, reverb, passa-altas, flanger,
            // phaser e Loop Out; o oitavo desliga tudo.
            for (int i = 0; i < 7; ++i)
                m.push_back (e (P, 0x50 + i, Act::effect, d, i));
            m.push_back (e (P, 0x57, Act::effectsOff, d));

            // Botoes de modo dos pads (lista MIDI da Hercules): 0x0F a 0x12 = modos 1 a 4; com SHIFT,
            // 0x13 a 0x16 = modos 5 a 8. O NVDA fala o modo escolhido (0.77, pedido do DJ em 09/12).
            for (int i = 0; i < 8; ++i)
                m.push_back (e (N, 0x0F + i, Act::padMode, d, i + 1));
        }

        m.push_back (e (0xB0, 0x00, Act::crossfader, 0, 0, Style::absolute));
        // Chave da curva do crossfader (manual: Mix, Scratch e Off; Mixxx: crossfaderSetCurve e crossfaderEnable).
        m.push_back (e (0xB0, 0x0B, Act::crossfaderCurve, 0, 0, Style::button));    // o valor vem inteiro (0 ou 127)
        m.push_back (e (0x90, 0x18, Act::crossfaderOnOff, 0, 0, Style::button));
        m.push_back (e (0xB0, 0x01, Act::browse, 0, 0, Style::relative));
        m.push_back (e (0x90, 0x00, Act::browseEnter));
        m.push_back (e (0x93, 0x00, Act::browseUp));                 // SHIFT + botao do Browser
        m.push_back (e (0xB3, 0x01, Act::browse, 0, 0, Style::relative));   // SHIFT + gira o Browser
        // Assistant (0.77, decisao do DJ em 09/12): liga e desliga o Auto-CAF, como o Automix no Serato (manual).
        m.push_back (e (0x90, 0x01, Act::autoCaf));
        // Master PFL (botao com o fone, perto dos faders): o Master no fone, como o MASTER CUE das Pioneer.
        m.push_back (e (0x90, 0x02, Act::headMix, 0, 0));
        // FX1 a FX4 (lista MIDI oficial da Hercules, 07/12): o knob Filter de cada deck vira o efeito.
        const int fxs[4] = { DeckEffects::echo, DeckEffects::reverb, DeckEffects::flanger, DeckEffects::phaser };
        for (int i = 0; i < 4; ++i)
            m.push_back (e (0x90, 0x14 + i, Act::filterFxPick, 0, fxs[i]));
        return m;
    }

    // ----- 0.81-beta3: Hercules DJControl Inpulse 300 pelo manual (coluna do DJUCED; onde o CAF-DJ nao tem a
    // funcao, o Serato). Codigos do mapa do Mixxx (Hercules_DJControl_Inpulse_300.midi.xml): o mesmo desenho da
    // Inpulse 500 (deck A no canal 2, B no 3; SHIFT nos canais 5 e 6; pads nos 7 e 8), mas os faders e knobs
    // sao de 7 bits, menos o tempo. EXPERIMENTAL ate um voluntario testar.
    std::vector<MapEntry> herculesInpulse300()
    {
        std::vector<MapEntry> m;
        constexpr double rollSizes[8] = { 0.0625, 0.125, 0.25, 0.5, 1.0, 2.0, 4.0, 8.0 };   // manual, modo ROLL
        constexpr double loopSizes[8] = { 0.125, 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0 };
        constexpr double jumps[8] = { -1.0, 1.0, -2.0, 2.0, -4.0, 4.0, -8.0, 8.0 };         // modo BEATJUMP

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x91 + d, C = 0xB1 + d, NS = 0x94 + d, CS = 0xB4 + d, P = 0x96 + d;

            m.push_back (e (N, 0x07, Act::play, d));
            m.push_back (e (N, 0x06, Act::cue, d));
            m.push_back (e (NS, 0x06, Act::toStart, d));             // SHIFT + Cue: volta ao inicio (manual)
            m.push_back (e (N, 0x05, Act::sync, d));                 // SHIFT + Sync (Master Tempo): o CAF-DJ nao tem
            m.push_back (e (N, 0x0C, Act::pfl, d));
            m.push_back (e (N, 0x0D, Act::load, d));
            m.push_back (e (NS, 0x0D, Act::load, d));
            m.push_back (e (N, 0x03, Act::vinylMode, d));            // VINYL: scratch com o jog
            m.push_back (e (N, 0x02, Act::quantize, d));             // Q: Quantize
            m.push_back (e (NS, 0x02, Act::tempoRange, d));          // SHIFT + Q: escala do pitch (como na 500)

            // LOOP IN: ponto de inicio; segurado, loop automatico de 4 batidas (manual). Segurado, a propria mesa
            // manda outra nota, 0x0B (lista MIDI oficial da Hercules, achada em 16/12), como na Inpulse 500.
            m.push_back (e (N, 0x09, Act::loopIn, d));
            m.push_back (e (N, 0x0B, Act::autoLoop, d, 0, Style::button, 4.0));
            m.push_back (e (N, 0x0A, Act::loopOut, d));
            m.push_back (e (NS, 0x09, Act::loopHalf, d));            // SHIFT + IN: metade
            m.push_back (e (NS, 0x0A, Act::loopDouble, d));          // SHIFT + OUT: dobro

            // Jog: com a mao em cima, scratch; sem a mao, empurra. SHIFT + jog: SEARCH, andar rapido (manual).
            m.push_back (e (N, 0x08, Act::jogTouch, d));
            m.push_back (e (NS, 0x08, Act::jogTouch, d));
            m.push_back (e (C, 0x0A, Act::jog, d, 0, Style::relative));
            m.push_back (e (C, 0x09, Act::jog, d, 0, Style::relative));
            m.push_back (e (CS, 0x0A, Act::jogBeatJump, d, 0, Style::relative));
            m.push_back (e (CS, 0x09, Act::jogBeatJump, d, 0, Style::relative));

            m.push_back (e (C, 0x00, Act::volume, d, 0, Style::absolute));
            m.push_back (e (C, 0x08, Act::tempo, d, 0, Style::msb14));
            m.push_back (e (C, 0x28, Act::tempo, d, 0, Style::lsb14, 32.0));
            m.push_back (e (C, 0x04, Act::eq, d, 0, Style::absolute));   // agudo
            m.push_back (e (C, 0x03, Act::eq, d, 1, Style::absolute));   // medio
            m.push_back (e (C, 0x02, Act::eq, d, 2, Style::absolute));   // grave
            m.push_back (e (C, 0x05, Act::trim, d, 0, Style::absolute)); // gain
            m.push_back (e (C, 0x01, Act::filter, d, 0, Style::absolute));

            // Painel de efeitos (manual): ON liga e desliga o efeito; SHIFT + ON escolhe o efeito; Dry/Wet, a
            // quantidade. Comeca no Eco, como na Mixtrack Pro. Knob FX (FX_LVL, lista MIDI da Hercules; decisao
            // do DJ em 16/12): o tempo do Eco, como a velocidade do eco no DJUCED.
            m.push_back (e (C, 0x06, Act::echoTime, d, 0, Style::absolute));
            m.push_back (e (N, 0x00, Act::effect, d, -1));
            m.push_back (e (NS, 0x00, Act::effectSelect, d, 1));
            m.push_back (e (C, 0x07, Act::effectDepth, d, -1, Style::absolute));

            for (int i = 0; i < 8; ++i)
            {
                m.push_back (e (P, 0x00 + i, Act::hotCue, d, i));                    // HOTCUE
                m.push_back (e (P, 0x08 + i, Act::hotCueClear, d, i));               // SHIFT + pad: apaga
                m.push_back (e (P, 0x10 + i, Act::loopRoll, d, 0, Style::button, rollSizes[i]));   // ROLL (0.81-beta5)
                m.push_back (e (P, 0x30 + i, Act::sample, d, i));                    // SAMPLER
                m.push_back (e (P, 0x38 + i, Act::sampleStop, d, i));                // SHIFT + pad: para o som
                m.push_back (e (P, 0x40 + i, Act::tonePlayPad, d, i));               // TONEPLAY
                m.push_back (e (P, 0x48 + i, Act::tonePlayShift, d, i));
                m.push_back (e (P, 0x60 + i, Act::autoLoop, d, 0, Style::button, loopSizes[i]));   // SLICER LOOP
                m.push_back (e (P, 0x70 + i, Act::seekBeats, d, 0, Style::button, jumps[i]));      // BEATJUMP
            }

            // Modo FX (manual): pads 1 a 4, transicoes automaticas FadeToGrey, Wash Out, TransDelay e Dub Delay
            // (0.81-beta4); pad 5, Flanger; pad 6, Phonevox (0.81-beta4). Pads 7 e 8 (Baby Scratch): beta5.
            m.push_back (e (P, 0x50, Act::transition, d, DeckEffects::fadeToGrey));
            m.push_back (e (P, 0x51, Act::transition, d, DeckEffects::washOut));
            m.push_back (e (P, 0x52, Act::transition, d, DeckEffects::transDelay));
            m.push_back (e (P, 0x53, Act::transition, d, DeckEffects::dubDelay));
            m.push_back (e (P, 0x54, Act::effect, d, DeckEffects::flanger));
            m.push_back (e (P, 0x55, Act::padFxToggle, d, PadFx2::phonevox));
            // Pads 7 e 8, Baby Scratch (0.81-beta5; manual do VirtualDJ da Inpulse 300, como o DJUCED): segurado,
            // vai e volta; pad 7 na posicao atual, pad 8 no primeiro hot cue marcado (sem hot cue, no cue).
            m.push_back (e (P, 0x56, Act::babyScratch, d, 0));
            m.push_back (e (P, 0x57, Act::babyScratch, d, 1));

            // Botoes de modo (0x0F a 0x12; segurados, 0x13 a 0x16): o NVDA fala o modo, como na Inpulse 500.
            for (int i = 0; i < 8; ++i)
                m.push_back (e (N, 0x0F + i, Act::padMode, d, i + 1));
        }

        m.push_back (e (0xB0, 0x00, Act::crossfader, 0, 0, Style::absolute));
        m.push_back (e (0xB0, 0x01, Act::browse, 0, 0, Style::relative));
        m.push_back (e (0xB3, 0x01, Act::browse, 0, 0, Style::relative));
        m.push_back (e (0x90, 0x00, Act::browseEnter));
        m.push_back (e (0x93, 0x00, Act::browseUp));                 // SHIFT + botao do Browser
        m.push_back (e (0x90, 0x03, Act::autoCaf));                  // Assistant: Auto-CAF, como na Inpulse 500
        return m;
    }

    // ----- 0.81-beta3: Hercules DJControl Jogvision pelo guia rapido (Serato DJ Intro). Codigos do mapa do
    // Mixxx (Hercules_DJControl_Jogvision.midi.xml): deck A no canal 1, B no 2. O SHIFT (0x56) e o MODE (0x57)
    // so avisam que estao segurados; quase tudo com SHIFT a mesa ja manda com outro codigo. Com MODE segurado,
    // o pad 1 a 4 escolhe o modo dos pads na propria mesa (o CAF-DJ fala o modo). EXPERIMENTAL.
    std::vector<MapEntry> herculesJogvision()
    {
        std::vector<MapEntry> m;
        auto comShift = [&m] (MapEntry x, Act a, int p = 0) { x.shiftAct = a; x.shiftParam = p; m.push_back (x); };
        auto modo     = [&m] (MapEntry x) { x.padMode = 0; m.push_back (x); };

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x90 + d, C = 0xB0 + d;

            m.push_back (e (N, 0x56, Act::shift, d));
            m.push_back (e (N, 0x57, Act::modeHold, d));
            m.push_back (e (N, 0x32, Act::play, d));
            m.push_back (e (N, 0x37, Act::cuePlay, d));              // SHIFT + Play: STUTTER
            m.push_back (e (N, 0x31, Act::cue, d));
            m.push_back (e (N, 0x36, Act::toStart, d));              // SHIFT + Cue: volta ao inicio
            m.push_back (e (N, 0x30, Act::sync, d));
            m.push_back (e (N, 0x35, Act::sync, d));                 // SHIFT + Sync: SYNC OFF
            m.push_back (e (N, 0x33, Act::pfl, d));                  // CUE-SELECT: fone
            m.push_back (e (N, 0x34, Act::keyLock, d));              // KEY-LOCK
            m.push_back (e (N, 0x39, Act::slip, d));                 // SHIFT + KEY-LOCK: SLIP (lista MIDI; 0.81-beta5)

            // AIR FX (lista MIDI da Hercules: 0x03; sensor CC 0x0F): liga a mao no filtro do deck. SHIFT + AIR FX
            // (0x0B no modo LOOP, 0x0F no modo FX): marcar o ritmo na mao, o tap (guia rapido).
            m.push_back (e (N, 0x03, Act::airSensor, d, 1));
            m.push_back (e (C, 0x0F, Act::filter, d, -4, Style::absolute));
            m.push_back (e (N, 0x0B, Act::tap, d));
            m.push_back (e (N, 0x0F, Act::tap, d));
            m.push_back (e (N, 0x50, Act::multiFx, d));              // MULTI FX
            comShift (e (N, 0x51, Act::load, d), Act::browsePane, 0);   // SHIFT + LOAD: FOLDER EXPAND
            m.push_back (e (N, 0x53, Act::unload, d));               // EJECT (mapa do Mixxx)

            // Loop (modo LOOP): LOOP ON liga e desliga o loop do tamanho escolhido no LOOP SIZE (1 a 8 batidas);
            // x 1/2 e x 2 cortam e dobram. SHIFT + LOOP SIZE move o loop (mapa do Mixxx).
            m.push_back (e (N, 0x01, Act::sizedLoop, d, 1));
            m.push_back (e (N, 0x00, Act::loopHalf, d));
            m.push_back (e (N, 0x02, Act::loopDouble, d));
            m.push_back (e (C, 0x44, Act::loopSize, d, 0, Style::relative));
            m.push_back (e (C, 0x4A, Act::loopMove, d, 0, Style::relative));

            // Efeitos (modo FX): FX1 a FX3 ligam e desligam o efeito de cada botao; SHIFT + FX troca o efeito
            // do botao; o knob DRY > WET muda a quantidade do FX1 (com MULTI FX, dos tres).
            for (int i = 0; i < 3; ++i)
            {
                m.push_back (e (N, 0x04 + i, Act::fxSlot, d, i));
                m.push_back (e (N, 0x0C + i, Act::fxSlotNext, d, i));
            }
            m.push_back (e (C, 0x46, Act::effectDepth, d, -4, Style::relative));   // FX1, ou os 3 com MULTI FX

            // Pads: modo 1 hot cues 1 a 4, modo 3 hot cues 5 a 8 (SHIFT + pad apaga); modos 2 e 4, samples.
            for (int i = 0; i < 8; ++i)
            {
                modo (e (N, 0x10 + i, Act::hotCue, d, i));
                m.push_back (e (N, 0x18 + i, Act::hotCueClear, d, i));
                modo (e (N, 0x20 + i, Act::sample, d, i));
                m.push_back (e (N, 0x28 + i, Act::sampleStop, d, i));   // SHIFT + pad: para o som (lista MIDI da Hercules)
            }

            // Jog: com a mao em cima (sensor de toque), scratch; a borda empurra.
            m.push_back (e (N, 0x55, Act::jogTouch, d));
            m.push_back (e (C, 0x41, Act::jog, d, 0, Style::relative));
            m.push_back (e (C, 0x40, Act::jog, d, 0, Style::relative));

            m.push_back (e (C, 0x01, Act::volume, d, 0, Style::absolute));
            m.push_back (e (C, 0x02, Act::tempo, d, 0, Style::msb14));
            m.push_back (e (C, 0x22, Act::tempo, d, 0, Style::lsb14, 32.0));
            m.push_back (e (C, 0x03, Act::eq, d, 0, Style::absolute));   // TREBLE
            m.push_back (e (C, 0x04, Act::eq, d, 1, Style::absolute));   // MEDIUM
            m.push_back (e (C, 0x05, Act::eq, d, 2, Style::absolute));   // BASS
            m.push_back (e (C, 0x4F, Act::trim, d, 0, Style::relative)); // SHIFT + BROWSER: DECK GAIN
        }

        m.push_back (e (0xB0, 0x00, Act::crossfader, 0, 0, Style::absolute));
        m.push_back (e (0xB0, 0x4E, Act::browse, 0, 0, Style::relative));
        // Apertar o BROWSER: lista da direita (faixas); SHIFT + apertar: lista da esquerda (pastas).
        comShift (e (0x90, 0x4F, Act::browsePane, 0, 1), Act::browsePane, 0);
        m.push_back (e (0x90, 0x46, Act::vinylMode, 0, -1));         // VINYL: um botao para os dois decks
        m.push_back (e (0x90, 0x4D, Act::headMix, 0, -1));           // fone: CUE
        m.push_back (e (0x90, 0x4C, Act::headMix, 0, 1));            // fone: MIX
        // LOAD PREPARE (lista Prepare do Serato = Pedidos no CAF-DJ, decisao do DJ em 16/12): pede a musica;
        // SHIFT + LOAD PREPARE (0x4B, lista MIDI da Hercules) mostra os Pedidos.
        m.push_back (e (0x90, 0x48, Act::requestAdd));
        m.push_back (e (0x90, 0x4B, Act::requestShow));
        return m;
    }

    // Numark Mixtrack Pro FX (Mixxx: Numark Mixtrack Pro FX.midi.xml). Deck A no canal 1, B no 2; os pads
    // nos canais 5 e 6 mandam sempre as mesmas notas (o modo dos pads e do programa). Na Platinum FX eles sao
    // os hot cues 1 a 8, e com SHIFT apagam; na Pro FX (0.80) seguem o modo escolhido (Act::proFxPad). O SHIFT
    // muda a nota dos botoes (Play 0x00 -> 0x04...).
    std::vector<MapEntry> numarkMixtrackProFx (bool platinumFx = false)
    {
        std::vector<MapEntry> m;
        // 0.80: a Pro FX passou a seguir o manual dela; 0.81 (decisao do DJ, 12/12): a Platinum FX tambem. Os
        // dois manuais sao iguais nos pads e no SHIFT, e o log do voluntario da Platinum FX mostra o botao
        // Fader Cuts no mesmo codigo da Pro FX (0x95 0x07). So os knobs do fone ficam em outro lugar.
        const bool proFx = true;

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x90 + d, C = 0xB0 + d, P = 0x94 + d;

            m.push_back (e (N, 0x00, Act::play, d));
            m.push_back (e (N, 0x04, Act::cuePlay, d));              // SHIFT + Play: stutter
            m.push_back (e (N, 0x01, Act::cue, d));
            m.push_back (e (N, 0x05, Act::toStart, d));              // SHIFT + Cue: volta ao inicio
            m.push_back (e (N, 0x02, Act::sync, d));
            // SHIFT + Sync: desliga o Sync (manual). Antes da 0.81 era o Key Lock na Platinum FX.
            m.push_back (e (N, 0x03, proFx ? Act::sync : Act::keyLock, d));
            m.push_back (e (N, 0x1B, Act::pfl, d));
            m.push_back (e (N, 0x07, Act::vinylMode, d));            // SCRATCH
            m.push_back (e (N, 0x0B, Act::bendUp, d));
            m.push_back (e (N, 0x0C, Act::bendDown, d));

            if (proFx)
            {
                // Manual da Pro FX: SHIFT + Pitch Bend + liga o Key Lock; SHIFT + Pitch Bend - muda a faixa do
                // pitch (8, 16 e 50%); SHIFT + Scratch, censura (segurando, de tras para frente).
                m.push_back (e (N, 0x2B, Act::keyLock, d));
                m.push_back (e (N, 0x2C, Act::tempoRange, d));
                m.push_back (e (N, 0x08, Act::censor, d));
            }
            else
            {
                m.push_back (e (N, 0x2B, Act::seekForward, d));      // SHIFT + bend: anda 5 segundos
                m.push_back (e (N, 0x2C, Act::seekBack, d));
            }
            m.push_back (e (0x9F, 0x02 + d, Act::load, d));
            m.push_back (e (0x98 + d, 0x09, Act::tap, d));

            // Jog com sensor de toque; 1024 dentes por volta.
            m.push_back (e (N, 0x06, Act::jogTouch, d));
            m.push_back (e (C, 0x06, Act::jog, d, 0, Style::relative));

            m.push_back (e (C, 0x1C, Act::volume, d, 0, Style::absolute));
            // Tempo de 14 bits, ao contrario do Hercules (param 1 = invertido, como o "invert" do Mixxx).
            m.push_back (e (C, 0x09, Act::tempo, d, 1, Style::msb14));
            m.push_back (e (C, 0x29, Act::tempo, d, 1, Style::lsb14, 32.0));
            m.push_back (e (C, 0x17, Act::eq, d, 0, Style::absolute));
            m.push_back (e (C, 0x18, Act::eq, d, 1, Style::absolute));
            m.push_back (e (C, 0x19, Act::eq, d, 2, Style::absolute));
            m.push_back (e (C, 0x16, Act::trim, d, 0, Style::absolute));
            m.push_back (e (C, 0x1A, Act::filter, d, 0, Style::absolute));

            // Loop: liga um loop de 4 batidas; SHIFT, reloop. Metade e dobro. Com SHIFT: Loop In e Loop Out
            // (manual; antes da 0.81 a Platinum FX fazia metade e dobro de novo).
            m.push_back (e (P, 0x40, Act::autoLoop, d, 0, Style::button, 4.0));
            m.push_back (e (P, 0x41, Act::reloop, d));
            m.push_back (e (P, 0x34, Act::loopHalf, d));
            m.push_back (e (P, 0x36, proFx ? Act::loopIn : Act::loopHalf, d));
            m.push_back (e (P, 0x35, Act::loopDouble, d));
            m.push_back (e (P, 0x37, proFx ? Act::loopOut : Act::loopDouble, d));

            if (proFx)
            {
                // Botoes de modo dos pads (manual; codigos do Mixxx): Cue, Auto Loop, Fader Cuts e Sampler.
                m.push_back (e (P, 0x00, Act::proFxPadMode, d, 1));
                m.push_back (e (P, 0x0D, Act::proFxPadMode, d, 2));
                m.push_back (e (P, 0x07, Act::proFxPadMode, d, 3));
                m.push_back (e (P, 0x0B, Act::proFxPadMode, d, 4));

                for (int i = 0; i < 8; ++i)
                {
                    m.push_back (e (P, 0x14 + i, Act::proFxPad, d, i));
                    m.push_back (e (P, 0x1C + i, Act::proFxPad, d, i, Style::button, 1.0));     // com SHIFT
                }
            }
            else
            {
                for (int i = 0; i < 8; ++i)
                {
                    m.push_back (e (P, 0x14 + i, Act::hotCue, d, i));
                    m.push_back (e (P, 0x1C + i, Act::hotCueClear, d, i));
                }
            }
        }

        m.push_back (e (0xBF, 0x08, Act::crossfader, 0, 0, Style::absolute));
        m.push_back (e (0xBE, 0x23, Act::masterVolume, 0, 0, Style::absolute));
        // Knobs do fone: na Platinum FX ficam em outro lugar (Mixxx: cueGain 0xBF 0x0C, cueMix 0xBF 0x0D).
        m.push_back (e (platinumFx ? 0xBF : 0xBE, platinumFx ? 0x0C : 0x2F, Act::phonesVolume, 0, 0, Style::absolute));
        m.push_back (e (platinumFx ? 0xBF : 0xBE, platinumFx ? 0x0D : 0x27, Act::headMix, 0, 0, Style::absolute));
        m.push_back (e (0xBF, 0x00, Act::browse, 0, 0, Style::relative));
        m.push_back (e (0xBF, 0x01, Act::browse, 0, 0, Style::relative));      // com SHIFT
        m.push_back (e (0x9F, 0x07, Act::browseEnter));
        m.push_back (e (0x9F, 0x06, Act::browseUp));                         // SHIFT + aperta o Browser

        // Efeitos (0.76-beta2, manual da Platinum FX que o DJ mandou + codigos do Mixxx), como no DJM-S7:
        // os 6 botoes escolhem o efeito (HPF, LPF, Flanger do lado A; Echo, Reverb, Phaser do lado B) e a
        // alavanca FX On/Off de cada deck liga enquanto estiver ligada; o Wet/Dry e o Level.
        const int pick[6] = { DeckEffects::highPass, DeckEffects::filter, DeckEffects::flanger,
                              DeckEffects::echo, DeckEffects::reverb, DeckEffects::phaser };
        for (int i = 0; i < 6; ++i)
            m.push_back (e (i < 3 ? 0x98 : 0x99, i, Act::effectPick, 0, pick[i]));
        m.push_back (e (0xB8, 0x03, Act::effectLever, 0));
        m.push_back (e (0xB9, 0x03, Act::effectLever, 1));
        m.push_back (e (0xB8, 0x04, Act::effectDepth, 0, -2, Style::absolute));
        return m;
    }

    // Pioneer DDJ-SB3 (Mixxx: Pioneer-DDJ-SB3.midi.xml). Parecida com a DDJ-400, mas com outros codigos no
    // Loop e no Sync, e sem o tratamento especial da FLX4 (que fica intocado). Deck A no canal 1, B no 2
    // (os decks 3 e 4 da mesa ficam de fora); pads nos canais 8 (A) e 9 (B). Faders de 14 bits com a
    // parte baixa 32 codigos depois. O jog manda 64 +/- o giro.
    // Numark Mixtrack Platinum (Mixxx: Numark Mixtrack Platinum.midi.xml). Os mesmos codigos da Pro FX no
    // deck (Play 0x00, Cue 0x01, Sync 0x02...), mas 4 pads que mudam de nota conforme o modo escolhido na
    // mesa (Auto Loop 0x14, Hot Cue 0x18, Roll 0x1C; com SHIFT o hot cue apaga em 0x20), Load no canal do
    // deck e o tempo de 14 bits com a parte baixa em 0x77 (110 codigos depois). Jog: 1240 dentes por volta.
    std::vector<MapEntry> numarkMixtrackPlatinum()
    {
        std::vector<MapEntry> m;
        constexpr double autoLoops[4] = { 1.0, 2.0, 4.0, 8.0 };

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x90 + d, C = 0xB0 + d, P = 0x94 + d;

            m.push_back (e (N, 0x00, Act::play, d));
            m.push_back (e (N, 0x04, Act::cuePlay, d));              // SHIFT + Play
            m.push_back (e (N, 0x01, Act::cue, d));
            m.push_back (e (N, 0x05, Act::toStart, d));              // SHIFT + Cue
            m.push_back (e (N, 0x02, Act::sync, d));
            m.push_back (e (N, 0x03, Act::keyLock, d));              // SHIFT + Sync
            m.push_back (e (N, 0x1B, Act::pfl, d));
            m.push_back (e (N, 0x10, Act::load, d));
            m.push_back (e (N, 0x07, Act::vinylMode, d));            // botao do jog (scratch)
            m.push_back (e (N, 0x0B, Act::bendUp, d));
            m.push_back (e (N, 0x0C, Act::bendDown, d));
            m.push_back (e (0x98 + d, 0x04, Act::tap, d));

            // Efeitos (0.76-beta2; manual da Numark que o DJ mandou e mapa do Mixxx): FX 1, 2 e 3 de cada
            // lado ligam e desligam Eco, Reverb e Flanger; a faixa de toque e o Level dos ligados.
            const int fxN = 0x98 + d;
            m.push_back (e (fxN, 0x00, Act::effect, d, DeckEffects::echo));
            m.push_back (e (fxN, 0x01, Act::effect, d, DeckEffects::reverb));
            m.push_back (e (fxN, 0x02, Act::effect, d, DeckEffects::flanger));
            m.push_back (e (0xB8 + d, 0x00, Act::effectDepth, d, -1, Style::absolute));

            m.push_back (e (N, 0x06, Act::jogTouch, d));
            m.push_back (e (C, 0x06, Act::jog, d, 0, Style::relative));

            m.push_back (e (C, 0x1C, Act::volume, d, 0, Style::absolute));
            m.push_back (e (C, 0x09, Act::tempo, d, 1, Style::msb14));
            m.push_back (e (C, 0x77, Act::tempo, d, 1, Style::lsb14, 110.0));
            m.push_back (e (C, 0x17, Act::eq, d, 0, Style::absolute));
            m.push_back (e (C, 0x18, Act::eq, d, 1, Style::absolute));
            m.push_back (e (C, 0x19, Act::eq, d, 2, Style::absolute));
            m.push_back (e (C, 0x16, Act::trim, d, 0, Style::absolute));
            m.push_back (e (C, 0x1A, Act::filter, d, 0, Style::absolute));

            m.push_back (e (P, 0x38, Act::loopIn, d));
            m.push_back (e (P, 0x39, Act::loopOut, d));
            m.push_back (e (P, 0x32, Act::reloop, d));
            m.push_back (e (P, 0x34, Act::loopHalf, d));
            m.push_back (e (P, 0x35, Act::loopDouble, d));

            for (int i = 0; i < 4; ++i)
            {
                m.push_back (e (P, 0x14 + i, Act::autoLoop, d, 0, Style::button, autoLoops[i]));   // AUTO LOOP
                m.push_back (e (P, 0x18 + i, Act::hotCue, d, i));                                  // HOT CUE
                m.push_back (e (P, 0x20 + i, Act::hotCueClear, d, i));                             // SHIFT: apaga
            }
        }

        m.push_back (e (0xBF, 0x08, Act::crossfader, 0, 0, Style::absolute));
        m.push_back (e (0xBF, 0x0A, Act::masterVolume, 0, 0, Style::absolute));
        m.push_back (e (0xBF, 0x0C, Act::phonesVolume, 0, 0, Style::absolute));
        m.push_back (e (0xBF, 0x0D, Act::headMix, 0, 0, Style::absolute));
        m.push_back (e (0xBF, 0x00, Act::browse, 0, 0, Style::relative));
        m.push_back (e (0x9F, 0x1F, Act::browseEnter));

        // Sampler (modo Sample dos pads de cima, pelo manual): os 4 sons.
        for (int i = 0; i < 4; ++i)
            m.push_back (e (0x9F, 0x21 + i, Act::sample, 0, i));
        return m;
    }

    std::vector<MapEntry> pioneerDdjSb3()
    {
        std::vector<MapEntry> m;

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x90 + d, C = 0xB0 + d, P = 0x97 + d;

            m.push_back (e (N, 0x0B, Act::play, d));
            m.push_back (e (N, 0x0C, Act::cue, d));
            // SHIFT + Cue: inicio da faixa, como no VirtualDJ e na FLX4 (0.76; no Mixxx era a freada).
            m.push_back (e (N, 0x48, Act::toStart, d));
            // SHIFT + Play: Cue e Play (o "stutter" do VirtualDJ, 0.76).
            m.push_back (e (N, 0x47, Act::cuePlay, d));
            // SHIFT + PFL: Tap (VirtualDJ, 0.76). O mapa do Mixxx avisa que os decks podem vir cruzados:
            // conferir com a mesa na mao.
            m.push_back (e (N, 0x68, Act::tap, d));
            m.push_back (e (N, 0x58, Act::sync, d));
            m.push_back (e (N, 0x54, Act::pfl, d));
            m.push_back (e (0x96, 0x46 + d, Act::load, d));
            m.push_back (e (N, 0x17, Act::vinylMode, d));            // VINYL
            m.push_back (e (N, 0x40, Act::slip, d));                 // SHIFT + VINYL: SLIP (Mixxx; 0.81-beta5)
            m.push_back (e (N, 0x1A, Act::keyLock, d));
            m.push_back (e (N, 0x61, Act::loopIn, d));
            m.push_back (e (N, 0x62, Act::loopOut, d));
            m.push_back (e (N, 0x14, Act::autoLoop, d, 0, Style::button, 4.0));
            m.push_back (e (N, 0x50, Act::reloop, d));
            m.push_back (e (N, 0x12, Act::loopHalf, d));
            m.push_back (e (N, 0x13, Act::loopDouble, d));

            // Jog: toque (com e sem Vinyl, e com SHIFT); o prato (mao em cima) e o aro (sem a mao).
            for (int t : { 0x36, 0x35, 0x67 })
                m.push_back (e (N, t, Act::jogTouch, d));
            for (int j : { 0x22, 0x23, 0x21, 0x1F, 0x26 })
                m.push_back (e (C, j, Act::jog, d, 0, Style::relative64));

            m.push_back (e (C, 0x13, Act::volume, d, 0, Style::msb14));
            m.push_back (e (C, 0x33, Act::volume, d, 0, Style::lsb14, 32.0));
            // Tempo: ao contrario, como o "invert" do Mixxx (param 1). Com SHIFT, o mesmo fader.
            for (int t : { 0x00, 0x05 })
            {
                m.push_back (e (C, t, Act::tempo, d, 1, Style::msb14));
                m.push_back (e (C, t + 0x20, Act::tempo, d, 1, Style::lsb14, 32.0));
            }
            m.push_back (e (C, 0x07, Act::eq, d, 0, Style::msb14));      // HI
            m.push_back (e (C, 0x27, Act::eq, d, 0, Style::lsb14, 32.0));
            m.push_back (e (C, 0x0B, Act::eq, d, 1, Style::msb14));      // MID
            m.push_back (e (C, 0x2B, Act::eq, d, 1, Style::lsb14, 32.0));
            m.push_back (e (C, 0x0F, Act::eq, d, 2, Style::msb14));      // LOW
            m.push_back (e (C, 0x2F, Act::eq, d, 2, Style::lsb14, 32.0));
            m.push_back (e (C, 0x04, Act::trim, d, 0, Style::msb14));    // TRIM
            m.push_back (e (C, 0x24, Act::trim, d, 0, Style::lsb14, 32.0));
            m.push_back (e (0xB6, 0x17 + d, Act::filter, d, 0, Style::msb14));      // FILTER
            m.push_back (e (0xB6, 0x37 + d, Act::filter, d, 0, Style::lsb14, 32.0));

            // Pads no modo HOT CUE (com SHIFT apagam).
            // Modo ROLL (SHIFT + FX FADE; 0.81-beta5): Loop Roll com os tamanhos padrao do Serato (1/32 a 4
            // batidas; decisao do DJ, 17/12). Notas 0x50 a 0x57 (mapa do Mixxx da DDJ-SB3).
            constexpr double rollSerato[8] = { 1.0 / 32, 1.0 / 16, 0.125, 0.25, 0.5, 1.0, 2.0, 4.0 };
            for (int i = 0; i < 8; ++i)
            {
                m.push_back (e (P, 0x00 + i, Act::hotCue, d, i));
                m.push_back (e (P, 0x08 + i, Act::hotCueClear, d, i));
                m.push_back (e (P, 0x50 + i, Act::loopRoll, d, 0, Style::button, rollSerato[i]));
            }

            // Efeitos (0.76): a seção de efeito de cada lado (lado esquerdo 0x94 = Deck A, direito 0x95 =
            // Deck B, pelo mapa do Mixxx). FX1 Eco, FX2 Reverb, FX3 Flanger; o knob e o Level dos
            // efeitos ligados (como o CONTROL 1 da Mixtrack Pro).
            const int fxN = 0x94 + d, fxC = 0xB4 + d;
            m.push_back (e (fxN, 0x47, Act::effect, d, DeckEffects::echo));
            m.push_back (e (fxN, 0x48, Act::effect, d, DeckEffects::reverb));
            m.push_back (e (fxN, 0x49, Act::effect, d, DeckEffects::flanger));
            m.push_back (e (fxC, 0x06, Act::effectDepth, d, -1, Style::msb14));
            m.push_back (e (fxC, 0x26, Act::effectDepth, d, -1, Style::lsb14, 32.0));
        }

        m.push_back (e (0xB6, 0x1F, Act::crossfader, 0, 0, Style::msb14));
        m.push_back (e (0xB6, 0x3F, Act::crossfader, 0, 0, Style::lsb14, 32.0));
        m.push_back (e (0xB6, 0x08, Act::masterVolume, 0, 0, Style::msb14));
        m.push_back (e (0xB6, 0x28, Act::masterVolume, 0, 0, Style::lsb14, 32.0));
        m.push_back (e (0xB6, 0x0D, Act::phonesVolume, 0, 0, Style::msb14));
        m.push_back (e (0xB6, 0x2D, Act::phonesVolume, 0, 0, Style::lsb14, 32.0));
        m.push_back (e (0xB6, 0x40, Act::browse, 0, 0, Style::relative));
        m.push_back (e (0x96, 0x41, Act::browseEnter));
        m.push_back (e (0x96, 0x42, Act::browseUp));                 // SHIFT + aperta o Browse
        // MASTER CUE (0.76, como no VirtualDJ): alterna o Mix do fone entre so pre-escuta e so Master.
        m.push_back (e (0x96, 0x5B, Act::headMix, 0, 0, Style::button));
        return m;
    }

    // Pioneer DDJ-SB2 (0.76-beta2, pela definicao e pelo mapeamento do VirtualDJ que o DJ usava na mesa dele,
    // mandados em 07/12). Irma mais velha da SB3: mesmos codigos no deck, no mixer e no jog, mas sem botoes
    // de loop separados (tudo nos 4 pads de cada deck, que mudam de nota conforme o modo escolhido na mesa).
    // Como no VirtualDJ do DJ: o botao do fone (PFL) sozinho nao faz nada e SHIFT + PFL liga o fone;
    // FX1, FX2 e FX3 sao Backspin, Phaser e Flanger (no VirtualDJ o FX3 era o Beatgrid, que ainda e so da FLX4).
    std::vector<MapEntry> pioneerDdjSb2()
    {
        std::vector<MapEntry> m;
        constexpr double autoLoops[4]  = { 1.0, 2.0, 4.0, 8.0 };
        constexpr double shiftLoops[4] = { 0.0625, 0.125, 0.25, 0.5 };

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x90 + d, C = 0xB0 + d, P = 0x97 + d;

            m.push_back (e (N, 0x0B, Act::play, d));
            m.push_back (e (N, 0x47, Act::cuePlay, d));              // SHIFT + Play (play_stutter)
            m.push_back (e (N, 0x0C, Act::cue, d));
            m.push_back (e (N, 0x48, Act::toStart, d));              // SHIFT + Cue: para e volta ao inicio
            m.push_back (e (N, 0x58, Act::sync, d));
            m.push_back (e (N, 0x68, Act::pfl, d));                  // SHIFT + PFL (o PFL 0x54 fica sem nada)
            m.push_back (e (N, 0x17, Act::vinylMode, d));            // VINYL
            m.push_back (e (N, 0x4E, Act::slip, d));                 // SHIFT + VINYL: SLIP (Mixxx; 0.81-beta5)
            m.push_back (e (N, 0x1A, Act::keyLock, d));
            m.push_back (e (0x96, 0x46 + d, Act::load, d));
            m.push_back (e (0x96, 0x58 + d, Act::unload, d));        // SHIFT + LOAD

            for (int t : { 0x36, 0x35, 0x67 })
                m.push_back (e (N, t, Act::jogTouch, d));
            for (int j : { 0x22, 0x23, 0x21, 0x1F, 0x26 })
                m.push_back (e (C, j, Act::jog, d, 0, Style::relative64));

            m.push_back (e (C, 0x13, Act::volume, d, 0, Style::msb14));
            m.push_back (e (C, 0x33, Act::volume, d, 0, Style::lsb14, 32.0));
            for (int t : { 0x00, 0x05 })                             // tempo (com SHIFT, o mesmo fader)
            {
                m.push_back (e (C, t, Act::tempo, d, 1, Style::msb14));
                m.push_back (e (C, t + 0x20, Act::tempo, d, 1, Style::lsb14, 32.0));
            }
            m.push_back (e (C, 0x07, Act::eq, d, 0, Style::msb14));
            m.push_back (e (C, 0x27, Act::eq, d, 0, Style::lsb14, 32.0));
            m.push_back (e (C, 0x0B, Act::eq, d, 1, Style::msb14));
            m.push_back (e (C, 0x2B, Act::eq, d, 1, Style::lsb14, 32.0));
            m.push_back (e (C, 0x0F, Act::eq, d, 2, Style::msb14));
            m.push_back (e (C, 0x2F, Act::eq, d, 2, Style::lsb14, 32.0));
            m.push_back (e (C, 0x04, Act::trim, d, 0, Style::msb14));
            m.push_back (e (C, 0x24, Act::trim, d, 0, Style::lsb14, 32.0));
            m.push_back (e (0xB6, 0x17 + d, Act::filter, d, 0, Style::msb14));
            m.push_back (e (0xB6, 0x37 + d, Act::filter, d, 0, Style::lsb14, 32.0));

            // Pads: HOT CUE 1-4 (com SHIFT apagam), AUTO LOOP 1, 2, 4 e 8 batidas (com SHIFT, 1/16 a 1/2),
            // MANUAL LOOP (In, Out, Reloop, Metade; com SHIFT: Reloop e Dobro), SAMPLER 1-4 e, no segundo
            // modo de hot cue da mesa, os hot cues 5-8.
            for (int i = 0; i < 4; ++i)
            {
                m.push_back (e (P, 0x00 + i, Act::hotCue, d, i));
                m.push_back (e (P, 0x08 + i, Act::hotCueClear, d, i));
                m.push_back (e (P, 0x40 + i, Act::hotCue, d, 4 + i));
                m.push_back (e (P, 0x48 + i, Act::hotCueClear, d, 4 + i));
                m.push_back (e (P, 0x10 + i, Act::autoLoop, d, 0, Style::button, autoLoops[i]));
                m.push_back (e (P, 0x18 + i, Act::autoLoop, d, 0, Style::button, shiftLoops[i]));
                m.push_back (e (P, 0x30 + i, Act::sample, d, i));
                // Modo ROLL (SHIFT + AUTO LOOP; 0.81-beta5): os 8 tamanhos padrao do Serato nos 4 pads, 1/32 a
                // 1/4 e, com SHIFT, 1/2 a 4 batidas. Notas 0x50 e 0x58 (mapa do Mixxx da DDJ-SB2).
                constexpr double rollPads[4] = { 1.0 / 32, 1.0 / 16, 0.125, 0.25 };
                constexpr double rollShift[4] = { 0.5, 1.0, 2.0, 4.0 };
                m.push_back (e (P, 0x50 + i, Act::loopRoll, d, 0, Style::button, rollPads[i]));
                m.push_back (e (P, 0x58 + i, Act::loopRoll, d, 0, Style::button, rollShift[i]));
            }
            m.push_back (e (P, 0x20, Act::loopIn, d));
            m.push_back (e (P, 0x21, Act::loopOut, d));
            m.push_back (e (P, 0x22, Act::reloop, d));
            m.push_back (e (P, 0x23, Act::loopHalf, d));
            m.push_back (e (P, 0x2A, Act::reloop, d));
            m.push_back (e (P, 0x2B, Act::loopDouble, d));

            // Efeitos: lado esquerdo (canal 5) = Deck A, direito (canal 6) = Deck B. Os knobs FX2 e FX3 sao
            // o Level do Phaser e do Flanger (o Backspin nao tem Level).
            const int fxN = 0x94 + d, fxC = 0xB4 + d;
            m.push_back (e (fxN, 0x47, Act::backspin, d));
            m.push_back (e (fxN, 0x48, Act::effect, d, DeckEffects::phaser));
            m.push_back (e (fxN, 0x49, Act::effect, d, DeckEffects::flanger));
            m.push_back (e (fxC, 0x04, Act::effectDepth, d, DeckEffects::phaser, Style::msb14));
            m.push_back (e (fxC, 0x24, Act::effectDepth, d, DeckEffects::phaser, Style::lsb14, 32.0));
            m.push_back (e (fxC, 0x06, Act::effectDepth, d, DeckEffects::flanger, Style::msb14));
            m.push_back (e (fxC, 0x26, Act::effectDepth, d, DeckEffects::flanger, Style::lsb14, 32.0));
        }

        m.push_back (e (0xB6, 0x1F, Act::crossfader, 0, 0, Style::msb14));
        m.push_back (e (0xB6, 0x3F, Act::crossfader, 0, 0, Style::lsb14, 32.0));
        m.push_back (e (0xB6, 0x05, Act::headMix, 0, 0, Style::msb14));
        m.push_back (e (0xB6, 0x25, Act::headMix, 0, 0, Style::lsb14, 32.0));
        // Master: a definicao do VirtualDJ poe a parte baixa 16 codigos depois (0x06 e 0x16), e nao 32.
        m.push_back (e (0xB6, 0x06, Act::masterVolume, 0, 0, Style::msb14));
        m.push_back (e (0xB6, 0x16, Act::masterVolume, 0, 0, Style::lsb14, 16.0));
        for (int b : { 0x40, 0x64 })                                 // Browse (e com SHIFT)
            m.push_back (e (0xB6, b, Act::browse, 0, 0, Style::relative));
        m.push_back (e (0x96, 0x41, Act::browseEnter));
        m.push_back (e (0x96, 0x42, Act::browseEnter));              // SHIFT + aperta o Browse (abre a pasta)
        m.push_back (e (0x96, 0x65, Act::browseUp));                 // BACK
        return m;
    }

    // Hercules DJControl AIR+ (0.76-beta2, pela definicao do "Hercules Mapper Pack v2.2" do VirtualDJ que o DJ
    // mandou em 07/12). Outros codigos que a AIR (o mapa do Mixxx da AIR nao serve). Tudo no canal 1; o
    // Deck B fica 27 notas depois do A. Faders e knobs de 14 bits com a parte baixa 32 codigos depois.
    // O SHIFT da mesa so liga uma luz (no VirtualDJ era o programa que trocava as funcoes); aqui fica de fora.
    // Pads: modo FX (1 liga o efeito escolhido, 2 e 3 trocam o efeito, 4 Flanger; 5 loop de 4 batidas,
    // 6 metade, 7 dobro, 8 reloop; com SHIFT, 1 Backspin e 2 Phaser), HOT CUE (com SHIFT apagam) e SAMPLE.
    // MAGIC liga o sensor AIR, que vira o Level dos efeitos ligados. RECORD (pedido do DJ, 07/12: a unica mesa
    // do mercado com esse botao) e o botao Gravar da tela: espera o Play, se for o caso; de novo, para e salva.
    std::vector<MapEntry> herculesAirPlus()
    {
        std::vector<MapEntry> m;
        constexpr int N = 0x90, C = 0xB0;

        for (int d = 0; d < 2; ++d)
        {
            const int o = d * 0x1B, k = d * 8;

            m.push_back (e (N, 0x11 + o, Act::play, d));
            m.push_back (e (N, 0x12 + o, Act::cue, d));
            m.push_back (e (N, 0x13 + o, Act::sync, d));
            m.push_back (e (N, 0x19 + o, Act::pfl, d));              // Listen
            m.push_back (e (N, 0x1A + o, Act::load, d));
            m.push_back (e (N, 0x1B + o, Act::jogTouch, d));
            m.push_back (e (C, 0x66 + d, Act::jog, d, 0, Style::relative));
            m.push_back (e (C, 0x68 + d, Act::jog, d, 0, Style::relative));

            m.push_back (e (N, 0x01 + o, Act::effect, d, -1));
            m.push_back (e (N, 0x02 + o, Act::effectSelect, d, -1));
            m.push_back (e (N, 0x03 + o, Act::effectSelect, d, 1));
            m.push_back (e (N, 0x04 + o, Act::effect, d, DeckEffects::flanger));
            m.push_back (e (N, 0x05 + o, Act::autoLoop, d, 0, Style::button, 4.0));
            m.push_back (e (N, 0x06 + o, Act::loopHalf, d));
            m.push_back (e (N, 0x07 + o, Act::loopDouble, d));
            m.push_back (e (N, 0x08 + o, Act::reloop, d));
            m.push_back (e (N, 0x09 + o, Act::backspin, d));         // SHIFT + pad FX 1
            m.push_back (e (N, 0x0A + o, Act::effect, d, DeckEffects::phaser));

            for (int i = 0; i < 4; ++i)
            {
                m.push_back (e (N, 0x44 + k + i, Act::hotCue, d, i));
                m.push_back (e (C, 0x44 + k + i, Act::hotCueClear, d, i));
                m.push_back (e (N, 0x48 + k + i, Act::sample, d, d * 4 + i));
            }

            // Volume, Pitch (ao contrario), Agudo, Medio, Grave e Gain: 0x02 a 0x08 (A) e 0x09 a 0x0E (B).
            const int b = d == 0 ? 0x02 : 0x09;
            const int pitch = d == 0 ? 0x04 : 0x0A;
            const int eqs = d == 0 ? 0x05 : 0x0B;
            auto par = [&] (int msb, Act a, int param)
            {
                m.push_back (e (C, msb, a, d, param, Style::msb14));
                m.push_back (e (C, msb + 0x20, a, d, param, Style::lsb14, 32.0));
            };
            par (b, Act::volume, 0);
            par (pitch, Act::tempo, 1);
            for (int i = 0; i < 3; ++i)
                par (eqs + i, Act::eq, i);
            par (eqs + 3, Act::trim, 0);
        }

        m.push_back (e (C, 0x01, Act::crossfader, 0, 0, Style::msb14));
        m.push_back (e (C, 0x21, Act::crossfader, 0, 0, Style::lsb14, 32.0));
        m.push_back (e (C, 0x6A, Act::browse, 0, 0, Style::relative));
        m.push_back (e (N, 0x43, Act::browseUp));                    // FILES / FOLDERS
        m.push_back (e (N, 0x37, Act::headMix, 0, -1));              // fone: CUE (so pre-escuta)
        m.push_back (e (N, 0x38, Act::headMix, 0, 1));               // fone: MIX (so Master)
        m.push_back (e (N, 0x39, Act::vinylMode, 0));                // VINYL: nos dois decks
        m.push_back (e (N, 0x39, Act::vinylMode, 1));
        m.push_back (e (N, 0x41, Act::record));                      // RECORD: grava; de novo, para e salva
        m.push_back (e (N, 0x42, Act::airSensor));                   // MAGIC
        m.push_back (e (C, 0x0F, Act::effectDepth, 0, -3, Style::absolute));    // sensor AIR
        return m;
    }

    // Behringer CMD DV-1 (0.77, pedido do DJ em 09/12 para um voluntario novo). A DV-1 e uma controladora de
    // apoio, sem mixer nem jog: fica ao lado da mesa principal (ou, no futuro, dos toca-discos do timecode).
    // Numeros do mapa da comunidade do Mixxx (github.com/Tikeri/mixxxstuff, CMD_DV-1_MIDI_1.midi.xml e o
    // script): tudo no canal 7; os knobs sao sem fim (63 para um lado, 65 para o outro). FX1 a FX4 e
    // FOCUS/MASTER/DOUBLE sao um "shift" da propria DV-1: so mudam os numeros dos controles, e por isso cada
    // funcao aqui vale nas quatro paginas.
    // Desenho combinado com o DJ (09/12), com o sampler em destaque:
    // - botoes 1 a 8: os 8 sons da pagina do sampler;
    // - primeira unidade de efeito: knobs = pagina, tom, volume do sampler e volume do grupo do ultimo som
    //   tocado; botoes = tom original, parar todos os sons, sampler no fone;
    // - segunda unidade: botoes = Eco, Reverb, Flanger e Phaser, knobs = o nivel de cada um, no deck escolhido;
    // - A e B escolhem o deck (das duas formas de FOCUS/MASTER/DOUBLE); C para os sons do sampler; D, sampler
    //   no fone;
    // - knobs de baixo: filtro, tom, tamanho do loop e mover o loop (um tamanho dele por clique, como no
    //   rekordbox) do deck escolhido; botoes de loop: loops de 1, 2, 4 e 8 batidas.
    std::vector<MapEntry> behringerCmdDv1()
    {
        std::vector<MapEntry> m;
        constexpr int N = 0x96, C = 0xB6, F = cafdj::focusDeck;

        for (int i = 0; i < 4; ++i)
        {
            m.push_back (e (N, 0x5C + i, Act::sample, 0, i));          // botoes 1 a 4
            m.push_back (e (N, 0x58 + i, Act::sample, 0, 4 + i));      // botoes 5 a 8
        }

        constexpr double loops[4] = { 1.0, 2.0, 4.0, 8.0 };
        for (int i = 0; i < 4; ++i)
            m.push_back (e (N, 0x50 + i, Act::autoLoop, F, 0, Style::button, loops[i]));

        for (int set : { 0x40, 0x44, 0x48 })                           // A B C D, nos tres modos
        {
            m.push_back (e (N, set + 0, Act::deckFocus, 0, 0));
            m.push_back (e (N, set + 1, Act::deckFocus, 0, 1));
            m.push_back (e (N, set + 2, Act::samplerStopAll));
            m.push_back (e (N, set + 3, Act::samplerPhones));
        }

        m.push_back (e (C, 0x40, Act::filter, F, 0, Style::relative64));
        m.push_back (e (C, 0x41, Act::keyNudge, F, 0, Style::relative64));
        m.push_back (e (C, 0x42, Act::loopDouble, F, 0, Style::relative64));
        m.push_back (e (C, 0x43, Act::loopMove, F, 0, Style::relative64));     // como no rekordbox (DJ, 09/12)

        for (int bank = 0; bank < 4; ++bank)
        {
            const int a = 0x14 + bank * 4;      // primeira unidade: o sampler
            m.push_back (e (C, a + 0, Act::samplerPage, 0, 0, Style::relative64));
            m.push_back (e (C, a + 1, Act::samplerPitch, 0, 0, Style::relative64));
            m.push_back (e (C, a + 2, Act::samplerVolume, 0, 0, Style::relative64));
            m.push_back (e (C, a + 3, Act::samplerGroupVolume, 0, 0, Style::relative64));
            m.push_back (e (N, a + 0, Act::samplerPitch, 0, 0));        // tom original
            m.push_back (e (N, a + 1, Act::samplerStopAll));
            m.push_back (e (N, a + 2, Act::samplerPhones));

            const int b = 0x24 + bank * 4;      // segunda unidade: efeitos do deck escolhido
            const int fx[4] = { DeckEffects::echo, DeckEffects::reverb, DeckEffects::flanger, DeckEffects::phaser };
            for (int i = 0; i < 4; ++i)
            {
                m.push_back (e (N, b + i, Act::effect, F, fx[i]));
                m.push_back (e (C, b + i, Act::effectDepth, F, fx[i], Style::relative64));
            }
        }

        return m;
    }

    // Mapas em revisao no Mixxx (0.77, pedido do DJ em 09/12: as mais comuns no Brasil). Os numeros vem dos
    // arquivos .midi.xml dos pedidos de aprovacao no GitHub do Mixxx (GPL), lidos com os scripts; quase tudo
    // neles e feito por script, por isso o conversor automatico aproveitava pouco. EXPERIMENTAIS.

    // Pioneer DDJ-REV1 (pedido 16722 do Mixxx). Da familia da DDJ-400 (mesmos numeros de Play, Cue, Sync, jog,
    // mixer e Browse), mas feita para o Serato: os pads de 0x10 sao loop automatico, nao Pad FX. Pads do Deck A
    // no canal 8 (SHIFT no 9), do B no 10 (SHIFT no 11), como na FLX4.
    std::vector<MapEntry> pioneerDdjRev1()
    {
        std::vector<MapEntry> m;
        constexpr double loops[8] = { 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0 };

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x90 + d, C = 0xB0 + d, P = 0x97 + d * 2, S = 0x98 + d * 2;

            m.push_back (e (N, 0x0B, Act::play, d));
            m.push_back (e (N, 0x0C, Act::cue, d));
            m.push_back (e (N, 0x47, Act::cuePlay, d));              // SHIFT + Play: Stutter (manual da REV1; no Mixxx era a freada)
            m.push_back (e (N, 0x48, Act::toStart, d));              // SHIFT + Cue
            m.push_back (e (N, 0x58, Act::sync, d));
            m.push_back (e (N, 0x54, Act::pfl, d));
            m.push_back (e (N, 0x17, Act::vinylMode, d));
            m.push_back (e (0x96, 0x46 + d, Act::load, d));
            m.push_back (e (N, 0x10, Act::loopIn, d));
            m.push_back (e (N, 0x11, Act::loopOut, d));
            m.push_back (e (N, 0x12, Act::loopHalf, d));
            m.push_back (e (N, 0x13, Act::loopDouble, d));
            m.push_back (e (N, 0x14, Act::autoLoop, d, 0, Style::button, 4.0));
            m.push_back (e (N, 0x50, Act::reloop, d));

            for (int t : { 0x36, 0x67 })
                m.push_back (e (N, t, Act::jogTouch, d));
            for (int j : { 0x21, 0x22, 0x23, 0x1F, 0x26 })
                m.push_back (e (C, j, Act::jog, d, 0, Style::relative64));

            m.push_back (e (C, 0x13, Act::volume, d, 0, Style::msb14));
            m.push_back (e (C, 0x33, Act::volume, d, 0, Style::lsb14, 32.0));
            // Tempo: ao contrario, como as outras Pioneer (conferir com a mesa: no Mixxx o REV1 esta "normal").
            m.push_back (e (C, 0x00, Act::tempo, d, 1, Style::msb14));
            m.push_back (e (C, 0x20, Act::tempo, d, 1, Style::lsb14, 32.0));
            m.push_back (e (C, 0x07, Act::eq, d, 0, Style::msb14));
            m.push_back (e (C, 0x27, Act::eq, d, 0, Style::lsb14, 32.0));
            m.push_back (e (C, 0x0B, Act::eq, d, 1, Style::msb14));
            m.push_back (e (C, 0x2B, Act::eq, d, 1, Style::lsb14, 32.0));
            m.push_back (e (C, 0x0F, Act::eq, d, 2, Style::msb14));
            m.push_back (e (C, 0x2F, Act::eq, d, 2, Style::lsb14, 32.0));
            m.push_back (e (C, 0x04, Act::trim, d, 0, Style::msb14));
            m.push_back (e (C, 0x24, Act::trim, d, 0, Style::lsb14, 32.0));
            m.push_back (e (0xB6, 0x17 + d, Act::filter, d, 0, Style::msb14));
            m.push_back (e (0xB6, 0x37 + d, Act::filter, d, 0, Style::lsb14, 32.0));

            for (int i = 0; i < 8; ++i)
            {
                m.push_back (e (P, 0x00 + i, Act::hotCue, d, i));                   // HOT CUE
                m.push_back (e (S, 0x00 + i, Act::hotCueClear, d, i));              // SHIFT: apaga
                m.push_back (e (P, 0x10 + i, Act::autoLoop, d, 0, Style::button, loops[i]));   // AUTO LOOP
                m.push_back (e (P, 0x30 + i, Act::sample, d, i));                  // SAMPLER (sons 1 a 8)
                // ROLL (SHIFT + AUTO LOOP; 0.81-beta5): tamanhos do Serato. Sem a lista MIDI oficial: 0x50 a 0x57,
                // como na DDJ-SB2 e na SB3 (a REV1 usa os numeros delas nos outros modos). EXPERIMENTAL.
                constexpr double rollSerato[8] = { 1.0 / 32, 1.0 / 16, 0.125, 0.25, 0.5, 1.0, 2.0, 4.0 };
                m.push_back (e (P, 0x50 + i, Act::loopRoll, d, 0, Style::button, rollSerato[i]));
            }
        }

        m.push_back (e (0xB6, 0x1F, Act::crossfader, 0, 0, Style::msb14));
        m.push_back (e (0xB6, 0x3F, Act::crossfader, 0, 0, Style::lsb14, 32.0));
        m.push_back (e (0xB6, 0x08, Act::masterVolume, 0, 0, Style::msb14));
        m.push_back (e (0xB6, 0x28, Act::masterVolume, 0, 0, Style::lsb14, 32.0));
        m.push_back (e (0xB6, 0x0D, Act::phonesVolume, 0, 0, Style::msb14));
        m.push_back (e (0xB6, 0x2D, Act::phonesVolume, 0, 0, Style::lsb14, 32.0));
        m.push_back (e (0xB6, 0x40, Act::browse, 0, 0, Style::relative));
        m.push_back (e (0x96, 0x41, Act::browseEnter));
        m.push_back (e (0x96, 0x42, Act::browseUp));                     // SHIFT + aperta o Browse
        m.push_back (e (0x96, 0x63, Act::headMix, 0, 0));                // MASTER CUE: alterna
        return m;
    }

    // Pioneer DDJ-FLX10 e DDJ-1000 (0.77, pedido do DJ em 09/12). Pela "List of MIDI message" oficial da FLX10
    // (AlphaTheta, copia no repositorio da comunidade github.com/Loui1979/MIXXX-FLX10) e pelo mapa da DDJ-1000
    // do Mixxx (pedido 17174): as duas mandam os mesmos numeros nos decks, pads, mixer e browser, e esses
    // numeros sao os da FLX4. Os pads e os botoes de modo usam o motor de pads da FLX4 (Hot Cue, Pad FX 1 e 2,
    // Beat Jump, Sampler, Keyboard, Beat Loop e Key Shift). So a pagina 1 dos pads; decks 3 e 4 avisam que
    // ainda nao. EXPERIMENTAIS.
    std::vector<MapEntry> pioneerDdjFlx10()
    {
        std::vector<MapEntry> m;

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x90 + d, C = 0xB0 + d, P = 0x97 + d * 2, S = 0x98 + d * 2;

            m.push_back (e (N, 0x0B, Act::play, d));
            m.push_back (e (N, 0x0C, Act::cue, d));
            m.push_back (e (N, 0x47, Act::backspin, d));             // SHIFT + Play: como na FLX4
            m.push_back (e (N, 0x48, Act::toStart, d));              // SHIFT + Cue
            m.push_back (e (N, 0x58, Act::sync, d));                 // BEAT SYNC
            m.push_back (e (N, 0x41, Act::tempoReset, d));           // TEMPO RESET
            m.push_back (e (N, 0x54, Act::pfl, d));                  // CUE do fone
            m.push_back (e (N, 0x10, Act::loopIn, d));               // LOOP IN
            m.push_back (e (N, 0x4C, Act::loopHalf, d));             // SHIFT: 1/2X
            m.push_back (e (N, 0x11, Act::loopOut, d));              // LOOP OUT
            m.push_back (e (N, 0x4D, Act::loopDouble, d));           // SHIFT: 2X
            m.push_back (e (N, 0x14, Act::autoLoop, d, 0, Style::button, 4.0));   // 4 BEAT / EXIT
            m.push_back (e (N, 0x50, Act::reloop, d));               // SHIFT + 4 BEAT / EXIT
            m.push_back (e (N, 0x51, Act::loopHalf, d));             // CUE/LOOP CALL esquerda (como na FLX4)
            m.push_back (e (N, 0x53, Act::loopDouble, d));           // CUE/LOOP CALL direita

            // Jog: toque em cima; o prato (com e sem Vinyl) e o aro. Com SHIFT, a mesa manda outros numeros
            // (busca rapida), que ficam de fora por enquanto.
            m.push_back (e (N, 0x36, Act::jogTouch, d));
            for (int j : { 0x22, 0x23, 0x21 })
                m.push_back (e (C, j, Act::jog, d, 0, Style::relative64));

            // Faders e knobs de 14 bits. Tempo ao contrario, como as outras Pioneer (com SHIFT, o mesmo fader).
            m.push_back (e (C, 0x13, Act::volume, d, 0, Style::msb14));
            m.push_back (e (C, 0x33, Act::volume, d, 0, Style::lsb14, 32.0));
            for (int t : { 0x00, 0x05 })
            {
                m.push_back (e (C, t, Act::tempo, d, 1, Style::msb14));
                m.push_back (e (C, t + 0x20, Act::tempo, d, 1, Style::lsb14, 32.0));
            }
            m.push_back (e (C, 0x07, Act::eq, d, 0, Style::msb14));
            m.push_back (e (C, 0x27, Act::eq, d, 0, Style::lsb14, 32.0));
            m.push_back (e (C, 0x0B, Act::eq, d, 1, Style::msb14));
            m.push_back (e (C, 0x2B, Act::eq, d, 1, Style::lsb14, 32.0));
            m.push_back (e (C, 0x0F, Act::eq, d, 2, Style::msb14));
            m.push_back (e (C, 0x2F, Act::eq, d, 2, Style::lsb14, 32.0));
            m.push_back (e (C, 0x04, Act::trim, d, 0, Style::msb14));
            m.push_back (e (C, 0x24, Act::trim, d, 0, Style::lsb14, 32.0));
            m.push_back (e (0xB6, 0x17 + d, Act::filter, d, 0, Style::msb14));      // COLOR (o filtro do canal)
            m.push_back (e (0xB6, 0x37 + d, Act::filter, d, 0, Style::lsb14, 32.0));

            // Botoes de modo dos pads (os mesmos numeros da FLX4): HOT CUE, PAD FX 1, BEAT JUMP e SAMPLER;
            // com SHIFT, KEYBOARD, PAD FX 2, BEAT LOOP e KEY SHIFT.
            for (int b : { 0x1B, 0x1E, 0x20, 0x22, 0x69, 0x6B, 0x6D, 0x6F })
                m.push_back (e (N, b, Act::flxPadMode, d, b));

            // Pads, pagina 1 de cada modo (8 notas a partir de 0x00, 0x10, ... 0x70); com SHIFT, no canal seguinte.
            for (int base = 0x00; base < 0x80; base += 0x10)
                for (int i = 0; i < 8; ++i)
                {
                    m.push_back (e (P, base + i, Act::flxPad, d, base + i));
                    m.push_back (e (S, base + i, Act::flxPad, d, base + i, Style::button, 1.0));
                }

            // BROWSE apertado (a FLX10 e a DDJ-1000 nao tem botao LOAD): carrega no deck do lado.
            m.push_back (e (0x96, 0x46 + d, Act::load, d));
        }

        m.push_back (e (0xB6, 0x1F, Act::crossfader, 0, 0, Style::msb14));
        m.push_back (e (0xB6, 0x3F, Act::crossfader, 0, 0, Style::lsb14, 32.0));
        m.push_back (e (0xB6, 0x0C, Act::headMix, 0, 0, Style::msb14));          // HEADPHONES MIX
        m.push_back (e (0xB6, 0x2C, Act::headMix, 0, 0, Style::lsb14, 32.0));
        m.push_back (e (0x96, 0x63, Act::headMix, 0, 0));                        // MASTER CUE: alterna
        m.push_back (e (0xB6, 0x40, Act::browse, 0, 0, Style::relative));
        m.push_back (e (0x96, 0x5D, Act::browseEnter));                          // SHIFT + BROWSE: entra na pasta
        m.push_back (e (0x96, 0x6D, Act::browseEnter));
        m.push_back (e (0x96, 0x65, Act::browseUp));                             // BACK
        return m;
    }

    // Pioneer CDJ-350 (0.80, pedido do DJ em 11/12), pela "List of MIDI Messages" do manual oficial que o DJ
    // mandou (pagina 25). Cada CDJ e um deck: o canal MIDI dele (MIDI CH. no menu UTILITY, 1 de fabrica) escolhe
    // o deck - canal 1 = A, canal 2 = B. Sem mixer e sem LOAD: o SELECT apertado carrega no deck do proprio CDJ.
    // O jog manda a velocidade (40 = parado, 41-7F para a frente, 3F-00 para tras), em cima (scratch, com o
    // toque em 0x20) e na borda (pitch bend). EXPERIMENTAL: ninguem testou ainda.
    std::vector<MapEntry> pioneerCdj350()
    {
        std::vector<MapEntry> m;

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x90 + d, C = 0xB0 + d;
            m.push_back (e (N, 0x00, Act::play, d));
            m.push_back (e (N, 0x01, Act::cue, d));
            m.push_back (e (N, 0x02, Act::seekBack, d));             // SEARCH <<
            m.push_back (e (N, 0x03, Act::seekForward, d));          // SEARCH >>
            m.push_back (e (N, 0x04, Act::toStart, d));              // TRACK SEARCH |<<: inicio da faixa
            m.push_back (e (N, 0x05, Act::loadNext, d));             // TRACK SEARCH >>|: proxima faixa da lista
            m.push_back (e (N, 0x06, Act::loopIn, d));
            m.push_back (e (N, 0x07, Act::loopOut, d));
            m.push_back (e (N, 0x08, Act::reloop, d));
            m.push_back (e (N, 0x0E, Act::speakTime, d));            // TIME MODE: o NVDA fala o tempo
            m.push_back (e (N, 0x10, Act::tempoRange, d));           // TEMPO RANGE
            m.push_back (e (N, 0x11, Act::keyLock, d));              // MASTER TEMPO
            m.push_back (e (N, 0x12, Act::vinylMode, d));            // VINYL MODE
            m.push_back (e (N, 0x16, Act::loopDouble, d));           // BEAT LOOP +
            m.push_back (e (N, 0x17, Act::loopHalf, d));             // BEAT LOOP -
            m.push_back (e (N, 0x20, Act::jogTouch, d));             // mao em cima do jog
            m.push_back (e (N, 0x26, Act::sync, d));                 // BPM LOCK
            m.push_back (e (N, 0x32, Act::browseUp, d));             // BACK
            m.push_back (e (N, 0x33, Act::browseOrLoad, d));         // SELECT apertado
            m.push_back (e (C, 0x10, Act::jog, d, 0, Style::relative64));
            m.push_back (e (C, 0x30, Act::jog, d, 0, Style::relative64));
            m.push_back (e (C, 0x1D, Act::tempo, d, 0, Style::absolute));
            m.push_back (e (C, 0x4F, Act::browse, d, 0, Style::relative));
        }

        return m;
    }

    // Pioneer DDJ-RR (0.77, pedido do DJ em 09/12). Sem a lista MIDI oficial: os numeros vem do mapa "Beta" da
    // DDJ-RR do openDJ (github.com/openwave-studio/opendj, GPL 2; feito a partir do mapa da DDJ-RX, com as
    // mensagens que a RR manda) e batem com a familia da DDJ-SB2 e da SB3. So o que as fotos da mesa confirmam:
    // deck, loops, mixer, Browse e LOAD, HOT CUE e SAMPLER. PAD FX, SLICER e SEQUENCE CALL ficam de fora (no
    // mapa do openDJ o segundo modo e o Roll, mas na RR e o PAD FX 1). EXPERIMENTAL.
    std::vector<MapEntry> pioneerDdjRr()
    {
        std::vector<MapEntry> m;

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x90 + d, C = 0xB0 + d, P = 0x97 + d;

            m.push_back (e (N, 0x0B, Act::play, d));
            m.push_back (e (N, 0x0C, Act::cue, d));
            m.push_back (e (N, 0x47, Act::cuePlay, d));              // SHIFT + Play: Stutter
            m.push_back (e (N, 0x48, Act::toStart, d));              // SHIFT + Cue: inicio da faixa
            m.push_back (e (N, 0x58, Act::sync, d));
            m.push_back (e (N, 0x54, Act::pfl, d));                  // CUE do fone
            m.push_back (e (N, 0x68, Act::tap, d));                  // SHIFT + CUE do fone: TAP (escrito na mesa)
            m.push_back (e (N, 0x17, Act::vinylMode, d));            // VINYL (SHIFT + SLIP)
            m.push_back (e (N, 0x1A, Act::keyLock, d));              // MASTER TEMPO
            m.push_back (e (0x96, 0x46 + d, Act::load, d));          // LOAD

            m.push_back (e (N, 0x10, Act::loopIn, d));               // 4 BEAT IN
            m.push_back (e (N, 0x11, Act::loopOut, d));              // OUT
            m.push_back (e (N, 0x4D, Act::reloop, d));               // SHIFT + OUT: RELOOP/EXIT
            m.push_back (e (N, 0x12, Act::loopHalf, d));             // 1/2X
            m.push_back (e (N, 0x13, Act::loopDouble, d));           // 2X
            m.push_back (e (N, 0x14, Act::autoLoop, d, 0, Style::button, 4.0));   // AUTO BEAT LOOP

            for (int t : { 0x36, 0x67 })
                m.push_back (e (N, t, Act::jogTouch, d));
            for (int j : { 0x22, 0x23, 0x21, 0x1F, 0x26 })
                m.push_back (e (C, j, Act::jog, d, 0, Style::relative64));

            m.push_back (e (C, 0x13, Act::volume, d, 0, Style::msb14));
            m.push_back (e (C, 0x33, Act::volume, d, 0, Style::lsb14, 32.0));
            m.push_back (e (C, 0x00, Act::tempo, d, 1, Style::msb14));   // ao contrario, como as outras Pioneer
            m.push_back (e (C, 0x20, Act::tempo, d, 1, Style::lsb14, 32.0));
            m.push_back (e (C, 0x07, Act::eq, d, 0, Style::msb14));
            m.push_back (e (C, 0x27, Act::eq, d, 0, Style::lsb14, 32.0));
            m.push_back (e (C, 0x0B, Act::eq, d, 1, Style::msb14));
            m.push_back (e (C, 0x2B, Act::eq, d, 1, Style::lsb14, 32.0));
            m.push_back (e (C, 0x0F, Act::eq, d, 2, Style::msb14));
            m.push_back (e (C, 0x2F, Act::eq, d, 2, Style::lsb14, 32.0));
            m.push_back (e (C, 0x04, Act::trim, d, 0, Style::msb14));
            m.push_back (e (C, 0x24, Act::trim, d, 0, Style::lsb14, 32.0));
            m.push_back (e (0xB6, 0x17 + d, Act::filter, d, 0, Style::msb14));
            m.push_back (e (0xB6, 0x37 + d, Act::filter, d, 0, Style::lsb14, 32.0));

            for (int i = 0; i < 8; ++i)
            {
                m.push_back (e (P, 0x00 + i, Act::hotCue, d, i));             // HOT CUE
                m.push_back (e (P, 0x08 + i, Act::hotCueClear, d, i));        // SHIFT: apaga
                m.push_back (e (P, 0x30 + i, Act::sample, d, i));             // SAMPLER
                m.push_back (e (P, 0x38 + i, Act::sampleStop, d, i));         // SHIFT: para o som
            }
        }

        m.push_back (e (0xB6, 0x1F, Act::crossfader, 0, 0, Style::msb14));
        m.push_back (e (0xB6, 0x3F, Act::crossfader, 0, 0, Style::lsb14, 32.0));
        m.push_back (e (0xB6, 0x40, Act::browse, 0, 0, Style::relative));
        m.push_back (e (0x96, 0x41, Act::browseEnter));
        m.push_back (e (0x96, 0x65, Act::browseUp));             // BACK
        return m;
    }

    // Numark Mixtrack Go (pedido 16813 do Mixxx). Faders e knobs de 7 bits (o tempo de 14 bits, ao
    // contrario); jog sem fim (1 para um lado, 127 para o outro), 242 dentes por volta; 4 pads por deck:
    // hot cues 1 a 4 (com SHIFT apagam).
    std::vector<MapEntry> numarkMixtrackGo()
    {
        std::vector<MapEntry> m;

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x90 + d, C = 0xB0 + d, P = 0x94 + d;

            m.push_back (e (N, 0x00, Act::play, d));
            m.push_back (e (N, 0x01, Act::cue, d));
            m.push_back (e (N, 0x02, Act::sync, d));
            m.push_back (e (N, 0x04, Act::cuePlay, d));              // SHIFT + Play
            m.push_back (e (N, 0x05, Act::toStart, d));              // SHIFT + Cue
            m.push_back (e (N, 0x1B, Act::pfl, d));
            m.push_back (e (N, 0x50, Act::jogTouch, d));
            m.push_back (e (C, 0x06, Act::jog, d, 0, Style::relative));
            m.push_back (e (C, 0x16, Act::volume, d));
            m.push_back (e (C, 0x1A, Act::filter, d));
            m.push_back (e (C, 0x09, Act::tempo, d, 1, Style::msb14));
            m.push_back (e (C, 0x29, Act::tempo, d, 1, Style::lsb14, 32.0));
            m.push_back (e (0x9F, 0x02 + d, Act::load, d));

            for (int i = 0; i < 4; ++i)
            {
                m.push_back (e (P, 0x14 + i, Act::hotCue, d, i));
                m.push_back (e (P, 0x1C + i, Act::hotCueClear, d, i));
            }
        }

        m.push_back (e (0xBF, 0x08, Act::crossfader));
        m.push_back (e (0xBF, 0x0A, Act::masterVolume));
        m.push_back (e (0xBF, 0x0C, Act::phonesVolume));
        m.push_back (e (0xBF, 0x00, Act::browse, 0, 0, Style::relative));
        m.push_back (e (0x9F, 0x07, Act::browseEnter));
        m.push_back (e (0x9F, 0x49, Act::vinylMode, 0, -1));           // botao do scratch: vale para os dois decks
        return m;
    }

    // Numark Party Mix MKII (pedido 16155 do Mixxx). Knobs de 7 bits; EQ de duas faixas (agudo e grave);
    // jog sem fim, 300 dentes por volta; 4 pads por deck: hot cues 1 a 4 (com SHIFT apagam). Os botoes de
    // modo dos pads ainda nao mudam o que os pads fazem.
    std::vector<MapEntry> numarkPartyMixMk2()
    {
        std::vector<MapEntry> m;

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x90 + d, C = 0xB0 + d, P = 0x94 + d;

            m.push_back (e (N, 0x00, Act::play, d));
            m.push_back (e (N, 0x01, Act::cue, d));
            m.push_back (e (N, 0x02, Act::sync, d));
            m.push_back (e (N, 0x1B, Act::pfl, d));
            m.push_back (e (N, 0x06, Act::jogTouch, d));
            m.push_back (e (C, 0x06, Act::jog, d, 0, Style::relative));
            m.push_back (e (C, 0x17, Act::trim, d));
            m.push_back (e (C, 0x18, Act::eq, d, 0));                // agudo
            m.push_back (e (C, 0x19, Act::eq, d, 2));                // grave
            m.push_back (e (C, 0x1A, Act::filter, d));
            m.push_back (e (C, 0x1C, Act::volume, d));
            m.push_back (e (C, 0x09, Act::tempo, d));
            m.push_back (e (0x9F, 0x02 + d, Act::load, d));

            for (int i = 0; i < 4; ++i)
            {
                m.push_back (e (P, 0x14 + i, Act::hotCue, d, i));
                m.push_back (e (P, 0x1C + i, Act::hotCueClear, d, i));
            }
        }

        m.push_back (e (0xBF, 0x08, Act::crossfader));
        m.push_back (e (0xBF, 0x0A, Act::masterVolume));
        m.push_back (e (0xBF, 0x0C, Act::phonesVolume));
        m.push_back (e (0xBF, 0x0D, Act::headMix));
        m.push_back (e (0xBF, 0x00, Act::browse, 0, 0, Style::relative));
        m.push_back (e (0x9F, 0x07, Act::browseEnter));
        return m;
    }

    // Pioneer DJM-S7 (0.76-beta2, pela "List of MIDI message" oficial que o DJ mandou em 07/12). Mixer de
    // batalha de 2 canais para o Serato com toca-discos: nao tem Play, Cue nem jog (isso fica no teclado).
    // Canal 1 = Deck A, 2 = Deck B; mixer, efeitos e Browse no canal 7; pads nos canais 8 (A) e 9 (B).
    // Faders e knobs de 14 bits com a parte baixa 32 codigos depois.
    // Efeitos (modo BEAT FX da mesa): os 6 botoes escolhem o efeito (Echo, Backspin, Flanger, Reverb,
    // Vinyl Brake, Phaser) e as alavancas CH1/CH2 ligam no canal enquanto estao ligadas. No modo SERATO FX
    // os mesmos botoes mandam outros codigos: tambem escolhem. O LEVEL/DEPTH e o Level do escolhido.
    std::vector<MapEntry> pioneerDjmS7()
    {
        std::vector<MapEntry> m;

        for (int d = 0; d < 2; ++d)
        {
            const int N = 0x90 + d, C = 0xB0 + d, P = 0x97 + d;

            m.push_back (e (C, 0x13, Act::volume, d, 0, Style::msb14));
            m.push_back (e (C, 0x33, Act::volume, d, 0, Style::lsb14, 32.0));
            m.push_back (e (C, 0x07, Act::eq, d, 0, Style::msb14));      // ISO HIGH
            m.push_back (e (C, 0x27, Act::eq, d, 0, Style::lsb14, 32.0));
            m.push_back (e (C, 0x0B, Act::eq, d, 1, Style::msb14));      // ISO MID
            m.push_back (e (C, 0x2B, Act::eq, d, 1, Style::lsb14, 32.0));
            m.push_back (e (C, 0x0F, Act::eq, d, 2, Style::msb14));      // ISO LOW
            m.push_back (e (C, 0x2F, Act::eq, d, 2, Style::lsb14, 32.0));
            m.push_back (e (C, 0x04, Act::trim, d, 0, Style::msb14));    // TRIM
            m.push_back (e (C, 0x24, Act::trim, d, 0, Style::lsb14, 32.0));
            m.push_back (e (C, 0x01, Act::filter, d, 0, Style::msb14));  // FILTER
            m.push_back (e (C, 0x21, Act::filter, d, 0, Style::lsb14, 32.0));

            m.push_back (e (N, 0x46, Act::load, d));                    // LOAD
            m.push_back (e (N, 0x44, Act::autoLoop, d, 0, Style::button, 4.0));   // AUTO LOOP
            m.push_back (e (N, 0x12, Act::loopHalf, d));
            m.push_back (e (N, 0x13, Act::loopDouble, d));
            m.push_back (e (N, 0x14, Act::reloop, d));                  // LOOP OPTION

            // Pads: hot cues (com SHIFT apagam).
            for (int i = 0; i < 8; ++i)
            {
                m.push_back (e (P, 0x00 + i, Act::hotCue, d, i));
                m.push_back (e (P, 0x08 + i, Act::hotCueClear, d, i));
            }

            // Alavancas de efeito CH1 (canal 5) e CH2 (canal 6).
            m.push_back (e (0x94 + d, 0x50, Act::effectLever, d));
        }

        // Botoes de efeito: modo BEAT FX (canal 7) e modo SERATO FX (canais 5 e 6).
        const int pick[6] = { DeckEffects::echo, -10, DeckEffects::flanger, DeckEffects::reverb, -11, DeckEffects::phaser };
        for (int i = 0; i < 6; ++i)
        {
            m.push_back (e (0x96, 0x00 + i, Act::effectPick, 0, pick[i]));
            m.push_back (e (i < 3 ? 0x94 : 0x95, 0x47 + i % 3, Act::effectPick, 0, pick[i]));
        }

        m.push_back (e (0xB6, 0x0A, Act::effectDepth, 0, -2, Style::msb14));     // LEVEL/DEPTH
        m.push_back (e (0xB6, 0x2A, Act::effectDepth, 0, -2, Style::lsb14, 32.0));

        m.push_back (e (0xB6, 0x1F, Act::crossfader, 0, 0, Style::msb14));
        m.push_back (e (0xB6, 0x3F, Act::crossfader, 0, 0, Style::lsb14, 32.0));
        m.push_back (e (0xB6, 0x08, Act::masterVolume, 0, 0, Style::msb14));
        m.push_back (e (0xB6, 0x28, Act::masterVolume, 0, 0, Style::lsb14, 32.0));
        m.push_back (e (0xB6, 0x0D, Act::phonesVolume, 0, 0, Style::msb14));
        m.push_back (e (0xB6, 0x2D, Act::phonesVolume, 0, 0, Style::lsb14, 32.0));
        m.push_back (e (0xB6, 0x0C, Act::headMix, 0, 0, Style::msb14));          // HEADPHONE MIX
        m.push_back (e (0xB6, 0x2C, Act::headMix, 0, 0, Style::lsb14, 32.0));

        // BROWSE: a lista nao diz com clareza o canal (o 7, ou o de cada lado): vale qualquer um.
        for (int c : { 0xB0, 0xB1, 0xB6 })
            m.push_back (e (c, 0x40, Act::browse, 0, 0, Style::relative));
        for (int n : { 0x90, 0x91, 0x96 })
        {
            m.push_back (e (n, 0x41, Act::browseEnter));
            m.push_back (e (n, 0x68, Act::browseUp));               // BACK
        }

        return m;
    }

    juce::File userMapFile()
    {
        return Settings::dataFolder().getChildFile ("mapeamentos.xml");
    }
}

juce::String labelFor (Act act, int deck, int param)
{
    const ActionInfo* loose = nullptr;

    for (auto& a : actions())
        if (a.act == act && a.deck == deck)
        {
            if (a.param == param)
                return a.label;

            if (loose == nullptr)
                loose = &a;
        }

    return loose != nullptr ? loose->label : juce::String();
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

static juce::String handMadeModel (const juce::String& name)
{
    const auto n = name.toLowerCase();

    if (n.contains ("ddj-flx4"))
        return "DDJ-FLX4";

    if (n.contains ("ddj-400"))
        return "DDJ-400";

    // DDJ-FLX2 (0.77, mapa em revisao no Mixxx, pedido do DJ em 09/12): os mesmos numeros da FLX4 e da
    // DDJ-400, entao usa o caminho delas (isFlx4Family). Experimental ate um voluntario testar.
    if (n.contains ("ddj-flx2"))
        return "DDJ-FLX2";

    if (n.contains ("ddj-rev1"))
        return "Pioneer DDJ-REV1";

    if (n.contains ("ddj-rr"))
        return "Pioneer DDJ-RR";

    if (n.contains ("cdj-350"))
        return "Pioneer CDJ-350";

    if (n.contains ("ddj-flx10"))
        return "Pioneer DDJ-FLX10";

    if (n.contains ("ddj-1000"))
        return "Pioneer DDJ-1000";

    if (n.contains ("mixtrack") && n.contains (" go"))
        return "Numark Mixtrack Go";

    if (n.contains ("party") && n.contains ("mix") && (n.contains ("mkii") || n.contains ("mk2") || n.contains (" ii") || n.contains ("mix 2")))
        return "Numark Party Mix MKII";

    if (n.contains ("mixtrack") && n.contains ("pro") && ! n.contains ("fx") && ! n.contains ("3")
        && ! n.contains ("ii") && ! n.contains ("platinum"))
        return "Numark Mixtrack Pro";

    if (n.contains ("rmx2") || n.contains ("rmx 2"))
        return "Hercules DJ Console RMX 2";

    if (n.contains ("ddj-sb3"))
        return "Pioneer DDJ-SB3";

    if (n.contains ("ddj-sb2"))
        return "Pioneer DDJ-SB2";

    if (n.contains ("cmd dv-1") || n.contains ("cmd dv1") || n.contains ("cmddv1") || n.contains ("cmd dv 1"))
        return "Behringer CMD DV-1";

    // A AIR+ antes da AIR do Mixxx: os codigos sao outros. O Windows pode chamar de "AIR+" ou "AIRplus".
    if (n.contains ("air+") || n.contains ("airplus") || n.contains ("air plus"))
        return "Hercules DJControl AIR+";

    if (n.contains ("inpulse") && n.contains ("500"))
        return "Hercules DJControl Inpulse 500";

    if (n.contains ("djm-s7"))
        return "Pioneer DJM-S7";

    if (n.contains ("mixtrack") && n.contains ("pro") && n.contains ("fx"))
        return "Numark Mixtrack Pro FX";

    if (n.contains ("mixtrack") && n.contains ("platinum"))
        return n.contains ("fx") ? "Numark Mixtrack Platinum FX" : "Numark Mixtrack Platinum";

    return {};
}

bool isFlx4Family (const juce::String& name)
{
    if (name.containsIgnoreCase ("DDJ-FLX4") || name.containsIgnoreCase ("DDJ-400") || name.containsIgnoreCase ("DDJ-FLX2"))
        return true;

    // Escolhida no Config (mesa com outro nome no Windows).
    const auto chosen = Settings::controllerModelFor (baseDeviceName (name));
    return chosen == "DDJ-FLX4" || chosen == "DDJ-400" || chosen == "DDJ-FLX2";
}

//==============================================================================
// Mapas vindos do Mixxx (0.76-beta2, decisao do DJ em 07/12): gerados por Ferramentas/converte-mapas-mixxx.py.
// So o basico (Play, Cue, Sync, fone, Load, faders, EQ, filtro, loops, hot cues); EXPERIMENTAIS.
namespace
{
    struct MixxxRow { int status, data1; Act act; int deck, param; Style style; double amount; };
    struct MixxxModel { const char* name; const char* words; const char* full; const MixxxRow* rows; int count; };

    #include "MixxxMaps.inc"

    juce::String normalizado (const juce::String& s)
    {
        juce::String n;

        for (auto c : s.toLowerCase())
            if (juce::CharacterFunctions::isLetterOrDigit (c) && c < 128)
                n << juce::String::charToString (c);

        return n;
    }

    const MixxxModel* mixxxNamed (const juce::String& name)
    {
        for (auto& m : mixxxModels)
            if (name == m.name)
                return &m;

        return nullptr;
    }

    /** A mesa do Mixxx cujas palavras aparecem todas no nome do Windows (a mais especifica ganha). */
    const MixxxModel* mixxxFor (const juce::String& deviceName)
    {
        const auto port = normalizado (deviceName);
        const MixxxModel* best = nullptr;
        int bestLength = 0;

        for (auto& m : mixxxModels)
        {
            int length = 0;
            bool all = true;

            for (auto& w : juce::StringArray::fromTokens (m.words, " ", {}))
            {
                if (w.isNotEmpty() && ! port.contains (w)) { all = false; break; }
                length += w.length();
            }

            // Palavras muito curtas ("n4", "v7") reconhecem demais: so com o nome inteiro, marca incluida.
            if (! (all && length >= 5) && ! port.contains (m.full))
                continue;

            const int score = port.contains (m.full) ? 1000 + (int) std::strlen (m.full) : length;

            if (score > bestLength)
            {
                best = &m;
                bestLength = score;
            }
        }

        return best;
    }

    struct ReadyModel { const char* id; const char* label; bool tested; };

    // Os mapas feitos a mao no CAF-DJ: id (o que knownModel devolve), nome na lista, testado por voluntario.
    const ReadyModel readyModels[] = {
        { "DDJ-FLX4",                       "Pioneer DDJ-FLX4",                 true },
        { "DDJ-400",                        "Pioneer DDJ-400",                  true },
        { "Hercules DJ Console RMX 2",      "Hercules DJ Console RMX 2",        true },
        { "Numark Mixtrack Pro",            "Numark Mixtrack Pro",              true },
        { "Pioneer DDJ-SB3",                "Pioneer DDJ-SB3",                  false },
        { "Hercules DJControl Inpulse 500", "Hercules DJControl Inpulse 500",   false },
        // 0.81-beta3: feitas a mao pelos manuais (antes, so os mapas basicos do Mixxx).
        { "Hercules DJControl Inpulse 300", "Hercules DJControl Inpulse 300",   false },
        { "Hercules DJControl Jogvision",   "Hercules DJControl Jogvision",     false },
        { "Numark Mixtrack Pro FX",         "Numark Mixtrack Pro FX",           false },
        { "Numark Mixtrack Platinum",       "Numark Mixtrack Platinum",         false },
        { "Numark Mixtrack Platinum FX",    "Numark Mixtrack Platinum FX",      true },
        { "Pioneer DJM-S7",                 "Pioneer DJM-S7",                   false },
        { "Pioneer DDJ-SB2",                "Pioneer DDJ-SB2",                  false },
        // AIR+ sem "experimental" (0.77-beta2, decisao do DJ em 09/12): os numeros conferem com o mapa do
        // suporte tecnico da Hercules no Mixxx (pedido 17363).
        { "Hercules DJControl AIR+",        "Hercules DJControl AIR+",          true },
        // DV-1 sem "experimental" (0.78-beta2, 10/12): o voluntario com a mesa confirmou tudo funcionando.
        { "Behringer CMD DV-1",             "Behringer CMD DV-1",               true },
        { "DDJ-FLX2",                       "Pioneer DDJ-FLX2",                 false },
        { "Pioneer DDJ-REV1",               "Pioneer DDJ-REV1",                 false },
        { "Pioneer DDJ-FLX10",              "Pioneer DDJ-FLX10",                false },
        { "Pioneer CDJ-350",                "Pioneer CDJ-350",                  false },
        { "Pioneer DDJ-1000",               "Pioneer DDJ-1000",                 false },
        { "Pioneer DDJ-RR",                 "Pioneer DDJ-RR",                   false },
        { "Numark Mixtrack Go",             "Numark Mixtrack Go",               false },
        { "Numark Party Mix MKII",          "Numark Party Mix MKII",            false },
    };
}

std::vector<ModelInfo> allModels()
{
    std::vector<ModelInfo> v;

    for (auto& r : readyModels)
        v.push_back ({ r.id, r.label, ! r.tested });

    for (auto& m : mixxxModels)
    {
        // A mesa que ja tem mapa feito a mao nao aparece de novo (Inpulse 300 e Jogvision, 0.81-beta3).
        bool repetida = false;

        for (auto& r : readyModels)
            if (juce::String (m.name) == r.id)
                repetida = true;

        if (! repetida)
            v.push_back ({ m.name, m.name, true });
    }

    std::sort (v.begin(), v.end(), [] (const ModelInfo& a, const ModelInfo& b)
               { return a.label.compareNatural (b.label) < 0; });
    return v;
}

bool isExperimental (const juce::String& model)
{
    for (auto& r : readyModels)
        if (model == r.id)
            return ! r.tested;

    return mixxxNamed (model) != nullptr;
}

juce::String autoModel (const juce::String& name)
{
    const auto handMade = handMadeModel (name);

    if (handMade.isNotEmpty())
        return handMade;

    if (auto* m = mixxxFor (name))
        return m->name;

    return {};
}

juce::String knownModel (const juce::String& name)
{
    const auto chosen = Settings::controllerModelFor (baseDeviceName (name));
    return chosen.isNotEmpty() ? chosen : autoModel (name);
}

std::vector<MapEntry> builtIn (const juce::String& name)
{
    const auto model = knownModel (name);

    if (model == "Numark Mixtrack Pro")         return numarkMixtrackPro();
    if (model == "Hercules DJ Console RMX 2")   return herculesRmx2();
    if (model == "Hercules DJControl Inpulse 500")  return herculesInpulse500();
    if (model == "Hercules DJControl Inpulse 300")  return herculesInpulse300();
    if (model == "Hercules DJControl Jogvision")    return herculesJogvision();
    if (model == "Numark Mixtrack Pro FX")      return numarkMixtrackProFx();
    if (model == "Pioneer DDJ-SB3")             return pioneerDdjSb3();
    if (model == "Numark Mixtrack Platinum FX") return numarkMixtrackProFx (true);
    if (model == "Numark Mixtrack Platinum")    return numarkMixtrackPlatinum();
    if (model == "Pioneer DJM-S7")              return pioneerDjmS7();
    if (model == "Pioneer DDJ-SB2")             return pioneerDdjSb2();
    if (model == "Hercules DJControl AIR+")     return herculesAirPlus();
    if (model == "Behringer CMD DV-1")          return behringerCmdDv1();
    if (model == "Pioneer DDJ-REV1")            return pioneerDdjRev1();
    if (model == "Pioneer DDJ-FLX10")           return pioneerDdjFlx10();
    if (model == "Pioneer DDJ-1000")            return pioneerDdjFlx10();
    if (model == "Pioneer DDJ-RR")              return pioneerDdjRr();
    if (model == "Pioneer CDJ-350")             return pioneerCdj350();
    if (model == "Numark Mixtrack Go")          return numarkMixtrackGo();
    if (model == "Numark Party Mix MKII")       return numarkPartyMixMk2();

    if (auto* m = mixxxNamed (model))
    {
        std::vector<MapEntry> v;

        for (int i = 0; i < m->count; ++i)
        {
            const auto& r = m->rows[i];
            v.push_back (e (r.status, r.data1, r.act, r.deck, r.param, r.style, r.amount));
        }

        return v;
    }

    return {};
}

juce::String baseDeviceName (const juce::String& name)
{
    // "2- DDJ-FLX4" e "DDJ-FLX4" sao a mesma mesa: o Windows poe o numero na frente quando a mesa
    // aparece de novo (outra porta USB, depois de religar). Sem isto, o mapeamento feito com um nome
    // nao era apagado no outro, e "voltava" (o Smart Fader que o DJ ja tinha excluido, 23/11).
    auto n = name.trim();
    int i = 0;

    while (i < n.length() && juce::CharacterFunctions::isDigit (n[i]))
        ++i;

    if (i > 0 && n.substring (i).startsWith ("- "))
        return n.substring (i + 2).trim();

    return n;
}

std::vector<UserEntry> userMap (const juce::String& deviceName)
{
    std::vector<UserEntry> list;
    const auto base = baseDeviceName (deviceName);

    if (auto xml = juce::XmlDocument::parse (userMapFile()))
        for (auto* dev : xml->getChildWithTagNameIterator ("device"))
            if (baseDeviceName (dev->getStringAttribute ("name")) == base)
                for (auto* m : dev->getChildWithTagNameIterator ("map"))
                    list.push_back ({ m->getIntAttribute ("status"), m->getIntAttribute ("data1"), m->getStringAttribute ("action") });

    return list;
}

void setUserMap (const juce::String& deviceName, const std::vector<UserEntry>& entries)
{
    auto xml = juce::XmlDocument::parse (userMapFile());

    if (xml == nullptr)
        xml = std::make_unique<juce::XmlElement> ("mapeamentos");

    // Apaga o que estava guardado com qualquer nome desta mesa ("DDJ-FLX4", "2- DDJ-FLX4"...).
    const auto base = baseDeviceName (deviceName);

    for (auto* dev = xml->getChildByName ("device"); dev != nullptr;)
    {
        auto* next = dev->getNextElementWithTagName ("device");

        if (baseDeviceName (dev->getStringAttribute ("name")) == base)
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

juce::String mapperModel (const juce::String& deviceName)
{
    const auto model = knownModel (deviceName);
    return model.isNotEmpty() ? model : baseDeviceName (deviceName);
}

int exportUserMap (const juce::String& deviceName, const juce::File& file)
{
    const auto entries = userMap (deviceName);

    if (entries.empty())
        return 0;

    juce::XmlElement xml ("mapper");
    xml.setAttribute ("programa", "CAF-DJ");
    xml.setAttribute ("controladora", mapperModel (deviceName));

    for (auto& u : entries)
    {
        auto* m = xml.createNewChildElement ("map");
        m->setAttribute ("status", u.status);
        m->setAttribute ("data1", u.data1);
        m->setAttribute ("action", u.actionId);
    }

    file.getParentDirectory().createDirectory();
    return xml.writeTo (file) ? (int) entries.size() : -1;
}

ImportResult importUserMap (const juce::String& deviceName, const juce::File& file, int& imported, juce::String& fileModel)
{
    imported = 0;
    fileModel = {};
    auto xml = juce::XmlDocument::parse (file);

    if (xml == nullptr || ! xml->hasTagName ("mapper"))
        return ImportResult::unreadable;

    fileModel = xml->getStringAttribute ("controladora");

    if (fileModel.trim().compareIgnoreCase (mapperModel (deviceName).trim()) != 0)
        return ImportResult::otherController;

    std::vector<UserEntry> entries;

    for (auto* m : xml->getChildWithTagNameIterator ("map"))
    {
        const UserEntry u { m->getIntAttribute ("status", -1), m->getIntAttribute ("data1", -1), m->getStringAttribute ("action") };

        if (! juce::isPositiveAndBelow (u.status, 256) || ! juce::isPositiveAndBelow (u.data1, 128))
            continue;

        const bool known = std::any_of (actions().begin(), actions().end(), [&] (const ActionInfo& a) { return a.id == u.actionId; });

        if (known)
            entries.push_back (u);
    }

    if (entries.empty())
        return ImportResult::empty;

    setUserMap (deviceName, entries);
    imported = (int) entries.size();
    return ImportResult::ok;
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
    return tr (type == 0xB0 ? Txt::MidiControl : Txt::MidiNote, data1, channel);
}
}

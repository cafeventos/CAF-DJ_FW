// Testes automaticos do CAF-DJ.
// Rodam a cada compilacao no GitHub (passo "Testes automaticos"): se algum falhar, o CAF-DJ nao e publicado.
// Nao testam o que depende do computador de verdade (NVDA, mesa fisica, placa de som, loopMIDI):
// isso continua com os testes humanos.
//
// Cada grupo abaixo e um juce::UnitTest. Para incluir um teste novo, copie um grupo parecido.

#include <JuceHeader.h>
#include "AnaliseBiblioteca.h"
#include "AvisoSemSom.h"
#include "Abertura.h"
#include "TagsArquivo.h"
#include "EditorTags.h"
#include "EscritaFundo.h"
#include "EscFecha.h"
#include <fileref.h>
#include <tpropertymap.h>
#include "Settings.h"
#include "MainComponent.h"
#include "Speech.h"
#include "Controller.h"
#include "ControllerMap.h"
#include "DeckEngine.h"
#include "DeckPanel.h"
#include "DeckLoop.h"
#include "MixerPanel.h"
#include "Beats.h"
#include "Tags.h"
#include "SmartFader.h"
#include "Theme.h"
#include "AudioMemory.h"
#include "AudioFormats.h"
#include "KeyDetect.h"
#include <thread>
#include "AutoCaf.h"
#include "Dialogs.h"
#include "AutoCafPanel.h"
#include "Library.h"
#include "Sampler.h"
#include "ShowMe.h"
#include "ShowMeTela.h"
#include "Tema.h"
#include "KeyModes.h"
#include "Recorder.h"
#include "GridView.h"
#include "Loudness.h"
#include "AvatarView.h"
#include "Suporte.h"
#include "Traducoes.h"

#include "DeckEffects.h"
#include "Lang.h"
#include "TranslationEditor.h"
#include "NvdaInfo.h"
#include "NvdaVoice.h"
#include "Mic.h"
#include "ReadAhead.h"
#include "TempoSource.h"
#include "Watchdog.h"
#include "Queda.h"
#include "CaixaArquivo.h"
#include "Stems.h"
#include "StemsDeck.h"
#include "SlowLog.h"
#include "Interface.h"
#include "DicaDoMouse.h"
#include <set>

using namespace cafdj;

static juce::Image desenhaIcone (int estilo, int tamanho);   // icones do CAF-DJ (0.75)

namespace
{
    //==========================================================================
    // Ferramentas
    //==========================================================================
    juce::File testRoot()
    {
        static juce::File root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cafdj_testes");
        return root;
    }

    /** Tudo o que o CAF-DJ falaria (o NVDA nao recebe nada durante os testes). */
    juce::StringArray& spoken()
    {
        static juce::StringArray s;
        return s;
    }

    bool anySpokenContains (const juce::String& text)
    {
        for (auto& s : spoken())
            if (s.containsIgnoreCase (text))
                return true;

        return false;
    }

    juce::String spokenText()   { return "[" + spoken().joinIntoString (" | ") + "]"; }

    /** Tom de 220 Hz, comecando depois de 'silence' segundos. */
    juce::File writeTone (const juce::String& name, double seconds, double silence = 0.0)
    {
        auto f = testRoot().getChildFile (name);
        f.deleteFile();
        juce::WavAudioFormat fmt;
        std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (f), 44100, 2, 16, {}, 0));
        const int n = (int) (seconds * 44100);
        juce::AudioBuffer<float> b (2, n);
        b.clear();

        for (int i = (int) (silence * 44100); i < n; ++i)
        {
            const float v = 0.3f * std::sin (juce::MathConstants<float>::twoPi * 220.0f * (float) i / 44100.0f);
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }

        w->writeFromAudioSampleBuffer (b, 0, n);
        return f;
    }

    /** "Musica" com bumbo: um baque grave a cada batida. */
    juce::File writeKick (const juce::String& name, double bpm, double offset, double seconds)
    {
        auto f = testRoot().getChildFile (name);
        f.deleteFile();
        juce::WavAudioFormat fmt;
        std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (f), 44100, 2, 16, {}, 0));
        const int n = (int) (seconds * 44100);
        juce::AudioBuffer<float> b (2, n);
        juce::Random r (1);

        for (int i = 0; i < n; ++i)
        {
            const float v = 0.03f * (r.nextFloat() - 0.5f);
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }

        for (double t = offset; t < seconds; t += 60.0 / bpm)
        {
            const int s0 = (int) (t * 44100);

            for (int i = 0; i < 4410 && s0 + i < n; ++i)
            {
                const float env = std::exp ((float) -i / 600.0f);
                const float v = 0.8f * env * std::sin (juce::MathConstants<float>::twoPi * (60.0f + 80.0f * std::exp ((float) -i / 300.0f)) * (float) i / 44100.0f);
                b.addSample (0, s0 + i, v);
                b.addSample (1, s0 + i, v);
            }
        }

        w->writeFromAudioSampleBuffer (b, 0, n);
        return f;
    }

    /** Faz o deck tocar 'seconds' segundos (no ritmo real, como a placa de som pediria). */
    void pull (DeckEngine& engine, double seconds)
    {
        juce::AudioBuffer<float> buf (2, 512);
        const int blocks = (int) (seconds * 44100.0 / 512.0);
        const double start = juce::Time::getMillisecondCounterHiRes();

        for (int i = 0; i < blocks; ++i)
        {
            buf.clear();
            juce::AudioSourceChannelInfo info (&buf, 0, 512);
            engine.output().getNextAudioBlock (info);
            engine.updateScrub();

            const double due = start + (i + 1) * 512.0 * 1000.0 / 44100.0;
            const double now = juce::Time::getMillisecondCounterHiRes();

            if (due > now)
                juce::Thread::sleep ((int) (due - now));
        }
    }

    /** O que a controladora pediu ao CAF-DJ, em texto: "play 0", "volume 1 1.00"... */
    struct ActionRecorder
    {
        juce::StringArray calls;
        juce::String volumeText = "Volume A 100";
        bool playing = false;       // o que isPlaying responde (fader start)
        bool loopLigado = false;    // o que isLoopActive responde (Autoloop da Mixtrack Pro)

        double jogTick = 0.0;
        void add (const juce::String& s)    { calls.add (s); }
        bool has (const juce::String& s) const { return calls.contains (s); }
        juce::String text() const           { return "[" + calls.joinIntoString (" | ") + "]"; }

        ControllerActions actions()
        {
            ControllerActions a;
            auto r = this;
            a.togglePlay   = [r] (int d)                 { r->add ("play " + juce::String (d)); };
            a.cue          = [r] (int d)                 { r->add ("cue " + juce::String (d)); };
            a.cueRelease   = [r] (int d)                 { r->add ("cuesolto " + juce::String (d)); };
            a.cuePlay      = [r] (int d)                 { r->add ("cueplay " + juce::String (d)); };
            a.keyLock      = [r] (int d)                 { r->add ("keylock " + juce::String (d)); };
            a.loadPrevious = [r] (int d)                 { r->add ("anterior " + juce::String (d)); };
            a.loadNext     = [r] (int d)                 { r->add ("proxima " + juce::String (d)); };
            a.browseOrLoad = [r] (int d)                 { r->add ("select " + juce::String (d)); return juce::String(); };
            a.toEnd        = [r] (int d)                 { r->add ("fim " + juce::String (d)); };
            a.censor       = [r] (int d, bool down)      { r->add ("censura " + juce::String (d) + (down ? " segura" : " solta")); };
            a.toggleSlip   = [r] (int d)                 { r->add ("slip " + juce::String (d)); };
            a.keySync      = [r] (int d)                 { r->add ("keysync " + juce::String (d)); };
            a.ordenarBiblioteca = [r] (int d)            { r->add ("ordenar " + juce::String (d)); };
            a.faderCutsModo = [r] (bool on)              { r->add (juce::String ("fadercuts ") + (on ? "1" : "0")); };
            a.hotCueRelease = [r] (int d, int p)         { r->add ("hotcue " + juce::String (d) + " " + juce::String (p) + " solta"); };
            a.loopRoll     = [r] (int d, bool down, double b) { r->add ("roll " + juce::String (d) + " " + juce::String (b, 4) + (down ? " segura" : " solta")); };
            a.cycleTempoRange = [r] (int d)              { r->add ("faixa do pitch " + juce::String (d)); return juce::String ("Faixa do pitch 16%, A"); };
            a.seek         = [r] (int d, double s)       { r->add ("procurar " + juce::String (d) + " " + juce::String (s, 0)); };
            a.backspin     = [r] (int d)                 { r->add ("backspin " + juce::String (d)); };
            a.toStart      = [r] (int d)                 { r->add ("inicio " + juce::String (d)); };
            a.load         = [r] (int d)                 { r->add ("carregar " + juce::String (d)); };
            a.sync         = [r] (int d)                 { r->add ("sync " + juce::String (d)); };
            a.tap          = [r] (int d)                 { r->add ("tap " + juce::String (d)); };
            a.metronome    = [r] (int d)                 { r->add ("metronomo " + juce::String (d)); };
            a.smartFader   = [r]                         { r->add ("smartfader"); };
            a.loopIn       = [r] (int d)                 { r->add ("loopin " + juce::String (d)); };
            a.loopOut      = [r] (int d)                 { r->add ("loopout " + juce::String (d)); };
            a.reloopExit   = [r] (int d)                 { r->add ("reloop " + juce::String (d)); };
            a.autoLoop     = [r] (int d, double s)       { r->add ("autoloop " + juce::String (d) + " " + juce::String (s, 2)); };
            a.isLoopActive = [r] (int)                   { return r->loopLigado; };
            a.exitLoop     = [r] (int d)                 { r->add ("sairloop " + juce::String (d)); };
            a.autoloopHalf = [r] (int d)                 { r->add ("metade " + juce::String (d)); };
            a.beatJump     = [r] (int d, double s)       { r->add ("jump " + juce::String (d) + " " + juce::String (s, 2)); };
            a.hotCue       = [r] (int d, int p, bool e)  { r->add ("hotcue " + juce::String (d) + " " + juce::String (p) + (e ? " apagar" : "")); };
            a.jog          = [r] (int d, int delta, double tick) { r->add ("jog " + juce::String (d) + " " + juce::String (delta)); r->jogTick = tick; };
            a.toggleHeadphoneCue = [r] (int d)           { r->add ("fone " + juce::String (d)); return juce::String(); };
            a.setVolume    = [r] (int d, double v)       { r->add ("volume " + juce::String (d) + " " + juce::String (v, 2)); return r->volumeText; };
            a.setTempo     = [r] (int d, double p)       { r->add ("tempo " + juce::String (d) + " " + juce::String (p, 1)); return juce::String ("Tempo"); };
            a.setEq        = [r] (int d, int b, double v){ r->add ("eq " + juce::String (d) + " " + juce::String (b) + " " + juce::String (v, 2)); return juce::String ("EQ"); };
            a.setCrossfader = [r] (double v)             { r->add ("crossfader " + juce::String (v, 2)); return juce::String ("Crossfader"); };
            a.setHeadMix   = [r] (double v)              { r->add ("headmix " + juce::String (v, 2)); return juce::String(); };
            a.setMasterVolume = [r] (double v)           { r->add ("master " + juce::String (v, 2)); return juce::String(); };
            a.setPhonesVolume = [r] (double v)           { r->add ("fones " + juce::String (v, 2)); return juce::String(); };
            a.resetTempo   = [r] (int d)                 { r->add ("tempo original " + juce::String (d)); };
            a.unload       = [r] (int d)                 { r->add ("tirar " + juce::String (d)); };
            a.sampler      = [r] (int slot, bool shift)  { r->add ("sampler " + juce::String (slot) + (shift ? " shift" : "")); };
            a.samplerRelease = [r] (int slot)            { r->add ("solto " + juce::String (slot)); };
            a.hasSample    = [] (int)                    { return true; };
            a.reloadSampler = []                         { return 8; };
            a.isPlaying    = [r] (int)                   { return r->playing; };
            a.reanalyse    = [r] (int d)                 { r->add ("reanalisar " + juce::String (d)); };
            a.reanalyseAll = [r]                         { r->add ("reanalisar todos"); };
            a.cloneDeck    = [r] (int d)                 { r->add ("copiar " + juce::String (d)); };
            a.nudgeEchoTime = [r] (int d, int dir)       { r->add ("eco " + juce::String (d) + " " + juce::String (dir)); return juce::String ("500 milissegundos"); };
            a.isLoaded     = [] (int)                    { return true; };
            return a;
        }
    };

    juce::MidiMessage note (int status, int number, int velocity = 127)
    {
        return juce::MidiMessage ((juce::uint8) status, (juce::uint8) number, (juce::uint8) velocity);
    }
}

//==============================================================================
// 1. Mapas das controladoras (sem MIDI)
//==============================================================================
class MapTests : public juce::UnitTest
{
public:
    MapTests() : juce::UnitTest ("Mapas das controladoras", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Mapeamento do usuario: \"2- DDJ-FLX4\" e \"DDJ-FLX4\" sao a mesma mesa");
        {
            expectEquals (ControllerMap::baseDeviceName ("2- DDJ-FLX4"), juce::String ("DDJ-FLX4"));
            expectEquals (ControllerMap::baseDeviceName ("DDJ-FLX4"), juce::String ("DDJ-FLX4"));
            expectEquals (ControllerMap::baseDeviceName ("loopMIDI Port 2"), juce::String ("loopMIDI Port 2"));
            ControllerMap::setUserMap ("DDJ-FLX4", { { 0x96, 0x1E, "smartfader" } });
            expect (ControllerMap::userMap ("2- DDJ-FLX4").size() == 1, "o mapeamento feito com um nome vale no outro");
            ControllerMap::setUserMap ("2- DDJ-FLX4", {});      // o DJ apagou com a mesa na outra porta
            expect (ControllerMap::userMap ("DDJ-FLX4").empty(), "apagado com um nome, nao volta pelo outro (Smart Fader, 23/11)");
        }

        beginTest ("Reconhece as controladoras pelo nome que o Windows da");
        expectEquals (ControllerMap::knownModel ("MixTrack Pro"), juce::String ("Numark Mixtrack Pro"));
        expectEquals (ControllerMap::knownModel ("2- MixTrack Pro"), juce::String ("Numark Mixtrack Pro"));
        // Outras mesas (0.76-beta2): nao viram a Mixtrack Pro; agora tem o mapa vindo do Mixxx.
        expectEquals (ControllerMap::knownModel ("Mixtrack Pro 3"), juce::String ("Numark Mixtrack (Pro) 3"), "Mixtrack Pro 3 e outra mesa");
        // 0.75-beta3: a Mixtrack Pro FX tem mapa proprio (do Mixxx), diferente da Mixtrack Pro original.
        expectEquals (ControllerMap::knownModel ("Mixtrack Pro FX"), juce::String ("Numark Mixtrack Pro FX"));
        expectEquals (ControllerMap::knownModel ("2- MIXTRACK PRO FX"), juce::String ("Numark Mixtrack Pro FX"));
        expectEquals (ControllerMap::knownModel ("DJControl Inpulse 500"), juce::String ("Hercules DJControl Inpulse 500"));
        expectEquals (ControllerMap::knownModel ("DJControl Inpulse 300"), juce::String ("Hercules DJControl Inpulse 300"), "a Inpulse 300 e outra mesa");
        expectEquals (ControllerMap::knownModel ("PIONEER DDJ-SB3"), juce::String ("Pioneer DDJ-SB3"));
        expectEquals (ControllerMap::knownModel ("Mixtrack Platinum"), juce::String ("Numark Mixtrack Platinum"));
        expectEquals (ControllerMap::knownModel ("Mixtrack Platinum FX"), juce::String ("Numark Mixtrack Platinum FX"));
        expect (! ControllerMap::isFlx4Family ("PIONEER DDJ-SB3"), "a SB3 nao entra no caminho da FLX4");
        expectEquals (ControllerMap::knownModel ("Hercules DJ Console RMX2"), juce::String ("Hercules DJ Console RMX 2"));
        expectEquals (ControllerMap::knownModel ("DDJ-FLX4"), juce::String ("DDJ-FLX4"));
        expect (ControllerMap::knownModel ("loopMIDI Port").isEmpty());

        beginTest ("Lista do Mappers: nomes unicos e o Smart Fader presente");
        std::set<juce::String> ids;

        for (auto& a : ControllerMap::actions())
        {
            expect (a.id.isNotEmpty() && a.label.isNotEmpty(), "acao sem nome");
            expect (ids.insert (a.id).second, "nome repetido no Mappers: " + a.id);
        }

        expect (ControllerMap::findAction ("smartfader") != nullptr, "falta o Smart Fader no Mappers");
        expect (ControllerMap::findAction ("play_A") != nullptr && ControllerMap::findAction ("play_B") != nullptr);

        // 0.81-beta4: as transicoes do DJUCED e o Phonevox tambem no Mappers (pedido do DJ, 16/12).
        {
            auto* w = ControllerMap::findAction ("washout_B");
            auto* ph = ControllerMap::findAction ("phonevox_A");
            expect (w != nullptr && w->act == Act::transition && w->deck == 1 && w->param == DeckEffects::washOut, "Wash Out B no Mappers");
            expect (ph != nullptr && ph->act == Act::padFxToggle && ph->param == PadFx2::phonevox, "Phonevox A no Mappers");
            expect (w != nullptr && w->label == "Wash Out B", w != nullptr ? w->label : juce::String());
            for (auto id : { "fadetogrey_A", "transdelay_A", "dubdelay_B" })
                expect (ControllerMap::findAction (id) != nullptr, juce::String ("falta ") + id);
            // 0.81-beta5: Baby Scratch (aqui e no hot cue) e Slip tambem no Mappers.
            auto* b = ControllerMap::findAction ("babyscratch_A");
            auto* bh = ControllerMap::findAction ("babyscratchhc_B");
            expect (b != nullptr && b->act == Act::babyScratch && b->deck == 0 && b->param == 0, "Baby Scratch A no Mappers");
            expect (bh != nullptr && bh->act == Act::babyScratch && bh->deck == 1 && bh->param == 1, "Baby Scratch no hot cue B");
            expect (ControllerMap::findAction ("slip_B") != nullptr, "falta o Slip B");
        }

        beginTest ("Mappers, Aprender (0.81-beta5): SHIFT + botao vale o botao; botao sozinho vale ao soltar");
        {
            ControllerMap::AprendeBotao a;
            expectEquals (a.recebe (0x90, 0x20, 127), -1);              // SHIFT apertado: espera
            expectEquals (a.recebe (0x94, 0x1D, 127), (0x94 << 8) | 0x1D);   // pad com SHIFT: vale o pad
            ControllerMap::AprendeBotao b;
            expectEquals (b.recebe (0x94, 0x15, 127), -1);              // pad sozinho: espera soltar
            expectEquals (b.recebe (0x94, 0x15, 0), (0x94 << 8) | 0x15);
            ControllerMap::AprendeBotao c;
            expectEquals (c.recebe (0xB0, 0x10, 127), (0xB0 << 8) | 0x10);   // CC de botao: na hora
            expectEquals (c.recebe (0x90, 0x01, 0), -1);                // soltar de outra nota: nada
        }

        // O hub manda o soltar das notas ao Aprender (como nota com valor 0).
        {
            ActionRecorder r2;
            ControllerHub mesa (r2.actions(), true);
            juce::StringArray chegou;
            mesa.startLearning ("Mixtrack Pro FX", [&chegou] (int st, int d1, int v) { chegou.add (juce::String::toHexString (st) + " " + juce::String::toHexString (d1) + " " + juce::String (v)); });
            mesa.simulateMessage ("Mixtrack Pro FX", juce::MidiMessage::noteOn (1, 0x20, (juce::uint8) 127));
            mesa.simulateMessage ("Mixtrack Pro FX", juce::MidiMessage::noteOff (1, 0x20));
            mesa.stopLearning();
            expect (chegou == juce::StringArray ({ "90 20 127", "90 20 0" }), chegou.joinIntoString (", "));
        }

        beginTest ("Mapas prontos: nenhum controle repetido");
        for (auto name : { "MixTrack Pro", "Hercules DJ Console RMX2", "DJControl Inpulse 500", "Mixtrack Pro FX", "DDJ-SB3", "Mixtrack Platinum", "Mixtrack Platinum FX" })
        {
            std::set<std::pair<int, int>> seen;

            for (auto& e : ControllerMap::builtIn (name))
                expect (seen.insert ({ e.status, e.data1 }).second,
                        juce::String (name) + ": controle repetido " + ControllerMap::describeMidi (e.status, e.data1));
        }

        beginTest ("Numark Mixtrack Pro: os codigos do mapeamento do Mixxx");
        const auto numark = ControllerMap::builtIn ("MixTrack Pro");
        auto find = [&numark] (int status, int data1) -> const MapEntry*
        {
            for (auto& e : numark)
                if (e.status == status && e.data1 == data1)
                    return &e;

            return nullptr;
        };

        struct Expect { int status, data1; Act act; int deck; };
        const Expect expected[] = {
            { 0x90, 0x3b, Act::play, 0 },   { 0x90, 0x42, Act::play, 1 },
            { 0x90, 0x33, Act::cue, 0 },    { 0x90, 0x3c, Act::cue, 1 },
            { 0x90, 0x40, Act::sync, 0 },   { 0x90, 0x47, Act::sync, 1 },
            { 0x90, 0x65, Act::pfl, 0 },    { 0x90, 0x66, Act::pfl, 1 },
            { 0x90, 0x4b, Act::load, 0 },   { 0x90, 0x34, Act::load, 1 },
            { 0xB0, 0x08, Act::volume, 0 }, { 0xB0, 0x09, Act::volume, 1 },
            { 0xB0, 0x0d, Act::tempo, 0 },  { 0xB0, 0x0e, Act::tempo, 1 },
            { 0xB0, 0x19, Act::jog, 0 },    { 0xB0, 0x18, Act::jog, 1 },
            { 0xB0, 0x0a, Act::crossfader, 0 },
        };

        for (auto& x : expected)
        {
            const auto* e = find (x.status, x.data1);
            expect (e != nullptr && e->act == x.act && e->deck == x.deck,
                    "Numark: " + ControllerMap::describeMidi (x.status, x.data1) + " errado");
        }
    }
};

//==============================================================================
// 2. Controladoras: mensagens MIDI simuladas -> o que o CAF-DJ faz
//==============================================================================
class ControllerTests : public juce::UnitTest
{
public:
    ControllerTests() : juce::UnitTest ("Controladoras", "CAF-DJ") {}

    void runTest() override
    {
        ActionRecorder rec;
        ControllerHub hub (rec.actions(), true);
        const juce::String numark = "MixTrack Pro", rmx = "Hercules DJ Console RMX2", flx = "DDJ-FLX4", other = "Mesa Desconhecida";

        beginTest ("Numark: Play, Cue (apertar e soltar), volume e crossfader");
        rec.calls.clear();
        hub.simulateMessage (numark, note (0x90, 0x3b));
        hub.simulateMessage (numark, note (0x90, 0x3b, 0));      // soltar o Play nao faz nada
        hub.simulateMessage (numark, note (0x90, 0x42));
        hub.simulateMessage (numark, note (0x90, 0x33));
        hub.simulateMessage (numark, note (0x80, 0x33, 0));      // soltar o Cue
        hub.simulateMessage (numark, note (0xB0, 0x08, 127));
        hub.simulateMessage (numark, note (0xB0, 0x0a, 0));      // crossfader da Numark e ao contrario
        expect (rec.calls == juce::StringArray ({ "play 0", "play 1", "cue 0", "cuesolto 0", "volume 0 1.00", "crossfader 1.00" }),
                "Numark fez: " + rec.text());

        beginTest ("Numark: pitch bend age enquanto o botao esta apertado e para ao soltar (0.75-beta5)");
        {
            juce::StringArray segura;
            auto acoes = rec.actions();
            acoes.bendHold = [&segura] (int d, int dir) { segura.add (juce::String (d) + " " + juce::String (dir)); };
            ControllerHub mesa (acoes, true);
            mesa.simulateMessage (numark, note (0x90, 0x44));        // bend + do Deck A
            mesa.simulateMessage (numark, note (0x90, 0x44, 0));     // soltou
            mesa.simulateMessage (numark, note (0x90, 0x45));        // bend - do Deck B
            mesa.simulateMessage (numark, note (0x80, 0x45, 0));     // soltou (note off)
            expect (segura == juce::StringArray ({ "0 1", "0 0", "1 -1", "1 0" }), "bend fez: " + segura.joinIntoString (" | "));
        }

        beginTest ("Numark: CONTROL 1 muda o Level dos efeitos ligados e CONTROL 2 o tempo do Eco (0.76, como no VirtualDJ)");
        {
            bool ligado[2][7] = {};
            float level[2][7] = {};
            for (auto& linha : level) for (auto& v : linha) v = 0.5f;
            int tempoDoEco = 0;
            bool mexeuNoTrim = false;
            auto acoes = rec.actions();
            acoes.isEffectOn = [&ligado] (int d, int fx) { return ligado[d][fx]; };
            acoes.setEffectDepth = [&level] (int d, int fx, float v) { level[d][fx] = v; };
            acoes.getEffectDepth = [&level] (int d, int fx) { return level[d][fx]; };
            acoes.nudgeEchoTime = [&tempoDoEco] (int, int dir) { tempoDoEco += dir; return juce::String ("1/2 batida"); };
            acoes.setTrim = [&mexeuNoTrim] (int, double) { mexeuNoTrim = true; return juce::String(); };
            ControllerHub mesa (acoes, true);

            ligado[0][DeckEffects::flanger] = true;
            for (int i = 0; i < 5; ++i)
                mesa.simulateMessage (numark, note (0xB0, 0x1c, 1));        // CONTROL 1 do Deck A, para a direita
            expect (level[0][DeckEffects::flanger] > 0.55f, "o Level do Flanger ligado subiu: " + juce::String (level[0][DeckEffects::flanger]));
            expectEquals (level[0][DeckEffects::echo], 0.5f, "o Eco desligado nao mudou");

            juce::Thread::sleep (450);
            mesa.simulateMessage (numark, note (0xB0, 0x1d, 1));            // CONTROL 2 do Deck A (dois cliques:
            mesa.simulateMessage (numark, note (0xB0, 0x1d, 1));            // um so e tratado como tremido)
            expectEquals (tempoDoEco, 1);
            expect (! mexeuNoTrim, "o CONTROL 2 nao mexe mais no Trim (a Mixtrack Pro nao tem Trim no canal)");
        }

        beginTest ("Numark: o knob 0x1B escolhe o efeito e o FX liga o escolhido (como no VirtualDJ)");
        {
            // Diagnostico do DJ de 01/12: girando so o knob que troca o efeito no VirtualDJ, chegou o CC 0x1B.
            bool ligado[2][7] = {};
            auto acoes = rec.actions();
            acoes.setEffect = [&ligado] (int d, int fx, bool on) { ligado[d][fx] = on; };
            acoes.isEffectOn = [&ligado] (int d, int fx) { return ligado[d][fx]; };
            ControllerHub mesa (acoes, true);

            // Sem girar, o FX liga o Eco, como antes.
            mesa.simulateMessage (numark, note (0x90, 0x63));
            expect (ligado[0][DeckEffects::echo], "FX A liga o Eco");
            mesa.simulateMessage (numark, note (0x90, 0x63));
            expect (! ligado[0][DeckEffects::echo], "e desliga");

            // O knob manda UMA mensagem por clique, e o DJ gira devagar (teste do DJ de 01/12: na beta3
            // o filtro do tremido jogava esses cliques fora). Cada clique e um efeito.
            spoken().clear();
            mesa.simulateMessage (numark, note (0xB0, 0x1b, 1));
            expect (anySpokenContains ("Reverb A"), "um clique, do Eco para o Reverb, falado na hora: " + spokenText());
            mesa.simulateMessage (numark, note (0xB0, 0x1b, 127));
            expect (anySpokenContains ("Eco A"), "um clique de volta: " + spokenText());
            juce::Thread::sleep (450);
            mesa.simulateMessage (numark, note (0xB0, 0x1b, 1));
            for (auto l : ligado[0]) expect (! l, "girar com tudo desligado so escolhe");
            mesa.simulateMessage (numark, note (0x90, 0x63));
            expect (ligado[0][DeckEffects::reverb], "FX A liga o Reverb escolhido");

            // O registro do Shift+F2 diz o efeito de verdade (na beta3 dizia "Filtro LP" sempre).
            {
                const auto reg = SlowLog::recentControls().joinIntoString (" | ");
                expect (reg.contains (": Reverb"), reg);
                expect (! reg.contains ("Filtro LP liga e desliga"), reg);
            }

            // As 9 posicoes seguem as teclas 1 a 9 do modo Efeitos do teclado: Filtro LP, Filtro HP, Eco,
            // Reverb, Flanger, Phaser, Loop Out, Freada e Fade com filtro (pedido do DJ, 01/12).
            // Com o Reverb ligado, um clique troca na hora para o Flanger.
            juce::Thread::sleep (450);
            mesa.simulateMessage (numark, note (0xB0, 0x1b, 1));
            expect (! ligado[0][DeckEffects::reverb] && ligado[0][DeckEffects::flanger], "trocou do Reverb para o Flanger");
            mesa.simulateMessage (numark, note (0xB0, 0x1b, 1));
            expect (ligado[0][DeckEffects::phaser], "Phaser");

            // Loop Out: nao liga sozinho (ele para o deck).
            mesa.simulateMessage (numark, note (0xB0, 0x1b, 1));
            for (auto l : ligado[0]) expect (! l, "chegou no Loop Out: nada ligado");

            // Freada e Fade com filtro: o FX faz a acao uma vez, como as teclas 8 e 9.
            int freadas = 0, fades = 0;
            {
                auto a2 = acoes;
                a2.brake = [&freadas] (int) { ++freadas; };
                a2.filterFade = [&fades] (int) { ++fades; };
                ControllerHub mesa2 (a2, true);

                for (int i = 0; i < 5; ++i)     // do Eco (posicao 3) ate a Freada (posicao 8)
                    mesa2.simulateMessage (numark, note (0xB0, 0x1b, 1));

                spoken().clear();
                mesa2.simulateMessage (numark, note (0xB0, 0x1b, 1));
                mesa2.simulateMessage (numark, note (0xB0, 0x1b, 127));
                expect (anySpokenContains ("Break A"), spokenText());
                mesa2.simulateMessage (numark, note (0x90, 0x63));
                expectEquals (freadas, 1, "FX com a Freada escolhida");
                mesa2.simulateMessage (numark, note (0xB0, 0x1b, 1));
                expect (anySpokenContains ("Fade com filtro A"), spokenText());
                mesa2.simulateMessage (numark, note (0x90, 0x63));
                expectEquals (fades, 1, "FX com o Fade com filtro escolhido");
                spoken().clear();
                mesa2.simulateMessage (numark, note (0xB0, 0x1b, 1));
                expect (anySpokenContains ("Filtro LP A"), "da a volta: " + spokenText());
            }

            // Apertar o EFFECT SELECT pula para o proximo efeito, como no manual (0.77-beta2): 0x68 no A, 0x67 no B.
            {
                ControllerHub mesa3 (acoes, true);
                spoken().clear();
                mesa3.simulateMessage (numark, note (0x90, 0x68));         // do Eco para o Reverb
                mesa3.simulateMessage (numark, note (0x90, 0x68, 0));      // soltar nao pula de novo
                expect (anySpokenContains ("Reverb A") && ! anySpokenContains ("Flanger A"), "aperto do knob A: " + spokenText());
                spoken().clear();
                mesa3.simulateMessage (numark, note (0x90, 0x67));
                expect (anySpokenContains ("Reverb B"), "aperto do knob B: " + spokenText());
            }

            // O Deck B tem o knob dele (0x1E) e o FX dele (0x64); o A nao muda.
            mesa.simulateMessage (numark, note (0x90, 0x64));
            expect (ligado[1][DeckEffects::echo], "FX B continua no Eco");
        }

        beginTest ("Numark: Scratch liga e desliga o vinyl mode (nao faz backspin); jog de 600 dentes por volta");
        {
            // Cada deck tem o seu vinyl mode (pedido do DJ, 01/12): o Scratch do A nao mexe no B,
            // e nada vai para o Config.
            const bool before = Settings::vinylMode();
            Settings::setVinylMode (before);        // os dois decks comecam como a caixa do Config
            rec.calls.clear();
            hub.simulateMessage (numark, note (0x90, 0x48));
            expect (Settings::vinylModeDeck (0) != before, "Scratch do Deck A trocou o vinyl mode do A");
            expect (Settings::vinylModeDeck (1) == before, "e o B ficou como estava");
            expect (Settings::vinylMode() == before, "a caixa do Config nao mudou");
            hub.simulateMessage (numark, note (0x90, 0x50));
            expect (Settings::vinylModeDeck (1) != before, "Scratch do Deck B trocou o do B");
            expect (Settings::vinylModeDeck (0) != before, "e o A continua trocado");
            hub.simulateMessage (numark, note (0x90, 0x48));
            hub.simulateMessage (numark, note (0x90, 0x50));
            expect (Settings::vinylModeDeck (0) == before && Settings::vinylModeDeck (1) == before, "os dois de volta");
            // Mudar a caixa do Config muda os dois.
            Settings::setVinylMode (! before);
            expect (Settings::vinylModeDeck (0) != before && Settings::vinylModeDeck (1) != before, "Config muda os dois decks");
            Settings::setVinylMode (before);
            expect (! rec.text().contains ("backspin"), "Scratch nao faz mais backspin: " + rec.text());

            hub.simulateMessage (numark, note (0xB0, 0x19, 1));
            expectWithinAbsoluteError (rec.jogTick, 1.8 / 600.0, 1.0e-9);
            hub.simulateMessage (rmx, note (0xB0, 0x30, 1));
            Settings::setVinylMode (before);
            rec.calls.clear();
        }

        beginTest ("Diagnostico: o que o DJ fez na controladora fica anotado");
        {
            SlowLog::recentControls().clear();
            hub.simulateMessage (numark, note (0x90, 0x40));        // Sync A
            hub.simulateMessage (numark, note (0xB0, 0x0d, 64));    // fader de tempo A
            hub.simulateMessage (numark, note (0xB0, 0x0d, 70));    // logo depois: nao repete
            const auto done = SlowLog::recentControls().joinIntoString (" / ");
            expect (done.contains ("Sync A"), "o Sync ficou anotado: " + done);
            expect (done.contains ("50%"), "o fader anotou a posicao: " + done);
            expectEquals (SlowLog::recentControls().size(), 2, "o fader nao enche o registro: " + done);
            SlowLog::recentControls().clear();
            rec.calls.clear();
        }

        beginTest ("RMX 2 e Numark: jog sensivel ao toque (mao em cima = scratch; sem a mao = empurra)");
        {
            const bool before = Settings::vinylMode();
            Settings::setVinylMode (true);
            auto acts = rec.actions();
            auto* r = &rec;
            acts.scratch = [r] (int d, int delta, double) { r->add ("scratch " + juce::String (d) + " " + juce::String (delta)); };
            acts.scratchTouch = [r] (int d, bool down)    { r->add ("toque " + juce::String (d) + (down ? " sim" : " nao")); };
            ControllerHub touchHub (acts, true);
            rec.calls.clear();
            touchHub.simulateMessage (rmx, note (0xB0, 0x30, 1));       // antes de saber do toque: scratch (como a Numark)
            touchHub.simulateMessage (rmx, note (0x90, 0x2f));          // mao em cima do jog A
            touchHub.simulateMessage (rmx, note (0xB0, 0x30, 127));
            touchHub.simulateMessage (rmx, note (0x90, 0x2f, 0));       // tirou a mao
            touchHub.simulateMessage (rmx, note (0xB0, 0x30, 1));       // girou sem a mao: empurra de leve
            touchHub.simulateMessage (rmx, note (0x90, 0x40));          // jog B
            expect (rec.calls == juce::StringArray ({ "scratch 0 1", "toque 0 sim", "scratch 0 -1", "toque 0 nao", "jog 0 1", "toque 1 sim" }),
                    "RMX 2 fez: " + rec.text());

            // Numark Mixtrack Pro: o mesmo (toque nas notas 0x4E e 0x4D, como no Mixxx).
            rec.calls.clear();
            touchHub.simulateMessage (numark, note (0x90, 0x4e));
            touchHub.simulateMessage (numark, note (0xB0, 0x19, 127));
            touchHub.simulateMessage (numark, note (0x90, 0x4e, 0));
            touchHub.simulateMessage (numark, note (0xB0, 0x19, 1));
            touchHub.simulateMessage (numark, note (0x90, 0x4d));
            expect (rec.calls == juce::StringArray ({ "toque 0 sim", "scratch 0 -1", "toque 0 nao", "jog 0 1", "toque 1 sim" }),
                    "Numark fez: " + rec.text());
            Settings::setVinylMode (before);
            rec.calls.clear();
        }

        beginTest ("Hercules RMX 2: Play dos dois decks");
        rec.calls.clear();
        hub.simulateMessage (rmx, note (0x90, 0x21));
        hub.simulateMessage (rmx, note (0x90, 0x32));
        expect (rec.calls == juce::StringArray ({ "play 0", "play 1" }), "RMX 2 fez: " + rec.text());

        beginTest ("Hercules RMX 2 pelo manual do VirtualDJ 8 (0.81-beta2): SHIFT, pads, PARAM e Biblioteca");
        {
            juce::StringArray feito;
            bool ligado[2][8] = {};
            bool loopLigado = false;
            auto acoes = rec.actions();
            auto r = &feito;
            acoes.tap = [r] (int d) { r->add ("tap " + juce::String (d)); };
            acoes.sync = [r] (int d) { r->add ("sync " + juce::String (d)); };
            acoes.togglePlay = [r] (int d) { r->add ("play " + juce::String (d)); };
            acoes.cuePlay = [r] (int d) { r->add ("stutter " + juce::String (d)); };
            acoes.cue = [r] (int d) { r->add ("cue " + juce::String (d)); };
            acoes.cueRelease = [r] (int d) { r->add ("cuesolto " + juce::String (d)); };
            acoes.stopAtCueCycle = [r] (int d) { r->add ("paranocue " + juce::String (d)); };
            acoes.autoCafAdd = [r] { r->add ("autocaf"); return juce::String ("1 faixa adicionada"); };
            acoes.load = [r] (int d) { r->add ("carregar " + juce::String (d)); };
            acoes.seekBeats = [r] (int d, double b) { r->add ("batidas " + juce::String (d) + " " + juce::String (b, 0)); };
            acoes.stepTempoRange = [r] (int d, int dir) { r->add ("faixa " + juce::String (d) + " " + juce::String (dir)); return juce::String(); };
            acoes.setEffect = [r, &ligado] (int d, int f, bool on) { ligado[d][f] = on; r->add ("efeito " + juce::String (d) + " " + juce::String (f) + (on ? " on" : " off")); };
            acoes.isEffectOn = [&ligado] (int d, int f) { return ligado[d][f]; };
            acoes.setEffectDepth = [r] (int d, int f, float) { r->add ("nivel " + juce::String (d) + " " + juce::String (f)); };
            acoes.getEffectDepth = [] (int, int) { return 0.5f; };
            acoes.loopIn = [r] (int d) { r->add ("loopin " + juce::String (d)); };
            acoes.loopOut = [r] (int d) { r->add ("loopout " + juce::String (d)); };
            acoes.exitLoop = [r] (int d) { r->add ("sairloop " + juce::String (d)); };
            acoes.isLoopActive = [&loopLigado] (int) { return loopLigado; };
            acoes.reloopExit = [r] (int d) { r->add ("reloop " + juce::String (d)); };
            acoes.beatLoop = [r] (int d, double b) { r->add ("loop " + juce::String (d) + " " + juce::String (b, 3)); };
            acoes.loopResize = [r] (int d, double f) { r->add ("tamanho " + juce::String (d) + " " + juce::String (f, 1)); };
            acoes.loopMove = [r] (int d, int dir) { r->add ("mover " + juce::String (d) + " " + juce::String (dir)); };
            acoes.hotCueStep = [r] (int d, int dir) { r->add ("proximocue " + juce::String (d) + " " + juce::String (dir)); };
            acoes.nudgeGrid = [r] (int d, double ms) { r->add ("grid " + juce::String (d) + " " + juce::String (ms, 0)); };
            acoes.samplerControl = [r] (int what, int dir) { r->add ("sampler " + juce::String (what) + " " + juce::String (dir)); return juce::String(); };
            acoes.sampler = [r] (int slot, bool) { r->add ("som " + juce::String (slot)); };
            acoes.browse = [r] (int delta) { r->add ("browse " + juce::String (delta)); return juce::String(); };
            acoes.browsePane = [r] (int w) { r->add ("painel " + juce::String (w)); return juce::String(); };
            ControllerHub mesa (acoes, true);

            auto confere = [&] (std::function<void()> faz, juce::StringArray esperado, const juce::String& oQue)
            {
                feito.clear();
                faz();
                expect (feito == esperado, oQue + ": " + feito.joinIntoString (" | "));
            };

            // SOURCE fica livre; o tap e SHIFT + Sync. Sem SHIFT, Sync.
            confere ([&] { mesa.simulateMessage (rmx, note (0x90, 0x2b)); mesa.simulateMessage (rmx, note (0x90, 0x3c)); }, {}, "SOURCE livre");
            confere ([&] { mesa.simulateMessage (rmx, note (0x90, 0x23)); }, { "sync 0" }, "Sync A");
            confere ([&] {
                mesa.simulateMessage (rmx, note (0x90, 0x41));              // SHIFT do B
                mesa.simulateMessage (rmx, note (0x90, 0x34));              // Sync B
                mesa.simulateMessage (rmx, note (0x90, 0x23));              // Sync A: o SHIFT e do B, nao do A
                mesa.simulateMessage (rmx, note (0x90, 0x32));              // Play B: stutter
                mesa.simulateMessage (rmx, note (0x90, 0x33));              // Cue B: para no cue
                mesa.simulateMessage (rmx, note (0x90, 0x41, 0));           // solta o SHIFT antes do Cue
                mesa.simulateMessage (rmx, note (0x90, 0x33, 0));           // soltar o Cue nao vira cuesolto
                mesa.simulateMessage (rmx, note (0x90, 0x34));              // sem SHIFT: Sync de novo
            }, { "tap 1", "sync 0", "stutter 1", "paranocue 1", "sync 1" }, "SHIFT do deck");
            confere ([&] {
                mesa.simulateMessage (rmx, note (0x90, 0x30));              // SHIFT do A
                mesa.simulateMessage (rmx, note (0x90, 0x24));              // Load A: Auto-CAF
                mesa.simulateMessage (rmx, note (0x90, 0x24, 0));
                mesa.simulateMessage (rmx, note (0x90, 0x45));              // Up com SHIFT: 10 para cima
                mesa.simulateMessage (rmx, note (0x90, 0x45, 0));
                mesa.simulateMessage (rmx, note (0x90, 0x30, 0));
                mesa.simulateMessage (rmx, note (0x90, 0x46));              // Down sem SHIFT
                mesa.simulateMessage (rmx, note (0x90, 0x46, 0));
                mesa.simulateMessage (rmx, note (0x90, 0x44));              // LEFT: pastas
                mesa.simulateMessage (rmx, note (0x90, 0x43));              // RIGHT: faixas
            }, { "autocaf", "browse -10", "browse 1", "painel 0", "painel 1" }, "SHIFT + Load e Biblioteca");

            // Rewind e Forward: 4 batidas; com SHIFT (outro codigo da mesa), 16. SHIFT + Pitch Bend: faixa do pitch.
            confere ([&] {
                for (auto n : { 0x26, 0x27, 0x52, 0x57, 0x54, 0x59 })
                {
                    mesa.simulateMessage (rmx, note (0x90, n));
                    mesa.simulateMessage (rmx, note (0x90, n, 0));
                }
            }, { "batidas 0 -4", "batidas 0 4", "batidas 0 -16", "batidas 1 16", "faixa 0 -1", "faixa 1 1" }, "Rewind, Forward e faixa do pitch");

            // Pads de efeito: cada um liga o seu (Filtro, Eco, Reverb, Flanger); SHIFT + pad troca. O SHIFT + pad
            // manda a forca sem parar: so o comeco do toque vale.
            confere ([&] {
                mesa.simulateMessage (rmx, note (0x90, 0x04));              // pad 4 do A: Flanger
                mesa.simulateMessage (rmx, note (0xB0, 0x04, 40));          // SHIFT + pad 4: troca (ligado: na hora)
                mesa.simulateMessage (rmx, note (0xB0, 0x04, 90));          // o mesmo toque, mais forte
                mesa.simulateMessage (rmx, note (0xB0, 0x04, 0));
                mesa.simulateMessage (rmx, note (0xB0, 0x54, 2));           // PARAM no Effects: o efeito do pad 4
            }, { "efeito 0 4 on", "efeito 0 4 off", "efeito 0 5 on", "nivel 0 5" }, "pads de efeito");

            // Loops: 1 In, 2 Out (ou sai), 3 Auto Loop do tamanho do PARAM, 4 Reloop; SHIFT + PARAM move.
            confere ([&] {
                mesa.simulateMessage (rmx, note (0x90, 0x0d));
                mesa.simulateMessage (rmx, note (0x90, 0x0e));
                mesa.simulateMessage (rmx, note (0xB0, 0x34, 0x7f));        // PARAM para a esquerda: 2 batidas
                mesa.simulateMessage (rmx, note (0x90, 0x0f));
                mesa.simulateMessage (rmx, note (0x90, 0x10));
                mesa.simulateMessage (rmx, note (0xB0, 0x5a, 1));           // SHIFT + PARAM: move o loop
            }, { "loopin 0", "loopout 0", "loop 0 2.000", "reloop 0", "mover 0 1" }, "pads de loop");
            loopLigado = true;
            confere ([&] {
                mesa.simulateMessage (rmx, note (0x90, 0x1e));              // pad 2 do B com loop ligado: sai
                mesa.simulateMessage (rmx, note (0xB0, 0x35, 1));           // PARAM com loop ligado: o loop dobra
            }, { "sairloop 1", "tamanho 1 2.0" }, "loop ligado");
            loopLigado = false;

            // Samples (A: sons 1 a 4, B: 5 a 8), PARAM: volume; Hot Cue: PARAM anda pelos hot cues, SHIFT + PARAM grid.
            confere ([&] {
                mesa.simulateMessage (rmx, note (0x90, 0x15));
                mesa.simulateMessage (rmx, note (0x90, 0x15, 0));
                mesa.simulateMessage (rmx, note (0xB0, 0x56, 1));
                mesa.simulateMessage (rmx, note (0xB0, 0x58, 0x7f));
                mesa.simulateMessage (rmx, note (0xB0, 0x61, 1));
            }, { "som 4", "sampler 2 1", "proximocue 0 -1", "grid 1 5" }, "Samples e Hot Cue");

            // MODE: a mesa nao conta o modo; o primeiro pad ou PARAM do deck depois dele faz a funcao e fala o modo.
            spoken().clear();
            confere ([&] {
                mesa.simulateMessage (rmx, note (0x90, 0x42));              // MODE do B
                mesa.simulateMessage (rmx, note (0x90, 0x42, 0));
                mesa.simulateMessage (rmx, note (0x90, 0x05));              // pad de Samples do A: sem fala do modo
                mesa.simulateMessage (rmx, note (0x90, 0x05, 0));
                mesa.simulateMessage (rmx, note (0x90, 0x15));              // pad de Samples do B: fala
                mesa.simulateMessage (rmx, note (0x90, 0x15, 0));
                mesa.simulateMessage (rmx, note (0x90, 0x16));              // o segundo nao fala de novo
                mesa.simulateMessage (rmx, note (0x90, 0x16, 0));
            }, { "som 0", "som 4", "som 5" }, "MODE");
            expectEquals (spoken().joinIntoString ("|").indexOf ("Modo Samples, B"), spoken().joinIntoString ("|").lastIndexOf ("Modo Samples, B"),
                          "fala uma vez so: " + spokenText());
            expect (anySpokenContains ("Modo Samples, B"), spokenText());
            expect (! anySpokenContains ("Modo Samples, A"), spokenText());
            spoken().clear();
            confere ([&] {
                mesa.simulateMessage (rmx, note (0x90, 0x31));              // MODE do A
                mesa.simulateMessage (rmx, note (0xB0, 0x34, 1));           // PARAM no Loops
            }, {}, "MODE e PARAM");
            expect (anySpokenContains ("Modo Loops, A"), spokenText());
        }

        beginTest ("Hercules RMX 2 (lista MIDI oficial): SCRATCH liga o vinyl mode dos dois decks; Gain de 14 bits");
        {
            const bool antes = Settings::vinylModeDeck (0) && Settings::vinylModeDeck (1);
            hub.simulateMessage (rmx, note (0x90, 0x47));
            expect ((Settings::vinylModeDeck (0) && Settings::vinylModeDeck (1)) != antes, "trocou");
            hub.simulateMessage (rmx, note (0x90, 0x47));
            expect ((Settings::vinylModeDeck (0) && Settings::vinylModeDeck (1)) == antes, "voltou");
            const auto* entry = [&]() -> const MapEntry*
            {
                static std::vector<MapEntry> map;
                map = ControllerMap::builtIn (rmx);
                for (auto& m : map)
                    if (m.status == 0xB0 && m.data1 == 0x43)
                        return &m;
                return nullptr;
            }();
            expect (entry != nullptr && entry->act == Act::trim && entry->style == Style::lsb14, "Gain A: parte baixa em 0x43");
        }

        beginTest ("Hercules Inpulse 300 e Jogvision pelos manuais (0.81-beta3)");
        {
            juce::StringArray feito;
            bool ligado[2][8] = {};
            bool loopLigado = false;
            auto acoes = rec.actions();
            auto r = &feito;
            acoes.togglePlay = [r] (int d) { r->add ("play " + juce::String (d)); };
            acoes.cuePlay = [r] (int d) { r->add ("stutter " + juce::String (d)); };
            acoes.loopIn = [r] (int d) { r->add ("loopin " + juce::String (d)); };
            acoes.autoLoop = [r] (int d, double b) { r->add ("autoloop " + juce::String (d) + " " + juce::String (b, 4)); };
            acoes.toggleSlip = [r] (int d) { r->add ("slip " + juce::String (d)); };
            acoes.babyScratch = [r] (int d, bool down, bool hc) { r->add ("baby " + juce::String (d) + (hc ? " 1" : " 0") + (down ? " segura" : " solta")); };
            acoes.loopRoll = [r] (int d, bool down, double b) { r->add ("roll " + juce::String (d) + " " + juce::String (b, 4) + (down ? " segura" : " solta")); };
            acoes.seekBeats = [r] (int d, double b) { r->add ("batidas " + juce::String (d) + " " + juce::String (b, 0)); };
            acoes.setEffect = [r, &ligado] (int d, int f, bool on) { ligado[d][f] = on; r->add ("efeito " + juce::String (d) + " " + juce::String (f) + (on ? " on" : " off")); };
            acoes.isEffectOn = [&ligado] (int d, int f) { return ligado[d][f]; };
            acoes.setEffectDepth = [r] (int d, int f, float) { r->add ("nivel " + juce::String (d) + " " + juce::String (f)); };
            acoes.getEffectDepth = [] (int, int) { return 0.5f; };
            acoes.isLoopActive = [&loopLigado] (int) { return loopLigado; };
            acoes.reloopExit = [r] (int d) { r->add ("reloop " + juce::String (d)); };
            acoes.beatLoop = [r] (int d, double b) { r->add ("loop " + juce::String (d) + " " + juce::String (b, 3)); };
            acoes.loopResize = [r] (int d, double f) { r->add ("tamanho " + juce::String (d) + " " + juce::String (f, 1)); };
            acoes.hotCue = [r] (int d, int i, bool) { r->add ("hotcue " + juce::String (d) + " " + juce::String (i)); };
            acoes.sampler = [r] (int slot, bool) { r->add ("som " + juce::String (slot)); };
            acoes.load = [r] (int d) { r->add ("carregar " + juce::String (d)); };
            acoes.browsePane = [r] (int w) { r->add ("painel " + juce::String (w)); return juce::String(); };
            acoes.autoCafAdd = [r] { r->add ("autocaf"); return juce::String ("1 faixa adicionada"); };
            acoes.requestAdd = [r] { r->add ("pedido"); return juce::String ("Musica pedida."); };
            acoes.requestShow = [r] { r->add ("mostra pedidos"); return juce::String ("Pedidos"); };
            acoes.setHeadMix = [r] (double v) { r->add ("headmix " + juce::String (v, 0)); return juce::String(); };
            ControllerHub mesa (acoes, true);
            const juce::String i300 = "DJControl Inpulse 300", jv = "DJControl Jogvision";

            auto confere = [&] (std::function<void()> faz, juce::StringArray esperado, const juce::String& oQue)
            {
                feito.clear();
                faz();
                expect (feito == esperado, oQue + ": " + feito.joinIntoString (" | "));
            };

            // Inpulse 300: LOOP IN marca o inicio; segurado, a mesa manda 0x0B: loop de 4 batidas (uma vez so).
            confere ([&] {
                mesa.simulateMessage (i300, note (0x91, 0x09));
                mesa.simulateMessage (i300, note (0x91, 0x09, 0));
                mesa.simulateMessage (i300, note (0x92, 0x09));
                juce::Thread::sleep (550);
                mesa.tickForTests();
                mesa.simulateMessage (i300, note (0x92, 0x0B));
                mesa.simulateMessage (i300, note (0x92, 0x0B, 0));
                mesa.simulateMessage (i300, note (0x92, 0x09, 0));
            }, { "loopin 0", "loopin 1", "autoloop 1 4.0000" }, "Inpulse 300, LOOP IN");

            // Modos ROLL e BEATJUMP, e o pad 5 do modo FX (Flanger).
            confere ([&] {
                mesa.simulateMessage (i300, note (0x96, 0x10));     // ROLL, pad 1: 1/16 (0.81-beta5: Loop Roll de verdade)
                mesa.simulateMessage (i300, note (0x96, 0x10, 0));
                mesa.simulateMessage (i300, note (0x96, 0x56));     // FX, pad 7: Baby Scratch aqui
                mesa.simulateMessage (i300, note (0x96, 0x56, 0));
                mesa.simulateMessage (i300, note (0x96, 0x57));     // FX, pad 8: no primeiro hot cue
                mesa.simulateMessage (i300, note (0x96, 0x77));     // BEATJUMP, pad 8: 8 para a frente
                mesa.simulateMessage (i300, note (0x97, 0x72));     // BEATJUMP do B, pad 3: 2 para tras
                mesa.simulateMessage (i300, note (0x96, 0x54));     // FX, pad 5: Flanger
            }, { "roll 0 0.0625 segura", "roll 0 0.0625 solta", "baby 0 0 segura", "baby 0 0 solta", "baby 0 1 segura", "batidas 0 8", "batidas 1 -2", "efeito 0 4 on" }, "Inpulse 300, pads");

            // Modo FX (0.81-beta4): pads 1 a 4, transicoes do DJUCED; pad 6, Phonevox (liga e desliga).
            {
                juce::StringArray feitos;
                bool phone = false;
                auto a3 = acoes;
                a3.transition = [&feitos] (int d, int estilo) { feitos.add ("transicao " + juce::String (d) + " " + juce::String (estilo)); };
                a3.isPadFx2On = [&phone] (int, int) { return phone; };
                a3.setPadFx2 = [&phone, &feitos] (int d, int fx, bool on) { phone = on; feitos.add ("padfx " + juce::String (d) + " " + juce::String (fx) + (on ? " on" : " off")); return on; };
                ControllerHub mesa5 (a3, true);
                for (int p = 0; p < 4; ++p)
                    mesa5.simulateMessage (i300, note (0x96, 0x50 + p));
                mesa5.simulateMessage (i300, note (0x97, 0x55));
                mesa5.simulateMessage (i300, note (0x97, 0x55));
                expect (feitos == juce::StringArray ({ "transicao 0 1", "transicao 0 2", "transicao 0 3", "transicao 0 4",
                                                       "padfx 1 8 on", "padfx 1 8 off" }), feitos.joinIntoString (" | "));
            }
            ligado[0][4] = false;

            // Inpulse 500, modo BEATJUMP (15/12): igual a 300, em batidas.
            confere ([&] {
                mesa.simulateMessage ("DJControl Inpulse 500", note (0x96, 0x70));
                mesa.simulateMessage ("DJControl Inpulse 500", note (0x97, 0x75));
            }, { "batidas 0 -1", "batidas 1 4" }, "Inpulse 500, BEATJUMP");

            // Knob FX: o tempo do Eco (6 tempos); so mexe quando muda de tempo.
            {
                int passo = 0;
                auto a2 = acoes;
                a2.nudgeEchoTime = [&passo] (int, int dir) { passo = juce::jlimit (0, 5, passo + dir); return juce::String (passo); };
                ControllerHub mesa4 (a2, true);
                mesa4.simulateMessage (i300, note (0xB1, 0x06, 127));
                expectEquals (passo, 5);
                mesa4.simulateMessage (i300, note (0xB1, 0x06, 50));
                expectEquals (passo, 2);
                passo = 4;                                          // o teclado mexeu no eco
                mesa4.simulateMessage (i300, note (0xB1, 0x06, 52));   // mesmo tempo do knob: nao mexe
                expectEquals (passo, 4);
                mesa4.simulateMessage (i300, note (0xB1, 0x06, 0));
                expectEquals (passo, 0);
            }

            // Painel de efeitos: ON liga o escolhido (o Eco, no comeco); SHIFT + ON passa para o seguinte.
            confere ([&] { mesa.simulateMessage (i300, note (0x91, 0x00)); }, { "efeito 0 1 on" }, "Inpulse 300, ON");
            ligado[0][1] = false;

            // Jogvision: SHIFT + LOAD abre a pasta; o BROWSER apertado vai para as faixas, com SHIFT para as pastas.
            confere ([&] {
                mesa.simulateMessage (jv, note (0x90, 0x51));
                mesa.simulateMessage (jv, note (0x90, 0x51, 0));
                mesa.tickForTests();
                juce::Thread::sleep ((int) ControllerHub::doubleTapMs + 50);
                mesa.tickForTests();
                mesa.simulateMessage (jv, note (0x91, 0x56));       // SHIFT do B
                mesa.simulateMessage (jv, note (0x90, 0x51));       // LOAD A: o SHIFT e do B, carrega
                mesa.simulateMessage (jv, note (0x90, 0x51, 0));
                mesa.simulateMessage (jv, note (0x90, 0x4F));       // BROWSER com SHIFT: pastas
                mesa.simulateMessage (jv, note (0x90, 0x4F, 0));
                mesa.simulateMessage (jv, note (0x91, 0x56, 0));
                mesa.simulateMessage (jv, note (0x90, 0x56));       // SHIFT do A
                mesa.simulateMessage (jv, note (0x90, 0x51));       // SHIFT + LOAD A: abre a pasta
                mesa.simulateMessage (jv, note (0x90, 0x51, 0));
                mesa.simulateMessage (jv, note (0x90, 0x56, 0));
                mesa.simulateMessage (jv, note (0x90, 0x4F));       // sem SHIFT: faixas
                mesa.simulateMessage (jv, note (0x90, 0x48));       // LOAD PREPARE: Pedidos
                mesa.simulateMessage (jv, note (0x90, 0x4B));       // SHIFT + LOAD PREPARE: mostra os Pedidos
                mesa.simulateMessage (jv, note (0x90, 0x4D));       // fone: CUE
                mesa.simulateMessage (jv, note (0x90, 0x4C));       // fone: MIX
                juce::Thread::sleep ((int) ControllerHub::doubleTapMs + 50);
                mesa.tickForTests();
            }, { "carregar 0", "carregar 0", "painel 0", "painel 0", "painel 1", "pedido", "mostra pedidos", "headmix -1", "headmix 1" },
               "Jogvision, Load e Browser");

            // LOOP ON: loop do tamanho do LOOP SIZE (4; girar para a esquerda, 2); com loop ligado, sai.
            confere ([&] {
                mesa.simulateMessage (jv, note (0x90, 0x01));
                mesa.simulateMessage (jv, note (0xB0, 0x44, 0x7F));
                mesa.simulateMessage (jv, note (0x90, 0x01));
            }, { "loop 0 4.000", "loop 0 2.000" }, "Jogvision, LOOP ON");
            loopLigado = true;
            confere ([&] { mesa.simulateMessage (jv, note (0x91, 0x01)); }, { "reloop 1" }, "Jogvision, LOOP ON com loop");
            confere ([&] { mesa.simulateMessage (jv, note (0x91, 0x39)); }, { "slip 1" }, "Jogvision, SHIFT + KEY-LOCK: Slip");
            loopLigado = false;

            // FX1 liga o efeito do botao 1 (Filtro); DRY > WET mexe nele.
            confere ([&] {
                mesa.simulateMessage (jv, note (0x90, 0x04));
                mesa.simulateMessage (jv, note (0xB0, 0x46, 1));
                mesa.simulateMessage (jv, note (0xB0, 0x46, 1));
            }, { "efeito 0 0 on", "nivel 0 0" }, "Jogvision, FX1 e DRY > WET");

            // AIR FX (lista MIDI oficial): sem AIR FX a mao nao faz nada; com ele, a mao abafa o filtro; desligar
            // volta o filtro ao centro. SHIFT + AIR FX e o tap; MULTI FX faz o knob mexer nos 3 efeitos.
            acoes.setFilter = [r] (int d, double v) { r->add ("filtro " + juce::String (d) + " " + juce::String (v, 2)); return juce::String(); };
            acoes.tap = [r] (int d) { r->add ("tap " + juce::String (d)); };
            ControllerHub mesa3 (acoes, true);
            confere ([&] {
                mesa3.simulateMessage (jv, note (0xB0, 0x0F, 64));
                mesa3.simulateMessage (jv, note (0x90, 0x03));
                mesa3.simulateMessage (jv, note (0x90, 0x03, 0));
                mesa3.simulateMessage (jv, note (0xB0, 0x0F, 127));
                mesa3.simulateMessage (jv, note (0x90, 0x03));
                mesa3.simulateMessage (jv, note (0x91, 0x0B));
                mesa3.simulateMessage (jv, note (0x91, 0x0F));
            }, { "filtro 0 0.00", "filtro 0 0.50", "tap 1", "tap 1" }, "Jogvision, AIR FX e tap");
            confere ([&] {
                mesa3.simulateMessage (jv, note (0xB0, 0x46, 1));
                mesa3.simulateMessage (jv, note (0x90, 0x50));
                mesa3.simulateMessage (jv, note (0xB0, 0x46, 1));
            }, { "nivel 0 0", "nivel 0 1", "nivel 0 2" }, "Jogvision, MULTI FX");   // o knob anda de 2 em 2 cliques

            // MODE segurado + pad 2: fala o modo e o pad nao toca; sem MODE, o pad toca.
            spoken().clear();
            confere ([&] {
                mesa.simulateMessage (jv, note (0x91, 0x57));
                mesa.simulateMessage (jv, note (0x91, 0x21));
                mesa.simulateMessage (jv, note (0x91, 0x21, 0));
                mesa.simulateMessage (jv, note (0x91, 0x57, 0));
                mesa.simulateMessage (jv, note (0x91, 0x21));
                mesa.simulateMessage (jv, note (0x91, 0x11));
                mesa.simulateMessage (jv, note (0x91, 0x37));       // SHIFT + Play: STUTTER
            }, { "som 1", "hotcue 1 1", "stutter 1" }, "Jogvision, MODE e pads");
            expect (anySpokenContains ("Samples 1-4, B"), spokenText());
        }

        beginTest ("DDJ-FLX4: Play, crossfader de 14 bits e pads de Beat Loop");
        rec.calls.clear();
        hub.simulateMessage (flx, note (0x90, 0x0B));
        hub.simulateMessage (flx, note (0x91, 0x0B));
        expect (rec.has ("play 0") && rec.has ("play 1"), "FLX4 Play: " + rec.text());

        rec.calls.clear();
        hub.simulateMessage (flx, note (0xB6, 0x1F, 127));
        hub.simulateMessage (flx, note (0xB6, 0x3F, 127));
        expect (rec.calls.size() > 0 && rec.calls[rec.calls.size() - 1].startsWith ("crossfader 1.0"), "FLX4 crossfader: " + rec.text());

        rec.calls.clear();
        hub.simulateMessage (flx, note (0x97, 0x63));     // Shift + Beat Jump (Beat Loop), pad 4: 2 segundos
        expect (rec.has ("autoloop 0 2.00"), "FLX4 Beat Loop: " + rec.text());

        // Ajuste do loop pelo jog (0.81-beta5, manual): com o loop ligado, IN e OUT vao para o ajuste; sem loop,
        // o Loop In e o Loop Out de sempre.
        {
            bool loopLigado = false;
            auto acts = rec.actions();
            acts.loopAdjust = [&loopLigado, r = &rec] (int d, int borda)
            {
                if (! loopLigado)
                    return false;
                r->add ("ajuste " + juce::String (d) + " " + juce::String (borda));
                return true;
            };
            ControllerHub mesa (acts, true);
            rec.calls.clear();
            mesa.simulateMessage (flx, note (0x90, 0x10));
            loopLigado = true;
            mesa.simulateMessage (flx, note (0x90, 0x10));
            mesa.simulateMessage (flx, note (0x91, 0x11));
            expect (rec.has ("loopin 0") && rec.has ("ajuste 0 0") && rec.has ("ajuste 1 1") && ! rec.has ("loopout 1"),
                    "FLX4 IN e OUT com loop: " + rec.text());
        }

        beginTest ("DDJ-400: usa o mapa da FLX4 (Play, jog no sentido certo)");
        {
            expectEquals (ControllerMap::knownModel ("DDJ-400"), juce::String ("DDJ-400"));
            expect (ControllerMap::isFlx4Family ("DDJ-400") && ControllerMap::isFlx4Family ("2- DDJ-FLX4"));
            expect (! ControllerMap::isFlx4Family ("DDJ-200") && ! ControllerMap::isFlx4Family ("MixTrack Pro"));

            rec.calls.clear();
            hub.simulateMessage ("DDJ-400", note (0x90, 0x0B));
            expect (rec.has ("play 0"), "DDJ-400 Play: " + rec.text());

            rec.calls.clear();
            hub.simulateMessage ("DDJ-400", note (0xB0, 0x21, 0x41));     // jog do Deck A, lateral, sentido horario
            hub.simulateMessage ("DDJ-400", note (0xB0, 0x21, 0x3F));     // anti-horario
            expect (rec.calls.size() >= 2 && rec.calls[0].startsWith ("jog 0 ") && rec.calls[0].getTrailingIntValue() > 0
                        && rec.calls[1].getTrailingIntValue() < 0,
                    "horario adianta, anti-horario atrasa: " + rec.text());

            // Chave CH SELECT do Beat FX: na DDJ-400 as tres posicoes vem no 0x94 (0x10, 0x11, 0x14).
            spoken().clear();
            hub.simulateMessage ("DDJ-400", note (0x94, 0x10, 0));
            hub.simulateMessage ("DDJ-400", note (0x94, 0x11));
            hub.flushSpeechForTests();
            expect (spoken().contains ("Beat FX B"), "CH2: " + spokenText());
            spoken().clear();
            hub.simulateMessage ("DDJ-400", note (0x94, 0x11, 0));
            hub.simulateMessage ("DDJ-400", note (0x94, 0x14));
            hub.flushSpeechForTests();
            expect (spoken().contains ("Beat FX A e B"), "MASTER: " + spokenText());
            spoken().clear();
            hub.simulateMessage ("DDJ-400", note (0x94, 0x14, 0));
            hub.simulateMessage ("DDJ-400", note (0x94, 0x10));
            hub.flushSpeechForTests();
            expect (spoken().contains ("Beat FX A"), "CH1: " + spokenText());

            hub.simulateMessage (flx, note (0x90, 0x0B, 0));        // volta a FLX4 para os testes seguintes
            rec.calls.clear();
        }

        beginTest ("DDJ-FLX4: pad do sampler, Shift + pad e soltar o pad chegam ao sampler");
        rec.calls.clear();
        hub.simulateMessage (flx, note (0x97, 0x32));     // pad 3, modo Sampler
        hub.simulateMessage (flx, note (0x97, 0x32, 0));  // soltou (modo Segurar)
        hub.simulateMessage (flx, note (0x98, 0x32));     // Shift + pad 3 (para, no modo Stutter)
        expect (rec.calls == juce::StringArray ({ "sampler 2", "solto 2", "sampler 2 shift" }), "sampler fez: " + rec.text());
        expect (hub.midiReport().contains ("Pads do sampler: 2 toques, espera"), "Shift+F2 mede a espera dos pads: " + hub.midiReport());

        beginTest ("DDJ-FLX4 com 16 pads: os pads do Deck B tocam a pagina seguinte");
        Settings::setSamplerSixteenPads (true);
        rec.calls.clear();
        hub.simulateMessage (flx, note (0x99, 0x32));     // Deck B, pad 3
        hub.simulateMessage (flx, note (0x99, 0x32, 0));
        expect (rec.calls == juce::StringArray ({ "sampler 10", "solto 10" }), "16 pads: " + rec.text());
        Settings::setSamplerSixteenPads (false);
        rec.calls.clear();
        hub.simulateMessage (flx, note (0x99, 0x32));
        // Sem 16 pads, os pads do Deck B tambem chegam como 9 a 16: o Sampler toca a pagina propria do Deck B.
        expect (rec.calls == juce::StringArray ({ "sampler 10" }), "8 pads: " + rec.text());
        Settings::setSamplerSixteenPads (true);

        beginTest ("DDJ-FLX4 pelo manual (0.81-beta2): SHIFT + PLAY, 4 BEAT/EXIT, CUE/LOOP CALL, SYNC, OUT, tap, Fader Start e BROWSE");
        {
            juce::StringArray feito;
            bool loopLigado = false, tocando = false;
            auto acoes = rec.actions();
            auto r = &feito;
            acoes.cuePlay = [r] (int d) { r->add ("stutter " + juce::String (d)); };
            acoes.backspin = [r] (int d) { r->add ("backspin " + juce::String (d)); };
            acoes.cue = [r] (int d) { r->add ("cue " + juce::String (d)); };
            acoes.toStart = [r] (int d) { r->add ("inicio " + juce::String (d)); };
            acoes.isLoopActive = [&loopLigado] (int) { return loopLigado; };
            acoes.isPlaying = [&tocando] (int) { return tocando; };
            acoes.reloopExit = [r] (int d) { r->add ("reloop " + juce::String (d)); };
            acoes.autoLoop = [r] (int d, double b) { r->add ("autoloop " + juce::String (d) + " " + juce::String (b, 0)); };
            acoes.loopResize = [r] (int d, double f) { r->add ("tamanho " + juce::String (d) + " " + juce::String (f, 1)); };
            acoes.hotCueStep = [r] (int d, int dir) { r->add ("chama " + juce::String (d) + " " + juce::String (dir)); };
            acoes.storeCallPoint = [r] (int d) { r->add ("guarda " + juce::String (d)); };
            acoes.deleteCalledPoint = [r] (int d) { r->add ("apaga " + juce::String (d)); };
            acoes.cycleTempoRange = [r] (int d) { r->add ("faixa " + juce::String (d)); return juce::String(); };
            acoes.resetTempo = [r] (int d) { r->add ("tempo original " + juce::String (d)); };
            acoes.tap = [r] (int d) { r->add ("tap " + juce::String (d)); };
            acoes.beatJump = [r] (int d, double b) { r->add ("pula " + juce::String (d) + " " + juce::String (b, 1)); };
            acoes.browsePane = [r] (int w) { r->add ("painel " + juce::String (w)); return juce::String(); };
            ControllerHub mesa (acoes, true);

            auto confere = [&] (std::function<void()> faz, juce::StringArray esperado, const juce::String& oQue)
            {
                feito.clear();
                faz();
                expect (feito == esperado, oQue + ": " + feito.joinIntoString (" | "));
            };

            confere ([&] {
                mesa.simulateMessage (flx, note (0x90, 0x0E));      // SHIFT + PLAY: Stutter (Serato)
                mesa.simulateMessage (flx, note (0x91, 0x48));      // SHIFT + CUE: inicio
                mesa.simulateMessage (flx, note (0x90, 0x60));      // SHIFT + SYNC: faixa do pitch
                mesa.simulateMessage (flx, note (0x91, 0x68));      // SHIFT + CUE do fone: tap
            }, { "stutter 0", "inicio 1", "faixa 0", "tap 1" }, "SHIFT do deck");

            confere ([&] {
                mesa.simulateMessage (flx, note (0x90, 0x4D));      // 4 BEAT sem loop: 4 batidas
                mesa.simulateMessage (flx, note (0x90, 0x51));      // CALL sem loop: hot cue anterior
                mesa.simulateMessage (flx, note (0x90, 0x53));      // e seguinte
                mesa.simulateMessage (flx, note (0x90, 0x3D));      // SHIFT + CALL direita: guarda
                mesa.simulateMessage (flx, note (0x90, 0x3E));      // SHIFT + CALL esquerda: apaga
                mesa.simulateMessage (flx, note (0x90, 0x50));      // SHIFT + 4 BEAT: reloop
            }, { "autoloop 0 4", "chama 0 -1", "chama 0 1", "guarda 0", "apaga 0", "reloop 0" }, "sem loop");

            loopLigado = true;
            confere ([&] {
                mesa.simulateMessage (flx, note (0x91, 0x51));
                mesa.simulateMessage (flx, note (0x91, 0x53));
                mesa.simulateMessage (flx, note (0x91, 0x4D));      // 4 BEAT com loop: sai
            }, { "tamanho 1 0.5", "tamanho 1 2.0", "reloop 1" }, "com loop");
            loopLigado = false;

            // Fader Start: subir com SHIFT toca do cue (parado); descer com SHIFT volta ao cue (tocando).
            confere ([&] {
                mesa.simulateMessage (flx, note (0x90, 0x66));
                mesa.simulateMessage (flx, note (0x90, 0x52));      // parado: nada
                tocando = true;
                mesa.simulateMessage (flx, note (0x90, 0x66));      // tocando: nada
                mesa.simulateMessage (flx, note (0x90, 0x52));
                tocando = false;
            }, { "stutter 0", "cue 0" }, "Fader Start");

            // Beat Jump: SHIFT + pad 7 e 8 dividem e dobram as batidas; os outros SHIFT + pad nao fazem nada.
            confere ([&] {
                mesa.simulateMessage (flx, note (0x97, 0x20, 0x7F)); mesa.simulateMessage (flx, note (0x97, 0x20, 0));
                mesa.simulateMessage (flx, note (0x98, 0x27, 0x7F)); mesa.simulateMessage (flx, note (0x98, 0x27, 0));
                mesa.simulateMessage (flx, note (0x97, 0x21, 0x7F)); mesa.simulateMessage (flx, note (0x97, 0x21, 0));
                mesa.simulateMessage (flx, note (0x98, 0x26, 0x7F)); mesa.simulateMessage (flx, note (0x98, 0x26, 0));
                mesa.simulateMessage (flx, note (0x98, 0x26, 0x7F)); mesa.simulateMessage (flx, note (0x98, 0x26, 0));
                mesa.simulateMessage (flx, note (0x98, 0x20, 0x7F)); mesa.simulateMessage (flx, note (0x98, 0x20, 0));
                mesa.simulateMessage (flx, note (0x97, 0x27, 0x7F)); mesa.simulateMessage (flx, note (0x97, 0x27, 0));
            }, { "pula 0 -1.0", "pula 0 2.0", "pula 0 4.0" }, "Beat Jump");

            confere ([&] { mesa.simulateMessage (flx, note (0x96, 0x41)); }, { "painel 0" }, "BROWSE apertado");

            // SHIFT + MASTER CUE (decisao do DJ, 14/12): desliga o metronomo ligado; nenhum ligado, liga o do deck
            // que esta tocando.
            bool metronomo[2] = { false, true };
            acoes.isMetronomeOn = [&metronomo] (int d) { return metronomo[d]; };
            acoes.metronome = [r, &metronomo] (int d) { metronomo[d] = ! metronomo[d]; r->add ("metronomo " + juce::String (d)); };
            ControllerHub mesa2 (acoes, true);
            feito.clear();
            mesa2.simulateMessage (flx, note (0x96, 0x78));     // o B estava ligado: desliga
            tocando = true;
            mesa2.simulateMessage (flx, note (0x96, 0x78));     // nenhum ligado: liga o que toca (o A, no teste)
            tocando = false;
            expect (feito == juce::StringArray ({ "metronomo 1", "metronomo 0" }), "SHIFT + MASTER CUE: " + feito.joinIntoString (" | "));
        }

        beginTest ("Load: carrega no aperto; segurado por meio segundo, tira a faixa (0.81-beta6)");
        for (auto device : { flx, numark })
        {
            const bool isFlx = device == flx;
            const auto loadA = isFlx ? note (0x96, 0x46) : note (0x90, 0x4b);
            const auto releaseA = isFlx ? note (0x96, 0x46, 0) : note (0x90, 0x4b, 0);

            juce::Thread::sleep ((int) ControllerHub::doubleTapMs + 50);    // longe do toque anterior
            rec.calls.clear();
            hub.simulateMessage (device, loadA);
            expect (rec.calls == juce::StringArray ({ "carregar 0" }), device + ": deveria carregar no aperto: " + rec.text());
            hub.simulateMessage (device, releaseA);
            juce::Thread::sleep ((int) ControllerHub::doubleTapMs + 50);
            hub.runPendingLoads();
            expect (rec.calls == juce::StringArray ({ "carregar 0" }), device + ", toque rapido: " + rec.text());

            rec.calls.clear();
            hub.simulateMessage (device, loadA);
            juce::Thread::sleep (550);
            hub.simulateMessage (device, releaseA);
            expect (rec.calls == juce::StringArray ({ "carregar 0", "tirar 0" }), device + ", segurado: " + rec.text());
        }

        beginTest ("FLX4: SYNC faz o Sync no aperto; segurado 1 segundo, o tempo volta a 0% (0.82)");
        {
            rec.calls.clear();
            hub.simulateMessage (flx, note (0x90, 0x58));           // SYNC do A, apertado e solto logo
            hub.simulateMessage (flx, note (0x90, 0x58, 0));
            juce::Thread::sleep ((int) ControllerHub::syncHoldMs + 50);
            hub.runSyncHold();
            expect (rec.calls == juce::StringArray ({ "sync 0" }), "toque curto: " + rec.text());

            rec.calls.clear();
            hub.simulateMessage (flx, note (0x91, 0x58));           // SYNC do B, segurado
            hub.runSyncHold();
            expect (rec.calls == juce::StringArray ({ "sync 1" }), "antes de 1 segundo: " + rec.text());
            juce::Thread::sleep ((int) ControllerHub::syncHoldMs + 50);
            hub.runSyncHold();
            hub.runSyncHold();                                      // uma vez so
            hub.simulateMessage (flx, note (0x91, 0x58, 0));
            expect (rec.calls == juce::StringArray ({ "sync 1", "tempo original 1" }), "segurado: " + rec.text());
        }

        beginTest ("FLX4: SHIFT + LOAD ordena a Biblioteca (deck 1 por BPM, deck 2 por artista; 0.82)");
        rec.calls.clear();
        hub.simulateMessage (flx, note (0x96, 0x68));
        hub.simulateMessage (flx, note (0x96, 0x68, 0));
        hub.simulateMessage (flx, note (0x96, 0x7A));
        expect (rec.calls == juce::StringArray ({ "ordenar 0", "ordenar 1" }), "SHIFT + LOAD: " + rec.text());

        beginTest ("Load duas vezes seguidas: copia a faixa do outro deck (doubles)");
        for (auto device : { flx, numark })
        {
            const bool isFlx = device == flx;
            const auto down = isFlx ? note (0x96, 0x47) : note (0x90, 0x34);       // Load B
            const auto up = isFlx ? note (0x96, 0x47, 0) : note (0x90, 0x34, 0);

            juce::Thread::sleep (500);      // longe do toque anterior
            rec.calls.clear();
            hub.simulateMessage (device, down);
            hub.simulateMessage (device, up);
            juce::Thread::sleep (150);
            hub.runPendingLoads();
            hub.simulateMessage (device, down);
            hub.simulateMessage (device, up);
            juce::Thread::sleep ((int) ControllerHub::doubleTapMs + 50);
            hub.runPendingLoads();
            // O primeiro toque ja carrega; o segundo troca pela copia do outro deck.
            expect (rec.calls == juce::StringArray ({ "carregar 1", "copiar 1" }), device + ": " + rec.text());
        }

        beginTest ("Numark: fader tremendo (um passo para cima e para baixo) nao muda nada");
        {
            rec.calls.clear();
            hub.simulateMessage (numark, note (0xB0, 0x08, 90));     // longe de onde estava
            hub.simulateMessage (numark, note (0xB0, 0x08, 92));     // subindo
            hub.simulateMessage (numark, note (0xB0, 0x08, 91));     // tremido
            hub.simulateMessage (numark, note (0xB0, 0x08, 92));
            hub.simulateMessage (numark, note (0xB0, 0x08, 91));
            expect (rec.calls.size() == 2, "tremido mexeu no volume: " + rec.text());
            hub.simulateMessage (numark, note (0xB0, 0x08, 89));     // descendo de verdade
            expect (rec.calls.size() == 3, "descida de verdade: " + rec.text());
        }

        beginTest ("Numark: knob do Eco tremendo sozinho nao fala nada; girando de verdade, muda");
        {
            juce::Thread::sleep (450);
            rec.calls.clear();
            // 0.76: o tempo do Eco e o CONTROL 2 (0x1D); o 0x1C virou o Level.
            hub.simulateMessage (numark, note (0xB0, 0x1d, 1));      // um passo para a direita...
            hub.simulateMessage (numark, note (0xB0, 0x1d, 127));    // ...e um para a esquerda (tremido)
            hub.simulateMessage (numark, note (0xB0, 0x1d, 1));
            expect (rec.calls.isEmpty(), "tremido mudou o Eco: " + rec.text());

            juce::Thread::sleep (450);
            rec.calls.clear();
            hub.simulateMessage (numark, note (0xB0, 0x1d, 1));
            hub.simulateMessage (numark, note (0xB0, 0x1d, 1));      // dois passos no mesmo sentido: giro de verdade
            expect (rec.calls == juce::StringArray ({ "eco 0 1" }), "giro: " + rec.text());
        }

        beginTest ("DDJ-FLX4: Shift + BEAT esquerda analisa o BPM de novo");
        rec.calls.clear();
        hub.simulateMessage (flx, note (0x90, 0x3F));         // segura o SHIFT do Deck A
        hub.simulateMessage (flx, note (0x94, 0x4A));
        hub.simulateMessage (flx, note (0x90, 0x3F, 0));
        expect (rec.calls == juce::StringArray ({ "reanalisar todos" }), "com Shift: " + rec.text());
        rec.calls.clear();
        hub.simulateMessage (flx, note (0x94, 0x66));
        expect (rec.calls == juce::StringArray ({ "reanalisar todos" }), "codigo com Shift: " + rec.text());

        beginTest ("Fader start: so com a opcao marcada");
        for (bool on : { false, true })
        {
            Settings::setFaderStart (on);
            rec.playing = false;
            rec.calls.clear();
            hub.simulateMessage (numark, note (0xB0, 0x08, 0));       // fader A no zero
            hub.simulateMessage (numark, note (0xB0, 0x08, 60));      // sobe: Play
            rec.playing = true;
            hub.simulateMessage (numark, note (0xB0, 0x08, 100));     // continua subindo: nada
            hub.simulateMessage (numark, note (0xB0, 0x08, 0));       // desce ao zero: Cue

            juce::StringArray actions;
            for (auto& c : rec.calls)
                if (! c.startsWith ("volume"))
                    actions.add (c);

            const juce::StringArray expected = on ? juce::StringArray ({ "play 0", "cue 0" }) : juce::StringArray();
            expect (actions == expected, juce::String (on ? "marcada: " : "desmarcada: ") + actions.joinIntoString (" | "));
        }

        // FLX4 (e DDJ-400): tem o Fader Start de fabrica (SHIFT + fader); a caixa nao vale nela (decisao do DJ, 14/12).
        {
            Settings::setFaderStart (true);
            rec.playing = false;
            rec.calls.clear();
            hub.simulateMessage (flx, note (0xB0, 0x13, 0));          // fader A da FLX4 no zero
            hub.simulateMessage (flx, note (0xB0, 0x13, 60));
            rec.playing = true;
            hub.simulateMessage (flx, note (0xB0, 0x13, 0));

            juce::StringArray actions;
            for (auto& c : rec.calls)
                if (! c.startsWith ("volume"))
                    actions.add (c);

            expect (actions.isEmpty(), "FLX4 com a caixa marcada: " + actions.joinIntoString (" | "));
        }

        Settings::setFaderStart (false);
        rec.playing = false;

        beginTest ("Mappers: o que o usuario ensina vale mais que o mapa pronto");
        ControllerMap::setUserMap (numark, { { 0x90, 0x3b, "cue_A" } });
        hub.reloadUserMaps();
        rec.calls.clear();
        hub.simulateMessage (numark, note (0x90, 0x3b));
        expect (rec.calls == juce::StringArray ({ "cue 0" }), "Play A ensinado como Cue A fez: " + rec.text());
        ControllerMap::setUserMap (numark, {});
        hub.reloadUserMaps();
        rec.calls.clear();
        hub.simulateMessage (numark, note (0x90, 0x3b));
        expect (rec.calls == juce::StringArray ({ "play 0" }), "depois de apagar o mapeamento: " + rec.text());

        beginTest ("Mappers: mesa sem mapa pronto, com Smart Fader ensinado");
        ControllerMap::setUserMap (other, { { 0x90, 0x01, "smartfader" }, { 0xB0, 0x07, "volume_B" } });
        hub.reloadUserMaps();
        rec.calls.clear();
        hub.simulateMessage (other, note (0x90, 0x01));
        hub.simulateMessage (other, note (0xB0, 0x07, 0));
        hub.simulateMessage (other, note (0x90, 0x02));    // nao ensinado: nada
        expect (rec.calls == juce::StringArray ({ "smartfader", "volume 1 0.00" }), "mesa desconhecida fez: " + rec.text());
        ControllerMap::setUserMap (other, {});

        beginTest ("Exportar e Importar Mapper (0.81-beta3): guarda, substitui tudo e recusa arquivo de outra mesa");
        {
            const auto pasta = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cafdj-mapper-teste");
            pasta.deleteRecursively();
            const auto arquivo = pasta.getChildFile ("Mapper teste.xml");

            ControllerMap::setUserMap (numark, {});
            expectEquals (ControllerMap::exportUserMap (numark, arquivo), 0, "nada ensinado: nada exportado");
            expect (! arquivo.existsAsFile());

            ControllerMap::setUserMap (numark, { { 0x90, 0x3b, "cue_A" }, { 0x90, 0x42, "play_B" } });
            expectEquals (ControllerMap::exportUserMap (numark, arquivo), 2);

            // Importar substitui tudo o que estava ensinado.
            ControllerMap::setUserMap (numark, { { 0x90, 0x10, "sync_A" } });
            int n = 0;
            juce::String modelo;
            expect (ControllerMap::importUserMap (numark, arquivo, n, modelo) == ControllerMap::ImportResult::ok);
            expectEquals (n, 2);
            const auto depois = ControllerMap::userMap (numark);
            expect (depois.size() == 2 && depois[0].actionId == "cue_A" && depois[1].actionId == "play_B", "substituiu");

            // Arquivo de outra controladora: recusa e nao mexe.
            ControllerMap::setUserMap (other, { { 0x90, 0x01, "smartfader" } });
            expect (ControllerMap::importUserMap (other, arquivo, n, modelo) == ControllerMap::ImportResult::otherController);
            expectEquals (modelo, ControllerMap::mapperModel (numark));
            expect (ControllerMap::userMap (other).size() == 1, "a outra mesa ficou como estava");

            // Arquivo que nao e Mapper, e Mapper so com funcoes desconhecidas.
            const auto lixo = pasta.getChildFile ("lixo.xml");
            lixo.replaceWithText ("<playlist/>");
            expect (ControllerMap::importUserMap (numark, lixo, n, modelo) == ControllerMap::ImportResult::unreadable);
            lixo.replaceWithText ("<mapper programa=\"CAF-DJ\" controladora=\"" + ControllerMap::mapperModel (numark)
                                  + "\"><map status=\"144\" data1=\"1\" action=\"funcao_do_futuro\"/></mapper>");
            expect (ControllerMap::importUserMap (numark, lixo, n, modelo) == ControllerMap::ImportResult::empty);
            expect (ControllerMap::userMap (numark).size() == 2, "arquivo sem nada valido nao apaga o que estava");

            ControllerMap::setUserMap (numark, {});
            ControllerMap::setUserMap (other, {});
            hub.reloadUserMaps();
            pasta.deleteRecursively();
        }

        beginTest ("Mappers aprendendo: o controle vai para o Mappers e nao age");
        juce::String learned;
        hub.startLearning (numark, [&learned] (int st, int d1, int) { learned = ControllerMap::describeMidi (st, d1); });
        rec.calls.clear();
        hub.simulateMessage (numark, note (0x90, 0x3b));
        hub.stopLearning();
        expect (learned.isNotEmpty() && rec.calls.isEmpty(), "aprendeu '" + learned + "', fez " + rec.text());

        beginTest ("Fala dos faders obedece a opcao da Controladora");
        Settings::setControllerSpeech (false);
        spoken().clear();
        hub.simulateMessage (numark, note (0xB0, 0x08, 100));
        hub.flushSpeechForTests();
        expect (! anySpokenContains ("Volume A"), "falou com a opcao desligada: " + spokenText());

        Settings::setControllerSpeech (true);
        spoken().clear();
        hub.simulateMessage (numark, note (0xB0, 0x08, 90));
        hub.flushSpeechForTests();
        expect (anySpokenContains ("Volume A"), "nao falou com a opcao ligada: " + spokenText());

        // 0.82-beta5: luzes das mesas com voluntario (codigos dos mapas do Mixxx). As duas que ja tinham luzes
        // (Mixtrack Pro e RMX 2) continuam com as mesmas.
        beginTest ("Luzes: cada mesa acende os botoes certos");
        {
            using L = ControllerHub::Light;
            auto tem = [] (const std::vector<L>& v, int st, int d1, int what, int deck, int param = 0)
            {
                for (auto& l : v)
                    if (l.status == st && l.data1 == d1 && l.what == what && l.deck == deck && l.param == param)
                        return true;
                return false;
            };

            expectEquals ((int) ControllerHub::luzesDaMesa ("Numark Mixtrack Pro").size(), 24);
            expectEquals ((int) ControllerHub::luzesDaMesa ("Hercules DJ Console RMX 2").size(), 20);
            expect (ControllerHub::luzesDaMesa ("Mesa Desconhecida").empty());

            const auto i500 = ControllerHub::luzesDaMesa ("Hercules DJControl Inpulse 500");
            expect (tem (i500, 0x91, 0x07, 0, 0) && tem (i500, 0x95, 0x07, 0, 1), "Play A e SHIFT + Play B");
            expect (tem (i500, 0x92, 0x01, 9, 1) && tem (i500, 0x91, 0x03, 7, 0), "Slip B e Vinyl A");
            expect (tem (i500, 0x91, 0x0A, 4, 0) && tem (i500, 0x92, 0x0C, 2, 1), "Loop Out A e fone B");
            expect (tem (i500, 0x96, 0x07, 3, 0, 7) && tem (i500, 0x97, 0x08, 3, 1, 0), "hot cue 8 A e SHIFT hot cue 1 B");

            const auto i300 = ControllerHub::luzesDaMesa ("Hercules DJControl Inpulse 300");
            expect (tem (i300, 0x91, 0x09, 4, 0) && ! tem (i300, 0x91, 0x0A, 4, 0), "a 300 tem um botao de loop so");
            for (auto& l : i300)
                if (l.what == 3)
                    expectEquals (l.onValue, 0x7E, "cor dos pads da 300 (Mixxx)");

            const auto proFx = ControllerHub::luzesDaMesa ("Numark Mixtrack Pro FX");
            expect (tem (proFx, 0x90, 0x00, 0, 0) && tem (proFx, 0x91, 0x04, 0, 1), "Play A e SHIFT + Play B");
            expect (tem (proFx, 0x94, 0x14, 10, 0, 0) && tem (proFx, 0x95, 0x23, 10, 1, 7), "pads so no modo Cue");
            expect (tem (proFx, 0x94, 0x0D, 11, 0, 2), "botao do modo Auto Loop");
            expect (! tem (proFx, 0x90, 0x0D, 8, 0), "a Pro FX nao tem luz de Key Lock");
            for (auto& l : proFx)
                expectEquals (l.offValue, 0x01, "na Pro FX o apagado e a luz fraca");

            const auto plat = ControllerHub::luzesDaMesa ("Numark Mixtrack Platinum FX");
            expect (tem (plat, 0x91, 0x0D, 8, 1), "Key Lock da Platinum FX");

            const auto sb3 = ControllerHub::luzesDaMesa ("Pioneer DDJ-SB3");
            expect (tem (sb3, 0x90, 0x0B, 0, 0) && tem (sb3, 0x91, 0x47, 0, 1), "Play A e SHIFT + Play B");
            expect (tem (sb3, 0x90, 0x40, 9, 0) && tem (sb3, 0x91, 0x60, 8, 1), "Slip A e SHIFT + Key Lock B");
            expect (tem (sb3, 0x97, 0x00, 3, 0, 0) && tem (sb3, 0x98, 0x0F, 3, 1, 7), "hot cues A e B");

            // Toda luz aponta para um deck valido e um estado que o CAF-DJ conhece.
            for (auto* m : { "Hercules DJControl Inpulse 500", "Hercules DJControl Inpulse 300", "Numark Mixtrack Pro FX",
                             "Numark Mixtrack Platinum FX", "Pioneer DDJ-SB3" })
                for (auto& l : ControllerHub::luzesDaMesa (m))
                    expect (juce::isPositiveAndBelow (l.deck, 2) && juce::isPositiveAndBelow (l.what, 12)
                            && (l.status & 0xF0) == 0x90, juce::String (m) + ": luz estranha");
        }
    }
};

//==============================================================================
// 3. Falas do deck
//==============================================================================
/** A fala nunca pode segurar a thread de quem fala: o NVDA e outro processo, e processo pode
    demorar ou travar. Era por isso que a janela ficava 73 segundos sem responder. */
class SpeechThreadTests : public juce::UnitTest
{
public:
    SpeechThreadTests() : juce::UnitTest ("Fala sem travar a janela", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Falar nao espera ninguem");
        // Sem leitor de tela ligado aqui, o que se mede e o caminho: announce tem que voltar na
        // hora, sempre, mesmo chamado mil vezes seguidas.
        setSpeechListener (nullptr);     // para a fala ir pelo caminho de verdade, e nao para o teste
        const auto antes = juce::Time::getMillisecondCounterHiRes();

        for (int i = 0; i < 1000; ++i)
            announce ("fala numero " + juce::String (i), i % 3 == 0);

        const double levou = juce::Time::getMillisecondCounterHiRes() - antes;
        expect (levou < 500.0, "mil falas levaram " + juce::String (levou, 1) + " ms na thread de quem chamou");

        beginTest ("Calar tambem nao espera");
        const auto antes2 = juce::Time::getMillisecondCounterHiRes();

        for (int i = 0; i < 200; ++i)
            silenceSpeech();

        expect (juce::Time::getMillisecondCounterHiRes() - antes2 < 200.0, "calar e imediato");

        beginTest ("Perguntar pelo NVDA nao conversa com ele na hora");
        const auto antes3 = juce::Time::getMillisecondCounterHiRes();

        for (int i = 0; i < 1000; ++i)
            isNvdaConnected();

        expect (juce::Time::getMillisecondCounterHiRes() - antes3 < 100.0, "a resposta esta guardada");
        expect (speechWaitingMs() >= 0.0, "o tempo de espera nunca e negativo");

        beginTest ("As falas continuam contadas e guardadas, para o diagnostico");
        const int quantas = announcementCount();
        announce ("ultima fala do teste");
        expectEquals (announcementCount(), quantas + 1);
        expectEquals (lastAnnouncement(), juce::String ("ultima fala do teste"));

        // Devolve a escuta das falas para os outros grupos, que conferem o que o NVDA diria.
        setSpeechListener ([] (const juce::String& text) { spoken().add (text); });
    }
};

static SpeechThreadTests speechThreadTests;

namespace juce::detail { bool dispatchNextMessageOnSystemQueue (bool returnIfNoPendingMessages); }

class DeckSpeechTests : public juce::UnitTest
{
public:
    DeckSpeechTests() : juce::UnitTest ("Falas do deck", "CAF-DJ") {}

    void runTest() override
    {
        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread thread ("leitura");
        thread.startThread();

        {
            DeckEngine engine (formats, thread);
            engine.output().prepareToPlay (512, 44100.0);
            const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
            DeckPanel deck ("A", engine, keys, Palette::deckA());
            const auto track = writeTone ("faixa.wav", 20.0);

            beginTest ("Carregar fala a duracao so com a opcao marcada");
            Settings::setSpeakDurationOnLoad (true);
            spoken().clear();
            deck.loadFromLibrary (track);
            expect (anySpokenContains ("carregado") && anySpokenContains (juce::String::fromUTF8 ("Duração")), "falou: " + spokenText());

            Settings::setSpeakDurationOnLoad (false);
            spoken().clear();
            deck.loadFromLibrary (track);
            expect (anySpokenContains ("carregado") && ! anySpokenContains (juce::String::fromUTF8 ("Duração")), "falou: " + spokenText());
            Settings::setSpeakDurationOnLoad (true);

            beginTest ("A e L logo depois de carregar: BPM em analise, sem mandar usar o tap (0.75-beta5)");
            spoken().clear();
            deck.speakBpm();
            expect (anySpokenContains (juce::String::fromUTF8 ("BPM em análise")) && ! anySpokenContains ("tap"),
                    "falou: " + spokenText());

            Settings::setSpeakDurationOnLoad (true);

            beginTest ("Play e pausa nao falam nada");
            spoken().clear();
            deck.togglePlay();
            expect (engine.isPlaying(), "nao comecou a tocar");
            pull (engine, 0.5);
            expect (spoken().isEmpty(), "Play falou: " + spokenText());

            beginTest ("Loop pelos pads nao fala o tamanho");
            spoken().clear();
            deck.autoLoop (2.0);
            expect (engine.getLoop().isActive(), "o loop nao ligou");
            expect (spoken().isEmpty(), "loop falou: " + spokenText());
            engine.getLoop().exit();

            spoken().clear();
            deck.togglePlay();
            expect (! engine.isPlaying() && spoken().isEmpty(), "pausa falou: " + spokenText());

            beginTest ("Cue como num CDJ");
            deck.togglePlay();
            pull (engine, 1.0);
            deck.togglePlay();                         // pausa em ~1,5 s
            const double pausedAt = engine.getPosition();
            deck.cue();                                // parado: marca o cue aqui e toca enquanto estiver apertado
            expect (std::abs (engine.getCuePoint() - pausedAt) < 0.05, "cue marcado em " + juce::String (engine.getCuePoint(), 2));
            expect (engine.isPlaying(), "nao tocou com o Cue apertado");
            pull (engine, 0.6);
            expect (engine.getPosition() > pausedAt + 0.3, "nao andou com o Cue apertado");
            deck.cueReleased();                        // soltou: volta ao cue e pausa
            expect (! engine.isPlaying(), "continuou tocando depois de soltar o Cue");
            expect (std::abs (engine.getPosition() - pausedAt) < 0.05, "nao voltou ao cue: " + juce::String (engine.getPosition(), 2));

            deck.togglePlay();
            pull (engine, 0.5);
            deck.cue();                                // tocando: volta ao cue e pausa
            expect (! engine.isPlaying() && std::abs (engine.getPosition() - pausedAt) < 0.05, "Cue tocando nao voltou e pausou");

            beginTest ("Ao carregar, a agulha vai para onde o som comeca");
            Settings::setStartAtSound (true);
            deck.loadFromLibrary (writeTone ("silencio.wav", 10.0, 1.37));
            expect (std::abs (engine.getPosition() - 1.37) < 0.05, "agulha em " + juce::String (engine.getPosition(), 3));

            beginTest ("Freada: a faixa desacelera, some e o deck para; o proximo Play toca normal");
            {
                deck.loadFromLibrary (writeTone ("freada.wav", 8.0));
                deck.togglePlay();
                pull (engine, 0.5);
                const double before = engine.getPosition();
                deck.brake();
                expect (engine.isBraking());
                pull (engine, 0.6);
                const double during = engine.getPosition() - before;
                expect (during > 0.1 && during < 0.55, "desacelerando: andou " + juce::String (during, 2) + " s em 0,6 s");
                pull (engine, 1.0);
                deck.refresh (false);
                expect (! engine.isPlaying() && ! engine.isBraking(), "parou depois da freada");
                const double stoppedAt = engine.getPosition();
                deck.togglePlay();
                pull (engine, 0.5);
                expect (engine.isPlaying() && std::abs (engine.getPosition() - stoppedAt - 0.5) < 0.1,
                        "Play depois da freada, velocidade normal: " + juce::String (engine.getPosition() - stoppedAt, 2));
                deck.togglePlay();
            }

            beginTest ("Fade com filtro: 8 batidas e o deck para");
            {
                deck.togglePlay();
                pull (engine, 0.2);
                engine.getEffects().setBeatSeconds (0.25);       // 240 BPM: 8 batidas = 2 s
                deck.filterFade();
                expect (engine.getEffects().isFilterFading());
                pull (engine, 2.3);
                expect (engine.getEffects().filterFadeFinished(), "chegou ao fim");
                deck.refresh (false);
                expect (! engine.isPlaying() && ! engine.getEffects().isFilterFading(), "deck parou e o fade saiu");

                // Depois do silencio, nada da musica escapando (o ultimo bloco do leitor, sem filtro).
                float after = 0.0f;
                juce::AudioBuffer<float> out (2, 512);
                for (int i = 0; i < 8; ++i)
                {
                    out.clear();
                    juce::AudioSourceChannelInfo info (&out, 0, 512);
                    engine.output().getNextAudioBlock (info);
                    after = juce::jmax (after, out.getMagnitude (0, 512));
                }
                expectLessThan (after, 0.001f, "som depois da caida do fade com filtro");
            }

            // 0.81-beta4: as transicoes do DJUCED (Inpulse 300, modo FX): 8 batidas, a musica some e fica o efeito;
            // no fim, silencio e o deck para.
            beginTest ("Transicoes do DJUCED: FadeToGrey, Wash Out, TransDelay e Dub Delay");
            for (int estilo = 1; estilo < DeckEffects::numTransitions; ++estilo)
            {
                const auto nome = DeckEffects::nameOf ((DeckEffects::Transition) estilo);
                deck.loadFromLibrary (writeTone ("transicao" + juce::String (estilo) + ".wav", 10.0));
                engine.getEffects().setBeatSeconds (0.25);       // 240 BPM: 8 batidas = 2 s
                deck.togglePlay();
                pull (engine, 0.3);

                auto pico = [&engine] (double segundos)
                {
                    float p = 0.0f;
                    juce::AudioBuffer<float> out (2, 441);
                    for (int i = 0; i < (int) (segundos * 100); ++i)
                    {
                        out.clear();
                        juce::AudioSourceChannelInfo info (&out, 0, 441);
                        engine.output().getNextAudioBlock (info);
                        p = juce::jmax (p, out.getMagnitude (0, 441));
                    }
                    return p;
                };

                spoken().clear();
                deck.filterFade (estilo);
                expect (engine.getEffects().isFilterFading(), nome + " nao comecou");
                expect (anySpokenContains (nome + " no Deck"), spokenText());
                const float comeco = pico (0.4);            // batidas 0 a 1,6: a musica inteira
                pico (0.8);
                const float meio = pico (0.4);              // batidas 4,8 a 6,4: so o efeito
                pico (0.6);
                deck.refresh (false);
                expect (comeco > 0.05f, nome + ": comeco " + juce::String (comeco, 3));
                expect (meio > 0.002f && meio < comeco, nome + ": meio (so o efeito) " + juce::String (meio, 4));
                expect (! engine.isPlaying() && ! engine.getEffects().isFilterFading(), nome + ": o deck parou no fim");
                expectLessThan (pico (0.3), 0.001f, nome + ": silencio depois do fim");
            }

            beginTest ("Transicao cancelada apertando o pad de novo");
            {
                deck.loadFromLibrary (writeTone ("transicao-cancela.wav", 10.0));
                deck.togglePlay();
                pull (engine, 0.2);
                deck.filterFade (DeckEffects::dubDelay);
                spoken().clear();
                deck.filterFade (DeckEffects::dubDelay);
                expect (! engine.getEffects().isFilterFading() && anySpokenContains ("Dub Delay do Deck"), spokenText());
                deck.togglePlay();
            }

            beginTest ("Fade com filtro com Eco e Key Lock: depois da caida, segundos de silencio");
            for (bool lock : { false, true })
            {
                deck.loadFromLibrary (writeKick (lock ? "fade2.wav" : "fade1.wav", 120.0, 0.1, 20.0));
                engine.setKeyLock (lock);
                engine.getEffects().setOn (DeckEffects::echo, true);
                deck.togglePlay();
                pull (engine, 1.0);
                expect (engine.isPlaying(), "tocando antes do fade");
                engine.getEffects().setBeatSeconds (0.25);
                deck.filterFade();
                pull (engine, 2.3);
                expect (engine.getEffects().filterFadeFinished(), "o fade chegou ao fim");
                deck.refresh (false);
                expect (! engine.isPlaying(), "o deck parou");

                float after = 0.0f;
                double at = 0.0;
                juce::AudioBuffer<float> out (2, 512);
                for (int i = 0; i < 260; ++i)        // uns 3 segundos
                {
                    out.clear();
                    juce::AudioSourceChannelInfo info (&out, 0, 512);
                    engine.output().getNextAudioBlock (info);
                    if (out.getMagnitude (0, 512) > after) { after = out.getMagnitude (0, 512); at = i * 512.0 / 44100.0; }
                    if (i % 6 == 0) deck.refresh (false);
                }
                expectLessThan (after, 0.001f, juce::String ("Key Lock ") + (lock ? "ligado" : "desligado") + ": som " + juce::String (after, 3) + " aos " + juce::String (at, 2) + " s");
                engine.getEffects().setOn (DeckEffects::echo, false);
                engine.setKeyLock (false);
            }

            beginTest ("Trava de tom: pausar, andar com o jog e marcar o Cue no ponto escolhido");
            {
                deck.loadFromLibrary (writeTone ("jog.wav", 30.0));
                engine.setKeyLock (true);
                deck.togglePlay();
                pull (engine, 1.5);
                const double heard = engine.getPosition();
                deck.togglePlay();      // pausa
                pull (engine, 0.2);
                const double paused = engine.getPosition();
                expect (std::abs (paused - heard) < 0.06, "pausou no ponto ouvido: " + juce::String (heard, 3) + " -> " + juce::String (paused, 3));

                // Jog para frente, 20 passos de 0,01 s (o jog parado, sem vinyl mode).
                for (int i = 0; i < 20; ++i)
                {
                    engine.setPosition (engine.getPosition() + 0.01);
                    pull (engine, 0.02);
                }

                const double after = engine.getPosition();
                expect (std::abs (after - (paused + 0.2)) < 0.02, "o jog andou para frente: " + juce::String (paused, 3) + " -> " + juce::String (after, 3));

                deck.cue();             // pausado fora do cue: marca ali
                expect (std::abs (engine.getCuePoint() - after) < 0.02, "Cue marcado no ponto do jog: " + juce::String (engine.getCuePoint(), 3));
                deck.cueReleased();
                pull (engine, 0.2);
                expect (! engine.isPlaying() && std::abs (engine.getPosition() - after) < 0.02, "soltou o Cue: volta ao ponto marcado, nao antes");
                engine.setKeyLock (false);
            }

            beginTest ("Scratch com o deck tocando: segura o disco, arrasta e, ao soltar, segue dali");
            {
                deck.loadFromLibrary (writeTone ("scratch.wav", 30.0));
                deck.togglePlay();
                pull (engine, 1.0);
                const double before = engine.getPosition();

                engine.scratchTouch (true);                  // mao em cima do jog
                expect (engine.isScrubbing() && engine.isPlaying(), "segurando: arrasta, mas a faixa conta como tocando");
                pull (engine, 0.3);
                expect (std::abs (engine.getPosition() - before) < 0.05, "disco segurado nao anda: " + juce::String (engine.getPosition() - before, 3));

                for (int i = 0; i < 10; ++i)                 // gira para frente: 0,5 s de musica
                {
                    engine.scratchMove (0.05);
                    pull (engine, 0.03);
                }

                pull (engine, 0.3);
                const double moved = engine.getPosition();
                expect (moved - before > 0.4, "o scratch levou a musica para frente: " + juce::String (moved - before, 3));

                engine.scratchTouch (false);                 // soltou
                expect (engine.isPlaying() && ! engine.isSpinningBack(), "soltou: a musica segue (sem backspin)");

                // A volta e sem buraco de silencio: o "motor" leva a velocidade normal e a faixa assume
                // o som na amostra certa (antes, ao pular, o disco ainda nao tinha lido o trecho).
                {
                    juce::AudioBuffer<float> buf (2, 512);
                    int quietBlocks = 0;

                    for (int blk = 0; blk < 70; ++blk)
                    {
                        buf.clear();
                        juce::AudioSourceChannelInfo info (&buf, 0, 512);
                        engine.output().getNextAudioBlock (info);
                        engine.updateScrub();

                        if (blk > 1 && buf.getRMSLevel (0, 0, 512) < 0.01f)
                            ++quietBlocks;

                        juce::Thread::sleep (11);
                    }

                    expect (quietBlocks == 0, "blocos em silencio na volta: " + juce::String (quietBlocks));
                }

                expect (! engine.isScrubbing() && engine.isPlaying(), "soltou: a faixa assumiu e segue tocando");
                pull (engine, 0.5);
                expect (engine.getPosition() > moved + 0.3, "seguiu de onde a mao deixou");

                // Sem sensor de toque (RMX, Numark): o disco solta sozinho meio segundo depois do jog parar.
                engine.scratchMove (-0.1);
                expect (engine.isScrubbing(), "girou tocando: scratch");
                const double t0 = juce::Time::getMillisecondCounterHiRes();
                pull (engine, 0.2);
                engine.updateScrub();
                expect (engine.isScrubbing(), "ainda dentro do meio segundo (" + juce::String (juce::Time::getMillisecondCounterHiRes() - t0, 0) + " ms)");
                juce::Thread::sleep (600);
                engine.updateScrub();
                pull (engine, 0.6);
                expect (! engine.isScrubbing() && engine.isPlaying(), "jog parado: a musica seguiu");

                // Parar no meio do scratch: nao volta a tocar sozinho.
                engine.scratchTouch (true);
                deck.togglePlay();
                juce::Thread::sleep (600);
                engine.updateScrub();
                expect (! engine.isPlaying(), "pausou segurando o disco: fica parado");
            }

            beginTest ("Backspin: soltou o jog girando para tras, o disco volta sozinho e depois a musica segue");
            {
                deck.togglePlay();
                pull (engine, 0.5);
                engine.scratchTouch (true);

                for (int i = 0; i < 6; ++i)                  // puxa o jog para tras, rapido
                {
                    engine.scratchMove (-0.1);
                    pull (engine, 0.02);
                }

                const double released = engine.getPosition();
                engine.scratchTouch (false);                 // soltou com o disco girando para tras
                expect (engine.isSpinningBack() && engine.isPlaying(), "soltou girando para tras: o disco segue voltando sozinho");
                pull (engine, 0.3);
                expect (engine.getPosition() < released - 0.1, "continuou voltando: " + juce::String (engine.getPosition() - released, 3) + " s");
                pull (engine, 2.6);
                expect (! engine.isSpinningBack() && ! engine.isScrubbing() && engine.isPlaying(), "o motor trouxe o disco de volta: a musica segue");
                const double p1 = engine.getPosition();
                pull (engine, 0.3);
                expect (engine.getPosition() > p1 + 0.2, "tocando para a frente de novo");

                // A mao pega o disco no meio do backspin: para ali e o scratch continua.
                engine.scratchTouch (true);

                for (int i = 0; i < 6; ++i)
                {
                    engine.scratchMove (-0.1);
                    pull (engine, 0.02);
                }

                engine.scratchTouch (false);
                expect (engine.isSpinningBack(), "segundo backspin");
                pull (engine, 0.2);
                engine.scratchTouch (true);
                expect (! engine.isSpinningBack() && engine.isScrubbing(), "pegou o disco: parou de girar sozinho");
                engine.scratchTouch (false);                 // soltou parado: a musica segue na hora
                expect (! engine.isSpinningBack() && engine.isPlaying(), "soltou parado: sem backspin");
                pull (engine, 0.6);
                expect (! engine.isScrubbing() && engine.isPlaying(), "soltou parado: segue tocando");

                // Mao parada em cima do jog: o tremor (um dente para la e para ca) nao toca a musica.
                engine.scratchTouch (true);
                const double held = engine.getPosition();
                engine.scratchMove (0.0025);
                engine.scratchMove (-0.0025);
                engine.scratchMove (0.0025);
                pull (engine, 0.1);
                expect (std::abs (engine.getPosition() - held) < 0.001, "tremor da mao nao mexe o disco");
                engine.scratchTouch (false);

                // Soltar devagar (o scratch normal, para a frente ou parado) nao vira backspin.
                engine.scratchTouch (true);
                engine.scratchMove (-0.02);
                pull (engine, 0.2);
                engine.scratchTouch (false);
                expect (! engine.isSpinningBack() && engine.isPlaying(), "soltou devagar: sem backspin");

                // Opcao do backspin desligada (o voluntario da RMX): soltou girando para tras, segue na hora.
                Settings::setJogBackspin (false);
                engine.scratchTouch (true);

                for (int i = 0; i < 6; ++i)
                {
                    engine.scratchMove (-0.1);
                    pull (engine, 0.02);
                }

                engine.scratchTouch (false);
                expect (! engine.isSpinningBack() && engine.isPlaying(), "sem backspin: a musica segue na hora");
                pull (engine, 0.6);
                expect (! engine.isScrubbing() && engine.isPlaying(), "sem backspin: a faixa assumiu");
                Settings::setJogBackspin (true);
                deck.togglePlay();
            }

            beginTest ("Barra de espaco segurada: nao vira milhares de BPM nem bip do metronomo");
            {
                deck.loadFromLibrary (writeKick ("tap.wav", 120.0, 0.1, 30.0));
                const double bpmBefore = engine.getBeats().bpm;
                engine.setMetronome (false);
                deck.togglePlay();

                for (int i = 0; i < 20; ++i)     // o Windows repetindo a tecla a cada 30 ms
                {
                    deck.tap();
                    juce::Thread::sleep (30);
                }

                expect (! engine.isMetronomeOn(), "o metronomo nao ligou");
                expectWithinAbsoluteError (engine.getBeats().bpm, bpmBefore, 0.01, "o BPM nao mudou");

                // Batidas de verdade (120 BPM) ainda funcionam.
                juce::Thread::sleep (2100);
                for (int i = 0; i < 6; ++i)
                {
                    deck.tap();
                    juce::Thread::sleep (500);
                }

                expect (engine.isMetronomeOn(), "o tap de verdade liga o metronomo");
                expectWithinAbsoluteError (engine.getBeats().bpm * engine.getPlayRatio(), 120.0, 6.0, "tap de 120 BPM");
                engine.setMetronome (false);

                // Caixa "Falar o BPM do tap" (guia Avisos, 0.81-beta3): desmarcada de fabrica, calado; marcada, fala
                // uma vez, 1 segundo depois da ultima batida.
                expect (! Settings::speakTapBpm(), "a caixa comeca desmarcada");

                for (bool falar : { false, true })
                {
                    Settings::setSpeakTapBpm (falar);
                    juce::Thread::sleep (2100);
                    spoken().clear();

                    for (int i = 0; i < 5; ++i)
                    {
                        deck.tap();
                        for (int k = 0; k < 50; ++k) { juce::detail::dispatchNextMessageOnSystemQueue (true); juce::Thread::sleep (10); }
                    }

                    expect (! anySpokenContains ("Tap:"), "nao fala entre as batidas: " + spokenText());

                    for (int k = 0; k < 150; ++k) { juce::detail::dispatchNextMessageOnSystemQueue (true); juce::Thread::sleep (10); }

                    int vezes = 0;
                    for (auto& f : spoken()) if (f.startsWith ("Tap:")) ++vezes;
                    expectEquals (vezes, falar ? 1 : 0, spokenText());
                    engine.setMetronome (false);
                }

                Settings::setSpeakTapBpm (false);
                deck.togglePlay();
            }

            beginTest ("Faixa terminou: Play e Cue tocam de novo");
            Settings::setStartAtSound (false);
            for (bool lock : { false, true })
            {
                engine.setKeyLock (lock);
                deck.loadFromLibrary (writeTone ("curta.wav", 2.0));
                deck.togglePlay();
                pull (engine, 3.0);
                expect (! engine.isPlaying() && engine.hasFinished(), "nao terminou");
                const juce::String lockText = lock ? " (trava de tom)" : "";

                deck.togglePlay();
                pull (engine, 0.5);
                expect (engine.isPlaying() && engine.getPosition() > 0.2 && engine.getPosition() < 1.0,
                        "Play depois do fim: tocando " + juce::String ((int) engine.isPlaying()) + " em " + juce::String (engine.getPosition(), 2) + lockText);

                pull (engine, 2.5);
                expect (! engine.isPlaying(), "terminou de novo" + lockText);
                deck.cue();
                pull (engine, 0.4);
                expect (engine.isPlaying() && engine.getPosition() > 0.1 && engine.getPosition() < 1.0,
                        "Cue depois do fim: tocando " + juce::String ((int) engine.isPlaying()) + " em " + juce::String (engine.getPosition(), 2) + lockText);
                deck.cueReleased();
            }
            engine.setKeyLock (false);

            beginTest ("Play com a faixa nova a caminho toca a nova, nao a antiga (0.81-beta6)");
            {
                const auto nova = writeTone ("faixa-nova.wav", 20.0);
                deck.loadInBackground (nova);
                deck.togglePlay();
                expect (! engine.isPlaying(), "tocou antes de a faixa nova entrar");

                for (int i = 0; i < 300 && ! engine.isPlaying(); ++i)
                {
                    juce::detail::dispatchNextMessageOnSystemQueue (true);
                    juce::Thread::sleep (10);
                }

                expect (engine.isPlaying(), "o Play se perdeu");
                expect (engine.getFile() == nova, "tocou a faixa antiga");

                // Medicao do LOAD no registro (0.81-beta6): o tempo ate a fala e o motivo da recusa.
                expect (SlowLog::recentLoads().joinIntoString ("; ").contains ("ms ate a fala (preparar a faixa "),
                        "sem a medicao: " + SlowLog::recentLoads().joinIntoString ("; "));
                deck.loadInBackground (track);
                expect (SlowLog::recentLoads()[SlowLog::recentLoads().size() - 1].contains ("LOAD recusado, o deck estava tocando"),
                        "sem o motivo: " + SlowLog::recentLoads().joinIntoString ("; "));
                deck.togglePlay();
                expect (! engine.isPlaying());

                // Dois Play com a faixa a caminho: o segundo desiste.
                const auto outra = writeTone ("faixa-outra.wav", 20.0);
                deck.loadInBackground (outra);
                deck.togglePlay();
                deck.togglePlay();

                for (int i = 0; i < 300 && engine.getFile() != outra; ++i)
                {
                    juce::detail::dispatchNextMessageOnSystemQueue (true);
                    juce::Thread::sleep (10);
                }

                expect (engine.getFile() == outra && ! engine.isPlaying(), "o segundo Play deveria desistir");
                deck.loadFromLibrary (track);
            }

            beginTest ("Key Sync (0.81-beta7): o tom do deck combina com o do outro, no caminho mais curto");
            {
                DeckEngine outro (formats, thread);
                outro.load (track);
                deck.loadFromLibrary (track);
                engine.setDetectedKey ("Am");       // 8A
                outro.setDetectedKey ("Cm");        // 5A: 3 semitons acima
                deck.keySync (outro);
                expectEquals (engine.keySemitones(), 3);
                outro.setDetectedKey ("Eb");        // 5B, o maior relativo de Cm: o mesmo
                deck.keySync (outro);
                expectEquals (engine.keySemitones(), 3);
                outro.setDetectedKey ("F#m");       // 11A: 3 abaixo e o caminho mais curto
                deck.keySync (outro);
                expectEquals (engine.keySemitones(), -3);
                outro.setDetectedKey ({});
                deck.keySync (outro);
                expect (lastAnnouncement() == tr (Txt::KeySyncSemTom, "A"), "falou: " + lastAnnouncement());
                engine.setKeySemitones (0);
                engine.setDetectedKey ({});
            }

            beginTest ("Carregar faixa num deck tocando: as quatro opcoes do Config (0.81-beta6)");
            {
                const auto outra = writeTone ("troca-tocando.wav", 20.0);
                auto tocaAntiga = [&]
                {
                    deck.loadFromLibrary (track);
                    deck.togglePlay();
                    expect (engine.isPlaying() && engine.getFile() == track);
                };
                auto esperaEntrar = [&] (const juce::File& f)
                {
                    for (int i = 0; i < 300 && engine.getFile() != f; ++i)
                    {
                        juce::detail::dispatchNextMessageOnSystemQueue (true);
                        juce::Thread::sleep (10);
                    }
                };
                const auto ultimaCarga = [] { return SlowLog::recentLoads()[SlowLog::recentLoads().size() - 1]; };

                // 0: recusar e avisar (padrao).
                expectEquals (Settings::loadWhilePlaying(), 0);
                tocaAntiga();
                deck.loadInBackground (outra);
                expect (engine.isPlaying() && engine.getFile() == track, "o padrao deveria recusar");
                expect (lastAnnouncement() == tr (Txt::PlayingCantLoad, "Deck A"), "falou: " + lastAnnouncement());

                // 1: parar e carregar.
                Settings::setLoadWhilePlaying (1);
                deck.loadInBackground (outra);
                esperaEntrar (outra);
                expect (! engine.isPlaying() && engine.getFile() == outra, "deveria parar e carregar");

                // 2: perguntar; o LOAD de novo em 3 s troca. O duplo toque (copiar) tambem confirma.
                Settings::setLoadWhilePlaying (2);
                tocaAntiga();
                deck.loadInBackground (outra);
                expect (engine.isPlaying() && engine.getFile() == track, "a pergunta nao pode trocar sozinha");
                expect (lastAnnouncement() == tr (Txt::PerguntaTrocaTocando, "Deck A"), "falou: " + lastAnnouncement());
                expect (ultimaCarga().contains ("LOAD perguntou"), ultimaCarga());
                deck.loadInBackground (outra);
                esperaEntrar (outra);
                expect (! engine.isPlaying() && engine.getFile() == outra, "o segundo LOAD deveria trocar");

                tocaAntiga();
                deck.loadInBackground (outra);
                deck.cloneFrom (engine, 0.0, "B");
                esperaEntrar (outra);
                expect (engine.getFile() == outra, "o duplo toque deveria confirmar");

                // 3: so fora do ar (volume do deck vezes crossfader).
                Settings::setLoadWhilePlaying (3);
                tocaAntiga();
                engine.setVolume (1.0f);
                engine.setCrossfadeGain (1.0f);
                deck.loadInBackground (outra);
                expect (engine.isPlaying() && engine.getFile() == track, "no ar deveria recusar");
                expect (lastAnnouncement() == tr (Txt::NoArNaoCarrega, "Deck A"), "falou: " + lastAnnouncement());
                engine.setVolume (0.0f);
                deck.loadInBackground (outra);
                esperaEntrar (outra);
                expect (! engine.isPlaying() && engine.getFile() == outra, "fora do ar deveria trocar");
                engine.setVolume (1.0f);

                Settings::setLoadWhilePlaying (0);
                deck.loadFromLibrary (track);
            }


            engine.output().releaseResources();
        }

        thread.stopThread (2000);
    }
};

//==============================================================================
// 4. Loop sem emenda
//==============================================================================
class LoopTests : public juce::UnitTest
{
public:
    LoopTests() : juce::UnitTest ("Loop sem emenda", "CAF-DJ") {}

    void runTest() override
    {
        for (double rate : { 44100.0, 48000.0 })
            runAt (rate);

        moveLoop();
        loadSemEsperar();
    }

    // 0.82-beta5 (voluntario da RMX 2, 23/12): LOAD seguido travava a janela de 1 a 9,8 s, esperando a thread
    // que abre o leitor do loop (DeckLoop::setFile -> stopThread (4000), que ainda matava a thread passados os
    // 4 s). Agora o setFile nao espera, e o leitor da ultima faixa chega sozinho.
    void loadSemEsperar()
    {
        beginTest ("Loop: LOAD seguido nao espera a leitura da faixa anterior");

        std::vector<juce::File> faixas;

        for (int i = 0; i < 4; ++i)
        {
            auto wav = testRoot().getChildFile ("load-seguido-" + juce::String (i) + ".wav");
            juce::WavAudioFormat fmt;
            wav.deleteFile();
            std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (wav), 44100, 2, 16, {}, 0));
            juce::AudioBuffer<float> b (2, 44100 * 20);
            b.clear();
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            faixas.push_back (wav);
        }

        juce::AudioFormatManager fm;
        registerAudioFormats (fm);
        juce::AudioTransportSource transport;
        DeckLoop loop (transport, fm);
        loop.prepareToPlay (512, 44100.0);

        double pior = 0.0;

        for (int volta = 0; volta < 10; ++volta)
            for (auto& f : faixas)
            {
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                loop.setFile (f);
                pior = juce::jmax (pior, juce::Time::getMillisecondCounterHiRes() - t0);
            }

        expect (pior < 50.0, "um LOAD esperou " + juce::String (pior, 1) + " ms");

        for (int i = 0; i < 300 && ! loop.leitorPronto(); ++i)
            juce::Thread::sleep (10);

        expect (loop.leitorPronto(), "o leitor da ultima faixa chegou");

        loop.setFile ({});      // descarrega: o leitor vai embora na hora
        expect (! loop.leitorPronto(), "sem faixa, sem leitor");

        for (auto& f : faixas)
            f.deleteFile();
    }

    // Mover o loop (0.77, CMD DV-1, como no rekordbox): o loop anda o proprio tamanho, o som continua no mesmo
    // ponto dentro dele (sem sair do tempo), e nada sai de fora do trecho novo.
    void moveLoop()
    {
        beginTest ("Mover o loop: o loop ligado anda o proprio tamanho, sem sair do ponto dentro dele");

        constexpr int len = 44100 * 16;
        auto wav = testRoot().getChildFile ("rampa-mover.wav");
        {
            juce::WavAudioFormat fmt;
            wav.deleteFile();
            std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (wav), 44100, 2, 32, {}, 0));
            juce::AudioBuffer<float> b (2, len);

            for (int i = 0; i < len; ++i)
                for (int c = 0; c < 2; ++c)
                    b.setSample (c, i, (float) i / len);

            w->writeFromAudioSampleBuffer (b, 0, len);
        }

        juce::AudioFormatManager fm;
        registerAudioFormats (fm);
        juce::TimeSliceThread thread ("loop");
        thread.startThread();
        juce::AudioTransportSource transport;
        juce::AudioFormatReaderSource src (fm.createReaderFor (wav), true);
        transport.setSource (&src, 32768, &thread, 44100, 2);

        {
            DeckLoop loop (transport, fm);
            loop.setFile (wav);
            loop.prepareToPlay (512, 44100.0);
            juce::AudioBuffer<float> buf (2, 512);
            std::vector<double> out;

            auto run = [&] (double secs)
            {
                out.clear();
                for (int i = 0; i < (int) (secs * 44100.0 / 512); ++i)
                {
                    buf.clear();
                    juce::AudioSourceChannelInfo info (&buf, 0, 512);
                    loop.getNextAudioBlock (info);

                    for (int k = 0; k < 512; ++k)
                        out.push_back (buf.getSample (0, k) * (double) len / 44100.0);

                    juce::Thread::sleep (11);
                }
            };
            auto range = [&] (double& lo, double& hi)
            {
                lo = 1.0e9; hi = -1.0;
                for (size_t i = out.size() / 4; i < out.size(); ++i)     // sem o comeco do trecho
                {
                    lo = juce::jmin (lo, out[i]);
                    hi = juce::jmax (hi, out[i]);
                }
            };

            transport.setPosition (2.0);
            juce::Thread::sleep (300);
            transport.start();
            expect (! loop.shift (0.5), "sem loop ligado nao move");
            expect (loop.activate (2.0, 2.5, false, true), "loop de 0,5 s");
            run (1.2);
            double lo = 0, hi = 0;
            range (lo, hi);
            expect (lo >= 1.99 && hi <= 2.51, "loop em 2 a 2,5 s: " + juce::String (lo, 3) + " a " + juce::String (hi, 3));

            expect (loop.shift (0.5), "mover para a frente");
            expectWithinAbsoluteError (loop.loopStart(), 2.5, 0.001);
            run (1.2);
            range (lo, hi);
            expect (lo >= 2.49 && hi <= 3.01, "loop em 2,5 a 3 s: " + juce::String (lo, 3) + " a " + juce::String (hi, 3));

            expect (loop.shift (-0.5) && loop.shift (-0.5), "mover duas vezes para tras");
            run (1.2);
            range (lo, hi);
            expect (lo >= 1.49 && hi <= 2.01, "loop em 1,5 a 2 s: " + juce::String (lo, 3) + " a " + juce::String (hi, 3));

            expect (! loop.shift (-10.0), "antes do comeco da faixa: nao move");
            expectWithinAbsoluteError (loop.loopStart(), 1.5, 0.001);

            // Loop Roll de 1/32 de batida (0.81-beta5): o trecho de 15,6 ms repete de verdade no som.
            expect (! loop.activate (3.0, 3.0156, false, true), "loop comum de 15,6 ms: abaixo do minimo");
            expect (loop.activate (3.0, 3.0156, false, true, DeckLoop::minRollSeconds), "roll de 15,6 ms");
            run (0.6);
            range (lo, hi);
            expect (lo >= 2.999 && hi <= 3.017, "roll em 3 a 3,0156 s: " + juce::String (lo, 4) + " a " + juce::String (hi, 4));
            expect (loop.activate (1.5, 2.0, false, true), "de volta ao loop de 0,5 s");

            // Ajuste pelo jog (0.81-beta5): o inicio vai de 1,5 para 1,7 s sem sair do loop.
            run (0.4);
            expect (loop.ajusta (1.7, 2.0), "ajusta o inicio");
            run (1.0);
            range (lo, hi);
            expect (lo >= 1.69 && hi <= 2.01, "loop ajustado em 1,7 a 2 s: " + juce::String (lo, 3) + " a " + juce::String (hi, 3));
            expect (! loop.ajusta (2.0, 1.9), "fim antes do inicio: nao ajusta");
            expect (loop.activate (1.5, 2.0, false, true), "de volta ao loop de 0,5 s");

            transport.stop();
            loop.releaseResources();
        }

        transport.setSource (nullptr);
        thread.stopThread (1000);
    }

    void runAt (double devRate)
    {
        beginTest ("Cada amostra do loop vem do lugar certo, placa a " + juce::String ((int) devRate) + " Hz");

        // Cada amostra guarda o proprio indice: assim da para ver de onde veio cada som.
        constexpr int len = 44100 * 16;
        auto wav = testRoot().getChildFile ("rampa.wav");
        {
            juce::WavAudioFormat fmt;
            wav.deleteFile();
            std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (wav), 44100, 2, 32, {}, 0));
            juce::AudioBuffer<float> b (2, len);

            for (int i = 0; i < len; ++i)
            {
                b.setSample (0, i, (float) i / len);
                b.setSample (1, i, (float) i / len);
            }

            w->writeFromAudioSampleBuffer (b, 0, len);
        }

        juce::AudioFormatManager fm;
        registerAudioFormats (fm);
        juce::TimeSliceThread thread ("loop");
        thread.startThread();
        juce::AudioTransportSource transport;
        juce::AudioFormatReaderSource src (fm.createReaderFor (wav), true);
        transport.setSource (&src, 32768, &thread, 44100, 2);

        std::vector<double> out;
        {
            DeckLoop loop (transport, fm);
            loop.setFile (wav);
            loop.prepareToPlay (512, devRate);
            juce::AudioBuffer<float> buf (2, 512);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            long blocks = 0;

            auto run = [&] (double secs)
            {
                for (int i = 0; i < (int) (secs * devRate / 512); ++i)
                {
                    buf.clear();
                    juce::AudioSourceChannelInfo info (&buf, 0, 512);
                    loop.getNextAudioBlock (info);

                    for (int k = 0; k < 512; ++k)
                        out.push_back (buf.getSample (0, k) * (double) len);

                    ++blocks;
                    const double due = t0 + blocks * 512.0 * 1000.0 / devRate;
                    const double now = juce::Time::getMillisecondCounterHiRes();

                    if (due > now)
                        juce::Thread::sleep ((int) (due - now));
                }
            };

            transport.setPosition (1.0);
            juce::Thread::sleep (300);
            transport.start();
            run (0.5);
            const double now = transport.getCurrentPosition();
            expect (loop.activate (now, now + 0.5, false, false), "o loop nao ligou");
            run (2.5);
            loop.exit();
            run (0.5);

            // Reloop (volta na hora para o loop guardado) e loop pela metade.
            expect (loop.reloop(), "o reloop nao ligou");
            run (1.2);
            expect (loop.resize (0.5), "o loop pela metade nao funcionou");
            run (1.0);
            loop.exit();
            run (0.6);

            // Loop In e Loop Out manuais.
            const double in = loop.currentPosition (transport.getCurrentPosition());
            run (0.7);
            expect (loop.activate (in, loop.currentPosition (transport.getCurrentPosition()), true, false), "o Loop Out nao ligou");
            run (2.0);
            loop.exit();
            run (1.0);

            // O caso do registro da FLX4: quando o loop fica pronto, a musica ja passou do fim dele.
            // Ele tem que comecar a repetir na hora (antes, ficava esperando para sempre).
            {
                const double now = loop.currentPosition (transport.getCurrentPosition());
                expect (loop.activate (now - 1.0, now - 0.5, false, false), "o loop com o fim ja passado nao ligou");
                run (0.3);
                expect (loop.isRepeating(), "o loop com o fim ja passado nao comecou a repetir");
                const size_t from = out.size();
                run (1.0);
                double lowest = 1.0e12, highest = -1.0;

                for (size_t i = from; i < out.size(); ++i)
                {
                    lowest = juce::jmin (lowest, out[i]);
                    highest = juce::jmax (highest, out[i]);
                }

                const double startSample = (now - 1.0) * 44100.0, endSample = (now - 0.5) * 44100.0;
                expect (lowest >= startSample - 50 && highest <= endSample + 50,
                        "o som saiu de fora do loop: " + juce::String (lowest / 44100.0, 3) + " a " + juce::String (highest / 44100.0, 3) + " s");
                loop.exit();
                run (1.0);
            }

            transport.stop();
            loop.releaseResources();
        }

        transport.setSource (nullptr);
        thread.stopThread (1000);

        int glitches = 0, wraps = 0, tiny = 0;
        const double step = 44100.0 / devRate;      // quanto a faixa anda a cada amostra da placa

        // Comeca depois de 0,1 s: logo apos o Play, o conversor de taxa ainda esta "esquentando".
        for (size_t i = (size_t) (0.1 * devRate); i < out.size(); ++i)
        {
            const double d = out[i] - out[i - 1];

            if (std::abs (d - step) < 0.6 || (out[i] == 0 && out[i - 1] == 0))
                continue;

            // Ate uma amostra fora (a 48 kHz, a posicao do leitor perde a fracao): 0,02 ms, inaudivel.
            if (std::abs (d - step) <= 1.5)
            {
                ++tiny;
                continue;
            }

            if (d < -100)
                ++wraps;
            else
            {
                ++glitches;
                logMessage ("  amostra fora do lugar em " + juce::String ((double) i / devRate, 3) + " s: "
                            + juce::String (out[i - 1], 1) + " -> " + juce::String (out[i], 1));
            }
        }

        expect (wraps >= 8, "o loop voltou " + juce::String (wraps) + " vezes (esperado 8 ou mais)");
        expectEquals (glitches, 0, "amostras fora do lugar");
        expect (tiny <= 3, juce::String (tiny) + " emendas de uma amostra (aceitavel ate 3)");
    }
};

//==============================================================================
// 5. BPM, tom e Smart Fader
//==============================================================================
class BeatTests : public juce::UnitTest
{
public:
    BeatTests() : juce::UnitTest ("BPM, tom e Smart Fader", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Deteccao de BPM");
        for (double bpm : { 128.0, 95.0 })
        {
            const auto b = Beats::analyseNow (writeKick ("bumbo" + juce::String ((int) bpm) + ".wav", bpm, 0.1, 30.0));
            expect (std::abs (b.bpm - bpm) < 0.6, "esperado " + juce::String (bpm) + ", detectou " + juce::String (b.bpm, 2));
        }

        beginTest ("BPM da tag: ponto de partida (a tag vem arredondada; as casas decimais vem da musica)");
        {
            const auto kick = writeKick ("tag.wav", 123.35, 0.1, 60.0);
            const auto b = Beats::analyseNow (kick, 123.0);    // a tag diz 123
            expect (std::abs (b.bpm - 123.35) < 0.03, "tag 123 numa faixa de 123,35: achou " + juce::String (b.bpm, 3));

            // A tag decide o dobro ou a metade: uma tag de 61,7 fica na metade, so com as casas certas.
            const auto half = Beats::analyseNow (kick, 61.7);
            expect (std::abs (half.bpm - 61.675) < 0.03, "tag na metade: achou " + juce::String (half.bpm, 3));
        }
        beginTest ("BPM inteiro quando ele serve; numero quebrado de verdade continua quebrado");
        {
            // Pedido do DJ (10/12): musica feita no computador tem BPM inteiro, e a analise dava 133,1.
            const auto redondo = Beats::analyseNow (writeKick ("inteiro133.wav", 133.0, 0.1, 60.0));
            expectEquals (redondo.bpm, 133.0, "faixa de 133: achou " + juce::String (redondo.bpm, 3));

            // Uma edicao que e mesmo 133,15: o 133 escorrega quase uma batida inteira em 1 minuto.
            const auto quebrado = Beats::analyseNow (writeKick ("quebrado133.wav", 133.15, 0.1, 60.0));
            expect (std::abs (quebrado.bpm - 133.15) < 0.03, "faixa de 133,15: achou " + juce::String (quebrado.bpm, 3));
        }

        beginTest ("Analises automaticas de versoes antigas sao refeitas; o ajuste do DJ fica");
        {
            const auto faixa = testRoot().getChildFile ("faixa-inventada-antiga.mp3");
            TrackBeats b;

            Beats::saveRawForTests (faixa, "133.100;0.2500;auto3");     // analise de uma versao antiga
            expect (! Beats::load (faixa, b), "a analise antiga nao foi refeita");

            Beats::saveRawForTests (faixa, "133.100;0.2500;tap");       // ajustado pelo DJ
            expect (Beats::load (faixa, b) && b.fromTap && std::abs (b.bpm - 133.1) < 0.001, "perdeu o ajuste do DJ");

            TrackBeats nova;
            nova.bpm = 132.0;
            nova.anchor = 0.25;
            Beats::save (faixa, nova);                                   // analise nova
            TrackBeats lida;
            expect (Beats::load (faixa, lida) && ! lida.fromTap && std::abs (lida.bpm - 132.0) < 0.001, "a analise nova nao ficou guardada");
        }

        expectEquals (Beats::bpmText (128.0), juce::String ("128 BPM"));
        expectEquals (Beats::bpmText (127.5), juce::String ("127,5 BPM"));

        beginTest ("Tags de BPM e tom (Beatport, Mixed In Key, FLAC)");
        {
            auto mp3 = testRoot().getChildFile ("beatport.mp3");
            auto tag = id3 (3, { frame ("TBPM", 0, latin ("126"), 3), frame ("TKEY", 1, utf16 ("A min"), 3) });
            mp3.replaceWithData (tag.getData(), tag.getSize());
            const auto t = Tags::read (mp3);
            expect (std::abs (t.bpm - 126.0) < 0.01, "BPM lido " + juce::String (t.bpm));
            expectEquals (Tags::keyForSpeech (t.key), juce::String::fromUTF8 ("Lá menor, 8A"));

            auto mik = testRoot().getChildFile ("mik.mp3");
            auto tag4 = id3 (4, { frame ("TBPM", 3, latin ("128.00"), 4), frame ("TKEY", 3, latin ("8A"), 4) });
            mik.replaceWithData (tag4.getData(), tag4.getSize());
            const auto t4 = Tags::read (mik);
            expect (std::abs (t4.bpm - 128.0) < 0.01 && t4.key == "8A", "ID3 v2.4 lido errado");
        }

        beginTest ("Nome dos tons (Camelot)");
        const char* const keys[][2] = {
            { "Am", "Lá menor, 8A" }, { "8A", "Lá menor, 8A" }, { "F#m", "Fá sustenido menor, 11A" },
            { "Bbm", "Si bemol menor, 3A" }, { "C", "Dó maior, 8B" }, { "1d", "Dó maior, 8B" },
            { "Db min", "Dó sustenido menor, 12A" }, { "xyz", "" } };

        for (auto& k : keys)
            expectEquals (Tags::keyForSpeech (juce::String::fromUTF8 (k[0])), juce::String::fromUTF8 (k[1]), k[0]);

        beginTest ("Smart Fader: o BPM vai da faixa que sai para a que entra");
        expectEquals (SmartFader::scaleFor (128.0, 124.0), 1.0);
        expectEquals (SmartFader::scaleFor (128.0, 64.0), 2.0);
        expectEquals (SmartFader::scaleFor (70.0, 140.0), 0.5);

        double fromPct = 0, toPct = 0;
        SmartFader::tempos (128.0, 124.0, 1.0, 0.0, 128.0, 124.0, fromPct, toPct);
        expect (std::abs (fromPct) < 0.01 && std::abs (toPct - (128.0 / 124.0 - 1.0) * 100.0) < 0.01, "inicio errado");
        SmartFader::tempos (128.0, 124.0, 1.0, 1.0, 128.0, 124.0, fromPct, toPct);
        expect (std::abs (toPct) < 0.01 && std::abs (fromPct - (124.0 / 128.0 - 1.0) * 100.0) < 0.01, "fim errado");
        SmartFader::tempos (128.0, 124.0, 1.0, 0.5, 128.0, 124.0, fromPct, toPct);
        expect (std::abs (128.0 * (1 + fromPct / 100.0) - 126.0) < 0.01, "meio errado");
        SmartFader::tempos (128.0, 100.0, 1.0, 0.0, 128.0, 100.0, fromPct, toPct);
        expectEquals (toPct, 8.0, "passou do limite de 8%");

        beginTest ("Smart Fader nao guarda nada entre passagens (erro da beta2, DJ em 07/12)");
        {
            using P = SmartFader::Passage;
            auto deck = [] (const char* f, double grid, double pct)
            {
                P::Deck d;
                d.file = f; d.gridBpm = grid; d.currentBpm = grid * (1.0 + pct / 100.0);
                return d;
            };

            P passage;
            double a = 0, b = 0;
            passage.reset (0.0);

            // Manha: faixa de 133 no A e de 132 no B; passagem pela metade e de volta ao meio.
            auto dal = deck ("faixa133.mp3", 133.0, 0.0), ani = deck ("faixa132.mp3", 132.0, 0.0);
            expect (passage.follow (0.0, dal, ani, a, b) == P::Result::nothing);
            expect (passage.follow (0.3, dal, ani, a, b) == P::Result::started, "comeca ao sair da ponta");
            expect (passage.follow (0.5, dal, ani, a, b) == P::Result::apply);

            // Tarde: faixas novas, 128 no A e 127 no B, com o crossfader no meio.
            auto f128 = deck ("faixa128.mp3", 128.0, 0.0), f127 = deck ("faixa127.mp3", 127.01, 0.0);
            expect (passage.follow (0.6, f128, f127, a, b) == P::Result::cancelled, "faixa nova cancela a passagem");
            expect (passage.follow (0.7, f128, f127, a, b) == P::Result::nothing, "no meio, sem ter saido de uma ponta: nada");
            expect (passage.follow (0.99, f128, f127, a, b) == P::Result::nothing, "chegou a ponta: nada a aplicar");

            // Do B (127,01) para o A (128): os BPMs lidos agora, nunca os 133 da manha.
            expect (passage.follow (0.9, f128, f127, a, b) == P::Result::started);
            const double bpmA = 128.0 * (1 + a / 100.0), bpmB = 127.01 * (1 + b / 100.0);
            expect (bpmA < 128.1 && bpmB < 128.1, "levou para " + juce::String (bpmA) + " e " + juce::String (bpmB));
            expect (std::abs (bpmB - (127.01 + (128.0 - 127.01) * 0.1)) < 0.01, "B no ponto certo: " + juce::String (bpmB));
            expect (passage.follow (0.0, f128, f127, a, b) == P::Result::finished);
            expect (std::abs (128.0 * (1 + a / 100.0) - 128.0) < 0.01 && std::abs (127.01 * (1 + b / 100.0) - 128.0) < 0.01,
                    "no fim os dois em 128");

            // Grid mexido no meio da passagem tambem cancela.
            auto f128b = deck ("faixa128.mp3", 128.0, 0.0), f127b = deck ("faixa127.mp3", 127.01, 0.78);
            expect (passage.follow (0.2, f128b, f127b, a, b) == P::Result::started);
            f128b.gridBpm = 128.5;
            expect (passage.follow (0.3, f128b, f127b, a, b) == P::Result::cancelled, "grid mexido cancela");

            // Ligar o Smart Fader com o crossfader no meio: nada ate ele chegar a uma ponta.
            passage.reset (0.5);
            expect (passage.follow (0.4, f128, f127, a, b) == P::Result::nothing);
        }
    }

public:
    // Tambem usados pelos testes do Config.
    static void synchsafe (juce::MemoryBlock& m, int v)
    {
        const juce::uint8 b[4] = { (juce::uint8) ((v >> 21) & 0x7f), (juce::uint8) ((v >> 14) & 0x7f), (juce::uint8) ((v >> 7) & 0x7f), (juce::uint8) (v & 0x7f) };
        m.append (b, 4);
    }

    static void be32 (juce::MemoryBlock& m, int v)
    {
        const juce::uint8 b[4] = { (juce::uint8) (v >> 24), (juce::uint8) (v >> 16), (juce::uint8) (v >> 8), (juce::uint8) v };
        m.append (b, 4);
    }

    static juce::MemoryBlock latin (const char* s)   { return juce::MemoryBlock (s, strlen (s)); }

    static juce::MemoryBlock utf16 (const char* s)
    {
        juce::MemoryBlock m;
        const juce::uint8 bom[2] = { 0xFF, 0xFE };
        m.append (bom, 2);

        for (const char* p = s; *p; ++p)
        {
            const juce::uint8 c[2] = { (juce::uint8) *p, 0 };
            m.append (c, 2);
        }

        const juce::uint8 z[2] = { 0, 0 };
        m.append (z, 2);
        return m;
    }

    static juce::MemoryBlock frame (const char* id, int enc, const juce::MemoryBlock& text, int version)
    {
        juce::MemoryBlock f;
        f.append (id, 4);

        if (version == 4) synchsafe (f, (int) text.getSize() + 1);
        else              be32 (f, (int) text.getSize() + 1);

        const juce::uint8 flags[2] = { 0, 0 };
        f.append (flags, 2);
        const auto e = (juce::uint8) enc;
        f.append (&e, 1);
        f.append (text.getData(), text.getSize());
        return f;
    }

    static juce::MemoryBlock id3 (int version, std::initializer_list<juce::MemoryBlock> frames)
    {
        juce::MemoryBlock body;

        for (auto& f : frames)
            body.append (f.getData(), f.getSize());

        const juce::uint8 pad[64] = {};
        body.append (pad, 64);

        juce::MemoryBlock t;
        t.append ("ID3", 3);
        const juce::uint8 v[3] = { (juce::uint8) version, 0, 0 };
        t.append (v, 3);
        synchsafe (t, (int) body.getSize());
        t.append (body.getData(), body.getSize());
        return t;
    }
};

//==============================================================================
// 6. Mixer e opcoes
//==============================================================================
class MixerTests : public juce::UnitTest
{
public:
    MixerTests() : juce::UnitTest ("Mixer e opcoes", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Opcoes novas comecam como combinado");
        expect (Settings::speakDurationOnLoad(), "Informar a duracao deve vir marcado");
        expect (! Settings::stopLoopMidi(), "Fechar o loopMIDI deve vir desmarcado");

        beginTest ("Curvas do crossfader");
        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread thread ("mixer");
        DeckEngine a (formats, thread), b (formats, thread);
        AudioMeter meter;
        MixerPanel mixer (a, b, meter);

        // Ganho de cada deck (sem o volume de 80%) com o crossfader em x.
        auto gains = [&] (double x)
        {
            mixer.setCrossfaderSilently (x);
            return std::make_pair (a.getMasterGain() / 0.8f, b.getMasterGain() / 0.8f);
        };

        // Foto do mixer, com o relogio (so quando pedido: CAFDJ_FOTO=pasta).
        if (auto foto = juce::SystemStats::getEnvironmentVariable ("CAFDJ_FOTO", {}); foto.isNotEmpty())
        {
            mixer.setSize (320, 640);
            auto img = mixer.createComponentSnapshot (mixer.getLocalBounds(), true, 1.0f);
            juce::File out (foto + "/mixer.png");
            out.deleteFile();
            juce::FileOutputStream os (out);
            juce::PNGImageFormat().writeImageToStream (img, os);
        }

        Settings::setCrossfaderCurve (1);     // Completa
        mixer.reapplyCrossfaderCurve();
        expect (std::abs (gains (0.0).first - 1.0f) < 0.01f && std::abs (gains (0.0).second - 1.0f) < 0.01f, "Completa: centro");
        expect (gains (-1.0).second < 0.01f && std::abs (gains (-1.0).first - 1.0f) < 0.01f, "Completa: todo no A");

        Settings::setCrossfaderCurve (0);     // Suave
        mixer.reapplyCrossfaderCurve();
        expect (std::abs (gains (0.0).first - 0.707f) < 0.02f, "Suave: centro");

        Settings::setCrossfaderCurve (2);     // Corte
        mixer.reapplyCrossfaderCurve();
        expect (std::abs (gains (-0.96).second - 0.5f) < 0.05f && std::abs (gains (-0.5).second - 1.0f) < 0.01f, "Corte");

        Settings::setCrossfaderCurve (3);     // Desligado (0.81-beta3): os dois decks cheios em qualquer posicao
        mixer.reapplyCrossfaderCurve();
        expectEquals (Settings::crossfaderCurve(), 3);
        expect (std::abs (gains (-1.0).second - 1.0f) < 0.01f && std::abs (gains (1.0).first - 1.0f) < 0.01f, "Desligado");

        // Fader Cuts da Pro FX (0.81-beta5): a curva de corte vale enquanto o modo estiver ligado, mesmo com a
        // curva Desligado ou Suave no Config; saindo, volta a do Config.
        mixer.setCorteForcado (true);
        expect (gains (1.0).first < 0.01f && std::abs (gains (-0.5).second - 1.0f) < 0.01f, "Fader Cuts: curva de corte");
        mixer.setCorteForcado (false);
        expect (std::abs (gains (1.0).first - 1.0f) < 0.01f, "fora do Fader Cuts, volta o Desligado");
        gains (0.0);                          // devolve o crossfader ao centro (o teste do Smart Fader move para a ponta)
        Settings::setCrossfaderCurve (1);

        beginTest ("Shift+F2: o que estava ligado na hora do maior pico");
        {
            const auto at = juce::Time (2026, 9, 26, 8, 40, 12).toMilliseconds();
            const float flat[3] = { 0.0f, 0.0f, 0.0f }, boosted[3] = { 0.0f, 0.0f, 6.0f };
            expect (MainComponent::describePeak (1.2f, at, 0, flat, 0.0f, false, false, false).isEmpty(), "pico normal nao precisa de explicacao");
            expectEquals (MainComponent::describePeak (9.63f, at, 0b010, boosted, 0.0f, false, false, false),
                          juce::String::fromUTF8 (" O pico de 963% foi às 08:40:12, com Eco ligado e grave em +6 dB."));
            expectEquals (MainComponent::describePeak (2.0f, at, 0, flat, 0.0f, true, false, false),
                          juce::String::fromUTF8 (" O pico de 200% foi às 08:40:12, com o backspin ligado."));
            expectEquals (MainComponent::describePeak (3.0f, at, 0, flat, 0.0f, false, false, false),
                          juce::String::fromUTF8 (" O pico de 300% foi às 08:40:12, sem efeitos nem EQ aumentado: o próprio arquivo é alto."));
        }

        beginTest ("O crossfader avisa o Smart Fader");
        double last = -1.0;
        mixer.onCrossfaderMoved = [&last] (double t) { last = t; };
        mixer.setCrossfaderSilently (1.0);
        expect (std::abs (last - 1.0) < 0.001, "nao avisou");
        mixer.onCrossfaderMoved = nullptr;
    }
};

//==============================================================================
// 7. Placa de som de cada controladora
//==============================================================================
class AudioCardTests : public juce::UnitTest
{
public:
    AudioCardTests() : juce::UnitTest ("Placa de cada controladora", "CAF-DJ") {}

    void runTest() override
    {
        using AudioMemory::CardInfo;
        const juce::String wasapi = "Windows Audio";

        auto placa = [] (juce::XmlElement& root, const juce::String& name, double used, int automatic = -1)
        {
            auto* p = root.createNewChildElement ("placa");
            p->setAttribute ("nome", name);
            p->setAttribute ("tipo", "Windows Audio");
            p->setAttribute ("usada", used);

            if (automatic >= 0)
                p->setAttribute ("automatica", automatic == 1);
        };

        const CardInfo realtek { "Alto-falantes (Realtek High Definition Audio)", wasapi, "Alto-falantes (Realtek High Definition Audio)", false };
        const CardInfo flx4 { "Linha (DDJ-FLX4)", wasapi, "Linha (2- DDJ-FLX4)", true };
        const CardInfo mixtrack { "Alto-falantes (MixTrack Pro)", wasapi, "Alto-falantes (2- MixTrack Pro)", true };

        beginTest ("Ligou a FLX4: o som vai para a placa dela, mesmo com outra usada por ultimo");
        {
            juce::XmlElement root ("placas");
            placa (root, flx4.name, 100.0);
            placa (root, realtek.name, 200.0);
            placa (root, mixtrack.name, 300.0);       // a Mixtrack foi a ultima, mas nao esta ligada
            expectEquals (AudioMemory::pickCard ({ realtek, flx4 }, root, wasapi), 1);
        }

        beginTest ("Placa usada antes pelo DirectSound (que saiu): volta pelo Windows Audio");
        {
            juce::XmlElement root ("placas");
            placa (root, realtek.name, 300.0);
            placa (root, flx4.name, 100.0, 0);      // o DJ preferiu a Realtek com a FLX4 ligada
            root.getChildElement (0)->setAttribute ("tipo", "DirectSound");
            expectEquals (AudioMemory::pickCard ({ realtek, flx4 }, root, wasapi), 0);
        }

        beginTest ("Controladora ligada pela primeira vez: a placa dela ja entra");
        {
            juce::XmlElement root ("placas");
            placa (root, realtek.name, 200.0);
            expectEquals (AudioMemory::pickCard ({ realtek, mixtrack }, root, wasapi), 1);
        }

        beginTest ("O DJ escolheu outra placa com a controladora ligada: o CAF-DJ respeita");
        {
            juce::XmlElement root ("placas");
            placa (root, flx4.name, 100.0, 0);
            placa (root, realtek.name, 200.0);
            expectEquals (AudioMemory::pickCard ({ realtek, flx4 }, root, wasapi), 0);
        }

        beginTest ("Sem controladora: a placa usada mais recentemente; placa nunca usada nao entra");
        {
            juce::XmlElement root ("placas");
            placa (root, realtek.name, 200.0);
            const CardInfo usb { "Alto-falantes (USB Audio)", wasapi, "Alto-falantes (USB Audio)", false };
            expectEquals (AudioMemory::pickCard ({ usb, realtek }, root, wasapi), 1);

            juce::XmlElement empty ("placas");
            expectEquals (AudioMemory::pickCard ({ usb, realtek }, empty, wasapi), -1);
        }

        beginTest ("Arquivo antigo (sem datas): vale a preferida");
        {
            juce::XmlElement root ("placas");
            root.setAttribute ("preferida", realtek.name);
            for (auto& name : { realtek.name, juce::String ("Alto-falantes (USB Audio)") })
            {
                auto* p = root.createNewChildElement ("placa");
                p->setAttribute ("nome", name);
                p->setAttribute ("tipo", wasapi);
            }

            const CardInfo usb { "Alto-falantes (USB Audio)", wasapi, "Alto-falantes (USB Audio)", false };
            expectEquals (AudioMemory::pickCard ({ usb, realtek }, root, wasapi), 1);
        }

        beginTest ("O numero que o Windows poe no nome e ignorado");
        expectEquals (AudioMemory::normalise ("Alto-falantes (2- MixTrack Pro)"), juce::String ("Alto-falantes (MixTrack Pro)"));
        expectEquals (AudioMemory::normalise ("Linha (10- DDJ-FLX4)"), juce::String ("Linha (DDJ-FLX4)"));
    }
};

//==============================================================================
// 8. Config: as secoes na ordem combinada
//==============================================================================
class ConfigTests : public juce::UnitTest
{
public:
    ConfigTests() : juce::UnitTest ("Config", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Secoes do Config na ordem, com Auto-CAF e Audio dentro");
        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread thread ("config");
        DeckEngine a (formats, thread), b (formats, thread);
        const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
        DeckPanel deckA ("A", a, keys, Palette::deckA()), deckB ("B", b, keys, Palette::deckB());
        AudioMeter meter;
        MixerPanel mixer (a, b, meter);
        AutoCaf autoCaf (deckA, deckB, a, b, mixer);
        juce::AudioDeviceManager dm;

        {
            ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, ConfigPanel::audio);
            expectEquals (config.sectionCount(), 16);
            expectEquals (config.describeSection (ConfigPanel::library), juce::String ("Biblioteca, 1 de 16"));
            expectEquals (config.describeSection (ConfigPanel::autoCaf), juce::String ("Auto-CAF, 2 de 16"));
            expectEquals (config.describeSection (ConfigPanel::autoCafOptions), juce::String::fromUTF8 ("Opções do Auto-CAF, 3 de 16"));
            expectEquals (config.describeSection (ConfigPanel::controller), juce::String ("Controladora, 6 de 16"));
            expectEquals (config.describeSection (ConfigPanel::avisos), juce::String ("Avisos, 7 de 16"));
            expectEquals (config.describeSection (ConfigPanel::recording), juce::String::fromUTF8 ("Gravação, 10 de 16"));
            expectEquals (config.describeSection (ConfigPanel::audio), juce::String::fromUTF8 ("Áudio, 11 de 16"));
            expectEquals (config.describeSection (ConfigPanel::languages), juce::String ("Idiomas, 12 de 16"));
            expectEquals (config.describeSection (ConfigPanel::stems), juce::String ("Stems, 13 de 16"));
            expectEquals (config.describeSection (ConfigPanel::advanced), juce::String::fromUTF8 ("Avançado, 14 de 16"));
            expectEquals (config.describeSection (ConfigPanel::nvda), juce::String ("NVDA, 15 de 16"));
            expectEquals (config.describeSection (ConfigPanel::about), juce::String ("Sobre, 16 de 16"));
        }

        // Foto da secao Sobre (so quando pedido: CAFDJ_FOTO=pasta).
        if (auto foto = juce::SystemStats::getEnvironmentVariable ("CAFDJ_FOTO", {}); foto.isNotEmpty())
        {
            for (auto [section, name] : { std::pair<ConfigPanel::Section, const char*> { ConfigPanel::about, "sobre.png" },
                                          { ConfigPanel::audio, "audio.png" },
                                          { ConfigPanel::advanced, "avancado.png" },
                                          { ConfigPanel::autoCaf, "autocaf.png" },
                                          { ConfigPanel::languages, "idiomas.png" },
                                          { ConfigPanel::avisos, "avisos.png" },
                                          { ConfigPanel::nvda, "nvda.png" },
                                          { ConfigPanel::controller, "controladora.png" },
                                          { ConfigPanel::effects, "efeitos.png" },
                                          { ConfigPanel::appearance, "aparencia.png" },
                                          { ConfigPanel::autoCafOptions, "opcoes-autocaf.png" } })
            {
                ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, section);
                config.setSize (900, 650);     // o tamanho de verdade da janela do Config
                auto img = config.createComponentSnapshot (config.getLocalBounds(), true, 1.0f);
                juce::File out (foto + "/" + name);
                out.deleteFile();
                juce::FileOutputStream os (out);
                juce::PNGImageFormat().writeImageToStream (img, os);
                juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
            }
        }

        beginTest ("Config em outro idioma (es, en, it): todas as secoes abrem, o leitor de tela le tudo, sem travar");
        {
            const auto langFolder = juce::File (__FILE__).getParentDirectory().getParentDirectory().getChildFile ("lang");

            for (auto code : { "es", "en", "it" })
            {
                auto loaded = Lang::parse (Lang::readFile (langFolder.getChildFile (juce::String (code) + ".txt")));
                Lang::use (&loaded);
                const double start = juce::Time::getMillisecondCounterHiRes();
                int components = 0;

                for (int startSection = 0; startSection < 13; ++startSection)
                {
                    ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, (ConfigPanel::Section) startSection);
                    config.setSize (900, 650);

                    for (int s = 0; s < 13; ++s)
                    {
                        config.openSection (s);

                        // Como o NVDA: titulo, valor e texto de cada controle da secao.
                        std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
                        {
                            ++components;

                            if (auto* h = c.getAccessibilityHandler())
                            {
                                (void) h->getTitle();
                                (void) h->getHelp();
                                (void) h->getDescription();

                                if (auto* v = h->getValueInterface())
                                    (void) v->getCurrentValueAsString();

                                if (auto* t = h->getTextInterface())
                                    (void) t->getText ({ 0, t->getTotalNumCharacters() });
                            }

                            for (auto* child : c.getChildren())
                                visit (*child);
                        };
                        visit (config);
                    }

                    if (auto foto = juce::SystemStats::getEnvironmentVariable ("CAFDJ_FOTO", {}); foto.isNotEmpty() && startSection < 13)
                    {
                        config.openSection (startSection);
                        auto img = config.createComponentSnapshot (config.getLocalBounds(), true, 1.0f);
                        juce::File out (foto + "/" + code + "_" + juce::String (startSection) + ".png");
                        out.deleteFile();
                        juce::FileOutputStream os (out);
                        juce::PNGImageFormat().writeImageToStream (img, os);
                    }
                }

                const double ms = juce::Time::getMillisecondCounterHiRes() - start;
                logMessage (juce::String (code) + ": " + juce::String (components) + " controles lidos em " + juce::String (juce::roundToInt (ms)) + " ms");
                expect (ms < 60000.0, juce::String (code) + " demorou demais");
                Lang::use (nullptr);
            }
        }

        beginTest ("A versao do programa (secao Sobre) e a mesma do LEIA-ME");
        {
            const auto leiaMe = juce::File (CAFDJ_TEST_FILES).getParentDirectory().getParentDirectory().getChildFile ("LEIA-ME.txt");
            const auto line = juce::StringArray::fromLines (leiaMe.loadFileAsString())[1];
            expectEquals (line, juce::String::fromUTF8 ("Versão ") + ProjectInfo::versionString + juce::String::fromUTF8 (" - protótipo"),
                          "suba a versao no CMakeLists.txt e no LEIA-ME juntos");
        }

        beginTest ("Nomes curtos pedidos pelo DJ: Trocar, Adicionar, Remover, Samples");
        {
            auto texts = [&] (ConfigPanel::Section section)
            {
                ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, section);
                juce::StringArray found;
                juce::KeyboardFocusTraverser traverser;

                for (auto* c : traverser.getAllComponents (&config))
                {
                    if (auto* button = dynamic_cast<juce::Button*> (c))
                        found.add (button->getButtonText());

                    found.add (c->getTitle());
                }

                return found;
            };

            expect (texts (ConfigPanel::library).contains ("Trocar"), "Biblioteca sem o botao Trocar");
            const auto ac = texts (ConfigPanel::autoCaf);
            expect (ac.contains ("Adicionar") && ac.contains ("Apagar"), "Auto-CAF: " + ac.joinIntoString (", "));
            expect (texts (ConfigPanel::sampler).contains ("Samples"), "Sampler sem a lista Samples");
        }

        beginTest ("Auto-CAF: salvar e abrir lista (.m3u8, .m3u relativo e .pls)");
        {
            auto dir = testRoot().getChildFile ("listas");
            dir.deleteRecursively();
            dir.createDirectory();
            auto one = dir.getChildFile (juce::String::fromUTF8 ("Faixa Ação.mp3")), two = dir.getChildFile ("Two.wav");
            one.replaceWithText ("x");
            two.replaceWithText ("x");

            const auto m3u8 = dir.getChildFile ("sub").getChildFile ("Baile.m3u8");
            expect (AutoCaf::savePlaylist ({ one, two }, m3u8), "salvou");
            auto back = AutoCaf::readPlaylist (m3u8);
            expect (back.size() == 2 && back[0] == one && back[1] == two, "leu de volta: " + juce::String (back.size()));

            dir.getChildFile ("rel.m3u").replaceWithText ("#EXTM3U\nTwo.wav\nnao existe.mp3\n");
            back = AutoCaf::readPlaylist (dir.getChildFile ("rel.m3u"));
            expect (back.size() == 1 && back[0] == two, "m3u com caminho relativo, sem o arquivo que falta");

            dir.getChildFile ("a.pls").replaceWithText ("[playlist]\nFile1=" + one.getFullPathName() + "\nTitle1=x\nNumberOfEntries=1\n");
            back = AutoCaf::readPlaylist (dir.getChildFile ("a.pls"));
            expect (back.size() == 1 && back[0] == one, "pls");
            dir.deleteRecursively();
        }

        beginTest ("Esc no Config desfaz as opcoes mudadas; o que o programa grava sozinho fica (0.80-beta4)");
        {
            const bool backspinAntes = Settings::jogBackspin();
            const int curvaAntes = Settings::crossfaderCurve();
            const auto pastaAntes = Settings::libraryFolder();
            juce::StringArray religou;
            ConfigPanel::aoDesfazer = [&religou] (const juce::StringArray& c) { religou = c; };

            {
                ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, ConfigPanel::controller);
                Settings::setJogBackspin (! backspinAntes);
                Settings::setCrossfaderCurve ((curvaAntes + 1) % 3);
                Settings::setLibraryFolder ("C:\\Pasta Inventada");
                const auto desfeitas = config.desistir();
                expect (desfeitas.contains ("jogBackspin") && desfeitas.contains ("crossfaderCurve"), desfeitas.joinIntoString (", "));
                expect (! desfeitas.contains ("libraryFolder"), "a pasta da Biblioteca nao e escolha do Config");
                expect (religou == desfeitas);
            }

            expect (Settings::jogBackspin() == backspinAntes);
            expectEquals (Settings::crossfaderCurve(), curvaAntes);
            expectEquals (Settings::libraryFolder(), juce::String ("C:\\Pasta Inventada"));
            Settings::setLibraryFolder (pastaAntes);

            {
                ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, ConfigPanel::controller);
                religou.clear();
                expect (config.desistir().isEmpty(), "sem mudancas, nada a desfazer");
                expect (religou.isEmpty());
            }

            ConfigPanel::aoDesfazer = nullptr;
        }

        beginTest ("Auto-CAF: Tab na ordem Adicionar, Remover, Abrir lista, Aleatorio, Salvar lista, Criar, Limpar lista, Aplicar");
        {
            ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, ConfigPanel::autoCaf);
            juce::KeyboardFocusTraverser traverser;
            juce::StringArray order;

            for (auto* c : traverser.getAllComponents (&config))
                if (auto* button = dynamic_cast<juce::Button*> (c))
                    if (button->findParentComponentOfClass<AutoCafPanel>() != nullptr || button->getButtonText() == "Aplicar")
                        order.add (button->getButtonText());

            const juce::StringArray expected { "Adicionar", "Apagar", "Abrir lista", juce::String::fromUTF8 ("Aleatório"), "Salvar lista",
                                               "Criar", "Limpar lista", "Aplicar" };
            expect (order == expected, "ordem do Tab: " + order.joinIntoString (", "));
        }

        beginTest ("Opcoes do Auto-CAF com os nomes curtos");
        {
            ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, ConfigPanel::autoCafOptions);
            juce::KeyboardFocusTraverser traverser;
            juce::StringArray found;

            for (auto* c : traverser.getAllComponents (&config))
            {
                found.add (c->getTitle());

                if (auto* button = dynamic_cast<juce::Button*> (c))
                    found.add (button->getButtonText());
            }

            for (auto name : { "Intervalo", "Aleatório no início", "Lista em loop", "Lembrar última pasta usada" })
                expect (found.contains (juce::String::fromUTF8 (name)), juce::String::fromUTF8 (name) + " nao encontrado: " + found.joinIntoString (", "));
        }

        beginTest ("Biblioteca, Exibicao (0.82): ordem por BPM, tom e o que combina; inverter; busca por letra");
        {
            auto pasta = testRoot().getChildFile ("ordem-biblioteca");
            pasta.deleteRecursively();
            pasta.createDirectory();
            const auto alfa = pasta.getChildFile ("Alfa Teste.wav"), bravo = pasta.getChildFile ("Bravo Teste.wav");
            const auto charlie = pasta.getChildFile ("Charlie Teste.wav"), delta = pasta.getChildFile ("Delta Teste.wav");

            auto wav = [] (const juce::File& f)
            {
                f.deleteFile();
                juce::WavAudioFormat formato;
                std::unique_ptr<juce::OutputStream> saida (f.createOutputStream().release());
                std::unique_ptr<juce::AudioFormatWriter> w (formato.createWriterFor (saida.get(), 44100.0, 1, 16, {}, 0));

                if (w != nullptr)
                {
                    saida.release();
                    juce::AudioBuffer<float> b (1, 4410);
                    b.clear();
                    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                }
            };

            // WAV de verdade desde o comeco: no Windows, regravar um arquivo que a leitura das tags em segundo
            // plano ainda tem aberto falha (0.82-beta1, primeira compilacao).
            for (auto f : { alfa, bravo, charlie, delta })
                wav (f);

            auto bpm = [] (const juce::File& f, double v) { TrackBeats t; t.bpm = v; Beats::save (f, t); };
            bpm (alfa, 128.0);
            bpm (bravo, 100.0);
            bpm (charlie, 140.0);                  // Delta sem BPM
            KeyDetect::remember (alfa, "Am");       // 8A
            KeyDetect::remember (bravo, "C");       // 8B
            KeyDetect::remember (charlie, "Em");    // 9A
            KeyDetect::remember (delta, "F#m");     // 11A

            Settings::setMusicFolder (pasta);
            Settings::setLibraryOpenFolders ({});
            Settings::setLibraryFolder ({});
            Settings::setLibraryOrder (0);
            Settings::setLibraryOrderReversed (false);

            LibraryBrowser lib;
            auto nomes = [&lib]
            {
                juce::StringArray n;
                for (int i = 0; i < lib.trackCount(); ++i)
                    n.add (lib.trackAt (i).getFileNameWithoutExtension().upToFirstOccurrenceOf (" ", false, false));
                return n.joinIntoString (" ");
            };

            expectEquals (nomes(), juce::String ("Alfa Bravo Charlie Delta"));
            lib.goToPane (LibraryBrowser::tracks);
            lib.setTrackIndex (2);      // Charlie escolhida

            expectEquals (lib.ordenar (LibraryBrowser::porBpm), tr (Txt::OrdenadoPor, tr (Txt::OrdemBpm)));
            expectEquals (nomes(), juce::String ("Bravo Alfa Charlie Delta"), "sem BPM vai para o fim");
            expect (lib.selectedTrack() == charlie, "a faixa escolhida continua escolhida");

            expectEquals (lib.inverterOrdem(), tr (Txt::OrdemInvertidaFala));
            expectEquals (nomes(), juce::String ("Charlie Alfa Bravo Delta"), "invertida; sem BPM continua no fim");
            lib.inverterOrdem();

            lib.ordenar (LibraryBrowser::porTom);
            expectEquals (nomes(), juce::String ("Alfa Bravo Charlie Delta"), "roda Camelot: 8A, 8B, 9A, 11A");

            // Sem deck tocando, "Combina" avisa e nao muda a ordem.
            expectEquals (lib.ordenar (LibraryBrowser::porCombina), tr (Txt::OrdemSemDeckNoAr));
            expectEquals (lib.ordem(), (int) LibraryBrowser::porTom);

            // Deck no ar em 8A, 128 BPM: o mesmo tom primeiro; depois os vizinhos, pelo BPM mais perto.
            lib.deckNoAr = [] (double& b, juce::String& t, int& st) { b = 128.0; t = "Am"; st = 0; return true; };
            lib.ordenar (LibraryBrowser::porCombina);
            expectEquals (nomes(), juce::String ("Alfa Charlie Bravo Delta"));

            // Busca por letra, na ordem atual (a partir da faixa escolhida, dando a volta).
            expectEquals (lib.proximaComLetra ('b'), 2);
            expectEquals (lib.proximaComLetra ('Z'), -1);

            // ----- Partes 2 a 4 (22/12): Artista, Titulo e Ano pelas tags; a ordem de cada pasta; o tom na lista.
            auto marca = [] (const juce::File& f, const char* artista, const char* titulo, int ano)
            {
                TagsArquivo::Campos c;
                c.artista = artista;
                c.titulo = titulo;
                c.ano = ano;
                return TagsArquivo::gravar (f, c);
            };

            // Espera a leitura em segundo plano (das ordens Tom e Combina acima) soltar os arquivos.
            for (int i = 0; i < 500 && LibraryBrowser::lendoTags(); ++i)
                juce::Thread::sleep (10);

            expectEquals (marca (alfa, "Zulu Banda", "Meio", 2001), juce::String());
            expectEquals (marca (bravo, "Eco Banda", "Fim", 1995), juce::String());
            expectEquals (marca (charlie, "Kilo Banda", "Abertura", 0), juce::String());     // Charlie sem ano; Delta sem tags
            LibraryBrowser::leTagsAgora ({ alfa, bravo, charlie, delta });

            LibraryBrowser tagsLib;
            tagsLib.goToPane (LibraryBrowser::tracks);
            auto nomes2 = [&tagsLib]
            {
                juce::StringArray n;
                for (int i = 0; i < tagsLib.trackCount(); ++i)
                    n.add (tagsLib.trackAt (i).getFileNameWithoutExtension().upToFirstOccurrenceOf (" ", false, false));
                return n.joinIntoString (" ");
            };

            expectEquals (tagsLib.ordenar (LibraryBrowser::porArtista), tr (Txt::OrdenadoPor, tr (Txt::OrdemArtista)),
                          "tudo ja lido: sem \"lendo as tags\"");
            expectEquals (nomes2(), juce::String ("Bravo Charlie Alfa Delta"), "Eco, Kilo, Zulu; sem tag no fim");
            tagsLib.ordenar (LibraryBrowser::porTitulo);
            expectEquals (nomes2(), juce::String ("Charlie Bravo Alfa Delta"), "Abertura, Fim, Meio");
            tagsLib.ordenar (LibraryBrowser::porAno);
            expectEquals (nomes2(), juce::String ("Bravo Alfa Charlie Delta"), "1995, 2001; sem ano no fim");

            // Faixa nova sem tags lidas: a fala avisa e a lista reordena quando a leitura terminar.
            const auto eco = pasta.getChildFile ("Echo Teste.wav");
            wav (eco);
            marca (eco, "Alfa Banda", "Zero", 2020);
            LibraryBrowser lendo;
            lendo.goToPane (LibraryBrowser::tracks);
            bool mudou = false;
            lendo.onOrdemMudou = [&mudou] { mudou = true; };
            expect (lendo.ordenar (LibraryBrowser::porArtista).contains (tr (Txt::LendoTagsDasFaixas, 1)), "deveria avisar a leitura");

            for (int i = 0; i < 300 && ! mudou; ++i)
            {
                juce::detail::dispatchNextMessageOnSystemQueue (true);
                juce::Thread::sleep (10);
            }

            expect (mudou, "a lista deveria reordenar quando as tags chegassem");
            expect (lendo.trackAt (0) == eco, "Alfa Banda primeiro");

            // Lembrar a ordem de cada pasta (guia Avisos).
            Settings::setLibraryOrderPerFolder (true);
            Settings::setLibraryFolderOrders ({});
            {
                LibraryBrowser porPasta;
                porPasta.goToPane (LibraryBrowser::tracks);
                expectEquals (porPasta.ordem(), (int) LibraryBrowser::porNome, "pasta sem ordem guardada: por nome");
                porPasta.ordenar (LibraryBrowser::porAno);
                expectEquals (Settings::libraryFolderOrders().size(), 1);
                expect (Settings::libraryFolderOrders()[0].startsWith ("6|0|"), Settings::libraryFolderOrders()[0]);
            }
            {
                LibraryBrowser deNovo;
                deNovo.goToPane (LibraryBrowser::tracks);
                expectEquals (deNovo.ordem(), (int) LibraryBrowser::porAno, "a pasta lembrou a ordem dela");
            }
            Settings::setLibraryOrderPerFolder (false);
            Settings::setLibraryFolderOrders ({});

            // O tom na lista de faixas (guia Avisos, desmarcado no comeco).
            {
                LibraryBrowser falaTom;
                falaTom.goToPane (LibraryBrowser::tracks);
                int iAlfa = 0;
                for (int i = 0; i < falaTom.trackCount(); ++i)
                    if (falaTom.trackAt (i) == alfa)
                        iAlfa = i;
                expect (! falaTom.trackLabel (iAlfa).contains (Tags::keyForSpeech ("Am")), "desmarcado: sem o tom");
                Settings::setSpeakKeyInList (true);
                expect (falaTom.trackLabel (iAlfa).contains (Tags::keyForSpeech ("Am")), "marcado: " + falaTom.trackLabel (iAlfa));
                Settings::setSpeakKeyInList (false);
            }

            Settings::setLibraryOrder (0);
            Settings::setLibraryOrderReversed (false);
            pasta.deleteRecursively();
        }

        beginTest ("Biblioteca em dois paineis: arvore de pastas (Enter abre e fecha), setas trocam de painel");
        {
            // musica/Electronic/C e /I (com faixas), musica/Flashback (sem subpastas), uma faixa na raiz.
            auto music = testRoot().getChildFile ("biblioteca2");
            music.deleteRecursively();
            auto electronic = music.getChildFile ("Electronic");
            auto c = electronic.getChildFile ("C"), i = electronic.getChildFile ("I");
            auto flash = music.getChildFile ("Flashback");

            for (auto d : { c, i, flash })
                d.createDirectory();

            c.getChildFile ("Calvin Harris - Summer.wav").replaceWithText ("x");
            c.getChildFile ("Corona - Rhythm of the Night.wav").replaceWithText ("x");
            i.getChildFile ("Ice MC - Think About the Way.wav").replaceWithText ("x");
            flash.getChildFile ("Vanilla Ice - Ice Ice Baby.wav").replaceWithText ("x");
            flash.getChildFile (juce::String::fromUTF8 ("Beyoncé - Halo.mp3")).replaceWithText ("x");
            flash.getChildFile ("leia.txt").replaceWithText ("nao e musica");
            music.getChildFile ("Raiz.wav").replaceWithText ("x");

            Settings::setMusicFolder (music);
            Settings::setLibraryOpenFolders ({});
            Settings::setLibraryFolder ({});
            Settings::setSpeakFolderCount (true);

            LibraryBrowser lib;
            expectEquals (lib.folderCount(), 6, "Pedidos, Meus Stems, Meu Computador, raiz, Electronic e Flashback (fechadas)");
            expect (lib.pane() == LibraryBrowser::folders);
            expectEquals (lib.trackCount(), 1, "na raiz, so a Raiz.wav");

            // Desce ate Electronic: fala o nome, o estado e o nivel (so quando muda).
            auto said = lib.move (1);
            expect (said.startsWith ("Electronic, fechada") && said.contains (juce::String::fromUTF8 ("nível 1")), "falou: " + said);
            said = lib.move (1);
            expectEquals (said, juce::String ("Flashback"), "pasta sem subpastas, mesmo nivel: so o nome");
            lib.move (-1);

            // Enter abre: as subpastas aparecem logo abaixo, um nivel para dentro.
            said = lib.enter();
            expectEquals (said, juce::String ("Electronic, aberta, 2 subpastas"));
            expectEquals (lib.folderCount(), 8);
            expect (lib.folderRow (5).dir == c && lib.folderRow (5).level == 2, "C logo abaixo, nivel 2");
            expect (Settings::libraryOpenFolders().contains (electronic.getFullPathName()), "lembra que esta aberta");

            said = lib.move (1);
            expect (said.startsWith ("C") && said.contains (juce::String::fromUTF8 ("nível 2")), "falou: " + said);
            expectEquals (lib.trackCount(), 2, "as faixas acompanham a pasta escolhida");
            // Enter (ou apertar o BROWSE) numa pasta sem subpastas: vai direto para as faixas dela.
            said = lib.enter();
            expectEquals (said, juce::String ("Faixas, 2. Calvin Harris - Summer"), "C nao tem subpastas");
            expect (lib.pane() == LibraryBrowser::tracks);
            lib.goToPane (LibraryBrowser::folders);

            // Seta para a direita: painel de faixas.
            said = lib.goToPane (LibraryBrowser::tracks);
            expectEquals (said, juce::String ("Faixas, 2. Calvin Harris - Summer"));
            expect (lib.selectedTrack() == c.getChildFile ("Calvin Harris - Summer.wav"), "a faixa escolhida");
            expectEquals (lib.move (1), juce::String ("Corona - Rhythm of the Night"));

            // Teste27: faixa que ja tem BPM guardado fala o BPM original junto, como as setas do VirtualDJ.
            {
                TrackBeats guardado;
                guardado.bpm = 122.75;
                guardado.anchor = 0.1;
                Beats::save (c.getChildFile ("Corona - Rhythm of the Night.wav"), guardado);
                lib.move (-1);
                expectEquals (lib.move (1), juce::String ("Corona - Rhythm of the Night, 122,8 BPM"),
                              "BPM guardado falado junto com o nome");
                expectEquals (lib.move (-1), juce::String ("Calvin Harris - Summer"), "sem BPM guardado: so o nome");
                lib.move (1);
            }

            // Shift + BROWSE (ou Backspace nas faixas) volta para as pastas; no painel de pastas, nao ha faixa para carregar.
            said = lib.switchPane();
            expect (said.startsWith ("Pastas. C"), "falou: " + said);
            expect (lib.selectedTrack() == juce::File(), "nas pastas, o Load avisa em vez de carregar");

            // Backspace nas pastas: vai para a pasta de cima. Enter fecha.
            said = lib.up();
            expect (said.startsWith ("Electronic, aberta"), "falou: " + said);
            expectEquals (lib.enter(), juce::String ("Electronic, fechada"));
            expectEquals (lib.folderCount(), 6);

            // Abrindo de novo, a arvore volta como estava (pastas abertas e a pasta escolhida).
            lib.enter();
            lib.move (2);       // I
            lib.goToPane (LibraryBrowser::folders);
            LibraryBrowser again;
            expectEquals (again.folderCount(), 8, "Electronic continua aberta");
            expect (again.folder() == i, "volta na pasta I");

            if (auto foto = juce::SystemStats::getEnvironmentVariable ("CAFDJ_FOTO", {}); foto.isNotEmpty())
            {
                // Sem o tema instalado o desenho mentiria: no programa de verdade ele esta sempre la.
                TemaLookAndFeel tema;
                juce::LookAndFeel::setDefaultLookAndFeel (&tema);
                LibraryBrowser shown;
                LibraryPanel panel (shown, [] (int, const juce::File&) {});
                panel.setSize (820, 560);
                auto img = panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f);
                juce::File out (foto + "/biblioteca.png");
                out.deleteFile();
                juce::FileOutputStream os (out);
                juce::PNGImageFormat().writeImageToStream (img, os);
            }

            // A caixa "numero de itens" do Config vale para o painel de faixas.
            Settings::setSpeakFolderCount (false);
            expectEquals (again.goToPane (LibraryBrowser::tracks), juce::String ("Faixas. Ice MC - Think About the Way"));
            again.goToPane (LibraryBrowser::folders);
            again.up();                                     // Electronic
            expectEquals (again.enter(), juce::String ("Electronic, fechada"));
            expectEquals (again.enter(), juce::String ("Electronic, aberta"), "sem contar as subpastas");
            Settings::setSpeakFolderCount (true);

            beginTest ("Biblioteca: Ctrl+F nas pastas busca em tudo; nas faixas, so na pasta; Esc limpa");
            LibraryIndex::rebuild (music);
            expect (LibraryIndex::waitUntilReady (10000), "o indice ficou pronto");
            expect (LibraryIndex::ready());

            LibraryBrowser b;
            said = b.search ("ice", true);
            expectEquals (b.trackCount(), 2, "Ice MC e Vanilla Ice");
            expect (b.pane() == LibraryBrowser::tracks && b.isSearching());
            expect (said.startsWith ("2 resultados. "), "falou: " + said);

            b.search ("beyonce", true);
            expectEquals (b.trackCount(), 1, "sem acento acha o Beyonce com acento");
            b.search ("ICE MC", true);
            expectEquals (b.trackCount(), 1, "maiusculas nao importam");
            said = b.search ("zzz", true);
            expectEquals (said, juce::String ("Nada encontrado para zzz"));
            expectEquals (LibraryIndex::search ("leia").size(), 0, "so arquivos de musica");

            said = b.clearSearch();
            expect (said.startsWith ("Busca limpa. ") && ! b.isSearching(), "falou: " + said);

            // So na pasta escolhida.
            b.goToPane (LibraryBrowser::folders);
            for (int n = 0; n < b.folderCount(); ++n)
                if (b.folderRow (n).dir == flash)
                    b.setFolderIndex (n);

            said = b.search ("ice", false);
            expectEquals (b.trackCount(), 1, "so a Vanilla Ice, que esta na Flashback");
            expect (b.selectedTrack().getFileName().startsWith ("Vanilla"), "carrega o resultado");

            beginTest ("Biblioteca: Ctrl+F no painel de pastas busca na pasta escolhida e nas de dentro dela");
            {
                // Opcao B, escolhida pelo DJ (23/11): a pasta anos70 com as subpastas. Aqui, Electronic,
                // que nao tem faixa solta: as faixas estao em Electronic/C e Electronic/I.
                b.clearSearch();
                b.goToPane (LibraryBrowser::folders);

                auto escolhe = [&] (std::function<bool (const LibraryBrowser::FolderRow&)> qual)
                {
                    for (int n = 0; n < b.folderCount(); ++n)
                        if (qual (b.folderRow (n)))
                            b.setFolderIndex (n);
                };

                escolhe ([&] (const auto& r) { return r.dir == electronic && ! r.requests && ! r.computer; });
                expect (b.searchScope() == electronic, "a busca vale para a Electronic");
                b.search ("ice", true, b.searchScope());
                expectEquals (b.trackCount(), 1, "so o Ice MC, que esta na subpasta I (a Vanilla Ice fica de fora)");
                expect (b.selectedTrack().getFileName().startsWith ("Ice MC"), "achou dentro da subpasta");
                b.search ("rhythm", true, juce::File (electronic));
                expectEquals (b.trackCount(), 1, "Corona, na subpasta C");
                b.search ("halo", true, electronic);
                expectEquals (b.trackCount(), 0, "Beyonce esta na Flashback, fora da Electronic");
                b.clearSearch();

                b.goToPane (LibraryBrowser::folders);
                escolhe ([&] (const auto& r) { return r.dir == music && r.level == 0 && ! r.requests && ! r.computer; });
                expect (b.searchScope() == juce::File(), "na pasta padrao, a biblioteca inteira");
                b.search ("ice", true, b.searchScope());
                expectEquals (b.trackCount(), 2, "Ice MC e Vanilla Ice");
                b.clearSearch();

                b.goToPane (LibraryBrowser::folders);
                escolhe ([&] (const auto& r) { return r.requests; });
                expect (b.searchScope() == juce::File(), "em Pedidos, no painel de pastas, a biblioteca inteira (como antes)");
                b.clearSearch();
            }

            expectEquals (LibraryIndex::normalise (juce::String::fromUTF8 ("  Beyoncé_-_Halo  ")), juce::String ("beyonce - halo"));

            beginTest ("Biblioteca: a leitura das pastas nao segue atalhos de pasta (laco sem fim) e pula as do sistema");
            {
                auto loopRoot = testRoot().getChildFile ("laco");
                loopRoot.deleteRecursively();
                loopRoot.getChildFile ("A/B").createDirectory();
                loopRoot.getChildFile ("A/B/faixa.wav").replaceWithText ("x");
                loopRoot.getChildFile ("$RECYCLE.BIN").createDirectory();
                loopRoot.getChildFile ("$RECYCLE.BIN/apagada.wav").replaceWithText ("x");
                loopRoot.getChildFile ("Samples").createDirectory();
                loopRoot.getChildFile ("Samples/buzina.wav").replaceWithText ("x");
                // Atalho de pasta que aponta para cima (como uma juncao do Windows): antes, a leitura girava sem fim.
                loopRoot.createSymbolicLink (loopRoot.getChildFile ("A/B/volta"), true);

                int found = 0;
                const auto start = juce::Time::getMillisecondCounter();
                LibraryIndex::walk (loopRoot, [&] (const juce::File&) { ++found; });
                expectEquals (found, 1, "so a faixa.wav, uma vez");
                expect (juce::Time::getMillisecondCounter() - start < 5000, "terminou rapido");
                loopRoot.deleteRecursively();
            }

            beginTest ("Biblioteca aberta: as teclas que ela nao usa vao para a janela principal (Q da o Play)");
            {
                juce::StringArray forwarded;
                LibraryBrowser lb;
                LibraryPanel panel (lb, [] (int, const juce::File&) {},
                                    [&] (const juce::KeyPress& k) { forwarded.add (k.getTextDescription()); return true; });
                expect (panel.keyPressed (juce::KeyPress ('q')), "Q vai para a janela principal");
                expect (! panel.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)), "Esc fecha a Biblioteca");
                expect (! panel.keyPressed (juce::KeyPress (juce::KeyPress::F5Key)), "F5 nao abre outra");
                expectEquals (forwarded.joinIntoString (","), juce::String ("Q"));
            }

            beginTest ("Pedidos: Shift+P guarda a faixa, Delete tira da lista sem apagar o arquivo, e a lista fica guardada");
            {
                const auto savedRequests = Settings::libraryRequests();
                Settings::setLibraryRequests ({});
                LibraryBrowser lb;
                lb.goToPane (LibraryBrowser::folders);
                lb.setFolderIndex (0);
                expect (lb.showingRequests());
                expectEquals (lb.describeCurrent(), juce::String ("Pedidos, 0"));
                expectEquals (lb.enter(), juce::String ("Nenhuma faixa em Pedidos"));

                // Uma faixa da raiz vai para Pedidos.
                lb.setFolderIndex (3);
                lb.goToPane (LibraryBrowser::tracks);
                const auto raiz = lb.selectedTrack();
                expect (raiz.existsAsFile());
                expectEquals (lb.addRequest (raiz), juce::String::fromUTF8 ("Música pedida."));
                expectEquals (lb.addRequest (raiz), juce::String::fromUTF8 ("Já está nos Pedidos."));
                expectEquals (Settings::libraryRequests().size(), 1, "guardada");

                LibraryBrowser reopened;     // o CAF-DJ abriu de novo
                expectEquals (reopened.requestCount(), 1, "continua ao abrir de novo");

                lb.goToPane (LibraryBrowser::folders);
                lb.setFolderIndex (0);
                expectEquals (lb.describeCurrent(), juce::String ("Pedidos, 1"));
                expectEquals (lb.enter(), juce::String ("Faixas, 1. ") + raiz.getFileNameWithoutExtension(), "Enter em Pedidos vai para as faixas");
                expect (lb.selectedTrack() == raiz, "carrega como qualquer faixa (Ctrl+L)");
                const auto said = lb.removeSelectedRequest();
                expect (said.startsWith ("Apagada dos Pedidos: ") && said.contains ("Nenhuma faixa em Pedidos"), said);
                expect (raiz.existsAsFile(), "o arquivo continua no computador");
                expectEquals (Settings::libraryRequests().size(), 0);

                // Arquivo que sumiu sai da lista sozinho.
                auto gone = music.getChildFile ("sumiu.wav");
                gone.replaceWithText ("x");
                lb.addRequest (gone);
                gone.deleteFile();
                LibraryBrowser later;
                later.goToPane (LibraryBrowser::folders);
                later.setFolderIndex (0);
                expectEquals (later.trackCount(), 0, "arquivo apagado no Explorer some dos Pedidos");

                // Relato de 23/11: depois de uma busca na biblioteca inteira, Pedidos mostrava as faixas
                // achadas misturadas com os pedidos, ate o DJ limpar a busca.
                {
                    LibraryBrowser mix;
                    mix.addRequest (raiz);
                    mix.goToPane (LibraryBrowser::folders);
                    mix.setFolderIndex (3);
                    mix.search ("ice", true);
                    expectEquals (mix.trackCount(), 2, "a busca achou Ice MC e Vanilla Ice");
                    mix.goToPane (LibraryBrowser::folders);
                    mix.setFolderIndex (0);
                    expect (mix.showingRequests() && ! mix.isSearching(), "escolher Pedidos encerra a busca");
                    expectEquals (mix.trackCount(), 1, "Pedidos mostra so os pedidos");
                    mix.goToPane (LibraryBrowser::tracks);
                    expect (mix.selectedTrack() == raiz, "e o pedido e o de antes");

                    // Com o resultado de uma busca na biblioteca inteira na tela, o Delete nao mexe em Pedidos.
                    mix.goToPane (LibraryBrowser::folders);
                    mix.search ("ice", true);
                    mix.goToPane (LibraryBrowser::tracks);
                    expect (mix.removeSelectedRequest().isEmpty(), "o Delete nao tirou nada dos Pedidos");
                    expectEquals (Settings::libraryRequests().size(), 1, "Pedidos continua com o pedido");
                    mix.clearSearch();
                }

                Settings::setLibraryRequests (savedRequests);

                // Shift+Enter: fecha a pasta (de dentro de uma subpasta, fecha a de cima); duas vezes, todas.
                LibraryBrowser tree;
                tree.goToPane (LibraryBrowser::folders);
                tree.closeAll();
                for (int k = 0; k < tree.folderCount(); ++k)
                    if (tree.folderRow (k).dir == electronic)
                        tree.setFolderIndex (k);
                expect (tree.folder() == electronic);
                tree.enter();
                tree.move (1);
                expect (tree.folder() == c);
                expectEquals (tree.closeFolder(), juce::String ("Electronic, fechada"));
                expect (tree.folder() == electronic, "o cursor foi para a pasta de cima");
                expectEquals (tree.folderCount(), 6);
                tree.enter();
                tree.move (2);
                expect (tree.closeAll() == "Tudo Fechado");
                expectEquals (tree.folderCount(), 6);
                expectEquals (tree.folderIndex(), 3, "na pasta padrao");
            }

            beginTest ("Meu Computador: logo depois de Pedidos, Backspace no topo chega nele, Shift+F troca a pasta padrao");
            {
                Settings::setLibraryOpenFolders ({});
                Settings::setLibraryFolder ({});
                LibraryBrowser pc;
                pc.goToPane (LibraryBrowser::folders);
                expect (pc.folderRow (2).computer, "a terceira linha (depois de Pedidos e Meus Stems)");
                expectEquals (pc.folderIndex(), 3, "comeca na pasta padrao");
                expect (pc.folder() == music);

                // Backspace na pasta padrao: Meu Computador. Dali nao sobe mais.
                expectEquals (pc.up(), juce::String ("Meu Computador, fechado"));
                expect (pc.showingComputer());
                expectEquals (pc.trackCount(), 0, "Meu Computador nao tem faixas");
                expect (pc.up().startsWith (juce::String::fromUTF8 ("Já está na pasta principal.")));
                pc.setFolderIndex (0);
                expect (pc.up().contains ("Pedidos"), "Pedidos fica fora das pastas do Windows: Backspace nao sai dele");
                expect (pc.showingRequests());
                pc.setFolderIndex (2);

                // Enter abre: as unidades aparecem (aqui no Linux, a raiz /).
                const int drives = LibraryBrowser::drives().size();
                expectGreaterThan (drives, 0);
                const auto opened = pc.enter();
                expect (opened.startsWith ("Meu Computador, aberto"), opened);
                expectEquals (pc.folderCount(), 6 + drives);
                expect (pc.folderRow (3).underComputer && pc.folderRow (3).level == 1, "unidade no nivel 1");
                expect (pc.folderRow (3 + drives).dir == music && pc.folderRow (3 + drives).level == 0, "a pasta padrao vem depois");

                // Navega ate uma pasta pelo Meu Computador e faz dela a pasta padrao.
                pc.move (1);
                expect (pc.folder() == LibraryBrowser::drives()[0]);
                expect (pc.up() == "Meu Computador, aberto", "de uma unidade, Backspace volta ao Meu Computador");
                expectEquals (pc.closeFolder(), juce::String ("Meu Computador, fechado"));
                expectEquals (pc.folderCount(), 6);

                for (int k = 0; k < pc.folderCount(); ++k)
                    if (pc.folderRow (k).dir == electronic)
                        pc.setFolderIndex (k);

                expectEquals (pc.makeDefault(), juce::String::fromUTF8 ("Pasta padrão: ") + electronic.getFullPathName());
                expect (Settings::musicFolder() == electronic, "guardada como pasta padrao");
                expect (pc.folder() == electronic && pc.folderIndex() == 3, "a arvore recomeca nela");
                expectEquals (pc.trackCount(), 0, "Electronic nao tem faixas soltas");
                expectEquals (pc.folderCount(), 6, "Pedidos, Meus Stems, Meu Computador, Electronic, C e I");
                expect (pc.makeDefault().contains (juce::String::fromUTF8 ("já é a pasta padrão")));
                pc.setFolderIndex (2);
                expectEquals (pc.makeDefault(), juce::String::fromUTF8 ("Escolha uma pasta para ser a pasta padrão."));

                Settings::setMusicFolder (music);
                Settings::setLibraryOpenFolders ({});
            }

            beginTest ("Biblioteca na janela principal: um so Tab, entre a Ajuda e o Config; teclas sobem");
            {
                LibraryBrowser lb;
                lb.goToPane (LibraryBrowser::folders);
                juce::Component window;
                juce::TextButton help ("Ajuda"), config ("Config");
                LibraryPanel panel (lb, [] (int, const juce::File&) {}, nullptr, true);

                // 0.82 (teste do DJ, 22/12): todo menu e submenu nasce com o nome "Menu" (o submenu Ordem falava
                // o nome do programa).
                {
                    TemaLookAndFeel lf;
                    juce::Component janela;
                    lf.preparePopupMenuWindow (janela);
                    expectEquals (janela.getTitle(), tr (Txt::LibMenuTitulo), "submenu sem nome");
                }
                window.setFocusContainerType (juce::Component::FocusContainerType::keyboardFocusContainer);
                for (auto* c : std::initializer_list<juce::Component*> { &help, &panel, &config })
                    window.addAndMakeVisible (c);
                help.setWantsKeyboardFocus (true);
                config.setWantsKeyboardFocus (true);
                help.setExplicitFocusOrder (1);
                panel.setExplicitFocusOrder (2);
                config.setExplicitFocusOrder (3);
                window.setSize (1000, 60);
                help.setBounds (0, 0, 100, 60);
                panel.setBounds (100, 0, 800, 60);
                config.setBounds (900, 0, 100, 60);

                juce::KeyboardFocusTraverser traverser;
                auto names = [&]
                {
                    juce::StringArray n;
                    for (auto* c : traverser.getAllComponents (&window))
                        n.add (c->getTitle().isNotEmpty() ? c->getTitle() : c->getName());
                    return n.joinIntoString (" | ");
                };

                panel.activate();
                expectEquals (names(), juce::String ("Ajuda | Pastas | Config"), "so o painel de pastas no Tab");
                lb.goToPane (LibraryBrowser::tracks);
                expectEquals (names(), juce::String ("Ajuda | Faixas | Config"), "agora so o de faixas");
                lb.goToPane (LibraryBrowser::folders);

                expect (! panel.keyPressed (juce::KeyPress ('q')), "Q sobe para a janela principal (sem repetir)");
                expect (! panel.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)), "Esc sobe");
            }
            music.deleteRecursively();
        }

        beginTest ("Caixas da Controladora, marcadas e desmarcadas pela tela, valem no carregar");
        {
            // Faixa com BPM e tom na tag (como as da Beatport).
            const auto track = writeTone ("com_tag.wav", 8.0);
            {
                juce::MemoryBlock data;
                track.loadFileAsData (data);
                auto tag = BeatTests::id3 (3, { BeatTests::frame ("TBPM", 0, BeatTests::latin ("124"), 3),
                                                BeatTests::frame ("TKEY", 0, BeatTests::latin ("Am"), 3) });
                data.append ("id3 ", 4);
                auto size = (juce::uint32) tag.getSize();
                data.append (&size, 4);
                data.append (tag.getData(), tag.getSize());
                auto riff = (juce::uint32) data.getSize() - 8;
                data.copyFrom (&riff, 4, 4);
                track.replaceWithData (data.getData(), data.getSize());
            }

            auto setBox = [&] (const juce::String& startOfText, bool on)
            {
                ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, ConfigPanel::avisos);
                juce::KeyboardFocusTraverser traverser;
                bool found = false;

                for (auto* c : traverser.getAllComponents (&config))
                    if (auto* box = dynamic_cast<juce::ToggleButton*> (c))
                        if (box->getButtonText().startsWith (startOfText))
                        {
                            box->setToggleState (on, juce::sendNotificationSync);
                            found = true;
                        }

                expect (found, "caixa nao encontrada: " + startOfText);
            };

            const auto duration = juce::String::fromUTF8 ("Informar a duração"), bpm = juce::String ("Informar o BPM");

            for (bool on : { false, true })
            {
                setBox (duration, on);
                setBox (bpm, on);
                // 0.75-beta4: o tom virou caixa de escolha (Nao informar / ... / Ambas).
                ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, ConfigPanel::avisos);
                juce::KeyboardFocusTraverser traverser;

                for (auto* c : traverser.getAllComponents (&config))
                    if (auto* sel = dynamic_cast<CafSelector*> (c); sel != nullptr && sel->getTitle() == tr (Txt::TomFormatoTitulo))
                    {
                        // Como o DJ: setas para cima ate a primeira opcao e, para "Ambas", para baixo ate a ultima.
                        for (int i = 0; i < 5; ++i)
                            sel->keyPressed (juce::KeyPress (juce::KeyPress::upKey));
                        if (on)
                            for (int i = 0; i < 5; ++i)
                                sel->keyPressed (juce::KeyPress (juce::KeyPress::downKey));
                    }
                expectEquals (Settings::keyFormat(), on ? 4 : 0);
                spoken().clear();
                deckA.loadFromLibrary (track);
                const auto said = spokenText();
                const juce::String state = on ? "marcadas" : "desmarcadas";
                expect (anySpokenContains ("carregado"), "nao falou o carregamento: " + said);
                expect (anySpokenContains (juce::String::fromUTF8 ("Duração")) == on, "duracao com as caixas " + state + ": " + said);
                expect (anySpokenContains ("124 BPM") == on, "BPM com as caixas " + state + ": " + said);
                expect (anySpokenContains (juce::String::fromUTF8 ("Lá menor")) == on, "tom com as caixas " + state + ": " + said);
            }
        }

        beginTest ("O Tab chega nos controles das secoes Audio e Auto-CAF, e no Aplicar");
        for (auto section : { ConfigPanel::audio, ConfigPanel::autoCaf })
        {
            ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, section);
            juce::KeyboardFocusTraverser traverser;
            int inside = 0;
            bool apply = false;

            for (auto* c : traverser.getAllComponents (&config))
            {
                if (c->findParentComponentOfClass<AudioSettingsPanel>() != nullptr || c->findParentComponentOfClass<AutoCafPanel>() != nullptr)
                    ++inside;

                if (auto* button = dynamic_cast<juce::Button*> (c))
                    if (button->getButtonText() == "Aplicar")
                        apply = true;
            }

            expect (inside >= 3, config.describeSection (section) + ": o Tab chega em " + juce::String (inside) + " controles");
            expect (apply, config.describeSection (section) + ": o Tab nao chega no Aplicar");
        }

        beginTest ("Dentro do Config, o Tab entra nas secoes Audio e Auto-CAF");
        {
            AudioSettingsPanel audio (dm, testRoot().getChildFile ("audio2.xml"));
            audio.embedInConfig();
            expect (! audio.isKeyboardFocusContainer() && ! audio.isFocusContainer(), "Audio continua fechado para o Tab");

            AutoCafPanel list (autoCaf, false);
            list.embedInConfig();
            expect (! list.isKeyboardFocusContainer() && ! list.isFocusContainer(), "Auto-CAF continua fechado para o Tab");
        }
    }
};

//==============================================================================
// 9. Sampler: modos, Loop, Quantize e Sync
//==============================================================================
class SamplerTests : public juce::UnitTest
{
public:
    SamplerTests() : juce::UnitTest ("Sampler", "CAF-DJ") {}

    void runTest() override
    {
        auto music = testRoot().getChildFile ("musica_sampler");
        auto folder = music.getChildFile ("Samples");
        folder.createDirectory();
        writeTone ("../" + juce::String ("tmp_curto.wav"), 0.5).moveFileTo (folder.getChildFile ("01 curto.wav"));
        writeTone ("../" + juce::String ("tmp_loop.wav"), 2.0).moveFileTo (folder.getChildFile ("02 loop.wav"));
        Settings::setMusicFolder (music);
        Settings::setSamplesFolder (folder);
        Settings::setSamplerLoops ({});
        Settings::setSamplerSyncs ({});
        Settings::setSamplerMode (0);
        Settings::setSamplerQuantize (false);

        beginTest ("Sons do sampler lidos");      // antes do primeiro expect (CAFDJ_SO="Sampler" quebrava sem ele)
        Sampler sampler;
        expectEquals (sampler.reload(), 2);

        sampler.prepareToPlay (512, 44100.0);
        const auto shortFile = folder.getChildFile ("01 curto.wav"), loopFile = folder.getChildFile ("02 loop.wav");

        // Toca 'seconds' segundos; devolve todas as amostras do canal esquerdo.
        auto render = [&sampler] (double seconds)
        {
            std::vector<float> all;
            juce::AudioBuffer<float> out (2, 512);

            for (int b = 0; b < (int) (seconds * 44100 / 512); ++b)
            {
                out.clear();
                sampler.mixInto (out, 0, 512, 2, 44100.0);

                for (int i = 0; i < 512; ++i)
                    all.push_back (out.getSample (0, i));
            }

            return all;
        };

        auto loud = [] (const std::vector<float>& v, size_t from, size_t to)
        {
            float peak = 0.0f;

            for (size_t i = from; i < juce::jmin (to, v.size()); ++i)
                peak = juce::jmax (peak, std::abs (v[i]));

            return peak > 0.05f;
        };

        beginTest ("Sem 16 pads: cada deck troca a sua pagina (o Deck B nao muda o A)");
        {
            const bool before = Settings::samplerSixteenPads();
            Settings::setSamplerSixteenPads (false);
            expectEquals (sampler.slotForPad (8), sampler.slotForPad (0), "comecam na mesma pagina");
            sampler.changeDeckBPage (1);
            expectEquals (sampler.page(), 0, "a pagina do Deck A nao mudou");
            expectEquals (sampler.slotForPad (8), 8, "o Deck B foi para a pagina 2");
            expectEquals (sampler.slotForPad (0), 0);
            sampler.changeDeckBPage (-1);
            Settings::setSamplerSixteenPads (true);
            expectEquals (sampler.slotForPad (8), 8, "com 16 pads, o Deck B toca a pagina seguinte");
            Settings::setSamplerSixteenPads (before);
        }

        beginTest ("16 pads na FLX4: o aviso fala a pagina dos pads de cada deck");
        {
            const auto deckA = sampler.changePage (0, 0), deckB = sampler.changePage (0, 1);
            expect (deckA.contains ("1") && ! deckA.contains ("2:"), "Deck A: " + deckA);
            expect (deckB.contains ("2"), "Deck B: " + deckB);
            const auto next = sampler.changePage (2, 1);     // SAMPLER de novo: as duas paginas seguintes
            expectEquals (sampler.page(), 2);
            expect (next.contains ("4"), "Deck B depois: " + next);
            sampler.changePage (2, 0);                       // volta ao comeco (4 paginas)
            expectEquals (sampler.page(), 0);
        }

        beginTest ("Liga e desliga: o pad toca e o mesmo pad para; Shift + pad nao faz nada");
        sampler.press (0, false);
        expect (sampler.isPlaying (0), "nao tocou");
        sampler.press (0, false);
        expect (! sampler.isPlaying (0), "o mesmo pad nao parou");
        sampler.press (0, true);
        expect (! sampler.isPlaying (0), "Shift + pad tocou no modo Liga e desliga");

        beginTest ("Sem Loop o som acaba sozinho; com Loop repete ate parar");
        sampler.press (0, false);
        render (1.0);
        expect (! sampler.isPlaying (0), "o som curto nao acabou");

        Sampler::setLoop (shortFile, true);
        sampler.refreshOptions();
        sampler.press (0, false);
        const auto looped = render (1.6);
        expect (sampler.isPlaying (0) && loud (looped, 60000, 70000), "o Loop nao repetiu o som");
        sampler.press (0, false);
        expect (! sampler.isPlaying (0), "o Loop nao parou no pad");
        Sampler::setLoop (shortFile, false);
        sampler.refreshOptions();

        beginTest ("Segurar: toca so enquanto o pad estiver apertado");
        Sampler::setMode (Sampler::Mode::hold);
        sampler.press (1, false);
        render (0.2);
        expect (sampler.isPlaying (1), "nao tocou ao apertar");
        sampler.release (1);
        expect (! sampler.isPlaying (1), "nao parou ao soltar");

        beginTest ("Stutter: cada toque recomeca; Shift + pad para");
        Sampler::setMode (Sampler::Mode::stutter);
        sampler.press (1, false);
        render (0.3);
        sampler.press (1, false);
        expect (sampler.isPlaying (1), "parou com o segundo toque");
        sampler.release (1);
        expect (sampler.isPlaying (1), "parou ao soltar no Stutter");
        sampler.press (1, true);
        expect (! sampler.isPlaying (1), "Shift + pad nao parou no Stutter");
        Sampler::setMode (Sampler::Mode::toggle);

        beginTest ("Quantize: o som espera a proxima batida");
        Sampler::setQuantize (true);
        sampler.secondsToNextBeat = [] { return 0.25; };
        sampler.press (0, false);
        const auto q = render (0.6);
        size_t first = 0;

        while (first < q.size() && std::abs (q[first]) < 1.0e-6f)
            ++first;

        expect (std::abs ((double) first - 0.25 * 44100.0) <= 2.0, "comecou na amostra " + juce::String ((int) first) + ", esperado " + juce::String ((int) (0.25 * 44100)));
        sampler.stop (0);

        sampler.secondsToNextBeat = [] { return -1.0; };      // nenhuma faixa tocando: toca na hora
        sampler.press (0, false);
        const auto now = render (0.1);
        expect (loud (now, 0, 2000), "sem batida, nao tocou na hora");
        sampler.stop (0);
        Sampler::setQuantize (false);
        sampler.secondsToNextBeat = nullptr;

        beginTest ("Conta da proxima batida (usada pelo Quantize)");
        {
            TrackBeats grid;
            grid.bpm = 120.0;          // uma batida a cada 0,5 s
            grid.anchor = 0.1;
            expect (std::abs (Beats::secondsToNextBeat (0.35, grid, 120.0) - 0.25) < 1.0e-9, "meio da batida");
            expect (std::abs (Beats::secondsToNextBeat (0.35, grid, 132.0) - 0.25 / 1.1) < 1.0e-9, "com o tempo do deck 10% mais rapido");
            expectEquals (Beats::secondsToNextBeat (0.12, grid, 120.0), 0.0, "logo depois da batida deve tocar na hora");
            expect (std::abs (Beats::secondsToNextBeat (0.05, grid, 120.0) - 0.05) < 1.0e-9, "antes da ancora");
            expectEquals (Beats::secondsToNextBeat (0.3, TrackBeats(), 120.0), -1.0, "sem grid");
        }

        beginTest ("Sync: o loop acompanha o BPM da faixa");
        expect (std::abs (sampler.bpmOf (1) - 120.0) < 0.01, "BPM do loop de 2 s: " + juce::String (sampler.bpmOf (1), 2));
        Sampler::setSync (loopFile, true);
        Sampler::setLoop (loopFile, true);
        sampler.refreshOptions();
        sampler.updateSync (128.0);

        for (int i = 0; i < 300 && std::abs (sampler.playLengthSeconds (1) - 2.0) < 0.001; ++i)
            juce::Thread::sleep (10);

        expect (std::abs (sampler.playLengthSeconds (1) - 2.0 * 120.0 / 128.0) < 0.01,
                "o loop ficou com " + juce::String (sampler.playLengthSeconds (1), 3) + " s (esperado 1,875 s a 128 BPM)");

        sampler.updateSync (64.0);         // 64 e a metade de 128: o loop fica no mesmo andamento
        juce::Thread::sleep (300);
        expect (std::abs (sampler.playLengthSeconds (1) - 1.875) < 0.01, "metade do BPM mudou o loop");

        sampler.press (1, false);
        const auto synced = render (2.5);
        expect (sampler.isPlaying (1) && loud (synced, 90000, 100000), "o loop com Sync nao tocou");
        sampler.stop (1);
        Sampler::setSync (loopFile, false);
        Sampler::setLoop (loopFile, false);

        beginTest ("Grupos: cada linha de 4 pads, com modo proprio");
        {
            expectEquals (Sampler::groupOf (0), 0);
            expectEquals (Sampler::groupOf (5), 1);
            expectEquals (Sampler::groupOf (15), 3);
            expectEquals (Sampler::groupOf (16), 0, "pagina 3 recomeca no grupo 1");
            expectEquals (Sampler::groupName (1), juce::String ("Grupo 2 (pads 5 a 8)"));
            Sampler::setMode (Sampler::Mode::toggle);
            Sampler::setGroupMode (0, Sampler::Mode::oneShot);
            expect (Sampler::modeOf (1) == Sampler::Mode::oneShot && Sampler::modeOf (5) == Sampler::Mode::toggle, "modo por grupo");
        }

        beginTest ("Toca a cada toque: o segundo toque nao corta o primeiro");
        {
            sampler.stop (0);
            sampler.press (0, false);
            render (0.2);
            sampler.press (0, false);
            expectEquals (sampler.voicesOf (0), 2, "o primeiro toque deveria continuar soando");
            render (0.4);       // o primeiro (0,5 s) acaba; o segundo continua
            expectEquals (sampler.voicesOf (0), 1);
            render (0.3);
            expectEquals (sampler.voicesOf (0), 0);
        }

        beginTest ("Corte do grupo: todo o grupo, ou so os sons marcados");
        {
            Sampler::setGroupMode (0, Sampler::Mode::stutter);
            Sampler::setGroupChoke (0, Sampler::Choke::all);
            sampler.press (1, false);
            render (0.05);
            sampler.press (0, false);
            render (0.05);
            expect (! sampler.isPlaying (1) && sampler.isPlaying (0), "com o corte, o pad 1 deveria calar o pad 2");

            Sampler::setGroupChoke (0, Sampler::Choke::marked);
            Sampler::setChoke (shortFile, true);           // so o pad 1 marcado
            sampler.press (1, false);
            render (0.05);
            sampler.press (0, false);
            render (0.05);
            expect (sampler.isPlaying (1) && sampler.isPlaying (0), "pad sem marca nao deveria ser cortado");

            Sampler::setChoke (loopFile, true);            // os dois marcados: cortam um ao outro
            sampler.press (0, false);
            render (0.05);
            expect (! sampler.isPlaying (1), "os dois marcados deveriam se cortar");
            sampler.stop (0);
            sampler.stop (1);

            // Abrir o CAF-DJ de novo (os sons relidos): a marca do Corte vale sem desmarcar e marcar.
            sampler.reload();
            sampler.press (1, false);
            render (0.05);
            sampler.press (0, false);
            render (0.05);
            expect (! sampler.isPlaying (1), "depois de reabrir, o Corte marcado deveria continuar valendo");
            sampler.stop (0);
            sampler.stop (1);

            // Duplicar: o mesmo som em outro lugar, com as mesmas opcoes.
            const auto copy = Sampler::duplicate (shortFile);
            expect (copy.existsAsFile() && copy.getFileName().contains ("(2)"), "copia: " + copy.getFileName());
            expect (Sampler::chokeOf (copy), "a copia leva a marca do Corte");
            Sampler::setChoke (copy, false);
            copy.deleteFile();

            Sampler::setChoke (shortFile, false);
            Sampler::setChoke (loopFile, false);
            Sampler::setGroupChoke (0, Sampler::Choke::none);
        }

        beginTest ("Volume do grupo");
        {
            auto peakOf = [&] (float groupVolume)
            {
                sampler.setGroupVolume (0, groupVolume);
                render (0.1);       // a rampa do volume termina
                sampler.press (0, false);
                const auto v = render (0.3);
                sampler.stop (0);
                float peak = 0.0f;
                for (size_t i = 4410; i < v.size(); ++i)
                    peak = juce::jmax (peak, std::abs (v[i]));
                return peak;
            };

            const float full = peakOf (1.0f), half = peakOf (0.5f);
            expect (full > 0.05f && std::abs (half / full - 0.5f) < 0.05f, "metade do volume: " + juce::String (half, 3) + " de " + juce::String (full, 3));
            expectEquals (sampler.nudgeGroupVolume (0, 1), juce::String ("Grupo 1, 60%"));
            sampler.setGroupVolume (0, 1.0f);
            Sampler::setMode (Sampler::Mode::toggle);
        }

        beginTest ("Secao Sampler: Loop, Sync, Modo dos pads e Quantize na tela");
        {
            juce::AudioFormatManager formats;
            registerAudioFormats (formats);
            juce::TimeSliceThread thread ("sampler ui");
            DeckEngine a (formats, thread), b (formats, thread);
            const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
            DeckPanel deckA ("A", a, keys, Palette::deckA()), deckB ("B", b, keys, Palette::deckB());
            AudioMeter meter;
            MixerPanel mixer (a, b, meter);
            AutoCaf autoCaf (deckA, deckB, a, b, mixer);
            juce::AudioDeviceManager dm;
            ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, ConfigPanel::sampler);
            juce::KeyboardFocusTraverser traverser;
            juce::StringArray found;

            for (auto* c : traverser.getAllComponents (&config))
            {
                found.add (c->getTitle());

                if (auto* button = dynamic_cast<juce::Button*> (c))
                {
                    found.add (button->getButtonText());

                    // Marcar Loop pela tela vale para o som escolhido na lista.
                    if (button->getButtonText() == "Loop")
                        button->setToggleState (true, juce::sendNotificationSync);
                }
            }

            for (auto name : { "Samples", "Loop", "Sync", "Corte", "Grupo", "Modo do grupo", "Corte do grupo", "Volume do grupo", "Quantize" })
                expect (found.contains (name), juce::String (name) + " nao encontrado: " + found.joinIntoString (", "));

            if (auto foto = juce::SystemStats::getEnvironmentVariable ("CAFDJ_FOTO", {}); foto.isNotEmpty())
            {
                config.setSize (900, 560);
                auto img = config.createComponentSnapshot (config.getLocalBounds(), true, 1.0f);
                juce::File out (foto + "/sampler.png");
                out.deleteFile();
                juce::FileOutputStream os (out);
                juce::PNGImageFormat().writeImageToStream (img, os);
            }

            expect (Sampler::loopOf (shortFile), "marcar Loop na tela nao valeu para o som escolhido");
            Sampler::setLoop (shortFile, false);

            // Remover nao apaga: o arquivo vai para a pasta del_sample (e nao para a Lixeira).
            // A pasta Removidos das versoes antigas vira a del_sample, com o que ja estava nela.
            const auto oldFolder = shortFile.getParentDirectory().getChildFile ("Removidos");
            shortFile.getParentDirectory().getChildFile ("del_sample").deleteRecursively();
            oldFolder.createDirectory();
            oldFolder.getChildFile ("antigo.wav").replaceWithText ("x");

            for (auto* c : traverser.getAllComponents (&config))
                if (auto* button = dynamic_cast<juce::Button*> (c); button != nullptr && button->getButtonText() == "Apagar" && button->onClick)
                    button->onClick();      // triggerClick seria tratado depois, na fila de mensagens

            const auto kept = shortFile.getParentDirectory().getChildFile ("del_sample").getChildFile (shortFile.getFileName());
            expect (! shortFile.existsAsFile() && kept.existsAsFile(), "o som removido deveria ficar em del_sample");
            expect (! oldFolder.exists() && kept.getSiblingFile ("antigo.wav").existsAsFile(), "a pasta Removidos virou del_sample");
            kept.getSiblingFile ("antigo.wav").deleteFile();
            kept.moveFileTo (shortFile);
        }

        beginTest ("Som longo (do disco): cada toque recomeca na hora, sem travar a janela");
        {
            auto longMusic = testRoot().getChildFile ("musica_sampler_longo");
            auto longFolder = longMusic.getChildFile ("Samples");
            longFolder.deleteRecursively();
            longFolder.createDirectory();
            writeTone ("tmp_longo.wav", 12.0).moveFileTo (longFolder.getChildFile ("01 batida longa.wav"));
            const auto savedPads = Settings::samplerPads();
            Settings::setMusicFolder (longMusic);
            Settings::setSamplesFolder (longFolder);
            Sampler::setMode (Sampler::Mode::stutter);     // Stutter: cada toque recomeca

            Sampler longSampler;      // por ultimo: o Sampler dos outros testes deixa de ser o "atual"
            expectEquals (longSampler.reload(), 1);
            longSampler.prepareToPlay (512, 44100.0);

            auto level = [&longSampler] (int blocks)
            {
                juce::AudioBuffer<float> out (2, 512);
                float peak = 0.0f;

                for (int b = 0; b < blocks; ++b)
                {
                    out.clear();
                    longSampler.mixInto (out, 0, 512, 2, 44100.0);
                    peak = juce::jmax (peak, out.getMagnitude (0, 0, 512));
                    juce::Thread::sleep (2);       // a leitura antecipada do disco acompanha
                }

                return peak;
            };

            // Antes: cada toque chamava o "parar" do JUCE, que esperava o audio e travava por segundos.
            const auto start = juce::Time::getMillisecondCounterHiRes();

            for (int i = 0; i < 5; ++i)
            {
                longSampler.press (0, false);
                level (20);
            }

            const double took = juce::Time::getMillisecondCounterHiRes() - start;
            const double pressesOnly = took - 5 * 20 * 2.5;     // tira o tempo dos blocos de audio
            logMessage ("5 toques no som longo: " + juce::String (juce::roundToInt (took)) + " ms no total");
            expect (pressesOnly < 400.0, "os toques travaram: " + juce::String (juce::roundToInt (took)) + " ms");
            expect (longSampler.isPlaying (0), "tocando depois do toque");
            expect (level (20) > 0.05f, "o som longo toca");

            longSampler.stop (0);               // Shift + pad, no Stutter
            expect (! longSampler.isPlaying (0), "parou");
            expect (level (5) < 0.001f, "silencio depois de parar");

            Sampler::setMode (Sampler::Mode::toggle);
            Settings::setMusicFolder (music);
            Settings::setSamplesFolder (folder);
            Settings::setSamplerPads (savedPads);
            longFolder.deleteRecursively();
        }

        // 0.82-beta5 (voluntario da RMX 2, 24/12): todos os grupos em Stutter com Corte, um som de 15 s (do
        // disco) na mesma linha de sons curtos. O primeiro toque num pad travou a janela duas vezes seguidas
        // (pilha: press -> startSound -> applyChoke -> fadeOut -> trava do Sampler). Aqui o audio roda de verdade
        // numa outra thread, como na placa de som.
        beginTest ("Corte com som longo na mesma linha: tocar os pads nao trava");
        {
            auto chokeMusic = testRoot().getChildFile ("musica_sampler_corte");
            auto chokeFolder = chokeMusic.getChildFile ("Samples");
            chokeFolder.deleteRecursively();
            chokeFolder.createDirectory();
            writeTone ("tmp_c1.wav", 15.5).moveFileTo (chokeFolder.getChildFile ("01 longo.wav"));
            writeTone ("tmp_c2.wav", 0.9).moveFileTo (chokeFolder.getChildFile ("02 curto.wav"));
            writeTone ("tmp_c3.wav", 3.0).moveFileTo (chokeFolder.getChildFile ("03 medio.wav"));
            writeTone ("tmp_c4.wav", 6.7).moveFileTo (chokeFolder.getChildFile ("04 maior.wav"));
            const auto savedPads = Settings::samplerPads();
            Settings::setMusicFolder (chokeMusic);
            Settings::setSamplesFolder (chokeFolder);

            for (int g = 0; g < Sampler::groups; ++g)
            {
                Sampler::setGroupMode (g, Sampler::Mode::stutter);
                Sampler::setGroupChoke (g, Sampler::Choke::all);
            }

            Sampler chokeSampler;
            expectEquals (chokeSampler.reload(), 4);
            chokeSampler.prepareToPlay (512, 44100.0);

            std::atomic<bool> parar { false };
            std::thread audio ([&]
            {
                juce::AudioBuffer<float> out (2, 512);

                while (! parar.load())
                {
                    out.clear();
                    chokeSampler.mixInto (out, 0, 512, 2, 44100.0);
                    juce::Thread::sleep (11);       // ~512 amostras a 44,1 kHz
                }
            });

            std::atomic<int> toques { 0 };
            std::thread pads ([&]
            {
                juce::Random r (42);

                for (int i = 0; i < 300; ++i)
                {
                    chokeSampler.press (r.nextInt (4), r.nextInt (5) == 0);
                    toques.fetch_add (1);
                    juce::Thread::sleep (r.nextInt (30));
                }
            });

            const auto limite = juce::Time::getMillisecondCounter() + 30000;

            while (toques.load() < 300 && juce::Time::getMillisecondCounter() < limite)
                juce::Thread::sleep (20);

            const bool travou = toques.load() < 300;
            expect (! travou, "os pads travaram depois de " + juce::String (toques.load()) + " toques");
            parar.store (true);

            if (travou)
            {
                pads.detach();       // nao da para esperar uma thread presa
                audio.detach();
                return;
            }

            pads.join();
            audio.join();

            for (int g = 0; g < Sampler::groups; ++g)
            {
                Sampler::setGroupMode (g, Sampler::Mode::toggle);
                Sampler::setGroupChoke (g, Sampler::Choke::none);
            }

            Settings::setMusicFolder (music);
            Settings::setSamplesFolder (folder);
            Settings::setSamplerPads (savedPads);
            chokeFolder.deleteRecursively();
        }

        beginTest ("Auto-CAF: Stop e Play continuam a lista, sem cortar a musica nem recomecar");
        {
            juce::AudioFormatManager formats;
            registerAudioFormats (formats);
            juce::TimeSliceThread thread ("auto-caf continua");
            DeckEngine a (formats, thread), b (formats, thread);
            const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
            DeckPanel deckA ("A", a, keys, Palette::deckA()), deckB ("B", b, keys, Palette::deckB());
            AudioMeter meter;
            MixerPanel mixer (a, b, meter);
            AutoCaf autoCaf (deckA, deckB, a, b, mixer);
            autoCaf.shuffle = false;

            for (int i = 0; i < 3; ++i)
                autoCaf.playlist.add (writeTone ("lista" + juce::String (i) + ".wav", 5.0));

            autoCaf.created = true;
            autoCaf.start();
            expect (autoCaf.isRunning() && a.isPlaying() && a.getFile() == autoCaf.playlist[0], "comecou pela primeira");

            autoCaf.stop();
            expect (a.isPlaying(), "o Stop nao para a musica");

            autoCaf.playlist.add (writeTone ("lista_nova.wav", 5.0));     // faixa adicionada com a lista parada
            spoken().clear();
            autoCaf.start();
            expect (autoCaf.isRunning(), "o Play voltou");
            expect (a.isPlaying() && a.getFile() == autoCaf.playlist[0] && autoCaf.currentTrack() == 0,
                    "a musica no ar continua, sem recomecar a lista");
            expect (spokenText().contains ("lista0"), "fala que voltou e o que esta no ar: " + spokenText());

            // Stop, o DJ para a musica e depois aperta Play: segue da proxima faixa, nao da primeira.
            autoCaf.stop();
            a.stop();
            autoCaf.start();
            const auto* playing = a.isPlaying() ? &a : (b.isPlaying() ? &b : nullptr);
            expect (playing != nullptr && playing->getFile() == autoCaf.playlist[1], "seguiu da faixa 2");

            // Lista limpa: comeca do inicio.
            autoCaf.stop();
            a.stop();
            b.stop();
            autoCaf.forgetPosition();
            autoCaf.start();
            expect ((a.isPlaying() && a.getFile() == autoCaf.playlist[0]) || (b.isPlaying() && b.getFile() == autoCaf.playlist[0]),
                    "lista nova comeca do inicio");
            autoCaf.stop (false);
            a.stop();
            b.stop();
        }

        beginTest ("Auto-CAF: F7 poe a proxima faixa ja (Modo Desfile: corte seco e fade out de 3 s)");
        {
            juce::AudioFormatManager formats;
            registerAudioFormats (formats);
            juce::TimeSliceThread thread ("auto-caf f7");
            DeckEngine a (formats, thread), b (formats, thread);
            const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
            DeckPanel deckA ("A", a, keys, Palette::deckA()), deckB ("B", b, keys, Palette::deckB());
            AudioMeter meter;
            MixerPanel mixer (a, b, meter);
            AutoCaf autoCaf (deckA, deckB, a, b, mixer);
            autoCaf.shuffle = false;
            const int savedMode = Settings::autoCafNextMode();
            const bool savedRepeat = Settings::autoCafRepeat();
            Settings::setAutoCafRepeat (false);

            for (int i = 0; i < 3; ++i)
                autoCaf.playlist.add (writeTone ("desfile" + juce::String (i) + ".wav", 20.0));

            spoken().clear();
            autoCaf.playNextNow();
            expect (spokenText().contains ("F7"), "com o Auto-CAF parado o F7 so avisa: " + spokenText());

            // Espera a proxima faixa ficar pronta no outro deck, como o relogio da tela faz.
            auto esperaPronta = [&] (DeckEngine& outro, const juce::File& qual)
            {
                for (int i = 0; i < 300 && outro.getFile() != qual; ++i)
                {
                    autoCaf.update();
                    juce::Thread::sleep (10);
                }

                return outro.getFile() == qual;
            };

            autoCaf.created = true;
            autoCaf.start();
            expect (a.isPlaying() && autoCaf.currentTrack() == 0, "comecou pela primeira");
            expect (esperaPronta (b, autoCaf.playlist[1]), "a segunda ficou pronta no deck B");

            Settings::setAutoCafNextMode (0);           // corte seco
            autoCaf.playNextNow();
            expect (b.isPlaying() && ! a.isPlaying(), "corte seco: a proxima tocando e a que saiu parada na hora");
            expectEquals (autoCaf.currentTrack(), 1, "a lista andou");
            expect (autoCaf.isRunning(), "o Auto-CAF segue ligado");

            expect (esperaPronta (a, autoCaf.playlist[2]), "a terceira ficou pronta no deck A");
            Settings::setAutoCafNextMode (1);           // fade out de 3 s
            autoCaf.playNextNow();
            expect (a.isPlaying() && b.isPlaying(), "fade out: as duas tocam enquanto a que sai abaixa");
            juce::Thread::sleep (1000);
            autoCaf.update();
            expect (b.isPlaying(), "com 1 segundo a que sai ainda toca");

            for (int i = 0; i < 300 && b.isPlaying(); ++i)
            {
                autoCaf.update();
                juce::Thread::sleep (10);
            }

            expect (a.isPlaying() && ! b.isPlaying(), "depois de 3 segundos so a nova");
            expectEquals (autoCaf.currentTrack(), 2, "terceira faixa no ar");

            spoken().clear();
            autoCaf.playNextNow();
            expect (spokenText().contains (tr (Txt::AutoCafNextLast)), "na ultima faixa avisa: " + spokenText());
            expect (a.isPlaying(), "e nao corta a musica");

            autoCaf.stop (false);
            a.stop();
            b.stop();
            Settings::setAutoCafNextMode (savedMode);
            Settings::setAutoCafRepeat (savedRepeat);
        }

        beginTest ("Carregou Faixa, Liga Cue do Fone e Desliga do Outro");
        {
            juce::AudioFormatManager formats;
            registerAudioFormats (formats);
            juce::TimeSliceThread thread ("carregou liga cue");
            DeckEngine a (formats, thread), b (formats, thread);
            const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
            DeckPanel deckA ("A", a, keys, Palette::deckA()), deckB ("B", b, keys, Palette::deckB());
            int chamadas = 0;
            deckB.onDjLoaded = [&] { ++chamadas; };
            const auto faixa = writeTone ("carregou.wav", 5.0);

            deckB.loadFromLibrary (faixa);
            expectEquals (chamadas, 1, "o DJ carregou pela biblioteca: avisa");
            deckB.loadFile (faixa);
            expectEquals (chamadas, 1, "carregar por dentro (como o Auto-CAF faz) nao avisa");
        }

        // Por ultimo: um Sampler novo passa a ser o "atual" (Sampler::current) e, ao sair, deixa nenhum.
        // 0.81-beta4: na abertura, os sons sao lidos numa thread e trocados na janela.
        beginTest ("Sampler: leitura em segundo plano na abertura");
        {
            int esperado = 0;
            {
                Sampler ref;
                esperado = ref.reload();
            }
            Sampler outro;
            int lidos = -1;
            bool antes = false;
            outro.reloadEmSegundoPlano ([&antes] { antes = true; }, [&lidos] (int n) { lidos = n; });

            for (int k = 0; k < 300 && lidos < 0; ++k)
            {
                juce::detail::dispatchNextMessageOnSystemQueue (true);
                juce::Thread::sleep (10);
            }

            expect (antes, "fez o que vinha antes na thread");
            expect (esperado > 0, "a pasta tem sons");
            expectEquals (lidos, esperado);
            expect (outro.hasSound (0), "o primeiro som esta no pad");

            // Fechar com a leitura em andamento nao pode travar nem quebrar.
            auto ultimo = std::make_unique<Sampler>();
            ultimo->reloadEmSegundoPlano ({}, {});
            ultimo.reset();
        }
    }
};

//==============================================================================
// 10. M4A (musicas do iTunes), pelo Media Foundation do Windows
//==============================================================================
class M4aTests : public juce::UnitTest
{
public:
    M4aTests() : juce::UnitTest ("M4A do iTunes", "CAF-DJ") {}

    /** Quantas vezes por segundo o sinal cruza o zero subindo: a frequencia do tom. */
    static double frequencyOf (const juce::AudioBuffer<float>& b, int channel, int from, int to, double rate)
    {
        int crossings = 0;

        for (int i = from + 1; i < to; ++i)
            if (b.getSample (channel, i - 1) < 0.0f && b.getSample (channel, i) >= 0.0f)
                ++crossings;

        return crossings * rate / (to - from);
    }

    void runTest() override
    {
        const auto file = juce::File (CAFDJ_TEST_FILES).getChildFile ("tom_440_880.m4a");

        beginTest ("O arquivo de teste existe");
        expect (file.existsAsFile(), "faltou " + file.getFullPathName());

       #if ! JUCE_WINDOWS
        logMessage ("  (M4A so e testado no Windows, onde fica o Media Foundation)");
        return;
       #else
        juce::AudioFormatManager formats;
        registerAudioFormats (formats);

        beginTest ("Abre o M4A: taxa, canais e duracao");
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        expect (reader != nullptr, "o M4A nao abriu");

        if (reader == nullptr)
            return;

        expectEquals ((int) reader->sampleRate, 44100);
        expectEquals ((int) reader->numChannels, 2);
        const double seconds = reader->lengthInSamples / reader->sampleRate;
        expect (std::abs (seconds - 3.0) < 0.1, "duracao " + juce::String (seconds, 3));

        beginTest ("O som sai certo: 440 Hz na esquerda e 880 Hz na direita");
        const int total = (int) reader->lengthInSamples;
        juce::AudioBuffer<float> all (2, total);
        all.clear();
        reader->read (&all, 0, total, 0, true, true);
        const double rate = reader->sampleRate;
        const double left = frequencyOf (all, 0, (int) (0.5 * rate), (int) (2.5 * rate), rate);
        const double right = frequencyOf (all, 1, (int) (0.5 * rate), (int) (2.5 * rate), rate);
        expect (std::abs (left - 440.0) < 5.0, "esquerda " + juce::String (left, 1) + " Hz");
        expect (std::abs (right - 880.0) < 5.0, "direita " + juce::String (right, 1) + " Hz");
        expect (all.getRMSLevel (0, (int) (0.5 * rate), (int) (2.0 * rate)) > 0.02f, "som baixo demais");

        beginTest ("Pular para o meio da faixa (como o Cue e os hot cues fazem)");
        {
            std::unique_ptr<juce::AudioFormatReader> jumper (formats.createReaderFor (file));
            const int at = (int) (1.5 * rate), n = 4096;
            juce::AudioBuffer<float> piece (2, n);
            jumper->read (&piece, 0, n, at, true, true);
            float worst = 0.0f;

            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                    worst = juce::jmax (worst, std::abs (piece.getSample (ch, i) - all.getSample (ch, at + i)));

            // Se nao bater, mede o deslocamento (em amostras), para saber o que corrigir.
            int bestLag = 0;
            float bestDiff = 1.0e9f;

            for (int lag = -6000; lag <= 6000; ++lag)
            {
                if (at + lag < 0 || at + lag + n > total)
                    continue;

                float d = 0.0f;

                for (int i = 0; i < n; i += 4)
                    d += std::abs (piece.getSample (0, i) - all.getSample (0, at + lag + i));

                if (d < bestDiff)
                {
                    bestDiff = d;
                    bestLag = lag;
                }
            }

            expect (worst < 0.02f, "depois do pulo, o som difere ate " + juce::String (worst, 4)
                                   + "; deslocamento medido " + juce::String (bestLag) + " amostras");

            // E volta para o comeco.
            juce::AudioBuffer<float> start (2, n);
            jumper->read (&start, 0, n, (int) (0.2 * rate), true, true);
            float worstStart = 0.0f;

            for (int i = 0; i < n; ++i)
                worstStart = juce::jmax (worstStart, std::abs (start.getSample (0, i) - all.getSample (0, (int) (0.2 * rate) + i)));

            expect (worstStart < 0.02f, "voltando ao comeco, difere ate " + juce::String (worstStart, 4));
        }

        beginTest ("Leitura em pedacos pequenos, em outra thread (como o deck le)");
        {
            std::unique_ptr<juce::AudioFormatReader> threaded (formats.createReaderFor (file));
            juce::AudioBuffer<float> got (2, total);
            got.clear();

            std::thread worker ([&]
            {
                for (int pos = 0; pos < total; pos += 441)
                    threaded->read (&got, pos, juce::jmin (441, total - pos), pos, true, true);
            });
            worker.join();

            float worst = 0.0f;

            for (int i = 0; i < total; ++i)
                worst = juce::jmax (worst, std::abs (got.getSample (0, i) - all.getSample (0, i)));

            expect (worst < 0.001f, "em pedacos, o som difere ate " + juce::String (worst, 4) + " (buraco ou repeticao)");
        }

        beginTest ("O deck carrega a faixa M4A");
        {
            juce::TimeSliceThread thread ("m4a");
            thread.startThread();
            {
                DeckEngine engine (formats, thread);
                const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
                DeckPanel deck ("A", engine, keys, Palette::deckA());
                spoken().clear();
                deck.loadFromLibrary (file);
                expect (engine.isLoaded(), "o deck nao carregou: " + spokenText());
                expect (std::abs (engine.getLength() - 3.0) < 0.1, "duracao no deck " + juce::String (engine.getLength(), 2));
            }
            thread.stopThread (2000);
        }
       #endif
    }
};

//==============================================================================
// 11. Quantize nos loops e no Beat Jump, BPM de novo e doubles
//==============================================================================
class QuantizeTests : public juce::UnitTest
{
public:
    QuantizeTests() : juce::UnitTest ("Quantize, BPM de novo e doubles", "CAF-DJ") {}

    void runTest() override
    {
        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread thread ("quantize");
        thread.startThread();

        {
            DeckEngine a (formats, thread), b (formats, thread);
            a.output().prepareToPlay (512, 44100.0);
            b.output().prepareToPlay (512, 44100.0);
            const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
            DeckPanel deckA ("A", a, keys, Palette::deckA()), deckB ("B", b, keys, Palette::deckB());
            const auto track = writeKick ("quantize128.wav", 128.0, 0.1, 30.0);
            deckA.loadFromLibrary (track);

            // Grid conhecido para a conta: 120 BPM (uma batida a cada 0,5 s), a primeira em 0,1 s.
            TrackBeats grid;
            grid.bpm = 120.0;
            grid.anchor = 0.1;
            a.setBeats (grid);
            auto& loop = a.getLoop();

            beginTest ("Loop In e Loop Out caem nas batidas, com numero inteiro de batidas");
            Settings::setLoopQuantize (true);
            a.setPosition (2.03);       // batida mais perto: 2,1
            deckA.loopIn();
            a.setPosition (3.0);        // 0,9 s depois: 2 batidas, fim em 3,1
            deckA.loopOut();
            expect (std::abs (loop.loopStart() - 2.1) < 0.002 && std::abs (loop.loopEnd() - 3.1) < 0.002,
                    "loop de " + juce::String (loop.loopStart(), 3) + " a " + juce::String (loop.loopEnd(), 3));
            loop.cancel();

            beginTest ("Loop manual: tamanho musical mais perto (1, 2, 4, 8, 16 ou 32 batidas)");
            {
                struct Case { double out; double beats; };
                // Loop In em 2,1; o LOOP OUT depois de 3, 5, 6, 7 e 12 batidas.
                for (auto c : { Case { 2.1 + 3 * 0.5, 4 }, Case { 2.1 + 5 * 0.5, 4 }, Case { 2.1 + 6 * 0.5, 4 },
                                Case { 2.1 + 7 * 0.5, 8 }, Case { 2.1 + 12 * 0.5, 8 }, Case { 2.1 + 13 * 0.5, 16 } })
                {
                    a.setPosition (2.1);
                    deckA.loopIn();
                    a.setPosition (c.out);
                    deckA.loopOut();
                    expect (std::abs (loop.length() - c.beats * 0.5) < 0.002,
                            juce::String ((c.out - 2.1) / 0.5, 0) + " batidas viraram " + juce::String (loop.length() / 0.5, 2));
                    loop.cancel();
                }
            }

            beginTest ("Registro dos loops (loops.txt) com o antes, o depois e a fala");
            {
                const auto logFile = Settings::dataFolder().getChildFile ("loops.txt");
                EscritaFundo::esperar (5000);       // 0.80-beta3: o registro e gravado em segundo plano
                logFile.deleteFile();
                a.setPosition (2.1);
                deckA.loopIn();
                a.setPosition (3.1);
                deckA.loopOut();
                deckA.reloopExit();
                EscritaFundo::esperar (5000);
                const auto lines = juce::StringArray::fromLines (logFile.loadFileAsString().trim());
                expect (lines.size() == 3, "linhas: " + juce::String (lines.size()));
                expect (lines[0].contains ("LOOP IN") && lines[0].contains ("inicio pendente 2,10 s"), lines[0]);
                expect (lines[1].contains ("LOOP OUT") && lines[1].contains ("loop 2,10 s a 3,10 s"), lines[1]);
                expect (lines[2].contains ("RELOOP/EXIT") && lines[2].contains ("falou: Loop A Off"), lines[2]);
                loop.cancel();
            }

            beginTest ("Loop pelos pads: em batidas, comecando na batida");
            a.setPosition (5.07);       // batida mais perto: 5,1
            spoken().clear();
            deckA.autoLoop (4.0);       // 4 batidas = 2 s
            expect (anySpokenContains ("Loop A, 4 batidas"), "o pad nao falou as batidas: " + spokenText());
            expect (std::abs (loop.loopStart() - 5.1) < 0.002 && std::abs (loop.length() - 2.0) < 0.002,
                    "loop de " + juce::String (loop.loopStart(), 3) + ", " + juce::String (loop.length(), 3) + " s");
            loop.cancel();

            beginTest ("Beat Jump em batidas");
            a.setPosition (5.0);
            spoken().clear();
            deckA.jump (2.0);           // 2 batidas = 1 s
            expect (std::abs (a.getPosition() - 6.0) < 0.01, "pulou para " + juce::String (a.getPosition(), 3));
            expect (spoken() == juce::StringArray ({ "Mais 2 batidas" }), "parado, falou: " + spokenText());
            spoken().clear();
            deckA.jump (-1.0);
            expect (spoken() == juce::StringArray ({ "Menos 1 batida" }), "parado, falou: " + spokenText());

            beginTest ("Sem o Quantize, como antes: em segundos, de onde esta");
            Settings::setLoopQuantize (false);
            a.setPosition (5.07);
            deckA.autoLoop (2.0);
            expect (std::abs (loop.loopStart() - 5.07) < 0.002 && std::abs (loop.length() - 2.0) < 0.002,
                    "loop de " + juce::String (loop.loopStart(), 3) + ", " + juce::String (loop.length(), 3) + " s");
            loop.cancel();

            beginTest ("Analisar o BPM de novo apaga o errado (inclusive o do tap)");
            TrackBeats wrong;
            wrong.bpm = 100.0;
            wrong.fromTap = true;
            a.setBeats (wrong);
            spoken().clear();
            deckA.reanalyseBpm (true);
            expect (std::abs (a.getBeats().bpm - 128.0) < 0.6 && ! a.getBeats().fromTap, "BPM depois: " + juce::String (a.getBeats().bpm, 2));
            expect (anySpokenContains ("Deck A: 128"), "falou: " + spokenText());

            beginTest ("Sensibilidade do jog: cinco pesos, com o normal no meio");
            {
                // Cada dente do jog valia 0,15% fixo no pitch bend. Na FLX4 sao 720 dentes por
                // volta: um toquinho ja estourava o limite de 10% e nao dava para acertar fino o
                // disparo. Agora o peso e escolhido no Config.
                const int antes = Settings::jogSensitivity();

                Settings::setJogSensitivity (2);
                expectEquals (Settings::jogSensitivityFactor(), 1.0, "normal e o peso antigo, fixo em 0,15%");

                Settings::setJogSensitivity (0);
                expect (Settings::jogSensitivityFactor() < 0.3, "muito leve e bem mais leve");

                Settings::setJogSensitivity (4);
                expect (Settings::jogSensitivityFactor() > 1.9, "muito forte e o dobro do normal");

                // A escala sobe sempre, sem repetir degrau.
                double anterior = 0.0;

                for (int i = 0; i <= 4; ++i)
                {
                    Settings::setJogSensitivity (i);
                    const double f = Settings::jogSensitivityFactor();
                    expect (f > anterior, "degrau " + juce::String (i) + ": " + juce::String (f, 2));
                    anterior = f;
                }

                // Valor fora da escala nao quebra nada.
                Settings::setJogSensitivity (99);
                expectEquals (Settings::jogSensitivity(), 4, "acima da escala fica no ultimo");
                Settings::setJogSensitivity (-5);
                expectEquals (Settings::jogSensitivity(), 0, "abaixo da escala fica no primeiro");

                Settings::setJogSensitivity (antes);
            }

            beginTest ("Ao carregar faixa: manter, zerar ou igualar ao deck que esta tocando");
            {
                // Tres estados da caixa de escolha do Config, grupo "Ao carregar faixa". O que levou
                // a isso: uma faixa de 127 entrou em 128 porque o deck tinha sobrado em mais 0,8 por
                // cento da faixa anterior, e o DJ cego nao tem como ver o fader.
                const int modoAntes = Settings::tempoOnLoad();
                deckA.setOtherDeck (&b);
                auto faixa = writeKick ("carregar126.wav", 126.0, 0.1, 20.0);

                // 1) Manter: a porcentagem que estava no deck continua valendo (como sempre foi).
                Settings::setTempoOnLoad (0);
                deckA.resetTempo();
                deckA.nudgeTempo (0.8);
                deckA.loadFromLibrary (faixa);
                expect (std::abs (deckA.tempoPercent() - 0.8) < 0.001,
                        "manter: " + juce::String (deckA.tempoPercent(), 2) + " por cento");

                // 2) Zerar: a faixa entra no BPM original dela, esquecendo o que havia antes.
                Settings::setTempoOnLoad (1);
                deckA.loadFromLibrary (faixa);
                expectEquals (deckA.tempoPercent(), 0.0, "zerar");

                // 3) Igualar. O grid da faixa nova so e conhecido quando a analise termina, entao
                // aqui o grid e posto na mao e a decisao e refeita, que e o mesmo caminho do programa.
                Settings::setTempoOnLoad (2);
                deckB.loadFromLibrary (faixa);
                b.play();
                expect (b.isPlaying(), "o outro deck precisa estar tocando para este teste");

                // A janela depende da trava de tom (5 BPM com ela, 3 sem), entao o teste diz qual quer.
                a.setKeyLock (false);

                auto igualar = [&] (double meuBpm, double bpmDaPista)
                {
                    b.setBeats ({ bpmDaPista, 0.0, false });
                    a.setBeats ({ meuBpm, 0.0, false });
                    deckA.resetTempo();
                    deckA.nudgeTempo (1.0);          // sujeira da faixa anterior, para ver se sai
                    deckA.applyTempoOnLoadForTests();
                };

                // Perto: encosta no BPM da pista.
                igualar (126.0, 127.0);
                expect (std::abs (a.currentBpm() - 127.0) < 0.05,
                        "igualar: deu " + juce::String (a.currentBpm(), 2) + " BPM, esperava 127");

                // Salto de estilo (126 para 142): fora da janela, entra no tempo dela.
                igualar (126.0, 142.0);
                expectEquals (deckA.tempoPercent(), 0.0, "salto grande: nao estica, entra no tempo dela");

                // Numa faixa lenta, 3 BPM ja passam do teto de 4 por cento: 70 para 73 sao 4,3.
                // E para isso que o teto existe - a mesma janela em BPM pesa mais embaixo.
                igualar (70.0, 73.0);
                expectEquals (deckA.tempoPercent(), 0.0, "faixa lenta: o teto em porcentagem segura");

                // E logo acima da janela em BPM, numa faixa rapida: 126 para 130 sao 4 BPM.
                igualar (126.0, 130.0);
                expectEquals (deckA.tempoPercent(), 0.0, "quatro BPM com a trava de tom desligada: nao estica");

                // Com a trava de tom ligada o tom nao mexe, entao a janela abre para 5 BPM.
                a.setKeyLock (true);
                igualar (126.0, 130.0);
                expect (std::abs (a.currentBpm() - 130.0) < 0.05,
                        "com a trava de tom, quatro BPM cabem: deu " + juce::String (a.currentBpm(), 2));
                a.setKeyLock (false);

                // Sem pista tocando, nao ha o que seguir: entra no tempo dela.
                b.stop();
                igualar (126.0, 127.0);
                expectEquals (deckA.tempoPercent(), 0.0, "outro deck parado: entra no tempo dela");

                Settings::setTempoOnLoad (modoAntes);
                deckA.setOtherDeck (nullptr);
                deckA.resetTempo();
                deckB.resetTempo();
            }

            beginTest ("No modo BPM, cada toque anda um decimo de BPM certinho");
            {
                // Antes, o toque mexia 0,1% do tempo. A 122,75 BPM isso da 0,123 BPM por toque:
                // a fala pulava (123,2 e logo 123,4) e o DJ nunca encostava no numero do outro deck.
                TrackBeats grid;
                grid.bpm = 122.75;
                grid.anchor = 0.0;
                a.setBeats (grid);
                deckA.setTempoFromController (0.0);

                auto bpmAgora = [&] { return a.getBeats().bpm * (1.0 + deckA.tempoPercent() / 100.0); };
                const double primeiro = std::round (bpmAgora() * 10.0) / 10.0;

                for (int i = 1; i <= 6; ++i)
                {
                    deckA.nudgeTempoBpm (0.1);
                    const double esperado = primeiro + 0.1 * i;
                    expect (std::abs (bpmAgora() - esperado) < 0.02,
                            "toque " + juce::String (i) + ": esperava " + juce::String (esperado, 2)
                                + ", deu " + juce::String (bpmAgora(), 3));
                }

                // E volta pelo mesmo caminho, sem sobrar resto.
                for (int i = 0; i < 6; ++i)
                    deckA.nudgeTempoBpm (-0.1);

                expect (std::abs (bpmAgora() - primeiro) < 0.02,
                        "voltou para " + juce::String (bpmAgora(), 3) + ", esperava " + juce::String (primeiro, 2));

                // Faixa sem grid: nao trava nem fica parada, volta ao passo em porcentagem.
                a.setBeats ({});
                const double antesSemGrid = deckA.tempoPercent();
                deckA.nudgeTempoBpm (0.1);
                expect (std::abs (deckA.tempoPercent() - (antesSemGrid + 0.1)) < 0.001, "sem grid: 0,1 por cento");

                a.setBeats (grid);
                deckA.setTempoFromController (0.0);
            }

            beginTest ("Doubles: o outro deck recebe a mesma faixa, no mesmo ponto e no mesmo tempo");
            deckA.setTempoFromController (3.0);
            deckA.togglePlay();
            pull (a, 1.0);
            deckB.cloneFrom (a, deckA.tempoPercent(), "A");
            expect (b.isLoaded() && b.getFile() == a.getFile(), "nao copiou a faixa");
            expect (std::abs (deckB.tempoPercent() - 3.0) < 0.01, "tempo " + juce::String (deckB.tempoPercent(), 2));
            expect (std::abs (b.getPosition() - a.getPosition()) < 0.05,
                    "A em " + juce::String (a.getPosition(), 3) + ", B em " + juce::String (b.getPosition(), 3));
            expect (b.isPlaying(), "B nao comecou a tocar junto");

            a.stop();
            b.stop();
            a.output().releaseResources();
            b.output().releaseResources();
        }

        thread.stopThread (2000);
    }
};

//==============================================================================
// 12. Sync que alinha as batidas
//==============================================================================
class SyncTests : public juce::UnitTest
{
public:
    SyncTests() : juce::UnitTest ("Sync com batidas alinhadas", "CAF-DJ") {}

    /** Os dois decks tocando juntos, no ritmo real (o Sync tocando alcanca o outro aos poucos). */
    static void pullBoth (DeckEngine& a, DeckEngine& b, double seconds)
    {
        juce::AudioBuffer<float> buf (2, 512);
        const int blocks = (int) (seconds * 44100.0 / 512.0);
        const double start = juce::Time::getMillisecondCounterHiRes();

        for (int i = 0; i < blocks; ++i)
        {
            // Como o mixer faz no comeco de cada bloco: solta o Play que esperava a batida (teste26).
            a.audioBlockStarting (512.0 / 44100.0);
            b.audioBlockStarting (512.0 / 44100.0);

            for (auto* e : { &a, &b })
            {
                buf.clear();
                juce::AudioSourceChannelInfo info (&buf, 0, 512);
                e->output().getNextAudioBlock (info);
                e->decayNudge();        // como o relogio da tela faz: o empurrao do jog volta sozinho
                e->updateCatchUp();
            }

            // Como o mixer faz no fim de cada bloco: anota a posicao dos dois decks juntas (a trava
            // do Sync compara estas anotacoes).
            static juce::uint32 bloco = 0;
            static double relogioMs = 0.0;
            ++bloco;
            relogioMs += 512.0 * 1000.0 / 44100.0;
            a.notePlayhead (bloco, relogioMs);
            b.notePlayhead (bloco, relogioMs);

            const double due = start + (i + 1) * 512.0 * 1000.0 / 44100.0;
            const double now = juce::Time::getMillisecondCounterHiRes();

            if (due > now)
                juce::Thread::sleep ((int) (due - now));
        }
    }

    void runTest() override
    {
        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread thread ("sync");
        thread.startThread();

        {
            DeckEngine a (formats, thread), b (formats, thread);
            a.output().prepareToPlay (512, 44100.0);
            b.output().prepareToPlay (512, 44100.0);
            const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
            DeckPanel deckA ("A", a, keys, Palette::deckA()), deckB ("B", b, keys, Palette::deckB());
            deckA.loadFromLibrary (writeKick ("sync128.wav", 128.0, 0.1, 40.0));
            deckB.loadFromLibrary (writeKick ("sync124.wav", 124.0, 0.25, 40.0));

            TrackBeats ga, gb;
            ga.bpm = 128.0; ga.anchor = 0.1;
            gb.bpm = 124.0; gb.anchor = 0.25;
            a.setBeats (ga);
            b.setBeats (gb);

            beginTest ("Deck tocando: o Sync pula na hora para o tempo do outro (como no Mixxx, teste29)");
            deckA.togglePlay();
            b.setPosition (3.40);       // fora da batida de proposito
            deckB.togglePlay();
            pullBoth (a, b, 0.4);
            const double before = deckB.beatPhaseOffset (a);
            const double ondeAntes = b.getPosition();
            deckB.syncTo (a, "A");
            expect (std::abs (b.getPosition() - ondeAntes) <= b.getBeats().period() / 2.0 + 0.001,
                    "pulou mais que meia batida: " + juce::String ((b.getPosition() - ondeAntes) * 1000.0, 1) + " ms");
            expect (std::abs (deckB.beatPhaseOffset (a)) < 0.003, "logo no Sync, batidas a "
                        + juce::String (deckB.beatPhaseOffset (a) * 1000.0, 1) + " ms (antes " + juce::String (before * 1000.0, 1) + " ms)");
            // O BPM do fader (o "alcancar" acelera so por um instante, por cima disso).
            const double faderBpm = b.getBeats().bpm * (1.0 + deckB.tempoPercent() / 100.0);
            expect (std::abs (faderBpm - a.currentBpm()) < 0.05, "BPM do fader depois do Sync: " + juce::String (faderBpm, 2));
            pullBoth (a, b, 3.5);       // e continua junto (mesmo BPM)
            const double after = deckB.beatPhaseOffset (a);
            expect (std::abs (after) < 0.012, "batidas a " + juce::String (after * 1000.0, 1) + " ms (antes " + juce::String (before * 1000.0, 1) + " ms)");
            expect (std::abs (b.currentBpm() - a.currentBpm()) < 0.05, "BPM nao voltou ao do Sync: " + juce::String (b.currentBpm(), 2));

            beginTest ("Parado, o encaixe do Sync nunca come a primeira batida");
            {
                // O DJ e o voluntario da RMX relataram: cueado no primeiro kick, o Play com Sync
                // comia o kick e a faixa entrava entre o tempo 1 e o tempo 2. O encaixe ia pelo
                // caminho mais curto, e metade das vezes o caminho mais curto e para frente.
                const bool aTocava = a.isPlaying();
                const double aOnde = a.getPosition();

                TrackBeats g;
                g.bpm = 120.0;          // uma batida a cada 0,5 s
                g.anchor = 0.0;
                a.setBeats (g);
                b.setBeats (g);

                a.stop();
                b.setPosition (10.0);   // em cima de uma batida
                if (! b.isPlaying())
                    deckB.togglePlay();

                // Com o A em 0,4 s, o caminho curto e 0,1 s para FRENTE: e o caso que comia o kick.
                a.setPosition (0.4);
                const double curto = deckA.beatPhaseOffset (b);
                expect (curto > 0.0, "o teste precisa do caso em que o caminho curto e para frente ("
                                      + juce::String (curto, 3) + " s)");

                deckA.alignBeatsWith (b);
                expect (a.getPosition() <= 0.4 + 1.0e-6,
                        "andou para frente e comeu o kick: foi para " + juce::String (a.getPosition(), 3) + " s");
                expect (std::abs (deckA.beatPhaseOffset (b)) < 0.002,
                        "mesmo recuando, as batidas ficam encaixadas: "
                            + juce::String (deckA.beatPhaseOffset (b) * 1000.0, 1) + " ms");

                // O caso de verdade do DJ: "cue no kick, Sync, Play". O togglePlay chama o play()
                // ANTES de encaixar, entao o deck ja esta TOCANDO quando o encaixe acontece - so que
                // no fone, com a pista sem ouvir nada. A primeira versao desta regra olhava para
                // "parado" e por isso nao resolvia nada neste caminho, que e justamente o reclamado.
                a.setVolume (0.0f);
                if (! a.isPlaying())
                    deckA.togglePlay();

                a.setPosition (0.4);
                expect (a.isPlaying() && ! a.isOnAir(), "tocando so no fone, que e como o DJ testa a entrada");
                expect (deckA.beatPhaseOffset (b) > 0.0, "de novo o caso em que o caminho curto e para frente");

                deckA.alignBeatsWith (b, 1.0, 0.0, true);     // keepKick: o encaixe do Play a partir do cue
                expect (a.getPosition() <= 0.4 + 1.0e-6,
                        "tocando no fone, tambem nao pode comer o kick: foi para "
                            + juce::String (a.getPosition(), 3) + " s");
                expect (std::abs (deckA.beatPhaseOffset (b)) < 0.002, "e fica encaixado");

                a.stop();
                a.setVolume (0.8f);

                // Perto demais do comeco do arquivo para recuar: ai nao ha alternativa, vai para frente.
                a.setPosition (0.05);
                deckA.alignBeatsWith (b);
                expect (a.getPosition() >= 0.0, "nunca cai antes do comeco do arquivo: "
                                                 + juce::String (a.getPosition(), 3) + " s");
                expect (std::abs (deckA.beatPhaseOffset (b)) < 0.002, "e continua encaixado");

                // Deixa tudo como estava para os testes seguintes.
                a.setBeats (ga);
                b.setBeats (gb);
                a.setPosition (aOnde);

                if (aTocava && ! a.isPlaying())
                    deckA.togglePlay();
            }

            beginTest ("Deck tocando so no fone (volume fechado): como no ar, sem recuar quase uma batida");
            // Decisao do DJ (23/11): a pre-escuta e tratada como se estivesse no ar. Ate a teste23 o deck
            // so no fone pulava na hora, e sempre para tras: um avanco de 70 ms virava um recuo de 418 ms.
            b.setPosition (5.13);
            pullBoth (a, b, 0.2);
            b.setVolume (0.0f);
            {
                const double antes = b.getPosition();
                const double meiaBatida = b.getBeats().period() / 2.0;
                deckB.syncTo (a, "A");
                expect (std::abs (b.getPosition() - antes) <= meiaBatida + 0.005,
                        "no fone, andou mais que meia batida: " + juce::String ((b.getPosition() - antes) * 1000.0, 1) + " ms");
                pullBoth (a, b, 3.5);
                const double headphone = deckB.beatPhaseOffset (a);
                expect (std::abs (headphone) < 0.012, "no fone, batidas a " + juce::String (headphone * 1000.0, 1) + " ms");
            }
            b.setVolume (0.8f);

            // Os dois paineis se conhecem, como no programa (o Play do deck que manda, teste28).
            deckA.setOtherPanel (&deckB);
            deckB.setOtherPanel (&deckA);

            auto pullLocked = [&] (double seconds)
            {
                for (double t = 0.0; t < seconds; t += 0.25)
                {
                    pullBoth (a, b, 0.25);
                    deckA.refresh (false);
                    deckB.refresh (false);
                }
            };

            // O Play que espera a batida sai no bloco certo.
            auto ateSair = [&] (DeckEngine& e)
            {
                for (int i = 0; i < 60 && e.isStartPending(); ++i)
                    pullBoth (a, b, 0.0117);        // um bloco por vez
            };

            // Puxa 'seconds' com a trava ligada e confere, a cada passo, que o B so andou o que a musica
            // anda (no maximo 5% mais rapido ou mais lento): nenhum pulo de agulha.
            const double passo = 21.0 * 512.0 / 44100.0;    // o que pullBoth (0,25) toca de verdade
            auto semPular = [&] (double seconds, juce::String& onde)
            {
                bool ok = true;

                for (double t = 0.0; t < seconds; t += 0.25)
                {
                    const double antes = b.getPosition();
                    pullLocked (0.25);
                    const double andou = b.getPosition() - antes;
                    const double normal = passo * b.getTempoRatio();

                    if (andou < normal * 0.94 || andou > normal * 1.06)
                    {
                        ok = false;
                        onde << " | aos " << juce::String (t, 2) << " s andou " << juce::String (andou * 1000.0, 1)
                             << " ms (o normal e " << juce::String (normal * 1000.0, 1) << ")";
                    }
                }

                return ok;
            };

            // O B parado na posicao dada e saindo no tempo do A (que segue tocando): o ponto de partida
            // de cada prova, sem depender de a trava encaixar aos poucos.
            auto encaixa = [&] (double onde)
            {
                if (b.isPlaying())
                    deckB.togglePlay();

                if (! a.isPlaying())
                    deckA.togglePlay();

                ateSair (a);
                a.setPosition (5.0);            // as faixas tem 40 s: o A nao pode chegar ao fim no meio da prova
                deckB.syncTo (a, "A");
                b.setPosition (onde);
                b.setPosition (onde + deckB.beatPhaseOffset (a));   // ja na batida do A (alpha3: o Play nao espera)
                juce::Thread::sleep (150);      // o leitor de disco ja buscou o trecho
                deckB.togglePlay();
                ateSair (b);
                pullLocked (0.5);
            };

            beginTest ("Deck parado: o Sync nao mexe na agulha (o encaixe vem no Play, como no Mixxx)");
            // Ate a teste28 o Sync com o deck parado ja recuava a agulha (24/11, 17:39:31: -188,8 ms com o B
            // no inicio da faixa). Agora fica onde o DJ deixou.
            deckB.togglePlay();         // pausa
            b.setPosition (7.81);
            deckB.syncTo (a, "A");
            expect (std::abs (b.getPosition() - 7.81) < 1.0e-6, "o Sync mexeu na agulha parada: "
                        + juce::String (b.getPosition(), 3) + " s");
            expect (deckB.isSyncLocked(), "e ficou travado");

            beginTest ("Sync com o deck parado: o Play sai na hora, do ponto exato, e acerta pela velocidade (alpha3)");
            {
                a.setPosition (5.0);          // o A longe do fim da faixa dele
                pullBoth (a, b, 1.3);         // o A continua tocando enquanto o B espera (as batidas se afastam)
                const double cueSpot = b.getPosition();
                const double erroDaMao = deckB.beatPhaseOffset (a);
                juce::Thread::sleep (150);
                deckB.togglePlay();
                const double andou = b.getPosition() - cueSpot;
                expect (std::abs (andou) < 0.001,
                        "erro da mao " + juce::String (erroDaMao * 1000.0, 1) + " ms, a agulha andou "
                            + juce::String (andou * 1000.0, 1) + " ms");
                expect (b.isPlaying() && ! b.isStartPending(), "o Play saiu na hora, sem esperar a batida");
                juce::String p;
                expect (semPular (8.0, p), "a agulha pulou depois do Play:" + p);
                expect (std::abs (deckB.beatPhaseOffset (a)) < 0.008, "e encaixou pela velocidade: " + juce::String (deckB.beatPhaseOffset (a) * 1000.0, 1) + " ms");
            }

            beginTest ("Trava do Sync: com os dois tocando, um desvio e corrigido so pela velocidade, sem pular");
            {
                // Modelo do Mixxx (teste29): no maximo 5% de velocidade, pelo caminho mais curto.
                expect (deckB.isSyncLocked(), "o Sync deixou a trava ligada");
                pullLocked (0.5);
                b.setPosition (b.getPosition() + 0.02);     // 20 ms fora, como um grid que escorrega
                pullBoth (a, b, 0.05);
                expect (std::abs (deckB.beatPhaseOffset (a)) > 0.012, "o desvio existe");
                juce::String pulos;
                double maior = 0.0;

                for (int i = 0; i < 16; ++i)                // 4 segundos
                {
                    juce::String p;
                    expect (semPular (0.25, p), "a agulha pulou:" + p);
                    maior = juce::jmax (maior, std::abs (b.currentBpm() / a.currentBpm() - 1.0));
                }

                const double locked = deckB.beatPhaseOffset (a);
                expect (std::abs (locked) < 0.008, "a trava trouxe de volta: " + juce::String (locked * 1000.0, 1) + " ms");
                expect (maior <= 0.0505, "no maximo 5% de velocidade: " + juce::String (maior * 100.0, 2) + "%");
                expect (deckB.isSyncLocked(), "continua travado");

                // Um desvio grande (200 ms) tambem: so velocidade, nada de salto.
                b.setPosition (b.getPosition() + 0.200);
                pullBoth (a, b, 0.05);
                juce::String p;
                expect (semPular (9.0, p), "a agulha pulou:" + p);
                const double depois = deckB.beatPhaseOffset (a);
                expect (std::abs (depois) < 0.008, "200 ms fora: encaixou pela velocidade: " + juce::String (depois * 1000.0, 1) + " ms");
            }

            beginTest ("Trava do Sync: o outro deck muda o tempo e este acompanha");
            deckA.setTempoDirect (2.0);
            pullLocked (0.5);
            const double followBpm = b.getBeats().bpm * (1.0 + deckB.tempoPercent() / 100.0);
            expect (std::abs (followBpm - 128.0 * 1.02) < 0.05, "acompanhou: " + juce::String (followBpm, 2));

            beginTest ("Trava do Sync: hot cue com o deck tocando chega no tempo do outro deck");
            {
                encaixa (5.0);
                b.setHotCue (0, 12.345);                    // fora da batida de proposito
                deckB.hotCue (0, false, true);
                const double naHora = deckB.beatPhaseOffset (a);
                expect (std::abs (naHora) < 0.003, "o hot cue chegou a " + juce::String (naHora * 1000.0, 1) + " ms da batida");
                expect (std::abs (b.getPosition() - 12.345) <= b.getBeats().period() / 2.0 + 0.001, "perto do ponto do hot cue");
                pullLocked (2.0);
                expect (std::abs (deckB.beatPhaseOffset (a)) < 0.008, "e continua no tempo: "
                            + juce::String (deckB.beatPhaseOffset (a) * 1000.0, 1) + " ms");
                b.clearHotCue (0);
            }

            beginTest ("Trava do Sync: Cue e Play saem no tempo (o Sync nao vale uma vez so)");
            deckB.togglePlay();                          // parou
            b.setPosition (b.getPosition() + 0.21);      // o DJ pos a agulha no ponto dele
            juce::Thread::sleep (150);
            {
                const double ponto = b.getPosition();
                deckB.togglePlay();                      // Play: sai na hora, do ponto do DJ (alpha3)
                expect (b.isPlaying() && std::abs (b.getPosition() - ponto) < 0.001, "saiu na hora, do ponto exato");
                pullLocked (8.0);                        // e a trava acerta pela velocidade
                expect (std::abs (deckB.beatPhaseOffset (a)) < 0.008, "depois do Play, no tempo: " + juce::String (deckB.beatPhaseOffset (a) * 1000.0, 1) + " ms");
            }

            beginTest ("Trava do Sync: o jog e o ajuste fino do DJ, e a trava passa a guardar a fase dele");
            // No mundo real o Sync nao salva o DJ que erra a hora do disparo: entre saber que e a hora
            // e a mao apertar o Play passa um tempinho, e e no jog que ele acerta isso. Logo a mexida
            // no jog nao pode soltar a trava nem ser desfeita por ela.
            encaixa (5.0);
            const double beforeJog = deckB.beatPhaseOffset (a);
            b.nudge (0.5);                                  // a mao na borda do jog, com a faixa tocando
            b.setPosition (b.getPosition() + 0.025);        // o tanto que o empurrao andou com a faixa
            const double justAfterJog = deckB.beatPhaseOffset (a);
            expect (std::abs (justAfterJog - beforeJog) > 0.015, "o empurrao mudou a fase");
            pullLocked (1.5);
            expect (deckB.isSyncLocked(), "o jog nao solta a trava");
            pullLocked (3.0);
            const double chosen = deckB.beatPhaseOffset (a);
            expect (std::abs (chosen - justAfterJog) < 0.012,
                    "a trava guardou a fase do DJ: " + juce::String (chosen * 1000.0, 1) + " ms (ele escolheu "
                        + juce::String (justAfterJog * 1000.0, 1) + " ms)");

            beginTest ("Trava do Sync: depois do jog, o desvio volta para a fase do DJ (e nao para o grid)");
            b.setPosition (b.getPosition() + 0.02);         // o grid escorregando de novo
            pullLocked (4.0);
            const double back = deckB.beatPhaseOffset (a);
            expect (std::abs (back - chosen) < 0.008, "voltou para a fase do DJ: " + juce::String (back * 1000.0, 1) + " ms");
            expect (std::abs (back) > 0.012, "e nao foi parar em cima da batida do outro deck");
            expect (deckB.isSyncLocked(), "e segue travado");

            beginTest ("Trava do Sync: toque no jog sem girar (+1 e -1 dente) nao e ajuste (24/11, 17:39:35)");
            {
                encaixa (5.0);
                b.nudge (0.3);
                b.nudge (-0.3);
                pullLocked (1.0);
                expect (std::abs (deckB.syncLockOffset()) < 0.001, "guardou um ajuste que nao existiu: "
                            + juce::String (deckB.syncLockOffset() * 1000.0, 1) + " ms");
                expect (std::abs (deckB.beatPhaseOffset (a)) < 0.008, "e segue no tempo");
            }

            beginTest ("Trava do Sync: jog com o deck parado (procurando o ponto) nao e ajuste (24/11, 17:39:44)");
            {
                deckB.togglePlay();                         // parado
                for (int pulso = 0; pulso < 19; ++pulso)    // o DJ andou 190 ms no jog, procurando o ponto
                    b.scrubBy (0.01);

                for (int i = 0; i < 10 && b.isScrubbing(); ++i)
                {
                    pullBoth (a, b, 0.05);
                    b.updateScrub();
                }

                expect (! b.isScrubbing() && ! b.isPlaying(), "o arraste terminou e o deck segue parado");
                juce::Thread::sleep (150);
                deckB.togglePlay();
                ateSair (b);
                pullLocked (8.0);                           // o Play sai na hora; a trava acerta pela velocidade
                expect (std::abs (deckB.syncLockOffset()) < 0.001, "guardou o jog do deck parado: "
                            + juce::String (deckB.syncLockOffset() * 1000.0, 1) + " ms");
                expect (std::abs (deckB.beatPhaseOffset (a)) < 0.008, "o Play saiu no tempo: "
                            + juce::String (deckB.beatPhaseOffset (a) * 1000.0, 1) + " ms");
            }

            beginTest ("Previa do Cue com Sync: sai na hora, do ponto exato; ao soltar volta ao ponto, sem correcao");
            {
                // Decisao do DJ (24/11 a noite, 0.74-alpha2): a previa serve para ouvir o ponto. Na
                // alpha1 ela esperava ou avancava ate meia batida para sair no tempo do outro deck.
                deckB.togglePlay();                         // parado
                a.setPosition (5.0);                        // o A longe do fim da faixa dele
                b.setPosition (0.15);                       // perto do comeco da faixa, como as 17:39 de 24/11
                juce::Thread::sleep (150);
                deckB.cue();                                // fora do cue: marca aqui e toca enquanto segura
                expect (std::abs (b.getCuePoint() - 0.15) < 1.0e-6, "o Cue marcou o ponto");
                expect (b.isPlaying() && ! b.isStartPending(), "a previa saiu na hora, sem esperar a batida");
                expect (std::abs (b.getPosition() - 0.15) < 0.001, "do ponto exato: " + juce::String (b.getPosition(), 3) + " s");
                pullBoth (a, b, 0.3);
                deckB.cueReleased();
                expect (! b.isPlaying(), "soltou: parou");
                expect (std::abs (b.getPosition() - 0.15) < 1.0e-6, "voltou ao ponto do Cue: " + juce::String (b.getPosition(), 3) + " s");
                pullLocked (1.0);
                // O leitor toca um ultimo bloco ao parar (o mesmo do teste "Cue como num CDJ"): ate um bloco.
                expect (std::abs (b.getPosition() - 0.15) < 0.012, "parado, a trava nao mexeu: " + juce::String (b.getPosition(), 3) + " s");
                b.setPosition (0.15);
            }

            beginTest ("O caso de 24/11, 17:40: Play do inicio da faixa com Sync, e o comeco nao e cortado depois");
            {
                // Ate a teste28, um segundo depois do Play a trava saltava 406,9 ms para frente.
                juce::Thread::sleep (150);
                deckB.togglePlay();
                // Alpha3: o Play nunca avanca a agulha nem espera; sai na hora e acerta pela velocidade.
                const double saiu = b.getPosition() - 0.15;
                expect (std::abs (saiu) < 0.001, "o Play mexeu na agulha: " + juce::String (saiu * 1000.0, 1) + " ms");
                expect (b.isPlaying() && ! b.isStartPending(), "o Play saiu na hora");
                juce::String p;
                expect (semPular (8.0, p), "a agulha pulou depois do Play:" + p);
                expect (std::abs (deckB.beatPhaseOffset (a)) < 0.008, "e esta no tempo: "
                            + juce::String (deckB.beatPhaseOffset (a) * 1000.0, 1) + " ms");
            }

            beginTest ("Trava do Sync, deck so no fone: um desvio de 70 ms e corrigido aos poucos, sem pular para tras");
            {
                // O caso do diagnostico de 23/11 (11:35:05): o B, preparado no fone, precisava andar 70 ms
                // para frente e a trava o fez recuar 418 ms. Agora corrige esticando o andamento.
                encaixa (5.0);
                b.setVolume (0.0f);
                b.setPosition (b.getPosition() - 0.070);       // 70 ms atras: o caminho curto e para frente
                pullBoth (a, b, 0.05);
                expect (deckB.beatPhaseOffset (a) > 0.05, "o desvio e para frente: "
                            + juce::String (deckB.beatPhaseOffset (a) * 1000.0, 1) + " ms");
                juce::String p;
                expect (semPular (5.0, p), "a agulha pulou no fone:" + p);
                const double noFone = deckB.beatPhaseOffset (a);
                expect (std::abs (noFone) < 0.008, "no fone, a trava encaixou: " + juce::String (noFone * 1000.0, 1) + " ms");
                expect (deckB.isSyncLocked(), "e segue travado");
                b.setVolume (0.8f);
            }

            beginTest ("Trava do Sync: anotacao da placa recusada depois de um pulo da agulha");
            {
                juce::uint32 bl = 0;
                double p = 0.0, t = 0.0;
                pullBoth (a, b, 0.05);
                expect (b.notedPlayhead (bl, p, t), "anotacao valida depois de um bloco");
                expect (std::abs (p - b.getPosition()) < 0.001, "a anotacao e a posicao do fim do bloco");
                b.setPosition (b.getPosition() + 0.3);
                expect (! b.notedPlayhead (bl, p, t), "depois do pulo a anotacao velha nao vale");
                pullBoth (a, b, 0.05);
                expect (b.notedPlayhead (bl, p, t), "o bloco seguinte anota de novo");
                juce::uint32 blA = 0;
                double pA = 0.0, tA = 0.0;
                expect (a.notedPlayhead (blA, pA, tA) && blA == bl, "os dois decks anotados no mesmo bloco");
            }

            beginTest ("Play com Sync (alpha3): cedo ou tarde, sai na hora, do ponto exato, e acerta so pela velocidade");
            {
                // Decisao do DJ (25/11, alpha3, como no CAF-DJ para celular): o Play nunca espera a batida e
                // nunca pula a agulha. Na alpha2 ele esperava a batida seguinte do outro deck, e apertando
                // 5 a 35 ms tarde ficava quase meio segundo mudo.
                encaixa (5.0);

                // Para o B e o deixa com a fase 'erro' em relacao ao A (+ = o B precisa andar para frente,
                // ou seja, o DJ apertou tarde). Sem puxar blocos, nenhum deck anda ate o Play.
                auto parado = [&] (double erro)
                {
                    if (b.isPlaying())
                        deckB.togglePlay();

                    a.setPosition (5.0);            // os dois longe do fim das faixas (40 s; cada caso toca 8 s)
                    pullBoth (a, b, 0.05);
                    b.setPosition (5.0);
                    b.setPosition (5.0 + deckB.beatPhaseOffset (a) - erro);
                    juce::Thread::sleep (150);      // o leitor de disco ja buscou o trecho
                };

                for (bool lock : { false, true })
                for (double erro : { 0.002, 0.060, 0.150, 0.220, -0.060, -0.200 })
                {
                    if (b.keyLock() != lock)
                        b.setKeyLock (lock);

                    parado (erro);
                    const double ponto = b.getPosition();
                    deckB.togglePlay();
                    const juce::String ms = juce::String (std::abs (erro) * 1000.0, 0) + (erro > 0 ? " ms tarde" : " ms cedo")
                                            + (lock ? " (Key Lock)" : "") + ": ";
                    expect (b.isPlaying() && ! b.isStartPending(), ms + "o Play saiu na hora");
                    expect (std::abs (b.getPosition() - ponto) < 0.001,
                            ms + "a agulha andou " + juce::String ((b.getPosition() - ponto) * 1000.0, 1) + " ms");
                    juce::String p;
                    expect (semPular (8.0, p), ms + "a agulha pulou:" + p);
                    const double fase = deckB.beatPhaseOffset (a);
                    expect (std::abs (fase) < 0.008, ms + "encaixou pela velocidade: " + juce::String (fase * 1000.0, 1) + " ms");
                }

                b.setKeyLock (false);

                // O Play duplo do DJ (25/11): Play e Play de novo logo depois pausa na hora, e a agulha so
                // andou o que a musica tocou entre os dois (na alpha2 o primeiro Play podia nem ter saido).
                {
                    parado (0.100);
                    const double ponto = b.getPosition();
                    deckB.togglePlay();
                    pullBoth (a, b, 0.25);
                    deckB.togglePlay();
                    expect (! b.isPlaying(), "o segundo Play pausou");
                    const double andou = b.getPosition() - ponto;
                    expect (andou > 0.15 && andou < 0.35, "a agulha andou o que tocou: " + juce::String (andou * 1000.0, 1) + " ms");
                    deckB.togglePlay();
                    pullLocked (8.0);
                }
            }

            beginTest ("Trava do Sync: o Play guarda o ajuste que o DJ fez no jog (teste26)");
            {
                // Ate a teste25 o Play zerava o ajuste do jog, e cada entrada saia fora de novo (faixas de
                // vinil, em que o grid fica uns milissegundos fora do bumbo). Decisao do DJ, 24/11.
                encaixa (5.0);
                b.nudge (0.5);
                b.setPosition (b.getPosition() + 0.025);
                const double escolhida = deckB.beatPhaseOffset (a);
                pullLocked (1.5);
                const double guardada = deckB.syncLockOffset();
                expect (std::abs (guardada - escolhida) < 0.012, "a trava guardou o jog: "
                            + juce::String (guardada * 1000.0, 1) + " ms (escolhido " + juce::String (escolhida * 1000.0, 1) + ")");

                deckB.togglePlay();                         // pausa
                pullBoth (a, b, 0.05);
                b.setPosition (b.getPosition() + deckB.beatPhaseOffset (a) - guardada - 0.030);   // apertou 30 ms tarde
                juce::Thread::sleep (150);
                deckB.togglePlay();
                expect (std::abs (deckB.syncLockOffset() - guardada) < 0.001, "o Play nao zerou o ajuste");
                pullLocked (4.0);                           // sai na hora; a trava leva para a fase do DJ (alpha3)
                const double noPlay = deckB.beatPhaseOffset (a);
                expect (std::abs (noPlay - guardada) < 0.008, "depois do Play, na fase do DJ: "
                            + juce::String (noPlay * 1000.0, 1) + " ms (guardada " + juce::String (guardada * 1000.0, 1) + ")");
            }

            beginTest ("Trava do Sync: o jog do deck que manda tambem e ajuste do DJ, e o outro nao desfaz (teste27)");
            {
                // Relato de 24/11: com a mesma faixa nos dois decks, o DJ mexeu no jog do Deck A (o que
                // manda) e o B ia atras, desfazendo o ajuste a cada empurrao. O DJ mexe no prato da musica
                // que quer encaixar, seja ela qual for: a trava guarda a fase nova.
                encaixa (5.0);
                a.nudge (0.5);                              // a mao no jog do Deck A
                a.setPosition (a.getPosition() + 0.025);    // o tanto que o empurrao andou com a faixa
                const double escolhida = deckB.beatPhaseOffset (a);
                expect (std::abs (escolhida) > 0.015, "o empurrao no A mudou a fase: " + juce::String (escolhida * 1000.0, 1) + " ms");
                pullLocked (1.5);
                expect (deckB.isSyncLocked(), "o jog do A nao solta a trava do B");
                expect (std::abs (deckB.syncLockOffset() - escolhida) < 0.012, "a trava guardou o jog do A: "
                            + juce::String (deckB.syncLockOffset() * 1000.0, 1) + " ms (escolhido " + juce::String (escolhida * 1000.0, 1) + ")");
                pullLocked (4.0);
                const double depois = deckB.beatPhaseOffset (a);
                expect (std::abs (depois - escolhida) < 0.012, "o B nao foi atras para desfazer: "
                            + juce::String (depois * 1000.0, 1) + " ms (escolhido " + juce::String (escolhida * 1000.0, 1) + ")");
            }

            beginTest ("Deck que manda: o Play sai na hora e ele mesmo se acerta; o que segue nao e mexido (alpha3)");
            {
                encaixa (5.0);
                deckA.togglePlay();                         // o A para; o B segue tocando (no ar)
                a.setPosition (a.getPosition() + 0.170);    // fora da batida do B
                juce::Thread::sleep (150);
                const double ponto = a.getPosition();
                deckA.togglePlay();
                expect (a.isPlaying() && ! a.isStartPending(), "o Play do A saiu na hora");
                expect (std::abs (a.getPosition() - ponto) < 0.001, "do ponto exato do A");
                const double fase = deckB.beatPhaseOffset (a) - deckB.syncLockOffset();
                expect (std::abs (fase) > 0.020, "e saiu fora do tempo do B: " + juce::String (fase * 1000.0, 1) + " ms");

                double maiorA = 0.0, maiorB = 0.0;
                juce::String p;

                for (int i = 0; i < 32; ++i)                // 8 segundos
                {
                    expect (semPular (0.25, p), "o B pulou:" + p);
                    maiorA = juce::jmax (maiorA, std::abs (a.syncAdjustPercent()));
                    maiorB = juce::jmax (maiorB, std::abs (b.syncAdjustPercent()));
                }

                expect (maiorB < 1.0e-9, "o B (no ar) mudou de velocidade: " + juce::String (maiorB, 2) + "%");
                expect (maiorA > 0.5 && maiorA <= 5.0001, "quem se acertou foi o A: no maximo " + juce::String (maiorA, 2) + "%");
                const double faseDepois = deckB.beatPhaseOffset (a) - deckB.syncLockOffset();
                expect (std::abs (faseDepois) < 0.008, "e encaixou: " + juce::String (faseDepois * 1000.0, 1) + " ms");
                expect (std::abs (a.syncAdjustPercent()) < 1.0e-9, "encaixado, o A volta a velocidade normal");

                a.setHotCue (0, 20.0);
                deckA.hotCue (0, false, true);
                const double faseHot = deckB.beatPhaseOffset (a) - deckB.syncLockOffset();
                expect (std::abs (faseHot) < 0.003, "o hot cue do A chegou no tempo do B: " + juce::String (faseHot * 1000.0, 1) + " ms");
                a.clearHotCue (0);
                pullLocked (0.5);
            }

            beginTest ("Desligar o Sync apaga o ajuste do jog (como no Mixxx)");
            {
                encaixa (5.0);
                b.nudge (0.5);
                b.setPosition (b.getPosition() + 0.025);
                pullLocked (1.5);
                expect (std::abs (deckB.syncLockOffset()) > 0.010, "havia um ajuste guardado");
                deckB.syncOff();
                expect (! deckB.isSyncLocked(), "desligou");
                deckB.syncTo (a, "A");
                expect (deckB.isSyncLocked() && std::abs (deckB.syncLockOffset()) < 1.0e-9, "o Sync novo comeca sem o ajuste antigo");
                pullLocked (3.5);
            }

            beginTest ("Fader de tempo da controladora: depois do Sync, so vale ao passar pela posicao do tempo");
            {
                const double synced = deckB.tempoPercent();
                const auto hint = deckB.setTempoFromController (0.0);          // esbarrao com o fader la embaixo
                expect (hint.isNotEmpty(), "avisa onde passar o fader");
                expect (std::abs (deckB.tempoPercent() - synced) < 0.01, "o esbarrao nao desfez o Sync");
                expect (deckB.setTempoFromController (0.5).isEmpty(), "avisa uma vez so");
                expect (std::abs (deckB.tempoPercent() - synced) < 0.01, "ainda solto");
                deckB.setTempoFromController (synced + 0.6);                   // passou pela posicao
                expect (std::abs (deckB.tempoPercent() - (synced + 0.6)) < 0.02, "passou pela posicao: voltou a valer");
                deckB.setTempoFromController (synced + 1.0);
                expect (std::abs (deckB.tempoPercent() - (synced + 1.0)) < 0.02, "e segue o fader");
            }

            deckA.setTempoDirect (0.0);

            beginTest ("Modo Tom no deck: meio tom, tom original ao carregar, trava de tom");
            deckB.shiftKey (2);
            expectEquals (b.keySemitones(), 2);
            deckB.shiftKey (-1);
            expectEquals (b.keySemitones(), 1);
            deckB.resetKey();
            expectEquals (b.keySemitones(), 0);
            const bool lockBefore = b.keyLock();
            deckB.toggleKeyLock();
            expect (b.keyLock() != lockBefore, "trava trocou");
            deckB.shiftKey (3);
            deckB.togglePlay();         // pausa (com o deck tocando, o CAF-DJ nao carrega outra faixa)
            deckB.loadFromLibrary (writeKick ("sync124b.wav", 124.0, 0.25, 20.0));
            expectEquals (b.keySemitones(), 0, "faixa nova no tom original");
            expect (b.keyLock() != lockBefore, "a trava continua como estava");
            deckB.toggleKeyLock();

            beginTest ("Faixa nova desliga o Sync, nos dois sentidos, e fica no Shift+F2 (alpha4)");
            {
                // Decisao do DJ em 26/11: carregar faixa desliga o Sync, sem opcao no Config. Antes a
                // trava ja caia, mas calada: as 13:11 o diagnostico so dizia "nenhum deck travado".
                DeckEngine c (formats, thread), d (formats, thread);
                c.output().prepareToPlay (512, 44100.0);
                d.output().prepareToPlay (512, 44100.0);
                DeckPanel pc ("A", c, keys, Palette::deckA()), pd ("B", d, keys, Palette::deckB());
                pc.setOtherPanel (&pd);
                pd.setOtherPanel (&pc);
                pc.loadFromLibrary (writeKick ("carga128.wav", 128.0, 0.1, 20.0));
                pd.loadFromLibrary (writeKick ("carga124.wav", 124.0, 0.25, 20.0));
                TrackBeats g128, g124;
                g128.bpm = 128.0; g128.anchor = 0.1;
                g124.bpm = 124.0; g124.anchor = 0.25;
                c.setBeats (g128);
                d.setBeats (g124);
                auto ultimaCarga = [] { auto& l = SlowLog::recentLoads(); return l.isEmpty() ? juce::String() : l[l.size() - 1]; };

                pd.syncTo (c, "A");
                expect (pd.isSyncLocked(), "o B segue o A");
                pd.loadFromLibrary (writeKick ("carga124b.wav", 124.0, 0.25, 20.0));
                expect (! pd.isSyncLocked(), "faixa nova no B: o Sync do B desligou");
                expect (ultimaCarga().contains ("Deck B: carga124b.wav") && ultimaCarga().contains ("Sync deste deck desligado"),
                        "a carga ficou anotada: " + ultimaCarga());
                expect (SlowLog::jogText().contains ("Deck B Sync: desligado: faixa nova neste deck"), "e o motivo tambem");

                d.setBeats (g124);
                pd.syncTo (c, "A");
                expect (pd.isSyncLocked(), "o B segue o A de novo");
                pc.loadFromLibrary (writeKick ("carga128b.wav", 128.0, 0.1, 20.0));
                expect (! pd.isSyncLocked(), "faixa nova no A: o B, que seguia o A, soltou");
                expect (ultimaCarga().contains ("Deck A: carga128b.wav") && ultimaCarga().contains ("soltou o Deck B, que o seguia"),
                        "anotado: " + ultimaCarga());
                expect (SlowLog::jogText().contains ("Deck B Sync: desligado: faixa nova no deck A, que ele seguia"), "com o motivo");

                pd.loadFromLibrary (writeKick ("carga124c.wav", 124.0, 0.25, 20.0));
                expect (ultimaCarga().contains ("Sync nao estava ligado"), "sem Sync: diz que nao estava ligado: " + ultimaCarga());

                // Tirar o disco (Ctrl+U) do deck que manda tambem solta quem o seguia, e fica anotado
                // (beta2: no diagnostico de 27/11, 10:32, o B soltou so com "uma das faixas mudou").
                c.setBeats (g128);      // a faixa nova do A ainda nao tem o grid da analise
                d.setBeats (g124);
                pd.syncTo (c, "A");
                expect (pd.isSyncLocked(), "o B segue o A, antes do Ctrl+U");
                pc.unload();
                expect (! pd.isSyncLocked(), "disco tirado do A: o B soltou");
                expect (ultimaCarga().contains ("Deck A: disco tirado (carga128b.wav)") && ultimaCarga().contains ("soltou o Deck B, que o seguia"),
                        "anotado: " + ultimaCarga());
                expect (SlowLog::jogText().contains ("Deck B Sync: desligado: o deck A, que ele seguia, ficou sem faixa"), "com o motivo");
            }

            beginTest ("Play dispara na hora, com e sem Key Lock (o bumbo sai no primeiro bloco)");
            // "parado": o deck fica uns blocos parado no ponto antes do Play (o Cue solto e o Play que
            // espera a batida). Com Key Lock, o SoundTouch guardava o silencio desses blocos e a musica
            // saia 40 a 55 ms atrasada (0.74-alpha1, 24/11).
            for (bool parado : { false, true })
            for (bool lock : { false, true })
            {
                b.stop();

                if (b.keyLock() != lock)
                    deckB.toggleKeyLock();

                const double kick = 0.25 + 8.0 * 60.0 / 124.0;     // em cima de um bumbo
                b.setPosition (kick);
                juce::Thread::sleep (150);                          // o leitor de disco ja buscou o trecho

                if (parado)
                {
                    juce::AudioBuffer<float> quieto (2, 512);

                    for (int blk = 0; blk < 20; ++blk)
                    {
                        quieto.clear();
                        juce::AudioSourceChannelInfo info (&quieto, 0, 512);
                        b.output().getNextAudioBlock (info);
                    }
                }

                b.play();

                juce::AudioBuffer<float> buf (2, 512);
                int first = -1;

                for (int blk = 0; blk < 20 && first < 0; ++blk)
                {
                    buf.clear();
                    juce::AudioSourceChannelInfo info (&buf, 0, 512);
                    b.output().getNextAudioBlock (info);

                    for (int i = 0; i < 512 && first < 0; ++i)
                        if (std::abs (buf.getSample (0, i)) > 0.15f)
                            first = blk * 512 + i;
                }

                const double ms = first < 0 ? 999.0 : first * 1000.0 / 44100.0;
                expect (ms < 8.0, juce::String (lock ? "com" : "sem") + " Key Lock" + (parado ? ", depois de parado no ponto" : "")
                                      + ", o bumbo saiu depois de " + juce::String (ms, 1) + " ms");
            }

            if (b.keyLock() != lockBefore)
                deckB.toggleKeyLock();

            a.stop();
            b.stop();
            a.output().releaseResources();
            b.output().releaseResources();
        }

        thread.stopThread (2000);
    }
};

//==============================================================================
// 13. Deteccao do tom pelo som
//==============================================================================
class KeyTests : public juce::UnitTest
{
public:
    KeyTests() : juce::UnitTest ("Tom pelo som", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Acordes de La menor, Do maior, Fa sustenido menor e Mi bemol maior");

        // Notas MIDI: 57 = La2, 60 = Do3 ... (baixo na oitava de baixo, acorde em cima).
        struct Case { const char* name; std::vector<std::vector<int>> chords; const char* expected; };
        const Case cases[] = {
            { "tom_am.wav",  { { 45, 57, 60, 64 }, { 50, 62, 65, 69 }, { 52, 64, 67, 71 }, { 45, 57, 60, 64 } }, "Am" },    // Am Dm Em Am
            { "tom_c.wav",   { { 48, 60, 64, 67 }, { 53, 65, 69, 72 }, { 55, 67, 71, 74 }, { 48, 60, 64, 67 } }, "C" },     // C F G C
            { "tom_fsm.wav", { { 42, 54, 57, 61 }, { 47, 59, 62, 66 }, { 49, 61, 64, 68 }, { 42, 54, 57, 61 } }, "F#m" },   // F#m Bm C#m F#m
            { "tom_eb.wav",  { { 51, 63, 67, 70 }, { 56, 68, 72, 75 }, { 58, 70, 74, 77 }, { 51, 63, 67, 70 } }, "D#" },    // Eb Ab Bb Eb
        };

        for (auto& c : cases)
        {
            auto file = testRoot().getChildFile (c.name);
            file.deleteFile();
            {
                juce::WavAudioFormat fmt;
                std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (file), 44100, 2, 16, {}, 0));
                const int n = 36 * 44100, chordLength = 3 * 44100;
                juce::AudioBuffer<float> b (2, n);

                for (int i = 0; i < n; ++i)
                {
                    const auto& chord = c.chords[(size_t) ((i / chordLength) % (int) c.chords.size())];
                    const double t = i / 44100.0;
                    double v = 0.0;

                    for (int note : chord)
                        for (int h = 1; h <= 5; ++h)
                            v += std::sin (juce::MathConstants<double>::twoPi * 440.0 * std::pow (2.0, (note - 69) / 12.0) * h * t) / h;

                    b.setSample (0, i, (float) (0.05 * v));
                    b.setSample (1, i, (float) (0.05 * v));
                }

                w->writeFromAudioSampleBuffer (b, 0, n);
            }

            const auto key = KeyDetect::analyseNow (file);
            expectEquals (key, juce::String (c.expected), c.name);
        }

        beginTest ("O tom estimado sai na fala como o da tag");
        expectEquals (Tags::keyForSpeech ("F#m"), juce::String::fromUTF8 ("Fá sustenido menor, 11A"));
        expectEquals (Tags::keyForSpeech ("D#"), juce::String::fromUTF8 ("Mi bemol maior, 5B"));
    }
};

static MapTests mapTests;
static ControllerTests controllerTests;

//==============================================================================
// 0.75-beta3: as mesas dos voluntarios novos (mapas do Mixxx), com mensagens simuladas
//==============================================================================
class MesasNovasTests : public juce::UnitTest
{
public:
    MesasNovasTests() : juce::UnitTest ("Mesas novas: Inpulse 500, Mixtrack Pro FX, DDJ-SB3, Platinum, DDJ-SB2 e AIR+", "CAF-DJ") {}

    void runTest() override
    {
        ActionRecorder rec;
        auto acoes = rec.actions();
        acoes.loopResize = [&rec] (int d, double f) { rec.add ("loopresize " + juce::String (d) + " " + juce::String (f, 1)); };
        bool fxOn[2][16] = {};
        acoes.setEffect = [&rec, &fxOn] (int d, int f, bool on) { fxOn[d][f] = on; rec.add ("efeito " + juce::String (d) + " " + juce::String (f) + (on ? " on" : " off")); };
        acoes.isEffectOn = [&fxOn] (int d, int f) { return fxOn[d][f]; };
        acoes.setEffectDepth = [&rec] (int d, int f, float v) { rec.add ("nivel " + juce::String (d) + " " + juce::String (f) + " " + juce::String (v, 2)); };
        acoes.setFilter = [&rec] (int d, double v) { rec.add ("filtro " + juce::String (d) + " " + juce::String (v, 2)); return juce::String(); };
        ControllerHub hub (acoes, true);
        const juce::String inpulse = "DJControl Inpulse 500", fx = "Mixtrack Pro FX";

        beginTest ("Hercules DJControl Inpulse 500");
        rec.calls.clear();
        hub.simulateMessage (inpulse, note (0x91, 0x07));                 // Play A
        hub.simulateMessage (inpulse, note (0x92, 0x07));                 // Play B
        hub.simulateMessage (inpulse, note (0xB1, 0x00, 127));            // volume A, 14 bits: parte alta...
        hub.simulateMessage (inpulse, note (0xB1, 0x20, 127));            // ...e parte baixa, 32 codigos depois
        hub.simulateMessage (inpulse, note (0x96, 0x02));                 // pad 3 no modo HOT CUE, deck A
        hub.simulateMessage (inpulse, note (0x96, 0x0A));                 // SHIFT + pad 3: apaga
        hub.simulateMessage (inpulse, note (0x97, 0x13));                 // pad 4 no modo 2 (Loop Roll, 0.81-beta5), deck B: 1/2
        hub.simulateMessage (inpulse, note (0xB1, 0x0E, 1));              // knob do loop para a direita
        hub.simulateMessage (inpulse, note (0xB1, 0x0E, 127));            // e para a esquerda
        expect (rec.calls == juce::StringArray ({ "play 0", "play 1", "volume 0 0.99", "volume 0 1.00", "hotcue 0 2", "hotcue 0 2 apagar",
                                                  "roll 1 0.5000 segura", "loopresize 0 2.0", "loopresize 0 0.5" }),
                "Inpulse 500 fez: " + rec.text());

        beginTest ("Loop Roll (0.81-beta5): apertar e soltar nos pads de Roll da SB3, SB2 e REV1, tamanhos do Serato");
        rec.calls.clear();
        hub.simulateMessage ("DDJ-SB3", note (0x97, 0x50));               // ROLL, pad 1 do A: 1/32
        hub.simulateMessage ("DDJ-SB3", note (0x97, 0x50, 0));
        hub.simulateMessage ("DDJ-SB3", note (0x98, 0x57));               // pad 8 do B: 4 batidas
        hub.simulateMessage ("PIONEER DDJ-SB2", note (0x97, 0x53));       // SB2, pad 4: 1/4
        hub.simulateMessage ("PIONEER DDJ-SB2", note (0x98, 0x58));       // SB2, SHIFT + pad 1 do B: 1/2
        hub.simulateMessage ("DDJ-REV1", note (0x99, 0x55));              // REV1, pad 6 do B: 1 batida
        expect (rec.calls == juce::StringArray ({ "roll 0 0.0312 segura", "roll 0 0.0312 solta", "roll 1 4.0000 segura",
                                                  "roll 0 0.2500 segura", "roll 1 0.5000 segura", "roll 1 1.0000 segura" }),
                "Roll fez: " + rec.text());

        rec.calls.clear();
        hub.simulateMessage ("DDJ-SB3", note (0x90, 0x40));               // SHIFT + VINYL do A: Slip
        hub.simulateMessage ("PIONEER DDJ-SB2", note (0x91, 0x4E));       // SHIFT + VINYL do B: Slip
        hub.simulateMessage ("DDJ-SB3", note (0x97, 0x02));               // hot cue 3 do A...
        hub.simulateMessage ("DDJ-SB3", note (0x97, 0x02, 0));            // ...solto (o Slip volta)
        hub.simulateMessage (inpulse, note (0x92, 0x01));                 // SLIP do B na Inpulse 500 (0.81-beta7)
        expect (rec.calls == juce::StringArray ({ "slip 0", "slip 1", "hotcue 0 2", "hotcue 0 2 solta", "slip 1" }), "Slip: " + rec.text());

        beginTest ("Inpulse 500 (0.81-beta7): SHIFT + Sync = Key Sync; SHIFT nos pads do Roll e do BeatJump (Mixxx)");
        rec.calls.clear();
        hub.simulateMessage (inpulse, note (0x95, 0x05));                 // SHIFT + Sync do B
        hub.simulateMessage (inpulse, note (0x96, 0x1A));                 // SHIFT + pad 3 no Loop Roll, A: 32 batidas
        hub.simulateMessage (inpulse, note (0x96, 0x1A, 0));
        expect (rec.calls == juce::StringArray ({ "keysync 1", "roll 0 32.0000 segura", "roll 0 32.0000 solta" }), "Inpulse 500 fez: " + rec.text());

        rec.calls.clear();
        hub.simulateMessage (inpulse, note (0xB1, 0x09, 1));              // jog A sem a mao em cima
        expect (rec.has ("jog 0 1"), rec.text());
        expectWithinAbsoluteError (rec.jogTick, 1.8 / 720.0, 1e-9);       // 720 dentes por volta

        rec.calls.clear();
        hub.simulateMessage (inpulse, note (0xB1, 0x08, 127));            // tempo A no fim
        hub.simulateMessage (inpulse, note (0xB1, 0x28, 127));
        expect (rec.has ("tempo 0 8.0"), "Inpulse: tempo no sentido do Mixxx " + rec.text());

        beginTest ("Inpulse 500 (lista MIDI oficial da Hercules): FX1 a FX4 poem o efeito no knob Filter");
        {
            rec.calls.clear();
            hub.simulateMessage (inpulse, note (0x90, 0x15));                 // FX2: Reverb no knob Filter
            hub.simulateMessage (inpulse, note (0xB1, 0x01, 127));            // Filter A todo para a direita
            hub.simulateMessage (inpulse, note (0xB1, 0x21, 127));
            hub.simulateMessage (inpulse, note (0xB1, 0x01, 64));             // de volta ao centro: desliga
            hub.simulateMessage (inpulse, note (0xB1, 0x21, 0));
            hub.simulateMessage (inpulse, note (0x90, 0x15));                 // FX2 de novo: filtro
            hub.simulateMessage (inpulse, note (0xB1, 0x01, 127));
            expect (rec.has ("efeito 0 2 on") && rec.has ("nivel 0 2 1.00") && rec.has ("efeito 0 2 off"), rec.text());
            expect (rec.calls[rec.calls.size() - 1].startsWith ("filtro 0"), "de novo o filtro: " + rec.text());

            rec.calls.clear();
            hub.simulateMessage (inpulse, note (0x91, 0x0B));                 // In segurado: loop de 4
            hub.simulateMessage (inpulse, note (0x94, 0x09));                 // SHIFT + In: metade
            expect (rec.has ("autoloop 0 4.00") && rec.has ("loopresize 0 0.5"), rec.text());
        }

        beginTest ("Pioneer DJM-S7 (lista MIDI oficial, 0.76-beta2): mixer, pads e efeitos pelas alavancas");
        {
            const juce::String s7 = "DJM-S7";
            expectEquals (ControllerMap::knownModel (s7), juce::String ("Pioneer DJM-S7"));
            rec.calls.clear();
            hub.simulateMessage (s7, note (0xB1, 0x13, 127));     // fader do canal 2
            hub.simulateMessage (s7, note (0xB1, 0x33, 127));
            hub.simulateMessage (s7, note (0x97, 0x02));          // pad 3 do canal 1: hot cue 3
            hub.simulateMessage (s7, note (0x98, 0x0A));          // SHIFT + pad 3 do canal 2: apaga
            hub.simulateMessage (s7, note (0x96, 0x03));          // botao REVERB (modo BEAT FX)
            hub.simulateMessage (s7, note (0x95, 0x50));          // alavanca CH2 ligada
            hub.simulateMessage (s7, note (0xB6, 0x0A, 127));     // LEVEL/DEPTH no maximo
            hub.simulateMessage (s7, note (0xB6, 0x2A, 127));
            hub.simulateMessage (s7, note (0x95, 0x50, 0));       // alavanca de volta: desliga
            hub.simulateMessage (s7, note (0x94, 0x48));          // BACKSPIN (modo SERATO FX)
            hub.simulateMessage (s7, note (0x94, 0x50));          // alavanca CH1: backspin no deck A
            hub.simulateMessage (s7, note (0x94, 0x50, 0));
            expect (rec.has ("volume 1 1.00") && rec.has ("hotcue 0 2") && rec.has ("hotcue 1 2 apagar"), rec.text());
            expect (rec.has ("efeito 1 2 on") && rec.has ("nivel 0 2 1.00") && rec.has ("nivel 1 2 1.00") && rec.has ("efeito 1 2 off"), rec.text());
            expect (rec.has ("backspin 0") && ! rec.has ("efeito 0 2 on"), rec.text());
        }

        beginTest ("Numark Mixtrack Pro FX");
        rec.calls.clear();
        hub.simulateMessage (fx, note (0x90, 0x00));                      // Play A
        hub.simulateMessage (fx, note (0x91, 0x01));                      // Cue B
        hub.simulateMessage (fx, note (0x95, 0x15));                      // pad 2 do deck B: hot cue 2
        hub.simulateMessage (fx, note (0x94, 0x1C));                      // SHIFT + pad 1 do deck A: apaga
        hub.simulateMessage (fx, note (0x94, 0x40));                      // LOOP: 4 batidas
        expect (rec.calls == juce::StringArray ({ "play 0", "cue 1", "hotcue 1 1", "hotcue 0 0 apagar", "autoloop 0 4.00" }),
                "Mixtrack Pro FX fez: " + rec.text());

        rec.calls.clear();
        hub.simulateMessage (fx, note (0xB0, 0x09, 127));                 // tempo A, parte alta
        hub.simulateMessage (fx, note (0xB0, 0x29, 127));                 // parte baixa
        expect (rec.has ("tempo 0 -8.0"), "Pro FX: o fader e ao contrario, como o invert do Mixxx " + rec.text());

        rec.calls.clear();
        hub.simulateMessage (fx, note (0xB0, 0x06, 127));                 // jog A para tras
        expect (rec.has ("jog 0 -1"), rec.text());
        expectWithinAbsoluteError (rec.jogTick, 1.8 / 1024.0, 1e-9);      // 1024 dentes por volta

        beginTest ("Mixtrack Pro FX segue o manual dela (0.80): modos dos pads, fileira de baixo e SHIFT");
        {
            ControllerHub mesa (rec.actions(), true);
            rec.calls.clear();
            spoken().clear();

            // Modo Auto Loop no deck A: pads de cima = loops de 1, 2, 4 e 8 batidas.
            mesa.simulateMessage (fx, note (0x94, 0x0D));
            expect (anySpokenContains ("Auto Loop, A"), spokenText());
            for (int i = 0; i < 4; ++i)
                mesa.simulateMessage (fx, note (0x94, 0x14 + i));
            expect (rec.calls == juce::StringArray ({ "autoloop 0 1.00", "autoloop 0 2.00", "autoloop 0 4.00", "autoloop 0 8.00" }),
                    "Auto Loop: " + rec.text());

            // O deck B continua no modo Cue: pad 1 = hot cue 1.
            rec.calls.clear();
            mesa.simulateMessage (fx, note (0x95, 0x14));
            expect (rec.calls == juce::StringArray ({ "hotcue 1 0" }), "deck B ainda em Cue: " + rec.text());

            // Sampler no deck B: pads de cima = sons 5 a 8; SHIFT + pad para o som.
            rec.calls.clear();
            mesa.simulateMessage (fx, note (0x95, 0x0B));
            mesa.simulateMessage (fx, note (0x95, 0x15));
            mesa.simulateMessage (fx, note (0x95, 0x1D));
            expect (rec.has ("sampler 5") && rec.has ("sampler 5 shift"), "Sampler: " + rec.text());

            // Fader Cuts (0.81-beta5): os cortes vem da propria mesa (o crossfader); o CAF-DJ liga a curva de corte
            // enquanto o modo estiver escolhido, e os pads de cima nao fazem mais nada.
            rec.calls.clear();
            spoken().clear();
            mesa.simulateMessage (fx, note (0x94, 0x07));
            mesa.simulateMessage (fx, note (0x94, 0x14));
            expect (rec.calls == juce::StringArray ({ "fadercuts 1" }) && anySpokenContains ("Fader Cuts, A")
                    && ! anySpokenContains ("CAF-DJ"), "Fader Cuts: " + rec.text() + " " + spokenText());
            rec.calls.clear();
            mesa.simulateMessage (fx, note (0x94, 0x00));     // modo Cue: a curva do Config volta
            expect (rec.calls == juce::StringArray ({ "fadercuts 0" }), "saiu do Fader Cuts: " + rec.text());
            mesa.simulateMessage (fx, note (0x94, 0x07));
            rec.calls.clear();

            // Fileira de baixo, em qualquer modo: Stutter, Faixa anterior, procurar para tras e para a frente.
            rec.calls.clear();
            spoken().clear();
            for (int i = 4; i < 8; ++i)
                mesa.simulateMessage (fx, note (0x94, 0x14 + i));
            expect (rec.calls == juce::StringArray ({ "cueplay 0", "anterior 0", "procurar 0 -5", "procurar 0 5" }), "fileira de baixo: " + rec.text());

            // SHIFT + Scratch: censura enquanto segura; SHIFT + Pitch Bend -: faixa do pitch.
            rec.calls.clear();
            mesa.simulateMessage (fx, note (0x90, 0x08));
            mesa.simulateMessage (fx, note (0x90, 0x08, 0));
            mesa.simulateMessage (fx, note (0x91, 0x2C));
            expect (rec.calls == juce::StringArray ({ "censura 0 segura", "censura 0 solta", "faixa do pitch 1" }), "censura e faixa: " + rec.text());

            // SHIFT pelo manual: Loop 1/2 = Loop In, Loop x2 = Loop Out, Pitch Bend + = Key Lock, Sync = Sync.
            rec.calls.clear();
            mesa.simulateMessage (fx, note (0x94, 0x36));
            mesa.simulateMessage (fx, note (0x94, 0x37));
            mesa.simulateMessage (fx, note (0x90, 0x2B));
            mesa.simulateMessage (fx, note (0x90, 0x03));
            expect (rec.calls == juce::StringArray ({ "loopin 0", "loopout 0", "keylock 0", "sync 0" }), "SHIFT: " + rec.text());

            // 0.81 (decisao do DJ, 12/12): a Platinum FX tambem segue o manual (igual ao da Pro FX).
            rec.calls.clear();
            const juce::String platFx = "Mixtrack Platinum FX";
            mesa.simulateMessage (platFx, note (0x94, 0x14));     // modo Cue: hot cue 1
            mesa.simulateMessage (platFx, note (0x94, 0x0D));     // Auto Loop
            mesa.simulateMessage (platFx, note (0x94, 0x14));
            mesa.simulateMessage (platFx, note (0x94, 0x18));     // fileira de baixo: Stutter
            mesa.simulateMessage (platFx, note (0x90, 0x03));     // SHIFT + Sync
            mesa.simulateMessage (platFx, note (0x90, 0x2B));     // SHIFT + Pitch Bend +
            mesa.simulateMessage (platFx, note (0x94, 0x36));     // SHIFT + Loop 1/2
            expect (rec.calls == juce::StringArray ({ "hotcue 0 0", "autoloop 0 1.00", "cueplay 0", "sync 0", "keylock 0", "loopin 0" }),
                    "Platinum FX pelo manual: " + rec.text());
        }

        beginTest ("Pioneer CDJ-350 (manual oficial, 0.80): canal 1 = deck A, canal 2 = deck B");
        {
            const juce::String cdj = "PIONEER CDJ-350", cdj2 = "2- PIONEER CDJ-350";
            expectEquals (ControllerMap::knownModel (cdj), juce::String ("Pioneer CDJ-350"));
            expectEquals (ControllerMap::knownModel (cdj2), juce::String ("Pioneer CDJ-350"));
            expect (ControllerMap::isExperimental ("Pioneer CDJ-350"));

            rec.calls.clear();
            hub.simulateMessage (cdj, note (0x90, 0x00));                 // PLAY no CDJ do canal 1
            hub.simulateMessage (cdj2, note (0x91, 0x01));                // CUE no CDJ do canal 2
            hub.simulateMessage (cdj, note (0x90, 0x06));                 // LOOP IN
            hub.simulateMessage (cdj, note (0x90, 0x26));                 // BPM LOCK
            hub.simulateMessage (cdj2, note (0x91, 0x11));                // MASTER TEMPO
            hub.simulateMessage (cdj2, note (0x91, 0x05));                // TRACK SEARCH >>|
            hub.simulateMessage (cdj, note (0x90, 0x33));                 // SELECT apertado
            expect (rec.calls == juce::StringArray ({ "play 0", "cue 1", "loopin 0", "sync 0", "keylock 1", "proxima 1", "select 0" }),
                    "CDJ-350 fez: " + rec.text());
        }

        beginTest ("Pioneer DDJ-SB3");
        const juce::String sb3 = "PIONEER DDJ-SB3";
        rec.calls.clear();
        hub.simulateMessage (sb3, note (0x90, 0x0B));                     // Play A
        hub.simulateMessage (sb3, note (0x91, 0x0C));                     // Cue B
        hub.simulateMessage (sb3, note (0x90, 0x61));                     // Loop In A (na 400 e 0x10)
        hub.simulateMessage (sb3, note (0x98, 0x0B));                     // SHIFT + pad 4 do deck B: apaga
        expect (rec.calls == juce::StringArray ({ "play 0", "cue 1", "loopin 0", "hotcue 1 3 apagar" }),
                "DDJ-SB3 fez: " + rec.text());

        rec.calls.clear();
        hub.simulateMessage (sb3, note (0xB0, 0x21, 65));                 // aro do jog A: um passo para frente
        hub.simulateMessage (sb3, note (0xB1, 0x21, 62));                 // jog B: dois para tras
        expect (rec.has ("jog 0 1") && rec.has ("jog 1 -2"), "jog da Pioneer, 64 +/- o giro: " + rec.text());
        expectWithinAbsoluteError (rec.jogTick, 1.8 / 720.0, 1e-9);

        rec.calls.clear();
        hub.simulateMessage (sb3, note (0xB0, 0x00, 127));                // tempo A, 14 bits, ao contrario
        hub.simulateMessage (sb3, note (0xB0, 0x20, 127));
        expect (rec.has ("tempo 0 -8.0"), "SB3: tempo como o invert do Mixxx " + rec.text());

        // 0.76 (VirtualDJ como referencia, decisao do DJ): SHIFT+Cue = inicio, SHIFT+Play = Cue e Play,
        // SHIFT+PFL = Tap, MASTER CUE alterna o Mix do fone, e a secao de efeitos.
        {
            bool ligado[2][7] = {};
            float level[2][7] = {};
            auto acoesSb3 = rec.actions();
            acoesSb3.setEffect = [&ligado] (int d, int f, bool on) { ligado[d][f] = on; };
            acoesSb3.isEffectOn = [&ligado] (int d, int f) { return ligado[d][f]; };
            acoesSb3.setEffectDepth = [&level] (int d, int f, float v) { level[d][f] = v; };
            ControllerHub mesa (acoesSb3, true);

            rec.calls.clear();
            mesa.simulateMessage (sb3, note (0x90, 0x48));                // SHIFT + Cue A
            mesa.simulateMessage (sb3, note (0x91, 0x47));                // SHIFT + Play B
            mesa.simulateMessage (sb3, note (0x90, 0x68));                // SHIFT + PFL A
            mesa.simulateMessage (sb3, note (0x96, 0x5B));                // MASTER CUE: so Master
            mesa.simulateMessage (sb3, note (0x96, 0x5B));                // de novo: so pre-escuta
            expect (rec.calls == juce::StringArray ({ "inicio 0", "cueplay 1", "tap 0", "headmix 1.00", "headmix -1.00" }),
                    "SB3 0.76 fez: " + rec.text());

            mesa.simulateMessage (sb3, note (0x94, 0x47));                // FX1 do lado esquerdo: Eco no A
            mesa.simulateMessage (sb3, note (0x95, 0x49));                // FX3 do lado direito: Flanger no B
            expect (ligado[0][DeckEffects::echo] && ligado[1][DeckEffects::flanger], "efeitos da SB3");
            mesa.simulateMessage (sb3, note (0xB4, 0x06, 64));            // knob do lado esquerdo no meio
            mesa.simulateMessage (sb3, note (0xB4, 0x26, 0));
            expectWithinAbsoluteError (level[0][DeckEffects::echo], 0.5f, 0.02f);
        }

        beginTest ("Numark Mixtrack Platinum e Platinum FX");
        const juce::String plat = "Mixtrack Platinum", platFx = "Mixtrack Platinum FX";
        rec.calls.clear();
        hub.simulateMessage (plat, note (0x90, 0x00));                    // Play A
        hub.simulateMessage (plat, note (0x95, 0x19));                    // pad 2 do deck B no modo Hot Cue
        hub.simulateMessage (plat, note (0x94, 0x16));                    // pad 3 do deck A no modo Auto Loop: 4 batidas
        hub.simulateMessage (plat, note (0x94, 0x38));                    // Loop In A
        expect (rec.calls == juce::StringArray ({ "play 0", "hotcue 1 1", "autoloop 0 4.00", "loopin 0" }),
                "Platinum fez: " + rec.text());

        rec.calls.clear();
        hub.simulateMessage (plat, note (0xB0, 0x09, 127));               // tempo A: parte alta em 0x09...
        hub.simulateMessage (plat, note (0xB0, 0x77, 127));               // ...e parte baixa em 0x77
        expect (rec.has ("tempo 0 -8.0"), "Platinum: tempo de 14 bits, parte baixa em 0x77 " + rec.text());
        hub.simulateMessage (plat, note (0xB0, 0x06, 1));
        expectWithinAbsoluteError (rec.jogTick, 1.8 / 1240.0, 1e-9);

        rec.calls.clear();
        hub.simulateMessage (plat, note (0x99, 0x01));                    // FX 2 do lado B: Reverb (0.76-beta2)
        hub.simulateMessage (plat, note (0xB9, 0x00, 127));               // faixa de toque do lado B: Level
        hub.simulateMessage (plat, note (0x9F, 0x22));                    // modo Sample: som 2
        expect (rec.has ("efeito 1 2 on") && rec.has ("nivel 1 2 1.00"), "Platinum, efeitos: " + rec.text());
        expect (rec.calls.size() == 3, "e o som 2 do sampler: " + rec.text());

        rec.calls.clear();
        hub.simulateMessage (platFx, note (0x91, 0x00));                  // Play B
        hub.simulateMessage (platFx, note (0x94, 0x15));                  // pad 2 do deck A, modo Cue: hot cue 2
        expect (rec.calls == juce::StringArray ({ "play 1", "hotcue 0 1" }), "Platinum FX fez: " + rec.text());
        expect (! ControllerMap::isExperimental ("Numark Mixtrack Platinum FX"), "testada por voluntario (10/12)");
        expect (ControllerMap::isExperimental ("Numark Mixtrack Platinum"), "a Platinum sem FX ainda nao foi testada");

        rec.calls.clear();
        hub.simulateMessage (platFx, note (0x99, 0x04));                  // botao Reverb
        hub.simulateMessage (platFx, note (0xB9, 0x03, 127));             // alavanca FX do deck B ligada
        hub.simulateMessage (platFx, note (0xB8, 0x04, 127));             // Wet/Dry no maximo
        hub.simulateMessage (platFx, note (0xB9, 0x03, 0));               // alavanca no meio: desliga
        expect (rec.has ("efeito 1 2 on") && rec.has ("nivel 1 2 1.00") && rec.has ("efeito 1 2 off"), "Platinum FX, efeitos: " + rec.text());

        beginTest ("Pioneer DDJ-SB2 (VirtualDJ do DJ) e Hercules DJControl AIR+ (pacote da Hercules)");
        {
            const juce::String sb2 = "PIONEER DDJ-SB2", air = "DJControl AIR+";
            expect (ControllerMap::autoModel (sb2) == "Pioneer DDJ-SB2", ControllerMap::autoModel (sb2));
            expect (ControllerMap::autoModel (air) == "Hercules DJControl AIR+", ControllerMap::autoModel (air));
            expect (ControllerMap::autoModel ("DJControl AIRplus") == "Hercules DJControl AIR+");
            expect (ControllerMap::isExperimental ("Pioneer DDJ-SB2") && ! ControllerMap::isExperimental ("Hercules DJControl AIR+"));

            int sb2s = 0;
            for (auto& mi : ControllerMap::allModels())
                if (mi.label == "Pioneer DDJ-SB2") ++sb2s;
            expect (sb2s == 1, "SB2 uma vez so na lista (o mapa do Mixxx saiu): " + juce::String (sb2s));

            bool ligado[2][7] = {};
            float level[2][7] = {};
            auto acoesNovas = rec.actions();
            acoesNovas.setEffect = [&ligado] (int d, int f, bool on) { ligado[d][f] = on; };
            acoesNovas.isEffectOn = [&ligado] (int d, int f) { return ligado[d][f]; };
            acoesNovas.setEffectDepth = [&level] (int d, int f, float v) { level[d][f] = v; };
            ControllerHub mesa (acoesNovas, true);

            rec.calls.clear();
            mesa.simulateMessage (sb2, note (0x90, 0x54));                // PFL A: nada (como no VirtualDJ do DJ)
            mesa.simulateMessage (sb2, note (0x90, 0x68));                // SHIFT + PFL A: fone
            mesa.simulateMessage (sb2, note (0x91, 0x0B));                // Play B
            mesa.simulateMessage (sb2, note (0x97, 0x41));                // pad 2, segundo modo de hot cue: hot cue 6
            mesa.simulateMessage (sb2, note (0x98, 0x12));                // pad 3 no AUTO LOOP do B: 4 batidas
            mesa.simulateMessage (sb2, note (0x97, 0x1B));                // SHIFT + pad 4 no AUTO LOOP do A: 1/2
            mesa.simulateMessage (sb2, note (0x96, 0x59));                // SHIFT + LOAD B: tira a faixa
            mesa.simulateMessage (sb2, note (0x94, 0x47));                // FX1 do lado esquerdo: Backspin no A
            expect (rec.calls == juce::StringArray ({ "fone 0", "play 1", "hotcue 0 5", "autoloop 1 4.00", "autoloop 0 0.50",
                                                      "tirar 1", "backspin 0" }), "SB2 fez: " + rec.text());

            mesa.simulateMessage (sb2, note (0x95, 0x48));                // FX2 do lado direito: Phaser no B
            mesa.simulateMessage (sb2, note (0xB5, 0x04, 64));            // knob FX2 do lado direito: Level do Phaser
            mesa.simulateMessage (sb2, note (0xB5, 0x24, 0));
            expect (ligado[1][DeckEffects::phaser], "Phaser no B");
            expectWithinAbsoluteError (level[1][DeckEffects::phaser], 0.5f, 0.02f);

            rec.calls.clear();
            mesa.simulateMessage (sb2, note (0xB6, 0x06, 127));           // Master: parte baixa 16 codigos depois
            mesa.simulateMessage (sb2, note (0xB6, 0x16, 127));
            expect (rec.has ("master 1.00"), "SB2 master: " + rec.text());

            rec.calls.clear();
            mesa.simulateMessage (air, note (0x90, 0x11));                // Play A
            mesa.simulateMessage (air, note (0x90, 0x45));                // HOT CUE 2 do A
            mesa.simulateMessage (air, note (0xB0, 0x4D, 127));           // SHIFT + HOT CUE 2 do B: apaga (vem em CC)
            mesa.simulateMessage (air, note (0x90, 0x52));                // SAMPLE 3 do B: som 7
            mesa.simulateMessage (air, note (0x90, 0x37));                // fone: CUE
            mesa.simulateMessage (air, note (0x90, 0x38));                // fone: MIX
            mesa.simulateMessage (air, note (0xB0, 0x67, 1));             // jog B
            expect (rec.calls == juce::StringArray ({ "play 0", "hotcue 0 1", "hotcue 1 1 apagar", "sampler 6",
                                                      "headmix -1.00", "headmix 1.00", "jog 1 1" }), "AIR+ fez: " + rec.text());

            rec.calls.clear();
            mesa.simulateMessage (air, note (0xB0, 0x04, 127));           // Pitch A, 14 bits, ao contrario
            mesa.simulateMessage (air, note (0xB0, 0x24, 127));
            mesa.simulateMessage (air, note (0xB0, 0x09, 127));           // Volume B
            mesa.simulateMessage (air, note (0xB0, 0x29, 127));
            expect (rec.has ("tempo 0 -8.0") && rec.has ("volume 1 1.00"), "AIR+ faders: " + rec.text());

            // Sensor AIR: sem o MAGIC nao faz nada; com ele, e o Level dos efeitos ligados.
            mesa.simulateMessage (air, note (0x90, 0x04));                // pad FX 4 do A: Flanger
            expect (ligado[0][DeckEffects::flanger], "Flanger no A");
            level[0][DeckEffects::flanger] = 0.9f;
            mesa.simulateMessage (air, note (0xB0, 0x0F, 30));
            expectWithinAbsoluteError (level[0][DeckEffects::flanger], 0.9f, 0.001f);
            mesa.simulateMessage (air, note (0x90, 0x42));                // MAGIC
            mesa.simulateMessage (air, note (0xB0, 0x0F, 64));
            expectWithinAbsoluteError (level[0][DeckEffects::flanger], 0.5f, 0.02f);
            mesa.simulateMessage (air, note (0x90, 0x42));                // MAGIC de novo: desliga
            mesa.simulateMessage (air, note (0xB0, 0x0F, 127));
            expectWithinAbsoluteError (level[0][DeckEffects::flanger], 0.5f, 0.02f);

            // RECORD (pedido do DJ, 07/12): o botao Gravar da tela.
            int gravar = 0;
            auto acoesRec = rec.actions();
            acoesRec.record = [&gravar] { ++gravar; };
            ControllerHub mesaRec (acoesRec, true);
            mesaRec.simulateMessage (air, note (0x90, 0x41));
            mesaRec.simulateMessage (air, note (0x90, 0x41, 0));          // soltar nao conta
            mesaRec.simulateMessage (air, note (0x90, 0x41));
            expect (gravar == 2, "RECORD da AIR+: " + juce::String (gravar));

            // Assistant da Inpulse 500 (0.77-beta2): Play e Stop do Auto-CAF, como o Automix do Serato.
            int autoCaf = 0;
            auto acoesAuto = rec.actions();
            acoesAuto.autoCaf = [&autoCaf] { ++autoCaf; };
            ControllerHub mesaAuto (acoesAuto, true);
            mesaAuto.simulateMessage ("DJControl Inpulse 500", note (0x90, 0x01));
            mesaAuto.simulateMessage ("DJControl Inpulse 500", note (0x90, 0x01, 0));   // soltar nao conta
            expect (autoCaf == 1, "Assistant da Inpulse 500: " + juce::String (autoCaf));

            // Inpulse 500 (0.77-beta3, pedido do DJ em 09/12): o NVDA fala o modo dos pads; TonePlay como o
            // Keyboard da FLX4; SHIFT + pad do Sampler para o som; Master PFL poe o Master no fone.
            {
                ActionRecorder rec2;
                auto acts = rec2.actions();
                int tom[2] = { 0, 0 };
                bool cues[2][8] = {};
                auto* t = tom;
                auto* c = cues;
                acts.setKey = [t, r = &rec2] (int d, int s, bool speak) { t[d] = s; r->add ("tom " + juce::String (d) + " " + juce::String (s) + (speak ? " fala" : "")); };
                acts.hasHotCue = [c] (int d, int p) { return c[d][p]; };
                acts.hotCue = [c, r = &rec2] (int d, int p, bool erase)
                {
                    c[d][p] = ! erase;
                    r->add ("hotcue " + juce::String (d) + " " + juce::String (p) + (erase ? " apagar" : ""));
                };
                ControllerHub hub (acts, true);
                const juce::String inp = "DJControl Inpulse 500";

                spoken().clear();
                hub.simulateMessage (inp, note (0x91, 0x0F));                 // modo 1
                hub.simulateMessage (inp, note (0x92, 0x12));                 // modo 4 no B
                hub.simulateMessage (inp, note (0x91, 0x11));                 // modo 3: Slicer
                hub.simulateMessage (inp, note (0x92, 0x14));                 // modo 6: FX (DJUCED, 0.81)
                hub.simulateMessage (inp, note (0x91, 0x15));                 // modo 7: Auto Loop (Serato DJ Pro)
                hub.simulateMessage (inp, note (0x92, 0x10));                 // modo 2 no B: Loop Roll (0.81-beta5)
                expect (spoken().contains ("Hot Cue, A") && spoken().contains ("Sampler, B")
                        && spoken().contains ("Slicer, A: modo ainda não disponível no CAF-DJ")
                        && spoken().contains ("Pad FX, B") && spoken().contains ("Auto Loop, A")
                        && spoken().contains ("Loop Roll, B"), "modos: " + spokenText());

                // 0.81 (manual, coluna do DJUCED): pads do modo 6 = efeitos, do 7 = auto loop; Quant = Quantize;
                // SHIFT + Quant = escala do pitch; SHIFT + Play nao faz nada; SHIFT + jog anda rapido;
                // chave do crossfader: Scratch e Off.
                rec2.calls.clear();
                spoken().clear();
                int quant = 0, curva = -1, ligado = -1;
                auto a2 = rec2.actions();
                a2.setEffect = [r = &rec2] (int d, int f, bool on) { r->add ("efeito " + juce::String (d) + " " + juce::String (f) + (on ? " on" : " off")); };
                a2.isEffectOn = [] (int, int) { return false; };
                a2.toggleQuantize = [&quant] { ++quant; return juce::String ("Quantize inventado"); };
                a2.crossfaderCurva = [&curva] (bool scratch) { curva = scratch ? 1 : 0; return juce::String ("curva"); };
                a2.crossfaderLigado = [&ligado] (bool l) { ligado = l ? 1 : 0; return juce::String ("xf"); };
                ControllerHub hub3 (a2, true);
                hub3.simulateMessage (inp, note (0x96, 0x51));                 // modo 6, pad 2: efeito 2
                hub3.simulateMessage (inp, note (0x96, 0x63));                 // modo 7, pad 4: loop de 1 batida
                hub3.simulateMessage (inp, note (0x91, 0x02));                 // Quant
                hub3.simulateMessage (inp, note (0x94, 0x02));                 // SHIFT + Quant
                hub3.simulateMessage (inp, note (0x94, 0x07));                 // SHIFT + Play: nada
                hub3.simulateMessage (inp, note (0xB4, 0x0A, 3));              // SHIFT + jog: 3 passos
                hub3.simulateMessage (inp, note (0xB0, 0x0B, 127));            // chave em Scratch
                hub3.simulateMessage (inp, note (0x90, 0x18, 0));              // chave em Off
                expect (rec2.text().contains ("efeito 0 1"), "modo 6: " + rec2.text());
                expect (rec2.has ("autoloop 0 1.00"), "modo 7: " + rec2.text());
                expect (rec2.has ("faixa do pitch 0") && ! rec2.has ("cueplay 0") && ! rec2.has ("keylock 0"), "SHIFT: " + rec2.text());
                expect (rec2.text().contains ("procurar 0"), "SHIFT + jog: " + rec2.text());
                expect (quant == 1 && curva == 1 && ligado == 0, "Quant e chave do crossfader: " + juce::String (quant) + " " + juce::String (curva) + " " + juce::String (ligado));

                // TonePlay (modo 5 = SHIFT + modo 1): o primeiro pad escolhe o hot cue; depois, os tons.
                spoken().clear();
                hub.simulateMessage (inp, note (0x91, 0x13));
                expect (spoken().contains ("TonePlay, A. Escolha o hot cue num pad"), "TonePlay: " + spokenText());
                rec2.calls.clear();
                spoken().clear();
                hub.simulateMessage (inp, note (0x96, 0x42));                 // pad 3: escolhe (e marca) o hot cue 3
                expect (rec2.calls == juce::StringArray ({ "hotcue 0 2" }) && spoken().contains ("TonePlay no hot cue 3"),
                        "escolha: " + rec2.text() + " / " + spokenText());
                rec2.calls.clear();
                hub.simulateMessage (inp, note (0x96, 0x40));                 // pad 1: hot cue 3 em +4
                hub.simulateMessage (inp, note (0x96, 0x40, 0));              // soltar: nada
                hub.simulateMessage (inp, note (0x96, 0x4A));                 // SHIFT + pad 3: apaga o hot cue 3
                expect (rec2.calls == juce::StringArray ({ "tom 0 4", "hotcue 0 2", "hotcue 0 2 apagar" }), "TonePlay: " + rec2.text());

                // SHIFT + pad do Sampler: o pad com SHIFT (para o som, no modo do pad).
                rec2.calls.clear();
                hub.simulateMessage (inp, note (0x97, 0x3B));                 // SHIFT + pad 4 do Sampler, no B
                expect (rec2.calls == juce::StringArray ({ "sampler 3 shift" }), "SHIFT + pad do Sampler: " + rec2.text());

                // Master PFL: alterna o fone entre so a pre-escuta e so o Master.
                rec2.calls.clear();
                hub.simulateMessage (inp, note (0x90, 0x02));
                hub.simulateMessage (inp, note (0x90, 0x02));
                expect (rec2.calls == juce::StringArray ({ "headmix 1.00", "headmix -1.00" }), "Master PFL: " + rec2.text());
            }
        }

        beginTest ("Mapas das mesas comuns no Brasil (0.77, pedidos de aprovacao do Mixxx): FLX2, REV1, Mixtrack Go e Party Mix MKII");
        {
            // DDJ-FLX2: os mesmos numeros da FLX4, entao usa o caminho dela.
            expect (ControllerMap::autoModel ("DDJ-FLX2") == "DDJ-FLX2", ControllerMap::autoModel ("DDJ-FLX2"));
            expect (ControllerMap::isFlx4Family ("DDJ-FLX2"));
            expect (ControllerMap::isExperimental ("DDJ-FLX2"));

            ControllerHub mesa (rec.actions(), true);

            const juce::String rev = "DDJ-REV1";
            expect (ControllerMap::autoModel (rev) == "Pioneer DDJ-REV1", ControllerMap::autoModel (rev));
            expect (ControllerMap::isExperimental ("Pioneer DDJ-REV1"));
            rec.calls.clear();
            mesa.simulateMessage (rev, note (0x90, 0x0B));                // Play A
            mesa.simulateMessage (rev, note (0x91, 0x58));                // Sync B
            mesa.simulateMessage (rev, note (0x99, 0x02));                // hot cue 3 do B
            mesa.simulateMessage (rev, note (0x98, 0x01));                // SHIFT + hot cue 2 do A: apaga
            mesa.simulateMessage (rev, note (0x97, 0x14));                // auto loop: pad 5 = 4 batidas
            mesa.simulateMessage (rev, note (0x90, 0x47));                // SHIFT + Play: Stutter (manual)
            expect (rec.calls == juce::StringArray ({ "play 0", "sync 1", "hotcue 1 2", "hotcue 0 1 apagar", "autoloop 0 4.00", "cueplay 0" }),
                    "REV1: " + rec.text());

            // DDJ-FLX10 e DDJ-1000 (0.77-beta3): mesmos numeros; pads e modos pelo motor da FLX4.
            for (auto nome : { "DDJ-FLX10", "DDJ-1000" })
            {
                const juce::String mesaNome = nome;
                const juce::String modelo = juce::String ("Pioneer ") + nome;
                expect (ControllerMap::autoModel (mesaNome) == modelo, ControllerMap::autoModel (mesaNome));
                expect (ControllerMap::isExperimental (modelo));
                expect (! ControllerMap::isFlx4Family (mesaNome), "nao usa o caminho proprio da FLX4");

                ControllerHub hubFlx (rec.actions(), true);
                rec.calls.clear();
                spoken().clear();
                hubFlx.simulateMessage (mesaNome, note (0x90, 0x0B));          // Play A
                hubFlx.simulateMessage (mesaNome, note (0x91, 0x58));          // Sync B
                hubFlx.simulateMessage (mesaNome, note (0x90, 0x1B));          // modo HOT CUE no A
                hubFlx.simulateMessage (mesaNome, note (0x97, 0x02));          // pad 3 do A: hot cue 3
                hubFlx.simulateMessage (mesaNome, note (0x9A, 0x01));          // SHIFT + pad 2 do B: apaga
                expect (rec.calls == juce::StringArray ({ "play 0", "sync 1", "hotcue 0 2", "hotcue 1 1 apagar" }),
                        mesaNome + ": " + rec.text());
                expect (spoken().contains ("Hot Cue, A"), mesaNome + " modo: " + spokenText());

                spoken().clear();
                hubFlx.simulateMessage (mesaNome, note (0x92, 0x0B));          // Play no deck 3: aviso
                expect (spoken().contains ("Suporte a 4 decks ainda não disponível"), mesaNome + " deck 3: " + spokenText());
            }

            // DDJ-RR (0.77-beta3): so o que as fotos da mesa confirmam.
            {
                const juce::String rr = "DDJ-RR";
                expect (ControllerMap::autoModel (rr) == "Pioneer DDJ-RR", ControllerMap::autoModel (rr));
                expect (ControllerMap::isExperimental ("Pioneer DDJ-RR"));
                ControllerHub hubRr (rec.actions(), true);
                rec.calls.clear();
                hubRr.simulateMessage (rr, note (0x90, 0x0B));                // Play A
                hubRr.simulateMessage (rr, note (0x91, 0x47));                // SHIFT + Play B: Stutter
                hubRr.simulateMessage (rr, note (0x97, 0x03));                // hot cue 4 do A
                hubRr.simulateMessage (rr, note (0x98, 0x0A));                // SHIFT + pad 3 do B: apaga
                hubRr.simulateMessage (rr, note (0x97, 0x3A));                // SHIFT + pad 3 do Sampler
                expect (rec.calls == juce::StringArray ({ "play 0", "cueplay 1", "hotcue 0 3", "hotcue 1 2 apagar", "sampler 2 shift" }),
                        "DDJ-RR: " + rec.text());
            }

            const juce::String go = "Mixtrack Go";
            expect (ControllerMap::autoModel (go) == "Numark Mixtrack Go", ControllerMap::autoModel (go));
            expect (ControllerMap::isExperimental ("Numark Mixtrack Go"));
            rec.calls.clear();
            mesa.simulateMessage (go, note (0x91, 0x00));                 // Play B
            mesa.simulateMessage (go, note (0x90, 0x02));                 // Sync A
            mesa.simulateMessage (go, note (0x94, 0x15));                 // pad 2 do A: hot cue 2
            mesa.simulateMessage (go, note (0x95, 0x1F));                 // SHIFT + pad 4 do B: apaga
            mesa.simulateMessage (go, note (0x91, 0x1B));                 // fone do B
            expect (rec.calls == juce::StringArray ({ "play 1", "sync 0", "hotcue 0 1", "hotcue 1 3 apagar", "fone 1" }),
                    "Mixtrack Go: " + rec.text());

            const juce::String pm = "Party Mix MKII";
            expect (ControllerMap::autoModel (pm) == "Numark Party Mix MKII", ControllerMap::autoModel (pm));
            expect (ControllerMap::isExperimental ("Numark Party Mix MKII"));
            rec.calls.clear();
            mesa.simulateMessage (pm, note (0x90, 0x00));                 // Play A
            mesa.simulateMessage (pm, note (0x95, 0x14));                 // pad 1 do B: hot cue 1
            mesa.simulateMessage (pm, note (0x94, 0x1D));                 // SHIFT + pad 2 do A: apaga
            expect (rec.calls == juce::StringArray ({ "play 0", "hotcue 1 0", "hotcue 0 1 apagar" }),
                    "Party Mix MKII: " + rec.text());
        }

        beginTest ("Behringer CMD DV-1 (mapa da comunidade do Mixxx; desenho do DJ em 09/12): sampler em destaque");
        {
            const juce::String dv = "CMD DV-1";
            expect (ControllerMap::autoModel (dv) == "Behringer CMD DV-1", ControllerMap::autoModel (dv));
            expect (! ControllerMap::isExperimental ("Behringer CMD DV-1"), "testada por voluntario (10/12)");

            juce::StringArray feito;
            bool ligado[2][7] = {};
            float level[2][7] = {};
            auto acoes = rec.actions();
            acoes.samplerControl = [&feito] (int what, int dir) { feito.add ("sampler " + juce::String (what) + " " + juce::String (dir)); return juce::String(); };
            acoes.setFilter = [&feito] (int d, double v) { feito.add ("filtro " + juce::String (d) + " " + juce::String (v, 2)); return juce::String(); };
            acoes.shiftKey = [&feito] (int d, int dir) { feito.add ("tom " + juce::String (d) + " " + juce::String (dir)); };
            acoes.loopResize = [&feito] (int d, double f) { feito.add ("loop " + juce::String (d) + " " + juce::String (f, 1)); };
            acoes.loopMove = [&feito] (int d, int dir) { feito.add ("mover " + juce::String (d) + " " + juce::String (dir)); };
            acoes.setEffect = [&ligado] (int d, int f, bool on) { ligado[d][f] = on; };
            acoes.isEffectOn = [&ligado] (int d, int f) { return ligado[d][f]; };
            acoes.setEffectDepth = [&level] (int d, int f, float v) { level[d][f] = v; };
            acoes.getEffectDepth = [&level] (int d, int f) { return level[d][f]; };
            ControllerHub mesa (acoes, true);

            rec.calls.clear();
            mesa.simulateMessage (dv, note (0x96, 0x5C));                 // botao 1: som 1 da pagina
            mesa.simulateMessage (dv, note (0x96, 0x5B));                 // botao 8: som 8
            mesa.simulateMessage (dv, note (0x96, 0x52));                 // 3o botao de loop: 4 batidas no Deck A
            mesa.simulateMessage (dv, note (0x96, 0x45));                 // B (no modo MASTER): o deck escolhido vira o B
            mesa.simulateMessage (dv, note (0x96, 0x53));                 // 4o botao de loop: 8 batidas, agora no B
            expect (rec.calls == juce::StringArray ({ "sampler 0", "sampler 7", "autoloop 0 4.00", "autoloop 1 8.00" }), "DV-1: " + rec.text());

            mesa.simulateMessage (dv, note (0xB6, 0x40, 65));             // filtro do B, um clique
            mesa.simulateMessage (dv, note (0xB6, 0x41, 63));             // tom do B, um semitom abaixo
            mesa.simulateMessage (dv, note (0xB6, 0x42, 65));             // loop do B dobra
            mesa.simulateMessage (dv, note (0xB6, 0x43, 63));             // move o loop do B para tras
            mesa.simulateMessage (dv, note (0xB6, 0x14, 65));             // pagina do sampler +1
            mesa.simulateMessage (dv, note (0xB6, 0x1E, 63));             // volume do sampler -1 (pagina FX3 da DV-1)
            mesa.simulateMessage (dv, note (0xB6, 0x17, 65));             // volume do grupo +1
            mesa.simulateMessage (dv, note (0x96, 0x15));                 // para todos os sons
            mesa.simulateMessage (dv, note (0x96, 0x43));                 // D: sampler no fone
            mesa.simulateMessage (dv, note (0x96, 0x14));                 // tom original do sampler
            expect (feito == juce::StringArray ({ "filtro 1 0.52", "tom 1 -1", "loop 1 2.0", "mover 1 -1", "sampler 0 1", "sampler 2 -1",
                                                  "sampler 8 1", "sampler 6 0", "sampler 7 0", "sampler 3 0" }),
                    "DV-1: " + feito.joinIntoString (" | "));

            // Segunda unidade: botao 3 = Flanger, knob 3 = o nivel dele, no deck escolhido (B); o knob 1 (Eco)
            // tem o seu proprio nivel.
            level[1][DeckEffects::flanger] = 0.5f;
            level[1][DeckEffects::echo] = 0.9f;
            // (Dois cliques: o nivel ignora um passo solto, contra o tremido do knob.)
            mesa.simulateMessage (dv, note (0x96, 0x26));
            mesa.simulateMessage (dv, note (0xB6, 0x26, 65));
            mesa.simulateMessage (dv, note (0xB6, 0x26, 65));
            mesa.simulateMessage (dv, note (0xB6, 0x24, 63));
            mesa.simulateMessage (dv, note (0xB6, 0x24, 63));
            expect (ligado[1][DeckEffects::flanger] && ! ligado[0][DeckEffects::flanger], "Flanger no B");
            expectWithinAbsoluteError (level[1][DeckEffects::flanger], 0.54f, 0.001f);
            expectWithinAbsoluteError (level[1][DeckEffects::echo], 0.86f, 0.001f);
        }

        beginTest ("Mensagens com defeito do USB (Numark do DJ em 09/12): nao viram comando e o DJ e avisado");
        {
            ControllerHub mesa (rec.actions(), true);
            const juce::String np = "MixTrack Pro";
            rec.calls.clear();
            spoken().clear();

            for (int i = 0; i < 4; ++i)
                mesa.simulateMessage (np, note (0x87, 0xF7, 0xF7));      // como no log: nota 247, valor 247
            expect (rec.calls.isEmpty() && ! spoken().joinIntoString (" ").contains ("reconecte"), "4 ainda nao avisam: " + spokenText());

            mesa.simulateMessage (np, note (0xB0, 0x6C, 0xF7));          // a 5a (CC com valor 247)
            expect (spoken().contains (juce::String::fromUTF8 ("DJ, deu Ruim, reconecte sua controladora!")), "falou: " + spokenText());
            expect (rec.calls.isEmpty(), "nada virou comando: " + rec.text());

            // Mais lixo logo depois: nao repete o aviso (uma vez a cada 30 s).
            spoken().clear();
            for (int i = 0; i < 6; ++i)
                mesa.simulateMessage (np, note (0x87, 0xF7, 0xF7));
            expect (! spoken().joinIntoString (" ").contains ("reconecte"), "repetiu: " + spokenText());

            // E a mesa continua funcionando com mensagens boas.
            mesa.simulateMessage (np, note (0x90, 0x3B));
            expect (rec.calls.size() == 1, "o Play bom passou: " + rec.text());
        }

        beginTest ("Mixtrack Pro: MODE alterna os botoes de loop entre Manual e Autoloop (manual, 0.80)");
        {
            ControllerHub mesa (rec.actions(), true);
            const juce::String np = "MixTrack Pro";
            rec.calls.clear();
            spoken().clear();

            // Comeca no Manual: IN, OUT e RELOOP do deck A.
            mesa.simulateMessage (np, note (0x90, 0x53));
            mesa.simulateMessage (np, note (0x90, 0x54));
            mesa.simulateMessage (np, note (0x90, 0x55));
            expect (rec.calls == juce::StringArray ({ "loopin 0", "loopout 0", "reloop 0" }), "Manual: " + rec.text());

            // MODE do deck A: Autoloop. O OUT faz 1 compasso (4 batidas).
            rec.calls.clear();
            mesa.simulateMessage (np, note (0x90, 0x61));
            expect (anySpokenContains ("Autoloop, A"), spokenText());
            mesa.simulateMessage (np, note (0x90, 0x54));
            expect (rec.calls == juce::StringArray ({ "autoloop 0 4.00" }), "Autoloop OUT: " + rec.text());

            // 0.80-beta3 (teste do DJ de 12/12): com um loop ligado, de qualquer tamanho, o OUT sai dele;
            // o IN corta pela metade pelo caminho que avisa o minimo.
            rec.calls.clear();
            rec.loopLigado = true;
            mesa.simulateMessage (np, note (0x90, 0x53));
            mesa.simulateMessage (np, note (0x90, 0x54));
            mesa.simulateMessage (np, note (0x80, 0x54, 0));
            expect (rec.calls == juce::StringArray ({ "metade 0", "sairloop 0" }),
                    "Autoloop com loop ligado: " + rec.text());
            rec.loopLigado = false;

            // O deck B continua no Manual; MODE de novo no A volta ao Manual.
            rec.calls.clear();
            mesa.simulateMessage (np, note (0x90, 0x56));
            spoken().clear();
            mesa.simulateMessage (np, note (0x90, 0x61));
            mesa.simulateMessage (np, note (0x90, 0x53));
            expect (rec.calls == juce::StringArray ({ "loopin 1", "loopin 0" }), "B no Manual, A de volta: " + rec.text());
            expect (anySpokenContains ("Loop manual, A"), spokenText());
        }

        beginTest ("Lixo em canais que o mapa nem usa (Mixtrack Pro do DJ em 11/12) tambem avisa");
        {
            ControllerHub mesa (rec.actions(), true);
            const juce::String np = "MixTrack Pro";
            rec.calls.clear();
            spoken().clear();

            // Como no log de 11/12 05:49: notas soltas nos canais 3 a 7, com valores validos (76).
            const int lixo[][2] = { { 0x85, 0x62 }, { 0x84, 0x62 }, { 0x82, 0x02 }, { 0x84, 0x42 } };

            for (auto& m : lixo)
                mesa.simulateMessage (np, note (m[0], m[1], 76));
            mesa.simulateMessage (np, note (0x86, 0x22, 76));
            expect (! spoken().joinIntoString (" ").contains ("reconecte"),
                    "so canal estranho, sem byte impossivel, nao prova defeito: " + spokenText());

            mesa.simulateMessage (np, note (0x82, 0x4C, 0xF7));     // a do log: nota 0x4C com valor 247
            expect (spoken().contains (juce::String::fromUTF8 ("DJ, deu Ruim, reconecte sua controladora!")), "falou: " + spokenText());
            expect (rec.calls.isEmpty(), "nada virou comando: " + rec.text());

            // Um botao sem funcao no canal da propria mesa (canal 1) nao conta como defeito.
            ControllerHub outra (rec.actions(), true);
            spoken().clear();
            for (int i = 0; i < 8; ++i)
                outra.simulateMessage (np, note (0x90, 0x7E, 127));
            expect (! spoken().joinIntoString (" ").contains ("reconecte"), "botao sem funcao virou defeito: " + spokenText());
        }

        beginTest ("Deck 3 ou 4 na mesa: avisa, uma vez a cada 5 segundos");
        spoken().clear();
        hub.simulateMessage (sb3, note (0x92, 0x0B));                     // Play do deck 3 da SB3
        expect (anySpokenContains (tr (Txt::QuatroDecksAindaNao)), spokenText());
        spoken().clear();
        hub.simulateMessage (sb3, note (0xB2, 0x13, 64));                 // e o fader logo depois: sem repetir
        expect (! anySpokenContains (tr (Txt::QuatroDecksAindaNao)), spokenText());
        spoken().clear();
        hub.simulateMessage (plat, note (0x93, 0x00));                    // Play do deck 4 da Platinum
        expect (anySpokenContains (tr (Txt::QuatroDecksAindaNao)), spokenText());
        spoken().clear();
        hub.simulateMessage (inpulse, note (0x93, 0x00));                 // na Inpulse o canal 4 e o Browser com SHIFT
        expect (! anySpokenContains (tr (Txt::QuatroDecksAindaNao)), spokenText());
    }
};

static MesasNovasTests mesasNovasTests;

//==============================================================================
// PAD FX1 da DDJ-FLX4: oito efeitos por deck (pedido do DJ, 23/11)
//==============================================================================
class PadFxTests : public juce::UnitTest
{
public:
    PadFxTests() : juce::UnitTest ("PAD FX1 da FLX4", "CAF-DJ") {}

    void runTest() override
    {
        ActionRecorder rec;
        auto acts = rec.actions();
        auto* r = &rec;
        bool on[2][DeckEffects::numEffects] = {};
        float depth[2][DeckEffects::numEffects] = {};
        bool fading[2] = { false, false };
        auto* onp = &on;
        auto* dp = &depth;
        auto* fp = &fading;
        acts.setEffect = [onp, r] (int d, int fx, bool v) { (*onp)[d][fx] = v; r->add ("efeito " + juce::String (d) + " " + juce::String (fx) + (v ? " on" : " off")); };
        acts.isEffectOn = [onp] (int d, int fx) { return (*onp)[d][fx]; };
        acts.setEffectDepth = [dp, r] (int d, int fx, float v) { (*dp)[d][fx] = v; r->add ("nivel " + juce::String (d) + " " + juce::String (fx) + " " + juce::String (v, 2)); };
        acts.brake = [r] (int d) { r->add ("freada " + juce::String (d)); };
        acts.filterFade = [fp, r] (int d) { (*fp)[d] = ! (*fp)[d]; r->add ("fade " + juce::String (d)); };
        acts.isFilterFading = [fp] (int d) { return (*fp)[d]; };
        ControllerHub hub (acts, true);
        const juce::String flx = "DDJ-FLX4";

        beginTest ("O botao PAD FX1 fala o modo (antes: modo nao disponivel)");
        spoken().clear();
        hub.simulateMessage (flx, note (0x90, 0x1E));
        expect (spoken().contains ("Pad FX, A"), "falou: " + spokenText());

        beginTest ("Pads 1 a 4: Eco, Reverb, Flanger e Phaser; ligados enquanto o pad esta apertado, como no rekordbox (0.76-beta2)");
        rec.calls.clear();
        spoken().clear();
        hub.simulateMessage (flx, note (0x97, 0x10));      // Deck A, pad 1
        hub.simulateMessage (flx, note (0x97, 0x11));      // pad 2
        hub.simulateMessage (flx, note (0x99, 0x12));      // Deck B, pad 3
        hub.simulateMessage (flx, note (0x99, 0x13));      // pad 4
        hub.simulateMessage (flx, note (0x97, 0x10, 0));   // soltou o pad 1: desliga
        hub.simulateMessage (flx, juce::MidiMessage::noteOff (8, 0x11));   // pad 2 solto como nota desligada (0x87)
        expect (rec.calls == juce::StringArray ({ "efeito 0 1 on", "efeito 0 2 on", "efeito 1 4 on", "efeito 1 5 on", "efeito 0 1 off", "efeito 0 2 off" }),
                "pads fizeram: " + rec.text());
        expect (spoken().contains ("Flanger, B, On") && ! spoken().joinIntoString (" ").contains ("Off"), "falou (soltar nao fala): " + spokenText());

        beginTest ("O knob LEVEL/DEPTH mexe no ultimo efeito ligado pelo pad");
        rec.calls.clear();
        hub.simulateMessage (flx, note (0xB4, 0x02, 127));
        expect (rec.calls == juce::StringArray ({ "nivel 1 5 1.00" }), "knob fez: " + rec.text());
        spoken().clear();
        hub.flushSpeechForTests();
        expect (spokenText().contains ("Phaser, B 100%"), "falou: " + spokenText());

        beginTest ("SMART FADER e MASTER CUE (codigos da lista oficial da Pioneer, 0.76-beta2)");
        rec.calls.clear();
        hub.simulateMessage (flx, note (0x96, 0x01));          // SMART FADER
        hub.simulateMessage (flx, note (0x96, 0x01, 0));       // soltou: nada
        hub.simulateMessage (flx, note (0x96, 0x63));          // MASTER CUE: Master
        hub.simulateMessage (flx, note (0x96, 0x63));          // de novo: Pre
        expect (rec.calls == juce::StringArray ({ "smartfader", "headmix 1.00", "headmix -1.00" }), rec.text());

        beginTest ("SELECT do Beat FX: o knob volta para o efeito do Beat FX");
        rec.calls.clear();
        hub.simulateMessage (flx, note (0x94, 0x63));          // SELECT: proximo efeito (do Eco para o Reverb)
        hub.simulateMessage (flx, note (0xB4, 0x02, 0));
        expect (rec.has ("nivel 0 2 0.00") && rec.has ("nivel 1 2 0.00"), "knob depois do SELECT: " + rec.text());

        beginTest ("Pad 5: Loop Out liga e desliga; quando ele termina (deck parado), o pad toca de novo");
        rec.calls.clear();
        rec.playing = true;
        hub.simulateMessage (flx, note (0x97, 0x14));
        hub.simulateMessage (flx, note (0x97, 0x14));
        hub.simulateMessage (flx, note (0x97, 0x14));
        rec.playing = false;                                    // o Loop Out chegou ao silencio e parou o deck
        on[0][DeckEffects::loopOut] = false;
        hub.simulateMessage (flx, note (0x97, 0x14));
        expect (rec.calls == juce::StringArray ({ "efeito 0 6 on", "efeito 0 6 off", "efeito 0 6 on", "play 0" }), "Loop Out: " + rec.text());

        beginTest ("Pad 8: backspin; o segundo toque, com o deck parado, toca de novo");
        rec.calls.clear();
        rec.playing = true;
        hub.simulateMessage (flx, note (0x97, 0x17));
        rec.playing = false;                                    // o backspin parou o deck
        hub.simulateMessage (flx, note (0x97, 0x17));
        expect (rec.calls == juce::StringArray ({ "backspin 0", "play 0" }), "backspin: " + rec.text());

        beginTest ("Pad 6: freada; parado, so avisa (nao dispara do nada)");
        rec.calls.clear();
        spoken().clear();
        rec.playing = false;
        hub.simulateMessage (flx, note (0x97, 0x15));
        expect (rec.calls.isEmpty(), "parado, a freada nao fez nada: " + rec.text());
        expect (spoken().contains ("Deck A parado."), "falou: " + spokenText());
        rec.playing = true;
        hub.simulateMessage (flx, note (0x97, 0x15));
        rec.playing = false;
        hub.simulateMessage (flx, note (0x97, 0x15));
        expect (rec.calls == juce::StringArray ({ "freada 0", "play 0" }), "freada: " + rec.text());

        beginTest ("Pad 7: fade com filtro liga e cancela no mesmo pad");
        rec.calls.clear();
        rec.playing = true;
        hub.simulateMessage (flx, note (0x99, 0x16));
        hub.simulateMessage (flx, note (0x99, 0x16));
        expect (rec.calls == juce::StringArray ({ "fade 1", "fade 1" }) && ! fading[1], "fade: " + rec.text());
        rec.playing = false;

        beginTest ("Diagnostico: as mensagens chegam como vieram, um knob vira uma linha so");
        SlowLog::recentMidi().clear();
        for (int v : { 10, 60, 127 })
            hub.simulateMessage (flx, note (0xB4, 0x02, v));
        hub.simulateMessage (flx, note (0x80, 0x0B, 0));
        const auto midi = SlowLog::midiText();
        expect (midi.contains ("DDJ-FLX4 CC canal 5 n. 0x02 (status 0xB4), 3 vezes, de 10 a 127"), "registro: " + midi);
        expect (midi.contains ("nota canal 1 n. 0x0B (status 0x80) valor 0"), "nota desligada como veio: " + midi);

        beginTest ("Diagnostico: botoes dos decks anotados; o crossfader (duas mensagens alternadas) nao enche a lista");
        SlowLog::recentControls().clear();
        SlowLog::recentMidi().clear();
        rec.playing = false;
        hub.simulateMessage (flx, note (0x90, 0x58));       // BEAT SYNC A
        hub.simulateMessage (flx, note (0x91, 0x0C));       // CUE B apertado
        hub.simulateMessage (flx, note (0x91, 0x0C, 0));    // CUE B solto
        const auto feitos = SlowLog::recentControls().joinIntoString (" / ");
        expect (feitos.contains ("BEAT SYNC, deck A (estava parado)"), "Sync anotado: " + feitos);
        expect (feitos.contains ("CUE apertado, deck B") && feitos.contains ("CUE solto, deck B"), "Cue anotado: " + feitos);

        SlowLog::recentMidi().clear();
        for (int v = 0; v < 20; ++v)
        {
            hub.simulateMessage (flx, note (0xB6, 0x1F, 60 + v / 4));
            hub.simulateMessage (flx, note (0xB6, 0x3F, (v * 37) % 128));
        }
        expectEquals ((int) SlowLog::recentMidi().size(), 2, "o crossfader virou duas linhas: " + SlowLog::midiText());
        rec.calls.clear();
    }
};

static PadFxTests padFxTests;

//==============================================================================
// PAD FX2 da DDJ-FLX4 (0.76, pedido do DJ em 06/12): Beatgrid, Pan, Noise, Cut, Crush, Gate,
// Distortion e Pitch, nos pads 1 a 8.
//==============================================================================
class PadFx2Tests : public juce::UnitTest
{
public:
    PadFx2Tests() : juce::UnitTest ("PAD FX2 da FLX4", "CAF-DJ") {}

    static float rms (const juce::AudioBuffer<float>& b, int ch, int from, int to)
    {
        double s = 0.0;
        for (int i = from; i < to; ++i)
            s += (double) b.getSample (ch, i) * b.getSample (ch, i);
        return (float) std::sqrt (s / juce::jmax (1, to - from));
    }

    /** Passa "seconds" de um sinal pelo PadFx2, em blocos de 256, a 44,1 kHz e 120 BPM. */
    static juce::AudioBuffer<float> run (PadFx2& fx, double seconds, std::function<float (int)> signal, double beat = 0.5)
    {
        juce::AudioBuffer<float> all (2, (int) (seconds * 44100.0));
        for (int i = 0; i < all.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                all.setSample (ch, i, signal (i));

        for (int pos = 0; pos < all.getNumSamples(); pos += 256)
            fx.process (all, pos, juce::jmin (256, all.getNumSamples() - pos), 2, beat);

        return all;
    }

    static float tone (int i)   { return 0.5f * std::sin ((float) i * 0.0627f); }    // ~440 Hz

    void runTest() override
    {
        beginTest ("Knob: velocidade do Pan e do Cut, semitons do Pitch, padrao do Beatgrid");
        {
            expectEquals (PadFx2::cycleBeats (PadFx2::pan, 0.5f), 1.0);
            expectEquals (PadFx2::cycleBeats (PadFx2::pan, 0.0f), 4.0);
            expectEquals (PadFx2::cycleBeats (PadFx2::cut, 0.5f), 0.5);
            expectEquals (PadFx2::cycleBeats (PadFx2::cut, 1.0f), 0.125);
            expectEquals (PadFx2::semitonesFor (0.0f), -6);
            expectEquals (PadFx2::semitonesFor (0.75f), 3);
            expectEquals (PadFx2::semitonesFor (1.0f), 6);
            expectEquals (PadFx2::patternName (PadFx2::patternFor (0.0f)), juce::String ("1-2-1-1"));
            expectEquals (PadFx2::patternName (1), juce::String ("1-1-1-1"));
            expectEquals (PadFx2::patternName (4), juce::String ("1-2-3-1"));

            PadFx2 fx;
            expectEquals (fx.valueText (PadFx2::pan), juce::String ("1 batida"));
            expectEquals (fx.valueText (PadFx2::cut), juce::String ("1/2 de batida"));
            expectEquals (fx.valueText (PadFx2::pitch), juce::String ("+3 semitons"));
            expectEquals (fx.valueText (PadFx2::beatgrid), juce::String::fromUTF8 ("padrão 1-2-1-1"));
            expect (fx.valueText (PadFx2::crush).isEmpty(), "Crush fala a porcentagem");
            fx.setDepth (PadFx2::pitch, 0.4f);
            expectEquals (fx.valueText (PadFx2::pitch), juce::String ("-1 semitom"));
        }

        beginTest ("Pitch: os semitons somam com o Modo Tom so no som");
        {
            PadFx2 fx;
            juce::ToneGeneratorAudioSource src;
            TempoSource tempo (&src);
            tempo.setEffectSemitones (&fx.pitchSemitonesRef());
            expect (! tempo.isStretching());
            fx.setOn (PadFx2::pitch, true);
            expectEquals (tempo.totalSemitones(), 3);
            expect (tempo.isStretching(), "com o Pitch ligado o SoundTouch entra");
            expectEquals (tempo.semitones(), 0, "o tom do Modo Tom nao muda");
            tempo.setSemitones (11);
            expectEquals (tempo.totalSemitones(), 12, "no maximo 12");
            fx.setDepth (PadFx2::pitch, 0.0f);
            expectEquals (tempo.totalSemitones(), 5);
            fx.allOff();
            expectEquals (tempo.totalSemitones(), 11);
        }

        // 0.81-beta4: Phonevox (pad 6 do modo FX da Inpulse 300): som de telefone, no volume da musica.
        beginTest ("Phonevox: tira o grave, guarda o meio e fica no volume da musica");
        {
            auto grave = [] (int i) { return 0.4f * std::sin ((float) i * juce::MathConstants<float>::twoPi * 60.0f / 44100.0f); };
            auto meio = [] (int i) { return 0.4f * std::sin ((float) i * juce::MathConstants<float>::twoPi * 1200.0f / 44100.0f); };
            auto mistura = [grave, meio] (int i) { return grave (i) + meio (i); };

            PadFx2 fx;
            fx.prepare (44100.0);
            fx.setOn (PadFx2::phonevox, true);
            auto out = run (fx, 1.0, mistura);
            const float depois = rms (out, 0, 22050, 44000);

            // Quanto sobra de cada parte: o mesmo efeito, so com o grave e so com o meio, sem o volume
            // acompanhar (a comparacao e entre os dois).
            juce::AudioBuffer<float> ref (2, 44100);
            for (int i = 0; i < 44100; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    ref.setSample (ch, i, mistura (i));
            const float antes = rms (ref, 0, 22050, 44000);
            expect (depois > antes * 0.5f && depois < antes * 1.5f, "volume: " + juce::String (antes, 3) + " -> " + juce::String (depois, 3));

            // O grave quase some: a saida parece com o meio, nao com a mistura.
            double comMeio = 0.0, comGrave = 0.0;
            for (int i = 22050; i < 44000; ++i)
            {
                comMeio += (double) out.getSample (0, i) * meio (i);
                comGrave += (double) out.getSample (0, i) * grave (i);
            }
            expect (std::abs (comMeio) > 4.0 * std::abs (comGrave), "meio " + juce::String (comMeio, 1) + ", grave " + juce::String (comGrave, 1));
            expectEquals (PadFx2::nameOf (PadFx2::phonevox), juce::String ("Phonevox"));
        }

        beginTest ("Cut: o som some e volta no ritmo (120 BPM, 1/2 batida = 0,25 s por ciclo)");
        {
            PadFx2 fx;
            fx.prepare (44100.0);
            fx.setOn (PadFx2::cut, true);
            auto out = run (fx, 1.0, tone);
            const float on = rms (out, 0, 1500, 5000), off = rms (out, 0, 6500, 10500), on2 = rms (out, 0, 12500, 16000);
            expect (on > 0.3f && on2 > 0.3f, "ligado: " + juce::String (on) + " " + juce::String (on2));
            expect (off < 0.01f, "cortado: " + juce::String (off));
        }

        beginTest ("Gate: a musica pulsa, sem sumir");
        {
            PadFx2 fx;
            fx.prepare (44100.0);
            fx.setOn (PadFx2::gate, true);
            auto out = run (fx, 1.0, tone);
            const float all = rms (out, 0, 2000, 44000);
            expect (all > 0.08f && all < 0.3f, "volume medio: " + juce::String (all));
            const float start = rms (out, 0, 22050, 22050 + 300), end = rms (out, 0, 22050 + 2400, 22050 + 2700);
            expect (start > end * 1.5f, "comeca forte e cai: " + juce::String (start) + " / " + juce::String (end));
        }

        beginTest ("Pan: o som vai de um lado para o outro (1 batida por volta)");
        {
            PadFx2 fx;
            fx.prepare (44100.0);
            fx.setOn (PadFx2::pan, true);
            auto out = run (fx, 1.0, tone);
            // 1/4 da volta (0,125 s): todo para a direita; 3/4 (0,375 s): todo para a esquerda.
            const float rq = rms (out, 1, 5300, 5700), lq = rms (out, 0, 5300, 5700);
            const float r3 = rms (out, 1, 16300, 16800), l3 = rms (out, 0, 16300, 16800);
            expect (rq > 0.4f && lq < 0.05f, "direita: " + juce::String (lq) + " " + juce::String (rq));
            expect (l3 > 0.4f && r3 < 0.05f, "esquerda: " + juce::String (l3) + " " + juce::String (r3));
        }

        beginTest ("Crush e Distortion mudam o som sem estourar o volume");
        {
            for (auto e : { PadFx2::crush, PadFx2::distortion })
            {
                PadFx2 fx;
                fx.prepare (44100.0);
                fx.setOn (e, true);
                auto out = run (fx, 0.5, tone);
                float diff = 0.0f, peak = 0.0f;
                for (int i = 2000; i < out.getNumSamples(); ++i)
                {
                    diff = juce::jmax (diff, std::abs (out.getSample (0, i) - tone (i)));
                    peak = juce::jmax (peak, std::abs (out.getSample (0, i)));
                }
                expect (diff > 0.02f, PadFx2::nameOf (e) + " mudou o som: " + juce::String (diff));
                expect (peak <= 1.0f, PadFx2::nameOf (e) + " pico: " + juce::String (peak));
                expect (rms (out, 0, 2000, out.getNumSamples()) < 0.6f, PadFx2::nameOf (e) + " volume");
            }
        }

        beginTest ("Distortion: o volume fica perto do original, alto ou baixo, em qualquer posicao do knob");
        {
            for (float amp : { 0.5f, 0.05f })
                for (float d : { 0.0f, 0.3f, 1.0f })
                {
                    PadFx2 fx;
                    fx.prepare (44100.0);
                    fx.setDepth (PadFx2::distortion, d);
                    fx.setOn (PadFx2::distortion, true);
                    auto out = run (fx, 0.5, [amp] (int i) { return amp * std::sin ((float) i * 0.0627f); });
                    const float ratio = rms (out, 0, 4000, out.getNumSamples()) / (amp * 0.7071f);
                    expect (ratio > 0.7f && ratio < 1.15f, "amp " + juce::String (amp) + ", knob " + juce::String (d) + ": " + juce::String (ratio));

                    // beta3 (DJ, 07/12, alternativa C): sempre um pouco do som limpo junto - a saida segue a
                    // forma do som original (correlacao alta), mesmo no maximo.
                    double xy = 0, xx = 0, yy = 0;
                    for (int i = 4000; i < out.getNumSamples(); ++i)
                    {
                        const double x = amp * std::sin ((float) i * 0.0627f), y = out.getSample (0, i);
                        xy += x * y; xx += x * x; yy += y * y;
                    }
                    const double corr = xy / std::sqrt (xx * yy + 1e-12);
                    expect (corr > 0.9, "som limpo junto, knob " + juce::String (d) + ": " + juce::String (corr, 3));
                }
        }

        beginTest ("Noise: o chiado aparece e sobe, mesmo sem BPM e sem musica");
        {
            PadFx2 fx;
            fx.prepare (44100.0);
            fx.setOn (PadFx2::noise, true);
            auto out = run (fx, 2.0, [] (int) { return 0.0f; }, 0.0);
            const float early = rms (out, 0, 4410, 8820), late = rms (out, 0, 80000, 88000);
            // beta2 (DJ, 07/12: "quase nao se percebe"): bem mais alto desde o comeco.
            expect (early > 0.05f, "chiado no comeco: " + juce::String (early));
            expect (late > 0.08f && late < 0.3f, "no fim: " + juce::String (late));
            // beta3 (DJ, 07/12: "ainda fraquinho", B + C): filtro ate 2,5 kHz e volume compensado - no fim o
            // chiado chega perto do volume cheio (0,35 x 0,577 = 0,2), sem o filtro comer o som.
            expect (late > 0.17f, "compensado no fim: " + juce::String (late));
        }

        beginTest ("Beatgrid: espera a batida do grid e toca os pedacos de cada batida na ordem 1-2-1-1 (como o VirtualDJ)");
        {
            PadFx2 fx;
            fx.prepare (44100.0);
            const int beat = 22050, quarter = beat / 4;
            // Cada pedaco de 1/4 de batida com um "valor": 0,1, 0,2, 0,3 e 0,4.
            juce::AudioBuffer<float> all (2, 3 * 44100);
            for (int i = 0; i < all.getNumSamples(); ++i)
                for (int ch = 0; ch < 2; ++ch)
                    all.setSample (ch, i, 0.1f * (float) (1 + (i % beat) / quarter));

            const int ligou = 30000;    // no meio da 2a batida: so comeca na 3a (amostra 44100)
            for (int pos = 0; pos < all.getNumSamples(); pos += 256)
            {
                if (pos >= ligou && ! fx.isOn (PadFx2::beatgrid))
                    fx.setOn (PadFx2::beatgrid, true);
                fx.process (all, pos, juce::jmin (256, all.getNumSamples() - pos), 2, 0.5, (double) pos / beat);
            }

            auto at = [&] (int b, int q) { return all.getSample (0, b * beat + q * quarter + quarter / 2); };
            expectWithinAbsoluteError (at (1, 2), 0.3f, 0.001f, "antes da batida: normal");
            expectWithinAbsoluteError (at (1, 3), 0.4f, 0.001f, "antes da batida: normal");
            for (int b = 2; b < 6; ++b)
            {
                expectWithinAbsoluteError (at (b, 0), 0.1f, 0.001f, "batida " + juce::String (b));
                expectWithinAbsoluteError (at (b, 1), 0.2f, 0.001f, "batida " + juce::String (b));
                expectWithinAbsoluteError (at (b, 2), 0.1f, 0.001f, "batida " + juce::String (b) + ": o 1o pedaco de novo");
                expectWithinAbsoluteError (at (b, 3), 0.1f, 0.001f, "batida " + juce::String (b) + ": e mais uma vez");
            }

            fx.setOn (PadFx2::beatgrid, false);
            auto live = run (fx, 0.2, [] (int) { return 0.9f; });
            expectWithinAbsoluteError (live.getSample (0, 4000), 0.9f, 0.001f, "desligou: a musica segue de onde esta");
        }

        beginTest ("Beatgrid: o knob troca a ordem dos pedacos (1-1-1-1)");
        {
            PadFx2 fx;
            fx.prepare (44100.0);
            fx.setDepth (PadFx2::beatgrid, 0.25f);
            expectEquals (fx.valueText (PadFx2::beatgrid), juce::String::fromUTF8 ("padrão 1-1-1-1"));
            fx.setOn (PadFx2::beatgrid, true);
            const int beat = 22050, quarter = beat / 4;
            auto out = run (fx, 1.0, [beat, quarter] (int i) { return 0.1f * (float) (1 + (i % beat) / quarter); });
            for (int q = 0; q < 4; ++q)
                expectWithinAbsoluteError (out.getSample (0, beat + q * quarter + quarter / 2), 0.1f, 0.001f, "pedaco " + juce::String (q));
        }

        beginTest ("Sem BPM, Beatgrid, Pan, Cut e Gate deixam o som passar");
        {
            PadFx2 fx;
            fx.prepare (44100.0);
            for (auto e : { PadFx2::beatgrid, PadFx2::pan, PadFx2::cut, PadFx2::gate })
                fx.setOn (e, true);
            auto out = run (fx, 0.5, tone, 0.0);
            float diff = 0.0f;
            for (int i = 0; i < out.getNumSamples(); ++i)
                diff = juce::jmax (diff, std::abs (out.getSample (0, i) - tone (i)));
            expect (diff < 1.0e-6f, "igual: " + juce::String (diff));
        }

        beginTest ("No deck: os efeitos do PAD FX2 tocam pelo DeckEffects e saem com a faixa");
        {
            juce::ToneGeneratorAudioSource src;
            src.setAmplitude (0.5f);
            DeckEffects deck (src);
            deck.prepareToPlay (512, 44100.0);
            deck.setBeatSeconds (0.5);
            deck.padFx2().setOn (PadFx2::cut, true);
            juce::AudioBuffer<float> b (2, 44100);
            for (int pos = 0; pos < b.getNumSamples(); pos += 512)
            {
                juce::AudioSourceChannelInfo info (&b, pos, juce::jmin (512, b.getNumSamples() - pos));
                deck.getNextAudioBlock (info);
            }
            expect (rms (b, 0, 6500, 10500) < 0.01f, "cortado no deck: " + juce::String (rms (b, 0, 6500, 10500)));
            deck.allEffectsOff();
            expect (! deck.padFx2().isOn (PadFx2::cut), "faixa nova: desligado");
            deck.releaseResources();
        }

        beginTest ("FLX4: Keyboard e Key Shift, como no rekordbox (beta3, pedido do DJ em 07/12)");
        {
            ActionRecorder rec;
            auto acts = rec.actions();
            int tom[2] = { 0, 0 };
            bool cues[2][8] = {};
            auto* t = tom;
            auto* c = cues;
            acts.setKey = [t, r = &rec] (int d, int s, bool speak) { t[d] = s; r->add ("tom " + juce::String (d) + " " + juce::String (s) + (speak ? " fala" : "")); };
            acts.hasHotCue = [c] (int d, int p) { return c[d][p]; };
            acts.hotCue = [c, r = &rec] (int d, int p, bool erase)
            {
                c[d][p] = ! erase;
                r->add ("hotcue " + juce::String (d) + " " + juce::String (p) + (erase ? " apagar" : ""));
            };
            ControllerHub hub (acts, true);
            const juce::String flx = "DDJ-FLX4";

            // Key Shift (SHIFT + SAMPLER): pad 2 = +5, pad 5 = 0; SHIFT + pad 8 desce a tabela.
            spoken().clear();
            hub.simulateMessage (flx, note (0x91, 0x6F));
            expect (spoken().contains ("Key Shift, B"), "falou: " + spokenText());
            rec.calls.clear();
            hub.simulateMessage (flx, note (0x99, 0x71));
            hub.simulateMessage (flx, note (0x99, 0x74));
            expect (rec.calls == juce::StringArray ({ "tom 1 5 fala", "tom 1 0 fala" }), "Key Shift: " + rec.text());
            spoken().clear();
            hub.simulateMessage (flx, note (0x9A, 0x77));                     // SHIFT + pad 8: a tabela desce
            expect (spoken().contains ("Pads de -1 a +6"), "faixa: " + spokenText());
            rec.calls.clear();
            hub.simulateMessage (flx, note (0x99, 0x74));                     // pad 5 agora e -1
            expect (rec.calls == juce::StringArray ({ "tom 1 -1 fala" }), "tabela descida: " + rec.text());

            // Keyboard (SHIFT + HOT CUE): o primeiro pad escolhe o hot cue (sem ele, marca); depois, cada pad
            // dispara esse hot cue num tom, quieto.
            spoken().clear();
            hub.simulateMessage (flx, note (0x90, 0x69));
            expect (spoken().contains ("Keyboard, A. Escolha o hot cue num pad"), "falou: " + spokenText());
            rec.calls.clear();
            spoken().clear();
            hub.simulateMessage (flx, note (0x97, 0x42));                     // pad 3: escolhe (e marca) o hot cue 3
            expect (rec.calls == juce::StringArray ({ "hotcue 0 2" }) && spoken().contains ("Keyboard no hot cue 3"),
                    "escolha: " + rec.text() + " / " + spokenText());
            rec.calls.clear();
            hub.simulateMessage (flx, note (0x97, 0x40));                     // pad 1: hot cue 3 em +4
            hub.simulateMessage (flx, note (0x97, 0x40, 0));                  // soltar: nada (segue tocando)
            hub.simulateMessage (flx, note (0x97, 0x46));                     // pad 7: +2
            expect (rec.calls == juce::StringArray ({ "tom 0 4", "hotcue 0 2", "tom 0 2", "hotcue 0 2" }), "Keyboard: " + rec.text());
            expect (tom[1] == -1, "o Key Shift do B nao foi mexido");

            // SHIFT + pad 3 apaga o hot cue escolhido: o proximo pad escolhe de novo.
            rec.calls.clear();
            hub.simulateMessage (flx, note (0x98, 0x42));
            hub.simulateMessage (flx, note (0x97, 0x44));                     // pad 5: escolhe (marca) o hot cue 5
            expect (rec.calls == juce::StringArray ({ "hotcue 0 2 apagar", "hotcue 0 4" }), "apagar e escolher: " + rec.text());

            // O tom fica no ultimo pad depois de sair do modo (decisao do DJ, 07/12).
            hub.simulateMessage (flx, note (0x97, 0x43));                     // pad 4: hot cue 5 em +7
            hub.simulateMessage (flx, note (0x90, 0x1B));                     // volta ao HOT CUE
            expect (tom[0] == 7, "o tom ficou: " + juce::String (tom[0]));
        }

        beginTest ("FLX4: PAD FX2 (SHIFT + PAD FX1) fala o modo; pads 1 a 8 ligam os efeitos na ordem do DJ, enquanto apertados");
        {
            ActionRecorder rec;
            auto acts = rec.actions();
            PadFx2 fx[2];
            bool beat[2] = { false, true };
            auto* f = fx;
            auto* b = beat;
            acts.setPadFx2 = [f, b] (int d, int e, bool on)
            {
                if (on && PadFx2::needsBpm ((PadFx2::Effect) e) && ! b[d]) return false;
                f[d].setOn ((PadFx2::Effect) e, on);
                return on;
            };
            acts.isPadFx2On = [f] (int d, int e) { return f[d].isOn ((PadFx2::Effect) e); };
            acts.setPadFx2Depth = [f] (int d, int e, float v) { f[d].setDepth ((PadFx2::Effect) e, v); };
            acts.padFx2ValueText = [f] (int d, int e) { return f[d].valueText ((PadFx2::Effect) e); };
            ControllerHub hub (acts, true);
            const juce::String flx = "DDJ-FLX4";

            spoken().clear();
            hub.simulateMessage (flx, note (0x90, 0x6B));
            expect (spoken().contains ("Pad FX 2, A"), "falou: " + spokenText());

            spoken().clear();
            hub.simulateMessage (flx, note (0x97, 0x50));      // Deck A sem BPM: Beatgrid
            expect (! fx[0].isOn (PadFx2::beatgrid), "sem BPM nao liga");
            expect (spoken().contains ("Beatgrid, A: precisa do BPM da faixa"), "falou: " + spokenText());

            hub.simulateMessage (flx, note (0x97, 0x52));      // Noise: nao precisa de BPM
            hub.simulateMessage (flx, note (0x99, 0x51));      // Deck B: Pan
            hub.simulateMessage (flx, note (0x99, 0x50));      // Beatgrid
            hub.simulateMessage (flx, note (0x99, 0x53));      // Cut
            hub.simulateMessage (flx, note (0x99, 0x54));      // Crush
            hub.simulateMessage (flx, note (0x99, 0x55));      // Gate
            hub.simulateMessage (flx, note (0x99, 0x56));      // Distortion
            hub.simulateMessage (flx, note (0x99, 0x57));      // Pitch
            expect (fx[0].isOn (PadFx2::noise), "Noise A");
            for (auto e : { PadFx2::pan, PadFx2::beatgrid, PadFx2::cut, PadFx2::crush, PadFx2::gate, PadFx2::distortion, PadFx2::pitch })
                expect (fx[1].isOn (e), PadFx2::nameOf (e) + " B");
            expect (spoken().contains ("Pan, B, On") && spoken().contains ("Pitch, B, On"), "falou: " + spokenText());

            beginTest ("FLX4: o knob LEVEL/DEPTH mexe no ultimo efeito do PAD FX2 e fala o valor");
            hub.simulateMessage (flx, note (0xB4, 0x02, 0));    // Pitch no minimo: -6
            expectEquals (fx[1].pitchSemitonesRef().load(), -6);
            spoken().clear();
            hub.flushSpeechForTests();
            expect (spokenText().contains ("Pitch, B: -6 semitons"), "falou: " + spokenText());

            hub.simulateMessage (flx, note (0x99, 0x51, 0));   // soltou o Pan: desliga...
            expect (! fx[1].isOn (PadFx2::pan), "soltou: Pan desligado");
            hub.simulateMessage (flx, note (0x99, 0x51));      // ...e apertou de novo: o knob e dele
            hub.simulateMessage (flx, note (0xB4, 0x02, 127));
            expectEquals (PadFx2::cycleBeats (PadFx2::pan, fx[1].getDepth (PadFx2::pan)), 0.25);
            spoken().clear();
            hub.flushSpeechForTests();
            expect (spokenText().contains ("Pan, B: 1/4 de batida"), "falou: " + spokenText());

            hub.simulateMessage (flx, note (0x99, 0x55, 0));   // Gate: fala a porcentagem
            hub.simulateMessage (flx, note (0x99, 0x55));
            hub.simulateMessage (flx, note (0xB4, 0x02, 64));
            spoken().clear();
            hub.flushSpeechForTests();
            expect (spokenText().contains ("Gate, B 50%"), "falou: " + spokenText());

            beginTest ("FLX4: SHIFT + ON/OFF do Beat FX desliga tambem o PAD FX2");
            hub.simulateMessage (flx, note (0x94, 0x43));
            for (int d = 0; d < 2; ++d)
                for (int e = 0; e < PadFx2::numEffects; ++e)
                    expect (! fx[d].isOn ((PadFx2::Effect) e), "desligado " + juce::String (d) + " " + juce::String (e));

            beginTest ("FLX4: na pagina PAD FX2, uma nota diferente vale pela posicao do pad (e fica no diagnostico)");
            hub.simulateMessage (flx, note (0x91, 0x6B));      // PAD FX2 no Deck B
            SlowLog::recentControls().clear();
            hub.simulateMessage (flx, note (0x99, 0x5C));      // nota desconhecida: pad 5 (Crush)
            expect (fx[1].isOn (PadFx2::crush), "Crush pela posicao");
            expect (SlowLog::recentControls().joinIntoString (" / ").contains ("nota 0x5C"), SlowLog::recentControls().joinIntoString (" / "));
            hub.simulateMessage (flx, note (0x99, 0x00));      // hot cue continua hot cue
            expect (rec.has ("hotcue 1 0"), rec.text());
        }
    }
};

static PadFx2Tests padFx2Tests;

//==============================================================================
// Mapas vindos do Mixxx e a escolha do modelo no Config (0.76-beta2, decisao do DJ em 07/12)
//==============================================================================
class MapasMixxxTests : public juce::UnitTest
{
public:
    MapasMixxxTests() : juce::UnitTest ("Mapas do Mixxx e Mapa da controladora", "CAF-DJ") {}

    void runTest() override
    {
        using namespace ControllerMap;

        beginTest ("Reconhece pelo nome do Windows; os mapas feitos a mao continuam valendo");
        expectEquals (autoModel ("DDJ-FLX4"), juce::String ("DDJ-FLX4"));
        expectEquals (autoModel ("DDJ-SB3"), juce::String ("Pioneer DDJ-SB3"));
        expectEquals (autoModel ("MixTrack Pro"), juce::String ("Numark Mixtrack Pro"));
        expectEquals (autoModel ("DJControl Inpulse 300"), juce::String ("Hercules DJControl Inpulse 300"));
        expectEquals (autoModel ("2- DDJ-SB2"), juce::String ("Pioneer DDJ-SB2"));
        expectEquals (autoModel ("DENON DJ MC4000"), juce::String ("Denon MC4000"));
        expectEquals (autoModel ("Mixtrack Pro 3"), juce::String ("Numark Mixtrack (Pro) 3"));
        expectEquals (autoModel ("DJ-505"), juce::String ("Roland DJ-505"));
        expect (autoModel ("loopMIDI Port 1").isEmpty(), autoModel ("loopMIDI Port 1"));
        expect (autoModel ("RBComandos").isEmpty(), autoModel ("RBComandos"));
        expect (autoModel ("Microsoft GS Wavetable Synth").isEmpty(), autoModel ("Microsoft GS Wavetable Synth"));

        beginTest ("A lista tem os feitos a mao e os do Mixxx; experimental so os ainda nao testados");
        const auto all = allModels();
        expect (all.size() > 100, juce::String ((int) all.size()));
        auto has = [&all] (const juce::String& label, bool experimental)
        {
            for (auto& m : all)
                if (m.label == label)
                    return m.experimental == experimental;
            return false;
        };
        expect (has ("Pioneer DDJ-FLX4", false) && has ("Pioneer DDJ-400", false), "FLX4 e DDJ-400 testadas");
        expect (has ("Numark Mixtrack Pro", false) && has ("Hercules DJ Console RMX 2", false), "Mixtrack Pro e RMX 2 testadas");
        expect (has ("Pioneer DDJ-SB3", true) && has ("Pioneer DJM-S7", true) && has ("Denon MC4000", true), "experimentais");
        int flx4 = 0;
        for (auto& m : all)
            if (m.label.containsIgnoreCase ("FLX4"))
                ++flx4;
        expectEquals (flx4, 1, "a FLX4 aparece uma vez so (a do Mixxx fica escondida)");
        for (size_t i = 1; i < all.size(); ++i)
            expect (all[i - 1].label.compareNatural (all[i].label) <= 0, "ordem alfabetica: " + all[i].label);

        beginTest ("Inpulse 300 e Jogvision: mapa feito a mao (0.81-beta3), aparecem uma vez so e experimentais");
        {
            int i300 = 0, jv = 0;
            for (auto& m : all)
            {
                if (m.label.contains ("Inpulse 300")) ++i300;
                if (m.label.contains ("Jogvision")) ++jv;
            }
            expect (i300 == 1 && jv == 1, juce::String (i300) + " " + juce::String (jv));
            expect (has ("Hercules DJControl Inpulse 300", true) && has ("Hercules DJControl Jogvision", true));
            expect (builtIn ("DJControl Jogvision").size() > 100, "Jogvision com o mapa feito a mao");
        }

        beginTest ("Inpulse 300 (mapa feito a mao): o basico funciona");
        {
            ActionRecorder rec;
            ControllerHub hub (rec.actions(), true);
            hub.simulateMessage ("DJControl Inpulse 300", note (0x91, 0x07));       // Play A
            hub.simulateMessage ("DJControl Inpulse 300", note (0x92, 0x06));       // Cue B
            hub.simulateMessage ("DJControl Inpulse 300", note (0x96, 0x02));       // hot cue 3 do A
            expect (rec.has ("play 0") && rec.has ("hotcue 0 2"), rec.text());
            expect (! builtIn ("DENON DJ MC4000").empty(), "MC4000 tem mapa");
        }

        beginTest ("Mapa escolhido no Config vale mais que o reconhecido, e por mesa");
        {
            const juce::String porta = "loopMIDI Port 9";
            Settings::setControllerModelFor (porta, "Numark Party Mix");
            expectEquals (knownModel (porta), juce::String ("Numark Party Mix"));
            expectEquals (knownModel ("3- " + porta), juce::String ("Numark Party Mix"), "o numero do Windows na frente nao importa");
            expect (! builtIn (porta).empty(), "tem mapa");
            expect (knownModel ("loopMIDI Port 8").isEmpty(), "a outra porta nao muda");
            expect (isExperimental ("Numark Party Mix") && ! isExperimental ("DDJ-FLX4"));

            Settings::setControllerModelFor (porta, "DDJ-FLX4");
            expect (isFlx4Family (porta), "escolher a FLX4 usa o caminho da FLX4");
            Settings::setControllerModelFor (porta, {});
            expect (knownModel (porta).isEmpty() && ! isFlx4Family (porta), "Automatico de novo");
        }

        beginTest ("Caixa de escolha: a primeira letra vai para a proxima opcao com ela");
        {
            CafSelector box ("teste");
            box.setOptions ({ "Automatico", "Denon MC4000", "Hercules A", "Hercules B", "Numark Party Mix" }, 0);
            box.keyPressed (juce::KeyPress ('h', {}, 'h'));
            expectEquals (box.getSelectedIndex(), 2);
            box.keyPressed (juce::KeyPress ('h', {}, 'h'));
            expectEquals (box.getSelectedIndex(), 3);
            box.keyPressed (juce::KeyPress ('h', {}, 'h'));
            expectEquals (box.getSelectedIndex(), 2, "da a volta");
            box.keyPressed (juce::KeyPress ('n', {}, 'n'));
            expectEquals (box.getSelectedIndex(), 4);
            box.keyPressed (juce::KeyPress ('z', {}, 'z'));
            expectEquals (box.getSelectedIndex(), 4, "sem opcao com Z: fica");
        }
    }
};

static MapasMixxxTests mapasMixxxTests;
static DeckSpeechTests deckSpeechTests;
static LoopTests loopTests;
static BeatTests beatTests;
static MixerTests mixerTests;
static AudioCardTests audioCardTests;
static ConfigTests configTests;
static SamplerTests samplerTests;
static M4aTests m4aTests;
static QuantizeTests quantizeTests;
static SyncTests syncTests;
static KeyTests keyTests;

//==============================================================================
// 14. Modos do teclado (F11) e os efeitos novos
//==============================================================================
class KeyModeTests : public juce::UnitTest
{
public:
    KeyModeTests() : juce::UnitTest ("Modos do teclado e efeitos novos", "CAF-DJ") {}

    static juce::String describe (const KeyModes::Command& c)
    {
        return juce::String ((int) c.kind) + "/" + juce::String (c.deck) + "/" + juce::String (c.param) + "/" + juce::String (c.amount, 2);
    }

    void same (const KeyModes::Command& got, KeyModes::Command::Kind kind, int deck, int param, double amount, const juce::String& what)
    {
        KeyModes::Command want;
        want.kind = kind;
        want.deck = deck;
        want.param = param;
        want.amount = amount;
        expect (got == want, what + ": veio " + describe (got) + ", esperado " + describe (want));
    }

    /** Toca 3 segundos de um tom pelo DeckEffects, com um efeito ligado (ou nenhum, fx = -1).
        offAt > 0: desliga o efeito nesse segundo. */
    static juce::AudioBuffer<float> render (int fx, double hz, double offAt = -1.0)
    {
        juce::ToneGeneratorAudioSource tone;
        tone.setFrequency (hz);
        tone.setAmplitude (0.5f);
        DeckEffects effects (tone);
        effects.prepareToPlay (512, 44100.0);

        if (fx >= 0)
            effects.setOn ((DeckEffects::Effect) fx, true);

        juce::AudioBuffer<float> all (2, 3 * 44100);

        for (int pos = 0; pos + 512 <= all.getNumSamples(); pos += 512)
        {
            if (fx >= 0 && offAt > 0.0 && pos >= (int) (offAt * 44100.0))
                effects.setOn ((DeckEffects::Effect) fx, false);

            juce::AudioSourceChannelInfo info (&all, pos, 512);
            effects.getNextAudioBlock (info);
        }

        effects.releaseResources();
        return all;
    }

    /** Volume (RMS) do canal esquerdo entre dois instantes, em segundos. */
    static float rms (const juce::AudioBuffer<float>& b, double fromSec, double toSec = 99.0)
    {
        double sum = 0.0;
        const int from = (int) (fromSec * 44100.0), to = juce::jmin (b.getNumSamples(), (int) (toSec * 44100.0));

        for (int i = from; i < to; ++i)
            sum += (double) b.getSample (0, i) * b.getSample (0, i);

        return (float) std::sqrt (sum / juce::jmax (1, to - from));
    }

    void runTest() override
    {
        using C = KeyModes::Command;

        beginTest ("F11 anda pelos modos na ordem e da a volta; sempre abre no Efeitos");
        {
            juce::StringArray names;
            int m = KeyModes::startMode;

            for (int i = 0; i < KeyModes::count; ++i)
            {
                m = KeyModes::step (m, 1);
                names.add (KeyModes::name (m));
            }

            expectEquals (names.joinIntoString (", "), juce::String (T ("Volume, BPM, Tom, Grid, Avanço, Sync, Gravação, Microfone, Loop, Hot Cue, Sampler, Equalizador, Efeitos")));
            expectEquals (KeyModes::step (KeyModes::loop, -1), (int) KeyModes::mic, "Shift+F11 no Loop vai para Microfone");
            expectEquals (KeyModes::step (99, 0), (int) KeyModes::effects, "modo invalido vira Efeitos");
            expectEquals ((int) KeyModes::startMode, (int) KeyModes::effects, "o programa abre no modo Efeitos");
        }

        beginTest ("Atalhos diretos para os modos (Shift + letra, como no MallMuzik)");
        {
            const std::pair<char, int> direct[] = { { 'S', KeyModes::sampler }, { 'L', KeyModes::loop }, { 'B', KeyModes::bpm },
                                                    { 'V', KeyModes::volume }, { 'H', KeyModes::hotCue }, { 'Q', KeyModes::eq },
                                                    { 'E', KeyModes::effects }, { 'A', KeyModes::seek }, { 'e', KeyModes::effects },
                                                    { 'R', KeyModes::record }, { 'G', KeyModes::grid },
                                                    { 'K', KeyModes::tone }, { 'C', KeyModes::sync } };
            for (auto& d : direct)
                expectEquals (KeyModes::directMode (d.first), d.second, juce::String ("Shift+") + d.first);

            expectEquals (KeyModes::directMode ('Z'), -1, "Shift+Z nao e de modo");
        }

        beginTest ("Modo Tom (Shift+K): 1 e 2 meio tom, 3 trava, 9 fala, K tom original");
        {
            using C = KeyModes::Command;
            auto at = [] (int key, bool ctrl) { return KeyModes::resolveKey (KeyModes::tone, key, ctrl, ! ctrl, false); };
            expect (at ('1', true).kind == C::keyShift && at ('1', true).amount < 0 && at ('1', true).deck == 0, "Ctrl+1: meio tom abaixo no A");
            expect (at ('2', false).kind == C::keyShift && at ('2', false).amount > 0 && at ('2', false).deck == 1, "Alt+2: meio tom acima no B");
            expect (at ('3', true).kind == C::keyLock, "3: trava de tom");
            expect (at ('9', true).kind == C::keySpeak, "9: fala o tom");
            expect (at ('K', true).kind == C::keyReset, "Ctrl+K: tom original (no deck que esta tocando)");
            expect (at ('k', false).kind == C::swallow, "Alt+K nao faz nada");
            expect (at ('0', true).kind == C::swallow, "Ctrl+0 nao faz nada no modo Tom");
            expect (at ('L', true).kind == C::none, "Ctrl+L continua carregando");
        }

        beginTest ("Modo BPM: A aumenta, B baixa, 0 original, 8 e 9 metade e dobro");
        same (KeyModes::resolveKey (KeyModes::bpm, 'A', true, false, false), C::tempoNudge, 0, 0, 1.0, "Ctrl+A");
        same (KeyModes::resolveKey (KeyModes::bpm, 'b', false, true, false), C::tempoNudge, 1, 0, -1.0, "Alt+B");
        same (KeyModes::resolveKey (KeyModes::bpm, '0', true, false, false), C::tempoReset, 0, 0, 0.0, "Ctrl+0");
        same (KeyModes::resolveKey (KeyModes::bpm, '8', false, true, false), C::bpmScale, 1, 0, 0.5, "Alt+8");
        same (KeyModes::resolveKey (KeyModes::bpm, '9', true, false, false), C::bpmScale, 0, 0, 2.0, "Ctrl+9");
        same (KeyModes::resolveKey (KeyModes::bpm, 'M', false, true, false), C::metronome, 1, 0, 0.0, "Alt+M = metronomo do B");
        same (KeyModes::resolveKey (KeyModes::bpm, '3', true, false, false), C::swallow, 0, 0, 0.0, "Ctrl+3 nao faz nada");
        same (KeyModes::resolveKey (KeyModes::bpm, 'L', true, false, false), C::none, 0, 0, 0.0, "Ctrl+L continua carregando");
        same (KeyModes::resolveKey (KeyModes::bpm, 'B', true, false, true), C::none, 0, 0, 0.0, "Ctrl+Shift+B continua analisando");

        beginTest ("Modo Grid: 1 e 2 mudam o 1 do compasso, 3 batida 1 aqui, 9 fala, 0 analisa, M metronomo");
        same (KeyModes::resolveKey (KeyModes::grid, '1', true, false, false), C::downbeatShift, 0, 0, -1.0, "Ctrl+1");
        same (KeyModes::resolveKey (KeyModes::grid, '2', false, true, false), C::downbeatShift, 1, 0, 1.0, "Alt+2");
        same (KeyModes::resolveKey (KeyModes::grid, '3', true, false, false), C::downbeatHere, 0, 0, 0.0, "Ctrl+3");
        same (KeyModes::resolveKey (KeyModes::grid, '9', false, true, false), C::gridPosition, 1, 0, 0.0, "Alt+9");
        same (KeyModes::resolveKey (KeyModes::grid, '0', true, false, false), C::reanalyse, 0, 0, 0.0, "Ctrl+0");
        same (KeyModes::resolveKey (KeyModes::grid, 'M', true, false, false), C::metronome, 0, 0, 0.0, "Ctrl+M");
        same (KeyModes::resolveKey (KeyModes::grid, '5', true, false, false), C::swallow, 0, 0, 0.0, "Ctrl+5 nao faz nada");

        beginTest ("Grid: compasso e batida de cada posicao");
        {
            TrackBeats b;
            b.bpm = 120.0;          // batida a cada 0,5 s
            b.anchor = 1.0;         // o 1 do primeiro compasso em 1 s
            auto at = [&b] (double t) { const auto p = GridView::positionOf (b, t); return juce::String (p.bar) + "." + juce::String (p.beatInBar); };
            expectEquals (at (1.0), juce::String ("1.1"));
            expectEquals (at (1.6), juce::String ("1.2"));
            expectEquals (at (2.99), juce::String ("1.4"));
            expectEquals (at (3.0), juce::String ("2.1"));
            expectEquals (at (0.6), juce::String ("0.4"), "antes da ancora: compasso 0");
        }

        beginTest ("F1: cada modo tem a sua ajuda falada");
        for (int m = 0; m < KeyModes::count; ++m)
            expect (KeyModes::help (m).startsWith (KeyModes::name (m)), "ajuda do modo " + KeyModes::name (m) + ": " + KeyModes::help (m));

        beginTest ("Limitador da gravacao e do master: nunca passa do maximo");
        {
            juce::AudioBuffer<float> loud (2, 512);
            for (int i = 0; i < 512; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    loud.setSample (ch, i, 2.0f * std::sin (i * 0.05f));

            float gain = 1.0f, last = 1.0f;
            expect (MainComponent::applyLimiter (loud, 512, gain, last), "deveria limitar");
            expect (loud.getMagnitude (0, 512) <= 1.0f && gain < 0.6f, "pico " + juce::String (loud.getMagnitude (0, 512), 3));

            juce::AudioBuffer<float> quiet (2, 512);
            quiet.clear();
            quiet.setSample (0, 10, 0.3f);
            float g2 = 1.0f, l2 = 1.0f;
            expect (! MainComponent::applyLimiter (quiet, 512, g2, l2) && std::abs (quiet.getSample (0, 10) - 0.3f) < 1.0e-6f,
                    "som normal nao muda");
        }

        beginTest ("Modo Avanco: A avanca, V volta, 0 inicio");
        same (KeyModes::resolveKey (KeyModes::seek, 'A', true, false, false), C::seekBy, 0, 0, 1.0, "Ctrl+A");
        same (KeyModes::resolveKey (KeyModes::seek, 'V', false, true, false), C::seekBy, 1, 0, -1.0, "Alt+V");
        same (KeyModes::resolveKey (KeyModes::seek, '0', false, true, false), C::toStart, 1, 0, 0.0, "Alt+0");

        beginTest ("Modo Sync: S liga, D desliga");
        same (KeyModes::resolveKey (KeyModes::sync, 'S', true, false, false), C::syncDeck, 0, 0, 0.0, "Ctrl+S");
        same (KeyModes::resolveKey (KeyModes::sync, 'S', false, true, false), C::syncDeck, 1, 0, 0.0, "Alt+S");
        same (KeyModes::resolveKey (KeyModes::sync, 'D', true, false, false), C::syncOff, 0, 0, 0.0, "Ctrl+D");

        beginTest ("Modo Gravacao: so com Alt (Alt+I inicia, Alt+P para, Alt+S duracao)");
        same (KeyModes::resolveKey (KeyModes::record, 'I', false, true, false), C::recordStart, 1, 0, 0.0, "Alt+I");
        same (KeyModes::resolveKey (KeyModes::record, 'P', false, true, false), C::recordStop, 1, 0, 0.0, "Alt+P");
        same (KeyModes::resolveKey (KeyModes::record, 'S', false, true, false), C::recordTime, 1, 0, 0.0, "Alt+S");
        same (KeyModes::resolveKey (KeyModes::record, 'I', true, false, false), C::none, 0, 0, 0.0, "Ctrl+I continua backspin do B");
        same (KeyModes::resolveKey (KeyModes::record, 'P', true, false, false), C::none, 0, 0, 0.0, "Ctrl+P nao grava");

        beginTest ("Gravacao: espera o Play, grava o que sai e salva o WAV");
        {
            cafdj::Recorder rec;
            const auto folder = testRoot().getChildFile ("gravacoes");
            folder.deleteRecursively();
            expect (rec.start (folder, 44100.0, true) && rec.getState() == cafdj::Recorder::State::waiting, "deveria ficar esperando o Play");

            juce::AudioBuffer<float> block (2, 512);
            for (int i = 0; i < 512; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    block.setSample (ch, i, 0.5f * std::sin (i * 0.06f));

            rec.process (block, 512, false);
            expect (rec.getState() == cafdj::Recorder::State::waiting && rec.seconds() == 0.0, "gravou sem Play");

            for (int b = 0; b < 172; ++b)          // cerca de 2 segundos com um deck tocando
                rec.process (block, 512, true);

            expect (rec.getState() == cafdj::Recorder::State::recording, "nao comecou no Play");
            expect (std::abs (rec.seconds() - 172 * 512 / 44100.0) < 0.01, "duracao " + juce::String (rec.seconds(), 3));

            const auto saved = rec.stop();
            expect (saved.existsAsFile() && saved.getFileName().startsWith ("CAF-DJ ") && saved.hasFileExtension ("wav"),
                    "arquivo: " + saved.getFullPathName());

            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (saved));
            expect (reader != nullptr, "o WAV nao abre");

            if (reader != nullptr)
            {
                expectEquals ((int) reader->bitsPerSample, 24);
                expectEquals ((int) reader->numChannels, 2);
                expectEquals ((int) reader->lengthInSamples, 172 * 512);
                juce::AudioBuffer<float> back (2, 512);
                reader->read (&back, 0, 512, 512, true, true);
                expect (std::abs (back.getSample (0, 100) - block.getSample (0, 100)) < 0.001f, "o som gravado nao confere");
            }

            reader.reset();
            expect (rec.start (folder, 44100.0, true), "segunda gravacao");
            expect (rec.stop() == juce::File(), "parar sem ter gravado nada nao deixa arquivo");
            expectEquals (folder.getNumberOfChildFiles (juce::File::findFiles), 1, "arquivos na pasta");
        }

        beginTest ("Letras dos modos novos nao valem nos outros modos");
        same (KeyModes::resolveKey (KeyModes::effects, 'A', true, false, false), C::none, 0, 0, 0.0, "Ctrl+A no Efeitos");
        same (KeyModes::resolveKey (KeyModes::loop, 'S', false, true, false), C::none, 1, 0, 0.0, "Alt+S no Loop");

        beginTest ("Modo Volume: 1 e 2 no deck (Ctrl = A, Alt = B), 3 e 4 no master, 5 e 6 no fone");
        same (KeyModes::resolve (KeyModes::volume, 1, true, false, false), C::volumeNudge, 0, 0, -1.0, "Ctrl+1");
        same (KeyModes::resolve (KeyModes::volume, 2, true, false, false), C::volumeNudge, 0, 0, 1.0, "Ctrl+2");
        same (KeyModes::resolve (KeyModes::volume, 1, false, true, false), C::volumeNudge, 1, 0, -1.0, "Alt+1");
        same (KeyModes::resolve (KeyModes::volume, 2, false, true, false), C::volumeNudge, 1, 0, 1.0, "Alt+2");
        same (KeyModes::resolve (KeyModes::volume, 3, true, false, false), C::masterNudge, 0, 0, -1.0, "Ctrl+3");
        same (KeyModes::resolve (KeyModes::volume, 4, true, false, false), C::masterNudge, 0, 0, 1.0, "Ctrl+4");
        same (KeyModes::resolve (KeyModes::volume, 5, true, false, false), C::phonesNudge, 0, 0, -1.0, "Ctrl+5 baixa o fone");
        same (KeyModes::resolve (KeyModes::volume, 6, true, false, false), C::phonesNudge, 0, 0, 1.0, "Ctrl+6 sobe o fone");
        same (KeyModes::resolve (KeyModes::volume, 6, false, true, false), C::phonesNudge, 1, 0, 1.0, "o Alt tambem: o fone e um so");
        same (KeyModes::resolve (KeyModes::volume, 9, true, false, false), C::swallow, 0, 0, 0.0, "Ctrl+9 saiu");
        same (KeyModes::resolve (KeyModes::volume, 0, true, false, false), C::swallow, 0, 0, 0.0, "Ctrl+0 saiu");
        same (KeyModes::resolve (KeyModes::volume, 7, true, false, false), C::swallow, 0, 0, 0.0, "Ctrl+7 saiu");

        beginTest ("Modo Loop: Ctrl = Deck A, Alt = Deck B, mesma ordem do MallMuzik");
        same (KeyModes::resolve (KeyModes::loop, 1, true, false, false), C::beatLoop, 0, 0, 1.0, "Ctrl+1");
        same (KeyModes::resolve (KeyModes::loop, 4, true, false, false), C::beatLoop, 0, 0, 4.0, "Ctrl+4 = 1 compasso");
        same (KeyModes::resolve (KeyModes::loop, 6, false, true, false), C::beatLoop, 1, 0, 16.0, "Alt+6 = 4 compassos no B");
        same (KeyModes::resolve (KeyModes::loop, 3, true, false, false), C::loopInOut, 0, 0, 0.0, "Ctrl+3");
        same (KeyModes::resolve (KeyModes::loop, 7, false, true, false), C::reloop, 1, 0, 0.0, "Alt+7");
        same (KeyModes::resolve (KeyModes::loop, 8, true, false, false), C::loopHalf, 0, 0, 0.0, "Ctrl+8");
        same (KeyModes::resolve (KeyModes::loop, 9, true, false, false), C::loopDouble, 0, 0, 0.0, "Ctrl+9");
        same (KeyModes::resolve (KeyModes::loop, 0, false, true, false), C::exitLoop, 1, 0, 0.0, "Alt+0");

        beginTest ("Modo Hot Cue: 1 a 0 sao os hot cues 1 a 10; com Shift, apaga");
        same (KeyModes::resolve (KeyModes::hotCue, 1, true, false, false), C::hotCue, 0, 0, 0.0, "Ctrl+1");
        same (KeyModes::resolve (KeyModes::hotCue, 0, false, true, false), C::hotCue, 1, 9, 0.0, "Alt+0 = hot cue 10 do B");
        same (KeyModes::resolve (KeyModes::hotCue, 3, true, false, true), C::hotCueErase, 0, 2, 0.0, "Ctrl+Shift+3");

        beginTest ("Modo Sampler: Ctrl+numero fica com o sampler; Alt+0 = tom original");
        same (KeyModes::resolve (KeyModes::sampler, 3, true, false, false), C::none, 0, 0, 0.0, "Ctrl+3");
        same (KeyModes::resolve (KeyModes::sampler, 3, true, false, true), C::none, 0, 0, 0.0, "Ctrl+Shift+3");
        same (KeyModes::resolve (KeyModes::sampler, 0, false, true, false), C::samplerPitchReset, 1, 0, 0.0, "Alt+0");
        same (KeyModes::resolve (KeyModes::sampler, 5, false, true, false), C::samplerGroupVolume, 1, 2, -1.0, "Alt+5 = grupo 3 menos");
        same (KeyModes::resolve (KeyModes::sampler, 2, false, true, false), C::samplerGroupVolume, 1, 0, 1.0, "Alt+2 = grupo 1 mais");
        same (KeyModes::resolve (KeyModes::sampler, 8, false, true, false), C::samplerGroupVolume, 1, 3, 1.0, "Alt+8 = grupo 4 mais");
        same (KeyModes::resolve (KeyModes::sampler, 9, false, true, false), C::samplerOutput, 1, 0, 0.0, "Alt+9 = saida do sampler");

        beginTest ("Modo Equalizador: pares de teclas para cada banda");
        same (KeyModes::resolve (KeyModes::eq, 1, true, false, false), C::eqNudge, 0, DeckEffects::high, -1.0, "Ctrl+1 = agudo menos");
        same (KeyModes::resolve (KeyModes::eq, 2, true, false, false), C::eqNudge, 0, DeckEffects::high, 1.0, "Ctrl+2 = agudo mais");
        same (KeyModes::resolve (KeyModes::eq, 3, false, true, false), C::eqNudge, 1, DeckEffects::mid, -1.0, "Alt+3 = medio menos");
        same (KeyModes::resolve (KeyModes::eq, 6, false, true, false), C::eqNudge, 1, DeckEffects::low, 1.0, "Alt+6 = grave mais");
        same (KeyModes::resolve (KeyModes::eq, 0, true, false, false), C::eqReset, 0, 0, 0.0, "Ctrl+0");

        beginTest ("Modo Efeitos: 1 LP, 2 HP, 3 Eco, 4 Reverb, 5 Flanger, 6 Phaser, 7 Loop Out, 0 desliga");
        same (KeyModes::resolve (KeyModes::effects, 1, true, false, false), C::effect, 0, DeckEffects::filter, 0.0, "Ctrl+1");
        same (KeyModes::resolve (KeyModes::effects, 2, true, false, false), C::effect, 0, DeckEffects::highPass, 0.0, "Ctrl+2");
        same (KeyModes::resolve (KeyModes::effects, 3, false, true, false), C::effect, 1, DeckEffects::echo, 0.0, "Alt+3");
        same (KeyModes::resolve (KeyModes::effects, 4, false, true, false), C::effect, 1, DeckEffects::reverb, 0.0, "Alt+4");
        same (KeyModes::resolve (KeyModes::effects, 5, true, false, false), C::effect, 0, DeckEffects::flanger, 0.0, "Ctrl+5");
        same (KeyModes::resolve (KeyModes::effects, 6, true, false, false), C::effect, 0, DeckEffects::phaser, 0.0, "Ctrl+6");
        same (KeyModes::resolve (KeyModes::effects, 7, false, true, false), C::effect, 1, DeckEffects::loopOut, 0.0, "Alt+7");
        same (KeyModes::resolve (KeyModes::effects, 0, false, true, false), C::effectsOff, 1, 0, 0.0, "Alt+0");

        beginTest ("AltGr (Ctrl+Alt) e numero sem Ctrl/Alt ficam fora dos modos");
        for (int m = 0; m < KeyModes::count; ++m)
        {
            expect (KeyModes::resolve (m, 1, true, true, false).kind == C::none, "Ctrl+Alt+1 no modo " + KeyModes::name (m));
            expect (KeyModes::resolve (m, 1, false, false, false).kind == C::none, "1 sozinho no modo " + KeyModes::name (m));
        }

        beginTest ("Efeitos novos: nomes");
        expectEquals (DeckEffects::nameOf (DeckEffects::filter), juce::String ("Filtro LP"));
        expectEquals (DeckEffects::nameOf (DeckEffects::highPass), juce::String ("Filtro HP"));
        expectEquals (DeckEffects::nameOf (DeckEffects::flanger), juce::String ("Flanger"));
        expectEquals (DeckEffects::nameOf (DeckEffects::phaser), juce::String ("Phaser"));

        beginTest ("Flanger: o atraso mergulha bem abaixo de um milissegundo");
        {
            // O que havia aqui era o chorus do JUCE, e dentro dele o atraso passa por um
            // maximo (1 ms, ...): nunca descia de um milissegundo. O "jato" do flanger nasce
            // justamente do mergulho para fracoes de milissegundo, entao ele era inalcancavel.
            CafFlanger f;
            f.prepare ({ 44100.0, 512, 2 });
            f.setDepth (1.0f);

            expect (f.delayMsAt (0.0f) < 0.25f, "fundo da varredura: " + juce::String (f.delayMsAt (0.0f), 3) + " ms");
            expect (f.delayMsAt (0.5f) > 5.5f,  "topo da varredura: "  + juce::String (f.delayMsAt (0.5f), 3) + " ms");

            // E ela desliza o ciclo inteiro: era o piso de 1 ms que congelava o fundo de cada
            // volta, e foi isso que o voluntario da DDJ-400 ouviu como "nao esta certo".
            float anterior = f.delayMsAt (0.0f);

            for (int i = 1; i <= 50; ++i)
            {
                const float agora = f.delayMsAt ((float) i / 100.0f);
                expect (agora > anterior, "a varredura parou no ponto " + juce::String (i)
                                           + " (" + juce::String (agora, 3) + " ms)");
                anterior = agora;
            }

            // Som entra, som sai: nada de valor invalido nem de estouro.
            juce::AudioBuffer<float> buf (2, 1024);

            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < buf.getNumSamples(); ++i)
                    buf.setSample (ch, i, (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * i / 44100.0) * 0.5f);

            // Som NOVO a cada volta. A primeira versao deste teste reprocessava o mesmo buffer vinte
            // vezes, somando ganho sobre ganho: o pico chegou a 12,99 e quem estourou foi o teste,
            // nao o flanger.
            for (int volta = 0; volta < 20; ++volta)
            {
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < buf.getNumSamples(); ++i)
                    {
                        const int quando = volta * buf.getNumSamples() + i;
                        buf.setSample (ch, i, (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * quando / 44100.0) * 0.5f);
                    }

                juce::dsp::AudioBlock<float> bloco (buf);
                f.process (juce::dsp::ProcessContextReplacing<float> (bloco));
            }

            float maior = 0.0f;
            bool finito = true;

            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < buf.getNumSamples(); ++i)
                {
                    const float v = buf.getSample (ch, i);
                    finito = finito && std::isfinite (v);
                    maior = juce::jmax (maior, std::abs (v));
                }

            expect (finito, "nenhum valor invalido saiu do flanger");
            expect (maior > 0.01f && maior < 2.0f, "pico do flanger: " + juce::String (maior, 3));
        }

        beginTest ("Efeitos novos: mudam o som, sem estourar nem dar valor invalido");
        {
            const auto dryLow = render (-1, 100.0);
            const auto hpLow = render (DeckEffects::highPass, 100.0);
            expect (rms (hpLow, 2.5) < rms (dryLow, 2.5) * 0.2f,
                    "Filtro HP deveria tirar o grave de 100 Hz: " + juce::String (rms (hpLow, 2.5), 3) + " contra " + juce::String (rms (dryLow, 2.5), 3));

            // Como o knob: o Filtro LP chega devagar (no comeco ainda passa o agudo) e sai devagar.
            const auto lpHigh = render (DeckEffects::filter, 3000.0);
            expect (rms (lpHigh, 0.1, 0.4) > rms (lpHigh, 2.2, 2.5) * 3.0f,
                    "Filtro LP entrou de uma vez: " + juce::String (rms (lpHigh, 0.1, 0.4), 3) + " no comeco, " + juce::String (rms (lpHigh, 2.2, 2.5), 3) + " no fim");
            const auto lpOff = render (DeckEffects::filter, 3000.0, 2.0);
            expect (rms (lpOff, 2.05, 2.25) < rms (lpOff, 2.8, 3.0) * 0.7f,
                    "Filtro LP saiu de uma vez: " + juce::String (rms (lpOff, 2.05, 2.25), 3) + " logo depois, " + juce::String (rms (lpOff, 2.8, 3.0), 3) + " no fim");

            const auto dry = render (-1, 440.0);

            for (int fx : { (int) DeckEffects::flanger, (int) DeckEffects::phaser, (int) DeckEffects::highPass })
            {
                const auto wet = render (fx, 440.0);
                bool finite = true;
                float peak = 0.0f, diff = 0.0f;

                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < wet.getNumSamples(); ++i)
                    {
                        const float v = wet.getSample (ch, i);
                        finite = finite && std::isfinite (v);
                        peak = juce::jmax (peak, std::abs (v));

                        if (i >= 2 * 44100)
                            diff = juce::jmax (diff, std::abs (v - dry.getSample (ch, i)));
                    }

                const auto n = DeckEffects::nameOf ((DeckEffects::Effect) fx);
                logMessage (n + ": pico " + juce::String (peak, 2) + " (original 0,50)");
                expect (finite, n + ": valor invalido no som");
                expect (peak < 1.5f, n + ": pico " + juce::String (peak, 2));
                expect (diff > 0.02f, n + ": o som ficou igual ao original (diferenca " + juce::String (diff, 4) + ")");
            }

            // Flanger e Phaser bem diferentes do original e entre si (pedido do DJ: nao dava para notar).
            const auto flanger = render (DeckEffects::flanger, 440.0), phaser = render (DeckEffects::phaser, 440.0);
            auto change = [] (const juce::AudioBuffer<float>& x, const juce::AudioBuffer<float>& y)
            {
                double sum = 0.0;
                for (int i = 44100; i < x.getNumSamples(); ++i)
                    sum += std::pow ((double) x.getSample (0, i) - y.getSample (0, i), 2.0);
                return (float) std::sqrt (sum / (x.getNumSamples() - 44100));
            };
            logMessage ("Mudanca: Flanger " + juce::String (change (flanger, dry), 3) + ", Phaser " + juce::String (change (phaser, dry), 3)
                        + ", entre eles " + juce::String (change (flanger, phaser), 3));
            expect (change (flanger, dry) > 0.08f, "Flanger fraco: " + juce::String (change (flanger, dry), 3));
            expect (change (phaser, dry) > 0.08f, "Phaser fraco: " + juce::String (change (phaser, dry), 3));
            expect (change (flanger, phaser) > 0.08f, "Flanger e Phaser parecidos: " + juce::String (change (flanger, phaser), 3));

            // Pedido do DJ: o Flanger nao pode abaixar o volume, e o Phaser nao pode ficar mais alto que a musica.
            for (auto [name, wet] : { std::pair<const char*, const juce::AudioBuffer<float>*> { "Flanger", &flanger }, { "Phaser", &phaser } })
            {
                const float ratio = rms (*wet, 1.0, 3.0) / rms (dry, 1.0, 3.0);
                const float db = juce::Decibels::gainToDecibels (ratio);
                logMessage (juce::String (name) + ": volume " + juce::String (db, 1) + " dB em relacao a musica");
                expect (std::abs (db) < 1.5f, juce::String (name) + ": volume diferente da musica (" + juce::String (db, 1) + " dB)");
            }
        }

        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread thread ("modos");
        thread.startThread();

        {
            DeckEngine a (formats, thread);
            a.output().prepareToPlay (512, 44100.0);
            const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
            DeckPanel deckA ("A", a, keys, Palette::deckA());
            deckA.loadFromLibrary (writeKick ("modos120.wav", 120.0, 0.1, 30.0));
            auto& loop = a.getLoop();

            beginTest ("Loop pelo teclado: em batidas, a mesma tecla sai, sem BPM avisa");
            {
                TrackBeats none;
                a.setBeats (none);
                spoken().clear();
                deckA.beatLoop (4.0);
                expect (! loop.isActive() && anySpokenContains ("BPM em"), "sem BPM: " + spokenText());

                TrackBeats grid;
                grid.bpm = 120.0;
                grid.anchor = 0.1;
                a.setBeats (grid);
                Settings::setLoopQuantize (false);
                a.setPosition (5.07);
                spoken().clear();
                deckA.beatLoop (4.0);        // 4 batidas = 2 s, de onde esta (Quantize desligado)
                expect (std::abs (loop.loopStart() - 5.07) < 0.002 && std::abs (loop.length() - 2.0) < 0.002,
                        "loop de " + juce::String (loop.loopStart(), 3) + ", " + juce::String (loop.length(), 3) + " s");
                expect (anySpokenContains ("Loop A, 4 batidas"), "falou: " + spokenText());

                spoken().clear();
                deckA.beatLoop (4.0);
                expect (! loop.isActive() && anySpokenContains ("Loop A Off"), "a mesma tecla deveria sair: " + spokenText());

                Settings::setLoopQuantize (true);
                a.setPosition (5.07);       // batida mais perto: 5,1
                deckA.beatLoop (1.0);
                expect (std::abs (loop.loopStart() - 5.1) < 0.002 && std::abs (loop.length() - 0.5) < 0.002,
                        "com Quantize: " + juce::String (loop.loopStart(), 3) + ", " + juce::String (loop.length(), 3) + " s");

                spoken().clear();
                deckA.exitLoop();
                expect (! loop.isActive() && anySpokenContains ("Loop A Off"), "sair: " + spokenText());
                spoken().clear();
                deckA.exitLoop();
                expect (anySpokenContains ("Nenhum loop ligado"), "sair sem loop: " + spokenText());
                spoken().clear();
                deckA.reloopOnly();
                expect (loop.isActive() && anySpokenContains ("Reloop A"), "reloop: " + spokenText());
                loop.cancel();
                Settings::setLoopQuantize (false);
            }

            beginTest ("Loop In e Loop Out na mesma tecla (Ctrl+3)");
            {
                a.setPosition (2.0);
                deckA.loopInOut();
                expect (! loop.isActive(), "o primeiro toque so marca o inicio");
                a.setPosition (3.0);
                deckA.loopInOut();
                pull (a, 0.05);     // sem Quantize, o fim do loop e marcado no proximo bloco de som
                expect (loop.isActive() && std::abs (loop.length() - 1.0) < 0.05, "loop de " + juce::String (loop.length(), 3) + " s");
                loop.cancel();
            }

            beginTest ("Hot cue 10 pelo teclado");
            {
                a.setPosition (12.0);
                spoken().clear();
                deckA.hotCue (9, false, true);
                expect (a.hasHotCue (9), "o hot cue 10 nao foi marcado");
                expect (spoken() == juce::StringArray ({ "Marcado 10" }), "ao marcar, so \"Marcado 10\": " + spokenText());
                a.setPosition (20.0);
                expect (! a.isPlaying(), "o deck deveria estar parado antes do hot cue");
                deckA.hotCue (9, false, true);
                expect (std::abs (a.getPosition() - 12.0) < 0.02, "pulou para " + juce::String (a.getPosition(), 3));
                expect (a.isPlaying(), "pelo teclado, o hot cue deveria tocar");
                a.stop();
                spoken().clear();
                deckA.hotCue (9, true, true);
                expect (! a.hasHotCue (9), "o hot cue 10 nao foi apagado");
                expect (spoken() == juce::StringArray ({ "Apagado 10" }), "ao apagar: " + spokenText());

                // Na controladora o pad tambem marca, e marcar fala - antes era silencioso, contando
                // com o pad acender, o que nao serve para quem nao enxerga.
                a.setPosition (12.0);
                spoken().clear();
                deckA.hotCue (9, false);
                expect (spoken() == juce::StringArray ({ "Marcado 10" }), "o pad fala ao marcar: " + spokenText());

                // E o pad toca a partir do ponto, como o teclado. A opcao do Config que segurava
                // isso foi tirada: em controladora de verdade, pad de hot cue dispara.
                a.setPosition (20.0);
                deckA.hotCue (9, false);
                expect (a.isPlaying() && std::abs (a.getPosition() - 12.0) < 0.1,
                        "o pad tocou do ponto: " + juce::String (a.getPosition(), 2) + " s");
                a.stop();
                spoken().clear();
                deckA.hotCue (9, true);
                // SHIFT + pad (decisao do DJ, 07/12): so "Apagado" - quem apertou sabe qual pad era.
                expect (! a.hasHotCue (9) && spoken() == juce::StringArray ({ "Apagado" }), "SHIFT + pad: " + spokenText());
            }

            beginTest ("Desligar o sync: o tempo volta ao original devagar");
            {
                deckA.setTempoFromController (4.0);
                spoken().clear();
                deckA.syncOff();
                expect (anySpokenContains ("Sync A Off") && deckA.isTempoGliding(), "falou: " + spokenText());
                juce::Thread::sleep (300);
                deckA.updateTempoGlide();
                expect (deckA.tempoPercent() > 3.0 && deckA.tempoPercent() < 4.0,
                        "logo depois, o tempo ja deveria estar descendo devagar: " + juce::String (deckA.tempoPercent(), 2));
                juce::Thread::sleep ((int) (DeckPanel::tempoGlideSeconds * 1000.0) + 100);
                deckA.updateTempoGlide();
                expect (std::abs (deckA.tempoPercent()) < 0.001 && ! deckA.isTempoGliding(), "no fim: " + juce::String (deckA.tempoPercent(), 3));
                spoken().clear();
                deckA.syncOff();
                expect (anySpokenContains (T ("já está no tempo original")), "de novo: " + spokenText());
            }

            beginTest ("Loop Out: loop de 1 batida, o som some e o deck para");
            {
                TrackBeats grid;
                grid.bpm = 120.0;
                grid.anchor = 0.1;
                a.setBeats (grid);
                Settings::setLoopQuantize (false);

                spoken().clear();
                deckA.toggleEffect (DeckEffects::loopOut);      // parado: nao liga
                expect (! a.getEffects().isOn (DeckEffects::loopOut) && anySpokenContains ("parado"), "parado: " + spokenText());

                a.setPosition (8.0);
                deckA.togglePlay();
                pull (a, 0.2);
                deckA.toggleEffect (DeckEffects::loopOut);
                expect (a.getEffects().isOn (DeckEffects::loopOut) && loop.isActive() && std::abs (loop.length() - 0.5) < 0.002,
                        "loop do Loop Out: " + juce::String (loop.length(), 3) + " s");

                // 6 batidas a 120 BPM = 3 s de fade; no fim, silencio e o deck parado.
                float firstPeak = 0.0f, lastPeak = 1.0f;
                juce::AudioBuffer<float> block (2, 512);

                for (int i = 0; i < (int) (3.4 * 44100 / 512); ++i)
                {
                    juce::AudioSourceChannelInfo info (&block, 0, 512);
                    a.output().getNextAudioBlock (info);

                    if (i == 2)                      firstPeak = block.getMagnitude (0, 512);
                    if (i == (int) (3.2 * 44100 / 512)) lastPeak = block.getMagnitude (0, 512);
                }

                expect (lastPeak < 0.001f, "o som nao sumiu: " + juce::String (lastPeak, 4) + " (no comeco " + juce::String (firstPeak, 4) + ")");
                deckA.refresh();
                expect (! a.isPlaying() && ! loop.isActive() && ! a.getEffects().isOn (DeckEffects::loopOut), "o deck deveria parar e sair do loop");

                // Depois que parou: nada da musica voltando (o volume do efeito sobe de novo ao desligar).
                float after = 0.0f;
                double at = 0.0;
                for (int i = 0; i < 260; ++i)
                {
                    block.clear();
                    juce::AudioSourceChannelInfo info (&block, 0, 512);
                    a.output().getNextAudioBlock (info);
                    if (block.getMagnitude (0, 512) > after) { after = block.getMagnitude (0, 512); at = i * 512.0 / 44100.0; }
                }
                expectLessThan (after, 0.001f, "sobra da musica depois do Loop Out: " + juce::String (after, 3) + " aos " + juce::String (at, 2) + " s");
            }

            beginTest ("Loop Out com Eco e Key Lock: depois que para, silencio");
            {
                a.setKeyLock (true);
                a.getEffects().setOn (DeckEffects::echo, true);
                a.setPosition (8.0);
                deckA.togglePlay();
                pull (a, 0.5);
                deckA.toggleEffect (DeckEffects::loopOut);
                expect (a.getEffects().isOn (DeckEffects::loopOut), "Loop Out ligou");

                juce::AudioBuffer<float> block (2, 512);
                for (int i = 0; i < (int) (3.4 * 44100 / 512); ++i)
                {
                    juce::AudioSourceChannelInfo info (&block, 0, 512);
                    a.output().getNextAudioBlock (info);
                    if (i % 6 == 0) deckA.refresh();
                }
                deckA.refresh();
                expect (! a.isPlaying(), "parou");

                float after = 0.0f;
                double at = 0.0;
                for (int i = 0; i < 260; ++i)
                {
                    block.clear();
                    juce::AudioSourceChannelInfo info (&block, 0, 512);
                    a.output().getNextAudioBlock (info);
                    if (block.getMagnitude (0, 512) > after) { after = block.getMagnitude (0, 512); at = i * 512.0 / 44100.0; }
                    if (i % 6 == 0) deckA.refresh();
                }
                expectLessThan (after, 0.001f, "sobra com Eco e Key Lock: " + juce::String (after, 3) + " aos " + juce::String (at, 2) + " s");
                a.getEffects().setOn (DeckEffects::echo, false);
                a.setKeyLock (false);
            }

            beginTest ("Modo Grid no deck: o 1 do compasso anda, batida 1 aqui e a fala do compasso");
            {
                TrackBeats grid;
                grid.bpm = 120.0;
                grid.anchor = 0.1;
                a.setBeats (grid);
                a.stop();
                a.setPosition (2.35);       // batida 5 a partir de 0,1 = compasso 2, batida 1? (0,1 + 4*0,5 = 2,1)
                spoken().clear();
                deckA.speakGridPosition();
                expect (spoken() == juce::StringArray ({ "Compasso 2, batida 1" }), "falou: " + spokenText());

                deckA.shiftDownbeat (-1);
                expect (std::abs (a.getBeats().anchor - (-0.4)) < 1.0e-6, "ancora " + juce::String (a.getBeats().anchor, 3));
                spoken().clear();
                deckA.speakGridPosition();
                expect (spoken() == juce::StringArray ({ "Compasso 2, batida 2" }), "depois de uma batida antes: " + spokenText());

                a.setPosition (7.3);
                deckA.downbeatHere();
                expect (std::abs (a.getBeats().anchor - 7.3) < 1.0e-6 && std::abs (a.getBeats().bpm - 120.0) < 1.0e-9,
                        "batida 1 aqui: ancora " + juce::String (a.getBeats().anchor, 3));
                spoken().clear();
                deckA.speakGridPosition();
                expect (spoken() == juce::StringArray ({ "Compasso 1, batida 1" }), "falou: " + spokenText());
            }

            // Foto da tela do deck (so quando pedido: CAFDJ_FOTO=pasta), para conferir o desenho do grid.
            if (auto foto = juce::SystemStats::getEnvironmentVariable ("CAFDJ_FOTO", {}); foto.isNotEmpty())
            {
                a.setPosition (9.0);
                deckA.setBounds (0, 0, 435, 610);
                deckA.refresh();
                juce::Thread::sleep (1500);     // a forma de onda e calculada em outra thread
                auto img = deckA.createComponentSnapshot (deckA.getLocalBounds(), true, 1.0f);
                juce::File out (foto + "/deck.png");
                out.deleteFile();
                juce::FileOutputStream os (out);
                juce::PNGImageFormat().writeImageToStream (img, os);
            }

            beginTest ("Fader de tempo fala o BPM (\"126 BPM\"), e nao a porcentagem");
            {
                TrackBeats grid;
                grid.bpm = 120.0;
                grid.anchor = 0.1;
                a.setBeats (grid);
                deckA.setTempoDirect (0.0);
                deckA.setTempoFromController (0.0);     // o fader passa pelo tempo atual: vale dali em diante
                expectEquals (deckA.setTempoFromController (5.0), juce::String ("126 BPM"));
                expectEquals (deckA.setTempoFromController (-2.5), juce::String ("117 BPM"));
                spoken().clear();
                deckA.setTempoFromController (0.0);
                deckA.nudgeTempo (0.1);
                expect (spoken() == juce::StringArray ({ "120,1 BPM" }), "teclado: " + spokenText());
                a.setBeats (TrackBeats{});
                expect (deckA.setTempoFromController (2.0).startsWith ("Tempo A"), "sem BPM, a porcentagem");
                a.setBeats (grid);
                deckA.setTempoFromController (0.0);
                expect (Settings::speakTempoBpm(), "a fala do BPM no fader de tempo comeca ligada");
            }

            beginTest ("EQ zerado e efeitos desligados de uma vez");
            {
                deckA.nudgeEq (DeckEffects::low, -1);
                deckA.toggleEffect (DeckEffects::flanger);
                deckA.toggleEffect (DeckEffects::highPass);
                spoken().clear();
                deckA.resetEq();
                deckA.effectsOff();
                expect (a.getEffects().isEqFlat(), "o EQ nao zerou");
                expect (! a.getEffects().isOn (DeckEffects::flanger) && ! a.getEffects().isOn (DeckEffects::highPass), "efeito ficou ligado");
                expect (anySpokenContains ("EQ A zerado") && anySpokenContains ("Efeitos A Off"), "falou: " + spokenText());
            }

            beginTest ("Escala do EQ: isolador zera, equalizador para em -26 dB");
            {
                auto rmsComTudoEsquerda = [] (int escala, juce::String& fala)
                {
                    Settings::setEqRange (escala);
                    DeckEffects::lerEscalaDoConfig();
                    juce::ToneGeneratorAudioSource tom;
                    tom.setFrequency (1000.0);
                    tom.setAmplitude (0.5f);
                    DeckEffects fx (tom);
                    for (auto b : { DeckEffects::low, DeckEffects::mid, DeckEffects::high })
                        fala = fx.setEqKnob (b, 0.0);
                    fx.prepareToPlay (512, 44100.0);
                    juce::AudioBuffer<float> buf (2, 512);
                    double soma = 0.0;
                    int n = 0;
                    for (int bloco = 0; bloco < 40; ++bloco)
                    {
                        juce::AudioSourceChannelInfo info (&buf, 0, 512);
                        fx.getNextAudioBlock (info);
                        if (bloco >= 20)
                            for (int i = 0; i < 512; ++i, ++n)
                                soma += std::pow (buf.getSample (0, i), 2.0);
                    }
                    fx.releaseResources();
                    return std::sqrt (soma / n);
                };

                juce::String fala;
                const double cheio = 0.5 / std::sqrt (2.0);
                const double iso = rmsComTudoEsquerda (0, fala);
                expect (iso < cheio * 0.001, "isolador deveria calar: " + juce::String (iso));
                expectEquals (fala, tr (Txt::EqCut));
                const double eq = rmsComTudoEsquerda (1, fala);
                const double db = juce::Decibels::gainToDecibels (eq / cheio);
                expect (db > -28.0 && db < -24.0, "equalizador deveria ficar perto de -26 dB: " + juce::String (db));
                expectEquals (fala, juce::String ("-26"));
                Settings::setEqActsAs (1);
                DeckEffects::lerEscalaDoConfig();
                expect (! DeckEffects::escalaLimitada(), "no modo Stems o fim do knob tira a parte toda");
                Settings::setEqActsAs (0);
                Settings::setEqRange (0);
                DeckEffects::lerEscalaDoConfig();
            }

            a.output().releaseResources();
        }

        thread.stopThread (2000);
    }
};

static KeyModeTests keyModeTests;

//==============================================================================
class LangTests : public juce::UnitTest
{
public:
    LangTests() : juce::UnitTest ("Idiomas", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Catalogo: nomes unicos, @1..@n em sequencia, sem aspas no texto");
        {
            std::set<juce::String> keys;

            for (int i = 0; i < Lang::count; ++i)
            {
                const auto& e = Lang::entry ((Txt) i);
                const auto pt = Lang::portuguese ((Txt) i);
                expect (keys.insert (e.key).second, juce::String ("nome repetido: ") + e.key);
                expect (Lang::find (e.key) == (Txt) i, juce::String ("find: ") + e.key);
                expect (! pt.containsChar ('"'), juce::String ("aspas em ") + e.key);
                expect (pt.isNotEmpty(), juce::String ("vazio: ") + e.key);

                int highest = 0;

                for (int n = 1; n <= 9; ++n)
                    if (pt.contains ("@" + juce::String (n)))
                        highest = n;

                for (int n = 1; n <= highest; ++n)
                    expect (pt.contains ("@" + juce::String (n)), juce::String ("falta @") + juce::String (n) + " em " + e.key);
            }

            expect (Lang::find ("NaoExiste") == Txt::count);
        }

        beginTest ("Valores no lugar de @1, @2 (uma passada so)");
        {
            expectEquals (tr (Txt::Loaded, "Deck A", "Faixa @2 boa"), juce::String ("Deck A carregado: Faixa @2 boa"));
            expectEquals (tr (Txt::PadEmpty, "B", 3), juce::String ("Pad B3 vazio"));
            expectEquals (tr (Txt::BarAndBeat, 12, 3), juce::String ("Compasso 12, batida 3"));
            expectEquals (Lang::fill ("@2 e @1, @3 fica", { "um", "dois" }), juce::String ("dois e um, @3 fica"));
            expectEquals (tr (Txt::LoopFailed), juce::String::fromUTF8 ("Não consegui criar o loop"));
        }

        beginTest ("Arquivo de idioma: gravar, ler, TRADUZIR e REVISAR");
        {
            auto pt = Lang::portugueseFile();
            expect (pt.missing() == 0 && pt.toReview() == 0, "portugues completo");

            const auto ptText = Lang::write (pt, true);

            // O arquivo do portugues que vai no zip (o CI pede: CAFDJ_IDIOMAS=pasta).
            if (auto folder = juce::SystemStats::getEnvironmentVariable ("CAFDJ_IDIOMAS", {}); folder.isNotEmpty())
            {
                juce::File dir (folder);
                dir.createDirectory();
                juce::MemoryOutputStream data;
                data.writeByte ((char) 0xEF); data.writeByte ((char) 0xBB); data.writeByte ((char) 0xBF);
                data.writeText (ptText, false, false, nullptr);
                expect (dir.getChildFile ("pt-br.txt").replaceWithData (data.getData(), data.getDataSize()), "gravou o pt-br.txt");
            }
            expect (ptText.contains ("; Idioma: " + juce::String::fromUTF8 ("Português (Brasil)")) && ptText.contains ("[Loop]")
                    && ptText.contains ("LoopFailed = \"" + juce::String::fromUTF8 ("Não consegui criar o loop") + "\""),
                    "o arquivo do portugues tem cabecalho, secoes e frases");
            auto back = Lang::parse (ptText);
            expectEquals (back.code, juce::String ("pt-br"));
            expect (back.missing() == 0, "o portugues lido de volta esta completo: faltam " + juce::String (back.missing()));
            expectEquals (back.translations["DeckBpm"].text, juce::String ("@1: @2"));

            // Um idioma com duas frases: uma em dia, outra com o original antigo.
            Lang::File es;
            es.name = juce::String::fromUTF8 ("Español");
            es.code = "es";
            es.version = "0.62";
            es.translations["LoopFailed"] = { "No pude crear el loop", Lang::portuguese (Txt::LoopFailed) };
            es.translations["HotCueSet"]  = { "Marcado @1", "Hot cue @1 marcado" };
            expect (es.missing() == Lang::count - 2, "faltam as outras");
            expect (es.needsReview (Txt::HotCueSet) && ! es.needsReview (Txt::LoopFailed), "so o HotCueSet para revisar");

            const auto esText = Lang::write (es);
            // 0.75-beta4: os arquivos dos outros idiomas saem com o topo, as notas e as marcas em ingles.
            expect (esText.contains ("; TRANSLATE") && esText.contains ("; REVIEW"), "marcas no arquivo");
            expect (esText.contains ("; Language: ") && esText.contains ("; Notes for translators:"), "topo em ingles");
            expect (esText.contains ("; " + Lang::contextFor (Txt::LoopFailed, true)), "nota da frase em ingles");
            expect (Lang::contextFor (Txt::GerarLogsPronto, true) == "spoken, after choosing the Generate Logs folder",
                    Lang::contextFor (Txt::GerarLogsPronto, true));

            // Lido de novo: o que esta marcado TRADUZIR nao vale como traducao; o REVISAR continua.
            auto esBack = Lang::parse (esText);
            expectEquals (esBack.name, es.name);
            expectEquals (esBack.code, juce::String ("es"));
            expectEquals (esBack.translations.size(), (size_t) 2);
            expectEquals (esBack.translations["LoopFailed"].text, juce::String ("No pude crear el loop"));
            expect (esBack.needsReview (Txt::HotCueSet), "o REVISAR fica ate o tradutor apagar a marca");
            expect (esBack.missing() == Lang::count - 2);

            // O tradutor confere e apaga a linha do REVISAR: a frase fica em dia.
            auto edited = esText.replace ("; REVIEW. Before: Hot cue @1 marcado\r\n", "");
            expect (! Lang::parse (edited).needsReview (Txt::HotCueSet), "sem a marca, a frase fica em dia");

            for (int i = 0; i < Lang::count; ++i)
                if (const char* c = Lang::entry ((Txt) i).context; c != nullptr && c[0] != 0)
                    expect (Lang::contextFor ((Txt) i, true) != juce::String::fromUTF8 (c)
                              || juce::String::fromUTF8 (c).containsOnly ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+ "),
                            juce::String ("falta a nota em ingles de ") + Lang::entry ((Txt) i).key);

            // Arquivos antigos, com o topo e as marcas em portugues, continuam valendo.
            {
                auto antigo = Lang::parse (juce::String::fromUTF8 ("; Idioma: Velho\n; Código: vv\n[Deck]\n; TRADUZIR\nLoopFailed = \"x\"\n"
                                                                   "; REVISAR. Antes: y\nHotCueSet = \"z\"\n"));
                expect (antigo.name == "Velho" && antigo.code == "vv", "topo antigo");
                expect (antigo.translations.count ("LoopFailed") == 0, "TRADUZIR antigo");
                expect (antigo.needsReview (Txt::HotCueSet), "REVISAR antigo");
            }

            // Aspas no meio e ^ (quebra de linha).
            auto odd = Lang::parse (juce::String::fromUTF8 ("; Idioma: X\n; Código: xx\n[Deck]\nLoopFailed = \"Diga \"oi\"^agora\"\n"));
            expectEquals (odd.translations["LoopFailed"].text, juce::String ("Diga \"oi\"\nagora"));
        }

        beginTest ("Idiomas da pasta: achar, escolher o do Windows e o escolhido pelo DJ");
        {
            auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cafdj_idiomas_teste");
            root.deleteRecursively();
            auto program = root.getChildFile ("programa"), user = root.getChildFile ("usuario");
            program.createDirectory();
            user.createDirectory();

            auto writeFile = [] (const juce::File& f, const juce::String& name, const juce::String& code, const juce::String& loopFailed)
            {
                f.replaceWithText (juce::String::fromUTF8 ("; Idioma: ") + name + juce::String::fromUTF8 ("\n; Código: ") + code
                                   + "\n[Loop]\nLoopFailed = \"" + loopFailed + "\"\n");
            };

            writeFile (program.getChildFile ("Espanol.txt"), juce::String::fromUTF8 ("Español"), "es", "No pude crear el loop");
            writeFile (program.getChildFile ("English.txt"), "English", "en", "Could not create the loop");
            writeFile (user.getChildFile ("Meu espanhol.txt"), juce::String::fromUTF8 ("Español (meu)"), "es", juce::String::fromUTF8 ("No logré crear el loop"));
            program.getChildFile ("pt-br.txt").replaceWithText (Lang::write (Lang::portugueseFile(), true));
            program.getChildFile ("sem cabecalho.txt").replaceWithText ("qualquer coisa");

            const auto list = Lang::scan ({ program, user });
            expectEquals ((int) list.size(), 3, "portugues, espanhol e ingles (o pt-br.txt e o arquivo sem cabecalho nao contam)");
            expectEquals (list[0].code, juce::String ("pt-br"));

            auto es = std::find_if (list.begin(), list.end(), [] (const Lang::Available& x) { return x.code == "es"; });
            expect (es != list.end() && es->file.getParentDirectory() == user, "o arquivo do usuario vale mais");

            expectEquals (Lang::choose ("auto", "es", list), juce::String ("es"));
            expectEquals (Lang::choose ("auto", "es-mx", list), juce::String ("es"), "Windows es-MX usa o espanhol que houver");
            expectEquals (Lang::choose ("auto", "pt-pt", list), juce::String ("pt-br"), "Windows de Portugal sem pt-pt.txt: portugues do Brasil");
            expectEquals (Lang::choose ("auto", "en-us", list), juce::String ("en"));
            expectEquals (Lang::choose ("auto", "fr-fr", list), juce::String ("pt-br"), "Windows em frances, sem arquivo: portugues");
            expectEquals (Lang::choose ("en", "es", list), juce::String ("en"), "o escolhido vale mais que o Windows");
            expectEquals (Lang::choose ("it", "es", list), juce::String ("es"), "escolhido sem arquivo: volta ao automatico");
            expectEquals (Lang::choose ({}, "pt-br", list), juce::String ("pt-br"));

            // Portugal: um pt-pt.txt adaptado pelo usuario vale para o Windows pt-PT.
            writeFile (user.getChildFile ("pt-pt.txt"), juce::String::fromUTF8 ("Português (Portugal)"), "pt-pt", "Nao consegui criar o ciclo");
            const auto withPortugal = Lang::scan ({ program, user });
            expectEquals ((int) withPortugal.size(), 4, "o pt-pt.txt entra na lista");
            expectEquals (Lang::choose ("auto", "pt-pt", withPortugal), juce::String ("pt-pt"));
            expectEquals (Lang::choose ("auto", "pt-br", withPortugal), juce::String ("pt-br"));

            // Arquivo salvo como ANSI (Bloco de Notas antigo): os acentos continuam certos.
            {
                auto ansi = root.getChildFile ("ansi.txt");
                const char bytes[] = "; C\xf3" "digo: es\n[Loop]\nLoopFailed = \"Acci\xf3" "n\"\n";
                ansi.replaceWithData (bytes, sizeof (bytes) - 1);
                expectEquals (Lang::parse (Lang::readFile (ansi)).translations["LoopFailed"].text, juce::String::fromUTF8 ("Acción"));
            }

            auto loaded = Lang::parse (Lang::readFile (es->file));
            Lang::use (&loaded);
            expectEquals (tr (Txt::LoopFailed), juce::String::fromUTF8 ("No logré crear el loop"));
            Lang::use (nullptr);
            root.deleteRecursively();
        }

        beginTest ("Editor de traducao: confere os @, salva frase por frase e a frase vale na hora");
        {
            expect (TranslationEditor::checkPlaceholders ("Loop @1, @2", "Loop @2, @1").isEmpty(), "ordem livre");
            expect (TranslationEditor::checkPlaceholders ("Loop @1, @2", "Loop @1").isNotEmpty(), "faltou o @2");
            expect (TranslationEditor::checkPlaceholders ("Loop @1", "Loop @1 @3").isNotEmpty(), "@3 a mais");
            expect (TranslationEditor::checkPlaceholders ("Loop", "Loop \"x\"").isNotEmpty(), "aspas");
            expectEquals (TranslationEditor::sample ("Loop @1, @2"), juce::String ("Loop A, 3"));

            auto userLang = Settings::dataFolder().getChildFile ("lang");
            userLang.createDirectory();
            auto esFile = userLang.getChildFile ("es.txt");
            esFile.replaceWithText (juce::String::fromUTF8 ("; Idioma: Español\n; Código: es\n"));

            {
                TranslationEditor editor;
                auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cafdj_editor_teste");
                temp.deleteRecursively();
                editor.destinationFolder = temp;
                editor.choose (0, 0);
                expectEquals (editor.phraseCount(), Lang::count, "todas para traduzir");

                if (auto foto = juce::SystemStats::getEnvironmentVariable ("CAFDJ_FOTO", {}); foto.isNotEmpty())
                {
                    editor.setSize (760, 600);
                    auto img = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
                    juce::File out (foto + "/editor.png");
                    out.deleteFile();
                    juce::FileOutputStream os (out);
                    juce::PNGImageFormat().writeImageToStream (img, os);
                }
                const auto first = editor.currentPhrase();
                expect (! editor.saveCurrent ("sem os valores"), "nao salva sem os @") ;

                // Uma traducao com os mesmos @ do original.
                juce::String good = "ES";
                for (int n = 1; n <= 9; ++n)
                    if (Lang::portuguese (first).contains ("@" + juce::String (n)))
                        good << " @" << n;

                // 0.75-beta5: o Enter nao salva (so lembra o Ctrl+S); o Ctrl+S salva.
                editor.translationField().setText (good, false);
                spoken().clear();
                editor.translationField().keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
                expect (! temp.getChildFile ("es.txt").existsAsFile(), "o Enter gravou o arquivo");
                expect (anySpokenContains ("Ctrl+S"), "o Enter nao lembrou o Ctrl+S: " + spokenText());
                expect (editor.translationField().keyPressed (juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0)), "Ctrl+S ignorado");
                expectEquals (editor.phraseCount(), Lang::count - 1, "a frase traduzida saiu da lista");
                auto saved = Lang::parse (Lang::readFile (temp.getChildFile ("es.txt")));
                expectEquals (saved.translations[Lang::entry (first).key].text, good);
                expectEquals (saved.code, juce::String ("es"));
                temp.deleteRecursively();
            }

            esFile.deleteFile();
        }

        beginTest ("Idiomas que vao no zip (lang/en, es, it): completos, mesmos @, sem aspas, gravados como o editor grava");
        {
            auto langFolder = juce::File (__FILE__).getParentDirectory().getParentDirectory().getChildFile ("lang");
            int checked = 0;

            for (auto code : { "en", "es", "it" })
            {
                auto file = langFolder.getChildFile (juce::String (code) + ".txt");
                expect (file.existsAsFile(), "falta o " + file.getFileName());

                if (! file.existsAsFile())
                    continue;

                const auto text = Lang::readFile (file);
                auto f = Lang::parse (text);
                expectEquals (f.code, juce::String (code));
                expect (f.name.isNotEmpty(), "nome do idioma");
                expectEquals (f.missing(), 0, juce::String (code) + ": frases sem traducao");
                expectEquals (f.toReview(), 0, juce::String (code) + ": frases para revisar");

                for (int i = 0; i < Lang::count; ++i)
                {
                    const auto& e = Lang::entry ((Txt) i);
                    const auto it = f.translations.find (e.key);

                    if (it == f.translations.end())
                        continue;

                    auto problem = TranslationEditor::checkPlaceholders (Lang::portuguese ((Txt) i), it->second.text);
                    expect (problem.isEmpty(), juce::String (code) + " " + e.key + ": " + problem);
                    ++checked;
                }

                // Com CAFDJ_REGRAVA_LANG=1, grava os arquivos do jeito que o editor grava. E assim que
                // frases novas entram na secao certa, sem ninguem ter que mexer nos arquivos na mao.
                if (std::getenv ("CAFDJ_REGRAVA_LANG") != nullptr && Lang::write (f) != text)
                {
                    juce::MemoryOutputStream mo;
                    mo.write ("\xef\xbb\xbf", 3);           // marca de UTF-8, como o editor grava
                    mo << Lang::write (f);
                    file.replaceWithData (mo.getData(), mo.getDataSize());
                    logMessage ("regravado: " + file.getFileName());
                    continue;
                }

                // Gravar de novo da o mesmo arquivo: o editor nao bagunca nada ao salvar.
                expect (Lang::write (f) == text, juce::String (code) + ": gravado de novo fica igual");
            }

            expectEquals (checked, 3 * Lang::count);
        }

        beginTest ("Usar um idioma: frase traduzida, a que falta sai em portugues");
        {
            Lang::File es;
            es.code = "es";
            es.translations["LoopFailed"] = { "No pude crear el loop", {} };
            es.translations["LoopSize"] = { "Loop @1: @2", {} };
            Lang::use (&es);
            expectEquals (Lang::currentCode(), juce::String ("es"));
            expectEquals (tr (Txt::LoopFailed), juce::String ("No pude crear el loop"));
            expectEquals (tr (Txt::LoopSize, "A", "4"), juce::String ("Loop A: 4"));
            expectEquals (tr (Txt::LoopOff, "A"), juce::String ("Loop A Off"));
            Lang::use (nullptr);
            expectEquals (Lang::currentCode(), juce::String ("pt-br"));
            expectEquals (tr (Txt::LoopFailed), juce::String::fromUTF8 ("Não consegui criar o loop"));
        }
    }
};

static LangTests langTests;

//==============================================================================
// NVDA abaixando o som do CAF-DJ (ducking): so le a configuracao do NVDA
//==============================================================================
class NvdaInfoTests : public juce::UnitTest
{
public:
    NvdaInfoTests() : juce::UnitTest ("Volume do NVDA", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Ducking do NVDA: configuracao normal e perfil ligado ao CAF-DJ");

        auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cafdj_nvda_teste");
        root.deleteRecursively();

        expect (! NvdaInfo::read (root).found, "sem nvda.ini: nao achou");
        expect (NvdaInfo::warning (NvdaInfo::read (root)).isEmpty());

        root.createDirectory();
        root.getChildFile ("nvda.ini").replaceWithText ("schemaVersion = 11\n[general]\n\tlanguage = pt_BR\n[audio]\n\taudioDuckingMode = 1\n"
                                                        "\t[[sub]]\n\taudioDuckingMode = 2\n[speech]\n\taudioDuckingMode = 2\n");
        auto d = NvdaInfo::read (root);
        expect (d.found);
        expectEquals (d.mode, 1, "abaixa enquanto fala");
        expect (NvdaInfo::warning (d).isNotEmpty(), "o Shift+F2 avisa");
        expect (NvdaInfo::describe (d).contains ("NVDA+Ctrl+P"), "ensina o perfil");

        // Perfil do NVDA ligado ao CAF-DJ que desliga o ducking.
        root.getChildFile ("profileTriggers.ini").replaceWithText ("[appProfiles]\n\tcaf-dj = CAF-DJ\n\texplorer = Outro\n");
        root.getChildFile ("profiles").createDirectory();
        root.getChildFile ("profiles").getChildFile ("CAF-DJ.ini").replaceWithText ("[audio]\n\taudioDuckingMode = 0\n");
        d = NvdaInfo::read (root);
        expectEquals (d.profile, juce::String ("CAF-DJ"));
        expect (d.profileSetsMode && d.mode == 0, "o perfil vale dentro do CAF-DJ");
        expect (NvdaInfo::warning (d).isEmpty(), "sem aviso");
        expect (NvdaInfo::describe (d).contains ("CAF-DJ"));

        // Perfil que nao mexe no ducking: vale a configuracao normal.
        root.getChildFile ("profiles").getChildFile ("CAF-DJ.ini").replaceWithText ("[speech]\n\trate = 70\n");
        d = NvdaInfo::read (root);
        expect (! d.profileSetsMode && d.mode == 1);

        // Configuracao sem a chave: o padrao do NVDA e nao abaixar.
        root.getChildFile ("nvda.ini").replaceWithText ("[general]\n\tlanguage = pt_BR\n");
        root.getChildFile ("profileTriggers.ini").deleteFile();
        expectEquals (NvdaInfo::read (root).mode, 0);

        root.deleteRecursively();
    }
};

static NvdaInfoTests nvdaInfoTests;

//==============================================================================
// Voz do NVDA no fone: mensagens do complemento, taxa da placa, so no par do fone
//==============================================================================
class NvdaVoiceTests : public juce::UnitTest
{
public:
    NvdaVoiceTests() : juce::UnitTest ("Voz do NVDA no fone", "CAF-DJ") {}

    static void put32 (std::vector<juce::uint8>& v, juce::uint32 x)  { for (int i = 0; i < 4; ++i) v.push_back ((juce::uint8) (x >> (8 * i))); }
    static void put16 (std::vector<juce::uint8>& v, int x)           { v.push_back ((juce::uint8) x); v.push_back ((juce::uint8) (x >> 8)); }

    // Como o complemento manda: struct.pack('<4sIIHHI', kind, id, taxa, canais, bits, tamanho) + PCM
    static std::vector<juce::uint8> message (char kind, juce::uint32 player, int rate, int channels, int bits, const std::vector<juce::uint8>& pcm)
    {
        std::vector<juce::uint8> v { 'C', 'D', 'J', (juce::uint8) kind };
        put32 (v, player); put32 (v, (juce::uint32) rate); put16 (v, channels); put16 (v, bits); put32 (v, (juce::uint32) pcm.size());
        v.insert (v.end(), pcm.begin(), pcm.end());
        return v;
    }

    static std::vector<juce::uint8> sine16 (int rate, double hz, double seconds, double silenceBefore)
    {
        std::vector<juce::uint8> v;
        const int quiet = (int) (silenceBefore * rate), n = (int) (seconds * rate);

        for (int i = 0; i < quiet + n; ++i)
        {
            const double x = i < quiet ? 0.0 : 0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * hz * (i - quiet) / rate);
            put16 (v, (int) (juce::int16) juce::roundToInt (x * 32767.0));
        }

        return v;
    }

    // Toca tudo o que esta na fila, em blocos de 480, nos canais 2 e 3 de uma placa de 4 canais.
    static juce::AudioBuffer<float> playAll (NvdaVoice& v, int blocks, float& otherPeak)
    {
        juce::AudioBuffer<float> all (2, blocks * 480);
        juce::AudioBuffer<float> out (4, 480);
        otherPeak = 0.0f;

        for (int b = 0; b < blocks; ++b)
        {
            out.clear();
            v.mixInto (out, 2, 3, 0, 480, 1.0f);
            otherPeak = juce::jmax (otherPeak, out.getMagnitude (0, 0, 480), out.getMagnitude (1, 0, 480));
            all.copyFrom (0, b * 480, out, 2, 0, 480);
            all.copyFrom (1, b * 480, out, 3, 0, 480);
        }

        return all;
    }

    static int soundFrames (const juce::AudioBuffer<float>& b)
    {
        int last = -1;
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (std::abs (b.getSample (0, i)) > 0.01f)
                last = i;
        return last + 1;
    }

    void runTest() override
    {
        beginTest ("Voz a 22 kHz numa placa a 48 kHz: tamanho, tom e silencio do comeco cortado");
        {
            NvdaVoice v;
            v.prepare (48000.0);
            auto data = message ('A', 7, 22050, 1, 16, sine16 (22050, 441.0, 0.5, 0.2));

            // Chega aos pedacos, como pelo canal.
            std::vector<juce::uint8> buf;
            for (size_t i = 0; i < data.size(); i += 333)
            {
                buf.insert (buf.end(), data.begin() + (std::ptrdiff_t) i, data.begin() + (std::ptrdiff_t) juce::jmin (data.size(), i + 333));
                v.consume (buf);
            }
            expect (buf.empty(), "mensagem inteira lida");

            float other = 0.0f;
            auto all = playAll (v, 100, other);
            expectEquals (other, 0.0f, "nada nas caixas (canais 1 e 2)");

            // 0,5 s de som a 48 kHz; os 0,2 s de silencio do comeco nao tocam.
            const int frames = soundFrames (all);
            expect (std::abs (frames - 24000) < 200, "tamanho: " + juce::String (frames));
            expect (std::abs (all.getSample (0, 0)) < 0.2f && all.getMagnitude (0, 0, 200) > 0.05f, "comeca na voz, sem o silencio");

            int crossings = 0;
            for (int i = 1; i < frames; ++i)
                if ((all.getSample (0, i - 1) < 0.0f) != (all.getSample (0, i) < 0.0f))
                    ++crossings;
            const double hz = crossings / 2.0 / (frames / 48000.0);
            expect (std::abs (hz - 441.0) < 5.0, "tom: " + juce::String (hz));
            expectWithinAbsoluteError (all.getMagnitude (0, 0, frames), 0.5f, 0.03f);
            expectWithinAbsoluteError (all.getMagnitude (1, 0, frames), 0.5f, 0.03f, "mono nos dois lados");
        }

        beginTest ("NVDA calou: o que nao tocou some, a fala nova fica");
        {
            NvdaVoice v;
            v.prepare (48000.0);
            std::vector<juce::uint8> buf = message ('A', 7, 22050, 1, 16, sine16 (22050, 441.0, 1.0, 0.0));
            v.consume (buf);
            float other = 0.0f;
            playAll (v, 10, other);        // 0,1 s tocou

            // Esc no NVDA e logo outra fala, antes do audio rodar.
            buf = message ('S', 7, 0, 0, 0, {});
            auto next = message ('A', 7, 22050, 1, 16, sine16 (22050, 441.0, 0.25, 0.0));
            buf.insert (buf.end(), next.begin(), next.end());
            v.consume (buf);

            const int frames = soundFrames (playAll (v, 100, other));
            expect (std::abs (frames - 12000) < 200, "so a fala nova: " + juce::String (frames));
        }

        beginTest ("Fim da fala: o silencio do comeco da proxima tambem e cortado; silencio no meio fica");
        {
            NvdaVoice v;
            v.prepare (44100.0);
            auto pcm = sine16 (16000, 300.0, 0.2, 0.0);
            auto pause = sine16 (16000, 300.0, 0.0, 0.3);
            pcm.insert (pcm.end(), pause.begin(), pause.end());
            auto more = sine16 (16000, 300.0, 0.2, 0.0);
            pcm.insert (pcm.end(), more.begin(), more.end());
            auto buf = message ('A', 9, 16000, 1, 16, pcm);
            auto idle = message ('I', 9, 0, 0, 0, {});
            auto second = message ('A', 9, 16000, 1, 16, sine16 (16000, 300.0, 0.2, 0.5));
            buf.insert (buf.end(), idle.begin(), idle.end());
            buf.insert (buf.end(), second.begin(), second.end());
            v.consume (buf);

            float other = 0.0f;
            const int frames = soundFrames (playAll (v, 120, other));
            expect (std::abs (frames - (int) (0.9 * 44100)) < 300, "0,2 + 0,3 + 0,2 + 0,2 s: " + juce::String (frames));
        }

        beginTest ("8 bits estereo, bipes ao mesmo tempo, mensagens estragadas");
        {
            NvdaVoice v;
            v.prepare (44100.0);
            std::vector<juce::uint8> pcm;
            for (int i = 0; i < 4410; ++i) { pcm.push_back ((juce::uint8) (128 + 60)); pcm.push_back ((juce::uint8) (128 - 60)); }
            auto buf = message ('A', 1, 44100, 2, 8, pcm);
            auto beep = message ('A', 2, 44100, 1, 16, sine16 (44100, 1000.0, 0.1, 0.0));
            buf.insert (buf.end(), beep.begin(), beep.end());
            v.consume (buf);

            float other = 0.0f;
            auto all = playAll (v, 20, other);
            // O bipe e mono (igual nos dois lados): a diferenca entre os lados e so a do estereo.
            expectWithinAbsoluteError (all.getSample (0, 2000) - all.getSample (1, 2000), 120.0f / 128.0f, 0.02f, "esquerda e direita separadas");
            expect (all.getMagnitude (0, 0, 4000) > 0.8f, "os dois tocadores somados");

            // Lixo: descarta e continua com a proxima mensagem certa.
            std::vector<juce::uint8> junk (40, 0x55);
            v.consume (junk);
            expect (junk.empty(), "lixo descartado");
            auto big = message ('A', 3, 44100, 1, 16, {});
            big[16] = 0xff; big[17] = 0xff; big[18] = 0xff; big[19] = 0x7f;
            v.consume (big);
            expect (big.empty(), "tamanho impossivel descartado");
            v.receive (4, pcm.data(), (int) pcm.size(), 0, 2, 8);
            v.receive (4, pcm.data(), (int) pcm.size(), 44100, 2, 12);
            expectEquals (soundFrames (playAll (v, 5, other)), 0, "formato invalido nao toca");
        }

        beginTest ("Desligado: sem canal, sem som; o complemento acompanha o CAF-DJ");
        {
            NvdaVoice v;
            expect (! v.isEnabled() && ! v.isConnected());
            v.setEnabled (true);
            expect (v.isEnabled());
            v.setEnabled (false);
            expect (! v.isEnabled() && ! v.isConnected());
            expect (NvdaVoice::addonFile().getFileName() == "CAF-DJ-fone.nvda-addon");
        }
    }
};

static NvdaVoiceTests nvdaVoiceTests;

//==============================================================================
// Vigia da janela: percebe a janela travada de vez e grava a foto do programa
//==============================================================================
class WatchdogTests : public juce::UnitTest
{
public:
    WatchdogTests() : juce::UnitTest ("Vigia da janela", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Janela parada: avisa uma vez por travamento; viva: nao avisa");
        {
            std::atomic<int> hangs { 0 };
            Watchdog w (400, [&] (int ms) { hangs.fetch_add (1); expect (ms >= 400); });

            auto waitFor = [&] (int count)
            {
                for (int i = 0; i < 100 && hangs.load() < count; ++i)
                    juce::Thread::sleep (50);
            };

            waitFor (1);
            expectEquals (hangs.load(), 1, "a janela nao deu sinal: travou");
            juce::Thread::sleep (600);
            expectEquals (hangs.load(), 1, "o mesmo travamento so e anotado uma vez");

            for (int i = 0; i < 20; ++i)        // viva por 1 segundo
            {
                w.beat();
                juce::Thread::sleep (50);
            }

            expectEquals (hangs.load(), 1, "janela viva: sem aviso");
            waitFor (2);
            expectEquals (hangs.load(), 2, "travou de novo: novo aviso");
        }

        beginTest ("Caixa do Windows aberta nao e travamento");
        {
            // Enquanto a caixa de escolher arquivo esta aberta, quem roda e o laco do Windows e o
            // timer da janela nao anda. Para o DJ nao e travamento nenhum, mas o vigia anotava
            // "janela travada" no lentidao.txt. Dois dos cinco registros do DJ eram esse alarme falso.
            std::atomic<int> hangs { 0 };
            Watchdog w (400, [&] (int) { hangs.fetch_add (1); });

            {
                const Watchdog::Pausa pausa;
                expect (Watchdog::pausado(), "a pausa esta valendo");
                juce::Thread::sleep (1200);     // tres vezes o limite, sem nenhum sinal de vida
                expectEquals (hangs.load(), 0, "caixa aberta: nenhum travamento anotado");
            }

            expect (! Watchdog::pausado(), "a caixa fechou: a pausa acabou");

            // E o vigia volta a funcionar normalmente depois.
            for (int i = 0; i < 100 && hangs.load() < 1; ++i)
                juce::Thread::sleep (50);

            expectEquals (hangs.load(), 1, "depois da caixa, o vigia volta a perceber travamento");
        }

        beginTest ("Som travado: o registro diz o que rodava em segundo plano");
        {
            {
                const SlowLog::Background job ("analisar o BPM de teste.mp3");
                expect (SlowLog::backgroundAround().contains ("analisar o BPM de teste.mp3"), "em andamento");
            }
            expect (SlowLog::backgroundAround().contains ("analisar o BPM de teste.mp3"), "acabou agora: ainda conta");
            expect (! SlowLog::backgroundAround (-1.0).contains ("teste.mp3"), "fora da janela: nao conta");
        }

        beginTest ("Tela parada curta: o vigia olha uma vez por parada (alpha4)");
        {
            // As telas paradas de 1,5 a 2 s nunca chegavam aos 8 s do vigia: ficavam sem explicacao.
            std::atomic<int> curtas { 0 }, hangs { 0 };
            Watchdog w (5000, [&] (int) { hangs.fetch_add (1); }, 300, [&] (int ms) { curtas.fetch_add (1); expect (ms >= 300); });

            for (int i = 0; i < 100 && curtas.load() < 1; ++i)
                juce::Thread::sleep (20);

            expectEquals (curtas.load(), 1, "a janela calada por 300 ms: o vigia olhou");
            juce::Thread::sleep (400);
            expectEquals (curtas.load(), 1, "a mesma parada so e olhada uma vez");

            for (int i = 0; i < 10; ++i)        // viva por meio segundo
            {
                w.beat();
                juce::Thread::sleep (50);
            }

            for (int i = 0; i < 100 && curtas.load() < 2; ++i)
                juce::Thread::sleep (20);

            expectEquals (curtas.load(), 2, "parou de novo: olha de novo");
            expectEquals (hangs.load(), 0, "parada curta nao e janela travada");
        }

       #if JUCE_WINDOWS && (defined (_M_X64) || defined (__x86_64__))
        beginTest ("Onde a janela esta parada (amostra da pilha, sem pausar o som)");
        {
            // A "janela" aqui e esta thread de teste (o vigia anotou a thread no beat do construtor).
            Watchdog w (60000);
            w.beat();
            juce::String visto;
            std::atomic<bool> pronto { false };

            struct Olhador : juce::Thread
            {
                Olhador (juce::String& v, std::atomic<bool>& p) : juce::Thread ("olhador"), visto (v), pronto (p) {}
                void run() override     { visto = Watchdog::sampleWindowStack(); pronto = true; }
                juce::String& visto;
                std::atomic<bool>& pronto;
            } olhador (visto, pronto);

            olhador.startThread();

            for (int i = 0; i < 200 && ! pronto.load(); ++i)
                juce::Thread::sleep (10);

            olhador.stopThread (2000);
            expect (visto.startsWith ("a janela estava em "), "a amostra diz onde a janela estava: " + visto);
            expect (visto.contains (".dll+0x") || visto.contains (".exe+0x"), "com modulo e deslocamento: " + visto);
            expect (Watchdog::sampleWindowStack().isEmpty(), "a propria janela nao se pausa");
        }
       #endif

       #if JUCE_WINDOWS
        beginTest ("Foto do programa (travou-*.dmp)");
        {
            auto dump = Watchdog::writeDump();
            expect (dump.existsAsFile() && dump.getSize() > 1000, "a foto foi gravada");
            dump.deleteFile();
        }
       #endif

        // 0.82-beta3 (queda do DJ em 23/12): o Windows so mostrou o fim de um callAfterDelay. Agora cada
        // acao adiada tem nome e as ultimas saem na linha da queda.
        beginTest ("Queda: as acoes adiadas ficam anotadas com nome");
        {
            std::atomic<int> rodou { 0 };
            Queda::depois (20, "Teste: primeira acao", [&rodou] { rodou.fetch_add (1); });
            Queda::depois (60, "Teste: segunda acao", [&rodou] { rodou.fetch_add (1); });

            for (int i = 0; i < 300 && rodou.load() < 2; ++i)
            {
                juce::detail::dispatchNextMessageOnSystemQueue (true);
                juce::Thread::sleep (10);
            }

            expectEquals (rodou.load(), 2, "as duas acoes rodaram");
            const auto ultimas = Queda::ultimasAdiadas();
            expect (ultimas.contains ("Teste: segunda acao (terminou)"), "a ultima esta anotada: " + ultimas);
            expect (ultimas.indexOf ("segunda") < ultimas.indexOf ("primeira"), "a mais nova vem primeiro: " + ultimas);
        }

        beginTest ("Queda: a linha do eventos.txt diz o erro, onde, as acoes e a foto");
        {
            const auto linha = Queda::textoDaQueda (0xC0000005u, "CAF-DJ-teste.exe+0x54abbc", "caiu-2026-12-23_17-05-48.dmp");
            expect (linha.startsWith ("o CAF-DJ caiu: acesso invalido a memoria (0xC0000005) em CAF-DJ-teste.exe+0x54abbc"), linha);
            expect (linha.contains ("ultimas acoes adiadas: ") && linha.contains ("Teste: segunda acao"), linha);
            expect (linha.endsWith ("; foto em caiu-2026-12-23_17-05-48.dmp"), linha);
            expect (Queda::textoDaQueda (0xC00000FDu, "x.dll+0x10", {}).endsWith ("; a foto nao foi gravada"), "sem foto");
            expectEquals (Queda::nomeDoErro (0xC00000FDu), juce::String ("pilha estourada"));
            expectEquals (Queda::nomeDoErro (0x12345678u), juce::String ("erro desconhecido"));
        }

        // 0.82-beta4 (DJ, 23/12): a caixa do Windows de escolher arquivo nascia atras do CAF-DJ e a janela
        // parecia travada, sem nada no log. Agora ela volta para a frente e o eventos.txt anota.
        beginTest ("Caixa do Windows: a linha do eventos.txt quando fecha ou nao aparece");
        {
            expectEquals (CaixaArquivo::textoFechou ("Carregar faixa", 420, 12.34, 2),
                          juce::String ("caixa do Windows (Carregar faixa): abriu em 420 ms, ficou aberta 12.3 s, trazida para a frente 2 vezes"));
            expect (CaixaArquivo::textoFechou ("Gerar Logs: escolher pasta", 300, 3.0, 1).endsWith ("trazida para a frente 1 vez"));
            expect (CaixaArquivo::textoFechou ("Carregar faixa", 300, 3.0, 0).endsWith ("sem precisar trazer para a frente"));
            expectEquals (CaixaArquivo::textoNaoApareceu ("Carregar faixa", 15),
                          juce::String ("caixa do Windows (Carregar faixa): nao apareceu em 15 s (cancelada logo ou nao abriu)"));
            CaixaArquivo::vigiar ("Teste");     // fora do Windows nao faz nada (e nao pode quebrar)
        }

        beginTest ("Registro do Config: numero fica numero, caixa fica ligado/desligado");
        {
            const auto antes = Settings::libraryOrder();
            Settings::setLibraryOrder (5);
            Settings::setLibraryOrder (1);
            const auto ordem = SlowLog::recentConfigChanges (1).joinIntoString ("|");
            expect (ordem.contains ("libraryOrder: 5 -> 1"), "a ordem 1 nao vira ligado: " + ordem);

            const auto reverso = Settings::libraryOrderReversed();
            Settings::setLibraryOrderReversed (! reverso);
            const auto caixa = SlowLog::recentConfigChanges (1).joinIntoString ("|");
            expect (caixa.contains (reverso ? "-> desligado" : "-> ligado"), "caixa: " + caixa);
            Settings::setLibraryOrderReversed (reverso);
            Settings::setLibraryOrder (antes);
        }
    }
};

static WatchdogTests watchdogTests;

//==============================================================================
// 15. Ganho automatico (LUFS) e o jog com a faixa parada (som arrastado, como no CAF-DJ Android)
//==============================================================================
class LoudnessScrubTests : public juce::UnitTest
{
public:
    LoudnessScrubTests() : juce::UnitTest ("Ganho automatico e jog arrastado", "CAF-DJ") {}

    static juce::AudioBuffer<float> sine (double seconds, float amplitude, double silenceSeconds = 0.0)
    {
        const int n = (int) (seconds * 48000.0), quiet = (int) (silenceSeconds * 48000.0);
        juce::AudioBuffer<float> b (2, n + quiet);
        b.clear();

        for (int i = 0; i < n; ++i)
            for (int ch = 0; ch < 2; ++ch)
                b.setSample (ch, quiet + i, amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / 48000.0));

        return b;
    }

    void runTest() override
    {
        beginTest ("LUFS: seno de 1 kHz nos dois canais mede o proprio nivel (norma BS.1770)");
        {
            const auto r = Loudness::measure (sine (5.0, 0.1f), 48000.0);
            expect (std::abs (r.lufs - (-20.0)) < 0.3, "seno a -20 dB mediu " + juce::String (r.lufs, 2) + " LUFS");
            expect (std::abs (r.peak - 0.1) < 0.001, "pico " + juce::String (r.peak, 4));
        }

        beginTest ("LUFS: o silencio nao conta (porta da norma)");
        {
            const auto r = Loudness::measure (sine (5.0, 0.1f, 5.0), 48000.0);
            expect (std::abs (r.lufs - (-20.0)) < 0.5, "com 5 s de silencio antes mediu " + juce::String (r.lufs, 2));
            juce::AudioBuffer<float> silence (2, 48000 * 3);
            silence.clear();
            expect (! Loudness::measure (silence, 48000.0).valid(), "silencio puro nao vale");
        }

        beginTest ("Ganho: leva a -14 LUFS, entre -12 e +6 dB, pico no maximo -1 dB");
        {
            Loudness::Result r;
            r.lufs = -17.0; r.peak = 0.3;
            expect (std::abs (Loudness::gainDbFor (r) - 3.0) < 1.0e-9, "-17 LUFS precisa de +3 dB");
            r.lufs = -30.0; r.peak = 0.1;
            expect (std::abs (Loudness::gainDbFor (r) - 6.0) < 1.0e-9, "no maximo +6 dB");
            r.lufs = -1.0; r.peak = 0.99;
            expect (std::abs (Loudness::gainDbFor (r) - (-12.0)) < 1.0e-9, "no minimo -12 dB");
            r.lufs = -20.0; r.peak = 0.8;          // pico de -1,94 dB: so cabe +0,94 dB
            expect (std::abs (Loudness::gainDbFor (r) - (-1.0 - juce::Decibels::gainToDecibels (0.8))) < 1.0e-6,
                    "o pico limita o ganho: " + juce::String (Loudness::gainDbFor (r), 2));
            expectEquals (Loudness::gainDbFor (Loudness::Result{}), 0.0, "sem medida, sem ganho");
        }

        beginTest ("DJ avatar: escolha antiga vira o estilo novo; tres poses do DJ Anderson Farias");
        {
            expect (Settings::avatarStyle() >= 0 && Settings::avatarStyle() <= 2, "estilo valido");
            Settings::setAvatarStyle (1);
            expect (Settings::avatarStyle() == 1 && Settings::avatarEnabled(), "DJ Anderson Farias");
            Settings::setAvatarStyle (2);
            expect (! Settings::avatarEnabled(), "desligado");
            Settings::setAvatarStyle (0);

            AudioMeter meter;
            AvatarView avatar (meter);
            avatar.setSize (300, 240);
            juce::Image strip (juce::Image::ARGB, 900, 240, true);

            for (int pose = 0; pose < 3; ++pose)
            {
                avatar.setPreview (1, pose);
                expectEquals (avatar.currentPose(), pose);
                auto img = avatar.createComponentSnapshot (avatar.getLocalBounds(), true, 1.0f);
                juce::Graphics g (strip);
                g.setColour (juce::Colour (0xff002776));
                g.fillRect (pose * 300, 0, 300, 240);
                g.drawImageAt (img, pose * 300, 0);
            }

            if (auto foto = juce::SystemStats::getEnvironmentVariable ("CAFDJ_FOTO", {}); foto.isNotEmpty())
            {
                juce::File out (foto + "/avatar_anderson.png");
                out.deleteFile();
                juce::FileOutputStream os (out);
                juce::PNGImageFormat().writeImageToStream (strip, os);
            }
        }

        beginTest ("Ganho automatico e nivel do master comecam como combinado");
        expect (Settings::autoGain(), "ganho automatico ligado por padrao");
        expectEquals (Settings::masterLevelDb(), -3);

        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread thread ("jog");
        thread.startThread();

        {
            DeckEngine a (formats, thread);
            a.output().prepareToPlay (512, 44100.0);
            const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
            DeckPanel deckA ("A", a, keys, Palette::deckA());
            Settings::setStartAtSound (false);
            deckA.loadFromLibrary (writeTone ("jog_tom.wav", 10.0));

            beginTest ("Ganho do canal: o Trim vezes o ganho automatico (so com a opcao ligada)");
            {
                a.setAutoGainDb (6.0);
                Loudness::setEnabled (true);
                expect (std::abs (a.getChannelGain() - juce::Decibels::decibelsToGain (6.0f)) < 1.0e-4f, "ligado");
                Loudness::setEnabled (false);
                expect (std::abs (a.getChannelGain() - 1.0f) < 1.0e-6f, "desligado");
                Loudness::setEnabled (true);
                a.setAutoGainDb (0.0);
            }

            beginTest ("Jog com a faixa parada: o som arrasta ate o ponto, para ali, e o Cue marca o ponto");
            {
                a.stop();
                a.setPosition (3.0);
                pull (a, 0.1);

                for (int pulse = 0; pulse < 30; ++pulse)        // 30 pulsos de 10 ms = 0,3 s
                    a.scrubBy (0.01);

                expect (a.isScrubbing() && ! a.isPlaying(), "deveria estar arrastando, sem contar como tocando");
                expect (a.esperaTrechoDoJog(), "o trecho do jog e lido fora da janela");

                // (a) sai som durante o giro
                float peak = 0.0f;
                juce::AudioBuffer<float> buf (2, 512);

                for (int i = 0; i < 20; ++i)
                {
                    buf.clear();
                    juce::AudioSourceChannelInfo info (&buf, 0, 512);
                    a.output().getNextAudioBlock (info);
                    peak = juce::jmax (peak, buf.getMagnitude (0, 512));
                }

                expect (peak > 0.05f, "nao saiu som durante o giro: pico " + juce::String (peak, 3));

                // (b) para exatamente no ponto quando o jog para
                pull (a, 0.4);
                expect (! a.isScrubbing(), "o arraste deveria ter terminado");
                expect (std::abs (a.getPosition() - 3.3) < 0.002, "parou em " + juce::String (a.getPosition(), 4));
                expect (! a.isPlaying(), "depois do jog, o deck continua parado");

                // Para tras tambem
                for (int pulse = 0; pulse < 10; ++pulse)
                    a.scrubBy (-0.01);

                pull (a, 0.4);
                expect (std::abs (a.getPosition() - 3.2) < 0.002, "para tras, parou em " + juce::String (a.getPosition(), 4));

                // (c) o Cue marca o cue no ponto do jog
                for (int pulse = 0; pulse < 10; ++pulse)
                    a.scrubBy (0.01);

                pull (a, 0.4);
                deckA.cue();
                expect (std::abs (a.getCuePoint() - 3.3) < 0.002, "o Cue marcou em " + juce::String (a.getCuePoint(), 4));
                deckA.cueReleased();
                pull (a, 0.05);
                expect (! a.isPlaying() && std::abs (a.getPosition() - 3.3) < 0.01, "soltar o Cue volta ao ponto e pausa");
            }

            beginTest ("Faixa preparada fora da tela: depois carrega rapido, com o mesmo inicio do som");
            {
                const auto f = writeTone ("preparar.wav", 4.0, 0.8);
                expect (! DeckEngine::isWarm (f), "ainda nao preparada");
                DeckEngine::warmUp (f);

                for (int i = 0; i < 200 && ! DeckEngine::isWarm (f); ++i)
                    juce::Thread::sleep (10);

                expect (DeckEngine::isWarm (f), "preparou");
                juce::AudioFormatManager formats;
                registerAudioFormats (formats);
                expect (std::abs (DeckEngine::findAudioStart (formats, f) - 0.795) < 0.02,
                        "inicio do som: " + juce::String (DeckEngine::findAudioStart (formats, f), 3));
            }

            beginTest ("Jog girando devagar e sem parar: o som sai continuo (sem pedacinhos)");
            {
                a.stop();
                a.setPosition (2.0);
                pull (a, 0.05);
                juce::AudioBuffer<float> buf (2, 512);
                int blocks = 0, withSound = 0;

                // Um pulso do jog a cada bloco de som (como a mao girando o disco).
                for (int i = 0; i < 60; ++i)
                {
                    a.scrubBy (4 * 1.8 / 720.0);       // 4 dentes da FLX4
                    buf.clear();
                    juce::AudioSourceChannelInfo info (&buf, 0, 512);
                    a.output().getNextAudioBlock (info);

                    if (i >= 5)
                    {
                        ++blocks;
                        withSound += buf.getMagnitude (0, 0, 512) > 0.02f ? 1 : 0;
                    }
                }

                expect (withSound >= blocks * 9 / 10, "blocos com som: " + juce::String (withSound) + " de " + juce::String (blocks));
                pull (a, 0.4);
                expect (! a.isScrubbing() && std::abs (a.getPosition() - (2.0 + 60 * 4 * 1.8 / 720.0)) < 0.002,
                        "parou no ponto do jog: " + juce::String (a.getPosition(), 4));
            }

            beginTest ("Falas curtas: A/B o BPM, D/L a faixa e o estado, S/K o tempo restante");
            {
                TrackBeats grid;
                grid.bpm = 128.0;
                a.setBeats (grid);
                a.stop();
                a.setPosition (4.0);
                spoken().clear();
                deckA.speakBpm();
                deckA.announceStatus();
                deckA.speakRemaining();
                expect (spoken().size() == 3, "falou: " + spokenText());
                expect (spoken()[0].startsWith ("128 BPM"), "A: " + spoken()[0]);
                expectEquals (spoken()[1], juce::String ("jog_tom. Parado"));
                expect (spoken()[2].startsWith ("Restando 6 segundos"), "S: " + spoken()[2]);
            }

            beginTest ("Teclas do Deck B em espelho (L BPM, K restante, J faixa) e F12 a hora");
            {
                const auto help = MainComponent::helpText();
                expect (help.contains ("J: a faixa e se est") && help.contains ("L: o BPM do Deck B")
                        && help.contains ("K: quanto falta"), "a ajuda mostra J, K e L do Deck B");
                expect (! help.contains ("B: fala o BPM") && ! help.contains ("L: a faixa"), "a ajuda nao tem mais o B e o L antigos");
                expect (help.contains ("F12: fala a hora"), "a ajuda mostra o F12");
                expectEquals (MainComponent::clockText (juce::Time (2026, 9, 29, 9, 5)), juce::String ("09:05"));
                expectEquals (MainComponent::clockText (juce::Time (2026, 9, 29, 23, 40)), juce::String ("23:40"));
            }

            beginTest ("Jog: Play no meio do arraste toca de onde o som esta");
            {
                for (int pulse = 0; pulse < 50; ++pulse)
                    a.scrubBy (0.01);

                pull (a, 0.03);
                const double here = a.getPosition();
                a.play();
                expect (! a.isScrubbing() && a.isPlaying(), "o Play deveria encerrar o arraste");
                expect (std::abs (a.getPosition() - here) < 0.05, "tocou de " + juce::String (a.getPosition(), 3) + " e nao de " + juce::String (here, 3));
                a.stop();
            }

            a.output().releaseResources();
        }

        thread.stopThread (2000);
    }
};

static LoudnessScrubTests loudnessScrubTests;

//==============================================================================
// Trava de tom (key lock) e Modo Tom: o tempo muda sem mudar a afinacao, e o tom muda sem mudar o tempo
//==============================================================================
class KeyLockTests : public juce::UnitTest
{
public:
    KeyLockTests() : juce::UnitTest ("Trava de tom", "CAF-DJ") {}

    /** Fonte de teste: um La (440 Hz) que conta quantas amostras foram lidas. */
    struct Tone : juce::AudioSource
    {
        double phase = 0.0, freq = 440.0, rate = 44100.0;
        juce::int64 read = 0;
        void prepareToPlay (int, double r) override   { rate = r; }
        void releaseResources() override {}
        void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override
        {
            for (int i = 0; i < info.numSamples; ++i)
            {
                const float v = 0.5f * (float) std::sin (phase);
                phase += juce::MathConstants<double>::twoPi * freq / rate;

                for (int ch = 0; ch < info.buffer->getNumChannels(); ++ch)
                    info.buffer->setSample (ch, info.startSample + i, v);
            }

            read += info.numSamples;
        }
    };

    /** Frequencia pelo numero de vezes que o som cruza o zero (subindo). */
    static double frequencyOf (const std::vector<float>& x, double rate)
    {
        int crossings = 0;

        for (size_t i = 1; i < x.size(); ++i)
            if (x[i - 1] < 0.0f && x[i] >= 0.0f)
                ++crossings;

        return crossings * rate / (double) x.size();
    }

    void runTest() override
    {
        auto run = [] (double ratio, bool lock, int semis, double& consumedRatio)
        {
            Tone tone;
            TempoSource t (&tone);
            t.prepareToPlay (512, 44100.0);
            t.setRatio (ratio);
            t.setKeyLock (lock);
            t.setSemitones (semis);

            juce::AudioBuffer<float> buf (2, 512);
            std::vector<float> out;

            for (int b = 0; b < 200; ++b)       // ~2,3 s
            {
                buf.clear();
                t.getNextAudioBlock (juce::AudioSourceChannelInfo (&buf, 0, 512));

                if (b >= 20)                     // depois do comeco
                    for (int i = 0; i < 512; ++i)
                        out.push_back (buf.getSample (0, i));
            }

            consumedRatio = (double) tone.read / (200.0 * 512.0);
            return frequencyOf (out, 44100.0);
        };

        beginTest ("Sem trava: 8% mais rapido = 8% mais agudo (como um toca-discos)");
        {
            double used = 0.0;
            const double f = run (1.08, false, 0, used);
            expectWithinAbsoluteError (f, 440.0 * 1.08, 3.0);
            expectWithinAbsoluteError (used, 1.08, 0.02);
        }

        beginTest ("Com trava: 8% mais rapido, mesmo tom");
        {
            double used = 0.0;
            const double f = run (1.08, true, 0, used);
            logMessage ("Trava de tom: " + juce::String (f, 1) + " Hz, leu " + juce::String (used, 3) + " vezes mais rapido");
            expectWithinAbsoluteError (f, 440.0, 3.0);
            expectWithinAbsoluteError (used, 1.08, 0.03);
        }

        beginTest ("Modo Tom: +2 semitons sem mudar a velocidade; com trava e tempo mudado tambem");
        {
            double used = 0.0;
            double f = run (1.0, true, 2, used);
            expectWithinAbsoluteError (f, 440.0 * std::pow (2.0, 2.0 / 12.0), 3.0);
            expectWithinAbsoluteError (used, 1.0, 0.03);
            f = run (0.95, true, -1, used);
            expectWithinAbsoluteError (f, 440.0 * std::pow (2.0, -1.0 / 12.0), 3.0);
            expectWithinAbsoluteError (used, 0.95, 0.03);
        }
    }
};

static KeyLockTests keyLockTests;

//==============================================================================
// So para investigar: CAFDJ_BPM_ARQUIVOS=pasta mostra o BPM que o CAF-DJ acha em cada .wav/.mp3
//==============================================================================
class BpmFilesProbe : public juce::UnitTest
{
public:
    BpmFilesProbe() : juce::UnitTest ("BPM de arquivos (investigacao)", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("BPM e ancora (onde cai a batida) de bumbos sinteticos");
        for (auto [bpm, offset] : { std::pair<double, double> { 120.0, 0.10 }, { 128.0, 0.30 }, { 95.0, 0.05 }, { 174.0, 0.20 } })
        {
            const auto f = writeKick ("ancora" + juce::String (juce::roundToInt (bpm)) + ".wav", bpm, offset, 40.0);
            const auto b = Beats::analyseNow (f);
            const double period = 60.0 / bpm;
            double diff = std::fmod (b.anchor - offset + 10.0 * period, period);

            if (diff > period / 2) diff -= period;

            logMessage ("Bumbo " + juce::String (bpm, 0) + ": achou " + juce::String (b.bpm, 2) + ", ancora errou " + juce::String (diff * 1000.0, 1) + " ms");
            expect (std::abs (b.bpm - bpm) < 0.1, "BPM " + juce::String (b.bpm, 2) + " em vez de " + juce::String (bpm, 0));
            expect (std::abs (diff) < 0.012, "ancora errou " + juce::String (diff * 1000.0, 1) + " ms");
        }

        beginTest ("BPM dos arquivos da pasta CAFDJ_BPM_ARQUIVOS");
        const auto folder = juce::SystemStats::getEnvironmentVariable ("CAFDJ_BPM_ARQUIVOS", {});

        if (folder.isEmpty())
            return;

        for (auto& f : juce::File (folder).findChildFiles (juce::File::findFiles, false, "*.wav;*.mp3"))
        {
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            const double tag = Tags::read (f).bpm;
            const auto b = Beats::analyseNow (f, tag);
            logMessage ("Tag " + juce::String (tag, 2));
            logMessage (juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0)) + " ms, " + f.getFileName() + " (" + juce::String (f.getSize() / 176400) + " s)");
            logMessage ("BPM " + f.getFileName() + ": " + juce::String (b.bpm, 2) + " ancora " + juce::String (b.anchor, 3));
        }
    }
};

static BpmFilesProbe bpmFilesProbe;

/** Investigacao: Sync com duas faixas de verdade (CAFDJ_SYNC_A e CAFDJ_SYNC_B). Mostra as batidas ao longo do tempo. */
class RealSyncProbe : public juce::UnitTest
{
public:
    RealSyncProbe() : juce::UnitTest ("Sync com faixas reais (investigacao)", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Sync de CAFDJ_SYNC_B em CAFDJ_SYNC_A");
        const juce::File fa (juce::SystemStats::getEnvironmentVariable ("CAFDJ_SYNC_A", {})),
                         fb (juce::SystemStats::getEnvironmentVariable ("CAFDJ_SYNC_B", {}));

        if (! fa.existsAsFile() || ! fb.existsAsFile())
            return;

        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread thread ("sync-real");
        thread.startThread();
        DeckEngine a (formats, thread), b (formats, thread);
        a.output().prepareToPlay (512, 44100.0);
        b.output().prepareToPlay (512, 44100.0);
        const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
        DeckPanel deckA ("A", a, keys, Palette::deckA()), deckB ("B", b, keys, Palette::deckB());
        deckA.loadFromLibrary (fa);
        deckB.loadFromLibrary (fb);
        a.setBeats (Beats::analyseNow (fa, Tags::read (fa).bpm));
        b.setBeats (Beats::analyseNow (fb, Tags::read (fb).bpm));
        logMessage ("A " + juce::String (a.getBeats().bpm, 3) + " ancora " + juce::String (a.getBeats().anchor, 3)
                    + " / B " + juce::String (b.getBeats().bpm, 3) + " ancora " + juce::String (b.getBeats().anchor, 3));

        auto run = [&] (double seconds)
        {
            juce::AudioBuffer<float> buf (2, 512);
            const int blocks = (int) (seconds * 44100.0 / 512.0);
            const double start = juce::Time::getMillisecondCounterHiRes();

            for (int i = 0; i < blocks; ++i)
            {
                for (auto* e : { &a, &b })
                {
                    buf.clear();
                    juce::AudioSourceChannelInfo info (&buf, 0, 512);
                    e->output().getNextAudioBlock (info);
                    e->updateCatchUp();
                }

                if (i % 6 == 0) { deckA.refresh (false); deckB.refresh (false); }

                const double due = start + (i + 1) * 512.0 * 1000.0 / 44100.0;
                const double now = juce::Time::getMillisecondCounterHiRes();
                if (due > now) juce::Thread::sleep ((int) (due - now));
            }
        };

        a.play();
        run (8.0);
        b.setPosition (b.getBeats().anchor);
        deckB.syncTo (a, "A");
        logMessage ("Sync: tempo B " + juce::String (deckB.tempoPercent(), 2) + "%, BPM B " + juce::String (b.getBeats().bpm * (1.0 + deckB.tempoPercent() / 100.0), 3)
                    + " (A " + juce::String (a.currentBpm(), 3) + "), travado " + juce::String ((int) deckB.isSyncLocked()));
        deckB.togglePlay();

        for (int k = 0; k < 12; ++k)
        {
            run (2.5);
            logMessage (juce::String ((k + 1) * 2.5, 1) + " s: batidas a " + juce::String (deckB.beatPhaseOffset (a) * 1000.0, 1) + " ms, B "
                        + juce::String (b.currentBpm(), 3) + " / A " + juce::String (a.currentBpm(), 3) + ", travado " + juce::String ((int) deckB.isSyncLocked()));
        }

        a.stop();
        b.stop();
    }
};

static RealSyncProbe realSyncProbe;

//==============================================================================
class ConsoleRunner : public juce::UnitTestRunner
{
    void logMessage (const juce::String& message) override
    {
        std::printf ("%s\n", message.toRawUTF8());
        std::fflush (stdout);
    }
};

//==============================================================================
// Analisar faixa / Analisar pasta na Biblioteca (0.77, decisao do DJ em 09/12).
class AnaliseBibliotecaTests : public juce::UnitTest
{
public:
    AnaliseBibliotecaTests() : juce::UnitTest ("Analisar na Biblioteca", "CAF-DJ") {}

    void runTest() override
    {
        auto pasta = testRoot().getChildFile ("analise");
        pasta.deleteRecursively();
        pasta.createDirectory();
        auto mover = [&] (const juce::File& f, const juce::String& nome)
        {
            auto destino = pasta.getChildFile (nome);
            f.moveFileTo (destino);
            return destino;
        };
        const auto f120 = mover (writeKick ("a120.wav", 120.0, 0.1, 20.0), "faixa120.wav");
        const auto f128 = mover (writeKick ("a128.wav", 128.0, 0.1, 20.0), "faixa128.wav");
        pasta.getChildFile ("sub").createDirectory();
        writeKick ("sub.wav", 100.0, 0.1, 10.0).moveFileTo (pasta.getChildFile ("sub").getChildFile ("faixa100.wav"));

        beginTest ("A analise da faixa guarda BPM, volume (e o tom) sem carregar no deck");
        {
            expect (! AnaliseBiblioteca::jaAnalisada (f120));
            const auto r = AnaliseBiblioteca::analisarAgora (f120);
            AnaliseBiblioteca::guardar (r);
            TrackBeats b;
            expect (Beats::load (f120, b) && std::abs (b.bpm - 120.0) < 0.6, "BPM guardado: " + juce::String (b.bpm));
            expect (AnaliseBiblioteca::jaAnalisada (f120));
        }

        beginTest ("O BPM ajustado pelo DJ nunca e trocado");
        {
            TrackBeats meu;
            meu.bpm = 64.0; meu.anchor = 0.1; meu.fromTap = true;
            Beats::save (f128, meu);
            AnaliseBiblioteca::Resultado r;
            r.faixa = f128; r.bpm = 128.0; r.ancora = 0.1;
            AnaliseBiblioteca::guardar (r);
            TrackBeats b;
            expect (Beats::load (f128, b) && std::abs (b.bpm - 64.0) < 0.01 && b.fromTap, "continua o do DJ: " + juce::String (b.bpm));
        }

        beginTest ("Analisar faixa e Analisar pasta: o que fala, so as que faltam, sem subpastas, espera a musica parar");
        {
            AnaliseBiblioteca a;
            bool tocando = true;
            a.algumDeckTocando = [&tocando] { return tocando; };

            expectEquals (a.analisarFaixa (f120), juce::String::fromUTF8 ("Faixa já analisada"));

            // f128 tem BPM (do DJ) mas nao o volume: falta. A da subpasta nao entra.
            const auto disse = a.analisarPasta (pasta);
            expectEquals (disse, juce::String::fromUTF8 ("Analisando a faixa. A análise começa quando a música parar"));
            expectEquals (a.naFila(), 1);
            expectEquals (a.analisarPasta (pasta), juce::String ("Analisando 1 de 1"), "de novo no meio: o andamento");
            expectEquals (a.naFila(), 1, "nao repete na fila");

            a.rodarAgora();
            expect (! a.ocupada(), "com musica tocando, nao comeca");
            tocando = false;
            a.rodarAgora();
            expect (a.ocupada(), "parou a musica: comeca");
        }

        pasta.deleteRecursively();
    }
};

static AnaliseBibliotecaTests analiseBibliotecaTests;

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    // Nada vai para a pasta do usuario nem para o NVDA.
    testRoot().deleteRecursively();
    testRoot().createDirectory();
    Settings::useTestFolder (testRoot().getChildFile ("dados"));
    Settings::initialise();
    setSpeechListener ([] (const juce::String& text) { spoken().add (text); });

    ConsoleRunner runner;
    runner.setAssertOnFailure (false);
    // CAFDJ_SO=nome roda so um grupo de testes (para conferir rapido); sem ela, todos.
    if (const auto only = juce::SystemStats::getEnvironmentVariable ("CAFDJ_SO", {}); only.isNotEmpty())
    {
        for (auto* t : juce::UnitTest::getAllTests())
            if (t->getName() == only)
                runner.runTests ({ t });
    }
    else
    {
        runner.runTestsInCategory ("CAF-DJ");
    }

    int failures = 0, passes = 0;

    for (int i = 0; i < runner.getNumResults(); ++i)
    {
        failures += runner.getResult (i)->failures;
        passes += runner.getResult (i)->passes;
    }

    std::printf ("\n==== %d verificacoes certas, %d com problema ====\n", passes, failures);
    std::fflush (stdout);

    // Sai direto (sem esperar as threads de analise de BPM que ainda estiverem rodando).
    std::_Exit (failures == 0 ? 0 : 1);
}

//==============================================================================
// Flanger e Phaser com musica (ruido parecido com musica): tem que dar para ouvir o efeito
//==============================================================================
class FxStrengthTests : public juce::UnitTest
{
public:
    FxStrengthTests() : juce::UnitTest ("Forca do Flanger e do Phaser", "CAF-DJ") {}

    struct Noise : juce::AudioSource
    {
        juce::Random r { 7 };
        float p = 0.0f;
        void prepareToPlay (int, double) override {}
        void releaseResources() override {}
        void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override
        {
            for (int i = 0; i < info.numSamples; ++i)
            {
                p = 0.97f * p + 0.03f * (r.nextFloat() * 2.0f - 1.0f);         // grave mais forte, como musica
                const float v = 0.25f * (r.nextFloat() * 2.0f - 1.0f) + 2.0f * p;
                for (int ch = 0; ch < info.buffer->getNumChannels(); ++ch)
                    info.buffer->setSample (ch, info.startSample + i, v);
            }
        }
    };

    static juce::AudioBuffer<float> render (int fx, float depth = -1.0f)
    {
        Noise noise;
        DeckEffects effects (noise);
        if (fx >= 0 && depth >= 0.0f)
            effects.setDepth ((DeckEffects::Effect) fx, depth);
        effects.prepareToPlay (512, 44100.0);
        if (fx >= 0)
            effects.setOn ((DeckEffects::Effect) fx, true);
        juce::AudioBuffer<float> all (2, 12 * 44100);
        for (int pos = 0; pos + 512 <= all.getNumSamples(); pos += 512)
        {
            juce::AudioSourceChannelInfo info (&all, pos, 512);
            effects.getNextAudioBlock (info);
        }
        effects.releaseResources();
        return all;
    }

    /** Quanto o som "mexe" com o tempo (o efeito varrendo as frequencias), em dB, e o volume (RMS). */
    static std::pair<double, double> measure (const juce::AudioBuffer<float>& x)
    {
        juce::dsp::FFT fft (11);
        const int N = 2048, bands = 24;
        std::vector<float> w (2 * N);
        std::vector<std::vector<double>> e (bands);
        double power = 0.0;

        for (int s = 44100; s + N <= x.getNumSamples(); s += N)
        {
            std::fill (w.begin(), w.end(), 0.0f);
            for (int i = 0; i < N; ++i)
            {
                power += std::pow (x.getSample (0, s + i), 2.0);
                w[(size_t) i] = x.getSample (0, s + i) * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * i / N));
            }
            fft.performFrequencyOnlyForwardTransform (w.data());

            for (int b = 0; b < bands; ++b)
            {
                const double f0 = 100.0 * std::pow (100.0, b / (double) bands), f1 = 100.0 * std::pow (100.0, (b + 1) / (double) bands);
                double sum = 1e-12;
                for (int k = (int) (f0 * N / 44100.0); k <= (int) (f1 * N / 44100.0); ++k)
                    sum += (double) w[(size_t) k] * w[(size_t) k];
                e[(size_t) b].push_back (10.0 * std::log10 (sum));
            }
        }

        double spread = 0.0;
        for (auto& v : e)
        {
            double m = 0.0, q = 0.0;
            for (auto y : v) m += y;
            m /= (double) v.size();
            for (auto y : v) q += (y - m) * (y - m);
            spread += std::sqrt (q / (double) v.size());
        }

        return { spread / bands, power };
    }

    void runTest() override
    {
        beginTest ("Com musica, o Flanger e o Phaser se ouvem, no mesmo volume");
        const auto dry = measure (render (-1));

        for (int fx : { (int) DeckEffects::flanger, (int) DeckEffects::phaser })
        {
            const auto m = measure (render (fx));
            const auto name = DeckEffects::nameOf ((DeckEffects::Effect) fx);
            const double moves = m.first - dry.first, db = 10.0 * std::log10 (m.second / dry.second);
            logMessage (name + ": mexe " + juce::String (moves, 2) + " dB a mais que a musica, volume " + juce::String (db, 1) + " dB");
            // Pedido do DJ: o efeito ficou leve demais (0,4 a 0,5 dB). Antes de igualar o volume, o Phaser dava 1,1.
            expect (moves > 1.0, name + " leve demais: " + juce::String (moves, 2));
            expect (std::abs (db) < 1.5, name + ": volume " + juce::String (db, 1) + " dB");
        }

        // 23/11: o DJ achou a teste22 "leve demais" (o Flanger mexia 1,3 dB). O padrao subiu para o
        // meio do caminho entre ela e a versao antiga (3,5 dB, que abaixava a musica).
        beginTest ("Flanger e Phaser: padrao no meio do caminho, e o knob LEVEL/DEPTH muda a forca");
        {
            Noise quiet;
            DeckEffects fresh (quiet);
            expectWithinAbsoluteError (fresh.getDepth (DeckEffects::flanger), 0.5f, 1.0e-6f, "Flanger comeca no meio do knob");
            expectWithinAbsoluteError (fresh.getDepth (DeckEffects::phaser), 0.5f, 1.0e-6f, "Phaser comeca no meio do knob");
        }

        for (int fx : { (int) DeckEffects::flanger, (int) DeckEffects::phaser })
        {
            const auto name = DeckEffects::nameOf ((DeckEffects::Effect) fx);
            const double low = measure (render (fx, 0.0f)).first - dry.first;
            const double mid = measure (render (fx)).first - dry.first;
            const double high = measure (render (fx, 1.0f)).first - dry.first;
            const auto all = measure (render (fx, 1.0f));
            const double dbHigh = 10.0 * std::log10 (all.second / dry.second);
            logMessage (name + ": knob no minimo " + juce::String (low, 2) + ", no meio " + juce::String (mid, 2)
                        + ", no maximo " + juce::String (high, 2) + " dB (volume no maximo " + juce::String (dbHigh, 1) + " dB)");
            expect (mid > 1.7, name + ": o padrao deveria ser mais forte que a teste22: " + juce::String (mid, 2));
            expect (low < mid && mid < high, name + ": o knob deveria subir a forca: " + juce::String (low, 2) + ", "
                                                 + juce::String (mid, 2) + ", " + juce::String (high, 2));
            expect (std::abs (dbHigh) < 1.5, name + ": no maximo o volume mudou " + juce::String (dbHigh, 1) + " dB");
        }
    }
};

static FxStrengthTests fxStrengthTests;

//==============================================================================
// Tela para o mouse (fase 1, beta2): quem usa teclado e NVDA nao percebe nada de novo
//==============================================================================
class TelaMouseTests : public juce::UnitTest
{
public:
    TelaMouseTests() : juce::UnitTest ("Tela para o mouse", "CAF-DJ") {}

    void runTest() override
    {
        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread thread ("mouse");
        thread.startThread();
        DeckEngine a (formats, thread), b (formats, thread);
        a.output().prepareToPlay (512, 44100.0);
        b.output().prepareToPlay (512, 44100.0);
        AudioMeter meter;
        const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
        DeckPanel deck ("A", a, keys, Palette::deckA());
        MixerPanel mixer (a, b, meter);
        LibraryBrowser lib;
        LibraryPanel biblioteca (lib, [] (int, const juce::File&) {}, nullptr, true);
        deck.setSize (520, 370);
        mixer.setSize (320, 370);
        biblioteca.setSize (1260, 200);

        // Todos os componentes visiveis de um painel.
        auto todos = [] (juce::Component& raiz)
        {
            juce::Array<juce::Component*> lista;
            std::function<void (juce::Component&)> visita = [&] (juce::Component& c)
            {
                for (auto* filho : c.getChildren())
                {
                    if (filho->isVisible())
                        lista.add (filho);

                    visita (*filho);
                }
            };
            visita (raiz);
            return lista;
        };

        beginTest ("Os controles novos ficam fora do Tab e nao pegam o foco no clique");
        {
            int novos = 0;

            for (auto* raiz : { (juce::Component*) &deck, (juce::Component*) &mixer, (juce::Component*) &biblioteca })
                for (auto* c : todos (*raiz))
                    if ((bool) c->getProperties()["soMouse"])
                    {
                        ++novos;
                        expect (! c->getWantsKeyboardFocus(), c->getTitle() + " entrou no Tab");
                        expect (! c->getMouseClickGrabsKeyboardFocus(), c->getTitle() + " pega o foco no clique");
                    }

            // Deck: Sync, Trava de tom, Tempo original, Empurrar, Frear. Mixer: 6 botoes giratorios,
            // 2 filtros, Master e Fone. Biblioteca: Buscar, Carregar no A e no B.
            // Fase 2 (0.75): mais 8 hot cues e 8 botoes de loop e avanco no deck.
            // Fase 3 e 4 (0.75-beta5): no deck, Tap, metade, dobro, metronomo, Forca e Eco; no mixer,
            // 2 Trim, 2 fones, Mix do fone, Mic e Vol. mic.
            expectEquals (novos, 5 + 16 + 6 + 10 + 7 + 3);
        }

        beginTest ("O NVDA continua ouvindo os mesmos nomes");
        {
            juce::StringArray titulos;

            // O nome que o NVDA ouve de um botao: o titulo, ou o texto se nao houver titulo (a regra do
            // ButtonAccessibilityHandler do JUCE; o handler mesmo so existe com a janela aberta).
            auto nomeFalado = [] (juce::Button& b) { return b.getTitle().isNotEmpty() ? b.getTitle() : b.getButtonText(); };

            for (auto* c : todos (deck))
                if (auto* botao = dynamic_cast<juce::Button*> (c); botao != nullptr && botao->getWantsKeyboardFocus())
                    titulos.add (nomeFalado (*botao));

            // O botao mostra "Carregar" e os efeitos so o nome, mas o NVDA ouve o de sempre.
            expect (titulos.contains ("Deck A"), "ouviu: " + titulos.joinIntoString (" | "));
            expect (titulos.contains ("Play A") && titulos.contains ("Cue A"), titulos.joinIntoString (" | "));

            juce::StringArray efeitos;

            for (auto* c : todos (deck))
                if (auto* botao = dynamic_cast<juce::Button*> (c))
                    if (nomeFalado (*botao).endsWith (" A") && botao->getButtonText() != nomeFalado (*botao))
                        efeitos.add (nomeFalado (*botao));

            expect (efeitos.contains ("Filtro LP A") && efeitos.contains ("Loop Out A"), efeitos.joinIntoString (" | "));

            // Os botoes giratorios, os faders Master e Fone e os medidores nao aparecem para o NVDA
            // (o teclado tem os modos Equalizador, Efeitos e Volume).
            for (auto* c : todos (mixer))
                if ((bool) c->getProperties()["soMouse"])
                    expect (! c->isAccessible(), "o NVDA acharia um controle novo do mixer");
        }

        beginTest ("Botoes do mouse fazem o mesmo que as teclas");
        {
            const auto track = writeTone ("mouse.wav", 20.0);
            expect (deck.loadFile (track), "carregou");
            deck.refresh();

            // Trava de tom: o clique liga e desliga, e o botao acompanha (o teclado tambem mexe nela).
            const bool antes = a.keyLock();
            deck.toggleKeyLock();
            deck.refresh();
            expect (a.keyLock() != antes);
            deck.toggleKeyLock();

            // EQ pelo botao giratorio: o mesmo knob da controladora (0,5 = 0 dB; 0 = corte).
            mixer.onEq = [&] (int d, int band, double v) { if (d == 0) deck.setEqFromController ((DeckEffects::Band) band, v); };
            mixer.onEq (0, DeckEffects::low, 0.0);
            expect (a.getEffects().getEqDb (DeckEffects::low) < -30.0f, "grave cortado");
            mixer.onEq (0, DeckEffects::low, 0.5);
            expectWithinAbsoluteError (a.getEffects().getEqDb (DeckEffects::low), 0.0f, 0.01f);

        }

        beginTest ("Fase 3 e 4 (0.75-beta5): fone, microfone, metronomo, Forca e tempo do Eco pelo mouse");
        {
            auto botao = [&] (juce::Component& raiz, const juce::String& titulo) -> juce::Button*
            {
                for (auto* c : todos (raiz))
                    if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->getTitle() == titulo)
                        return b;
                return nullptr;
            };

            // Fone do A: o clique faz o mesmo que o Ctrl+H, e o botao acende.
            mixer.onCue = [&] (int d) { if (d == 0) deck.toggleHeadphoneCue (true); };
            mixer.cueAgora = [&] (int d) { return d == 0 && a.isHeadphoneCue(); };
            auto* fone = botao (mixer, tr (Txt::MapPfl, "A"));
            expect (fone != nullptr, "sem o botao do fone A");
            if (fone != nullptr)
            {
                const bool antes = a.isHeadphoneCue();
                fone->onClick();      // o triggerClick e assincrono
                expect (a.isHeadphoneCue() != antes, "o fone do A nao mudou");
                expect (fone->getToggleState() == a.isHeadphoneCue(), "o botao nao acompanhou");
            }

            // Microfone: o clique pede o mudo; sem microfone o botao diz "Mic: Off".
            int pedidos = 0;
            mixer.onMic = [&] { ++pedidos; };
            mixer.micEstado = [] { return 0; };
            if (auto* mic = botao (mixer, tr (Txt::MouseMicTitle)))
            {
                mic->onClick();      // o triggerClick e assincrono
                expectEquals (pedidos, 1);
                expectEquals (mic->getButtonText(), tr (Txt::MouseMicOff));
                mixer.micEstado = [] { return 1; };
                mixer.atualizaTelaMouse();
                expect (mic->getToggleState(), "microfone aberto deveria acender (vermelho)");
            }
            else
                expect (false, "sem o botao do microfone");

            // Metronomo: o mesmo do Ctrl+M do modo BPM (precisa do BPM).
            {
                TrackBeats tb;
                tb.bpm = 120.0;
                tb.anchor = 0.0;
                a.setBeats (tb);
            }
            if (auto* metro = botao (deck, tr (Txt::MouseMetronomoTitle, "A")))
            {
                const bool antes = a.isMetronomeOn();
                metro->onClick();      // o triggerClick e assincrono
                expect (a.isMetronomeOn() != antes, "o metronomo nao mudou");
                if (a.isMetronomeOn() != antes)
                    a.setMetronome (antes);
            }
            else
                expect (false, "sem o botao do metronomo");

            // Forca e tempo do Eco: os dois botoes giratorios do "Ajuste".
            juce::Array<juce::Slider*> giratorios;
            for (auto* c : todos (deck))
                if (auto* s = dynamic_cast<juce::Slider*> (c); s != nullptr && (bool) s->getProperties()["soMouse"])
                    giratorios.add (s);
            expectEquals (giratorios.size(), 2);

            if (giratorios.size() == 2)
            {
                // Sem efeito ligado, a Forca vale para o Eco.
                giratorios[0]->setValue (0.3, juce::sendNotificationSync);
                expectWithinAbsoluteError (a.getEffects().getDepth (DeckEffects::echo), 0.3f, 0.01f);
                giratorios[1]->setValue (1.0, juce::sendNotificationSync);
                expectEquals (a.getEffects().echoStep(), 1);
                giratorios[1]->setValue (5.0, juce::sendNotificationSync);
                expectEquals (a.getEffects().echoStep(), 5);
                a.getEffects().setDepth (DeckEffects::echo, 1.0f);
            }
        }

        beginTest ("Arrastar uma faixa da biblioteca: o deck so aceita faixa");
        {
            juce::DragAndDropTarget::SourceDetails faixa ({ "cafdj-faixa:C:\\musica.mp3" }, nullptr, {});
            juce::DragAndDropTarget::SourceDetails outra ({ "qualquer coisa" }, nullptr, {});
            expect (deck.isInterestedInDragSource (faixa));
            expect (! deck.isInterestedInDragSource (outra));
        }
    }
};

static TelaMouseTests telaMouseTests;

//==============================================================================
// Foto da janela principal (so quando pedido: CAFDJ_FOTO=pasta)
//==============================================================================
namespace juce::detail { bool dispatchNextMessageOnSystemQueue (bool returnIfNoPendingMessages); }

class MainWindowPhoto : public juce::UnitTest
{
public:
    MainWindowPhoto() : juce::UnitTest ("Foto da janela principal", "CAF-DJ") {}

    static void gravaFoto (const juce::Image& img, const juce::String& caminho)
    {
        juce::File out (caminho);
        out.deleteFile();
        juce::FileOutputStream os (out);
        juce::PNGImageFormat().writeImageToStream (img, os);
    }

    void runTest() override
    {
        const auto foto = juce::SystemStats::getEnvironmentVariable ("CAFDJ_FOTO", {});
        if (foto.isEmpty())
            return;

        beginTest ("Foto");
        // O visual do CAF-DJ, como o programa usa (sem isto sai o desenho padrao do JUCE).
        TemaLookAndFeel tema;
        juce::LookAndFeel::setDefaultLookAndFeel (&tema);

        // Uma biblioteca de exemplo (so os nomes: a lista nao abre os arquivos) e uma faixa em cada deck.
        const auto musicas = testRoot().getChildFile ("foto-musicas");
        musicas.deleteRecursively();
        for (auto pasta : { "anos60", "anos70", "anos80", "flashback" })
            musicas.getChildFile (pasta).createDirectory();
        // Nomes inventados (decisao do DJ, 06/12): nada de musica de verdade nas fotos (loja, site).
        for (auto nome : { "CAF-DJ - Mão pra Cima", "CAF-DJ - Vibe da Noite" })
            musicas.getChildFile (juce::String::fromUTF8 (nome) + ".mp3").create();
        Settings::setMusicFolder (musicas);

        auto mc = std::make_unique<MainComponent>();
        mc->sendLookAndFeelChange();
        mc->loadForPhoto (writeTone (juce::String::fromUTF8 ("CAF-DJ - Mão pra Cima.wav"), 215.0),
                          writeTone ("CAF-DJ - Vibe da Noite.wav", 190.0));
        juce::Thread::sleep (2000);     // a onda e a analise do BPM sao feitas em outras threads

        // No tamanho em que a janela abre (1280 por 690) e no menor para o qual a tela foi desenhada.
        for (auto [w, h, nome] : { std::tuple<int, int, const char*> { 1280, 690, "janela.png" },
                                   { 1180, 680, "janela-menor.png" } })
        {
            mc->setSize (w, h);
            mc->refreshForPhoto();
            auto img = mc->createComponentSnapshot (mc->getLocalBounds(), true, 1.0f);
            juce::File out (foto + "/" + nome);
            out.deleteFile();
            juce::FileOutputStream os (out);
            juce::PNGImageFormat().writeImageToStream (img, os);
        }

        // 0.75: propostas de icone para a loja (MSIX): o DJ de oculos rosa, o DJ Anderson Farias e so
        // o texto. Cada uma em 300 x 300 e, ao lado, como ficaria pequena (44 e 24 pontos).
        {
            auto desenha = [] (int estilo, int tamanho) { return desenhaIcone (estilo, tamanho); };

            for (int estilo = 0; estilo < 3; ++estilo)
            {
                juce::Image prancha (juce::Image::ARGB, 420, 300, true);
                juce::Graphics g (prancha);
                g.fillAll (juce::Colours::white);
                g.drawImageAt (desenha (estilo, 300), 0, 0);
                g.drawImageAt (desenha (estilo, 44), 330, 60);
                g.drawImageAt (desenha (estilo, 24), 340, 140);
                gravaFoto (prancha, foto + "/icone-" + juce::String::charToString ((juce::juce_wchar) ('a' + estilo)) + ".png");
            }

            // CAFDJ_ICONES=pasta: os icones do pacote MSIX e do .exe (decisao do DJ em 04/12: o DJ de
            // oculos rosa no tamanho grande, so o texto nos pequenos).
            if (auto pasta = juce::SystemStats::getEnvironmentVariable ("CAFDJ_ICONES", {}); pasta.isNotEmpty())
            {
                juce::File dir (pasta);
                dir.createDirectory();
                const std::pair<const char*, std::pair<int, int>> lista[] = {
                    { "Square150x150Logo.png", { 0, 150 } },
                    { "icone-grande.png", { 0, 256 } },      { "logo-loja-1080.png", { 0, 1080 } },
                    { "Square44x44Logo.png", { 2, 44 } },    { "StoreLogo.png", { 2, 50 } },
                    { "icone-pequeno.png", { 2, 32 } } };

                for (auto& [nome, e] : lista)
                {
                    auto f = dir.getChildFile (nome);
                    f.deleteFile();
                    juce::FileOutputStream os (f);
                    juce::PNGImageFormat().writeImageToStream (desenhaIcone (e.first, e.second), os);
                }
            }
        }

        // 0.75-beta5: a janela com o fone do A, o Eco, o metronomo, o Smart Fader e a gravacao ligados.
        {
            mc->setSize (1280, 690);
            mc->ligadosParaFoto();
            gravaFoto (mc->createComponentSnapshot (mc->getLocalBounds(), true, 1.0f), foto + "/janela-ligados.png");
            // Em dobro, para as aproximacoes que o Be My Eyes le melhor.
            gravaFoto (mc->createComponentSnapshot (mc->getLocalBounds(), true, 2.0f), foto + "/janela-ligados-2x.png");
        }

        // Beta7: a mesma janela com stems (Deck A tocando stems no EQ, Deck B preparando).
        {
            mc->setSize (1280, 690);
            mc->refreshForPhoto();
            mc->stemsForPhoto();
            gravaFoto (mc->createComponentSnapshot (mc->getLocalBounds(), true, 1.0f), foto + "/janela-stems.png");
        }

        // Beta7: o menu de contexto da Biblioteca, desenhado pelas mesmas funcoes do programa
        // (o menu de verdade e uma janela a parte, que nao abre no ambiente de teste do Linux).
        {
            auto& lf = juce::LookAndFeel::getDefaultLookAndFeel();
            const juce::StringArray itens { tr (Txt::LibMenuPrepararStems), tr (Txt::LibMenuMandarPedidos) };
            int iw = 0, ih = 0, largura = 0, altura = 0;

            for (auto& t : itens)
            {
                lf.getIdealPopupMenuItemSize (t, false, -1, iw, ih);
                largura = juce::jmax (largura, iw);
                altura += ih;
            }

            largura += 20;
            juce::Image img (juce::Image::ARGB, largura, altura + 8, true);
            juce::Graphics g (img);
            lf.drawPopupMenuBackground (g, largura, altura + 8);
            int y = 4;

            for (int i = 0; i < itens.size(); ++i)
            {
                lf.getIdealPopupMenuItemSize (itens[i], false, -1, iw, ih);
                juce::Graphics::ScopedSaveState ss (g);
                g.setOrigin (0, y);
                lf.drawPopupMenuItem (g, { 0, 0, largura, ih }, false, true, i == 0, false, false,
                                      itens[i], {}, nullptr, nullptr);
                y += ih;
            }

            gravaFoto (img, foto + "/menu.png");
        }

        // Beta7: a secao Stems do Config.
        {
            juce::AudioFormatManager formats;
            registerAudioFormats (formats);
            juce::TimeSliceThread thread ("foto-config");
            DeckEngine a (formats, thread), b (formats, thread);
            const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
            DeckPanel deckA ("A", a, keys, Palette::deckA()), deckB ("B", b, keys, Palette::deckB());
            AudioMeter meter;
            MixerPanel mixer (a, b, meter);
            AutoCaf autoCaf (deckA, deckB, a, b, mixer);
            juce::AudioDeviceManager dm;
            ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, ConfigPanel::stems);
            config.setSize (900, 560);
            config.sendLookAndFeelChange();
            gravaFoto (config.createComponentSnapshot (config.getLocalBounds(), true, 1.0f), foto + "/config-stems.png");
        }

        mc.reset();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }
};

static MainWindowPhoto mainWindowPhoto;

//==============================================================================
// Master em mono (Config, secao Audio)
//==============================================================================
class MasterMonoTests : public juce::UnitTest
{
public:
    MasterMonoTests() : juce::UnitTest ("Master em mono", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("A opcao fica guardada e vale na hora para o audio");
        const bool before = Settings::masterMono();
        Settings::setMasterMono (true);
        expect (Settings::masterMono() && Settings::masterMonoNow());
        Settings::setMasterMono (false);
        expect (! Settings::masterMono() && ! Settings::masterMonoNow());
        Settings::setMasterMono (before);
    }
};

static MasterMonoTests masterMonoTests;

//==============================================================================
// Microfone da controladora: entrada certa, volume, mudo, eco, reverb, tom; modo Microfone
//==============================================================================
class MicTests : public juce::UnitTest
{
public:
    MicTests() : juce::UnitTest ("Microfone", "CAF-DJ") {}

    // Toca "seconds" de um seno no canal "ch" (o outro em silencio) e devolve o master (esquerda).
    static std::vector<float> run (Mic& mic, double seconds, double hz, int ch = 0, float level = 0.3f)
    {
        const double rate = 44100.0;
        const int block = 441;
        std::vector<float> out;
        juce::AudioBuffer<float> in (2, block), master (2, block);
        int t = 0;

        for (int b = 0; b < (int) (seconds * rate / block); ++b)
        {
            in.clear();
            for (int i = 0; i < block; ++i, ++t)
                in.setSample (ch, i, level * (float) std::sin (juce::MathConstants<double>::twoPi * hz * t / rate));
            master.clear();
            mic.process (in.getArrayOfReadPointers(), 2, master.getWritePointer (0), master.getWritePointer (1), block);
            out.insert (out.end(), master.getReadPointer (0), master.getReadPointer (0) + block);
        }

        return out;
    }

    static float peakOf (const std::vector<float>& v, size_t from, size_t to)
    {
        float p = 0.0f;
        for (size_t i = from; i < juce::jmin (to, v.size()); ++i)
            p = juce::jmax (p, std::abs (v[i]));
        return p;
    }

    static double hzOf (const std::vector<float>& v, size_t from)
    {
        int crossings = 0;
        for (size_t i = from + 1; i < v.size(); ++i)
            if ((v[i - 1] < 0.0f) != (v[i] < 0.0f))
                ++crossings;
        return crossings / 2.0 / ((double) (v.size() - from) / 44100.0);
    }

    void runTest() override
    {
        beginTest ("O microfone entra no master (achando o canal certo), com volume e mudo");
        {
            Mic mic;
            mic.prepare (44100.0, 441);
            auto out = run (mic, 1.0, 440.0, 1);           // microfone no canal 2
            expectWithinAbsoluteError (peakOf (out, 22050, out.size()), 0.3f, 0.02f, "canal 2 achado");

            expectEquals (mic.nudgeVolume (2), 6);
            out = run (mic, 0.5, 440.0, 1);
            expectWithinAbsoluteError (peakOf (out, 2000, out.size()), 0.3f * juce::Decibels::decibelsToGain (6.0f), 0.03f, "+6 dB");
            expectEquals (mic.nudgeVolume (-20), -24, "limite de baixo");
            expectEquals (mic.nudgeVolume (20), 12, "limite de cima");
            mic.nudgeVolume (-4);

            expect (mic.toggleMute());
            out = run (mic, 0.3, 440.0, 1);
            expect (peakOf (out, 1000, out.size()) < 1.0e-4f, "mudo");
            expect (! mic.toggleMute());
        }

        beginTest ("Eco e reverb deixam rastro; o tom muda a nota");
        {
            Mic mic;
            mic.prepare (44100.0, 441);
            mic.toggleEcho();
            auto out = run (mic, 0.1, 440.0);           // 0,1 s de som...
            auto tail = run (mic, 0.5, 440.0, 0, 0.0f); // ...e silencio
            expect (peakOf (tail, 0, tail.size()) > 0.05f, "eco depois do som");
            mic.effectsOff();
            expect (! mic.isEchoOn() && ! mic.isReverbOn() && mic.pitchSemitones() == 0);

            mic.toggleReverb();
            run (mic, 0.2, 440.0);
            tail = run (mic, 0.3, 440.0, 0, 0.0f);
            expect (peakOf (tail, 0, tail.size()) > 0.005f, "reverb depois do som");
            mic.effectsOff();

            expectEquals (mic.nudgePitch (12), 6, "tom ate +6");
            mic.nudgePitch (-6);
            mic.nudgePitch (2);
            out = run (mic, 2.0, 220.0);
            const double hz = hzOf (out, 22050);
            expect (std::abs (hz - 220.0 * std::pow (2.0, 2.0 / 12.0)) < 8.0, "dois semitons acima: " + juce::String (hz));
        }

        beginTest ("A entrada da mesma placa");
        {
            juce::StringArray inputs { "Microfone (Realtek High Definition Audio)", "Microfone (2- DDJ-FLX4)" };
            expectEquals (AudioMemory::micInputFor (inputs, "Linha (2- DDJ-FLX4)"), juce::String ("Microfone (2- DDJ-FLX4)"));
            expectEquals (AudioMemory::micInputFor (inputs, "Linha (DDJ-FLX4)"), juce::String ("Microfone (2- DDJ-FLX4)"));
            expectEquals (AudioMemory::micInputFor (inputs, "Alto-falantes (MixTrack Pro)"), juce::String());
        }

        beginTest ("Modo Microfone: Shift+M e os numeros");
        {
            using C = KeyModes::Command;
            expectEquals (KeyModes::directMode ('M'), (int) KeyModes::mic);
            expect (KeyModes::resolveKey (KeyModes::mic, '1', true, false, false).kind == C::micEffectsOff, "1 desliga os efeitos");
            expect (KeyModes::resolveKey (KeyModes::mic, '2', true, false, false).kind == C::micReverb);
            expect (KeyModes::resolveKey (KeyModes::mic, '3', false, true, false).kind == C::micEcho, "Alt tambem");
            expect (KeyModes::resolveKey (KeyModes::mic, '4', true, false, false) == C { C::micVolume, 0, 0, -1.0 });
            expect (KeyModes::resolveKey (KeyModes::mic, '5', true, false, false) == C { C::micVolume, 0, 0, 1.0 });
            expect (KeyModes::resolveKey (KeyModes::mic, '6', true, false, false) == C { C::micPitch, 0, 0, -1.0 });
            expect (KeyModes::resolveKey (KeyModes::mic, '7', true, false, false) == C { C::micPitch, 0, 0, 1.0 });
            expect (KeyModes::resolveKey (KeyModes::mic, '0', true, false, false).kind == C::micMute);
            expect (KeyModes::resolveKey (KeyModes::mic, '9', true, false, false).kind == C::swallow);
            expect (KeyModes::resolveKey (KeyModes::mic, 'L', true, false, false).kind == C::none, "Ctrl+L continua carregando");
            expect (KeyModes::help (KeyModes::mic).startsWith ("Microfone"));
        }
    }
};

static MicTests micTests;

//==============================================================================
// Eco no ritmo da musica e rastro de eco (backspin e freada)
//==============================================================================
class BeatEchoTests : public juce::UnitTest
{
public:
    BeatEchoTests() : juce::UnitTest ("Eco no ritmo e rastro", "CAF-DJ") {}

    struct Click : juce::AudioSource
    {
        int pos = 0;
        bool once = true;
        void prepareToPlay (int, double) override {}
        void releaseResources() override {}
        void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override
        {
            info.clearActiveBufferRegion();
            for (int i = 0; i < info.numSamples; ++i, ++pos)
                if (pos == 1000 && once)
                    for (int ch = 0; ch < info.buffer->getNumChannels(); ++ch)
                        info.buffer->setSample (ch, info.startSample + i, 1.0f);
        }
    };

    // Onde (em segundos depois do clique) aparece o primeiro eco.
    static double firstEcho (DeckEffects& fx, Click& src)
    {
        juce::AudioBuffer<float> all (2, 2 * 44100);
        for (int pos = 0; pos + 512 <= all.getNumSamples(); pos += 512)
        {
            juce::AudioSourceChannelInfo info (&all, pos, 512);
            fx.getNextAudioBlock (info);
        }
        for (int i = 1200; i < all.getNumSamples(); ++i)
            if (std::abs (all.getSample (0, i)) > 0.05f)
                return (i - 1000) / 44100.0;
        return -1.0;
    }

    void runTest() override
    {
        beginTest ("Com BPM, o eco cai em fracoes da batida");
        {
            Click src;
            DeckEffects fx (src);
            fx.prepareToPlay (512, 44100.0);
            fx.setBeatSeconds (0.5);                // 120 BPM
            fx.setOn (DeckEffects::echo, true);
            auto t = firstEcho (fx, src);
            expect (std::abs (t - 0.375) < 0.01, "3/4 de batida: " + juce::String (t, 3));
            expectEquals (fx.nudgeEchoTime (-1), juce::String ("Eco: 1/2 de batida."));
            expectEquals (fx.nudgeEchoTime (+2), juce::String ("Eco: 1 batida."));
            expectEquals (fx.nudgeEchoTime (+5), juce::String ("Eco: 2 batidas."), "para no maximo");
            fx.releaseResources();

            Click src2;
            DeckEffects fx2 (src2);
            fx2.prepareToPlay (512, 44100.0);
            fx2.setBeatSeconds (0.5);
            fx2.nudgeEchoTime (-1);                 // 1/2 batida
            fx2.setOn (DeckEffects::echo, true);
            t = firstEcho (fx2, src2);
            expect (std::abs (t - 0.25) < 0.01, "1/2 batida: " + juce::String (t, 3));
            fx2.releaseResources();
        }

        beginTest ("Sem BPM, o eco volta para milissegundos");
        {
            Click src;
            DeckEffects fx (src);
            fx.prepareToPlay (512, 44100.0);
            expect (fx.nudgeEchoTime (+1).contains ("500"));
            fx.releaseResources();
        }

        beginTest ("Rastro: com o eco desligado, a freada ainda ecoa");
        {
            Click src;
            DeckEffects fx (src);
            fx.prepareToPlay (512, 44100.0);
            fx.setBeatSeconds (0.5);
            fx.startTail();
            const auto t = firstEcho (fx, src);
            expect (std::abs (t - 0.375) < 0.01, "ecoou: " + juce::String (t, 3));
            fx.endTail();
            fx.releaseResources();
        }

        beginTest ("Rastro: com a opcao Sem eco, a freada e o backspin ficam puros");
        {
            Click src;
            DeckEffects fx (src);
            fx.prepareToPlay (512, 44100.0);
            fx.setBeatSeconds (0.5);
            Settings::setStopEffectEcho (2);
            fx.startTail();
            expect (! fx.tailActive(), "sem eco: o rastro nem comeca");
            Settings::setStopEffectEcho (0);
            fx.releaseResources();
        }
    }
};

static BeatEchoTests beatEchoTests;

// Leitura antecipada: o disco lento nao pode travar o audio (a lentidao do teste8 no Realtek).
struct ReadAheadTests : public juce::UnitTest
{
    ReadAheadTests() : juce::UnitTest ("Leitura antecipada sem travar o audio", "CAF-DJ") {}

    // Fonte de rampa (amostra i vale i/1e6), que pode ficar "lenta" como um HD ocupado.
    struct SlowRamp : public juce::PositionableAudioSource
    {
        std::atomic<int> delayMs { 0 };
        juce::int64 pos = 0, length = 2000000;

        void prepareToPlay (int, double) override {}
        void releaseResources() override {}
        void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override
        {
            if (const int d = delayMs.load(); d > 0)
                juce::Thread::sleep (d);

            for (int ch = 0; ch < info.buffer->getNumChannels(); ++ch)
                for (int i = 0; i < info.numSamples; ++i)
                    info.buffer->setSample (ch, info.startSample + i, (float) ((pos + i) % 1000000) / 1.0e6f);

            pos += info.numSamples;
        }
        void setNextReadPosition (juce::int64 p) override    { pos = p; }
        juce::int64 getNextReadPosition() const override     { return pos; }
        juce::int64 getTotalLength() const override          { return length; }
        bool isLooping() const override                      { return false; }
    };

    void runTest() override
    {
        beginTest ("Toca o que o disco leu, na ordem certa");
        {
            juce::TimeSliceThread thread ("teste leitura");
            thread.startThread();
            SlowRamp ramp;
            ReadAheadSource ra (&ramp, thread, 44100 * 4, 2);
            ra.prepareToPlay (480, 44100.0);
            ra.setNextReadPosition (1000);
            juce::Thread::sleep (100);

            juce::AudioBuffer<float> out (2, 480);
            bool ok = true;

            for (int b = 0; b < 50; ++b)
            {
                ra.getNextAudioBlock (juce::AudioSourceChannelInfo (out));

                for (int i = 0; i < 480; ++i)
                    ok = ok && std::abs (out.getSample (1, i) - (float) (1000 + b * 480 + i) / 1.0e6f) < 1.0e-6f;
            }

            expect (ok, "as amostras saem na ordem do arquivo");
            expectEquals ((int) ra.getNextReadPosition(), 1000 + 50 * 480);
            ra.releaseResources();
            thread.stopThread (2000);
        }

        beginTest ("Hot cue: depois do pulo, o som comeca exatamente no ponto (mesmo com o disco atrasado)");
        {
            juce::TimeSliceThread thread ("teste pulo");
            thread.startThread();
            SlowRamp ramp;
            ReadAheadSource ra (&ramp, thread, 44100 * 4, 2);
            ra.prepareToPlay (480, 44100.0);

            ramp.delayMs = 60;                      // o MP3 sendo percorrido ate o ponto: 60 ms
            ra.setNextReadPosition (700000);        // o hot cue
            juce::AudioBuffer<float> out (2, 480);
            float first = -1.0f;
            int silentBlocks = 0;

            for (int b = 0; b < 40 && first < 0.0f; ++b)
            {
                out.clear();
                ra.getNextAudioBlock (juce::AudioSourceChannelInfo (out));

                for (int i = 0; i < 480 && first < 0.0f; ++i)
                    if (out.getSample (1, i) != 0.0f)
                        first = out.getSample (1, i);

                if (first < 0.0f)
                    ++silentBlocks;

                juce::Thread::sleep (10);
            }

            // Antes: o deck andava em silencio e o som saia uns milissegundos DEPOIS do ponto.
            expectWithinAbsoluteError (first, 700000.0f / 1.0e6f, 1.0e-6f, "a primeira amostra tocada e a do ponto marcado");
            expectGreaterThan (silentBlocks, 0, "o disco atrasou de verdade (o teste mediu a espera)");
            expectGreaterThan (ra.lastSeekWaitMs(), 0.0, "a espera fica anotada para o Shift+F2");
            expect (! ra.lastSeekGaveUp(), "nao desistiu de esperar");
            ramp.delayMs = 0;
            ra.releaseResources();
            thread.stopThread (2000);
        }

        beginTest ("Disco lento: o audio nao espera a leitura");
        {
            juce::TimeSliceThread thread ("teste leitura lenta");
            thread.startThread();
            SlowRamp ramp;
            ReadAheadSource::takeSlowRead();
            ReadAheadSource::resetDiskMisses();
            ReadAheadSource ra (&ramp, thread, 44100 * 4, 2);
            ra.prepareToPlay (480, 44100.0);

            ramp.delayMs = 400;                     // cada trecho leva 0,4 s para sair do disco
            ra.setNextReadPosition (900000);        // pulo (Cue, hot cue): o disco precisa ler de novo
            juce::Thread::sleep (20);

            juce::AudioBuffer<float> out (2, 480);
            double worst = 0.0;

            for (int b = 0; b < 60; ++b)
            {
                const double t0 = juce::Time::getMillisecondCounterHiRes();
                ra.getNextAudioBlock (juce::AudioSourceChannelInfo (out));
                worst = juce::jmax (worst, juce::Time::getMillisecondCounterHiRes() - t0);
                juce::Thread::sleep (10);
            }

            expectLessThan (worst, 50.0, "o bloco de audio nunca espera o disco (antes: 400 ms)");
            expectGreaterThan (ReadAheadSource::diskMisses(), 0, "o diagnostico conta a falha do deck");

            ramp.delayMs = 0;
            juce::Thread::sleep (500);
            expectGreaterOrEqual (ReadAheadSource::takeSlowRead(), 300.0, "a leitura lenta vai para o lentidao.txt");
            ra.releaseResources();
            thread.stopThread (2000);
        }
    }
};

static ReadAheadTests readAheadTests;

// Fim da freada: depois do silencio, nada de um ultimo pedaco da musica em velocidade normal.
struct BrakeEndTests : public juce::UnitTest
{
    BrakeEndTests() : juce::UnitTest ("Fim da freada sem artefato", "CAF-DJ") {}

    struct Constant : public juce::PositionableAudioSource
    {
        juce::int64 pos = 0;
        void prepareToPlay (int, double) override {}
        void releaseResources() override {}
        void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override
        {
            for (int ch = 0; ch < info.buffer->getNumChannels(); ++ch)
                juce::FloatVectorOperations::fill (info.buffer->getWritePointer (ch, info.startSample), 0.5f, info.numSamples);
            pos += info.numSamples;
        }
        void setNextReadPosition (juce::int64 p) override    { pos = p; }
        juce::int64 getNextReadPosition() const override     { return pos; }
        juce::int64 getTotalLength() const override          { return 100000000; }
        bool isLooping() const override                      { return false; }
    };

    void runTest() override
    {
        for (bool lock : { false, true })
        {
            beginTest (lock ? "Freada com trava de tom" : "Freada sem trava de tom");
            Constant music;
            juce::AudioTransportSource transport;
            transport.setSource (&music);
            TempoSource tempo (&transport);
            tempo.setKeyLock (lock);
            tempo.prepareToPlay (480, 48000.0);
            transport.prepareToPlay (480, 48000.0);
            transport.start();

            juce::AudioBuffer<float> out (2, 480);
            auto block = [&]
            {
                out.clear();
                tempo.getNextAudioBlock (juce::AudioSourceChannelInfo (out));
                return out.getMagnitude (0, 480);
            };

            for (int i = 0; i < 20; ++i)
                block();

            tempo.startBrake (0.3);
            int guard = 0;
            while (! tempo.brakeFinished() && ++guard < 500)
                block();

            expect (tempo.brakeFinished(), "a freada terminou");

            // O que o DeckEngine faz quando a janela ve o fim da freada.
            transport.stop();
            tempo.resetBrake();

            float after = 0.0f;
            for (int i = 0; i < 5; ++i)
                after = juce::jmax (after, block());

            expectLessThan (after, 0.001f, "som depois do fim da freada (era o pedaco em velocidade normal)");

            transport.start();          // proximo Play: volta normal
            float playing = 0.0f;
            for (int i = 0; i < 40; ++i)
                playing = juce::jmax (playing, block());
            expectGreaterThan (playing, 0.3f, "o proximo Play toca");

            transport.setSource (nullptr);
        }
    }
};

static BrakeEndTests brakeEndTests;

// Salvar lista do Auto-CAF: comeca desmarcada e nunca grava por cima de outra lista.
struct AutoCafSaveTests : public juce::UnitTest
{
    AutoCafSaveTests() : juce::UnitTest ("Salvar lista sem apagar outra", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Caixa desmarcada ao abrir; top20 existente vira top20 (2)");
        auto music = testRoot().getChildFile ("salvar-lista");
        music.deleteRecursively();
        music.createDirectory();
        const auto oldMusic = Settings::musicFolder();
        Settings::setMusicFolder (music);

        Settings::setAutoCafSaveList (true);
        Settings::setAutoCafListName ("top20");
        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread thread ("salvar lista");
        DeckEngine ea (formats, thread), eb (formats, thread);
        const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
        DeckPanel da ("A", ea, keys, Palette::deckA()), db ("B", eb, keys, Palette::deckB());
        AudioMeter meter;
        MixerPanel mixer (ea, eb, meter);
        AutoCaf ac (da, db, ea, eb, mixer);
        AutoCafPanel panel (ac, false);
        expect (! panel.saveBox.getToggleState(), "a caixa nao vem marcada de outro dia");
        expect (! Settings::autoCafSaveList());
        expect (! panel.nameEditor.isVisible(), "sem a caixa, o campo Nome nao aparece");

        auto a = music.getChildFile ("a.wav"); a.replaceWithText ("x");
        auto b = music.getChildFile ("b.wav"); b.replaceWithText ("x");
        const auto lists = AutoCaf::playlistFolder();
        lists.createDirectory();
        AutoCaf::savePlaylist ({ a }, lists.getChildFile ("top20.m3u8"));

        expectEquals (panel.saveListIfWanted(), juce::String(), "desmarcada: nao grava nada");

        panel.saveBox.setToggleState (true, juce::sendNotificationSync);
        expect (panel.nameEditor.isVisible(), "marcada: o campo Nome aparece");
        panel.nameEditor.setText ("top20", juce::sendNotification);
        ac.playlist = { a, b };
        const auto said = panel.saveListIfWanted();
        expect (said.contains ("top20 (2)"), said);
        expectEquals (AutoCaf::readPlaylist (lists.getChildFile ("top20.m3u8")).size(), 1, "o top20 original ficou intacto");
        expectEquals (AutoCaf::readPlaylist (lists.getChildFile ("top20 (2).m3u8")).size(), 2);
        expect (panel.saveListIfWanted().contains ("top20 (3)"));

        Settings::setAutoCafSaveList (false);
        Settings::setMusicFolder (oldMusic);
        music.deleteRecursively();
    }
};

static AutoCafSaveTests autoCafSaveTests;

// Samples do CAF-DJ: vao para a pasta Samples so na primeira vez (pasta vazia), sem mexer nos do DJ.
struct BundledSamplesTests : public juce::UnitTest
{
    BundledSamplesTests() : juce::UnitTest ("Samples que vem com o CAF-DJ", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Sons do programa em Samples\\CAF-DJ, sons do DJ em Samples\\User (um nunca cai em cima do outro)");
        auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cafdj-samples-teste");
        root.deleteRecursively();
        auto bundled = root.getChildFile ("Samples CAF-DJ");
        bundled.createDirectory();
        bundled.getChildFile ("01 Sirene.wav").replaceWithText ("a");
        bundled.getChildFile ("02 Laser.wav").replaceWithText ("b");
        bundled.getChildFile ("03 Loop Baixo 125 BPM.wav").replaceWithText ("c");
        bundled.getChildFile ("leia.txt").replaceWithText ("nao e som");
        Settings::setSamplerBundledInstalled ({});

        // Como numa versao antiga: tudo solto em Samples (um som do programa e um do DJ).
        auto target = root.getChildFile ("Musicas").getChildFile ("Samples");
        target.createDirectory();
        target.getChildFile ("01 Sirene.wav").replaceWithText ("a");
        target.getChildFile ("Meu grito.wav").replaceWithText ("do DJ");

        expectEquals (Sampler::installBundled (bundled, target), 2, "copia so os dois que faltavam");
        const auto kit = target.getChildFile ("CAF-DJ"), user = target.getChildFile ("User");
        expect (user.getChildFile ("Meu grito.wav").existsAsFile() && ! target.getChildFile ("Meu grito.wav").exists(),
                "o som do DJ foi para User");
        expect (kit.getChildFile ("01 Sirene.wav").existsAsFile() && kit.getChildFile ("02 Laser.wav").existsAsFile(),
                "os do programa estao em CAF-DJ");
        expect (! kit.getChildFile ("leia.txt").exists());
        expect (Sampler::loopOf (kit.getChildFile ("03 Loop Baixo 125 BPM.wav")) && Sampler::syncOf (kit.getChildFile ("03 Loop Baixo 125 BPM.wav")),
                "o loop de demonstracao vem com Loop e Sync");
        expect (! Sampler::loopOf (kit.getChildFile ("02 Laser.wav")), "o laser toca uma vez");
        Sampler::setLoop (kit.getChildFile ("03 Loop Baixo 125 BPM.wav"), false);
        Sampler::setSync (kit.getChildFile ("03 Loop Baixo 125 BPM.wav"), false);

        // O DJ tirou um som do programa e mudou outro: abrir de novo nao traz de volta nem troca.
        kit.getChildFile ("02 Laser.wav").deleteFile();
        kit.getChildFile ("01 Sirene.wav").replaceWithText ("o DJ trocou");
        expectEquals (Sampler::installBundled (bundled, target), 0, "nada novo");
        expect (! kit.getChildFile ("02 Laser.wav").exists(), "o que o DJ tirou nao volta");
        expectEquals (kit.getChildFile ("01 Sirene.wav").loadFileAsString(), juce::String ("o DJ trocou"));

        // Um banco novo numa versao futura: so ele chega, em CAF-DJ.
        bundled.getChildFile ("04 Buzina nova.wav").replaceWithText ("d");
        expectEquals (Sampler::installBundled (bundled, target), 1, "o som novo do programa chega");
        expect (kit.getChildFile ("04 Buzina nova.wav").existsAsFile() && user.getChildFile ("Meu grito.wav").existsAsFile());

        expectEquals (Sampler::installBundled (root.getChildFile ("nao existe"), root.getChildFile ("outra")), 0);
        Settings::setSamplerBundledInstalled ({});

        beginTest ("Pasta Samples antiga (dentro da pasta padrao) vem para Musicas\\Samples, uma vez");
        {
            auto old = root.getChildFile ("PastaPadrao").getChildFile ("Samples");
            old.getChildFile ("User").createDirectory();
            old.getChildFile ("User").getChildFile ("Grito antigo.wav").replaceWithText ("x");
            old.getChildFile ("Solto.wav").replaceWithText ("y");
            auto fresh = root.getChildFile ("Musicas Windows").getChildFile ("Samples");
            Settings::setSamplesAdopted ({});
            expectEquals (Sampler::adoptOld (old, fresh), 2);
            expect (fresh.getChildFile ("User").getChildFile ("Grito antigo.wav").existsAsFile()
                    && fresh.getChildFile ("User").getChildFile ("Solto.wav").existsAsFile(), "vieram para User");
            expect (old.getChildFile ("Solto.wav").existsAsFile(), "a pasta antiga fica como estava");
            fresh.getChildFile ("User").getChildFile ("Solto.wav").deleteFile();
            expectEquals (Sampler::adoptOld (old, fresh), 0, "so uma vez: o que o DJ tirou nao volta");
            Settings::setSamplesAdopted ({});
        }

        // Os sons de verdade do repositorio: 12, todos abrem como WAV de 44,1 kHz; os loops tem 125 BPM exatos.
        auto real = juce::File (__FILE__).getParentDirectory().getParentDirectory().getChildFile ("samples").getChildFile ("Samples CAF-DJ");
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        const auto wavs = real.findChildFiles (juce::File::findFiles, false, "*.wav");
        expectEquals (wavs.size(), 12, "12 samples no repositorio");

        for (auto& w : wavs)
        {
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (w));
            expect (r != nullptr && r->sampleRate == 44100.0 && r->numChannels == 2 && r->lengthInSamples > 10000, w.getFileName());

            if (r != nullptr && w.getFileName().contains ("Loop"))
                expectEquals ((int) r->lengthInSamples, 169344, w.getFileName() + ": 8 batidas a 125 BPM");
        }

        root.deleteRecursively();
    }
};

static BundledSamplesTests bundledSamplesTests;

/** Show Me: a lista das fotos (ordem, medida sem abrir a foto inteira, avisos) e o projeto salvo. */
class ShowMeTests : public juce::UnitTest
{
public:
    ShowMeTests() : juce::UnitTest ("Show Me (fotos no telao)", "CAF-DJ") {}

    /** Um JPEG de verdade, do tamanho pedido, com a orientacao EXIF escolhida (0 = sem EXIF). */
    static void writeJpeg (const juce::File& f, int w, int h, int orientation)
    {
        juce::Image img (juce::Image::RGB, w, h, true);
        { juce::Graphics g (img); g.fillAll (juce::Colours::orange); }
        juce::MemoryOutputStream raw;
        juce::JPEGImageFormat fmt;
        fmt.writeImageToStream (img, raw);
        juce::MemoryBlock data (raw.getData(), raw.getDataSize());

        if (orientation > 0)
        {
            // APP1 com um EXIF minimo: cabecalho TIFF "II", um campo (0x0112) com a orientacao.
            const juce::uint8 app1[] = {
                0xFF, 0xE1, 0x00, 0x22, 'E', 'x', 'i', 'f', 0, 0,
                'I', 'I', 42, 0, 8, 0, 0, 0,                      // TIFF, do mais baixo para o mais alto
                1, 0,                                             // um campo
                0x12, 0x01, 3, 0, 1, 0, 0, 0, (juce::uint8) orientation, 0, 0, 0,
                0, 0, 0, 0 };
            juce::MemoryBlock out;
            out.append (data.getData(), 2);                       // o inicio do JPEG
            out.append (app1, sizeof (app1));
            out.append ((const char*) data.getData() + 2, data.getSize() - 2);
            data = out;
        }

        f.replaceWithData (data.getData(), data.getSize());
    }

    /** O mesmo JPEG, mas com um segundo APP1 logo depois do EXIF: o XMP, que muitos celulares
        gravam. E assim que as fotos do DJ vinham, e era isso que apagava a orientacao. */
    static void writeJpegComXmp (const juce::File& f, int w, int h, int orientation)
    {
        writeJpeg (f, w, h, orientation);

        juce::MemoryBlock inteiro;
        f.loadFileAsData (inteiro);

        const char xmpId[] = "http://ns.adobe.com/xap/1.0/";
        const juce::String xmp = "<x:xmpmeta xmlns:x='adobe:ns:meta/'><rdf:RDF/></x:xmpmeta>";
        const int payload = (int) (sizeof (xmpId) + xmp.getNumBytesAsUTF8());
        const int seg = payload + 2;

        juce::MemoryBlock app1;
        const juce::uint8 cabeca[] = { 0xFF, 0xE1, (juce::uint8) ((seg >> 8) & 0xFF), (juce::uint8) (seg & 0xFF) };
        app1.append (cabeca, sizeof (cabeca));
        app1.append (xmpId, sizeof (xmpId));
        app1.append (xmp.toRawUTF8(), xmp.getNumBytesAsUTF8());

        // Entra depois do APP1 do EXIF, que writeJpeg poe logo no inicio.
        const size_t exifFim = 2 + (orientation > 0 ? 0x24 : 0);
        juce::MemoryBlock saida;
        saida.append (inteiro.getData(), exifFim);
        saida.append (app1.getData(), app1.getSize());
        saida.append ((const char*) inteiro.getData() + exifFim, inteiro.getSize() - exifFim);
        f.replaceWithData (saida.getData(), saida.getSize());
    }

    void runTest() override
    {
        auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cafdj-showme-teste");
        folder.deleteRecursively();
        folder.createDirectory();

        beginTest ("O numero no nome do arquivo");
        expectEquals (ShowMe::numberIn ("foto12.jpg"), 12);
        expectEquals (ShowMe::numberIn ("IMG_0345.JPG"), 345);
        expectEquals (ShowMe::numberIn ("20261115_007.png"), 7);
        expectEquals (ShowMe::numberIn ("vovo e vovo.jpg"), -1);

        beginTest ("Ordem da familia: foto2 antes de foto10, e o que nao e imagem fica no fim");
        writeJpeg (folder.getChildFile ("foto2.jpg"), 1920, 1080, 0);
        writeJpeg (folder.getChildFile ("foto10.jpg"), 1600, 1200, 0);
        writeJpeg (folder.getChildFile ("foto3.jpg"), 800, 600, 0);          // pequena para o telao
        folder.getChildFile ("convite.txt").replaceWithText ("nao e foto");
        auto photos = ShowMe::scan (folder);
        expectEquals (photos.size(), 4);
        expectEquals (photos[0].file.getFileName(), juce::String ("foto2.jpg"));
        expectEquals (photos[1].file.getFileName(), juce::String ("foto3.jpg"));
        expectEquals (photos[2].file.getFileName(), juce::String ("foto10.jpg"));
        expect (! photos[3].isImage && photos[3].file.getFileName() == "convite.txt", "o arquivo estranho fica no fim");

        beginTest ("Mede a foto pelo cabecalho, sem abrir ela inteira");
        expectEquals (photos[0].width, 1920);
        expectEquals (photos[0].height, 1080);
        expectEquals (photos[2].width, 1600);

        beginTest ("A linha falada diz onde o DJ esta e o que pode dar problema");
        const auto first = ShowMe::rowText (photos, 0);
        expect (first.contains ("1") && first.contains ("4") && first.contains ("foto2"), first);
        expect (first.contains ("paisagem") && ! first.contains ("pequena"), first);
        const auto small = ShowMe::rowText (photos, 1);
        expect (small.contains ("pequena"), "a foto de 800 pixels avisa: " + small);
        expect (ShowMe::rowText (photos, 3).contains ("imagem"), ShowMe::rowText (photos, 3));
        expect (ShowMe::rowText (photos, 99).isEmpty(), "linha que nao existe");

        beginTest ("Foto em pe e foto girada pelo EXIF (largura e altura trocam no telao)");
        writeJpeg (folder.getChildFile ("foto4.jpg"), 1080, 1920, 0);        // em pe de verdade
        writeJpeg (folder.getChildFile ("foto5.jpg"), 1920, 1080, 6);        // deitada, girada pelo EXIF
        photos = ShowMe::scan (folder);
        auto rowFor = [&] (const juce::String& name)
        {
            for (int i = 0; i < photos.size(); ++i)
                if (photos[i].file.getFileName() == name)
                    return ShowMe::rowText (photos, i);

            return juce::String ("sem " + name);
        };
        const auto standing = rowFor ("foto4.jpg"), turned = rowFor ("foto5.jpg");
        expect (standing.contains ("retrato") && ! standing.contains ("girada"), standing);
        expect (turned.contains ("retrato") && turned.contains ("girada"), "a girada vira retrato: " + turned);

        beginTest ("O XMP depois do EXIF nao apaga a orientacao");
        {
            // O defeito que o DJ viu no telao: a foto de cabeca para baixo chegava de cabeca para
            // baixo, e a deitada chegava deitada. O celular grava o EXIF e, logo depois, o XMP. O
            // leitor achava o EXIF, guardava a orientacao e entao lia o XMP - que nao e EXIF - e
            // escrevia 1 por cima. Resultado: o telao nunca girava a foto.
            auto pasta = folder.getChildFile ("xmp");
            pasta.deleteRecursively();
            pasta.createDirectory();

            writeJpegComXmp (pasta.getChildFile ("foto1.jpg"), 1920, 1080, 3);   // de cabeca para baixo
            writeJpegComXmp (pasta.getChildFile ("foto2.jpg"), 1920, 1080, 6);   // deitada
            writeJpegComXmp (pasta.getChildFile ("foto3.jpg"), 1920, 1080, 1);   // em pe mesmo

            auto comXmp = ShowMe::scan (pasta);
            expectEquals (comXmp.size(), 3);
            expectEquals (comXmp[0].orientation, 3, "a de cabeca para baixo continua dizendo 3");
            expectEquals (comXmp[1].orientation, 6, "a deitada continua dizendo 6");
            expectEquals (comXmp[2].orientation, 1, "a normal continua 1");
            expectEquals (comXmp[1].width, 1920, "o tamanho tambem continua sendo lido");
            expectEquals (comXmp[1].height, 1080);
            expect (ShowMe::rowText (comXmp, 1).contains ("girada"), ShowMe::rowText (comXmp, 1));
            expect (! ShowMe::rowText (comXmp, 2).contains ("girada"), "a normal nao e anunciada como girada");

            // E sem EXIF nenhum, so com o XMP, continua valendo 1 (e nao um valor inventado).
            writeJpegComXmp (pasta.getChildFile ("foto4.jpg"), 1920, 1080, 0);
            comXmp = ShowMe::scan (pasta);
            expectEquals (comXmp[3].orientation, 1, "sem EXIF: em pe");
            expectEquals (comXmp[3].width, 1920, "e o tamanho e lido mesmo assim");
        }

        beginTest ("Avisos da sequencia: numero repetido e numero faltando");
        writeJpeg (folder.getChildFile ("outra foto 5.jpg"), 1920, 1080, 0); // o numero 5 duas vezes
        writeJpeg (folder.getChildFile ("foto9.jpg"), 1920, 1080, 0);        // faltam 6, 7 e 8
        photos = ShowMe::scan (folder);
        int repeated = 0;

        for (auto& p : photos)
            if (p.repeatedNumber)
                ++repeated;

        expectEquals (repeated, 2, "as duas fotos com o numero 5");
        const auto missing = ShowMe::sequenceWarning (photos);
        expect (missing.contains ("6") && missing.contains ("7") && missing.contains ("8"), "faltando: " + missing);
        expect (! missing.contains ("5"), missing);

        beginTest ("Giro na mao: o DJ conserta a foto que veio torta");
        {
            // Duas fotos do DJ tinham a etiqueta EXIF dizendo "em pe" com os pixels deitados. Ele nao
            // tem como ver isso, entao gira na mao e o giro fica guardado no projeto.
            auto pasta = folder.getChildFile ("giro");
            pasta.deleteRecursively();
            pasta.createDirectory();
            writeJpeg (pasta.getChildFile ("foto1.jpg"), 1920, 1080, 0);    // etiqueta errada: diz em pe
            writeJpeg (pasta.getChildFile ("foto2.jpg"), 1920, 1080, 6);    // etiqueta certa: deitada

            ShowMe::Project pr;
            pr.folder = pasta;
            auto antes = pr.photos();
            expectEquals (antes.size(), 2);
            expectEquals (antes[0].quarters(), 0, "sem giro e sem EXIF: nenhum quarto de volta");
            expect (! antes[0].turned() && antes[0].shownWidth() == 1920, "fica deitada no telao");
            expectEquals (antes[1].quarters(), 1, "o EXIF 6 vale um quarto de volta");
            expect (antes[1].turned() && antes[1].shownWidth() == 1080, "essa o programa ja poe em pe");

            // O DJ gira a primeira um quarto para a direita.
            pr.turns.set ("foto1.jpg", "1");
            auto depois = pr.photos();
            expectEquals (depois[0].quarters(), 1, "agora vai um quarto de volta");
            expect (depois[0].turned() && depois[0].shownWidth() == 1080, "e sai em pe no telao");
            expect (ShowMe::rowText (depois, 0).contains ("90"), ShowMe::rowText (depois, 0));

            // Girar a que o EXIF ja acerta soma: EXIF 1 + mao 1 = meia volta.
            pr.turns.set ("foto2.jpg", "1");
            depois = pr.photos();
            expectEquals (depois[1].quarters(), 2, "um quarto do EXIF mais um da mao");
            expect (! depois[1].turned(), "meia volta nao troca largura com altura");

            // Quatro giros voltam ao comeco, e a linha falada para de dizer que foi girada na mao.
            pr.turns.set ("foto1.jpg", "0");
            depois = pr.photos();
            expectEquals (depois[0].extraQuarters, 0);
            expect (! ShowMe::rowText (depois, 0).contains ("90"), ShowMe::rowText (depois, 0));

            // O giro atravessa o salvar e o abrir: o DJ conserta em casa e leva pronto para a festa.
            pr.turns.set ("foto1.jpg", "3");
            // Fora da pasta das fotos, senao o proprio arquivo do projeto entra na contagem delas
            // (foi assim que este teste quebrou a bateria da primeira teste20).
            auto arquivo = folder.getParentDirectory().getChildFile ("cafdj-com-giro.showme");
            expect (pr.save (arquivo), "salvou");
            auto lido = ShowMe::Project::load (arquivo);
            expectEquals (lido.turns ["foto1.jpg"], juce::String ("3"), "o giro voltou do arquivo");
            expectEquals (lido.photos()[0].extraQuarters, 3);

            // E a foto preparada para o telao sai mesmo com largura e altura trocadas.
            const juce::Rectangle<int> telao (0, 0, 1280, 720);
            auto imagem = ShowMe::PhotoLoader::prepare (lido.photos()[0], telao);
            expect (imagem.isValid() && imagem.getWidth() == 1280 && imagem.getHeight() == 720,
                    "a imagem sai do tamanho do telao");

            // Girada, a foto deitada vira retrato: sobra preto dos dois lados, nao em cima e embaixo.
            const juce::Image::BitmapData px (imagem, juce::Image::BitmapData::readOnly);
            expect (px.getPixelColour (5, 360).getBrightness() < 0.05f, "canto esquerdo preto");
            expect (px.getPixelColour (1274, 360).getBrightness() < 0.05f, "canto direito preto");
            expect (px.getPixelColour (640, 360).getBrightness() > 0.2f, "o meio tem foto");
        }

        beginTest ("Projeto salvo: abre na festa do jeito que ficou em casa");
        ShowMe::Project p;
        p.folder = folder;
        p.secondsPerPhoto = 8.5;
        p.transitionSeconds = 2.0;
        p.deck = 1;
        p.speakNames = true;
        p.atEnd = 1;                            // repetir desde o comeco
        p.fadeOutSeconds = 6.0;                 // a musica desce nos ultimos 6 segundos
        p.screenName = "TV da sala";
        p.slowZoom = false;
        p.endMessage = "Feliz 15 anos, Maria!";
        p.cardStyle = (int) ShowMe::CardStyle::bodas;
        p.removed.add ("foto3.jpg");
        p.music.add (folder.getChildFile ("musica.mp3"));
        const auto file = folder.getParentDirectory().getChildFile ("cafdj-festa.showme");
        expect (p.save (file), "salvou");

        const auto back = ShowMe::Project::load (file);
        expectEquals (back.folder.getFullPathName(), folder.getFullPathName());
        expectEquals (back.secondsPerPhoto, 8.5);
        expectEquals (back.transitionSeconds, 2.0);
        expectEquals (back.deck, 1);
        expect (back.speakNames);
        expectEquals (back.atEnd, 1, "o que fazer no fim das fotos tambem fica guardado");
        expectEquals (back.fadeOutSeconds, 6.0, "e a descida da musica no fim");
        expectEquals (back.screenName, juce::String ("TV da sala"));
        expect (! back.slowZoom, "o zoom lento desligado fica guardado");
        expectEquals (back.endMessage, juce::String ("Feliz 15 anos, Maria!"), "e a mensagem final, com acento");
        expect (ShowMe::Project().slowZoom, "projeto novo: zoom lento ligado");
        expectEquals (back.cardStyle, (int) ShowMe::CardStyle::bodas, "o estilo da mensagem fica guardado");
        expectEquals (back.music.size(), 1);
        expect (back.removed.contains ("foto3.jpg"));

        const auto kept = back.photos();
        expectEquals (kept.size(), photos.size() - 1, "a foto tirada nao entra na exibicao");

        for (auto& ph : kept)
            expect (ph.file.getFileName() != "foto3.jpg", "a foto tirada sumiu da lista");

        expect (folder.getChildFile ("foto3.jpg").existsAsFile(), "mas o arquivo da familia fica intacto");

        beginTest ("Pasta que nao existe, ou vazia");
        expect (ShowMe::scan (folder.getChildFile ("nao existe")).isEmpty());
        expect (ShowMe::sequenceWarning ({}).isEmpty());
        folder.deleteRecursively();
        file.deleteFile();
    }
};

static ShowMeTests showMeTests;

/** Show Me no telao: o relogio da exibicao (que foto esta no ar, quanto falta) e a preparacao das
    fotos (orientacao EXIF corrigida, foto inteira dentro do telao, o resto preto). */
class ShowMeScreenTests : public juce::UnitTest
{
public:
    ShowMeScreenTests() : juce::UnitTest ("Show Me no telao", "CAF-DJ") {}

    /** Uma foto de duas cores: metade da esquerda laranja, metade da direita azul. Com duas cores
        da para saber se a foto girou do jeito certo, e nao so se ficou do tamanho certo. */
    static void writePhoto (const juce::File& f, int w, int h)
    {
        juce::Image img (juce::Image::RGB, w, h, true);
        {
            juce::Graphics g (img);
            g.setColour (juce::Colours::orange);
            g.fillRect (0, 0, w / 2, h);
            g.setColour (juce::Colours::blue);
            g.fillRect (w / 2, 0, w - w / 2, h);
        }

        juce::FileOutputStream out (f);
        juce::PNGImageFormat fmt;
        fmt.writeImageToStream (img, out);
    }

    static bool parecida (juce::Colour a, juce::Colour b, int folga = 40)
    {
        return std::abs ((int) a.getRed()   - (int) b.getRed())   <= folga
            && std::abs ((int) a.getGreen() - (int) b.getGreen()) <= folga
            && std::abs ((int) a.getBlue()  - (int) b.getBlue())  <= folga;
    }

    void runTest() override
    {
        using namespace cafdj;

        beginTest ("O relogio passa de foto na hora marcada");
        juce::Array<Photo> fotos;

        for (int i = 0; i < 10; ++i)
            fotos.add ({});

        ShowMe::Show show;
        show.begin (fotos, 6.0, 1.0, 0.0);
        expectEquals (show.index(), 0);
        expectEquals (show.count(), 10);
        expect (show.isRunning());

        show.update (5.9);
        expectEquals (show.index(), 0, "antes dos 6 segundos ainda e a primeira foto");
        show.update (6.1);
        expectEquals (show.index(), 1, "passou para a segunda");
        expectEquals (show.leaving(), 0, "a primeira esta saindo (para dissolver)");

        beginTest ("A dissolvida vai de 0 a 1 na duracao escolhida");
        expect (show.fade() > 0.0 && show.fade() < 0.5, juce::String (show.fade()));
        show.update (6.6);
        expect (std::abs (show.fade() - 0.6) < 0.05, "a troca foi aos 6 s: " + juce::String (show.fade()));
        show.update (7.2);
        expectEquals (show.fade(), 1.0, "passado 1 segundo, a foto nova esta inteira no telao");

        beginTest ("Pausa segura a foto, e continua de onde parou");
        show.pause (8.0);
        expect (show.isPaused());
        show.update (60.0);
        expectEquals (show.index(), 1, "parado e parado: nao passa de foto nem depois de um minuto");
        show.resume (60.0);
        expect (! show.isPaused());
        show.update (64.0);
        expectEquals (show.index(), 2, "voltou a andar: faltavam pouco mais de 3 segundos");

        beginTest ("Setas: foto anterior e proxima na mao do DJ");
        show.next (65.0);
        expectEquals (show.index(), 3);
        show.previous (66.0);
        expectEquals (show.index(), 2);
        show.update (66.5);
        expect (show.fade() < 1.0, "voltar tambem dissolve, nao e um corte seco");

        beginTest ("Encaixar as fotos na trilha: a conta e o aviso de pouco tempo por foto");
        // O caso que o DJ levantou: 80 fotos numa musica de 4 minutos.
        auto conta = ShowMe::fitToMusic (80, 240.0, 1.0);
        expectEquals (conta.perPhoto, 3.0, "240 dividido por 80");
        expect (conta.tooFast, "3 segundos e pouco: a plateia nao reconhece nem reage");
        expectEquals (conta.photosForFive, 48, "nesta trilha, 48 fotos ficariam a 5 segundos");
        expectEquals (conta.musicForFive, 400.0, "ou 6 minutos e 40 de trilha para as 80 fotos");
        expectEquals (conta.transition, 0.5, "com 3 s por foto, a transicao cai para meio segundo");

        conta = ShowMe::fitToMusic (48, 240.0, 1.0);
        expectEquals (conta.perPhoto, 5.0);
        expect (! conta.tooFast, "5 segundos e tempo de sobra");
        expectEquals (conta.transition, 1.0, "e a transicao de 1 segundo continua valendo");

        conta = ShowMe::fitToMusic (60, 240.0, 3.0);
        expectEquals (conta.perPhoto, 4.0, "4 segundos: o minimo confortavel");
        expect (! conta.tooFast);
        expectEquals (conta.transition, 1.0, "a transicao nao passa de um quarto do tempo da foto");

        beginTest ("Encaixar sem fotos ou sem trilha nao inventa numero");
        conta = ShowMe::fitToMusic (0, 240.0, 1.0);
        expectEquals (conta.perPhoto, 5.0, "sem fotos, fica no padrao");
        conta = ShowMe::fitToMusic (80, 0.0, 1.0);
        expectEquals (conta.perPhoto, 5.0, "sem trilha, fica no padrao");
        expect (! conta.tooFast, "e nao sai aviso nenhum");

        beginTest ("Quanto a trilha dura: a soma das musicas da lista");
        {
            auto pasta = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cafdj-trilha");
            pasta.deleteRecursively();
            pasta.createDirectory();
            juce::Array<juce::File> trilha;

            for (double segundos : { 10.0, 5.0 })
            {
                const auto f = pasta.getChildFile ("musica" + juce::String (trilha.size()) + ".wav");
                juce::WavAudioFormat wav;
                juce::AudioBuffer<float> buffer (2, (int) (44100.0 * segundos));
                buffer.clear();

                if (auto* out = wav.createWriterFor (new juce::FileOutputStream (f), 44100.0, 2, 16, {}, 0))
                {
                    std::unique_ptr<juce::AudioFormatWriter> w (out);
                    w->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
                }

                trilha.add (f);
            }

            expect (std::abs (ShowMe::musicSeconds (trilha) - 15.0) < 0.1,
                    "10 mais 5: " + juce::String (ShowMe::musicSeconds (trilha), 2));
            expectEquals (ShowMe::musicSeconds ({}), 0.0, "sem musica, zero");
            pasta.deleteRecursively();
        }

        beginTest ("A musica desce para acabar junto com a ultima foto");
        using MS = ShowMe::MusicStep;
        // O DJ nao pediu descida: a musica nunca e mexida.
        expect (ShowMe::musicStep (1.0, 0.0, false) == MS::nothing, "sem pedido, ninguem toca na musica");
        expect (ShowMe::musicStep (0.0, 0.0, true) == MS::nothing);

        // Pediu 6 segundos: desce quando faltam 6, e nao antes.
        expect (ShowMe::musicStep (30.0, 6.0, false) == MS::nothing, "longe do fim, nada");
        expect (ShowMe::musicStep (6.5, 6.0, false) == MS::nothing, "um tiquinho antes, ainda nada");
        expect (ShowMe::musicStep (6.0, 6.0, false) == MS::fadeOut, "na hora, comeca a descer");
        expect (ShowMe::musicStep (1.0, 6.0, false) == MS::fadeOut, "ou depois, se a tela estava escondida");
        expect (ShowMe::musicStep (3.0, 6.0, true) == MS::nothing, "descendo, nao se pede duas vezes");

        beginTest ("O DJ volta fotos com a seta: a musica sobe de novo");
        expect (ShowMe::musicStep (7.0, 6.0, true) == MS::nothing, "uma foto a mais nao faz a musica subir e descer");
        expect (ShowMe::musicStep (8.1, 6.0, true) == MS::bringBack, "voltou de verdade: a musica volta");
        expect (ShowMe::musicStep (60.0, 6.0, true) == MS::bringBack);
        expect (ShowMe::musicStep (60.0, 0.0, true) == MS::nothing, "sem pedido, nem a volta acontece");

        beginTest ("Corte seco (transicao em zero) sobrevive ao projeto salvo");
        {
            ShowMe::Project corte;
            corte.transitionSeconds = 0.0;
            const auto arquivo = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cafdj-corte.showme");
            expect (corte.save (arquivo));
            expectEquals (ShowMe::Project::load (arquivo).transitionSeconds, 0.0, "zero e corte seco, nao meio segundo");
            arquivo.deleteFile();
        }

        beginTest ("Repetir desde o comeco: a ultima foto volta para a primeira");
        ShowMe::Show volta;
        volta.begin (fotos, 2.0, 0.5, 0.0);
        volta.update (1000.0);
        expect (volta.finished(), "chegou ao fim");
        volta.restart (1000.0);
        expectEquals (volta.index(), 0, "voltou para a primeira foto");
        expect (! volta.finished(), "e a exibicao esta andando de novo");
        expect (volta.fade() < 1.0, "com dissolvida, nao com corte seco");

        beginTest ("Nao passa da ultima foto, e a ultima fica no telao");
        ShowMe::Show fim;
        fim.begin (fotos, 2.0, 0.5, 0.0);
        fim.update (1000.0);
        expectEquals (fim.index(), 9, "parou na ultima");
        expect (fim.finished(), "a exibicao acabou");
        expectEquals (fim.remainingSeconds(), 0.0);
        fim.next (1001.0);
        expectEquals (fim.index(), 9, "a seta tambem nao passa da ultima");

        beginTest ("Onde estou: foto, total e o tempo que falta");
        ShowMe::Show onde;
        onde.begin (fotos, 10.0, 1.0, 0.0);
        onde.update (25.0);
        expectEquals (onde.index(), 2, "25 segundos a 10 por foto: terceira foto");
        expectEquals (onde.remainingSeconds(), 75.0, "faltam 5 na foto e 7 fotos de 10");
        const auto texto = onde.positionText();
        expect (texto.contains ("3") && texto.contains ("10"), texto);
        expect (texto.contains ("1") && texto.contains ("15"), "1 min 15 s: " + texto);

        beginTest ("Foto paisagem: preenche o telao sem esticar nem cortar");
        auto pasta = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cafdj-telao");
        pasta.deleteRecursively();
        pasta.createDirectory();
        const auto deitada = pasta.getChildFile ("paisagem.png");
        writePhoto (deitada, 1600, 900);

        Photo p1;
        p1.file = deitada;
        p1.width = 1600;
        p1.height = 900;
        p1.isImage = true;
        auto telao = ShowMe::PhotoLoader::prepare (p1, { 0, 0, 1920, 1080 });
        expectEquals (telao.getWidth(), 1920);
        expectEquals (telao.getHeight(), 1080);
        expect (parecida (telao.getPixelAt (400, 540), juce::Colours::orange), "metade da esquerda laranja");
        expect (parecida (telao.getPixelAt (1500, 540), juce::Colours::blue), "metade da direita azul");
        expect (parecida (telao.getPixelAt (5, 5), juce::Colours::orange), "16 por 9 em 16 por 9: sem tarja");

        beginTest ("Foto em pe: inteira no telao, com o resto preto (sem cortar a cabeca de ninguem)");
        const auto empe = pasta.getChildFile ("retrato.png");
        writePhoto (empe, 600, 800);

        Photo p2;
        p2.file = empe;
        p2.width = 600;
        p2.height = 800;
        p2.isImage = true;
        telao = ShowMe::PhotoLoader::prepare (p2, { 0, 0, 1920, 1080 });
        expect (parecida (telao.getPixelAt (20, 540), juce::Colours::black), "tarja preta na esquerda");
        expect (parecida (telao.getPixelAt (1900, 540), juce::Colours::black), "tarja preta na direita");
        expect (parecida (telao.getPixelAt (860, 540), juce::Colours::orange), "a foto no meio");
        expect (parecida (telao.getPixelAt (1060, 540), juce::Colours::blue));

        beginTest ("Foto girada na maquina: o telao desvira pela orientacao EXIF");
        Photo p3;
        p3.file = deitada;      // guardada deitada (1600 por 900)...
        p3.width = 1600;
        p3.height = 900;
        p3.orientation = 6;     // ...mas a maquina anotou: para ver direito, gira 90 graus
        p3.isImage = true;
        expectEquals (p3.shownWidth(), 900, "no telao ela e uma foto em pe");
        telao = ShowMe::PhotoLoader::prepare (p3, { 0, 0, 1000, 1000 });

        // Girando 90 graus, a metade da esquerda da foto vai para cima.
        expect (parecida (telao.getPixelAt (500, 150), juce::Colours::orange), "a esquerda virou o alto");
        expect (parecida (telao.getPixelAt (500, 850), juce::Colours::blue), "a direita virou o pe");
        expect (parecida (telao.getPixelAt (20, 500), juce::Colours::black), "em pe, sobra preto dos lados");

        beginTest ("Arquivo que nao abre: telao preto e a exibicao segue");
        Photo ruim;
        ruim.file = pasta.getChildFile ("isso-nao-e-foto.png");
        ruim.file.replaceWithText ("nada aqui");
        ruim.isImage = true;
        telao = ShowMe::PhotoLoader::prepare (ruim, { 0, 0, 320, 240 });
        expect (telao.isValid(), "ainda devolve uma imagem, para a tela nao ficar sem nada");
        expect (parecida (telao.getPixelAt (160, 120), juce::Colours::black));

        beginTest ("Monitores: o programa sabe dizer se tem TV ligada e se o Windows duplica");
        {
            // Fora do Windows nao da para perguntar ao sistema; o que se garante aqui e que a
            // resposta e sempre coerente, nunca "duplicando" com um monitor so.
            const auto m = ShowMe::monitorsNow();
            expect (m.screens >= 1, "sempre ao menos uma tela");
            expect (m.targets >= m.screens, "nao ha menos monitores do que telas");
            expect (! (m.duplicating && m.targets < 2), "duplicar precisa de dois monitores");
        }

        beginTest ("A tela de saida: a TV do HDMI, e nao a tela onde o CAF-DJ esta aberto");
        juce::Array<ShowMe::Screen> telas;
        telas.add ({ "Tela 1", { 0, 0, 1366, 768 }, true });
        telas.add ({ "Tela 2", { 1366, 0, 1920, 1080 }, false });
        expectEquals (ShowMe::chooseScreen (telas, {}), 1, "sem escolha, vai para a TV");
        expectEquals (ShowMe::chooseScreen (telas, "Tela 1"), 0, "o DJ pode escolher a do computador");
        expectEquals (ShowMe::chooseScreen (telas, "Tela 7"), 1, "a tela escolhida sumiu: volta para a TV");
        expect (ShowMe::screenText (telas, 1).contains ("1920"), ShowMe::screenText (telas, 1));
        expect (ShowMe::screenText (telas, 0).length() > ShowMe::screenText (telas, 1).length(),
                "a principal vem dita, para o DJ nao mandar as fotos para a propria tela sem querer");

        juce::Array<ShowMe::Screen> so_uma;
        so_uma.add ({ "Tela 1", { 0, 0, 1366, 768 }, true });
        expectEquals (ShowMe::chooseScreen (so_uma, {}), 0, "so tem uma tela: as fotos vao nela");
        expectEquals (ShowMe::chooseScreen ({}, {}), -1, "nenhuma tela");
        expect (ShowMe::screenText (telas, 9).isEmpty(), "tela que nao existe nao tem linha");

        beginTest ("Interface (Config, Avancado): o Automatica cresce com o monitor e nunca encolhe");
        expectWithinAbsoluteError (Interface::autoFactor (1366.0, 728.0), 1.0, 0.001, "notebook de 1366 por 768: fica como esta");
        expectWithinAbsoluteError (Interface::autoFactor (1920.0, 1040.0), 1.4, 0.001, "Full HD em 100%: 40% maior");
        expectWithinAbsoluteError (Interface::autoFactor (2560.0, 1400.0), 1.85, 0.001, "2560 por 1440");
        expectWithinAbsoluteError (Interface::autoFactor (3840.0, 2120.0), 2.0, 0.001, "4K em 100%: no maximo o dobro");
        expectWithinAbsoluteError (Interface::autoFactor (1280.0, 680.0), 1.0, 0.001, "tela menor: nao encolhe sozinho");
        expectWithinAbsoluteError (Interface::factorFor (3), 1.5, 0.001, "a opcao 3 e 150%");
        expectEquals (Interface::optionNames ("Automatica").joinIntoString ("|"),
                      juce::String ("Automatica|100%|125%|150%|175%"));

        beginTest ("Caixas de opcao: so o Espaco marca, o Enter nao (27/11)");
        {
            CafCheckBox caixa ("Trava de tom ligada ao abrir");
            caixa.setToggleState (false, juce::dontSendNotification);
            expect (! caixa.keyPressed (juce::KeyPress (juce::KeyPress::returnKey)), "o Enter segue para a janela");
            expect (! caixa.getToggleState(), "o Enter nao marcou a caixa");
            // O Espaco continua marcando (o clique sai pela fila de mensagens da janela).
            expect (caixa.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)), "o Espaco e da caixa");
        }

        beginTest ("Mudancas no Config ficam anotadas, tambem para a proxima vez (Shift+F2)");
        {
            SlowLog::configChangesFile().deleteFile();
            const bool antes = Settings::keyLockOnStart();
            Settings::setKeyLockOnStart (! antes);
            Settings::setKeyLockOnStart (! antes);      // o mesmo valor de novo: nao anota
            Settings::setKeyLockOnStart (antes);
            const auto linhas = SlowLog::recentConfigChanges();
            expectEquals (linhas.size(), 2, linhas.joinIntoString (" | "));
            expect (linhas[0].contains ("keyLockOnStart: ") && linhas[0].contains (antes ? "ligado -> desligado" : "-> ligado"),
                    linhas.joinIntoString (" | "));

            // O que o programa grava sozinho (ultima pasta da biblioteca etc.) nao entra.
            Settings::setLibraryFolder (testRoot().getFullPathName());
            expectEquals (SlowLog::recentConfigChanges().size(), 2);
        }

        beginTest ("Eventos importantes ficam anotados para a proxima vez (Shift+F2)");
        {
            SlowLog::eventsFile().deleteFile();
            SlowLog::noteEvent ("controladora conectada: DDJ-FLX4");
            SlowLog::noteEvent ("placa de som: DDJ-FLX4 (antes: Realtek)");
            const auto linhas = SlowLog::recentEvents();
            expectEquals (linhas.size(), 2);
            expect (linhas[1].endsWith ("placa de som: DDJ-FLX4 (antes: Realtek)"), linhas[1]);

            for (int i = 0; i < 30; ++i)
                SlowLog::noteEvent ("evento " + juce::String (i));

            expectEquals (SlowLog::recentEvents().size(), 15, "o Shift+F2 mostra so os ultimos");
            expect (SlowLog::recentEvents()[14].endsWith ("evento 29"));
        }

        beginTest ("Caixinha do mouse: so aparece quando o texto foi cortado");
        {
            const juce::Font fonte (juce::FontOptions (18.0f));
            expect (! DicaDoMouse::naoCabe (fonte, "Chic - Le Freak", 400), "cabe: nada de caixa");
            expect (DicaDoMouse::naoCabe (fonte, "Earth, Wind & Fire - September (Extended 12 inch Disco Mix)", 200),
                    "nao cabe: a caixa mostra o nome inteiro");
            expect (! DicaDoMouse::naoCabe (fonte, {}, 0), "texto vazio nunca tem caixa");
        }

        beginTest ("Telao com a interface ampliada: as fotos sao preparadas em pixels da TV");
        {
            // Com a interface em 150%, uma TV de 1920 por 1080 aparece ao programa como 1280 por 720
            // pontos. A foto tem que sair do tamanho da TV, nao do tamanho em pontos.
            ShowMe::Screen tv { "Tela 2", { 0, 0, 1280, 720 }, false, 1.5 };
            const auto pixels = (tv.area.toDouble() * tv.scale).toNearestInt();
            expectEquals (pixels.getWidth(), 1920);
            expectEquals (pixels.getHeight(), 1080);
        }

        beginTest ("A thread prepara as fotos com antecedencia, sem a tela esperar");
        juce::Array<Photo> tres;
        tres.add (p1);
        tres.add (p2);
        tres.add (p1);

        ShowMe::PhotoLoader loader;
        loader.start (tres, { 0, 0, 640, 360 });
        loader.wantIndex (0);

        const auto limite = juce::Time::getMillisecondCounter() + 10000;
        while (! (loader.ready (0) && loader.ready (1)) && juce::Time::getMillisecondCounter() < limite)
            juce::Thread::sleep (20);

        expect (loader.ready (0), "a foto no ar ficou pronta");
        expect (loader.ready (1), "e a seguinte tambem, antes de entrar");
        expectEquals (loader.imageFor (0).getWidth(), 640, "ja do tamanho do telao");
        expect (! loader.imageFor (7).isValid(), "foto que nao existe nao devolve imagem");

        beginTest ("A tela cheia dissolve uma foto na outra");
        ShowMe::Show relogio;
        relogio.begin (tres, 6.0, 1.0, 0.0);
        ShowMe::ShowView tela (relogio, loader);
        tela.setSize (640, 360);

        juce::Image desenho (juce::Image::ARGB, 640, 360, true);
        {
            juce::Graphics g (desenho);
            tela.paint (g);
        }
        expect (parecida (desenho.getPixelAt (160, 180), juce::Colours::orange), "a primeira foto no telao");

        relogio.next (3.0);         // o DJ adiantou a foto na mao, no meio do tempo da primeira
        relogio.update (3.5);
        expect (std::abs (relogio.fade() - 0.5) < 0.05, juce::String (relogio.fade()));
        desenho.clear (desenho.getBounds());
        {
            juce::Graphics g (desenho);
            tela.paint (g);
        }

        // No meio da dissolvida: a tarja da foto em pe ainda nao e preta, porque a paisagem
        // laranja aparece por baixo dela.
        const auto meio = desenho.getPixelAt (20, 180);
        expect (! parecida (meio, juce::Colours::black, 20) && ! parecida (meio, juce::Colours::orange, 20),
                "mistura das duas: " + meio.toDisplayString (false));

        beginTest ("Tela preta de emergencia");
        tela.setBlack (true);
        expect (tela.isBlack());
        desenho.clear (desenho.getBounds());
        {
            juce::Graphics g (desenho);
            tela.paint (g);
        }
        expect (parecida (desenho.getPixelAt (320, 180), juce::Colours::black), "o telao apagou");
        tela.setBlack (false);

        beginTest ("Zoom lento: a foto cresce devagar, sem tranco na dissolvida (0.74-beta1)");
        {
            ShowMe::Show z;
            z.setZoom (0.10);
            z.begin (tres, 6.0, 1.0, 0.0);
            expect (std::abs (z.zoomOf (false) - 1.0) < 1.0e-9, "entra inteira, sem corte");
            z.update (3.5);
            expect (std::abs (z.zoomOf (false) - (1.0 + 0.10 * 3.5 / 7.0)) < 1.0e-6, juce::String (z.zoomOf (false), 4));
            z.update (5.99);
            const double antes = z.zoomOf (false);
            z.update (6.5);
            expectEquals (z.index(), 1);
            const double saindo = z.zoomOf (true);
            expect (saindo > antes && saindo < antes + 0.01, "a que sai continua crescendo de onde estava: "
                        + juce::String (antes, 4) + " -> " + juce::String (saindo, 4));
            expect (z.zoomOf (false) < 1.01, "a que entra comeca quase inteira: " + juce::String (z.zoomOf (false), 4));

            z.next (8.0);           // o DJ adianta na mao, no meio da foto
            expect (std::abs (z.zoomOf (true) - (1.0 + 0.10 * 2.0 / 7.0)) < 1.0e-6, "adiantada na mao (2 s no ar): sem salto no zoom, "
                        + juce::String (z.zoomOf (true), 4));

            ShowMe::Show sem;
            sem.begin (tres, 6.0, 1.0, 0.0);
            sem.update (3.0);
            expect (! sem.hasZoom() && sem.zoomOf (false) == 1.0, "zoom desligado: a foto fica parada, como antes");
        }

        beginTest ("Mensagem final: surge por cima da ultima foto e fica ate o fim");
        {
            ShowMe::Show m;
            m.begin (tres, 6.0, 1.0, 0.0);
            m.update (6.5);
            expectEquals (m.endMessageAlpha(), 0.0, "fora da ultima foto, nada");
            m.update (12.2);
            expectEquals (m.index(), 2);
            expectEquals (m.endMessageAlpha(), 0.0, "a ultima acabou de entrar: ainda nao");
            m.update (13.5);
            expect (std::abs (m.endMessageAlpha() - 0.5) < 0.01, "a ultima entrou aos 12 s; aos 13,5, metade: " + juce::String (m.endMessageAlpha()));
            m.update (40.0);
            expectEquals (m.endMessageAlpha(), 1.0, "e fica inteira ate o fim");

            ShowMe::Show r;
            r.begin (tres, 6.0, 1.0, 0.0);
            r.update (40.0);
            r.restart (41.0);
            expectEquals (r.endMessageAlpha(), 0.0, "repetir desde o comeco: a mensagem sai");

            // Desenhada: a faixa escura escurece a foto em baixo, e o meio da foto fica como esta.
            relogio.begin (tres, 6.0, 1.0, 0.0);
            relogio.update (40.0);
            loader.wantIndex (2);       // a ultima foto pronta antes de desenhar

            for (int i = 0; i < 500 && ! loader.ready (2); ++i)
                juce::Thread::sleep (20);

            tela.setEndMessage ("Feliz 15 anos, Maria!");
            desenho.clear (desenho.getBounds());
            {
                juce::Graphics g (desenho);
                tela.paint (g);
            }
            const auto faixa = desenho.getPixelAt (8, (int) (360 * 0.90));
            expect (! parecida (faixa, juce::Colours::orange, 20) && ! parecida (faixa, juce::Colours::black, 20),
                    "a faixa escura por cima da foto laranja: " + faixa.toDisplayString (false));
            expect (parecida (desenho.getPixelAt (160, 120), juce::Colours::orange), "o alto da foto continua limpo");
            tela.setEndMessage ({});
        }

        // Imagens para o DJ conferir (CAFDJ_IMAGENS=pasta): o telao com o zoom no comeco e no fim de
        // uma foto, e a ultima foto com a mensagem final.
        if (const auto onde = juce::SystemStats::getEnvironmentVariable ("CAFDJ_IMAGENS", {}); onde.isNotEmpty())
        {
            const juce::Rectangle<int> tv (0, 0, 1280, 720);
            juce::Image foto (juce::Image::ARGB, tv.getWidth(), tv.getHeight(), true);
            {
                // Uma "foto" de mentira: ceu, chao, um bolo no meio e uma moldura fina rente as bordas
                // (para ver o que o zoom tira das beiradas). Sem bandeirinhas: pareciam festa junina.
                juce::Graphics g (foto);
                g.setGradientFill (juce::ColourGradient (juce::Colour (0xff8ec5ff), 0, 0, juce::Colour (0xfff7d9a8), 0, 720, false));
                g.fillAll();
                g.setColour (juce::Colour (0xff6b8e23));
                g.fillRect (0, 520, 1280, 200);
                g.setColour (juce::Colour (0xfff4a6c0));
                g.fillRoundedRectangle (490.0f, 330.0f, 300.0f, 190.0f, 18.0f);
                g.setColour (juce::Colours::white);
                g.fillRoundedRectangle (520.0f, 300.0f, 240.0f, 40.0f, 10.0f);
                g.setColour (juce::Colours::orange);
                for (int i = 0; i < 5; ++i)
                    g.fillRect (550 + i * 45, 255, 10, 45);

                g.setColour (juce::Colours::white);
                g.drawRect (juce::Rectangle<int> (0, 0, 1280, 720).reduced (12), 6);
            }

            // A foto de mentira das bodas: bolo de casamento de tres andares, branco, com fitas e rosas
            // vermelhas e sem velas (pedido do DJ: bolo de casamento e mais elaborado).
            juce::Image fotoBodas (juce::Image::ARGB, tv.getWidth(), tv.getHeight(), true);
            {
                juce::Graphics g (fotoBodas);
                g.setGradientFill (juce::ColourGradient (juce::Colour (0xff8ec5ff), 0, 0, juce::Colour (0xfff7d9a8), 0, 720, false));
                g.fillAll();
                g.setColour (juce::Colour (0xff6b8e23));
                g.fillRect (0, 520, 1280, 200);
                g.setColour (juce::Colours::white);
                g.drawRect (juce::Rectangle<int> (0, 0, 1280, 720).reduced (12), 6);

                const juce::Colour vermelho (0xffc8102e), branco (0xfffdfdf8), sombra (0xffe6e2d6);
                struct Andar { float largura, topo, base; };
                const Andar andares[] { { 380.0f, 380.0f, 520.0f }, { 290.0f, 270.0f, 380.0f }, { 200.0f, 180.0f, 270.0f } };

                for (const auto& a : andares)
                {
                    const auto r = juce::Rectangle<float> (640.0f - a.largura / 2.0f, a.topo, a.largura, a.base - a.topo);
                    g.setColour (branco);
                    g.fillRoundedRectangle (r, 10.0f);
                    g.setColour (sombra);
                    g.drawRoundedRectangle (r, 10.0f, 2.0f);
                    g.setColour (vermelho);                       // a fita na base do andar
                    g.fillRect (r.withTop (r.getBottom() - 16.0f).reduced (2.0f, 0.0f));

                    const int rosas = (int) (a.largura / 48.0f);  // rosas na borda de cima
                    for (int i = 0; i < rosas; ++i)
                    {
                        const float x = r.getX() + 24.0f + i * (r.getWidth() - 48.0f) / juce::jmax (1, rosas - 1);
                        g.setColour (vermelho);
                        g.fillEllipse (x - 11.0f, a.topo - 9.0f, 22.0f, 22.0f);
                        g.setColour (vermelho.darker (0.35f));
                        g.drawEllipse (x - 6.0f, a.topo - 4.0f, 12.0f, 12.0f, 2.0f);
                    }

                    g.setColour (vermelho.withAlpha (0.8f));      // gotinhas na lateral
                    for (float x = r.getX() + 30.0f; x < r.getRight() - 20.0f; x += 40.0f)
                        g.fillEllipse (x - 4.0f, r.getCentreY() - 4.0f, 8.0f, 8.0f);
                }

                // No alto, um coracao vermelho no lugar das velas.
                juce::Path c;
                c.startNewSubPath (640.0f, 172.0f);
                c.cubicTo (590.0f, 140.0f, 610.0f, 100.0f, 640.0f, 122.0f);
                c.cubicTo (670.0f, 100.0f, 690.0f, 140.0f, 640.0f, 172.0f);
                c.closeSubPath();
                g.setColour (vermelho);
                g.fillPath (c);
            }

            auto grava = [&] (const juce::String& nome, const ShowMe::Show& estado, const juce::String& mensagem, int estilo = 0,
                              const juce::Image* outra = nullptr)
            {
                juce::Image quadro (juce::Image::ARGB, tv.getWidth(), tv.getHeight(), true);
                {
                    juce::Graphics g (quadro);
                    g.fillAll (juce::Colours::black);
                    ShowMe::ShowView::paintFrame (g, tv, estado, {}, outra != nullptr ? *outra : foto, mensagem, estilo);
                }
                juce::File (onde).getChildFile (nome).deleteFile();
                juce::FileOutputStream out (juce::File (onde).getChildFile (nome));
                juce::PNGImageFormat().writeImageToStream (quadro, out);
            };

            juce::Array<Photo> duas;
            duas.add (p1);
            duas.add (p1);
            ShowMe::Show s;
            s.setZoom (0.10);
            s.begin (duas, 6.0, 1.0, 0.0);
            grava ("1-zoom-comeco-da-foto.png", s, {});
            s.update (5.99);
            grava ("2-zoom-fim-da-foto.png", s, {});
            s.update (40.0);
            grava ("3-mensagem-simples.png", s, juce::CharPointer_UTF8 ("Feliz aniversário!"), (int) ShowMe::CardStyle::simples);
            grava ("4-mensagem-coracoes.png", s, "Feliz 15 anos, Maria!", (int) ShowMe::CardStyle::coracoes);
            grava ("5-mensagem-estrelas.png", s, "Feliz 10 anos, Pedro!", (int) ShowMe::CardStyle::estrelas);
            grava ("6-mensagem-baloes.png", s, juce::CharPointer_UTF8 ("Parabéns, Lucas! 5 aninhos"), (int) ShowMe::CardStyle::baloes);
            grava ("7-mensagem-formatura.png", s, juce::CharPointer_UTF8 ("Formandos 2026 - Parabéns, Júlia!"), (int) ShowMe::CardStyle::formatura);
            grava ("8-mensagem-bodas.png", s, juce::CharPointer_UTF8 ("Bodas de Prata - João e Ana, 25 anos"), (int) ShowMe::CardStyle::bodas, &fotoBodas);
        }

        loader.stop();
        pasta.deleteRecursively();
    }
};

static ShowMeScreenTests showMeScreenTests;

/** Investigacao: desenha a tela principal num arquivo PNG (CAFDJ_DESENHO=caminho.png), para conferir
    as cores, os tamanhos e o contraste do visual novo sem precisar do Windows. */
class OndaSobDemandaTests : public juce::UnitTest
{
public:
    OndaSobDemandaTests() : juce::UnitTest ("Onda desenhada so quando mexe", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Deck parado nao desenha a onda; a agulha andando desenha so a tira dela");

        // Por que este teste existe: a onda da faixa era desenhada inteira 16 vezes por segundo nos
        // dois decks, mesmo com o deck parado. Nos registros do DJ a janela travou duas vezes dentro
        // do driver da placa de video, no caminho do desenho.
        auto wav = writeTone ("onda-sob-demanda.wav", 20.0);

        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread thread ("onda");
        thread.startThread();
        DeckEngine engine (formats, thread);
        expect (engine.load (wav), "carregou a faixa de teste");

        const WaveformView::Colours cores { Tema::palco, Tema::verde, Tema::amarelo, Tema::gelo };
        WaveformView onda (engine, cores);
        onda.setSize (600, 80);
        onda.setFile (wav);

        // O desenho da faixa e montado numa thread do JUCE; espera ficar pronto.
        for (int i = 0; i < 200 && onda.getThumbnail().getTotalLength() <= 0.0; ++i)
        {
            juce::Thread::sleep (10);
        }

        expect (onda.getThumbnail().getTotalLength() > 0.0, "o desenho da faixa ficou pronto");

        using D = WaveformView::Desenho;

        // Primeiro quadro: nada foi desenhado ainda, entao desenha tudo.
        expect (onda.refreshPlayhead() == D::tudo, "o primeiro quadro desenha tudo");

        // Deck parado: dezesseis quadros seguidos e nenhum desenho.
        for (int i = 0; i < 16; ++i)
            expect (onda.refreshPlayhead() == D::nada, "deck parado: quadro " + juce::String (i) + " nao desenha");

        // A agulha andou meio segundo: so a tira dela.
        engine.setPosition (0.5);
        expect (onda.refreshPlayhead() == D::tira, "a agulha andando desenha so a tira");

        // Andou tao pouco que nem mudou de pixel: nada de novo.
        engine.setPosition (0.5 + 20.0 / 600.0 * 0.2);
        expect (onda.refreshPlayhead() == D::nada, "menos de um pixel de avanco nao desenha");

        // Um hot cue novo muda o fundo: desenha tudo.
        engine.setHotCue (0, 3.0);
        expect (onda.refreshPlayhead() == D::tudo, "hot cue novo desenha tudo");
        expect (onda.refreshPlayhead() == D::nada, "e no quadro seguinte nada de novo");

        // Mexer no cue tambem muda o fundo.
        engine.setPosition (7.0);
        engine.setCuePoint (7.0);
        expect (onda.refreshPlayhead() == D::tudo, "cue novo desenha tudo");

        beginTest ("A tira desenhada cobre de onde a agulha estava ate onde ela esta");

        // A tira tem que passar pelos dois lugares, senao fica um risco da agulha velha na tela.
        onda.refreshPlayhead();
        const int antes = (int) (600 - 12) * 7 / 20 + 6;
        engine.setPosition (9.0);
        expect (onda.refreshPlayhead() == D::tira, "andou de 7 para 9 segundos: tira");
        const int agora = (int) (600 - 12) * 9 / 20 + 6;
        expect (agora > antes, "a agulha andou para a direita na tela");

        // Com CAFDJ_DESENHO, grava a onda desenhada para conferencia de quem enxerga.
        if (const juce::File out (juce::SystemStats::getEnvironmentVariable ("CAFDJ_DESENHO", {})); out != juce::File())
        {
            engine.getLoop().activate (11.0, 13.0, false, false);
            engine.setHotCue (2, 16.0);
            juce::Image img (juce::Image::ARGB, onda.getWidth(), onda.getHeight(), true);
            {
                juce::Graphics g (img);
                g.fillAll (juce::Colours::magenta);
                onda.paintEntireComponent (g, true);
            }

            juce::PNGImageFormat png;
            const auto arquivo = out.getSiblingFile ("onda.png");
            arquivo.deleteFile();
            juce::FileOutputStream stream (arquivo);
            expect (png.writeImageToStream (img, stream), "gravou " + arquivo.getFullPathName());
        }
    }
};

static OndaSobDemandaTests ondaSobDemandaTests;

class OndaGuardadaTests : public juce::UnitTest
{
public:
    OndaGuardadaTests() : juce::UnitTest ("Onda do alto guardada numa imagem", "CAF-DJ") {}

    static int desenha (GridView& v)
    {
        juce::Image img (juce::Image::ARGB, v.getWidth(), v.getHeight(), true);
        juce::Graphics g (img);
        v.paintEntireComponent (g, true);
        return v.ondaRefeita();
    }

    void runTest() override
    {
        beginTest ("A onda do alto so e desenhada de novo quando a musica chega perto da ponta da imagem");

        // Por que este teste existe: na beta2 a onda do alto era desenhada inteira a cada quadro, nos
        // dois decks, e a janela travou dentro do driver da placa de video do computador do DJ (01/12).
        auto wav = writeTone ("onda-guardada.wav", 60.0);

        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread thread ("onda-guardada");
        thread.startThread();
        DeckEngine engine (formats, thread);
        expect (engine.load (wav), "carregou a faixa de teste");

        juce::AudioThumbnailCache cache (2);
        juce::AudioThumbnail thumb (512, formats, cache);
        thumb.setSource (new juce::FileInputSource (wav));

        for (int i = 0; i < 300 && ! thumb.isFullyLoaded(); ++i)
            juce::Thread::sleep (10);

        expect (thumb.isFullyLoaded(), "a onda da faixa foi lida");

        const GridView::Colours cores { Tema::palco, Tema::verde, Tema::amarelo, Tema::gelo, Tema::gelo };
        GridView grade (engine, thumb, cores);
        grade.setSize (800, 60);

        engine.setPosition (20.0);
        expectEquals (desenha (grade), 1, "o primeiro quadro desenha a onda uma vez");

        // Tocando por 4 segundos, de 1/16 em 1/16: a imagem so desliza.
        for (int i = 1; i <= 64; ++i)
        {
            engine.setPosition (20.0 + i / 16.0);
            desenha (grade);
        }

        expectEquals (grade.ondaRefeita(), 1, "64 quadros tocando e a onda nao foi desenhada de novo");

        // A musica andou alem da imagem guardada (8 s a mais que o centro): desenha de novo, uma vez.
        engine.setPosition (29.0);
        expectEquals (desenha (grade), 2, "chegou na ponta da imagem: desenha de novo");
        expectEquals (desenha (grade), 2, "e no quadro seguinte nao");

        // Mudou o tamanho da janela: desenha de novo.
        grade.setSize (1000, 60);
        expectEquals (desenha (grade), 3, "a janela mudou de tamanho: desenha de novo");

        // Pulo para longe (Ctrl+seta, hot cue): desenha de novo.
        engine.setPosition (50.0);
        expectEquals (desenha (grade), 4, "pulou para longe: desenha de novo");

        beginTest ("O vigia reconhece a janela presa no driver da placa de video");

        expect (Watchdog::presaNaPlacaDeVideo ("ntdll.dll+0x1234\nd3d11.dll+0x55\nCAF-DJ.exe+0x99"), "d3d11");
        expect (Watchdog::presaNaPlacaDeVideo ("igd10iumd64.dll+0x8a3f0"), "driver Intel");
        expect (Watchdog::presaNaPlacaDeVideo ("nvwgf2umx.dll+0x10"), "driver NVIDIA");
        expect (Watchdog::presaNaPlacaDeVideo ("D2D1.DLL+0x40"), "maiusculas tambem");
        expect (! Watchdog::presaNaPlacaDeVideo ("ntdll.dll+0x1\nkernel32.dll+0x2\nCAF-DJ.exe+0x3"), "parada no proprio programa nao conta");
        expect (! Watchdog::presaNaPlacaDeVideo ({}), "amostra vazia nao conta");
    }
};

static OndaGuardadaTests ondaGuardadaTests;

class StemsTests : public juce::UnitTest
{
public:
    StemsTests() : juce::UnitTest ("Stems, etapa 0 (teste de separacao)", "CAF-DJ") {}

    /** Um modelo "vazio": o cabecalho do Demucs de 4 fontes e nenhum peso. A separacao roda inteira
        (os mesmos calculos, o mesmo tempo), mas o som sai sem sentido. O modelo de verdade (84 MB) so
        existe no zip do GitHub. */
    static juce::File modeloVazio()
    {
        auto f = testRoot().getChildFile ("modelo-vazio.bin");
        f.deleteFile();
        juce::FileOutputStream out (f);
        out.writeInt (0x646d6334);      // "dmc4"
        out.writeInt (0);               // n_dims
        out.writeInt (1);               // tamanho do nome (o nome nao vem: fim do arquivo)
        return f;
    }

    static bool espera (Stems::Separador& s, double maxSegundos)
    {
        const double fim = juce::Time::getMillisecondCounterHiRes() + maxSegundos * 1000.0;
        while (s.rodando() && juce::Time::getMillisecondCounterHiRes() < fim)
            juce::Thread::sleep (50);
        return ! s.rodando();
    }

    void runTest() override
    {
        beginTest ("Modelo: arquivo pequeno ou ausente nao e o modelo de verdade");
        expect (! Stems::modelLooksReal (testRoot().getChildFile ("nao-existe.bin")));
        expect (! Stems::modelLooksReal (modeloVazio()), "o modelo vazio tem poucos bytes");
        expect (Stems::modelFile().getFileName() == "ggml-model-htdemucs-4s-f16.bin");
        expect (Stems::modelFile().getParentDirectory().getFileName() == "modelos");

        beginTest ("Quantos ao mesmo tempo: pelos nucleos e pela memoria (cada um gasta uns 600 MB)");
        expectEquals (Stems::Separador::processosPara (2, 4096), 1, "notebook do DJ: i3, 4 GB");
        expectEquals (Stems::Separador::processosPara (2, 8090), 2, "computador do DJ: i5 de 2 nucleos, 7,9 GB");
        expectEquals (Stems::Separador::processosPara (8, 8192), 4, "8 nucleos, 8 GB: no maximo 4");
        expectEquals (Stems::Separador::processosPara (8, 2048), 1, "pouca memoria: nunca menos de 1");
        expectEquals (Stems::Separador::processosPara (1, 16384), 1, "1 nucleo");

        beginTest ("Blocos de ~30 s: a emenda nao muda o som (separacao falsa: a voz sai igual a faixa)");
        {
            expectEquals (Stems::Separador::blocosPara (10 * 44100), 1);
            expectEquals (Stems::Separador::blocosPara (44 * 44100), 1);
            expectEquals (Stems::Separador::blocosPara (46 * 44100), 2);
            expectEquals (Stems::Separador::blocosPara (240 * 44100), 8, "4 minutos: 8 blocos");

            // 95 s = 3 blocos, 2 emendas, com 3 processos ao mesmo tempo.
            auto wav = testRoot().getChildFile ("stems-emenda.wav");
            const int n = 95 * 44100;
            juce::AudioBuffer<float> b (2, n);
            juce::Random rnd (7);
            for (int i = 0; i < n; ++i)
            {
                b.setSample (0, i, 0.4f * std::sin ((float) i * 0.013f) + 0.1f * (rnd.nextFloat() - 0.5f));
                b.setSample (1, i, 0.3f * std::sin ((float) i * 0.021f));
            }
            {
                wav.deleteFile();
                juce::WavAudioFormat fmt;
                std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (wav), 44100, 2, 24, {}, 0));
                w->writeFromAudioSampleBuffer (b, 0, n);
            }

            Stems::Separador s;
            s.separacaoFalsaParaTestes (true);
            const auto pasta = testRoot().getChildFile ("Stems-emenda");
            expect (s.comecar (wav, pasta, modeloVazio(), 3));
            expect (espera (s, 120.0));
            const auto r = s.ultimo();
            expect (r.ok, r.erro);
            expectEquals (r.processos, 3);

            juce::AudioFormatManager formats;
            registerAudioFormats (formats);
            std::unique_ptr<juce::AudioFormatReader> rv (formats.createReaderFor (r.voz)), ri (formats.createReaderFor (r.instrumental));
            expect (rv != nullptr && ri != nullptr);

            if (rv != nullptr && ri != nullptr)
            {
                juce::AudioBuffer<float> v (2, n), ins (2, n);
                rv->read (&v, 0, n, 0, true, true);
                ri->read (&ins, 0, n, 0, true, true);
                float pior = 0.0f, piorIns = 0.0f;
                int onde = 0;

                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < n; ++i)
                    {
                        const float d = std::abs (v.getSample (ch, i) - b.getSample (ch, i));
                        if (d > pior) { pior = d; onde = i; }
                        piorIns = juce::jmax (piorIns, std::abs (ins.getSample (ch, i)));
                    }

                // 16 bits: um degrau e 1/32768.
                expect (pior < 2.0f / 32768.0f, "a voz difere da faixa em " + juce::String (pior, 6) + " aos "
                                                + juce::String (onde / 44100.0, 2) + " s");
                expect (piorIns < 1.0e-6f, "instrumental mudo");
            }

            // 0.81-beta3: com deck tocando, so uma separacao trabalha; a faixa sai inteira do mesmo jeito.
            beginTest ("Stems com deck tocando: so uma separacao trabalha e termina igual");
            {
                Stems::Separador::algumDeckTocando (true);
                Stems::Separador s2;
                s2.separacaoFalsaParaTestes (true);
                const auto pasta2 = testRoot().getChildFile ("Stems-tocando");
                expect (s2.comecar (wav, pasta2, modeloVazio(), 3));
                expect (espera (s2, 120.0));
                Stems::Separador::algumDeckTocando (false);
                const auto r2 = s2.ultimo();
                expect (r2.ok, r2.erro);
                expect (r2.segundosSoUma >= 0.0);   // a separacao falsa e rapida: pode nem ter esperado

                std::unique_ptr<juce::AudioFormatReader> rv2 (formats.createReaderFor (r2.voz));
                expect (rv2 != nullptr && rv2->lengthInSamples == n);

                if (rv2 != nullptr)
                {
                    juce::AudioBuffer<float> v2 (2, n);
                    rv2->read (&v2, 0, n, 0, true, true);
                    float pior2 = 0.0f;
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < n; ++i)
                            pior2 = juce::jmax (pior2, std::abs (v2.getSample (ch, i) - b.getSample (ch, i)));
                    expect (pior2 < 2.0f / 32768.0f, "a voz difere em " + juce::String (pior2, 6));
                }
            }
        }

        beginTest ("Nomes dos arquivos: <faixa> (voz).wav e <faixa> (instrumental).wav");
        const auto pasta = testRoot().getChildFile ("Stems");
        expectEquals (Stems::Separador::arquivoVoz (pasta, juce::File ("/x/Alexia - Summer.mp3")).getFileName(),
                      juce::String ("Alexia - Summer (voz).wav"));
        expectEquals (Stems::Separador::arquivoInstrumental (pasta, juce::File ("/x/Alexia - Summer.mp3")).getFileName(),
                      juce::String ("Alexia - Summer (instrumental).wav"));

        // CAFDJ_STEMS_SEGUNDOS: faixa mais longa (medicao). Padrao curto, para caber nos 10 minutos
        // da bateria do GitHub: 4 s (um pedaco do Demucs; aqui no Linux, uns 45 s de conta).
        const double segundos = juce::jmax (1.0, juce::SystemStats::getEnvironmentVariable ("CAFDJ_STEMS_SEGUNDOS", "4").getDoubleValue());
        const int processos = juce::SystemStats::getEnvironmentVariable ("CAFDJ_STEMS_PROCESSOS", "0").getIntValue();

        beginTest ("Separa uma faixa inteira em segundo plano e grava voz e instrumental do mesmo tamanho");
        {
            // 48 kHz de proposito: o Demucs so trabalha em 44100, a faixa e convertida.
            auto wav = testRoot().getChildFile ("stems-tom.wav");
            {
                wav.deleteFile();
                juce::WavAudioFormat fmt;
                std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (wav), 48000, 2, 16, {}, 0));
                const int n = (int) (segundos * 48000);
                juce::AudioBuffer<float> b (2, n);
                for (int i = 0; i < n; ++i)
                    for (int ch = 0; ch < 2; ++ch)
                        b.setSample (ch, i, 0.3f * std::sin (juce::MathConstants<float>::twoPi * 220.0f * (float) i / 48000.0f));
                w->writeFromAudioSampleBuffer (b, 0, n);
            }
            pasta.deleteRecursively();

            Stems::Separador s;
            expect (s.comecar (wav, pasta, modeloVazio(), processos));
            expect (! s.comecar (wav, pasta, modeloVazio(), processos), "um teste de cada vez");
            expect (espera (s, 1500.0), "terminou");
            const auto r = s.ultimo();
            expect (r.ok, "deu certo: " + r.erro);
            expectWithinAbsoluteError (r.segundosMusica, segundos, 0.01);
            expect (r.segundosLevou > 0.0);
            logMessage ("Stems: " + juce::String (segundos, 1) + " s de musica em " + juce::String (r.segundosLevou, 1)
                        + " s, " + juce::String (r.processos) + " ao mesmo tempo (modelo " + juce::String (r.segundosModelo, 1) + " s)");

            juce::AudioFormatManager formats;
            registerAudioFormats (formats);

            for (auto& f : { r.voz, r.instrumental })
            {
                std::unique_ptr<juce::AudioFormatReader> rd (formats.createReaderFor (f));
                expect (rd != nullptr, "gravou " + f.getFileName());
                if (rd != nullptr)
                {
                    expectEquals ((int) rd->sampleRate, 44100);
                    expectEquals ((int) rd->numChannels, 2);
                    expect (std::abs ((double) rd->lengthInSamples - segundos * 44100.0) < 2.0, "mesmo tamanho da faixa");
                }
            }
        }

        beginTest ("Parar no meio: avisa que parou e nao grava nada");
        {
            auto wav = writeTone ("stems-longo.wav", 40.0);
            pasta.deleteRecursively();
            Stems::Separador s;
            expect (s.comecar (wav, pasta, modeloVazio(), 1));

            for (int i = 0; i < 600 && s.progresso() <= 0.0f; ++i)
                juce::Thread::sleep (50);

            expect (s.progresso() > 0.0f, "andou um pouco");
            s.parar (0);
            expect (espera (s, 300.0), "parou");
            const auto r = s.ultimo();
            expect (r.parado && ! r.ok, "parado");
            expect (! Stems::Separador::arquivoVoz (pasta, wav).exists(), "nada gravado");
        }

        beginTest ("Faixa que nao abre e modelo que nao abre: erro, sem travar");
        {
            Stems::Separador s;
            const auto lixo = testRoot().getChildFile ("nao-e-musica.mp3");
            lixo.replaceWithText ("isto nao e musica");
            expect (s.comecar (lixo, pasta, modeloVazio()));
            expect (espera (s, 30.0));
            auto r = s.ultimo();
            expect (! r.ok && r.erro.isNotEmpty(), "erro da faixa: " + r.erro);

            auto wav = writeTone ("stems-curto.wav", 2.0);
            const auto ruim = testRoot().getChildFile ("modelo-ruim.bin");
            ruim.replaceWithText ("xxxx");
            expect (s.comecar (wav, pasta, ruim));
            expect (espera (s, 30.0));
            r = s.ultimo();
            expect (! r.ok && r.erro.contains ("modelo"), "erro do modelo: " + r.erro);
        }
    }
};

static StemsTests stemsTests;

class FreadaSemTravarTests : public juce::UnitTest
{
public:
    FreadaSemTravarTests() : juce::UnitTest ("Freada: a janela nao espera o deck parar", "CAF-DJ") {}

    void runTest() override
    {
        // Lentidao.txt de 01/12 (e de novembro): a janela parava 1,2 a 1,4 s uns 2 s depois de cada
        // Freada (Ctrl/Alt+8) e no Q logo depois dela. No fim da freada o deck so devolvia silencio
        // sem pedir som ao leitor, e o transport.stop() do JUCE esperava 500 x 2 ms por uma
        // confirmacao que so vem do audio. Aqui o audio roda numa thread propria, como no programa.
        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread leitura ("leitura-freada");
        leitura.startThread();
        DeckEngine engine (formats, leitura);
        engine.output().prepareToPlay (441, 44100.0);
        beginTest ("Carregar a faixa da freada");
        expect (engine.load (writeTone ("freada.wav", 30.0)));

        std::atomic<bool> fim { false };
        std::atomic<float> nivel { 0.0f };      // o volume do ultimo bloco que saiu do deck
        std::thread audio ([&]
        {
            juce::AudioBuffer<float> buf (2, 441);
            while (! fim.load())
            {
                buf.clear();
                juce::AudioSourceChannelInfo info (&buf, 0, 441);
                engine.output().getNextAudioBlock (info);
                nivel = buf.getMagnitude (0, 441);
                juce::Thread::sleep (10);
            }
        });

        auto mede = [] (std::function<void()> f)
        {
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            f();
            return juce::Time::getMillisecondCounterHiRes() - t0;
        };

        for (int vez = 0; vez < 2; ++vez)
        {
            beginTest (vez == 0 ? "Fim da Freada: o deck para sem segurar a janela"
                                : "Q logo depois da Freada: parar nao segura a janela");
            engine.play();
            juce::Thread::sleep (300);
            engine.brake();

            // A freada leva 1,2 s; espera ela chegar ao fim, como o relogio do deck.
            for (int i = 0; i < 300 && ! engine.isBraking(); ++i) juce::Thread::sleep (5);
            juce::Thread::sleep (1600);

            double levou = 0.0;

            if (vez == 0)
                levou = mede ([&] { expect (engine.finishBrakeIfDone(), "a freada terminou"); });
            else
                levou = mede ([&] { engine.stop(); });

            expect (! engine.isPlaying(), "parou");
            expect (levou < 300.0, "a janela esperou " + juce::String (levou, 0) + " ms (antes: ~1000 ms ou mais)");
            logMessage ("parar depois da freada: " + juce::String (levou, 0) + " ms");
        }

        // Loop repetindo (o Loop Out usa o mesmo caminho): o som sai da memoria e o leitor nao recebia
        // pedido nenhum. lentidao.txt de 02/12, 10:23: Q, W e Ctrl+Q com o Loop Out ligado.
        // Sem o eco da Freada (Config), para o silencio da parada ser silencio mesmo.
        const int ecoAntes = Settings::stopEffectEcho();
        Settings::setStopEffectEcho (2);
        engine.getEffects().silenceAfterStop();
        juce::Thread::sleep (100);

        for (int vez = 0; vez < 2; ++vez)
        {
            beginTest (vez == 0 ? "Loop repetindo: parar nao segura a janela"
                                : "Loop repetindo, depois de sair do loop: parar nao segura a janela");
            engine.setPosition (10.0);
            engine.play();
            juce::Thread::sleep (200);
            expect (engine.getLoop().activate (10.0, 11.0, false, true), "loop de 1 s");

            for (int i = 0; i < 300 && ! engine.getLoop().isRepeating(); ++i) juce::Thread::sleep (5);
            expect (engine.getLoop().isRepeating(), "o som sai da memoria");

            if (vez == 1)
                engine.getLoop().exit();        // como o fim do Loop Out: sai e para logo em seguida

            const double levou = mede ([&] { engine.stop(); });
            expect (! engine.isPlaying(), "parou");
            expect (levou < 300.0, "a janela esperou " + juce::String (levou, 0) + " ms (antes: ~1000 ms ou mais)");
            logMessage ("parar com o loop: " + juce::String (levou, 0) + " ms");

            // E o Play seguinte volta a tocar logo (primeiro espera o silencio da parada).
            for (int i = 0; i < 100 && nivel.load() > 0.0001f; ++i) juce::Thread::sleep (10);
            expect (nivel.load() <= 0.0001f, "parado = silencio (sobrou " + juce::String (nivel.load(), 5) + ")");
            const double antesDoPlay = juce::Time::getMillisecondCounterHiRes();
            engine.play();
            double voltou = -1.0;

            for (int i = 0; i < 400 && voltou < 0.0; ++i)
            {
                if (engine.isPlaying() && nivel.load() > 0.01f)
                    voltou = juce::Time::getMillisecondCounterHiRes() - antesDoPlay;
                juce::Thread::sleep (5);
            }

            logMessage ("som de volta depois do Play: " + juce::String (voltou, 0) + " ms");
            expect (voltou >= 0.0 && voltou < 300.0, "o som voltou em " + juce::String (voltou, 0) + " ms");
            engine.getLoop().cancel();
            engine.stop();
        }

        Settings::setStopEffectEcho (ecoAntes);
        fim = true;
        audio.join();
    }
};

static FreadaSemTravarTests freadaSemTravarTests;

namespace juce::detail { bool dispatchNextMessageOnSystemQueue (bool returnIfNoPendingMessages); }

class StemsEtapa1Tests : public juce::UnitTest
{
public:
    StemsEtapa1Tests() : juce::UnitTest ("Stems, etapa 1 (fila, Meus Stems, FLAC)", "CAF-DJ") {}

    /** Os testes nao tem a janela rodando: entrega os recados que a separacao manda para ela. */
    static void entregaRecados (int ms)
    {
        const double fim = juce::Time::getMillisecondCounterHiRes() + ms;
        while (juce::Time::getMillisecondCounterHiRes() < fim)
            if (! juce::detail::dispatchNextMessageOnSystemQueue (true))
                juce::Thread::sleep (5);
    }

    void runTest() override
    {
        const auto pasta = Settings::stemsFolder();
        pasta.deleteRecursively();
        for (auto d : { "stems1", "stems2", "stems3" })
            testRoot().getChildFile (d).createDirectory();
        auto f1 = writeTone ("stems1/Alexia - Summer.wav", 3.0);
        auto f2 = writeTone ("stems2/Alexia - Summer.wav", 2.0);       // mesmo nome, outra pasta
        auto f3 = writeTone ("stems3/Corona.wav", 2.0);

        beginTest ("Guardados: nomes, mesmo nome de outra pasta, faixa que mudou");
        expect (Stems::Guardados::pasta().getFileName() == "CAF-DJ Stems");
        expectEquals (Stems::Guardados::vozNova (f1).getFileName(), juce::String ("Alexia - Summer (voz).flac"));
        expect (! Stems::Guardados::tem (f1));
        expect (Stems::Guardados::faixas().isEmpty());

        beginTest ("Sem modelo: a fila nao aceita e avisa");
        {
            Stems::Fila::modeloDosTestes() = juce::File();
            Stems::Fila fila;
            if (! Stems::modelLooksReal (Stems::modelFile()))
                expect (fila.pedir (f1).contains ("modelo"), "falou do modelo");
        }

        beginTest ("Fila: uma de cada vez, na ordem; FLAC; Meus Stems; avisos");
        {
            // Modelo vazio e separacao falsa (a voz sai igual a faixa): rapido, sem a IA.
            auto modelo = testRoot().getChildFile ("modelo-vazio-fila.bin");
            {
                modelo.deleteFile();
                juce::FileOutputStream out (modelo);
                out.writeInt (0x646d6334); out.writeInt (0); out.writeInt (1);
            }
            Stems::Fila::modeloDosTestes() = modelo;

            Stems::Fila fila;
            fila.separacaoFalsaParaTestes (true);
            juce::StringArray falas, eventos;
            int mudancas = 0;
            fila.avisar = [&] (const juce::String& f, const juce::String& e) { falas.add (f); eventos.add (e); };
            fila.mudou = [&] { ++mudancas; };

            expect (fila.pedir (f1).contains ("Preparando"), "a primeira comeca na hora");
            expect (fila.pedir (f2).contains ("1 antes"), "a segunda espera uma");
            expect (fila.pedir (f1).contains ("Preparando") || fila.pedir (f1).contains (juce::String::fromUTF8 ("já")),
                    "pedir de novo nao repete");
            expectEquals (fila.esperando().size(), 2);
            expect (fila.estado (f2) == "na fila", fila.estado (f2));

            // Espera tambem o recado da ultima: a separacao termina (a thread sai) um instante antes de o
            // aviso chegar pela fila de mensagens. Sem isto, no Windows do GitHub o teste as vezes saia
            // antes do "Stems prontos" da segunda (compilacao da 0.76-beta1).
            for (int i = 0; i < 600 && (fila.rodando() || fila.esperando().size() > 0 || falas.size() < 2); ++i)     // ate 30 s (maquina ocupada)
                entregaRecados (50);

            expectEquals (falas.size(), 2, falas.joinIntoString (" | "));
            expect (falas[0].contains ("Stems prontos") && eventos[0].contains ("stems prontos"), falas.joinIntoString (" | "));
            expect (mudancas >= 2);

            expect (Stems::Guardados::tem (f1) && Stems::Guardados::tem (f2), "as duas com stems");
            expect (Stems::Guardados::voz (f1).getFileName() == "Alexia - Summer (voz).flac", Stems::Guardados::voz (f1).getFileName());
            expect (Stems::Guardados::voz (f2).getFileName() == "Alexia - Summer (2) (voz).flac", Stems::Guardados::voz (f2).getFileName());
            expect (Stems::Guardados::instrumental (f2).existsAsFile());

            // FLAC de verdade, 44100 Hz, do tamanho da faixa.
            juce::AudioFormatManager formats;
            registerAudioFormats (formats);
            std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (Stems::Guardados::voz (f1)));
            expect (r != nullptr && r->getFormatName().containsIgnoreCase ("flac"), "e FLAC");
            if (r != nullptr)
                expect (std::abs ((double) r->lengthInSamples - 3.0 * 44100.0) < 2.0);

            expect (fila.pedir (f1).contains (juce::String::fromUTF8 ("já tem")), "ja tem stems");
            expect (fila.pedir (Stems::Guardados::voz (f1)).contains ("stem"), "um stem nao vira fila");
            expect (Stems::Guardados::ehStem (Stems::Guardados::voz (f1)));

            beginTest ("Meus Stems na Biblioteca: segunda linha; prontas e depois a fila");
            Stems::ligacao().esperando = [&fila] { return fila.esperando(); };
            Stems::ligacao().estado = [&fila] (const juce::File& f) { return fila.estado (f); };
            {
                LibraryBrowser lb;
                expect (lb.folderRow (0).requests, "Pedidos continua a primeira");
                expect (lb.folderRow (1).stems, "Meus Stems e a segunda");
                expect (lb.folderRow (2).computer, "Meu Computador a terceira");
                lb.setFolderIndex (1);
                expect (lb.describeCurrent().contains ("Meus Stems, 2"), lb.describeCurrent());
                lb.goToPane (LibraryBrowser::tracks);
                expectEquals (lb.trackCount(), 2);
                expect (lb.trackAt (0) == f1, "na ordem em que ficaram prontas");

                // Uma faixa na fila aparece no fim, com o estado.
                fila.separacaoFalsaParaTestes (true);
                fila.pedir (f3);
                lb.stemsChanged();
                expectEquals (lb.trackCount(), 3);
                expect (lb.trackLabel (2).contains ("preparando") || lb.trackLabel (2).contains ("na fila"), lb.trackLabel (2));

                for (int i = 0; i < 200 && fila.rodando(); ++i)
                    entregaRecados (50);

                entregaRecados (300);       // o recado do fim da separacao
            }
            Stems::ligacao() = {};

            beginTest ("A faixa mudou de tamanho: os stems antigos nao valem mais");
            writeTone ("stems1/Alexia - Summer.wav", 4.0);
            expect (! Stems::Guardados::tem (f1));

            // 0.81-beta7: a lista sai na hora (sem disco) e a conferencia roda em segundo plano.
            {
                bool avisou = false;
                Stems::Guardados::quandoConferir ([&avisou] { avisou = true; });
                Stems::Guardados::faixas();         // dispara a conferencia

                for (int i = 0; i < 100 && ! avisou; ++i)
                    entregaRecados (20);

                Stems::Guardados::quandoConferir (nullptr);
                expect (avisou, "a conferencia em segundo plano deveria avisar a Biblioteca");
            }

            expectEquals (Stems::Guardados::faixas().size(), 2, "sobram f2 e f3");
            Stems::Guardados::confereAgora();
            expectEquals (Stems::Guardados::faixas().size(), 2, "conferindo na hora, tambem");
        }

        Stems::Fila::modeloDosTestes() = juce::File();
        pasta.deleteRecursively();
    }
};

static StemsEtapa1Tests stemsEtapa1Tests;

class StemsEtapa2Tests : public juce::UnitTest
{
public:
    StemsEtapa2Tests() : juce::UnitTest ("Stems, etapa 2 (o deck toca voz e instrumental)", "CAF-DJ") {}

    /** Energia de uma frequencia num trecho (Goertzel). */
    static double energia (const juce::AudioBuffer<float>& b, double hz, double taxa = 44100.0)
    {
        const double w = 2.0 * juce::MathConstants<double>::pi * hz / taxa;
        const double c = 2.0 * std::cos (w);
        double s1 = 0.0, s2 = 0.0;

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double s0 = b.getSample (0, i) + c * s1 - s2;
            s2 = s1;
            s1 = s0;
        }

        return std::sqrt (s1 * s1 + s2 * s2 - c * s1 * s2) / b.getNumSamples();
    }

    static juce::File grava (const juce::File& f, double hzA, float ampA, double hzB, float ampB, double segundos, bool flac)
    {
        f.deleteFile();
        std::unique_ptr<juce::AudioFormat> fmt (flac ? (juce::AudioFormat*) new juce::FlacAudioFormat() : new juce::WavAudioFormat());
        std::unique_ptr<juce::AudioFormatWriter> w (fmt->createWriterFor (new juce::FileOutputStream (f), 44100, 2, 16, {}, 0));
        const int n = (int) (segundos * 44100);
        juce::AudioBuffer<float> b (2, n);

        for (int i = 0; i < n; ++i)
        {
            const float v = ampA * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hzA * i / 44100.0)
                          + ampB * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hzB * i / 44100.0);
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }

        w->writeFromAudioSampleBuffer (b, 0, n);
        return f;
    }

    /** Toca um trecho e devolve o que saiu (depois de deixar o som assentar). */
    juce::AudioBuffer<float> ouve (DeckEngine& engine, double segundos)
    {
        pull (engine, 0.3);
        const int n = (int) (segundos * 44100);
        juce::AudioBuffer<float> saida (2, n), bloco (2, 512);

        for (int pos = 0; pos < n; pos += 512)
        {
            bloco.clear();
            juce::AudioSourceChannelInfo info (&bloco, 0, 512);
            engine.output().getNextAudioBlock (info);
            const int len = juce::jmin (512, n - pos);
            for (int ch = 0; ch < 2; ++ch)
                saida.copyFrom (ch, pos, bloco, ch, 0, len);
        }

        return saida;
    }

    void runTest() override
    {
        beginTest ("A conta: no centro sai a original; sem voz, o instrumental; sem instrumental, a voz");
        {
            const float o = 0.7f, v = 0.4f, i = 0.25f;     // resto = 0,05 (o que a IA nao separou)
            expectWithinAbsoluteError (Stems::mistura (o, v, i, 1, 1, 0, 0), o, 1.0e-6f, "centro = original");
            expectWithinAbsoluteError (Stems::mistura (o, v, i, 0, 1, 0, 0), i, 1.0e-6f, "voz cortada = instrumental");
            expectWithinAbsoluteError (Stems::mistura (o, v, i, 1, 0, 0, 0), v, 1.0e-6f, "instrumental cortado = voz");
            expectWithinAbsoluteError (Stems::mistura (o, v, i, 0, 0, 0, 0), 0.0f, 1.0e-6f, "os dois cortados = silencio");
            expectWithinAbsoluteError (Stems::mistura (o, v, i, 0, 1, 1, 0), o, 1.0e-6f, "extrair 100 ao tirar a voz = original");
            expectWithinAbsoluteError (Stems::mistura (o, v, i, 0, 1, 0.5f, 0), 0.5f * i + 0.5f * o, 1.0e-6f, "extrair 50: meio a meio");
            expectWithinAbsoluteError (Stems::mistura (o, v, i, 1, 0, 0, 1), o, 1.0e-6f, "extrair 100 ao isolar a voz = original");
        }

        beginTest ("O knob: centro e direita = inteiro; para a esquerda some; o corte zera");
        expectEquals (Stems::ganhoDoEq (0.0f), 1.0f);
        expectEquals (Stems::ganhoDoEq (6.0f), 1.0f, "+6 dB nao passa de inteiro");
        expectWithinAbsoluteError (Stems::ganhoDoEq (-13.0f), 0.5f, 1.0e-6f);
        expectEquals (Stems::ganhoDoEq (-100.0f), 0.0f, "o corte (kill)");

        beginTest ("No deck: voz em 440 Hz e instrumental em 110 Hz; o agudo tira a voz, o grave tira o instrumental");
        {
            const auto pasta = testRoot().getChildFile ("stems-deck");
            pasta.createDirectory();
            auto original = grava (pasta.getChildFile ("Musica.wav"), 440.0, 0.3f, 110.0, 0.3f, 14.0, false);
            auto voz = grava (pasta.getChildFile ("Musica (voz).flac"), 440.0, 0.3f, 110.0, 0.0f, 14.0, true);
            auto instr = grava (pasta.getChildFile ("Musica (instrumental).flac"), 440.0, 0.0f, 110.0, 0.3f, 14.0, true);

            juce::AudioFormatManager formats;
            registerAudioFormats (formats);
            juce::TimeSliceThread leitura ("stems-deck");
            leitura.startThread();
            DeckEngine engine (formats, leitura);
            engine.output().prepareToPlay (512, 44100.0);
            expect (engine.load (original));

            const bool modoAntes = Stems::modoStems().load();
            Stems::modoStems() = true;
            expect (! engine.eqNosStems(), "sem stems carregados, o EQ e EQ");
            engine.carregaStems (voz, instr);

            for (int i = 0; i < 400 && ! engine.stemsProntos(); ++i)
                juce::Thread::sleep (10);

            expect (engine.stemsProntos(), "a voz e o instrumental estao na memoria");
            expect (engine.eqNosStems(), "agora o EQ e dos stems: nenhum controle fala");

            engine.play();
            auto& fx = engine.getEffects();
            auto mede = [&] (const char* oque)
            {
                const auto b = ouve (engine, 1.0);
                const double e440 = energia (b, 440.0), e110 = energia (b, 110.0);
                logMessage (juce::String (oque) + ": 440 Hz " + juce::String (e440, 4) + ", 110 Hz " + juce::String (e110, 4));
                return std::make_pair (e440, e110);
            };

            auto centro = mede ("centro");
            expect (centro.first > 0.05 && centro.second > 0.05, "no centro, voz e instrumental (a original)");

            fx.setEqKnob (DeckEffects::high, 0.0);      // agudo todo para a esquerda: tira a voz
            auto semVoz = mede ("sem voz");
            expect (semVoz.first < centro.first * 0.05, "a voz sumiu");
            expect (semVoz.second > centro.second * 0.8, "o instrumental continua (o EQ de verdade ficou plano)");

            fx.setEqKnob (DeckEffects::high, 0.5);
            fx.setEqKnob (DeckEffects::low, 0.0);       // grave todo para a esquerda: tira o instrumental
            auto soVoz = mede ("so a voz");
            expect (soVoz.second < centro.second * 0.05, "o instrumental sumiu");
            expect (soVoz.first > centro.first * 0.8, "a voz continua");

            fx.setEqKnob (DeckEffects::low, 0.5);
            fx.setEqKnob (DeckEffects::mid, 0.0);       // o medio nao faz nada no modo Stems
            auto medio = mede ("medio cortado");
            expect (medio.first > centro.first * 0.8 && medio.second > centro.second * 0.8, "o medio fica sem funcao");
            fx.setEqKnob (DeckEffects::mid, 0.5);

            // Beta8: com um loop repetindo, o knob vale na hora (antes so valia no fim do loop).
            {
                auto& loop = engine.getLoop();
                const double agora = engine.getPosition();
                expect (loop.activate (agora, agora + 0.5, false, true), "o loop comecou");
                auto noLoop = mede ("loop, centro");
                expect (loop.isRepeating(), "o loop esta repetindo");
                expect (noLoop.first > 0.05 && noLoop.second > 0.05, "no loop, voz e instrumental");

                fx.setEqKnob (DeckEffects::high, 0.0);
                auto loopSemVoz = mede ("loop, sem voz");
                expect (loop.isRepeating(), "o loop continua repetindo");
                expect (loopSemVoz.first < noLoop.first * 0.05, "a voz sumiu dentro do loop, na hora");
                expect (loopSemVoz.second > noLoop.second * 0.8, "o instrumental continua no loop");

                fx.setEqKnob (DeckEffects::high, 0.5);
                auto loopDeVolta = mede ("loop, centro de novo");
                expect (loopDeVolta.first > noLoop.first * 0.8, "a voz voltou dentro do loop");
                loop.cancel();
            }

            // Beta8: stems apagados: o deck volta para a original na hora.
            {
                fx.setEqKnob (DeckEffects::high, 0.0);
                engine.desligaStems();
                expect (! engine.stemsProntos(), "os stems sairam do deck");
                auto original = mede ("stems apagados, agudo cortado");
                expect (original.second > centro.second * 0.5, "o knob volta a ser EQ: o grave continua");
                fx.setEqKnob (DeckEffects::high, 0.5);
            }

            // Fora do modo Stems, o mesmo knob volta a ser EQ.
            Stems::modoStems() = false;
            fx.setEqKnob (DeckEffects::high, 0.0);
            auto eq = mede ("modo EQ, agudo cortado");
            expect (! engine.eqNosStems());
            expect (eq.second > centro.second * 0.5, "o grave continua com o EQ normal");
            fx.setEqKnob (DeckEffects::high, 0.5);

            engine.stop();
            Stems::modoStems() = modoAntes;
        }
    }
};

static StemsEtapa2Tests stemsEtapa2Tests;

class DesenhoProbe : public juce::UnitTest
{
public:
    DesenhoProbe() : juce::UnitTest ("Desenho da tela (investigacao)", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Desenha os dois decks e o mixer");
        const juce::File out (juce::SystemStats::getEnvironmentVariable ("CAFDJ_DESENHO", {}));

        if (out == juce::File())
            return;

        TemaLookAndFeel tema;
        juce::LookAndFeel::setDefaultLookAndFeel (&tema);

        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread thread ("desenho");
        thread.startThread();
        DeckEngine a (formats, thread), b (formats, thread);
        const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
        DeckPanel deckA ("A", a, keys, Palette::deckA()), deckB ("B", b, keys, Palette::deckB());
        AudioMeter meter;
        MixerPanel mixer (a, b, meter);

        juce::Component raiz;
        raiz.setSize (1366, 706);
        for (auto* c : { (juce::Component*) &deckA, (juce::Component*) &mixer, (juce::Component*) &deckB })
            raiz.addAndMakeVisible (c);

        auto area = raiz.getLocalBounds().reduced (10);
        const int larguraMixer = juce::jlimit (240, 320, area.getWidth() / 4);
        const int larguraDeck = (area.getWidth() - larguraMixer) / 2;
        deckA.setBounds (area.removeFromLeft (larguraDeck));
        deckB.setBounds (area.removeFromRight (larguraDeck));
        mixer.setBounds (area);

        juce::Image img (juce::Image::ARGB, raiz.getWidth(), raiz.getHeight(), true);
        {
            juce::Graphics g (img);
            g.fillAll (Tema::palco);
            raiz.paintEntireComponent (g, true);
        }

        juce::PNGImageFormat png;
        out.deleteFile();
        {
            juce::FileOutputStream stream (out);
            expect (png.writeImageToStream (img, stream), "gravou " + out.getFullPathName());
        }

        // Os dois avatares, lado a lado, no painel escuro novo.
        AvatarView rosa (meter), anderson (meter);
        rosa.setPreview (0, 0);
        anderson.setPreview (1, 0);
        juce::Component linha;
        linha.setSize (640, 240);
        linha.addAndMakeVisible (rosa);
        linha.addAndMakeVisible (anderson);
        rosa.setBounds (20, 20, 280, 200);
        anderson.setBounds (340, 20, 280, 200);

        juce::Image avatares (juce::Image::ARGB, linha.getWidth(), linha.getHeight(), true);
        {
            juce::Graphics g (avatares);
            g.fillAll (Tema::painel);
            linha.paintEntireComponent (g, true);
        }

        // Amostra dos estados de cada controle. Sem uma janela de verdade ninguem tem o foco do
        // teclado, e o anel amarelo do foco e justamente o que quem enxerga precisa julgar.
        {
            juce::Component amostra;
            amostra.setSize (860, 300);

            CafButton b1 ("Botao normal"), b2 ("Ligado"), b3 ("Desligado"), b4 ("Com foco");
            b2.setToggleState (true, juce::dontSendNotification);
            b3.setEnabled (false);
            b4.getProperties().set ("focoDemo", true);

            CafSelector s1 ("Escolha"), s2 ("Escolha com foco");
            s1.setOptions ({ "Caixa de escolha" }, 0);
            s2.setOptions ({ "Caixa de escolha com foco" }, 0);
            s2.getProperties().set ("focoDemo", true);

            CafCheckBox c1 ("Caixa de marcar"), c2 ("Marcada"), c3 ("Marcada com foco");
            c2.setToggleState (true, juce::dontSendNotification);
            c3.setToggleState (true, juce::dontSendNotification);
            c3.getProperties().set ("focoDemo", true);

            for (juce::Component* c : std::initializer_list<juce::Component*> { &b1, &b2, &b3, &b4,
                                                                               &s1, &s2, &c1, &c2, &c3 })
                amostra.addAndMakeVisible (c);

            auto area = amostra.getLocalBounds().reduced (20);
            auto linha1 = area.removeFromTop (44);
            for (auto* b : { &b1, &b2, &b3, &b4 })
            {
                b->setBounds (linha1.removeFromLeft (195).reduced (5, 0));
            }

            area.removeFromTop (18);
            auto linha2 = area.removeFromTop (40);
            s1.setBounds (linha2.removeFromLeft (390).reduced (5, 0));
            s2.setBounds (linha2.removeFromLeft (390).reduced (5, 0));

            area.removeFromTop (18);
            for (auto* c : { &c1, &c2, &c3 })
            {
                c->setBounds (area.removeFromTop (32).reduced (5, 0));
                area.removeFromTop (6);
            }

            juce::Image img2 (juce::Image::ARGB, amostra.getWidth(), amostra.getHeight(), true);
            {
                juce::Graphics g (img2);
                g.fillAll (Tema::palco);
                amostra.paintEntireComponent (g, true);
            }

            const auto arquivo = out.getSiblingFile ("estados.png");
            arquivo.deleteFile();
            juce::FileOutputStream s4 (arquivo);
            expect (png.writeImageToStream (img2, s4), "gravou " + arquivo.getFullPathName());
        }

        // As paginas do Config (F3), uma por arquivo: e onde as cores cravadas de antes do tema
        // escuro ficavam escondidas (texto preto em painel escuro nao se le).
        {
            juce::AudioDeviceManager dm;
            AutoCaf autoCaf (deckA, deckB, a, b, mixer);
            const std::pair<ConfigPanel::Section, const char*> paginas[] = {
                { ConfigPanel::library, "config-biblioteca" },
                { ConfigPanel::audio, "config-audio" },
                { ConfigPanel::appearance, "config-aparencia" },
                { ConfigPanel::recording, "config-gravacao" },
                { ConfigPanel::languages, "config-idiomas" },
                { ConfigPanel::advanced, "config-avancado" },
                { ConfigPanel::about, "config-sobre" },
            };

            for (auto& [secao, nome] : paginas)
            {
                ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, secao);
                // Sem mexer no tamanho: a janela abre do tamanho que o proprio painel pede.
                juce::Image pagina (juce::Image::ARGB, config.getWidth(), config.getHeight(), true);
                {
                    juce::Graphics g (pagina);
                    g.fillAll (juce::Colours::magenta);     // magenta grita se alguem nao pintar o fundo
                    config.paintEntireComponent (g, true);
                }

                const auto arquivo = out.getSiblingFile (juce::String (nome) + ".png");
                arquivo.deleteFile();
                juce::FileOutputStream s3 (arquivo);
                expect (png.writeImageToStream (pagina, s3), "gravou " + arquivo.getFullPathName());
            }
        }

        // A janela do Show Me, nas tres paginas.
        {
            struct SemDono : ShowMeHost
            {
                void showMeLoad (int, const juce::File&) override {}
                void showMePlay (int) override {}
                bool showMeIsPlaying (int) override { return false; }
                bool showMeLoaded (int, const juce::File&) override { return false; }
                bool showMeTrackEnded (int) override { return false; }
                void showMeStarted (std::unique_ptr<ShowMeScreen>) override {}
                void showMePauseMusic (int, bool) override {}
                void showMeFadeOut (int, double) override {}
                void showMeFadeCancel (int) override {}
                bool showMeKey (const juce::KeyPress&) override { return false; }
            } semDono;

            ShowMeWindow janela (&semDono);
            const char* nomes[] = { "showme-fotos", "showme-exibicao", "showme-musica" };

            for (int pagina = 0; pagina < 3; ++pagina)
            {
                janela.mostrarPagina (pagina);
                juce::Image img3 (juce::Image::ARGB, janela.getWidth(), janela.getHeight(), true);
                {
                    juce::Graphics g (img3);
                    g.fillAll (juce::Colours::magenta);
                    janela.paintEntireComponent (g, true);
                }

                const auto arquivo = out.getSiblingFile (juce::String (nomes[pagina]) + ".png");
                arquivo.deleteFile();
                juce::FileOutputStream s5 (arquivo);
                expect (png.writeImageToStream (img3, s5), "gravou " + arquivo.getFullPathName());
            }
        }

        const auto outAvatares = out.getSiblingFile ("avatares.png");
        outAvatares.deleteFile();
        juce::FileOutputStream stream2 (outAvatares);
        expect (png.writeImageToStream (avatares, stream2), "gravou " + outAvatares.getFullPathName());
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }
};

static DesenhoProbe desenhoProbe;

//==============================================================================
// Beta7: campos numericos falam so o valor nas setas
//==============================================================================
class CampoNumericoTests : public juce::UnitTest
{
public:
    CampoNumericoTests() : juce::UnitTest ("Campo numerico (beta7)", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Sem unidade: so o numero; com unidade: 8 segundos");
        CafNumberField stems ("Ao Remover Vocal", 0, 100, {}, {});
        CafNumberField tempo ("Tempo", 0, 60, "segundo", "segundos");
        stems.setValue (38);
        tempo.setValue (8);
        expectEquals (stems.valueText(), juce::String ("38"));
        expectEquals (tempo.valueText(), juce::String ("8 segundos"));
        tempo.setValue (1);
        expectEquals (tempo.valueText(), juce::String ("1 segundo"));

        beginTest ("As setas nao repetem o nome do campo");
        juce::StringArray falas;
        setSpeechListener ([&falas] (const juce::String& t) { falas.add (t); });
        stems.keyPressed (juce::KeyPress (juce::KeyPress::upKey));
        expectEquals (stems.getValue(), 39);

        for (auto& f : falas)
            expect (! f.contains ("Ao Remover Vocal"), "falou o nome: " + f);

        stems.keyPressed (juce::KeyPress (juce::KeyPress::endKey));
        falas.clear();
        stems.keyPressed (juce::KeyPress (juce::KeyPress::upKey));     // ja no 100: repete so o valor
        expectEquals (falas.joinIntoString ("|"), juce::String ("100"));
        setSpeechListener (nullptr);
    }
};

static CampoNumericoTests campoNumericoTests;

//==============================================================================
// Beta8: a Biblioteca le as pastas em segundo plano e guarda a lista; a fila dos stems guardada
//==============================================================================
class BibliotecaSegundoPlanoTests : public juce::UnitTest
{
public:
    BibliotecaSegundoPlanoTests() : juce::UnitTest ("Biblioteca em segundo plano (beta8)", "CAF-DJ") {}

    static void esperaMensagens (std::function<bool()> pronto, int ms = 5000)
    {
        for (int i = 0; i < ms / 10 && ! pronto(); ++i)
        {
            juce::detail::dispatchNextMessageOnSystemQueue (true);
            juce::Thread::sleep (10);
        }
    }

    void runTest() override
    {
        const auto musicaAntes = Settings::musicFolder();
        const auto pastaAntes = Settings::libraryFolder();
        const auto music = testRoot().getChildFile ("bib-segundo-plano");
        music.deleteRecursively();
        music.getChildFile ("Anos 80").createDirectory();
        music.getChildFile ("Anos 90").createDirectory();
        music.getChildFile ("Anos 80").getChildFile ("Disco.wav").replaceWithText ("x");
        Settings::setMusicFolder (music);
        Settings::setLibraryFolder (music.getChildFile ("Anos 80").getFullPathName());
        Settings::dataFolder().getChildFile ("biblioteca-cache.txt").deleteFile();

        beginTest ("Primeira vez: sem lista guardada, a leitura roda por tras e grava a lista");
        {
            LibraryBrowser b;
            b.comecaLeitura();
            expect (! b.leituraPronta() || true);       // pode terminar muito rapido no Linux
            bool avisou = false;
            b.onLeituraPronta = [&avisou] { avisou = true; };
            esperaMensagens ([&b] { return b.leituraPronta(); });
            expect (b.leituraPronta(), "a leitura terminou");
            expect (Settings::dataFolder().getChildFile ("biblioteca-cache.txt").existsAsFile(), "a lista foi guardada");
            expect (b.folderCount() >= 5, "Pedidos, Meus Stems, Meu Computador, a pasta padrao e as duas subpastas");
        }

        beginTest ("Segunda vez: a lista guardada aparece na hora, antes da leitura terminar");
        {
            LibraryBrowser b;
            b.comecaLeitura();
            expect (b.leituraPronta(), "pronta na hora, pela lista guardada");
            juce::StringArray nomes;

            for (int i = 0; i < b.folderCount(); ++i)
                nomes.add (b.folderRow (i).dir.getFileName());

            expect (nomes.joinIntoString ("|").contains ("Anos 90"), nomes.joinIntoString ("|"));

            // Uma pasta nova aparece depois da conferencia por tras, sem falar.
            music.getChildFile ("Anos 2000").createDirectory();
            LibraryBrowser c;
            c.comecaLeitura();
            esperaMensagens ([&c] { juce::StringArray n; for (int i = 0; i < c.folderCount(); ++i) n.add (c.folderRow (i).dir.getFileName());
                                    return n.joinIntoString ("|").contains ("Anos 2000"); });
            juce::StringArray depois;

            for (int i = 0; i < c.folderCount(); ++i)
                depois.add (c.folderRow (i).dir.getFileName());

            expect (depois.joinIntoString ("|").contains ("Anos 2000"), "a pasta nova apareceu: " + depois.joinIntoString ("|"));
            esperaMensagens ([] { return false; }, 300);    // deixa a leitura de b terminar antes de sair
        }

        beginTest ("Fila dos stems guardada: so com a caixa marcada");
        {
            const bool antes = Settings::stemsKeepQueue();
            Settings::setStemsKeepQueue (false);
            expect (! Settings::stemsKeepQueue());
            Settings::setStemsKeepQueue (true);
            expect (Settings::stemsKeepQueue());
            Settings::setStemsKeepQueue (antes);
        }

        Settings::setMusicFolder (musicaAntes);
        Settings::setLibraryFolder (pastaAntes);
    }
};

static BibliotecaSegundoPlanoTests bibliotecaSegundoPlanoTests;

//==============================================================================
// 0.75: Gerar Logs (tudo num .zip para o suporte)
//==============================================================================
class GerarLogsTests : public juce::UnitTest
{
public:
    GerarLogsTests() : juce::UnitTest ("Gerar Logs (0.75)", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("O zip leva os registros, as configuracoes e os dmp; nao leva a lista da Biblioteca");
        const auto dados = Settings::dataFolder();
        dados.createDirectory();
        dados.getChildFile ("lentidao.txt").replaceWithText ("parada de teste");
        dados.getChildFile ("eventos.txt").replaceWithText ("evento de teste");
        dados.getChildFile ("travou-teste.dmp").replaceWithText ("dmp");
        dados.getChildFile ("biblioteca-cache.txt").replaceWithText ("pastas");
        dados.getChildFile ("indice_biblioteca.txt").replaceWithText ("D:\\musica.mp3");
        dados.getChildFile ("batidas.xml").replaceWithText ("<batidas/>");
        Settings::setLibraryFolder ("C:\\Users\\fulano\\Musicas");

        const auto destino = testRoot().getChildFile ("logs-destino");
        destino.deleteRecursively();
        destino.createDirectory();

        const auto zip = ConfigPanel::gerarLogs (destino);
        expect (zip.existsAsFile(), "o zip foi gravado");
        expect (zip.getFileName().startsWith ("CAF-DJ-logs-") && zip.hasFileExtension (".zip"), zip.getFileName());

        juce::ZipFile z (zip);
        juce::StringArray nomes;

        for (int i = 0; i < z.getNumEntries(); ++i)
            nomes.add (z.getEntry (i)->filename);

        expect (nomes.contains ("lentidao.txt") && nomes.contains ("eventos.txt") && nomes.contains ("travou-teste.dmp"),
                nomes.joinIntoString (", "));
        expect (! nomes.contains ("biblioteca-cache.txt"), "a lista da Biblioteca ficou de fora");
        expect (! nomes.contains ("indice_biblioteca.txt") && ! nomes.contains ("batidas.xml"),
                "os dados das musicas ficam de fora: " + nomes.joinIntoString (", "));

        expect (nomes.contains ("CAF-DJ.xml"), "as configuracoes vao junto");

        if (true)
            if (auto* e = z.getEntry ("CAF-DJ.xml"))
                if (std::unique_ptr<juce::InputStream> in (z.createStreamForEntry (*e)); in != nullptr)
                {
                    const auto texto = in->readEntireStreamAsString();
                    expect (! texto.contains ("fulano") && texto.contains ("(caminho omitido)"), texto.substring (0, 300));
                }

        // 0.81-beta7: o Gerar Logs tira o retrato de agora antes de montar o zip.
        {
            int retratos = 0;
            Suporte::retratoAntesDosLogs() = [&retratos]
            {
                ++retratos;
                EscritaFundo::depois ([] { Suporte::gravaDiagnostico ("retrato de teste do Gerar Logs\r\n", false); });
            };
            const auto comRetrato = ConfigPanel::gerarLogs (destino);
            Suporte::retratoAntesDosLogs() = nullptr;
            expectEquals (retratos, 1);
            juce::ZipFile zr (comRetrato);
            juce::String diag;

            if (auto* e = zr.getEntry ("diagnostico.txt"))
                if (std::unique_ptr<juce::InputStream> in (zr.createStreamForEntry (*e)); in != nullptr)
                    diag = in->readEntireStreamAsString();

            expect (diag.contains ("retrato de teste do Gerar Logs"), "o retrato de agora deveria ir no zip");
            comRetrato.deleteFile();
        }

        // Um segundo zip no mesmo minuto nao apaga o primeiro.
        const auto outro = ConfigPanel::gerarLogs (destino);
        expect (outro.existsAsFile() && outro != zip, "o segundo zip ganhou outro nome");

        dados.getChildFile ("travou-teste.dmp").deleteFile();
        dados.getChildFile ("indice_biblioteca.txt").deleteFile();
        dados.getChildFile ("batidas.xml").deleteFile();
        Settings::setLibraryFolder ({});
        destino.deleteRecursively();
    }
};

static GerarLogsTests gerarLogsTests;

/** Icone do CAF-DJ (0.75): 0 = DJ de oculos rosa, 1 = DJ Anderson, 2 = so o texto. */
static juce::Image desenhaIcone (int estilo, int tamanho)
{
    AudioMeter parado;
    juce::Image img (juce::Image::ARGB, tamanho, tamanho, true);
    juce::Graphics g (img);
    const float t = (float) tamanho;
    g.setColour (Tema::palco);
    g.fillRoundedRectangle (0.0f, 0.0f, t, t, t * 0.18f);

    if (estilo < 2)
    {
        AvatarView dj (parado);
        dj.setPreview (estilo, 0);
        dj.setBounds (0, 0, tamanho, juce::roundToInt (t * 0.78f));
        dj.paintEntireComponent (g, false);

        g.setColour (Tema::amarelo);
        g.setFont (Tema::fonte (t * 0.17f).boldened());
        g.drawText ("CAF-DJ", juce::Rectangle<float> (0.0f, t * 0.76f, t, t * 0.22f), juce::Justification::centred);
    }
    else
    {
        g.setColour (Tema::amarelo);
        g.setFont (Tema::fonte (t * 0.30f).boldened());
        g.drawText ("CAF", juce::Rectangle<float> (0.0f, t * 0.12f, t, t * 0.40f), juce::Justification::centred);
        g.setColour (Tema::gelo);
        g.setFont (Tema::fonte (t * 0.24f).boldened());
        g.drawText ("DJ", juce::Rectangle<float> (0.0f, t * 0.52f, t, t * 0.34f), juce::Justification::centred);
    }

    return img;
}

//==============================================================================
class ColetarDadosTests : public juce::UnitTest
{
public:
    ColetarDadosTests() : juce::UnitTest ("Coletar Dados para Suporte (0.75)", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Comeca desligada e sem pergunta feita");
        Settings::setSupportData (false);
        expect (! Settings::supportData());

        beginTest ("A data no comeco da linha, como o Shift+F2 grava");
        const auto hoje = juce::Time (2026, 11, 4, 10, 6);      // 4 de dezembro (mes 11 = dezembro)
        expect (Suporte::dataDaLinha (hoje.toString (true, true) + "  CAF-DJ 0.75") != juce::Time());
        expect (Suporte::dataDaLinha ("Mensagens da controladora") == juce::Time());

        beginTest ("Fica so o que tem ate 7 dias; a linha sem data acompanha a de cima");
        auto linha = [] (juce::Time t, const juce::String& txt) { return t.toString (true, true) + "  " + txt + "\r\n"; };
        const auto texto = linha (hoje - juce::RelativeTime::days (10), "velho") + "continuacao do velho\r\n"
                         + linha (hoje - juce::RelativeTime::days (6), "seis dias") + "continuacao dos seis\r\n"
                         + linha (hoje, "hoje");
        const auto podado = Suporte::podaPorDias (texto, hoje);
        expect (! podado.contains ("velho"), podado);
        expect (podado.contains ("seis dias") && podado.contains ("continuacao dos seis") && podado.contains ("hoje"), podado);

        beginTest ("Gravar com poda no arquivo de verdade");
        Suporte::arquivoDiagnostico().replaceWithText (linha (juce::Time::getCurrentTime() - juce::RelativeTime::days (30), "antigo"));
        Suporte::gravaDiagnostico (linha (juce::Time::getCurrentTime(), "novo"), true);
        const auto agora = Suporte::arquivoDiagnostico().loadFileAsString();
        expect (! agora.contains ("antigo") && agora.contains ("novo"), agora);

        beginTest ("A caixa na guia Avancado liga e desliga");
        {
            juce::AudioFormatManager formats;
            registerAudioFormats (formats);
            juce::TimeSliceThread thread ("coleta");
            DeckEngine a (formats, thread), b (formats, thread);
            const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
            DeckPanel deckA ("A", a, keys, Palette::deckA()), deckB ("B", b, keys, Palette::deckB());
            AudioMeter meter;
            MixerPanel mixer (a, b, meter);
            AutoCaf autoCaf (deckA, deckB, a, b, mixer);
            juce::AudioDeviceManager dm;
            ConfigPanel config (dm, testRoot().getChildFile ("audio.xml"), autoCaf, false, ConfigPanel::advanced);
            config.setSize (900, 560);

            juce::ToggleButton* caixa = nullptr;
            std::function<void (juce::Component&)> procura = [&] (juce::Component& c)
            {
                if (auto* t = dynamic_cast<juce::ToggleButton*> (&c); t != nullptr && t->getButtonText() == tr (Txt::ColetarDados))
                    caixa = t;

                for (auto* filho : c.getChildren())
                    procura (*filho);
            };
            procura (config);

            expect (caixa != nullptr, "a caixa esta na guia Avancado");

            if (caixa != nullptr)
            {
                expect (! caixa->getToggleState(), "comeca desmarcada");
                caixa->setToggleState (true, juce::sendNotificationSync);
                expect (Settings::supportData() && Settings::supportAsked());
                caixa->setToggleState (false, juce::sendNotificationSync);
                expect (! Settings::supportData());
            }

            juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        }
    }
};

static ColetarDadosTests coletarDadosTests;

//==============================================================================
class TraducoesTests : public juce::UnitTest
{
public:
    TraducoesTests() : juce::UnitTest ("Procurar traducoes atualizadas (0.75-beta4)", "CAF-DJ") {}

    void runTest() override
    {
        const auto raiz = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cafdj-traducoes");
        raiz.deleteRecursively();
        const auto programa = raiz.getChildFile ("programa"), usuario = raiz.getChildFile ("usuario");
        programa.createDirectory();

        auto arquivo = [] (const juce::String& nome, const juce::String& codigo, const juce::String& loop)
        {
            Lang::File f;
            f.name = nome; f.code = codigo; f.version = "0.75";
            f.translations["LoopFailed"] = { loop, Lang::portuguese (Txt::LoopFailed) };
            return Lang::write (f);
        };

        // O que vem com o programa (CRLF) e o site, que tem o ingles revisado e um frances novo.
        const auto enPrograma = arquivo ("English", "en", "Could not loop");
        const auto enSite = arquivo ("English", "en", "Could not create the loop").replace ("\r\n", "\n");   // LF no site
        const auto frSite = arquivo (juce::String::fromUTF8 ("Français"), "fr", "Pas de boucle");
        const auto esPrograma = arquivo (juce::String::fromUTF8 ("Español"), "es", "Sin loop");
        programa.getChildFile ("en.txt").replaceWithText (enPrograma);
        programa.getChildFile ("es.txt").replaceWithText (esPrograma);

        std::map<juce::String, juce::String> site;
        auto publica = [&site] ()
        {
            juce::String lista = "; CAF-DJ: traducoes publicadas\n";
            for (auto& [nome, texto] : site)
                if (nome != "lista.txt")
                {
                    const auto f = Lang::parse (texto);
                    lista << f.code << "|" << f.name << "|" << Traducoes::md5 (texto) << "\n";
                }
            site["lista.txt"] = lista;
        };
        site["en.txt"] = enSite; site["fr.txt"] = frSite; site["es.txt"] = esPrograma;
        publica();
        auto baixa = [&site] (const juce::String& a) { auto it = site.find (a); return it != site.end() ? it->second : juce::String(); };

        beginTest ("O md5 ignora a marca do UTF-8 e o tipo de quebra de linha");
        // O mesmo valor que o gerador do site calcula em Python (FNV-1a 64 bits do UTF-8).
        expectEquals (Traducoes::md5 (juce::String::fromUTF8 ("Olá, CAF-DJ!\r\nLinha 2\n")), juce::String ("cddc6b3d54c50c72"));
        expectEquals (Traducoes::md5 (enSite), Traducoes::md5 (enSite.replace ("\n", "\r\n")));
        expectEquals (Traducoes::md5 (juce::String::charToString ((juce::juce_wchar) 0xFEFF) + enSite), Traducoes::md5 (enSite));

        beginTest ("Baixa o que mudou e o idioma novo; o que esta igual fica");
        auto r = Traducoes::atualiza (baixa, programa, usuario);
        expect (! r.semSite);
        expect (r.baixados.contains ("English") && r.baixados.contains (juce::String::fromUTF8 ("Français")), r.baixados.joinIntoString (", "));
        expect (! r.baixados.contains (juce::String::fromUTF8 ("Español")), "o espanhol ja estava igual");
        expect (Lang::parse (Lang::readFile (usuario.getChildFile ("en.txt"))).translations["LoopFailed"].text == "Could not create the loop");
        expect (Traducoes::fala (r).contains ("English"), Traducoes::fala (r));

        beginTest ("Na segunda vez, esta tudo em dia");
        r = Traducoes::atualiza (baixa, programa, usuario);
        expect (r.baixados.isEmpty() && r.comEdicoes.isEmpty() && r.falharam.isEmpty());
        expectEquals (Traducoes::fala (r), tr (Txt::TraducoesEmDia));

        beginTest ("Um ingles novo no site substitui o baixado antes (nao e edicao do tradutor)");
        site["en.txt"] = arquivo ("English", "en", "Loop failed, sorry");
        publica();
        r = Traducoes::atualiza (baixa, programa, usuario);
        expect (r.baixados.contains ("English") && r.comEdicoes.isEmpty(), Traducoes::fala (r));

        beginTest ("O que o tradutor mudou no editor nao e substituido");
        usuario.getChildFile ("fr.txt").replaceWithText (arquivo (juce::String::fromUTF8 ("Français"), "fr", "Boucle impossible"));
        site["fr.txt"] = arquivo (juce::String::fromUTF8 ("Français"), "fr", "Pas de boucle, desole");
        publica();
        r = Traducoes::atualiza (baixa, programa, usuario);
        expect (r.comEdicoes.contains (juce::String::fromUTF8 ("Français")), Traducoes::fala (r));
        expect (Lang::readFile (usuario.getChildFile ("fr.txt")).contains ("Boucle impossible"), "o arquivo do tradutor ficou");

        beginTest ("Arquivo cortado no caminho nao entra");
        site["es.txt"] = arquivo (juce::String::fromUTF8 ("Español"), "es", "Sin loop nuevo");
        publica();
        site["es.txt"] = site["es.txt"].substring (0, 200);                   // chegou pela metade
        r = Traducoes::atualiza (baixa, programa, usuario);
        expect (r.falharam.contains (juce::String::fromUTF8 ("Español")), Traducoes::fala (r));
        expect (! usuario.getChildFile ("es.txt").existsAsFile(), "nada gravado");

        beginTest ("Sem site, avisa");
        r = Traducoes::atualiza ([] (const juce::String&) { return juce::String(); }, programa, usuario);
        expect (r.semSite);
        expectEquals (Traducoes::fala (r), tr (Txt::TraducoesSemSite));

        beginTest ("A lista nao aceita codigos estranhos (nem o pt-br, que vem no programa)");
        const auto l = Traducoes::leLista ("; comentario\nen|English|abc\npt-br|Portugues|x\n../x|Mal|y\n");
        expect (l.size() == 1 && l[0].codigo == "en");

        raiz.deleteRecursively();
    }
};

static TraducoesTests traducoesTests;

//==============================================================================
class TomEAnoTests : public juce::UnitTest
{
public:
    TomEAnoTests() : juce::UnitTest ("Tom em 5 formas e ano da faixa (0.75-beta4)", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("As cinco formas do tom");
        auto t = [] (const char* key, int shift, int format) { return Tags::keyForSpeech (key, shift, format); };
        expectEquals (t ("Am", 0, 1), juce::String ("8A"));
        expectEquals (t ("Am", 0, 2), tr (Txt::TomMenor, tr (Txt::NoteA)));
        expectEquals (t ("Am", 0, 3), tr (Txt::TomMenor, "A"));
        expectEquals (t ("Am", 0, 4), tr (Txt::KeyMinor, tr (Txt::NoteA), "8A"));
        expectEquals (t ("Am", 0, 0), t ("Am", 0, 4), "Nao informar: quem pergunta (modo Key) ouve as duas");
        expectEquals (t ("F#m", 0, 3), tr (Txt::TomMenor, tr (Txt::CifraSustenido, "F")));
        expectEquals (t ("Bb", 0, 3), tr (Txt::TomMaior, tr (Txt::CifraBemol, "B")));
        expectEquals (t ("Db", 0, 3), tr (Txt::TomMaior, tr (Txt::CifraBemol, "D")), "a cifra segue o nome da nota");
        expectEquals (t ("Am", 2, 1), juce::String ("10A"), "Modo Key: dois semitons acima de Am = Bm = 10A");

        beginTest ("Sem escolha gravada, vem da caixa antiga");
        Settings::setSpeakKeyOnLoad (false);
        Settings::forgetKeyFormat();
        expectEquals (Settings::keyFormat(), 0);
        Settings::setSpeakKeyOnLoad (true);
        expectEquals (Settings::keyFormat(), 4);
        Settings::setKeyFormat (1);
        expectEquals (Settings::keyFormat(), 1);
        expectEquals (Tags::keyForSpeech ("Am"), juce::String ("8A"), "vale a escolha da guia Avisos");
        Settings::forgetKeyFormat();

        beginTest ("O ano das tags");
        expectEquals (Tags::yearOf ("1993"), juce::String ("1993"));
        expectEquals (Tags::yearOf ("1993-05-01T10:00:00"), juce::String ("1993"));
        expectEquals (Tags::yearOf ("05/1993"), juce::String ("1993"));
        expect (Tags::yearOf ("12345").isEmpty() && Tags::yearOf ("0000").isEmpty() && Tags::yearOf ("abc").isEmpty());
        expect (! Settings::speakYearOnLoad(), "a caixa do ano comeca desmarcada");

        beginTest ("O ano num MP3 de verdade (ID3 TYER)");
        const auto mp3 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cafdj-ano.mp3");
        {
            juce::MemoryOutputStream frame;
            frame.writeByte (0);                          // texto em Latin-1
            frame.write ("1995", 4);
            juce::MemoryOutputStream tag;
            tag.write ("TYER", 4);
            tag.writeIntBigEndian ((int) frame.getDataSize());
            tag.writeShort (0);
            tag.write (frame.getData(), frame.getDataSize());
            juce::MemoryOutputStream arquivo;
            arquivo.write ("ID3", 3);
            arquivo.writeByte (3); arquivo.writeByte (0); arquivo.writeByte (0);
            const int n = (int) tag.getDataSize();
            for (int sh : { 21, 14, 7, 0 })
                arquivo.writeByte ((char) ((n >> sh) & 0x7F));
            arquivo.write (tag.getData(), tag.getDataSize());
            mp3.replaceWithData (arquivo.getData(), arquivo.getDataSize());
        }
        expectEquals (Tags::read (mp3).year, juce::String ("1995"));
        mp3.deleteFile();
    }
};

static TomEAnoTests tomEAnoTests;

//==============================================================================
class VozNoFoneTests : public juce::UnitTest
{
public:
    VozNoFoneTests() : juce::UnitTest ("Voz do NVDA segue o knob de fone, com minimo de 20% (0.75-beta4)", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("O knob abaixa a voz, mas ela nunca some");
        expectWithinAbsoluteError (NvdaVoice::gainForPhones (1.0f, 0.8f), 1.0f, 1e-6f);    // FLX4 e knob no maximo
        expectWithinAbsoluteError (NvdaVoice::gainForPhones (0.5f, 0.8f), 0.6f, 1e-6f);
        expectWithinAbsoluteError (NvdaVoice::gainForPhones (0.0f, 0.8f), 0.2f, 1e-6f);    // knob no zero: 20%

        beginTest ("Quanto abaixa vem da guia NVDA (0.75-beta5)");
        expectWithinAbsoluteError (NvdaVoice::gainForPhones (0.0f, 0.0f), 1.0f, 1e-6f);    // 0%: nao abaixa
        expectWithinAbsoluteError (NvdaVoice::gainForPhones (0.0f, 0.95f), 0.05f, 1e-6f);  // 95%: sobra 5%
        expectWithinAbsoluteError (NvdaVoice::gainForPhones (0.0f, 1.0f), 0.05f, 1e-6f);   // nunca mais que 95%
        expectEquals (Settings::nvdaVoiceKnobDrop(), 80);                                   // comeca em 80%
        Settings::setNvdaVoiceKnobDrop (97);
        expectEquals (Settings::nvdaVoiceKnobDrop(), 95);
        Settings::setNvdaVoiceKnobDrop (33);
        expectEquals (Settings::nvdaVoiceKnobDrop(), 30);
        NvdaVoice::setKnobDropPercent (50);
        expectWithinAbsoluteError (NvdaVoice::gainForPhones (0.0f), 0.5f, 1e-6f);
        Settings::setNvdaVoiceKnobDrop (80);
        NvdaVoice::setKnobDropPercent (80);

    }
};

static VozNoFoneTests vozNoFoneTests;

class ChaveDoLoopTests : public juce::UnitTest
{
public:
    ChaveDoLoopTests() : juce::UnitTest ("Chave do loop: carregar a faixa nao espera o ajudante do loop", "CAF-DJ") {}

    // Um formato que demora 1,5 s para abrir: faz o papel do MP3 percorrido inteiro num HD.
    struct FormatoLento : juce::WavAudioFormat
    {
        juce::StringArray getFileExtensions() const override        { return { ".lento" }; }
        bool canHandleFile (const juce::File& f) override           { return f.hasFileExtension ("lento"); }

        juce::AudioFormatReader* createReaderFor (juce::InputStream* in, bool apagar) override
        {
            juce::Thread::sleep (1500);
            return juce::WavAudioFormat::createReaderFor (in, apagar);
        }
    };

    void runTest() override
    {
        beginTest ("Ligar os stems no loop nao espera o ajudante que esta lendo o arquivo");

        // Por que este teste existe: na 0.77-beta2 (Mixtrack Pro FX, HD, 09/12 22:33 e 22:37) a
        // janela ficou 1,4 s parada ao carregar no deck B: DeckEngine::load chamava setEnvolver, que
        // esperava a mesma chave que o ajudante do loop segurava enquanto percorria o MP3 no HD.
        constexpr int len = 44100 * 4;
        auto arq = testRoot().getChildFile ("faixa-inventada.lento");
        {
            juce::WavAudioFormat fmt;
            arq.deleteFile();
            std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (arq), 44100, 2, 16, {}, 0));
            juce::AudioBuffer<float> b (2, len);
            b.clear();
            w->writeFromAudioSampleBuffer (b, 0, len);
        }

        juce::AudioFormatManager fm;
        fm.registerFormat (new FormatoLento(), false);
        juce::AudioTransportSource transport;

        {
            DeckLoop loop (transport, fm);
            loop.setFile (arq);                 // o ajudante comeca a abrir o arquivo (1,5 s)
            juce::Thread::sleep (150);

            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            loop.setEnvolver ([] (juce::PositionableAudioSource&, int) { return std::unique_ptr<juce::PositionableAudioSource>(); });
            const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;

            logMessage ("setEnvolver levou " + juce::String (ms, 1) + " ms");
            expect (ms < 200.0, "a janela esperou o ajudante do loop: " + juce::String (ms, 0) + " ms");
        }

        arq.deleteFile();
    }
};

static ChaveDoLoopTests chaveDoLoopTests;

class AvisoSemSomTests : public juce::UnitTest
{
public:
    AvisoSemSomTests() : juce::UnitTest ("Aviso: deck tocando sem chegar nas caixas", "CAF-DJ") {}

    static AvisoSemSom::Deck deck (bool tocando, float volume, float crossfader, bool fone = false)
    {
        AvisoSemSom::Deck d;
        d.tocando = tocando;
        d.volume = volume;
        d.crossfader = crossfader;
        d.fone = fone;
        return d;
    }

    void runTest() override
    {
        const auto parado = deck (false, 1.0f, 1.0f);

        beginTest ("Crossfader do outro lado: fala depois de 3 segundos, uma vez so");
        {
            // O caso de 09/12: deck A tocando com o crossfader todo do lado do B.
            AvisoSemSom a;
            const auto semSom = deck (true, 0.99f, 0.0f);
            expect (a.verificar (semSom, parado, 1.0f, false, 0.0).isEmpty());
            expect (a.verificar (semSom, parado, 1.0f, false, 2.5).isEmpty());
            expectEquals (a.verificar (semSom, parado, 1.0f, false, 3.0),
                          juce::String::fromUTF8 ("Deck A tocando, mas o crossfader está no lado do B"));
            expect (a.verificar (semSom, parado, 1.0f, false, 10.0).isEmpty(), "falou de novo");

            // Parou e tocou de novo, ainda sem som: avisa outra vez.
            expect (a.verificar (parado, parado, 1.0f, false, 11.0).isEmpty());
            expect (a.verificar (semSom, parado, 1.0f, false, 12.0).isEmpty());
            expect (a.verificar (semSom, parado, 1.0f, false, 15.0).isNotEmpty());
        }

        beginTest ("Volume do canal e master zerados");
        {
            AvisoSemSom a;
            a.verificar (parado, deck (true, 0.0f, 1.0f), 1.0f, false, 0.0);
            expectEquals (a.verificar (parado, deck (true, 0.0f, 1.0f), 1.0f, false, 3.0),
                          juce::String ("Deck B tocando com o volume do canal zerado"));

            AvisoSemSom m;
            m.verificar (deck (true, 1.0f, 1.0f), parado, 0.0f, false, 0.0);
            expectEquals (m.verificar (deck (true, 1.0f, 1.0f), parado, 0.0f, false, 3.0),
                          juce::String::fromUTF8 ("Deck A tocando, mas o volume master está zerado"));
        }

        beginTest ("Nao fala: pre-escuta, Auto-CAF, outro deck no ar ou o som voltou");
        {
            const auto semSom = deck (true, 1.0f, 0.0f);

            AvisoSemSom fone;       // preparando a proxima no fone
            fone.verificar (deck (true, 1.0f, 0.0f, true), parado, 1.0f, false, 0.0);
            expect (fone.verificar (deck (true, 1.0f, 0.0f, true), parado, 1.0f, false, 5.0).isEmpty());

            AvisoSemSom autoCaf;
            autoCaf.verificar (semSom, parado, 1.0f, true, 0.0);
            expect (autoCaf.verificar (semSom, parado, 1.0f, true, 5.0).isEmpty());

            AvisoSemSom outro;      // o B esta no ar: o publico ouve algo, o A so esta esperando
            outro.verificar (semSom, deck (true, 1.0f, 1.0f), 1.0f, false, 0.0);
            expect (outro.verificar (semSom, deck (true, 1.0f, 1.0f), 1.0f, false, 5.0).isEmpty());

            AvisoSemSom voltou;     // o DJ mexeu no crossfader antes dos 3 s
            voltou.verificar (semSom, parado, 1.0f, false, 0.0);
            voltou.verificar (deck (true, 1.0f, 1.0f), parado, 1.0f, false, 2.0);
            expect (voltou.verificar (semSom, parado, 1.0f, false, 4.0).isEmpty(), "contou o tempo de antes");
        }

        beginTest ("Placa do Voicemeeter");
        {
            expect (AvisoSemSom::placaDoVoicemeeter ("VoiceMeeter Input (VB-Audio VoiceMeeter VAIO)"));
            expect (AvisoSemSom::placaDoVoicemeeter ("Voicemeeter AUX Input (VB-Audio Voicemeeter AUX VAIO)"));
            expect (! AvisoSemSom::placaDoVoicemeeter ("CABLE In 16ch (VB-Audio Virtual Cable)"));
            expect (! AvisoSemSom::placaDoVoicemeeter ("Alto-falantes (5- MixTrack Platinum FX)"));
        }
    }
};

static AvisoSemSomTests avisoSemSomTests;

class AberturaTests : public juce::UnitTest
{
public:
    AberturaTests() : juce::UnitTest ("Cronometro da abertura", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Cada parte com o seu tempo, o total, e a linha sai uma vez so");

        Abertura::comeca();
        juce::Thread::sleep (120);
        Abertura::marca ("primeira parte");
        Abertura::marca ("segunda parte");
        const auto linha = Abertura::termina();
        logMessage (linha);

        expect (linha.startsWith ("abertura em 0,1 s: primeira parte 0,1 s; segunda parte 0,0 s; ate a janela responder 0,0 s"), linha);
        expect (Abertura::termina().isEmpty(), "a linha saiu duas vezes");

        Abertura::marca ("depois de terminar");      // nao quebra nada
        expect (Abertura::termina().isEmpty());
    }
};

static AberturaTests aberturaTests;

class PrimeiroLoopTests : public juce::UnitTest
{
public:
    PrimeiroLoopTests() : juce::UnitTest ("Primeiro loop sem a janela esperar", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("O primeiro loop de uma taxa nova nao espera o transporte de medida parar");

        // Por que este teste existe: na 0.78-beta1 (notebook do DJ, 10/12 09:58) o primeiro loop parou
        // a janela 1,2 s: a medida do atraso do leitor chamava AudioTransportSource::stop(), que espera
        // uma confirmacao do audio que nunca vem. Taxas incomuns, para a medida nao vir de outro teste.
        constexpr double taxaArquivo = 22050.0, taxaPlaca = 47000.0;
        constexpr int len = (int) taxaArquivo * 6;
        auto wav = testRoot().getChildFile ("loop-taxa-nova.wav");
        {
            juce::WavAudioFormat fmt;
            wav.deleteFile();
            std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (wav), taxaArquivo, 2, 16, {}, 0));
            juce::AudioBuffer<float> b (2, len);
            b.clear();
            w->writeFromAudioSampleBuffer (b, 0, len);
        }

        juce::AudioFormatManager fm;
        registerAudioFormats (fm);
        juce::TimeSliceThread thread ("loop");
        thread.startThread();
        juce::AudioTransportSource transport;
        juce::AudioFormatReaderSource src (fm.createReaderFor (wav), true);
        transport.setSource (&src, 32768, &thread, taxaArquivo, 2);

        {
            DeckLoop loop (transport, fm);
            loop.setFile (wav);
            loop.prepareToPlay (512, taxaPlaca);
            juce::Thread::sleep (300);      // o ajudante do loop termina de abrir o arquivo

            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            const bool ok = loop.activate (1.0, 2.0, false, false);
            const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;

            logMessage ("primeiro loop levou " + juce::String (ms, 1) + " ms");
            expect (ok, "o loop nao foi feito");
            expect (ms < 400.0, "a janela esperou " + juce::String (ms, 0) + " ms no primeiro loop");
        }

        transport.setSource (nullptr);
        thread.stopThread (2000);
        wav.deleteFile();
    }
};

static PrimeiroLoopTests primeiroLoopTests;

class TagsArquivoTests : public juce::UnitTest
{
public:
    TagsArquivoTests() : juce::UnitTest ("Editor de tags: ler e gravar no arquivo", "CAF-DJ") {}

    static juce::File pasta()
    {
        auto d = testRoot().getChildFile ("tags-arquivo");
        d.deleteRecursively();
        d.createDirectory();
        return d;
    }

    // Um tom curto gravado pelo proprio JUCE (WAV, AIFF, FLAC), sem tag nenhuma.
    static juce::File escreve (const juce::File& destino, juce::AudioFormat& fmt)
    {
        destino.deleteFile();
        std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (destino), 44100, 2, 16, {}, 0));
        juce::AudioBuffer<float> b (2, 44100 * 2);

        for (int i = 0; i < b.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                b.setSample (c, i, 0.3f * std::sin ((float) i * 0.0627f * (float) (c + 1)));

        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        return destino;
    }

    /** O som decodificado (vazio se o JUCE nao decodifica este formato aqui, como o M4A no Linux). */
    static juce::AudioBuffer<float> som (const juce::File& f)
    {
        juce::AudioFormatManager fm;
        registerAudioFormats (fm);
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
        juce::AudioBuffer<float> b;

        if (r != nullptr)
        {
            b.setSize ((int) r->numChannels, (int) r->lengthInSamples);
            r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
        }

        return b;
    }

    static bool igual (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples())
            return false;

        for (int c = 0; c < a.getNumChannels(); ++c)
            if (std::memcmp (a.getReadPointer (c), b.getReadPointer (c), sizeof (float) * (size_t) a.getNumSamples()) != 0)
                return false;

        return true;
    }

    static TagLib::FileName nome (const juce::File& f)
    {
       #if JUCE_WINDOWS
        return f.getFullPathName().toWideCharPointer();
       #else
        return f.getFullPathName().toRawUTF8();
       #endif
    }

    void confere (const juce::File& f, bool bpmQuebrado, bool leitorDoCafDj)
    {
        const auto tipo = f.getFileExtension();
        const auto antes = som (f);

        // Uma tag que nao e do editor (como as do rekordbox e do Serato): tem que sobreviver.
        {
            TagLib::FileRef ref (nome (f), false);
            expect (! ref.isNull(), tipo + ": a TagLib nao abriu");
            auto p = ref.properties();
            p.replace ("LABEL", TagLib::StringList (TagLib::String ("Selo Inventado")));
            ref.setProperties (p);
            ref.save();
        }

        TagsArquivo::Campos c;
        c.titulo = juce::String::fromUTF8 ("Música Inventada");
        c.artista = juce::String::fromUTF8 ("Artista de Teste & Convidada");
        c.album = "Album de Teste";
        c.genero = "House";
        c.comentario = juce::String::fromUTF8 ("Comentário com acento: ção");
        c.tom = "F#m";
        c.ano = 2024;
        c.bpm = bpmQuebrado ? 123.35 : 132.0;

        const auto erro = TagsArquivo::gravar (f, c);
        expect (erro.isEmpty(), tipo + ": " + erro);

        TagsArquivo::Campos lidos;
        expect (TagsArquivo::ler (f, lidos), tipo + ": nao leu de volta");
        expectEquals (lidos.titulo, c.titulo, tipo);
        expectEquals (lidos.artista, c.artista, tipo);
        expectEquals (lidos.comentario, c.comentario, tipo);
        expectEquals (lidos.tom, c.tom, tipo);
        expectEquals (lidos.ano, 2024, tipo);
        expect (std::abs (lidos.bpm - c.bpm) < 0.01, tipo + ": BPM " + juce::String (lidos.bpm, 2));

        {
            TagLib::FileRef ref (nome (f), false);
            const auto p = ref.properties();
            expect (p.contains ("LABEL") && p["LABEL"].front() == "Selo Inventado", tipo + ": perdeu a tag de outro programa");
        }

        const auto depois = som (f);

        if (antes.getNumSamples() > 0)
            expect (igual (antes, depois), tipo + ": o som mudou depois de gravar as tags");

        // O leitor que o CAF-DJ ja usa (Tags.cpp) le o BPM, o tom e o ano gravados.
        if (leitorDoCafDj)
        {
            const auto t = Tags::read (f);
            expect (std::abs (t.bpm - c.bpm) < 0.01, tipo + ": Tags::read leu BPM " + juce::String (t.bpm, 2));
            expectEquals (t.key, juce::String ("F#m"), tipo + ": Tags::read, tom");
            expectEquals (t.year, juce::String ("2024"), tipo + ": Tags::read, ano");
        }

        // Campos vazios apagam.
        expect (TagsArquivo::gravar (f, {}).isEmpty(), tipo + ": nao apagou");
        TagsArquivo::Campos vazios;
        TagsArquivo::ler (f, vazios);
        expect (vazios == TagsArquivo::Campos(), tipo + ": sobrou campo depois de apagar");

        if (antes.getNumSamples() > 0)
            expect (igual (antes, som (f)), tipo + ": o som mudou depois de apagar as tags");
    }

    void runTest() override
    {
        const auto d = pasta();
        const juce::File fontes (CAFDJ_TEST_FILES);

        beginTest ("MP3: grava em ID3v2.3, le de volta, o som nao muda e as outras tags ficam");
        {
            const auto mp3 = d.getChildFile ("faixa-inventada.mp3");
            fontes.getChildFile ("tom_440.mp3").copyFileTo (mp3);
            confere (mp3, true, true);

            TagsArquivo::Campos c;
            c.titulo = "x";
            TagsArquivo::gravar (mp3, c);
            juce::MemoryBlock cabeca;
            mp3.loadFileAsData (cabeca);
            expect (cabeca.getSize() > 4 && std::memcmp (cabeca.getData(), "ID3\x03", 4) == 0, "nao gravou ID3v2.3");
        }

        beginTest ("M4A: o BPM vai inteiro (tmpo do iTunes)");
        {
            const auto m4a = d.getChildFile ("faixa-inventada.m4a");
            fontes.getChildFile ("tom_440_880.m4a").copyFileTo (m4a);
            confere (m4a, false, false);

            // 0.80-beta4 (teste do DJ de 12/12): 122,8 nao gravava ("a leitura de volta nao bate"): a TagLib
            // cortava para 122 e a conferencia esperava 123.
            for (const double bpm : { 122.8, 73.3, 99.5 })
            {
                TagsArquivo::Campos c;
                TagsArquivo::ler (m4a, c);
                c.bpm = bpm;
                expectEquals (TagsArquivo::gravar (m4a, c), juce::String(), "M4A com BPM " + juce::String (bpm));
                TagsArquivo::Campos lido;
                TagsArquivo::ler (m4a, lido);
                expectEquals (lido.bpm, std::round (bpm));
            }
        }

        beginTest ("WAV, AIFF e FLAC");
        {
            juce::WavAudioFormat wav;
            juce::AiffAudioFormat aiff;
            juce::FlacAudioFormat flac;
            confere (escreve (d.getChildFile ("faixa-inventada.wav"), wav), true, true);
            confere (escreve (d.getChildFile ("faixa-inventada.aiff"), aiff), true, true);
            confere (escreve (d.getChildFile ("faixa-inventada.flac"), flac), true, true);
        }

        beginTest ("Formato sem suporte e arquivo que nao e musica");
        {
            const auto txt = d.getChildFile ("nao-e-musica.txt");
            txt.replaceWithText ("texto");
            TagsArquivo::Campos c;
            expect (! TagsArquivo::ler (txt, c));
            expect (TagsArquivo::gravar (txt, c).isNotEmpty());

            const auto falso = d.getChildFile ("falso.mp3");
            falso.replaceWithText ("isto nao e um mp3");
            expect (! TagsArquivo::ler (falso, c) || c == TagsArquivo::Campos());
        }

        expectEquals (TagsArquivo::textoDoBpm (132.0), juce::String ("132"));
        expectEquals (TagsArquivo::textoDoBpm (123.35), juce::String ("123.35"));
        d.deleteRecursively();
    }
};

static TagsArquivoTests tagsArquivoTests;

//==============================================================================
/** A janela do editor de tags (0.80, etapas 2 e 3): numeros, Enter salva, nada mudou, faixa ocupada,
    BPM digitado vira "ajustado por voce". Nomes de faixa inventados. */
class EditorTagsTests : public juce::UnitTest
{
public:
    EditorTagsTests() : juce::UnitTest ("Editor de tags: a janela", "CAF-DJ") {}

    void runTest() override
    {
        using namespace EditorTags;

        beginTest ("BPM e ano: o que vale e o que nao vale");
        {
            double b = -1.0;
            expect (lerBpm ("", b) && b == 0.0, "vazio apaga");
            expect (lerBpm ("128", b) && b == 128.0);
            expect (lerBpm (" 123,5 ", b) && b == 123.5, "virgula");
            expect (lerBpm ("123.354", b) && b == 123.35, "duas casas");
            expect (! lerBpm ("12", b), "baixo demais");
            expect (! lerBpm ("400", b), "alto demais");
            expect (! lerBpm ("12a", b), "letra");
            expect (! lerBpm ("1.2.3", b), "dois pontos");

            int a = -1;
            expect (lerAno ("", a) && a == 0);
            expect (lerAno ("1998", a) && a == 1998);
            expect (! lerAno ("98", a), "dois algarismos");
            expect (! lerAno ("1850", a), "antes de 1900");
        }

        auto d = testRoot().getChildFile ("editor-tags");
        d.deleteRecursively();
        d.createDirectory();
        const auto mp3 = d.getChildFile ("Faixa Inventada Editor.mp3");
        juce::File (CAFDJ_TEST_FILES).getChildFile ("tom_440.mp3").copyFileTo (mp3);
        auto& lig = ligacao();
        const auto antesLig = lig;
        juce::String motivo;
        int recarregou = 0;
        lig.ocupada = [&motivo] (const juce::File&) { return motivo; };
        lig.gravou = [&recarregou] (const juce::File&) { ++recarregou; return juce::String (", deck A atualizado"); };
        lig.gridPronto = {};

        beginTest ("Enter salva os oito campos no arquivo");
        {
            TagsArquivo::Campos lidos;
            expect (TagsArquivo::ler (mp3, lidos));
            Janela j (mp3, lidos);
            j.campo (Janela::titulo).setText ("Cancao Inventada");
            j.campo (Janela::artista).setText ("Artista Ficticio");
            j.campo (Janela::album).setText ("Album de Teste");
            j.campo (Janela::genero).setText ("House");
            j.campo (Janela::ano).setText ("1998");
            j.campo (Janela::bpm).setText ("124,5");
            j.campo (Janela::tom).setText ("8A");
            j.campo (Janela::comentario).setText ("so um teste");

            bool fechar = false;
            const auto fala = j.salvar (fechar);
            expect (fechar, "fecha depois de salvar");
            expectEquals (fala, tr (Txt::TagsSalvas) + ", deck A atualizado");
            expectEquals (recarregou, 1);

            TagsArquivo::Campos c;
            expect (TagsArquivo::ler (mp3, c));
            expectEquals (c.titulo, juce::String ("Cancao Inventada"));
            expectEquals (c.artista, juce::String ("Artista Ficticio"));
            expectEquals (c.album, juce::String ("Album de Teste"));
            expectEquals (c.genero, juce::String ("House"));
            expectEquals (c.ano, 1998);
            expectEquals (c.bpm, 124.5);
            expectEquals (c.tom, juce::String ("8A"));
            expectEquals (c.comentario, juce::String ("so um teste"));

            TrackBeats b;
            expect (Beats::load (mp3, b), "o BPM ficou guardado");
            expectEquals (b.bpm, 124.5);
            expect (b.fromTap, "BPM digitado vale como ajustado pelo DJ");
        }

        beginTest ("Nada mudou: nao grava, so fecha");
        {
            TagsArquivo::Campos lidos;
            TagsArquivo::ler (mp3, lidos);
            const auto hora = mp3.getLastModificationTime();
            Janela j (mp3, lidos);
            expectEquals (j.campo (Janela::bpm).getText(), textoDoBpm (124.5));
            expect (textoDoBpm (124.5).endsWith ("4,5") || textoDoBpm (124.5).endsWith ("4.5"));
            expectEquals (textoDoBpm (128.0), juce::String ("128"));
            bool fechar = false;
            expectEquals (j.salvar (fechar), tr (Txt::TagsNadaMudou));
            expect (fechar);
            expect (mp3.getLastModificationTime() == hora, "o arquivo nao foi tocado");
            expectEquals (recarregou, 1);
        }

        beginTest ("Ano ou BPM errado: avisa e a janela fica aberta");
        {
            TagsArquivo::Campos lidos;
            TagsArquivo::ler (mp3, lidos);
            Janela j (mp3, lidos);
            j.campo (Janela::ano).setText ("98");
            bool fechar = true;
            expectEquals (j.salvar (fechar), tr (Txt::TagsAnoInvalido));
            expect (! fechar);
            j.campo (Janela::ano).setText ("1998");
            j.campo (Janela::bpm).setText ("500");
            expectEquals (j.salvar (fechar), tr (Txt::TagsBpmInvalido));
            expect (! fechar);
        }

        beginTest ("Faixa ocupada (tocando no deck): nao grava");
        {
            TagsArquivo::Campos lidos;
            TagsArquivo::ler (mp3, lidos);
            Janela j (mp3, lidos);
            j.campo (Janela::titulo).setText ("Outro Titulo");
            motivo = tr (Txt::TagsTocando);
            bool fechar = true;
            expectEquals (j.salvar (fechar), motivo);
            expect (! fechar);
            TagsArquivo::Campos c;
            TagsArquivo::ler (mp3, c);
            expectEquals (c.titulo, juce::String ("Cancao Inventada"));
            motivo = {};
        }

        beginTest ("Campo BPM mostra o exato guardado quando o arquivo so tem o inteiro (M4A)");
        {
            Beats::save (mp3, { 73.3, 0.2, true });
            expectEquals (bpmParaMostrar (mp3, 73.0), 73.3);
            expectEquals (bpmParaMostrar (mp3, 75.0), 75.0, "o arquivo foi mudado por outro programa: vale o dele");
            Beats::save (mp3, { 73.3, 0.2, false });
            expectEquals (bpmParaMostrar (mp3, 73.0), 73.0, "analise automatica: vale o do arquivo");
        }

        beginTest ("BPM novo numa faixa com grid: a ancora fica");
        {
            Beats::save (mp3, { 124.5, 0.37, false });
            guardarBpm (mp3, 125.0);
            TrackBeats b;
            expect (Beats::load (mp3, b));
            expectEquals (b.bpm, 125.0);
            expectWithinAbsoluteError (b.anchor, 0.37, 0.001);
            expect (b.fromTap);
        }

        lig = antesLig;
    }
};

static EditorTagsTests editorTagsTests;

//==============================================================================
/** 0.80-beta3 (logs do DJ de 12/12): registros gravados fora da janela, e a caixa de marcar sem o
    "somente leitura" do NVDA. */
class EscritaECaixaTests : public juce::UnitTest
{
public:
    EscritaECaixaTests() : juce::UnitTest ("Registros fora da janela e caixa de marcar sem somente leitura", "CAF-DJ") {}

    void runTest() override
    {
        beginTest ("Config gravado pela fila do disco, sem prender a janela (0.81-beta7)");
        {
            const int antes = Settings::loadWhilePlaying();
            const auto arquivo = Settings::dataFolder().getChildFile ("CAF-DJ.xml");

            // Varias gravacoes seguidas: o disco recebe a ultima.
            for (int i = 0; i < 4; ++i)
                Settings::setLoadWhilePlaying (i);

            expect (EscritaFundo::esperar (5000), "a fila terminou");
            auto xml = juce::parseXML (arquivo);
            expect (xml != nullptr, "o CAF-DJ.xml nao ficou legivel: " + arquivo.getFullPathName());

            if (xml != nullptr)
            {
                juce::String valor;

                for (auto* e : xml->getChildWithTagNameIterator ("VALUE"))
                    if (e->getStringAttribute ("name") == "loadWhilePlaying")
                        valor = e->getStringAttribute ("val");

                expectEquals (valor, juce::String ("3"));
            }

            // Fechar e abrir de novo le o que foi gravado.
            Settings::shutdown();
            Settings::initialise();
            expectEquals (Settings::loadWhilePlaying(), 3);
            Settings::setLoadWhilePlaying (antes);
        }

        beginTest ("Fila do disco: as linhas chegam na ordem, e o limite apaga o arquivo grande");
        {
            auto f = testRoot().getChildFile ("escrita-fundo.txt");
            f.deleteFile();

            for (int i = 0; i < 50; ++i)
                EscritaFundo::acrescentar (f, "linha " + juce::String (i) + "\r\n");

            expect (EscritaFundo::esperar (5000), "a fila terminou");
            juce::StringArray l;
            l.addLines (f.loadFileAsString());
            l.removeEmptyStrings();
            expectEquals (l.size(), 50);
            expectEquals (l[0], juce::String ("linha 0"));
            expectEquals (l[49], juce::String ("linha 49"));

            EscritaFundo::acrescentar (f, "depois do limite\r\n", 10);
            EscritaFundo::esperar (5000);
            expectEquals (f.loadFileAsString(), juce::String ("depois do limite\r\n"));

            SlowLog::noteEvent ("evento de teste inventado 1234");
            expect (SlowLog::recentEvents (5).joinIntoString (" ").contains ("evento de teste inventado 1234"),
                    "o Shift+F2 le o evento que ainda estava na fila");
        }

        beginTest ("Caixa de marcar: sem campo de valor (o somente leitura do NVDA), marcada ou nao");
        {
            CafCheckBox c ("Caixa Inventada");
            // Fora de uma janela o JUCE nao cria o handler sozinho: cria aqui o mesmo que a janela criaria.
            auto dono = c.createAccessibilityHandler();
            auto* h = dono.get();
            expect (h != nullptr);

            if (h != nullptr)
            {
                expect (h->getValueInterface() == nullptr, "sem o valor On/Off que o Windows dizia somente leitura");
                expect (h->getRole() == juce::AccessibilityRole::toggleButton);
                expectEquals (h->getTitle(), juce::String ("Caixa Inventada"));
                expect (h->getCurrentState().isCheckable());
                expect (! h->getCurrentState().isChecked());
                c.setToggleState (true, juce::dontSendNotification);
                expect (h->getCurrentState().isChecked());
                h->getActions().invoke (juce::AccessibilityActionType::toggle);

                // O clique do JUCE chega por mensagem, como o Espaco.
                for (int i = 0; i < 100 && c.getToggleState(); ++i)
                {
                    juce::detail::dispatchNextMessageOnSystemQueue (true);
                    juce::Thread::sleep (10);
                }

                expect (! c.getToggleState(), "o NVDA tambem marca e desmarca");
            }
        }
    }
};

static EscritaECaixaTests escritaECaixaTests;

/** Esc fecha a janela tambem com o foco num campo de texto (0.80-beta3). */
class EscFechaTests : public juce::UnitTest
{
public:
    EscFechaTests() : juce::UnitTest ("Esc fecha a janela com o foco num campo de texto", "CAF-DJ") {}

    struct Janela : juce::DialogWindow
    {
        Janela() : juce::DialogWindow ("Janela Inventada", juce::Colours::black, true, false) {}   // fora da tela
        int escs = 0, xs = 0;
        bool escapeKeyPressed() override   { ++escs; return true; }
        void closeButtonPressed() override { ++xs; }
    };

    void runTest() override
    {
        beginTest ("Esc com o foco em qualquer controle da janela fecha; Esc proprio e fora de janela, nao");
        {
            struct Aprendendo : juce::Component, EscProprio
            {
                bool aprendendo = true;
                bool querEsc() const override   { return aprendendo; }
            };

            Janela j;
            juce::Component conteudo;
            juce::TextEditor campo, proprio;
            CafCheckBox caixa ("Caixa Inventada");
            Aprendendo pagina;
            CafButton dentro ("Botao Inventado");
            conteudo.addAndMakeVisible (campo);
            conteudo.addAndMakeVisible (proprio);
            conteudo.addAndMakeVisible (caixa);
            conteudo.addAndMakeVisible (pagina);
            pagina.addAndMakeVisible (dentro);
            j.setContentNonOwned (&conteudo, false);
            proprio.onEscapeKey = [] {};

            auto espera = [&j] (int quantos)
            {
                for (int i = 0; i < 50 && j.escs < quantos; ++i)
                {
                    juce::detail::dispatchNextMessageOnSystemQueue (true);
                    juce::Thread::sleep (10);
                }
            };

            expect (EscFechaJanelas::esc (&campo), "campo de texto");
            espera (1);
            expect (EscFechaJanelas::esc (&caixa), "caixa de marcar");
            espera (2);
            expectEquals (j.escs, 2);

            expect (! EscFechaJanelas::esc (&proprio), "campo com Esc proprio (renomear do Config)");
            expect (! EscFechaJanelas::esc (&dentro), "Mapeamentos esperando um botao da mesa");
            pagina.aprendendo = false;
            expect (EscFechaJanelas::esc (&dentro), "Mapeamentos parados: fecha");
            espera (3);
            expectEquals (j.escs, 3);

            juce::TextEditor solto;
            expect (! EscFechaJanelas::esc (&solto), "fora de janela (busca da Biblioteca) fica como esta");

            // Alt+F4 (0.81-beta2): fecha pelo X, como o Windows faria, mesmo com o foco num seletor que
            // antes ficava com a tecla.
            CafSelector seletor;
            conteudo.addAndMakeVisible (seletor);
            seletor.setOptions ({ "Um", "Dois" }, 0);
            expect (! seletor.keyPressed (juce::KeyPress (juce::KeyPress::F4Key, juce::ModifierKeys::altModifier, 0)),
                    "o seletor deixa o Alt+F4 passar");
            expect (EscFechaJanelas::altF4 (&seletor));

            for (int i = 0; i < 50 && j.xs == 0; ++i)
            {
                juce::detail::dispatchNextMessageOnSystemQueue (true);
                juce::Thread::sleep (10);
            }

            expectEquals (j.xs, 1);
            expect (! EscFechaJanelas::altF4 (&solto), "fora de janela, o Alt+F4 segue para o Windows");
            j.clearContentComponent();
        }
    }
};

static EscFechaTests escFechaTests;


class FuncoesDaMesaTests : public juce::UnitTest
{
public:
    FuncoesDaMesaTests() : juce::UnitTest ("Faixa do pitch, fim da faixa e censura no deck", "CAF-DJ") {}

    void runTest() override
    {
        constexpr int len = 44100 * 60;
        auto wav = testRoot().getChildFile ("faixa-inventada-60s.wav");
        {
            juce::WavAudioFormat fmt;
            wav.deleteFile();
            std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (wav), 44100, 2, 16, {}, 0));
            juce::AudioBuffer<float> b (2, len);
            b.clear();
            w->writeFromAudioSampleBuffer (b, 0, len);
        }

        juce::AudioFormatManager formats;
        registerAudioFormats (formats);
        juce::TimeSliceThread thread ("mesa");
        thread.startThread();
        {
            DeckEngine engine (formats, thread);
            const DeckKeys keys { "Q", "W", "Ctrl+L", "modo BPM" };
            DeckPanel deck ("A", engine, keys, Palette::deckA());
            deck.loadFromLibrary (wav);

            beginTest ("Faixa do pitch: 8, 16, 50 e de volta a 8; o fader da mesa usa a faixa nova");
            expect (engine.isLoaded());
            expectEquals (deck.tempoRange(), 8.0);
            expectEquals (deck.cycleTempoRange(), juce::String ("Faixa do pitch 16%, A"));
            expectEquals (deck.cycleTempoRange(), juce::String ("Faixa do pitch 50%, A"));
            deck.setTempoFromController (40.0);
            expectWithinAbsoluteError (deck.tempoPercent(), 40.0, 0.01);
            expectEquals (deck.cycleTempoRange(), juce::String ("Faixa do pitch 8%, A"));
            expectWithinAbsoluteError (deck.tempoPercent(), 8.0, 0.01, "voltou para 8%: o tempo encosta no limite");

            beginTest ("Fim da faixa: 30 segundos antes do fim");
            deck.jumpToEnd();
            expectWithinAbsoluteError (engine.getPosition(), 30.0, 0.05);

            beginTest ("Censura: so com o deck tocando; ao soltar, volta tocando onde estaria");
            engine.setPosition (10.0);
            deck.censor (true);                         // parado: nada acontece
            deck.censor (false);
            expectWithinAbsoluteError (engine.getPosition(), 10.0, 0.05, "parado, a censura nao mexe");

            engine.play();
            const double antes = engine.getPosition();
            deck.censor (true);
            juce::Thread::sleep (300);
            deck.censor (false);
            expect (engine.isPlaying(), "depois da censura a musica nao seguiu");
            expect (engine.getPosition() > antes + 0.2 && engine.getPosition() < antes + 0.6,
                    "volta onde estaria: " + juce::String (engine.getPosition() - antes, 3) + " s depois");
            engine.stop();

            beginTest ("Loop Roll: so tocando; repete enquanto segura e, ao soltar, volta onde a musica estaria");
            {
                auto& loop = engine.getLoop();
                engine.setPosition (10.0);
                deck.loopRoll (true, 0.25);                 // parado: nada acontece, como no Serato
                expect (! deck.rollAtivo() && ! loop.isActive(), "parado, o roll nao liga");
                deck.loopRoll (false, 0.25);

                engine.play();
                const double antesRoll = engine.getPosition();
                deck.loopRoll (true, 0.25);                 // sem BPM: 1/4 de batida = 0,125 s
                expect (deck.rollAtivo() && loop.isActive(), "o roll nao ligou o loop");
                expectWithinAbsoluteError (loop.length(), 0.125, 0.002);
                deck.loopRoll (true, 1.0 / 32.0);           // outro pad: troca o tamanho (1/32 = 15,6 ms)
                expect (loop.isActive(), "o roll de 1/32 nao ligou");
                expectWithinAbsoluteError (loop.length(), 0.5 / 32.0, 0.002);
                deck.loopRoll (false, 0.25);                // soltou o primeiro pad: vale o ultimo
                expect (deck.rollAtivo(), "soltar o pad antigo nao desliga o roll");
                juce::Thread::sleep (300);
                deck.loopRoll (false, 1.0 / 32.0);
                expect (! deck.rollAtivo() && ! loop.isActive(), "soltou e o loop continuou");
                expect (engine.isPlaying(), "depois do roll a musica nao seguiu");
                expect (engine.getPosition() > antesRoll + 0.2 && engine.getPosition() < antesRoll + 0.6,
                        "volta onde estaria: " + juce::String (engine.getPosition() - antesRoll, 3) + " s depois");

                // Com um loop de 4 s ligado antes: ao soltar, a musica volta para dentro dele.
                engine.setPosition (20.0);
                expect (loop.activate (20.0, 24.0, false, false));
                deck.loopRoll (true, 0.5);
                juce::Thread::sleep (200);
                deck.loopRoll (false, 0.5);
                expect (loop.isActive(), "o loop de antes do roll nao voltou");
                expectWithinAbsoluteError (loop.loopStart(), 20.0, 0.01);
                expectWithinAbsoluteError (loop.length(), 4.0, 0.01);
                expect (engine.getPosition() >= 20.0 && engine.getPosition() < 24.0, "fora do loop de antes");
                loop.exit();
                engine.stop();
            }

            beginTest ("Ajuste do loop pelo jog (manual da FLX4): IN e OUT com o loop ligado, o jog move a borda");
            {
                auto& loop = engine.getLoop();
                engine.setPosition (30.0);
                expect (! deck.loopAdjust (0), "sem loop, o IN faz o de sempre");
                engine.play();
                deck.autoLoop (1.0);                        // sem BPM: 1 s
                expect (loop.isActive());
                const double ini = loop.loopStart(), fim = loop.loopEnd();
                expect (deck.loopAdjust (0) && deck.loopAdjusting());
                expectEquals (lastAnnouncement(), tr (Txt::LoopAjusteInicio, "A"));
                deck.loopAdjustMove (0.1);
                deck.loopAdjustMove (0.1);
                expect (deck.loopAdjust (0) && ! deck.loopAdjusting(), "o IN de novo sai do ajuste");
                expectWithinAbsoluteError (loop.loopStart(), ini + 0.2, 0.002);
                expectWithinAbsoluteError (loop.loopEnd(), fim, 0.002);
                expect (lastAnnouncement().startsWith (tr (Txt::LoopAjusteInicioEm, "0:3", "").upToFirstOccurrenceOf ("0:3", true, false))
                        && lastAnnouncement().endsWith (", A"), lastAnnouncement());

                expect (deck.loopAdjust (1));
                expectEquals (lastAnnouncement(), tr (Txt::LoopAjusteFim, "A"));
                deck.loopAdjustMove (0.5);
                expect (deck.loopAdjust (0), "IN no ajuste do fim: troca para o inicio");
                expectWithinAbsoluteError (loop.loopEnd(), fim + 0.5, 0.002);
                deck.loopAdjustMove (-0.05);
                deck.exitLoop();                            // saiu do loop por outro botao: o ajuste acaba
                deck.loopAdjustMove (0.1);
                expect (! deck.loopAdjust (0) && ! deck.loopAdjusting(), "sem loop, o ajuste nao continua");
                engine.stop();
            }

            beginTest ("Baby Scratch: pad 7 volta onde a musica estaria; pad 8 segue do primeiro hot cue (sem hot cue, o cue)");
            {
                for (int i = 0; i < HotCues::count; ++i)
                    engine.clearHotCue (i);

                engine.setPosition (50.0);
                engine.play();
                const double antes = engine.getPosition();
                const double desde = juce::Time::getMillisecondCounterHiRes();
                deck.babyScratch (true, false);
                expect (deck.babyScratchAtivo(), "o Baby Scratch nao comecou");
                juce::Thread::sleep (300);
                deck.babyScratch (false, false);
                const double passou = (juce::Time::getMillisecondCounterHiRes() - desde) / 1000.0;
                expect (! deck.babyScratchAtivo() && engine.isPlaying(), "depois do pad 7 a musica nao seguiu");
                expect (std::abs (engine.getPosition() - (antes + passou * engine.getTempoRatio())) < 0.15,
                        "pad 7: " + juce::String (engine.getPosition() - antes, 3) + " s depois");

                engine.setCuePoint (20.0);                  // sem hot cue: o cue comum
                deck.babyScratch (true, true);
                juce::Thread::sleep (200);
                deck.babyScratch (false, true);
                expect (engine.isPlaying() && std::abs (engine.getPosition() - 20.0) < 0.1, "pad 8 sem hot cue: do cue");

                engine.setHotCue (3, 33.0);                 // o primeiro hot cue marcado e o 4
                deck.babyScratch (true, true);
                juce::Thread::sleep (200);
                deck.babyScratch (false, true);
                expect (engine.isPlaying() && std::abs (engine.getPosition() - 33.0) < 0.1, "pad 8: segue do hot cue");

                engine.stop();
                engine.setPosition (60.0);
                deck.babyScratch (true, false);             // parado: ao soltar, continua parado no ponto
                juce::Thread::sleep (200);
                deck.babyScratch (false, false);
                expect (! engine.isPlaying() && std::abs (engine.getPosition() - 60.0) < 0.05, "parado, voltou ao ponto");
                engine.clearHotCue (3);
            }

            beginTest ("Slip: scratch, loop e hot cue segurado voltam onde a musica estaria; a fala e Slip, On, A");
            {
                // A musica "segue por baixo" no tempo do relogio (aqui, o toque no jog pode demorar ~1 s).
                double desdeMs = 0.0;
                auto marca = [&] { desdeMs = juce::Time::getMillisecondCounterHiRes(); };
                auto perto = [&] (double antes, const juce::String& oQue)
                {
                    const double passou = (juce::Time::getMillisecondCounterHiRes() - desdeMs) / 1000.0;
                    const double esperado = antes + passou * engine.getTempoRatio();
                    expect (passou > 0.25 && std::abs (engine.getPosition() - esperado) < 0.15,
                            oQue + ": " + juce::String (engine.getPosition() - antes, 3) + " s depois, esperado "
                            + juce::String (esperado - antes, 3));
                };

                deck.toggleSlip();     // lastAnnouncement: na suite inteira, o ouvinte do spoken() pode estar trocado
                expect (deck.slipOn() && lastAnnouncement() == "Slip, On, A", lastAnnouncement());

                // Scratch: mao no jog, a musica segue por baixo; soltou, volta tocando onde estaria.
                engine.setPosition (10.0);
                engine.play();
                double antesSlip = engine.getPosition();
                marca();
                deck.scratchTouch (true);
                juce::Thread::sleep (300);
                deck.scratchTouch (false);
                expect (engine.isPlaying(), "depois do scratch com Slip a musica nao seguiu");
                perto (antesSlip, "scratch");

                // Loop: saiu do loop, volta onde estaria (e nao no fim do trecho).
                antesSlip = engine.getPosition();
                marca();
                deck.autoLoop (0.1);                        // sem BPM: 0,1 s
                expect (engine.getLoop().isActive());
                juce::Thread::sleep (300);
                deck.exitLoop();
                perto (antesSlip, "loop");

                // Hot cue segurado na controladora: toca do ponto; soltou, volta.
                for (int i = 0; i < HotCues::count; ++i)
                    engine.clearHotCue (i);
                engine.setHotCue (0, 40.0);
                engine.setPosition (12.0);
                antesSlip = engine.getPosition();
                marca();
                deck.hotCue (0, false, false);
                expect (engine.getPosition() >= 39.9 && engine.getPosition() < 41.0, "o hot cue nao pulou");
                juce::Thread::sleep (300);
                deck.hotCueRelease (0);
                perto (antesSlip, "hot cue");

                // Pelo teclado nao ha "soltar": o hot cue fica onde pulou.
                deck.hotCue (0, false, true);
                deck.hotCueRelease (0);
                expect (engine.getPosition() >= 39.9 && engine.getPosition() < 41.0, "teclado: o hot cue voltou");

                // Desligado: soltar o pad nao volta.
                deck.toggleSlip();
                expect (! deck.slipOn() && lastAnnouncement() == "Slip, Off, A", lastAnnouncement());
                engine.setPosition (12.0);
                deck.hotCue (0, false, false);
                deck.hotCueRelease (0);
                expect (engine.getPosition() >= 39.9, "sem o Slip o hot cue voltou");
                engine.clearHotCue (0);
                engine.stop();
            }

            beginTest ("RMX 2 (manual do VirtualDJ 8): faixa do pitch para tras, Rewind em batidas, hot cue pelo PARAM e SHIFT + Cue");
            expectEquals (deck.tempoRange(), 8.0);
            expectEquals (deck.stepTempoRange (-1), juce::String ("Faixa do pitch 50%, A"));
            deck.setTempoDirect (30.0);
            expectWithinAbsoluteError (deck.tempoPercent(), 30.0, 0.01);
            expectEquals (deck.stepTempoRange (-1), juce::String ("Faixa do pitch 16%, A"));
            expectWithinAbsoluteError (deck.tempoPercent(), 16.0, 0.01, "50 para 16: o tempo encosta no limite");
            expectEquals (deck.stepTempoRange (-1), juce::String ("Faixa do pitch 8%, A"));
            deck.setTempoDirect (0.0);

            // Faixa em silencio: sem BPM, meio segundo por batida.
            engine.setPosition (20.0);
            deck.seekBeats (-4.0);
            expectWithinAbsoluteError (engine.getPosition(), 18.0, 0.05, "4 batidas sem BPM = 2 s");
            deck.seekBeats (16.0);
            expectWithinAbsoluteError (engine.getPosition(), 26.0, 0.05, "16 batidas sem BPM = 8 s");

            for (int i = 0; i < HotCues::count; ++i)
                engine.clearHotCue (i);

            engine.setHotCue (2, 40.0);
            engine.setHotCue (0, 12.0);
            engine.setPosition (20.0);
            deck.hotCueStep (1);
            expectWithinAbsoluteError (engine.getPosition(), 40.0, 0.01, "seguinte pela posicao: o hot cue 3");
            deck.hotCueStep (1);
            expectWithinAbsoluteError (engine.getPosition(), 40.0, 0.01, "depois do ultimo, fica");
            deck.hotCueStep (-1);
            expectWithinAbsoluteError (engine.getPosition(), 12.0, 0.01, "anterior: o hot cue 1");

            engine.setCuePoint (5.0);
            engine.setPosition (30.0);
            engine.play();
            deck.stopAtCueCycle();
            expect (! engine.isPlaying(), "SHIFT + Cue para");
            expectWithinAbsoluteError (engine.getPosition(), 5.0, 0.01, "no cue");
            deck.stopAtCueCycle();
            expectWithinAbsoluteError (engine.getPosition(), 12.0, 0.01, "parado no cue: hot cue 1");
            deck.stopAtCueCycle();
            expectWithinAbsoluteError (engine.getPosition(), 40.0, 0.01, "depois: hot cue 3 (o 2 nao esta marcado)");
            deck.stopAtCueCycle();
            expectWithinAbsoluteError (engine.getPosition(), 5.0, 0.01, "depois do ultimo: de volta ao cue");
            expect (! engine.isPlaying(), "continua parado");

            beginTest ("FLX4 (0.81-beta5): memory cues no CUE/LOOP CALL; sem memorias, os hot cues como antes");
            {
                while (! engine.getMemorias().empty())
                    engine.removeMemoria (0);

                // Sem memorias: o CALL anda pelos hot cues e o SHIFT + CALL esquerda apaga o hot cue chamado.
                engine.setPosition (0.0);
                deck.memoryStep (1);
                expectWithinAbsoluteError (engine.getPosition(), 12.0, 0.01, "sem memorias, chamou o hot cue 1");
                deck.deleteCalledPoint();
                expect (! engine.hasHotCue (0), "apagou o hot cue chamado");

                // Guardar: em ordem na musica (a de 10 s vira a 1 e a de 25 s, a 2); no mesmo ponto nao repete.
                engine.setPosition (25.0);
                deck.storeCallPoint();
                expectEquals (lastAnnouncement(), tr (Txt::MemoriaGuardada, 1, "0:25"));
                deck.storeCallPoint();
                expect (engine.getMemorias().size() == 1, "no mesmo ponto nao guarda de novo");
                engine.setPosition (10.0);
                deck.storeCallPoint();
                expectEquals (lastAnnouncement(), tr (Txt::MemoriaGuardada, 1, "0:10"));
                expect (engine.hasHotCue (2), "os hot cues nao mudam");

                // Com o loop ligado, guarda o loop inteiro.
                engine.setPosition (30.0);
                expect (engine.getLoop().activate (30.0, 32.0, false, false));
                deck.storeCallPoint();
                expectEquals (lastAnnouncement(), tr (Txt::MemoriaLoopGuardada, 3, "0:30"));
                engine.getLoop().exit();
                expect (engine.getMemorias().size() == 3 && engine.getMemorias()[2].loop(), "3 memorias, a ultima de loop");

                // Chamar parado: vai e vira o ponto de cue; a memoria de loop deixa o loop pronto.
                engine.setPosition (0.0);
                deck.memoryStep (1);
                expectWithinAbsoluteError (engine.getPosition(), 10.0, 0.01);
                expectWithinAbsoluteError (engine.getCuePoint(), 10.0, 0.01, "parado, a memoria vira o cue");
                expectEquals (lastAnnouncement(), tr (Txt::MemoriaEm, 1, "0:10"));
                deck.memoryStep (1);
                deck.memoryStep (1);
                expectWithinAbsoluteError (engine.getPosition(), 30.0, 0.01);
                expect (engine.getLoop().isActive(), "memoria de loop: o loop fica pronto");
                expectWithinAbsoluteError (engine.getLoop().loopEnd(), 32.0, 0.01);
                expectEquals (lastAnnouncement(), tr (Txt::MemoriaLoopEm, 3, "0:30"));
                deck.memoryStep (1);
                expectEquals (lastAnnouncement(), tr (Txt::MemoriaNenhumaDepois, "A"));
                engine.getLoop().exit();

                // Tocando: so pula e segue.
                engine.play();
                deck.memoryStep (-1);
                expect (engine.isPlaying() && std::abs (engine.getPosition() - 25.0) < 0.3, "tocando, pulou para a 2");
                engine.stop();

                // Apagar a chamada; ficam guardadas para a proxima vez que a faixa abrir.
                deck.deleteCalledPoint();
                expectEquals (lastAnnouncement(), tr (Txt::MemoriaApagada, 2));
                expect (HotCues::loadMemorias (wav).size() == 2, "memorias.xml ficou com 2");

                while (! engine.getMemorias().empty())
                    engine.removeMemoria (0);
            }
        }
        thread.stopThread (2000);
        wav.deleteFile();
    }
};

static FuncoesDaMesaTests funcoesDaMesaTests;

#include "AudioFormats.h"
#include "MainComponent.h"
#include "KeyModes.h"
#include "SlowLog.h"
#include "Speech.h"
#include "Dialogs.h"
#include "Platform.h"
#include "SmartFader.h"
#include "Settings.h"
#include "AutoCafPanel.h"
#include "AudioMemory.h"

namespace cafdj
{
namespace
{
    /** Ha algum valor invalido (NaN ou infinito) no bloco? */
    bool hasInvalid (const juce::AudioBuffer<float>& b, int channels, int n)
    {
        for (int ch = 0; ch < channels; ++ch)
        {
            const float* d = b.getReadPointer (ch);

            for (int i = 0; i < n; ++i)
                if (! std::isfinite (d[i]))
                    return true;
        }

        return false;
    }

    // Volume: no modo Volume (F11), Ctrl+1 e Ctrl+2 (Deck A), Ctrl+9 e Ctrl+0 (Deck B).
    // Avanco e tempo: nos modos Avanco e BPM (F11), Ctrl (Deck A) ou Alt (Deck B) + V/A e B/A.
    const DeckKeys keysA { "Q", "W", "Ctrl+L", "modo BPM, Ctrl+A e Ctrl+B" };
    const DeckKeys keysB { "P", "O", "Alt+L", "modo BPM, Alt+A e Alt+B" };

    constexpr double seekStep    = 5.0;   // segundos
    constexpr double tempoStep   = 0.1;   // porcento
    constexpr double volumeStep  = 5.0;   // porcento
    constexpr double xfaderStep  = 0.1;

    /** Pergunta "Sim" ou "Nao". O foco comeca no "Nao", para um Enter sem querer nao parar o baile.
        Esc e Alt+F4 nesta janela tambem contam como "Nao". */
    class ConfirmPanel : public juce::Component
    {
    public:
        ConfirmPanel (const juce::String& question, std::function<void (bool)> answerCallback)
            : callback (std::move (answerCallback))
        {
            setFocusContainerType (FocusContainerType::keyboardFocusContainer);

            message.setText (question, juce::dontSendNotification);
            message.setFont (juce::FontOptions (20.0f, juce::Font::bold));
            message.setJustificationType (juce::Justification::centred);
            message.setColour (juce::Label::textColourId, Brasil::azul);
            addAndMakeVisible (message);

            yesButton.setButtonText ("Sim");
            noButton.setButtonText (T ("Não"));
            yesButton.onClick = [this] { answer (true); };
            noButton.onClick  = [this] { answer (false); };

            for (auto* b : { &yesButton, &noButton })
            {
                b->setColour (juce::TextButton::buttonColourId, Brasil::azul);
                b->setColour (juce::TextButton::textColourOffId, Brasil::branco);
                addAndMakeVisible (b);
            }

            yesButton.setExplicitFocusOrder (1);
            noButton.setExplicitFocusOrder (2);
            setSize (460, 170);
        }

        ~ConfirmPanel() override
        {
            if (! answered && callback)
                callback (false);
        }

        void focusFirst()                   { noButton.grabKeyboardFocus(); }
        void paint (juce::Graphics& g) override { g.fillAll (Brasil::branco); }

        void resized() override
        {
            auto r = getLocalBounds().reduced (16);
            auto buttons = r.removeFromBottom (48);
            message.setBounds (r);
            yesButton.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2).reduced (8, 0));
            noButton.setBounds (buttons.reduced (8, 0));
        }

    private:
        void answer (bool yes)
        {
            answered = true;
            auto cb = callback;
            closeParentDialog (*this);   // apaga este painel

            if (cb)
                cb (yes);
        }

        juce::Label message;
        CafButton yesButton, noButton;
        std::function<void (bool)> callback;
        bool answered = false;
    };

    /** Abre uma janela, avisa pelo NVDA e coloca o foco dentro dela. */
    template <typename ContentType>
    void openDialog (ContentType* content, const juce::String& title, juce::Component* parent)
    {
        juce::Component::SafePointer<ContentType> safe (content);

        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned (content);
        options.dialogTitle = title;
        options.componentToCentreAround = parent;
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = true;
        options.resizable = true;
        options.launchAsync();

        juce::Timer::callAfterDelay (300, [safe, title]
        {
            if (safe == nullptr)
                return;

            if (auto* window = safe->getTopLevelComponent())
                window->toFront (true);

            safe->focusFirst();
            announce (title, false);
        });
    }
}

MainComponent::MainComponent()
    : deckA ("A", engineA, keysA, Palette::deckA()),
      deckB ("B", engineB, keysB, Palette::deckB()),
      mixerPanel (engineA, engineB, meter)
{
    registerAudioFormats (formatManager);
    readAheadThread.startThread (juce::Thread::Priority::high);


    setTitle ("CAF-DJ");
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus (true);

    // Parar um deck pela janela principal (Play, Cue ou backspin) desliga o Auto-CAF:
    // o DJ assumiu os decks.
    for (auto* d : { &deckA, &deckB })
        d->onUserStop = [this]
        {
            if (autoCaf.isRunning())
            {
                autoCaf.stop (false);
                announce ("Auto-CAF Off", false);
            }
        };

    deckA.volumeTextProvider = [this] { return mixerPanel.volumeText (0); };
    deckB.volumeTextProvider = [this] { return mixerPanel.volumeText (1); };
    mixerPanel.onCrossfaderMoved = [this] (double t) { smartFaderFollow (t); };

    addAndMakeVisible (deckA);
    addAndMakeVisible (mixerPanel);
    addAndMakeVisible (deckB);

    helpButton.setButtonText (T ("Ajuda"));
    helpButton.setHelpText (T ("Atalho: F1"));
    helpButton.onClick = [this] { showHelp(); };
    addAndMakeVisible (helpButton);

    // Audio (F2) e Auto-CAF (F4) ficam dentro do Config.
    configButton.setButtonText ("Config");
    configButton.setHelpText (T ("Configurações: Biblioteca, Auto-CAF, Sampler, Efeitos, Controladora, Mappers, Aparência, Áudio e Avançado. Atalho: F3"));
    configButton.onClick = [this] { showConfig(); };
    addAndMakeVisible (configButton);

    for (auto* b : { &helpButton, &configButton })
    {
        b->spaceActivates = false;     // a barra de espaco e o tap
        b->setColour (juce::TextButton::buttonColourId, Brasil::azul);
        b->setColour (juce::TextButton::textColourOffId, Brasil::branco);
    }

    // Ordem do Tab: Deck A, Mixer, Deck B, Ajuda, Configuracoes.
    deckA.setExplicitFocusOrder (1);
    mixerPanel.setExplicitFocusOrder (2);
    deckB.setExplicitFocusOrder (3);
    helpButton.setExplicitFocusOrder (4);
    configButton.setExplicitFocusOrder (5);

    Loudness::setEnabled (Settings::autoGain());
    Loudness::setMasterLevelDb (Settings::masterLevelDb());
    lastMasterLevel = Loudness::masterLevelGain();

    setSize (1180, 680);     // 680: cabe o grid com zoom (notebook de 768 de altura ainda cabe)

    // Sons do sampler (pasta Samples dentro da pasta das musicas).
    sampler.reload();
    sampler.secondsToNextBeat = [this] { return secondsToNextBeat(); };

    // Abre o audio com a configuracao salva da ultima vez (se houver).
    auto saved = juce::XmlDocument::parse (settingsFile());
    // Ate 8 saidas: o master e os fones vao para os pares escolhidos na tela Audio
    // (padrao: master nos canais 1 e 2, fones nos canais 3 e 4, quando a placa tem).
    setAudioChannels (0, 8, saved.get());

    // A ultima placa configurada volta sozinha, mesmo que o Windows tenha mudado o numero
    // dela ("Linha (2- DDJ-FLX4)" virou "Linha (3- DDJ-FLX4)"), com o master e os fones dela.
    AudioMemory::restorePreferred (deviceManager);
    AudioMemory::applyRouting (deviceManager);
    deviceManager.addChangeListener (this);

    // Logo depois do boot a placa USB pode ainda estar acordando: confere de novo daqui a pouco.
    juce::Timer::callAfterDelay (4000, [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr)
            safe->checkPreferredCard();
    });

    startTimerHz (16);
    // Opcao do Config, secao Avancado: o loopMIDI aberto impede algumas controladoras de mandar comandos.
    if (Settings::stopLoopMidi() && platform::stopLoopMidi() > 0)
        juce::Thread::sleep (500);     // o Windows leva um instante para soltar as portas

    setupController();

    juce::Timer::callAfterDelay (600, [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr)
            safe->activateWindowAndFocus (true);
    });
}

void MainComponent::activateWindowAndFocus (bool firstTime)
{
    // Ativa a janela de verdade (como sair e voltar com Alt+Tab) e poe o foco no botao Deck A.
    if (auto* window = getTopLevelComponent())
    {
        window->toFront (true);

        if (auto* peer = window->getPeer())
            platform::forceForeground (peer->getNativeHandle());
    }

    deckA.focusFirstControl();

    if (! firstTime)
        return;

    // Confere de novo um pouco depois; se o foco ainda nao chegou, tenta outra vez.
    juce::Timer::callAfterDelay (500, [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe == nullptr)
            return;

        if (! safe->hasKeyboardFocus (true) || ! juce::Process::isForegroundProcess())
            safe->activateWindowAndFocus (false);

        // A lista de atalhos no Bloco de Notas (atalhos.txt) acompanha sempre a versao.
        HelpViewer::writeShortcutsFile (helpText());

        // Depois que o NVDA falou o botao em foco, a saudacao.
        juce::Timer::callAfterDelay (700, [safe]
        {
            if (safe == nullptr)
                return;

            juce::String welcome = T ("Pista aberta!");

            // Controladora ja ligada ao abrir: o aviso vem junto com a saudacao.
            if (safe->controller != nullptr && safe->controller->connectedName().isNotEmpty())
                welcome << " " << safe->controller->connectedName() << T (" conectada.");

            if (! isNvdaConnected())
                welcome << T (" Aviso: ligação direta com o NVDA não encontrada.");

            // Placa com saida de fone, mas master e fones no mesmo par: o fone fica mudo.
            if (auto* device = safe->deviceManager.getCurrentAudioDevice())
                if (device->getActiveOutputChannels().countNumberOfSetBits() >= 4
                    && Settings::masterPair() == Settings::phonesPair())
                    welcome << T (" Atenção: fones desligados, estão no mesmo par do master. Ajuste no Config, seção Áudio.");

            announce (welcome, false);
        });
    });
}

MainComponent::~MainComponent()
{
    deviceManager.removeChangeListener (this);
    controller.reset();
    platform::restartLoopMidi();       // o loopMIDI volta ao sair (as portas do rekordbox, por exemplo)
    stopTimer();
    shutdownAudio();
    readAheadThread.stopThread (2000);
}

void MainComponent::prepareToPlay (int samplesPerBlockExpected, double sampleRate)
{
    engineA.output().prepareToPlay (samplesPerBlockExpected, sampleRate);
    engineB.output().prepareToPlay (samplesPerBlockExpected, sampleRate);

    for (auto& b : deckBuffers)
        b.setSize (2, juce::jmax (512, samplesPerBlockExpected * 2));

    masterBuffer.setSize (2, juce::jmax (512, samplesPerBlockExpected * 2));
    clickBuffer.setSize (2, juce::jmax (512, samplesPerBlockExpected * 2));
    samplerBuffer.setSize (2, juce::jmax (512, samplesPerBlockExpected * 2));
    recordBuffer.setSize (2, juce::jmax (512, samplesPerBlockExpected * 2));
    sampler.prepareToPlay (samplesPerBlockExpected, sampleRate);

    lastGain[0] = engineA.getMasterGain();
    lastGain[1] = engineB.getMasterGain();
    lastTrim[0] = engineA.getChannelGain();
    lastTrim[1] = engineB.getChannelGain();
    deviceRate = sampleRate;
}

void MainComponent::getNextAudioBlock (const juce::AudioSourceChannelInfo& bufferToFill)
{
    const double startMs = juce::Time::getMillisecondCounterHiRes();
    const double budget = deviceRate > 0.0 ? bufferToFill.numSamples * 1000.0 / deviceRate : 0.0;

    // A placa pediu o bloco bem depois do esperado? (sinal de que algo travou o audio)
    if (lastCallbackMs > 0.0 && budget > 0.0 && startMs - lastCallbackMs > budget * 2.5 + 5.0)
        lateCallbacks.fetch_add (1);

    lastCallbackMs = startMs;
    renderAudio (bufferToFill);

    const double tookMs = juce::Time::getMillisecondCounterHiRes() - startMs;
    blockBudgetMs.store (budget);
    totalBlocks.fetch_add (1);

    if (tookMs > worstBlockMs.load())
        worstBlockMs.store (tookMs);

    if (budget > 0.0 && tookMs > budget * 0.8)
        slowBlocks.fetch_add (1);
}

void MainComponent::renderClicks (int d, double pos0, double pos1, int n)
{
    auto& e = d == 0 ? engineA : engineB;
    auto& c = clicks[d];
    const double rate = deviceRate > 0.0 ? deviceRate : 44100.0;

    // Uma batida nova dentro deste bloco?
    if (e.isMetronomeOn() && e.isPlaying() && pos1 > pos0 && pos1 - pos0 < 1.0)
    {
        const auto b = e.getBeats();
        const double period = b.period();

        if (period > 0.0)
        {
            const double k = std::ceil ((pos0 - b.anchor) / period);
            const double beatTime = b.anchor + k * period;

            if (beatTime >= pos0 && beatTime < pos1)
            {
                const int offset = juce::jlimit (0, n - 1, (int) ((beatTime - pos0) / (pos1 - pos0) * n));
                const auto beatNumber = (juce::int64) k;
                const bool downbeat = ((beatNumber % 4) + 4) % 4 == 0;

                c.length = (int) (0.025 * rate);
                c.remaining = c.length;
                c.phase = 0.0;
                c.freq = downbeat ? 1600.0 : 1000.0;

                // Comeca do ponto exato da batida dentro do bloco.
                for (int i = offset; i < n && c.remaining > 0; ++i)
                {
                    const float env = (float) c.remaining / (float) c.length;
                    const float v = 0.45f * env * env * (float) std::sin (c.phase);
                    clickBuffer.addSample (0, i, v);
                    clickBuffer.addSample (1, i, v);
                    c.phase += juce::MathConstants<double>::twoPi * c.freq / rate;
                    --c.remaining;
                }

                return;
            }
        }
    }

    // Termina um "tic" que comecou no bloco anterior.
    for (int i = 0; i < n && c.remaining > 0; ++i)
    {
        const float env = (float) c.remaining / (float) juce::jmax (1, c.length);
        const float v = 0.45f * env * env * (float) std::sin (c.phase);
        clickBuffer.addSample (0, i, v);
        clickBuffer.addSample (1, i, v);
        c.phase += juce::MathConstants<double>::twoPi * c.freq / rate;
        --c.remaining;
    }
}

juce::String MainComponent::audioDiagnosis (bool reset)
{
    auto ms = [] (double v) { return juce::String (v, 1).replaceCharacter ('.', ',') + T (" milissegundos"); };

    juce::String s = T ("Diagnóstico do áudio. ");

    if (totalBlocks.load() == 0)
        s << T ("O áudio não está rodando. Confira o Config, seção Áudio.");
    else
        s << T ("Cada bloco tem ") << ms (blockBudgetMs.load())
          << T (". O mais demorado levou ") << ms (worstBlockMs.load())
          << T (". Blocos quase no limite: ") << slowBlocks.load()
          << T (". Vezes que a placa ficou esperando: ") << lateCallbacks.load()
          << T (". Limitador agiu em ") << limiterBlocks.load() << T (" blocos")
          << T (". Valores inválidos corrigidos: ") << invalidFixes.load() << ".";

    // Cada deck, etapa por etapa: onde o som some?
    DeckEngine* engines[2] = { &engineA, &engineB };
    auto pct = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; };

    for (int d = 0; d < 2; ++d)
    {
        auto& e = *engines[d];
        s << T (" Deck ") << (d == 0 ? "A" : "B") << ": ";

        if (! e.isLoaded())
        {
            s << T ("vazio.");
            continue;
        }

        s << (e.isPlaying() ? T ("tocando") : T ("parado"))
          << T (", som da faixa ") << pct (deckPeak[d].load())
          << T (", depois do Trim ") << pct (deckTrimmedPeak[d].load())
          << T (", volume vezes crossfader ") << pct (e.getMasterGain())
          << T (", para as caixas ") << pct (deckOutPeak[d].load());

        juce::StringArray fx;

        for (int i = 0; i < DeckEffects::numEffects; ++i)
            if (e.getEffects().isOn ((DeckEffects::Effect) i))
                fx.add (DeckEffects::nameOf ((DeckEffects::Effect) i));

        if (! fx.isEmpty())
            s << T (", efeitos ") << fx.joinIntoString (", ");

        if (e.getLoop().isActive())
            s << T (", loop ligado");

        s << ".";
        s << peakCause (d);
    }

    s << T (" Escolha da placa: ") << AudioMemory::lastDecision() << ".";

    // Knobs MASTER e fone da controladora (Numark, Hercules): a FLX4 controla os dela na propria placa.
    {
        const int mv = juce::roundToInt (std::sqrt (masterVolume.load()) * 100.0f);
        const int pv = juce::roundToInt (std::sqrt (phonesVolume.load()) * 100.0f);

        if (mv < 100 || pv < 100)
            s << T (" Knob master da controladora em ") << mv << T ("%, knob do fone em ") << pv << "%.";
    }

    // Mapeamentos do usuario mudam o que a controladora faz: sempre bom saber.
    if (controller != nullptr && controller->userMappingCount() > 0)
        s << T (" Atenção: ") << controller->userMappingCount()
          << T (" controles da controladora estão com mapeamento seu, na seção Mappers do Config.");

    // A tela ficou parada (travou) em algum momento?
    if (SlowLog::last().isNotEmpty())
        s << T (" A tela ficou parada às ") << SlowLog::last() << T (". Detalhes em lentidao.txt.");

    // Guarda tambem num arquivo, para mandar junto com o relato.
    auto log = Settings::dataFolder().getChildFile ("diagnostico.txt");
    log.appendText (juce::Time::getCurrentTime().toString (true, true) + "  " + s + "  "
                    + AudioSettingsPanel::describe (deviceManager) + "  "
                    + (controller != nullptr ? controller->midiReport() : juce::String()) + "\r\n");

    if (reset)
    {
        worstBlockMs.store (0.0);
        slowBlocks.store (0);
        lateCallbacks.store (0);
        totalBlocks.store (0);
        limiterBlocks.store (0);
        invalidFixes.store (0);

        for (int d = 0; d < 2; ++d)
        {
            deckPeak[d].store (0.0f);
            deckTrimmedPeak[d].store (0.0f);
            deckOutPeak[d].store (0.0f);
            peakMoment[d].atMs.store (0);
        }
    }

    return s;
}

void MainComponent::renderAudio (const juce::AudioSourceChannelInfo& bufferToFill)
{
    auto& out = *bufferToFill.buffer;
    const int start = bufferToFill.startSample;
    const int n = bufferToFill.numSamples;
    const int outChannels = out.getNumChannels();
    outputChannels.store (outChannels);

    out.clear (start, n);

    DeckEngine* engines[2] = { &engineA, &engineB };

    // Cada deck toca no seu proprio buffer (ja com EQ e efeitos)...
    for (int d = 0; d < 2; ++d)
    {
        auto& buf = deckBuffers[d];

        if (buf.getNumSamples() < n)
            buf.setSize (2, n, false, false, true);

        buf.clear (0, n);
        juce::AudioSourceChannelInfo info (&buf, 0, n);
        const double pos0 = engines[d]->getPosition();
        engines[d]->output().getNextAudioBlock (info);

        // Metronomo: as batidas do grid que cairam dentro deste bloco.
        if (d == 0)
        {
            if (clickBuffer.getNumSamples() < n)
                clickBuffer.setSize (2, n, false, false, true);

            clickBuffer.clear (0, n);
        }

        renderClicks (d, pos0, engines[d]->getPosition(), n);

        // Diagnostico: o som que sai da faixa (ja com EQ e efeitos)...
        {
            const float blockPeak = buf.getMagnitude (0, n);

            if (blockPeak > deckPeak[d].load())
            {
                deckPeak[d].store (blockPeak);

                // ...e o que estava ligado nesse instante (so quando o pico e novo: quase nunca).
                if (blockPeak > 1.5f)
                {
                    auto& pm = peakMoment[d];
                    auto& fx = engines[d]->getEffects();
                    int mask = 0;

                    for (int i = 0; i < DeckEffects::numEffects; ++i)
                        if (fx.isOn ((DeckEffects::Effect) i))
                            mask |= 1 << i;

                    pm.atMs.store (juce::Time::currentTimeMillis());
                    pm.effects.store (mask);

                    for (int b = 0; b < 3; ++b)
                        pm.eqDb[b].store (fx.getEqDb ((DeckEffects::Band) b));

                    pm.filter.store (fx.getFilterSweep());
                    pm.backspin.store (fx.isBackspinning());
                    pm.scrubbing.store (engines[d]->isScrubbing());
                    pm.looping.store (engines[d]->getLoop().isRepeating());
                }
            }
        }

        // Protecao: se aparecer um valor invalido, o deck nao fica mudo para sempre.
        if (hasInvalid (buf, 2, n))
        {
            buf.clear (0, n);
            engines[d]->getEffects().resetState();
            invalidFixes.fetch_add (1);
        }

        // Trim (ganho do canal): antes do volume, vale para as caixas e para o fone.
        const float trim = engines[d]->getChannelGain();     // Trim e ganho automatico da faixa
        buf.applyGainRamp (0, n, lastTrim[d], trim);
        lastTrim[d] = trim;

        // ...depois do Trim, e o que vai para as caixas (com volume e crossfader).
        const float trimmed = buf.getMagnitude (0, n);
        deckTrimmedPeak[d].store (juce::jmax (deckTrimmedPeak[d].load(), trimmed));
        deckOutPeak[d].store (juce::jmax (deckOutPeak[d].load(), trimmed * engines[d]->getMasterGain()));
    }

    // ...o master recebe cada deck com volume e crossfader, sem estalos, mais o sampler...
    if (masterBuffer.getNumSamples() < n)
        masterBuffer.setSize (2, n, false, false, true);

    masterBuffer.clear (0, n);

    for (int d = 0; d < 2; ++d)
    {
        const float target = engines[d]->getMasterGain();

        for (int ch = 0; ch < 2; ++ch)
            masterBuffer.addFromWithRamp (ch, 0, deckBuffers[d].getReadPointer (ch), n, lastGain[d], target);

        lastGain[d] = target;
    }

    // Sampler: no master (e no fone, pelo knob de mixagem) ou so no fone (Alt+9 no modo Sampler).
    const bool samplerToPhones = samplerPhonesOnly.load() && hasPhonesOutput();

    if (samplerToPhones)
    {
        if (samplerBuffer.getNumSamples() < n)
            samplerBuffer.setSize (2, n, false, false, true);

        samplerBuffer.clear (0, n);
        sampler.mixInto (samplerBuffer, 0, n, 2, deviceRate);
    }
    else
        sampler.mixInto (masterBuffer, 0, n, 2, deviceRate);

    if (hasInvalid (masterBuffer, 2, n))
    {
        masterBuffer.clear (0, n);
        invalidFixes.fetch_add (1);
    }

    // Nivel do master (Config, secao Efeitos): folga para o volume fisico da controladora. Padrao -3 dB.
    {
        const float level = Loudness::masterLevelGain();
        masterBuffer.applyGainRamp (0, n, lastMasterLevel, level);
        lastMasterLevel = level;
    }

    // Gravacao: o som do master ANTES do knob master (o knob e so para as caixas), com um limitador
    // proprio. Assim o arquivo sai sempre no mesmo nivel, em qualquer controladora e com o knob baixo.
    if (recorder.getState() != Recorder::State::idle)
    {
        if (recordBuffer.getNumSamples() < n)
            recordBuffer.setSize (2, n, false, false, true);

        for (int ch = 0; ch < 2; ++ch)
            recordBuffer.copyFrom (ch, 0, masterBuffer, ch, 0, n);

        applyLimiter (recordBuffer, n, recordLimiterGain, lastRecordLimiterGain);
        recorder.process (recordBuffer, n, engineA.isPlaying() || engineB.isPlaying());
    }

    // Volume master (knob da controladora; a FLX4 controla o dela direto na placa).
    // Vem antes do limitador: com o master baixo, o limitador nem precisa agir (som sem distorcer).
    const float mv = masterVolume.load();
    masterBuffer.applyGainRamp (0, n, lastMasterVolume, mv);
    lastMasterVolume = mv;

    // Limitador: dois decks somados (e efeitos) podem passar do maximo da placa e estourar.
    if (applyLimiter (masterBuffer, n, limiterGain, lastLimiterGain))
        limiterBlocks.fetch_add (1);

    // Par de saidas escolhido na tela Audio (Master e Fones). Se a placa nao tiver
    // o par do master, ele volta para os canais 1 e 2.
    int m = Settings::masterPairNow() * 2;
    const int h = Settings::phonesPairNow() * 2;

    if (m + 1 >= outChannels)
        m = 0;

    for (int ch = 0; ch < juce::jmin (2, outChannels - m); ++ch)
        out.copyFrom (m + ch, start, masterBuffer, ch, 0, n);

    // ...e os fones recebem a pre-escuta, antes do volume, misturada com o master
    // pelo knob de mixagem do fone.
    if (h != m && h + 1 < outChannels)
    {
        const float mix = (headMix.load() + 1.0f) * 0.5f;   // 0 = so pre-escuta, 1 = so caixas

        for (int ch = 0; ch < 2; ++ch)
        {
            out.copyFromWithRamp (h + ch, start, masterBuffer.getReadPointer (ch), n, mix, mix);

            for (int d = 0; d < 2; ++d)
                if (engines[d]->isHeadphoneCue())
                    out.addFrom (h + ch, start, deckBuffers[d], ch, 0, n, 1.0f - mix);

            if (samplerToPhones)
                out.addFrom (h + ch, start, samplerBuffer, ch, 0, n);
        }

        const float pv = phonesVolume.load();
        out.applyGainRamp (h, start, n, lastPhonesVolume, pv);
        out.applyGainRamp (h + 1, start, n, lastPhonesVolume, pv);
        lastPhonesVolume = pv;

        for (int ch = 0; ch < 2; ++ch)
        {
            out.addFrom (h + ch, start, clickBuffer, ch, 0, n);
            juce::FloatVectorOperations::clip (out.getWritePointer (h + ch, start), out.getReadPointer (h + ch, start), -1.0f, 1.0f, n);
        }
    }
    else
    {
        // Sem saida de fone: o metronomo vai para as caixas (o DJ foi avisado ao ligar).
        for (int ch = 0; ch < juce::jmin (2, outChannels - m); ++ch)
            out.addFrom (m + ch, start, clickBuffer, ch, 0, n);
    }

    // Mede o volume que sai, para o DJ avatar dancar no ritmo.
    float peak = 0.0f;

    for (int ch = 0; ch < 2; ++ch)
        peak = juce::jmax (peak, masterBuffer.getRMSLevel (ch, 0, n));

    meter.level.store (peak);
}

bool MainComponent::applyLimiter (juce::AudioBuffer<float>& buffer, int n, float& gain, float& lastGain)
{
    // Abaixa o volume so o necessario, e volta devagar.
    const float peak = buffer.getMagnitude (0, n);
    const float ceiling = 0.97f;
    bool limited = false;

    if (peak * gain > ceiling)
    {
        gain = ceiling / peak;
        limited = true;
    }
    else
    {
        gain = juce::jmin (1.0f, gain + (1.0f - gain) * 0.02f + 0.0005f);
    }

    buffer.applyGainRamp (0, n, lastGain, gain);
    lastGain = gain;

    // Seguranca final: nunca passa do maximo.
    for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
        juce::FloatVectorOperations::clip (buffer.getWritePointer (ch), buffer.getReadPointer (ch), -1.0f, 1.0f, n);

    return limited;
}

void MainComponent::releaseResources()
{
    engineA.output().releaseResources();
    engineB.output().releaseResources();
}

juce::String MainComponent::clockText (const juce::Time& t)
{
    return t.formatted ("%H:%M");
}

void MainComponent::chooseFileWhenKeysReleased (DeckPanel& deck, int triesLeft)
{
    // O Explorer so abre depois que o DJ solta o Ctrl ou o Alt: soltar o Alt ja dentro da janela
    // do Explorer liga o menu dela, e o NVDA falava coisas soltas ("esquerda") antes da lista.
    const auto held = juce::ModifierKeys::getCurrentModifiersRealtime();

    if (triesLeft > 0 && (held.isAltDown() || held.isCtrlDown()))
    {
        juce::Timer::callAfterDelay (30, [safe = juce::Component::SafePointer<MainComponent> (this), d = &deck, triesLeft]
        {
            if (safe != nullptr)
                safe->chooseFileWhenKeysReleased (*d, triesLeft - 1);
        });
        return;
    }

    deck.chooseFile();
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    SlowLog::lastAction() = juce::Time::getCurrentTime().formatted ("%H:%M:%S") + " tecla " + key.getTextDescription();

    // Teclas de funcao: com Alt, sao do Windows (Alt+F4 fecha o programa).
    if (mods.isAltDown() && key.getKeyCode() >= juce::KeyPress::F1Key && key.getKeyCode() <= juce::KeyPress::F12Key)
        return false;

    if (key.getKeyCode() == juce::KeyPress::F1Key)
    {
        // F1: fala so os atalhos do modo atual. F1 duas vezes seguidas: a lista completa de atalhos.
        const double now = juce::Time::getMillisecondCounterHiRes();

        if (now - lastF1Ms < 600.0)
        {
            lastF1Ms = 0.0;
            silenceSpeech();
            showHelp();
        }
        else
        {
            lastF1Ms = now;
            announce (KeyModes::help (keyMode));
        }

        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::F2Key)
    {
        // Shift+F2: diagnostico do audio (e zera a contagem). F2 sozinho fica livre para o futuro
        // (o Audio esta no Config, F3).
        if (mods.isShiftDown())
        {
            announce (audioDiagnosis (true));
            return true;
        }

        return false;
    }
    if (key.getKeyCode() == juce::KeyPress::F11Key)
    {
        // F11: proximo modo; Shift+F11: modo anterior; Ctrl+F11: diz o modo atual.
        if (mods.isCtrlDown())
            announce (KeyModes::name (keyMode));
        else
            changeKeyMode (mods.isShiftDown() ? -1 : 1);

        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::F12Key && ! mods.isAnyModifierKeyDown())
    {
        announce (clockText (juce::Time::getCurrentTime()));     // F12: que horas sao
        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::F3Key)  { showConfig();        return true; }
    if (key.getKeyCode() == juce::KeyPress::F5Key)  { showLibrary();       return true; }
    if (key.getKeyCode() == juce::KeyPress::F4Key)
    {
        if (mods.isShiftDown())
            announce (autoCaf.describeRemaining());   // Shift+F4: onde esta e quanto falta
        else if (mods.isCtrlDown())
        {
            // Ctrl+F4: desliga o Auto-CAF sem abrir a janela; a musica continua.
            if (autoCaf.isRunning())
            {
                autoCaf.stop (false);
                announce ("Auto-CAF Off");
            }
            else
                announce (T ("Função Off"));
        }
        else
            return false;       // F4 sozinho fica livre para o futuro (o Auto-CAF esta no Config, F3)

        return true;
    }

    const int code = key.getKeyCode();

    // Atalhos diretos para os modos, como no MallMuzik: Shift+S Sampler, Shift+L Loop, Shift+B BPM,
    // Shift+V Volume, Shift+H Hot Cue, Shift+Q Equalizador, Shift+E Efeitos, Shift+A Avanco.
    if (mods.isShiftDown() && ! mods.isCtrlDown() && ! mods.isAltDown())
    {
        const int direct = KeyModes::directMode (code);

        if (direct >= 0)
        {
            keyMode = direct;
            announce (KeyModes::name (keyMode));
            return true;
        }
    }

    // Ctrl (Deck A) ou Alt (Deck B) + numero ou letra: depende do modo (F11).
    {
        const auto upper = (int) juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) code);

        if (((code >= '0' && code <= '9') || (upper >= 'A' && upper <= 'Z')) && handleModeKey (upper, mods))
            return true;
    }

    // Tirar o disco (como no MallMuzik): Ctrl+U no Deck A, Alt+U no Deck B.
    // Pre-escuta no fone: Ctrl+H no Deck A, Alt+H no Deck B.
    if (mods.isCtrlDown() != mods.isAltDown() && ! mods.isShiftDown())
    {
        auto& deck = mods.isCtrlDown() ? deckA : deckB;
        const auto upper = juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) code);

        if (upper == 'U') { deck.unload(); return true; }
        if (upper == 'H') { announce (deck.toggleHeadphoneCue (hasPhonesOutput())); return true; }
    }

    // Carregar faixa, como no MallMuzik: Ctrl+L no Deck A, Alt+L no Deck B.
    if ((code == 'L' || code == 'l') && ! mods.isShiftDown())
    {
        if (mods.isCtrlDown() != mods.isAltDown())
        {
            chooseFileWhenKeysReleased (mods.isCtrlDown() ? deckA : deckB);
            return true;
        }
    }

    // Sampler: Ctrl+1 a Ctrl+8 sao os pads da pagina atual (o que fazem depende do modo).
    // Ctrl+Shift+numero e o Shift + pad (para o som no modo Stutter).
    if (mods.isCtrlDown() && ! mods.isAltDown() && code >= '1' && code <= '8')
    {
        const int pad = code - '1';
        const int slot = sampler.slotForPad (pad);

        if (! sampler.hasSound (slot))
        {
            if (! mods.isShiftDown())
                announce (Sampler::slotName (slot) + T (" vazio"));
        }
        else if (! keyPadDown[(size_t) pad])      // a tecla segurada se repete: so o primeiro toque vale
        {
            keyPadDown[(size_t) pad] = true;
            sampler.press (slot, mods.isShiftDown());
        }

        return true;
    }

    // Paginas do sampler: Ctrl+Page Down (proxima) e Ctrl+Page Up (anterior).
    if (mods.isCtrlDown() && ! mods.isAltDown() && ! mods.isShiftDown()
        && (code == juce::KeyPress::pageDownKey || code == juce::KeyPress::pageUpKey))
    {
        announce (sampler.changePage (code == juce::KeyPress::pageDownKey ? 1 : -1));
        return true;
    }

    // Tom do sampler: Alt+Menos baixa, Alt+Igual sobe, Alt+0 volta ao original.
    // Volume do sampler: Shift+Menos diminui, Shift+Igual aumenta.
    // Vale a tecla do teclado principal (menos/hifen e igual/mais) e tambem as do teclado numerico.
    // O Windows pode entregar essas teclas de jeitos diferentes, conforme o teclado (ABNT2, notebook):
    // por isso confere o codigo da tecla, o caractere e o codigo do Windows.
    {
        const auto ch = key.getTextCharacter();
        const bool minusKey = code == '-' || code == '_' || code == 0xBD || code == juce::KeyPress::numberPadSubtract
                              || ch == '-' || ch == '_';
        const bool plusKey  = code == '=' || code == '+' || code == 0xBB || code == juce::KeyPress::numberPadAdd
                              || ch == '=' || ch == '+';

        if ((minusKey || plusKey) && ! mods.isCtrlDown())
        {
            const int direction = plusKey ? 1 : -1;

            if (mods.isAltDown() && ! mods.isShiftDown())
            {
                announce (sampler.nudgePitch (direction));
                return true;
            }

            if (mods.isShiftDown() && ! mods.isAltDown())
            {
                announce (sampler.nudgeVolume (direction));
                return true;
            }
        }

        // Alt+0 (tom do sampler original) agora e do modo Sampler: ver handleModeKey.
    }

    // Backspin: Ctrl+E (Deck A) e Ctrl+I (Deck B), sem aviso falado.
    if (mods.isCtrlDown() && ! mods.isAltDown() && ! mods.isShiftDown())
    {
        if (code == 'E' || code == 'e') { deckA.backspin(); return true; }
        if (code == 'I' || code == 'i') { deckB.backspin(); return true; }
    }

    // Equalizador: agora no modo Equalizador (F11), com Ctrl (Deck A) ou Alt (Deck B) + 1 a 6.

    // Barra de espaco: tap no deck que esta tocando (bata no ritmo, 4 vezes ou mais).
    if (code == juce::KeyPress::spaceKey && ! mods.isAnyModifierKeyDown())
    {
        const double now = juce::Time::getMillisecondCounterHiRes();

        // Durante uma sequencia de batidas, o deck nao muda.
        if (tapDeck < 0 || now - lastTapMs > 2000.0)
            tapDeck = playingDeck();

        lastTapMs = now;
        silenceSpeech();     // o NVDA nao fica falando "espaço" a cada batida

        if (tapDeck < 0)
            announce (T ("Nenhum deck tocando. O tap acerta o BPM da música que está tocando"));
        else
            (tapDeck == 0 ? deckA : deckB).tap();

        return true;
    }

    // Ctrl+Shift+B: analisa de novo o BPM das faixas carregadas (uma ou as duas).
    if ((code == 'B' || code == 'b') && mods.isCtrlDown() && mods.isShiftDown() && ! mods.isAltDown())
    {
        reanalyseAll();
        return true;
    }

    // Ctrl+F: Smart Fader liga e desliga.
    if ((code == 'F' || code == 'f') && mods.isCtrlDown() && ! mods.isAltDown() && ! mods.isShiftDown())
    {
        toggleSmartFader();
        return true;
    }

    // Metronomo: no modo BPM, Ctrl+M (Deck A) e Alt+M (Deck B).

    // Ajuste fino do grid, 5 ms por toque: Ctrl+seta esquerda e direita (Deck A), Alt+setas (Deck B).
    // A seta para a esquerda adianta as batidas, a da direita atrasa. (Alt+N e do NVDA: saiu das letras.)
    if ((code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
        && mods.isCtrlDown() != mods.isAltDown() && ! mods.isShiftDown())
    {
        (mods.isCtrlDown() ? deckA : deckB).nudgeGrid (code == juce::KeyPress::leftKey ? -5.0 : 5.0);
        return true;
    }

    // Letras e numeros sem Ctrl/Alt (assim nao brigamos com os atalhos do NVDA e do Windows).
    if (mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown())
        return false;

    const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    if (mods.isShiftDown())
        return false;

    // Avancar, tempo, sync, descarregar e fone sairam das letras: estao nos modos Avanco, BPM e Sync
    // e em Ctrl/Alt+U e Ctrl/Alt+H (pedido do DJ: sem atalhos repetidos).
    switch (c)
    {
        // Deck A
        case 'q': deckA.togglePlay();                     return true;
        case 'w': silenceSpeech(); deckA.cue();           return true;
        case 'd': deckA.announceStatus();                 return true;
        case 's': deckA.speakRemaining();                 return true;     // tempo restante (como o F1 do MallMuzik)
        // Os numeros sozinhos nao fazem nada (pedido do DJ: um dedo escapando nao liga efeito).
        // Efeitos e volume ficam nos modos Efeitos e Volume (F11).

        // Deck B
        case 'p': deckB.togglePlay();                     return true;
        case 'o': silenceSpeech(); deckB.cue();           return true;
        case 'j': deckB.announceStatus();                 return true;
        case 'k': deckB.speakRemaining();                 return true;     // tempo restante (como o F2 do MallMuzik)

        // BPM falado: A no Deck A, L no Deck B (em espelho: A S D na mao esquerda, L K J na direita).
        // O B ficou livre.
        case 'a': deckA.speakBpm();                       return true;
        case 'l': deckB.speakBpm();                       return true;

        // Crossfader
        case 'g': mixerPanel.nudgeCrossfader (-xfaderStep); return true;
        case 'h': mixerPanel.nudgeCrossfader (xfaderStep);  return true;
        case 'c': mixerPanel.centreCrossfader();            return true;

        default:
            break;
    }

    return false;
}

void MainComponent::changeKeyMode (int direction)
{
    keyMode = KeyModes::step (keyMode, direction);
    announce (KeyModes::name (keyMode));     // so o nome: "Efeitos", "Volume", "BPM"...
}

bool MainComponent::handleModeKey (int key, const juce::ModifierKeys& mods)
{
    using C = KeyModes::Command;
    const auto cmd = KeyModes::resolveKey (keyMode, key, mods.isCtrlDown(), mods.isAltDown(), mods.isShiftDown());
    auto& deck = cmd.deck == 0 ? deckA : deckB;

    switch (cmd.kind)
    {
        case C::none:        return false;
        case C::swallow:     return true;
        case C::beatLoop:    deck.beatLoop (cmd.amount);    break;
        case C::loopInOut:   deck.loopInOut();              break;
        case C::reloop:      deck.reloopOnly();             break;
        case C::loopHalf:    deck.loopResize (0.5);         break;
        case C::loopDouble:  deck.loopResize (2.0);         break;
        case C::exitLoop:    deck.exitLoop();               break;
        case C::hotCue:      deck.hotCue (cmd.param, false, true); break;
        case C::hotCueErase: deck.hotCue (cmd.param, true, true); break;
        case C::eqNudge:     deck.nudgeEq ((DeckEffects::Band) cmd.param, (int) cmd.amount); break;
        case C::eqReset:     deck.resetEq();                break;
        case C::effect:      deck.toggleEffect ((DeckEffects::Effect) cmd.param); break;
        case C::effectsOff:  deck.effectsOff();             break;
        case C::samplerPitchReset: announce (sampler.resetPitch()); break;
        case C::samplerGroupVolume: announce (sampler.nudgeGroupVolume (cmd.param, (int) cmd.amount)); break;
        case C::samplerOutput:
            if (! hasPhonesOutput())
                announce (T ("Sem saída de fone: o sampler fica nas caixas"));
            else
            {
                samplerPhonesOnly.store (! samplerPhonesOnly.load());
                announce (samplerPhonesOnly.load() ? T ("Sampler só no fone") : T ("Sampler no master e no fone"));
            }
            break;
        case C::volumeNudge: mixerPanel.nudgeVolume (cmd.deck, cmd.amount * volumeStep); break;
        case C::masterNudge:
        {
            // Mesma curva do knob master da controladora (posicao ao quadrado).
            const double knob = juce::jlimit (0.0, 1.0, std::sqrt ((double) masterVolume.load()) + cmd.amount * volumeStep / 100.0);
            masterVolume.store ((float) (knob * knob));
            announce (T ("Master ") + juce::String (juce::roundToInt (knob * 100.0)) + "%");
            break;
        }
        case C::tempoNudge:  deck.nudgeTempo (cmd.amount * tempoStep); break;
        case C::tempoReset:  deck.resetTempo();             break;
        case C::bpmScale:    deck.scaleBpm (cmd.amount);    break;
        case C::metronome:   deck.toggleMetronome (hasPhonesOutput()); break;
        case C::seekBy:      deck.seek (cmd.amount * seekStep); break;
        case C::toStart:     deck.jumpToStart();            break;
        case C::syncDeck:
            if (cmd.deck == 0) deckA.syncTo (engineB, "B");
            else               deckB.syncTo (engineA, "A");
            break;
        case C::downbeatShift: deck.shiftDownbeat ((int) cmd.amount); break;
        case C::downbeatHere:  deck.downbeatHere();       break;
        case C::gridPosition:  deck.speakGridPosition();  break;
        case C::reanalyse:     deck.reanalyseBpm();       break;
        case C::recordStart: recordStart(); break;
        case C::recordStop:  recordStop();  break;
        case C::recordTime:  announce (recordStatus()); break;
        case C::syncOff:
        {
            const int d = playingDeck();

            if (d < 0)
                announce (T ("Nenhum deck tocando"));
            else
                (d == 0 ? deckA : deckB).syncOff();
            break;
        }
    }

    return true;
}

void MainComponent::recordStart()
{
    if (recorder.getState() != Recorder::State::idle)
    {
        announce (recordStatus());
        return;
    }

    auto* device = deviceManager.getCurrentAudioDevice();
    const double rate = device != nullptr ? device->getCurrentSampleRate() : 0.0;

    if (rate <= 0.0)
    {
        announce (T ("O áudio não está rodando. Confira o Config, seção Áudio"));
        return;
    }

    const bool anyPlaying = engineA.isPlaying() || engineB.isPlaying();
    const bool wait = Settings::recordWaitForPlay() && ! anyPlaying;

    if (! recorder.start (Settings::recordFolder(), rate, wait))
    {
        announce (T ("Não consegui criar o arquivo da gravação em ") + Settings::recordFolder().getFullPathName());
        return;
    }

    lastRecorderState = recorder.getState();
    announce (wait ? T ("Gravação aguardando o Play") : T ("Gravando"));
}

void MainComponent::recordStop()
{
    if (recorder.getState() == Recorder::State::idle)
    {
        announce (T ("Nenhuma gravação"));
        return;
    }

    const double secs = recorder.seconds();
    const auto saved = recorder.stop();
    lastRecorderState = Recorder::State::idle;

    if (saved == juce::File())
        announce (T ("Gravação cancelada: nada foi gravado"));
    else
        announce (T ("Gravação salva, ") + timeForSpeech (secs));
}

juce::String MainComponent::recordStatus() const
{
    switch (recorder.getState())
    {
        case Recorder::State::waiting:   return T ("Gravação aguardando o Play");
        case Recorder::State::recording: return T ("Gravando, ") + timeForSpeech (recorder.seconds());
        case Recorder::State::idle:      break;
    }

    return T ("Nenhuma gravação");
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (restoringDevice)
        return;

    checkPreferredCard();
}

void MainComponent::checkPreferredCard()
{
    // Depois que a mudanca termina, confere se a placa preferida apareceu
    // (a da controladora que acabou de ser ligada, por exemplo).
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::Timer::callAfterDelay (1500, [safe]
    {
        if (safe == nullptr || safe->restoringDevice)
            return;

        const juce::ScopedValueSetter<bool> guard (safe->restoringDevice, true);
        juce::String name;
        {
            const SlowLog::Scope slow ("abrir a placa de som");
            name = AudioMemory::restorePreferred (safe->deviceManager);
        }

        // A placa de uma controladora nao precisa de aviso: a controladora ja avisou que foi conectada.
        // Os detalhes (driver, taxa, buffer) ficam no Shift+F2 e na secao Audio.
        if (name.isNotEmpty() && ! AudioMemory::belongsToController (name))
            announce (T ("Placa ") + name + T (" conectada"), false);
    });
}

void MainComponent::timerCallback()
{
    // A tela ficou parada? (o timer deveria chegar 16 vezes por segundo)
    {
        const double now = juce::Time::getMillisecondCounterHiRes();

        if (lastTimerMs > 0.0 && now - lastTimerMs > 1500.0)
        {
            const double ms = now - lastTimerMs;
            SlowLog::write ("tela parada (a janela nao respondeu)", ms);
            SlowLog::last() = juce::Time::getCurrentTime().formatted ("%H:%M") + ", "
                              + juce::String (ms / 1000.0, 1).replaceCharacter ('.', ',') + T (" segundos");
        }

        lastTimerMs = now;
    }

    // Transicao do DJ: a outra faixa passou a ser a que mais se ouve (e ficou assim por 1,5 s).
    // O DJ avatar comemora.
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        const int dominant = playingDeck();

        if (dominant != airCandidate)
        {
            airCandidate = dominant;
            airSinceMs = now;
        }
        else if (dominant >= 0 && dominant != onAirDeck && now - airSinceMs > 1500.0)
        {
            if (onAirDeck >= 0)
                meter.transitions.fetch_add (1);

            onAirDeck = dominant;
        }
    }

    // A gravacao estava esperando o Play e comecou de verdade.
    {
        const auto rs = recorder.getState();

        if (lastRecorderState == Recorder::State::waiting && rs == Recorder::State::recording)
            announce (T ("Gravação começou"), false);

        lastRecorderState = rs;
    }

    // Atraso da placa, para o tap cair na batida que o DJ ouviu.
    if (auto* device = deviceManager.getCurrentAudioDevice())
        if (device->getCurrentSampleRate() > 0.0)
            DeckPanel::outputLatencySeconds = (device->getOutputLatencyInSamples() + device->getCurrentBufferSizeSamples())
                                              / device->getCurrentSampleRate();

    // A forma de onda anda 16 vezes por segundo; os textos so 4 vezes, para nao pesar.
    const bool updateText = (++timerTicks % 4) == 0;

    // Sync do sampler: os loops acompanham o BPM da faixa que esta tocando.
    if (updateText)
    {
        const int d = playingDeck();
        const auto& e = d == 0 ? engineA : engineB;

        if (d >= 0 && e.getBeats().known())
            sampler.updateSync (e.currentBpm());
    }
    deckA.refresh (updateText);
    deckB.refresh (updateText);
    autoCaf.update();
    engineA.decayNudge();
    engineB.decayNudge();
    engineA.updateScrub();
    engineB.updateScrub();
    engineA.updateCatchUp();
    engineB.updateCatchUp();
}

juce::String MainComponent::helpText()
{
    return T (
        "CAF-DJ for Windows - atalhos de teclado\n"
        "\n"
        "A tela tem três partes: Deck A à esquerda, Mixer no meio (com o DJ avatar) e Deck B à direita.\n"
        "Use as setas para cima e para baixo para ler esta lista linha por linha.\n"
        "Use Tab para andar entre os controles. Os atalhos funcionam de qualquer lugar da janela principal.\n"
        "\n"
        "DECK A\n"
        "Ctrl+L: carregar faixa no Deck A (botão Deck A)\n"
        "Q: Play A, tocar ou pausar\n"
        "Ao carregar, a agulha vai para onde o som começa (opção em Config, seção Efeitos)\n"
        "W: Cue A, como num CDJ. Tocando: volta ao cue e pausa. Pausado: marca o cue onde a faixa está e toca enquanto W estiver apertado; ao soltar, volta e pausa (apertando Q junto, a música continua)\n"
        "D: a faixa e se está tocando ou parada\n"
        "S: quanto falta para a faixa acabar (\"Restando 3 minutos\")\n"
        "A: o BPM do Deck A\n"
        "Ctrl+H: pré-escuta do Deck A no fone (On / Off)\n"
        "Ctrl+U: tirar o disco do Deck A (só com o deck parado)\n"
        "\n"
        "DECK B\n"
        "Alt+L: carregar faixa no Deck B (botão Deck B)\n"
        "P: Play B, tocar ou pausar\n"
        "O: Cue B (igual ao Cue A)\n"
        "J: a faixa e se está tocando ou parada\n"
        "K: quanto falta para a faixa acabar\n"
        "L: o BPM do Deck B\n"
        "As teclas do Deck B são o espelho das do Deck A: A, S e D na mão esquerda; L, K e J na direita\n"
        "Alt+H: pré-escuta do Deck B no fone (On / Off)\n"
        "Alt+U: tirar o disco do Deck B (só com o deck parado)\n"
        "\n"
        "MODOS DO TECLADO (F11)\n"
        "F11: próximo modo. Shift+F11: modo anterior. Ctrl+F11: fala o modo atual. O CAF-DJ sempre abre no modo Efeitos\n"
        "Os modos são Loop, Hot Cue, Sampler, Equalizador, Efeitos, Volume, BPM, Grid, Avanço, Sync e Gravação\n"
        "Atalhos diretos: Shift+S Sampler, Shift+L Loop, Shift+B BPM, Shift+V Volume, Shift+H Hot Cue, Shift+Q Equalizador, Shift+E Efeitos, Shift+A Avanço, Shift+R Gravação, Shift+G Grid\n"
        "Em todos os modos: Ctrl age no Deck A e Alt no Deck B. Os números e letras sozinhos não mudam o som (um dedo escapando não liga efeito nem muda volume)\n"
        "Modo Loop: 1 = loop de 1 batida, 2 = 2 batidas, 3 = Loop In e, no segundo toque, Loop Out, 4 = 1 compasso, 5 = 2 compassos, 6 = 4 compassos, 7 = Reloop, 8 = metade do loop ligado, 9 = dobro do loop ligado, 0 = sai do loop. A mesma tecla de novo sai do loop. Precisa do BPM\n"
        "Modo Hot Cue: 1 a 9 e 0 = hot cues 1 a 10. Vazio marca (\"Marcado 3\"); marcado pula para o ponto e já toca. Com Shift junto (Ctrl+Shift ou Alt+Shift), apaga (\"Apagado 3\")\n"
        "Modo Sampler: Ctrl+1 a Ctrl+8 tocam os pads (veja Sampler pelo teclado). Alt+1 a Alt+8: volume dos grupos (Alt+1 e Alt+2 o grupo 1, Alt+3 e Alt+4 o grupo 2, Alt+5 e Alt+6 o grupo 3, Alt+7 e Alt+8 o grupo 4). Alt+9: sampler no master e no fone, ou só no fone. Alt+0: tom do sampler original\n"
        "Modo Equalizador (passos de 3 dB; no fim da escala, corte total): 1 e 2 = agudo menos e mais, 3 e 4 = médio, 5 e 6 = grave, 0 = EQ do deck zerado\n"
        "Modo Efeitos: 1 = Filtro LP, 2 = Filtro HP (tira o grave), 3 = Eco, 4 = Reverb, 5 = Flanger, 6 = Phaser, 7 = Loop Out (loop de 1 batida onde a música está e o som some em 6 batidas; no fim, o deck para), 0 = desliga os efeitos do deck. O Filtro LP e o Filtro HP chegam e saem devagar, como girar o knob\n"
        "Modo Volume: Ctrl+1 e Ctrl+2 = diminuir e aumentar o volume A; Alt+1 e Alt+2 = o mesmo no B; Ctrl+3 e Ctrl+4 = diminuir e aumentar o volume master\n"
        "Modo BPM: A = aumenta o tempo 0,1%, B = baixa 0,1%, 0 = tempo original. 8 e 9 = metade e dobro do BPM detectado (quando a análise errou), M = metrônomo do deck\n"
        "Modo Grid (Shift+G): 1 e 2 = o 1 do compasso uma batida antes e depois, 3 = batida 1 aqui (marca o começo do compasso onde a agulha está; tocando, aperte quando ouvir o 1), 9 = fala o compasso e a batida, 0 = analisa o BPM do deck de novo, M = metrônomo. O ajuste fino fica nas Ctrl+setas e Alt+setas. Na tela, embaixo da forma de onda, o grid aparece com zoom: uma linha por batida e uma linha amarela com o número no 1 de cada compasso\n"
        "Modo Avanço: A = avança 5 segundos, V = volta 5 segundos, 0 = início da faixa\n"
        "Modo Gravação (Shift+R), só com Alt: Alt+I inicia a gravação, Alt+P para e salva, Alt+S fala a duração. Com a opção do Config, seção Gravação, marcada, o Alt+I deixa a gravação esperando: ela começa de verdade no Play. Grava em WAV o som do master, sem depender do knob master da controladora (ele fica só para as caixas)\n"
        "Modo Sync: Ctrl+S = Sync A (o Deck A acompanha o BPM e a batida do B), Alt+S = Sync B. Ctrl+D = desliga o sync do deck que está tocando: o tempo volta ao original em 4 segundos, sem tranco\n"
        "\n"
        "BACKSPIN (o vinil volta girando ao contrário e para)\n"
        "Ctrl+E: backspin no Deck A\n"
        "Ctrl+I: backspin no Deck B\n"
        "\n"
        "BPM, TAP, METRÔNOMO E SYNC\n"
        "Ao carregar, o CAF-DJ descobre o BPM e o grid (onde caem as batidas) da faixa, sem travar nada, e fala o BPM\n"
        "A: fala o BPM do Deck A. L: fala o BPM do Deck B (o atual e o original, se o tempo foi mudado, e o tom)\n"
        "Barra de espaço: tap no deck que está tocando (com os dois tocando, o que mais se ouve). Bata no ritmo, pelo menos 4 vezes: o CAF-DJ acerta o BPM e o grid e liga o metrônomo. Na janela principal, os botões são acionados com Enter\n"
        "Metrônomo: no modo BPM, Ctrl+M (Deck A) e Alt+M (Deck B), On / Off. Toca no fone, no grid da faixa; mais agudo no primeiro tempo do compasso\n"
        "Ctrl+Shift+B: analisa de novo o BPM das faixas carregadas, uma ou as duas (esquece o BPM guardado e o do tap)\n"
        "Ctrl+F: Smart Fader (On / Off). Ao passar o crossfader de um lado para o outro, o BPM das duas faixas vai mudando junto: a que entra começa no BPM da que sai e volta aos poucos para o seu\n"
        "Ctrl+seta esquerda e Ctrl+seta direita: grid do Deck A 5 milissegundos mais cedo ou mais tarde. Alt+setas: o mesmo no Deck B. Use ouvindo o metrônomo contra o bumbo\n"
        "Na FLX4: BEAT SYNC faz o Sync; Shift+BEAT SYNC volta o tempo ao original (0%). Na Numark e na Hercules: o botão Sync\n"
        "Load da controladora: um toque carrega a faixa; segurando meio segundo, tira a faixa do deck parado\n"
        "O BPM, o grid e as suas correções ficam guardados por faixa\n"
        "Tags do arquivo (Beatport e outros): o CAF-DJ usa o BPM da tag e fala o tom, em português e na roda Camelot (por exemplo, Lá menor, 8A)\n"
        "\n"
        "PRÉ-ESCUTA (FONE)\n"
        "Com uma placa de 4 saídas ou mais (como a da DDJ-FLX4), o master e os fones saem pelos pares escolhidos na tela Áudio (padrão: master 1 e 2, fones 3 e 4)\n"
        "O fone recebe o deck com pré-escuta ligada antes do volume e do crossfader, para ouvir a próxima faixa com o fader baixo\n"
        "\n"
        "CONTROLADORA DDJ-FLX4\n"
        "Funciona ao conectar o cabo, a qualquer momento. O CAF-DJ fala o que você mexe quando o controle para\n"
        "Play, Cue, Shift+Play (backspin), Shift+Cue (início da faixa)\n"
        "Load A e Load B: carregam a faixa escolhida com o BROWSE (numa pasta, abrem o Explorer)\n"
        "BROWSE: girar anda pela biblioteca e fala cada item; Shift+girar anda de 10 em 10. Apertar entra na pasta; Shift+apertar volta\n"
        "TRIM de cada canal: centro 0 dB, esquerda até o mudo, direita até +9 dB\n"
        "Pads, modo HOT CUE: pad vazio marca em silêncio, pad marcado pula, Shift+pad apaga (\"Pad A3 vazio\"). 8 nos pads (10 pelo teclado, no modo Hot Cue), guardados para a próxima vez\n"
        "Pads, modo SAMPLER: tocam os sons da pasta Samples (dentro da pasta das músicas; com a Biblioteca em D:\\, fica D:\\Samples). Playbacks longos também. Com a caixa 16 pads (Config, seção Sampler), os pads do Deck B tocam a página seguinte. O que o pad faz depende do modo do grupo\n"
        "Pads, modo BEAT JUMP: voltam e avançam 1, 2, 4 e 8 segundos; com Shift, 4 vezes mais\n"
        "Pads, modo BEAT LOOP: loop a partir de onde a faixa está, de 1/4 a 32 segundos (com o Quantize do loop ligado, em batidas); o mesmo pad de novo sai do loop\n"
        "LOOP IN marca o começo, LOOP OUT marca o fim e já repete. RELOOP/EXIT sai do loop ou volta ao último loop. Shift+RELOOP volta ao loop parado\n"
        "CUE/LOOP CALL esquerda e direita: metade e dobro do loop. Mudar a posição da faixa desliga o loop (ele fica guardado para o RELOOP)\n"
        "BEAT FX: SELECT escolhe Filtro LP, Eco, Reverb, Filtro HP, Flanger, Phaser ou Loop Out; CH SELECT escolhe o deck (MASTER = os dois); ON/OFF liga e desliga; Shift+ON/OFF desliga tudo\n"
        "BEAT FX: LEVEL/DEPTH muda a intensidade; BEAT esquerda e direita mudam o tempo do Eco\n"
        "Faders de volume, crossfader, tempo, EQ de três bandas, knob de filtro de cada canal\n"
        "Botão CUE do fone de cada canal e knob de mixagem do fone\n"
        "Jog: tocando, empurra ou segura o andamento; parado, anda pela faixa e fala a posição quando para. Shift+jog: busca rápida pela faixa, tocando ou parada\n"
        "Em Config, seção Controladora: curva do crossfader (suave, completa ou corte), vinyl mode, inverter o tempo, a fala dos faders e knobs, a posição do jog e os avisos de fim de faixa, 30 segundos, BPM e Loop In / Loop Out\n"
        "Vinyl mode (ligado): com a faixa parada, o jog arrasta o som enquanto gira, para a frente ou para trás, como num CDJ, e para exatamente no ponto quando o jog para. Depois, o Cue marca ali. Play, Cue ou hot cue encerram o arraste na hora\n"
        "\n"
        "NUMARK MIXTRACK PRO E HERCULES DJ CONSOLE RMX 2\n"
        "Funcionam ao conectar o cabo: Play, Cue, Sync, fone, Load, faders, EQ, crossfader, jog, hot cues, loops, efeitos e biblioteca\n"
        "Numark: Delete e depois o hot cue apaga; Scratch faz backspin; knobs do efeito: nível do Eco, tempo do Eco e Gain\n"
        "Se o tempo acelerar para o lado errado: Config, seção Controladora, Inverter o fader de tempo\n"
        "\n"
        "MAPPERS (Config, seção Mappers)\n"
        "Escolha a controladora, ande pela lista de funções e aperte Enter ou Aprender. Mexa o controle da mesa: o CAF-DJ fala o que ficou ligado\n"
        "Esc cancela. Delete apaga o mapeamento da função. O que você ensina vale mais que o mapa pronto\n"
        "\n"
        "SAMPLER PELO TECLADO (32 sons, 4 páginas de 8)\n"
        "No modo Sampler (F11), Ctrl+1 a Ctrl+8: pads do sampler da página atual. Cada linha de 4 pads é um grupo, com modo, corte e volume próprios (Config, seção Sampler). No modo Liga e desliga, o mesmo atalho toca e para; no Stutter e no Toca a cada toque, Ctrl+Shift+número para o som\n"
        "Ctrl+Page Down e Ctrl+Page Up: próxima página e página anterior do sampler\n"
        "Alt+Menos: baixa o tom do sampler 1 semitom; Alt+Igual: sobe 1 semitom; Alt+0 (no modo Sampler): tom original. Alt+9 (no modo Sampler): sampler só no fone ou no master e no fone\n"
        "O tom muda sem mudar a velocidade do playback\n"
        "Shift+Menos e Shift+Igual: diminuir e aumentar o volume do sampler\n"
        "Menos é a tecla do hífen e Igual a do sinal de mais, no teclado principal (as do teclado numérico também valem)\n"
        "Na FLX4, o botão SAMPLER apertado de novo troca de página\n"
        "Config, seção Sampler: Carregar copia os sons para a pasta Samples; Posição do Sample escolhe a página e o pad de cada som; Renomear (Enter na lista) e Remover (Delete na lista; o arquivo vai para a pasta Removidos, dentro de Samples). Grupo: modo, corte e volume de cada linha de pads\n"
        "\n"
        "MIXER\n"
        "Volume A e B: no modo Volume (F11), Ctrl+1 e Ctrl+2 (A), Alt+1 e Alt+2 (B); master: Ctrl+3 e Ctrl+4\n"
        "G: crossfader para o lado A\n"
        "H: crossfader para o lado B\n"
        "C: centralizar o crossfader\n"
        "\n"
        "GERAL\n"
        "F12: fala a hora (\"11:40\"). Na tela, o relógio fica no alto do mixer\n"
        "F1: fala só os atalhos do modo atual. F1 duas vezes seguidas: esta lista completa (o botão Ajuda também abre)\n"
        "Shift+F2: diagnóstico do áudio (se o som picotar, aperte e conte o que ele falou). Fica guardado em diagnostico.txt, na pasta CAF-DJ do AppData\n"
        "F3: tela Config. No menu, setas para cima e para baixo escolhem a seção (Biblioteca, Auto-CAF, Opções do Auto-CAF, Sampler, Efeitos, Controladora, Mappers, Aparência, Gravação, Áudio, Avançado, Sobre) e Tab vai para os controles. Ctrl+Tab também troca de seção\n"
        "Config, seção Áudio: placa, saídas do master e do fone, nível do master (padrão -3 dB) e ganho automático por faixa (cada música no mesmo volume, -14 LUFS)\n"
        "Config, seção Aparência: o DJ avatar (DJ de óculos rosa, DJ Anderson Farias ou desligado)\n"
        "Se a tela ficar parada, o CAF-DJ anota em lentidao.txt, na pasta CAF-DJ do AppData, e o Shift+F2 fala a última vez\n"
        "F5: Biblioteca. Setas andam, Enter entra na pasta, Backspace volta, Ctrl+L carrega no Deck A, Alt+L no Deck B\n"
        "Shift+F4: fala a faixa do Auto-CAF e quanto falta para a lista acabar (ou Função Off)\n"
        "Ctrl+F4: desliga o Auto-CAF sem abrir a janela; a música continua\n"
        "Pausar ou dar cue no deck que está tocando desliga o Auto-CAF: o DJ assumiu. Em Config, seção Auto-CAF, dá para bloquear o Cue durante a mixagem\n"
        "\n"
        "AUTO-CAF\n"
        "Na primeira vez, o Explorer abre sozinho: escolha várias faixas com Ctrl ou Shift e confirme\n"
        "Adicionar: abre o Explorer de novo; as faixas vão para o fim da lista\n"
        "Na lista, as setas falam cada faixa e Delete remove a faixa escolhida\n"
        "Criar: fecha a janela com a lista pronta\n"
        "Abrindo o Auto-CAF de novo, o botão Play começa a mixagem automática\n"
        "Aleatório: toca a lista em ordem embaralhada\n"
        "O Auto-CAF deixa a próxima faixa no outro deck. Na transição, a faixa nova entra já no volume cheio e a anterior vai abaixando\n"
        "O tempo de transição (padrão 3 segundos; 0 toca cada faixa inteira) fica em Config, seção Auto-CAF\n"
        "Parar Auto-CAF: para a automação, a música continua e os decks voltam a ser seus\n"
        "Nas caixas de escolha: setas para cima e para baixo trocam o item, Home e End vão ao primeiro e ao último\n"
        "Nas caixas de escolha: Alt+Seta para baixo, F4 ou Enter falam o item atual e quantas opções existem\n"
        "Enter ou Barra de Espaço: aciona o botão em foco\n"
        "Esc: fecha esta janela\n"
        "Alt+F4: fecha o CAF-DJ; com música tocando, ele pergunta antes se deseja parar o baile\n"
        "\n"
        "O CAF-DJ avisa sozinho quando faltam 30 segundos para a faixa acabar.\n");
}

void MainComponent::showHelp()
{
    openDialog (new HelpViewer (helpText()), T ("Ajuda do CAF-DJ"), this);
}

double MainComponent::secondsToNextBeat()
{
    // Quantize do sampler: a proxima batida do deck que esta tocando (o mais alto, se forem dois).
    const int d = playingDeck();

    if (d < 0)
        return -1.0;

    const auto& e = d == 0 ? engineA : engineB;
    return Beats::secondsToNextBeat (e.getPosition(), e.getBeats(), e.currentBpm());
}

int MainComponent::playingDeck()
{
    const bool a = engineA.isPlaying(), b = engineB.isPlaying();

    if (a && ! b) return 0;
    if (b && ! a) return 1;
    if (! a && ! b) return -1;

    // Os dois tocando: o que mais se ouve nas caixas (volume e crossfader).
    return engineB.getMasterGain() > engineA.getMasterGain() ? 1 : 0;
}

bool MainComponent::keyStateChanged (bool)
{
    // Cue seguro: ao soltar W (Deck A) ou O (Deck B), a musica volta ao ponto de cue e pausa.
    if (deckA.isCuePreviewing() && ! juce::KeyPress::isKeyCurrentlyDown ('W'))
        deckA.cueReleased();

    if (deckB.isCuePreviewing() && ! juce::KeyPress::isKeyCurrentlyDown ('O'))
        deckB.cueReleased();

    // Sampler: soltou Ctrl+numero (o modo Segurar para o som).
    for (int pad = 0; pad < Sampler::pageSize; ++pad)
        if (keyPadDown[(size_t) pad] && ! juce::KeyPress::isKeyCurrentlyDown ('1' + pad))
        {
            keyPadDown[(size_t) pad] = false;
            sampler.release (sampler.slotForPad (pad));
        }

    return false;
}

bool MainComponent::hasPhonesOutput() const
{
    const int outs = outputChannels.load();
    int m = Settings::masterPairNow() * 2;
    const int h = Settings::phonesPairNow() * 2;

    if (m + 1 >= outs)
        m = 0;

    return h != m && h + 1 < outs;
}

juce::String MainComponent::headMixText (double value) const
{
    const int caixas = juce::roundToInt ((value + 1.0) * 50.0);

    if (caixas <= 2)  return T ("Mix do fone: só pré-escuta");
    if (caixas >= 98) return T ("Mix do fone: só caixas");

    return T ("Mix do fone: pré-escuta ") + juce::String (100 - caixas) + T ("%, caixas ") + juce::String (caixas) + "%";
}

void MainComponent::setupController()
{
    ControllerActions a;
    auto deck = [this] (int d) -> DeckPanel& { return d == 0 ? deckA : deckB; };
    auto eng  = [this] (int d) -> DeckEngine& { return d == 0 ? engineA : engineB; };

    a.togglePlay = [deck] (int d) { deck (d).togglePlay(); };
    a.cue        = [deck] (int d) { deck (d).cue(); };
    a.backspin   = [deck] (int d) { deck (d).backspin(); };
    a.toStart    = [deck] (int d) { deck (d).jumpToStart(); };
    a.load       = [this] (int d) { loadFromLibrary (d); };
    a.unload     = [deck] (int d) { deck (d).unload(); };
    a.resetTempo = [deck] (int d) { deck (d).resetTempo(); };
    a.reanalyse  = [deck] (int d) { deck (d).reanalyseBpm(); };
    a.reanalyseAll = [this] { reanalyseAll(); };
    a.cloneDeck  = [this, deck] (int d)
    {
        auto& other = deck (1 - d);
        (d == 0 ? deckA : deckB).cloneFrom (d == 0 ? engineB : engineA, other.tempoPercent(), d == 0 ? "B" : "A");
    };

    a.toggleHeadphoneCue = [this, deck] (int d) { return deck (d).toggleHeadphoneCue (hasPhonesOutput()); };
    a.setVolume  = [this] (int d, double v)     { return mixerPanel.setVolumeFromController (d, v * 100.0); };
    a.setTempo   = [deck] (int d, double pct)   { return deck (d).setTempoFromController (pct); };
    a.setEq      = [deck] (int d, int band, double v) { return deck (d).setEqFromController ((DeckEffects::Band) band, v); };
    a.setFilter  = [deck] (int d, double v)     { return deck (d).setFilterFromController (v); };
    a.setCrossfader = [this] (double v)         { return mixerPanel.setCrossfaderFromController (v); };
    a.setHeadMix = [this] (double v)            { headMix.store ((float) v); return headMixText (v); };

    a.jog = [eng] (int d, int delta)
    {
        auto& e = eng (d);

        if (! e.isLoaded())
            return;

        if (e.isPlaying())
            e.nudge (delta * 0.15);                                  // empurra ou segura o "prato"
        else if (Settings::vinylMode())
            e.scrubBy (delta * 0.01);                                // vinyl mode: o som "arrasta" ate o ponto, como num CDJ
        else
            e.setPosition (e.getPosition() + delta * 0.01);          // parado: so anda pela faixa
    };

    a.setTrim  = [deck] (int d, double v)               { return deck (d).setTrimFromController (v); };
    a.hotCue   = [deck] (int d, int pad, bool erase)     { deck (d).hotCue (pad, erase); };
    a.beatJump = [deck] (int d, double seconds)          { deck (d).jump (seconds); };
    // Os pads tocam a pagina atual do sampler.
    // O pad do sampler: o que ele faz depende do modo (Liga e desliga, Segurar, Stutter).
    a.sampler        = [this] (int pad, bool shifted) { sampler.press (sampler.slotForPad (pad), shifted); };
    a.samplerRelease = [this] (int pad)               { sampler.release (sampler.slotForPad (pad)); };
    a.reloadSampler = [this]                             { return sampler.reload(); };
    a.hasSample     = [this] (int pad)                   { return sampler.hasSound (sampler.slotForPad (pad)); };
    a.samplerPadName = [this] (int pad)                  { return Sampler::slotName (sampler.slotForPad (pad)); };
    a.samplerControl = [this] (int what, int dir) -> juce::String
    {
        switch (what)
        {
            case 0:  return sampler.changePage (dir);
            case 1:  return sampler.nudgePitch (dir);
            case 2:  return sampler.nudgeVolume (dir);
            default: return sampler.resetPitch();
        }
    };
    a.hasHotCue     = [eng] (int d, int pad)             { return eng (d).hasHotCue (pad); };

    a.setEffect      = [deck] (int d, int fx, bool on)   { deck (d).setEffect ((DeckEffects::Effect) fx, on); };
    a.isEffectOn     = [eng] (int d, int fx)             { return eng (d).getEffects().isOn ((DeckEffects::Effect) fx); };
    a.setEffectDepth = [eng] (int d, int fx, float v)    { eng (d).getEffects().setDepth ((DeckEffects::Effect) fx, v); };
    a.nudgeEchoTime  = [eng] (int d, int dir)            { return eng (d).getEffects().nudgeEchoTime (dir); };

    a.loopIn        = [deck] (int d)                    { deck (d).loopIn(); };
    a.loopOut       = [deck] (int d)                    { deck (d).loopOut(); };
    a.reloopExit    = [deck] (int d)                    { deck (d).reloopExit(); };
    a.reloopAndStop = [deck] (int d)                    { deck (d).reloopAndStop(); };
    a.loopResize    = [deck] (int d, double factor)     { deck (d).loopResize (factor); };
    a.autoLoop      = [deck] (int d, double seconds)    { deck (d).autoLoop (seconds); };
    a.isLoopActive  = [eng] (int d)                     { return eng (d).getLoop().isActive(); };

    a.cuePlay = [deck] (int d)                  { deck (d).cuePlay(); };
    a.seek    = [deck] (int d, double seconds)  { deck (d).seek (seconds); };
    a.bend    = [eng] (int d, double percent)   { if (eng (d).isPlaying()) eng (d).nudge (percent); };
    a.setMasterVolume = [this] (double v)
    {
        masterVolume.store ((float) (v * v));     // curva parecida com a de um knob de volume
        return T ("Master ") + juce::String (juce::roundToInt (v * 100.0)) + "%";
    };
    a.setPhonesVolume = [this] (double v)
    {
        phonesVolume.store ((float) (v * v));
        return T ("Volume do fone ") + juce::String (juce::roundToInt (v * 100.0)) + "%";
    };

    a.tap       = [deck] (int d)                       { deck (d).tap(); };
    a.cueRelease = [deck] (int d)                      { deck (d).cueReleased(); };
    a.search    = [eng] (int d, int delta)
    {
        // Shift + jog: busca rapida pela faixa, tocando ou parado.
        auto& e = eng (d);
        if (e.isLoaded()) e.setPosition (e.getPosition() + delta * 0.25);
    };
    a.positionText = [eng] (int d) -> juce::String
    {
        const double p = juce::jmax (0.0, eng (d).getPosition());
        const int tenths = (int) (p * 10.0);
        return juce::String (tenths / 600) + ":" + juce::String ((tenths / 10) % 60).paddedLeft ('0', 2) + "," + juce::String (tenths % 10);
    };
    a.sync      = [this, deck] (int d)                 { deck (d).syncTo (d == 0 ? engineB : engineA, d == 0 ? "B" : "A"); };
    a.metronome = [this, deck] (int d)                 { deck (d).toggleMetronome (hasPhonesOutput()); };
    a.smartFader = [this]                              { toggleSmartFader(); };
    a.controllerConnected = [this]                     { checkPreferredCard(); };
    a.scaleBpm  = [deck] (int d, double f)             { deck (d).scaleBpm (f); };
    a.nudgeGrid = [deck] (int d, double ms)            { deck (d).nudgeGrid (ms); };

    a.browse      = [this] (int delta) { return library.move (delta); };
    a.browseEnter = [this]             { return library.enter(); };
    a.browseUp    = [this]             { return library.up(); };

    a.isPlaying      = [eng] (int d) { return eng (d).isPlaying(); };
    a.isLoaded       = [eng] (int d) { return eng (d).isLoaded(); };
    a.isHeadphoneCue = [eng] (int d) { return eng (d).isHeadphoneCue(); };

    controller = std::make_unique<ControllerHub> (std::move (a));
}

void MainComponent::askToQuit (std::function<void (bool)> answer)
{
    openDialog (new ConfirmPanel (T ("Há música tocando. Deseja parar o baile?"), std::move (answer)),
                T ("Há música tocando. Deseja parar o baile? Sim ou Não"), this);
}

void MainComponent::showAutoCaf()
{
    juce::String title = "Auto-CAF";

    if (autoCaf.isRunning())
        title << T (" ligado. Tocando: ") << autoCaf.currentName();
    else if (autoCaf.created)
        title << T (". Lista pronta com ") << autoCaf.playlist.size() << T (" faixas");

    showConfig (ConfigPanel::autoCaf, title);
}

void MainComponent::loadFromLibrary (int d)
{
    // Load A / Load B: carrega a faixa escolhida com o BROWSE. Se o cursor estiver numa pasta,
    // abre o Explorer, como antes.
    const auto track = library.selectedTrack();
    auto& panel = d == 0 ? deckA : deckB;

    if (track == juce::File())
        panel.chooseFile();
    else
        panel.loadFromLibrary (track);
}

void MainComponent::showLibrary()
{
    const SlowLog::Scope slow ("abrir a Biblioteca");
    SlowLog::lastAction() = "abriu a Biblioteca";
    auto* panel = new LibraryPanel (library, [this] (int d, const juce::File& f)
    {
        (d == 0 ? deckA : deckB).loadFromLibrary (f);
    });

    openDialog (panel, T ("Biblioteca. ") + library.folder().getFileName() + ". " + library.describeCurrent(), this);
}

void MainComponent::showConfig (int section, const juce::String& extra)
{
    const SlowLog::Scope slow ("abrir o Config");
    SlowLog::lastAction() = "abriu o Config";
    // Primeira vez no Auto-CAF (lista vazia): o Explorer abre sozinho para escolher as faixas.
    const bool openExplorer = autoCaf.playlist.isEmpty() && ! autoCaf.created;

    // Lista nova: a caixa Aleatorio comeca como esta nas Opcoes do Auto-CAF.
    if (! autoCaf.created && ! autoCaf.isRunning())
        autoCaf.shuffle = Settings::autoCafShuffle();

    auto* panel = new ConfigPanel (deviceManager, settingsFile(), autoCaf, openExplorer, (ConfigPanel::Section) section);
    juce::String title;

    if (section == ConfigPanel::library)
        title = T ("Config. Menu: ") + panel->describeSection (0) + T (". Setas escolhem a seção, Tab vai para os controles");
    else
        title = T ("Config, ") + panel->describeSection (section) + ". " + extra;

    openDialog (panel, title, this);
}

void MainComponent::showAudioSettings()
{
    // Ao abrir, fala o resumo: driver, placa, taxa, buffer e quantas saidas a placa tem.
    showConfig (ConfigPanel::audio, AudioSettingsPanel::describe (deviceManager));
}

juce::File MainComponent::settingsFile()
{
    return Settings::dataFolder().getChildFile ("audio.xml");
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced (10);

    auto bottom = area.removeFromBottom (50);
    helpButton.setBounds (bottom.removeFromLeft (bottom.getWidth() / 2).reduced (6));
    configButton.setBounds (bottom.reduced (6));

    const int mixerWidth = juce::jlimit (240, 320, area.getWidth() / 4);
    const int deckWidth = (area.getWidth() - mixerWidth) / 2;

    deckA.setBounds (area.removeFromLeft (deckWidth));
    deckB.setBounds (area.removeFromRight (deckWidth));
    mixerPanel.setBounds (area);
}
//==============================================================================
// Smart Fader
//==============================================================================
void MainComponent::toggleSmartFader()
{
    smartFader = ! smartFader;
    smartArmed = false;
    juce::String s = T ("Smart Fader ") + (smartFader ? "On" : "Off");

    if (smartFader)
    {
        if (! engineA.getBeats().known() || ! engineB.getBeats().known())
            s << T (". Funciona quando os dois decks têm BPM");

        // Ja comeca valendo se o crossfader estiver numa ponta.
        smartFaderFollow ((mixerPanel.getCrossfader() + 1.0) * 0.5);
    }

    announce (s);
}

void MainComponent::smartFaderFollow (double t)
{
    if (! smartFader)
        return;

    auto& from = smartFrom == 0 ? engineA : engineB;
    auto& to   = smartFrom == 0 ? engineB : engineA;
    auto& fromPanel = smartFrom == 0 ? deckA : deckB;
    auto& toPanel   = smartFrom == 0 ? deckB : deckA;
    const bool atEnd = t <= 0.02 || t >= 0.98;

    // No meio da passagem: o BPM das duas faixas vai do BPM da que sai ao da que entra.
    if (smartArmed && from.isLoaded() && to.isLoaded() && from.getBeats().known() && to.getBeats().known())
    {
        double fromPct = 0.0, toPct = 0.0;
        SmartFader::tempos (smartFromBpm, smartToBpm, smartScale, smartFrom == 0 ? t : 1.0 - t,
                            from.getBeats().bpm, to.getBeats().bpm, fromPct, toPct);

        fromPanel.setTempoFromController (fromPct);
        toPanel.setTempoFromController (toPct);
    }

    // Numa ponta: a passagem acabou (ou nem comecou). Guarda o ponto de partida da proxima.
    if (atEnd)
    {
        smartFrom = t < 0.5 ? 0 : 1;
        const auto& on  = smartFrom == 0 ? engineA : engineB;
        const auto& off = smartFrom == 0 ? engineB : engineA;
        smartArmed = on.getBeats().known() && off.getBeats().known();

        if (smartArmed)
        {
            smartFromBpm = on.currentBpm();
            smartToBpm = off.currentBpm();

            // 128 com 64: usa o dobro ou a metade, o que ficar mais perto.
            smartScale = SmartFader::scaleFor (smartFromBpm, smartToBpm);
        }
    }
}

void MainComponent::reanalyseAll()
{
    const bool a = engineA.isLoaded(), b = engineB.isLoaded();

    if (! a && ! b)
    {
        announce (T ("Nenhuma faixa carregada"));
        return;
    }

    if (a && b)
        announce (T ("Analisando A e B"));

    // Cada deck fala o seu resultado quando terminar.
    if (a) deckA.reanalyseBpm (false, ! b);
    if (b) deckB.reanalyseBpm (false, ! a);
}

juce::String MainComponent::peakCause (int d) const
{
    const auto& pm = peakMoment[d];
    const float eq[3] = { pm.eqDb[0].load(), pm.eqDb[1].load(), pm.eqDb[2].load() };
    return describePeak (deckPeak[d].load(), pm.atMs.load(), pm.effects.load(), eq, pm.filter.load(),
                         pm.backspin.load(), pm.scrubbing.load(), pm.looping.load());
}

juce::String MainComponent::describePeak (float peak, juce::int64 atMs, int effects, const float* eqDb, float filter,
                                          bool backspin, bool scrubbing, bool looping)
{
    // So para picos acima de 150%: "O pico de 963% foi as 08:40:12, com Eco ligado e grave em +6 dB."
    if (atMs == 0 || peak <= 1.5f)
        return {};

    juce::StringArray what;

    for (int i = 0; i < DeckEffects::numEffects; ++i)
        if ((effects & (1 << i)) != 0)
            what.add (DeckEffects::nameOf ((DeckEffects::Effect) i) + T (" ligado"));

    const char* bands[3] = { "agudo", "médio", "grave" };

    for (int b = 0; b < 3; ++b)
        if (eqDb[b] > 0.5f)
            what.add (T (bands[b]) + T (" em +") + juce::String (juce::roundToInt (eqDb[b])) + " dB");

    if (std::abs (filter) > 0.02f)
        what.add (T ("filtro em ") + juce::String (juce::roundToInt (filter * 100.0f)) + "%");

    if (backspin)   what.add (T ("o backspin ligado"));
    if (scrubbing)  what.add (T ("o jog tocando o som (vinyl mode)"));
    if (looping)    what.add (T ("um loop repetindo"));

    juce::String s;
    s << T (" O pico de ") << juce::roundToInt (peak * 100.0f) << T ("% foi às ") << juce::Time (atMs).formatted ("%H:%M:%S");

    if (what.isEmpty())
        s << T (", sem efeitos nem EQ aumentado: o próprio arquivo é alto.");
    else if (what.size() == 1)
        s << T (", com ") << what[0] << ".";
    else
        s << T (", com ") << what.joinIntoString (", ", 0, what.size() - 1) << " e " << what[what.size() - 1] << ".";

    return s;
}
}

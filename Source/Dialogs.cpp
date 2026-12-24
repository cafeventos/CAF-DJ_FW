#include "Tema.h"
#include "Watchdog.h"
#include "NvdaInfo.h"
#include "NvdaVoice.h"
#include "Version.h"
#include "SlowLog.h"
#include "Lang.h"
#include "Dialogs.h"
#include "Suporte.h"
#include "Traducoes.h"
#include "TranslationEditor.h"
#include "Loudness.h"
#include "Speech.h"
#include "Theme.h"
#include "Settings.h"
#include "DeckEffects.h"
#include "Controller.h"
#include "MixerPanel.h"
#include "AudioMemory.h"
#include "Platform.h"
#include "AutoCafPanel.h"
#include "Interface.h"
#include "Stems.h"
#include "Queda.h"
#include "CaixaArquivo.h"

namespace cafdj
{
void closeParentDialog (juce::Component& c)
{
    if (auto* dw = c.findParentComponentOfClass<juce::DialogWindow>())
        dw->exitModalState (0);
}

namespace
{
    juce::String decimal (double v, int places)
    {
        return juce::String (v, places).replaceCharacter ('.', ',');
    }

    juce::String pairText (int pair)
    {
        return tr (Txt::ChannelPair, pair * 2 + 1, pair * 2 + 2);
    }

    juce::String channelsText (int outs)
    {
        int m = Settings::masterPair();
        const int h = Settings::phonesPair();

        if (m * 2 + 1 >= outs)
            m = 0;

        if (h != m && h * 2 + 1 < outs)
            return tr (Txt::OutputsMasterPhones, outs, pairText (m), pairText (h));

        return tr (outs < 4 ? Txt::OutputsNoPhones : Txt::OutputsPhonesOff, outs, pairText (m));
    }

    juce::String bufferText (int samples, double rate)
    {
        juce::String s = tr (Txt::BufferSamples, samples);

        if (rate > 0)
            s << " (" << decimal (samples * 1000.0 / rate, 1) << " ms)";

        return s;
    }
}

//==============================================================================
AudioSettingsPanel::AudioSettingsPanel (juce::AudioDeviceManager& manager, juce::File settingsFile)
    : dm (manager), file (std::move (settingsFile))
{
    setTitle (tr (Txt::Audio));
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);

    auto setupBox = [this] (CafSelector& box, juce::Label& label, const juce::String& name)
    {
        label.setText (name, juce::dontSendNotification);
        label.attachToComponent (&box, true);
        label.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (label);

        box.setTitle (name);
        addAndMakeVisible (box);
    };

    setupBox (typeBox,   typeLabel,   tr (Txt::TipoDriver));
    setupBox (deviceBox, deviceLabel, tr (Txt::Placa));
    setupBox (masterBox, masterLabel, tr (Txt::Master));
    setupBox (phonesBox, phonesLabel, tr (Txt::Fones));
    setupBox (rateBox,   rateLabel,   tr (Txt::TaxaAmostragem));
    setupBox (bufferBox, bufferLabel, tr (Txt::BufferLatencia));
    setupBox (levelBox,  levelLabel,  tr (Txt::NivelMaster));

    // Volume (nao e efeito): nivel do master e ganho automatico por faixa.
    levelBox.setHelpText (tr (Txt::FolgaVolumeFisicoControladora));
    levelBox.setOptions ({ "0 dB", "-3 dB", "-6 dB", "-9 dB", "-12 dB" }, juce::jlimit (0, 4, -Settings::masterLevelDb() / 3));
    levelBox.onChange = [this]
    {
        const int db = -3 * levelBox.getSelectedIndex();
        Settings::setMasterLevelDb (db);
        Loudness::setMasterLevelDb (db);
        announce (levelBox.choiceText());
    };

    autoGainBox.setButtonText (tr (Txt::GanhoAutomaticoDeixarTodasFaixas));
    autoGainBox.setHelpText (tr (Txt::MedeVolumeMedioCadaFaixa));
    autoGainBox.setToggleState (Settings::autoGain(), juce::dontSendNotification);
    autoGainBox.onClick = [this]
    {
        Settings::setAutoGain (autoGainBox.getToggleState());
        Loudness::setEnabled (autoGainBox.getToggleState());
    };
    addAndMakeVisible (autoGainBox);

    // Master em mono: vale na hora (a thread de audio le o valor a cada bloco).
    monoBox.setButtonText (tr (Txt::MasterMonoBox));
    monoBox.setHelpText (tr (Txt::MasterMonoHint));
    monoBox.setToggleState (Settings::masterMono(), juce::dontSendNotification);
    monoBox.onClick = [this]
    {
        Settings::setMasterMono (monoBox.getToggleState());
        announce (tr (monoBox.getToggleState() ? Txt::MasterMonoOn : Txt::MasterMonoOff));
    };
    addAndMakeVisible (monoBox);

    typeBox.onChange   = [this] { announce (typeBox.choiceText());   schedule ([this] { typeChosen(); }); };
    deviceBox.onChange = [this] { announce (deviceBox.choiceText()); schedule ([this] { deviceChosen(); }); };
    rateBox.onChange   = [this] { announce (rateBox.choiceText());   schedule ([this] { rateChosen(); }); };
    // Master e Fones so mudam o caminho do som: valem na hora, sem reabrir a placa.
    // Mesmo par nos dois: avisa na hora que o fone ficou desligado.
    auto samePairWarning = [this]
    {
        return masterBox.getSelectedIndex() == phonesBox.getSelectedIndex()
                   ? tr (Txt::SamePairWarning) : juce::String();
    };
    masterBox.onChange = [this, samePairWarning] { routingChosen(); announce (masterBox.choiceText() + samePairWarning()); };
    phonesBox.onChange = [this, samePairWarning] { routingChosen(); announce (phonesBox.choiceText() + samePairWarning()); };
    bufferBox.onChange = [this] { announce (bufferBox.choiceText()); schedule ([this] { bufferChosen(); }); };

    for (auto* box : { &typeBox, &deviceBox, &rateBox, &bufferBox })
        box->onFocusLost = [this] { applyPending(); };

    infoLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (infoLabel);

    testButton.setButtonText (tr (Txt::TestarSom));
    testButton.onClick = [this]
    {
        dm.playTestSound();
        announce (tr (Txt::TocandoSomTeste));
    };
    addAndMakeVisible (testButton);

    defaultButton.setButtonText (tr (Txt::Default));
    defaultButton.setHelpText (tr (Txt::RestauraConfiguracoesPadraoWindows));
    defaultButton.onClick = [this] { restoreDefaults(); };
    addAndMakeVisible (defaultButton);

    closeButton.setButtonText (tr (Txt::Apply));
    closeButton.getProperties().set ("principal", true);
    closeButton.onClick = [this] { closeParentDialog (*this); };
    addAndMakeVisible (closeButton);

    int order = 1;

    for (juce::Component* c : std::initializer_list<juce::Component*> { &typeBox, &deviceBox, &masterBox, &phonesBox, &rateBox,
                                                                        &bufferBox, &levelBox, &autoGainBox, &monoBox, &testButton, &defaultButton,
                                                                        &closeButton })
        c->setExplicitFocusOrder (order++);

    for (auto* b : { &testButton, &defaultButton, &closeButton })
    {
        b->setColour (juce::TextButton::buttonColourId, Tema::botao);
        b->setColour (juce::TextButton::textColourOffId, Tema::gelo);
    }

    refresh();
    setSize (640, 592);
}

AudioSettingsPanel::~AudioSettingsPanel()
{
    applyPending();
    save();
}

void AudioSettingsPanel::schedule (std::function<void()> apply)
{
    // A escolha so vale quando o foco sai da caixa (Tab) ou o Config fecha (0.80, pedido do DJ em 11/12).
    // Antes valia 0,6 s depois da ultima seta: andar pela lista reabria a placa de som a cada parada, e o
    // Windows segurava a janela por segundos (notebook do DJ, 11/12 05:51: 3,7 s). Foi assim tambem que um
    // voluntario caiu no Voicemeeter sem querer (05/12).
    pendingApply = std::move (apply);
}

void AudioSettingsPanel::applyPending()
{
    stopTimer();

    if (pendingApply == nullptr)
        return;

    auto apply = std::move (pendingApply);
    pendingApply = nullptr;

    // Reabrir a placa de som pode levar um instante: mostra a ampulheta.
    juce::MouseCursor::showWaitCursor();
    apply();
    juce::MouseCursor::hideWaitCursor();
}

void AudioSettingsPanel::save()
{
    if (auto xml = dm.createStateXml())
    {
        file.getParentDirectory().createDirectory();
        xml->writeTo (file);
    }

    // A memoria das placas NAO e gravada aqui: fechar o Config nao e escolher a placa atual.
    // (Era isso que fazia o CAF-DJ "preferir" o falante do notebook a placa da Mixtrack.)
}

void AudioSettingsPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (! updating)
        refresh();
}

void AudioSettingsPanel::refresh()
{
    const juce::ScopedValueSetter<bool> guard (updating, true);

    // Tipos de driver
    juce::StringArray typeNames;
    int typeIndex = 0;
    const auto& types = dm.getAvailableDeviceTypes();

    for (int i = 0; i < types.size(); ++i)
    {
        typeNames.add (types[i]->getTypeName());

        if (types[i]->getTypeName() == dm.getCurrentAudioDeviceType())
            typeIndex = i;
    }

    typeBox.setOptions (typeNames, typeIndex);

    // Saidas
    juce::AudioDeviceManager::AudioDeviceSetup setup;
    dm.getAudioDeviceSetup (setup);
    juce::StringArray deviceNames;

    if (auto* type = dm.getCurrentDeviceTypeObject())
        deviceNames = type->getDeviceNames (false);

    deviceBox.setOptions (deviceNames, juce::jmax (0, deviceNames.indexOf (setup.outputDeviceName)));

    // Pares de saidas da placa: "1 e 2", "3 e 4"...
    juce::StringArray pairs;
    const int numPairs = juce::jmax (1, outputCount (dm) / 2);

    for (int i = 0; i < numPairs; ++i)
        pairs.add (pairText (i));

    masterBox.setOptions (pairs, juce::jlimit (0, numPairs - 1, Settings::masterPair()));
    phonesBox.setOptions (pairs, juce::jlimit (0, numPairs - 1, Settings::phonesPair()));

    // Taxa e buffer
    rates.clear();
    buffers.clear();
    juce::StringArray rateNames, bufferNames;
    int rateIndex = 0, bufferIndex = 0;

    if (auto* device = dm.getCurrentAudioDevice())
    {
        rates = device->getAvailableSampleRates();
        const double currentRate = device->getCurrentSampleRate();

        for (int i = 0; i < rates.size(); ++i)
        {
            rateNames.add (juce::String (juce::roundToInt (rates[i])) + " Hz");

            if (std::abs (rates[i] - currentRate) < 1.0)
                rateIndex = i;
        }

        buffers = device->getAvailableBufferSizes();

        for (int i = 0; i < buffers.size(); ++i)
        {
            bufferNames.add (bufferText (buffers[i], currentRate));

            if (buffers[i] == device->getCurrentBufferSizeSamples())
                bufferIndex = i;
        }

        const double latencyMs = (device->getOutputLatencyInSamples() + device->getCurrentBufferSizeSamples())
                                     * 1000.0 / juce::jmax (1.0, currentRate);
        const int outs = device->getActiveOutputChannels().countNumberOfSetBits();
        infoLabel.setText (tr (Txt::LatencyInfo, decimal (latencyMs, 1), channelsText (outs)),
                           juce::dontSendNotification);
        infoLabel.setColour (juce::Label::textColourId, Tema::nevoa);
    }
    else
    {
        // Sem saida de audio o CAF-DJ nao toca nada: isto nao e uma explicacao, e um aviso, e
        // amarelo no programa inteiro quer dizer atencao.
        infoLabel.setText (tr (Txt::NenhumaSaidaAudioAtiva), juce::dontSendNotification);
        infoLabel.setColour (juce::Label::textColourId, Tema::amarelo);
    }

    rateBox.setOptions (rateNames, rateIndex);
    bufferBox.setOptions (bufferNames, bufferIndex);
    rateBox.setEnabled (rateNames.size() > 0);
    bufferBox.setEnabled (bufferNames.size() > 0);
}

juce::String AudioSettingsPanel::applySetup (juce::AudioDeviceManager::AudioDeviceSetup& setup)
{
    juce::String error;
    {
        const juce::ScopedValueSetter<bool> guard (updating, true);
        error = dm.setAudioDeviceSetup (setup, true);
    }

    if (error.isEmpty())
        AudioMemory::remember (dm);

    refresh();
    return error;
}

void AudioSettingsPanel::typeChosen()
{
    if (updating)
        return;

    const auto name = typeBox.getText();
    {
        const juce::ScopedValueSetter<bool> guard (updating, true);
        dm.setCurrentAudioDeviceType (name, true);
    }
    AudioMemory::applyRouting (dm);
    AudioMemory::applyMic (dm);
    AudioMemory::remember (dm, true);
    refresh();
    announce (tr (Txt::AudioActive, describe (dm)), false);
}

void AudioSettingsPanel::deviceChosen()
{
    if (updating)
        return;

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    dm.getAudioDeviceSetup (setup);
    setup.outputDeviceName = deviceBox.getText();
    setup.useDefaultOutputChannels = true;
    setup.inputDeviceName = {};             // o microfone da placa nova vem logo depois (applyMic)
    setup.inputChannels.clear();
    setup.useDefaultInputChannels = false;

    const auto error = applySetup (setup);
    if (error.isNotEmpty())
    {
        announce (tr (Txt::CantUseOutput, error));
        return;
    }

    // Placa ja conhecida: master e fones voltam como estavam nela.
    AudioMemory::applyRouting (dm);
    AudioMemory::applyMic (dm);
    AudioMemory::remember (dm, true);      // o DJ escolheu esta placa
    refresh();
}

void AudioSettingsPanel::rateChosen()
{
    const int index = rateBox.getSelectedIndex();

    if (updating || ! juce::isPositiveAndBelow (index, rates.size()))
        return;

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    dm.getAudioDeviceSetup (setup);
    setup.sampleRate = rates[index];

    const auto error = applySetup (setup);
    if (error.isNotEmpty())
        announce (tr (Txt::ErrorText, error));
}

void AudioSettingsPanel::bufferChosen()
{
    const int index = bufferBox.getSelectedIndex();

    if (updating || ! juce::isPositiveAndBelow (index, buffers.size()))
        return;

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    dm.getAudioDeviceSetup (setup);
    setup.bufferSize = buffers[index];

    const auto error = applySetup (setup);
    if (error.isNotEmpty())
        announce (tr (Txt::ErrorText, error));
}

int AudioSettingsPanel::outputCount (juce::AudioDeviceManager& manager)
{
    auto* device = manager.getCurrentAudioDevice();
    return device != nullptr ? device->getActiveOutputChannels().countNumberOfSetBits() : 0;
}

void AudioSettingsPanel::routingChosen()
{
    if (updating)
        return;

    Settings::setMasterPair (masterBox.getSelectedIndex());
    Settings::setPhonesPair (phonesBox.getSelectedIndex());
    AudioMemory::remember (dm);

    if (auto* device = dm.getCurrentAudioDevice())
    {
        const double rate = juce::jmax (1.0, device->getCurrentSampleRate());
        const double latencyMs = (device->getOutputLatencyInSamples() + device->getCurrentBufferSizeSamples()) * 1000.0 / rate;
        infoLabel.setText (tr (Txt::LatencyInfo, decimal (latencyMs, 1), channelsText (outputCount (dm))),
                           juce::dontSendNotification);
    }
}

void AudioSettingsPanel::restoreDefaults()
{
    stopTimer();
    pendingApply = nullptr;

    {
        const juce::ScopedValueSetter<bool> guard (updating, true);

        if (dm.getAvailableDeviceTypes().size() > 0)
            dm.setCurrentAudioDeviceType (dm.getAvailableDeviceTypes()[0]->getTypeName(), true);

        dm.initialiseWithDefaultDevices (0, 8);
    }

    Settings::setMasterPair (0);
    Settings::setPhonesPair (1);
    AudioMemory::remember (dm, true);

    file.deleteFile();
    refresh();
    announce (tr (Txt::DefaultsRestored, describe (dm)));
}

juce::String AudioSettingsPanel::describe (juce::AudioDeviceManager& manager)
{
    auto* device = manager.getCurrentAudioDevice();

    if (device == nullptr)
        return tr (Txt::NenhumaSaidaAudioAtiva2);

    return tr (Txt::AudioDescription, manager.getCurrentAudioDeviceType(), device->getName(),
               juce::roundToInt (device->getCurrentSampleRate()),
               bufferText (device->getCurrentBufferSizeSamples(), device->getCurrentSampleRate()),
               channelsText (device->getActiveOutputChannels().countNumberOfSetBits()));
}

void AudioSettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void AudioSettingsPanel::resized()
{
    auto r = getLocalBounds().reduced (16);
    r.removeFromLeft (190);   // espaco para os rotulos a esquerda

    for (auto* box : { &typeBox, &deviceBox, &masterBox, &phonesBox, &rateBox, &bufferBox, &levelBox })
    {
        box->setBounds (r.removeFromTop (36));
        r.removeFromTop (10);
    }

    autoGainBox.setBounds (r.removeFromTop (32));
    r.removeFromTop (4);
    monoBox.setBounds (r.removeFromTop (32));
    r.removeFromTop (8);

    // O aviso fica logo acima dos botoes (beta8: sem as caixas do microfone e do NVDA, ele subia
    // e ficava atras dos botoes na janela do Config).
    infoLabel.setBounds (getLocalBounds().reduced (16).removeFromBottom (44 + 34).removeFromTop (28));

    auto buttons = getLocalBounds().reduced (16).removeFromBottom (44);
    const int w = buttons.getWidth() / (closeButton.isVisible() ? 3 : 2);
    testButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    defaultButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    closeButton.setBounds (buttons.reduced (4, 0));
}

//==============================================================================
HelpViewer::HelpViewer (const juce::String& text)
    : fullText (text)
{
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);

    // Uma linha da ajuda = um item da lista (linhas vazias ficam de fora).
    lines.addLines (text);
    lines.removeEmptyStrings();

    list.updateContent();
    list.setTitle (tr (Txt::AtalhosCafDj));
    list.setRowHeight (30);
    list.setColour (juce::ListBox::backgroundColourId, Tema::fundoCtrl);
    addAndMakeVisible (list);

    notepadButton.setButtonText (tr (Txt::AbrirBlocoNotas));
    notepadButton.onClick = [this] { openInNotepad(); };
    addAndMakeVisible (notepadButton);

    closeButton.setButtonText (tr (Txt::Apply));
    closeButton.getProperties().set ("principal", true);
    closeButton.onClick = [this] { closeParentDialog (*this); };
    addAndMakeVisible (closeButton);

    for (auto* b : { &notepadButton, &closeButton })
    {
        b->setColour (juce::TextButton::buttonColourId, Tema::botao);
        b->setColour (juce::TextButton::textColourOffId, Tema::gelo);
    }

    list.setExplicitFocusOrder (1);
    notepadButton.setExplicitFocusOrder (2);
    closeButton.setExplicitFocusOrder (3);

    setSize (680, 600);
}

void HelpViewer::focusFirst()
{
    // Seleciona a primeira linha em silencio: a janela ja anuncia o proprio titulo.
    const juce::ScopedValueSetter<bool> q (quiet, true);
    list.selectRow (0);
    list.grabKeyboardFocus();
}

void HelpViewer::speakRow (int row)
{
    if (juce::isPositiveAndBelow (row, lines.size()))
        announce (lines[row]);
}

void HelpViewer::selectedRowsChanged (int lastRowSelected)
{
    if (! quiet)
        speakRow (lastRowSelected);
}

bool HelpViewer::SpeakingList::keyPressed (const juce::KeyPress& key)
{
    const int before = getSelectedRow();
    const bool handled = juce::ListBox::keyPressed (key);

    // Na primeira ou na ultima linha, repete a linha para o usuario saber que chegou ao fim.
    const bool nav = key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey)
                  || key.isKeyCode (juce::KeyPress::homeKey) || key.isKeyCode (juce::KeyPress::endKey)
                  || key.isKeyCode (juce::KeyPress::pageUpKey) || key.isKeyCode (juce::KeyPress::pageDownKey);

    if (nav && getSelectedRow() == before)
        owner.speakRow (before);

    return handled;
}

void HelpViewer::SpeakingList::focusGained (FocusChangeType cause)
{
    juce::ListBox::focusGained (cause);

    // Voltando para a lista com Tab: fala a linha onde parou.
    if (cause != focusChangedDirectly && ! owner.quiet)
        owner.speakRow (getSelectedRow());
}

void HelpViewer::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, lines.size()))
        return;

    const auto& line = lines[row];
    const bool heading = line == line.toUpperCase() && line.containsAnyOf ("ABCDEFGHIJKLMNOPQRSTUVWXYZ");

    if (selected)
        g.fillAll (Tema::selecao);

    g.setColour (heading ? Tema::verde : Tema::gelo);
    g.setFont (juce::FontOptions (18.0f, heading ? juce::Font::bold : juce::Font::plain));
    g.drawText (line, 10, 0, width - 20, height, juce::Justification::centredLeft, true);
}

juce::File HelpViewer::writeShortcutsFile (const juce::String& text)
{
    auto txt = Settings::dataFolder().getChildFile ("atalhos.txt");
    txt.getParentDirectory().createDirectory();

    // UTF-8 com marca inicial, para o Bloco de Notas mostrar os acentos certinhos.
    juce::MemoryOutputStream wanted;
    wanted.writeByte ((char) 0xEF); wanted.writeByte ((char) 0xBB); wanted.writeByte ((char) 0xBF);
    wanted.writeText (text.replace ("\n", "\r\n"), false, false, nullptr);

    // So reescreve se mudou (a cada versao nova): o arquivo nunca fica desatualizado.
    juce::MemoryBlock current;

    if (! (txt.loadFileAsData (current) && current == wanted.getMemoryBlock()))
        txt.replaceWithData (wanted.getData(), wanted.getDataSize());

    return txt;
}

void HelpViewer::openInNotepad()
{
    const auto txt = writeShortcutsFile (fullText);

    if (! txt.startAsProcess())
        announce (tr (Txt::NaoConseguiAbrirBlocoNotas));
}

void HelpViewer::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto buttons = r.removeFromBottom (44);
    notepadButton.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2).reduced (4, 0));
    closeButton.setBounds (buttons.reduced (4, 0));
    r.removeFromBottom (10);
    list.setBounds (r);
}

//==============================================================================
ConfigPanel::LibraryPage::LibraryPage()
{
    setTitle (tr (Txt::LibraryName));

    folderLabel.setText (tr (Txt::PastaPadraoMusicas), juce::dontSendNotification);
    addAndMakeVisible (folderLabel);

    folderBox.setTitle (tr (Txt::PastaPadraoMusicas));
    folderBox.setHelpText (tr (Txt::OndeCarregarFaixaComecaProcurar));
    folderBox.onChange = [this] { folderChosen(); };
    addAndMakeVisible (folderBox);

    browseButton.setButtonText (tr (Txt::Trocar));
    browseButton.onClick = [this] { browse(); };
    browseButton.setColour (juce::TextButton::buttonColourId, Tema::botao);
    browseButton.setColour (juce::TextButton::textColourOffId, Tema::gelo);
    addAndMakeVisible (browseButton);

    folderLabel.setColour (juce::Label::textColourId, Tema::gelo);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (infoLabel);

    clearRequestsBox.setButtonText (tr (Txt::ClearRequestsBox));
    clearRequestsBox.setHelpText (tr (Txt::ClearRequestsHint));
    clearRequestsBox.setToggleState (Settings::clearRequestsOnClose(), juce::dontSendNotification);
    clearRequestsBox.onClick = [this] { Settings::setClearRequestsOnClose (clearRequestsBox.getToggleState()); };
    addAndMakeVisible (clearRequestsBox);

    folderBox.setExplicitFocusOrder (1);
    browseButton.setExplicitFocusOrder (2);
    clearRequestsBox.setExplicitFocusOrder (3);

    refresh();

    // As unidades chegam depois, sem segurar a janela.
    juce::Component::SafePointer<LibraryPage> safe (this);
    scanDrives ([safe] { if (safe != nullptr) safe->refresh(); });
}

namespace
{
    struct DriveCache
    {
        juce::CriticalSection lock;
        std::vector<std::pair<juce::File, juce::String>> drives;     // unidade e o texto da lista
        bool busy = false;
        std::vector<std::function<void()>> waiting;
    };

    DriveCache& driveCache()
    {
        static DriveCache c;
        return c;
    }
}

void ConfigPanel::prepareDrives()
{
    LibraryPage::scanDrives ({});
}

std::vector<ConfigPanel::LibraryPage::Drive> ConfigPanel::LibraryPage::knownDrives()
{
    auto& c = driveCache();
    const juce::ScopedLock sl (c.lock);
    std::vector<Drive> out;

    for (auto& [root, text] : c.drives)
        out.push_back ({ root, text });

    return out;
}

void ConfigPanel::LibraryPage::scanDrives (std::function<void()> done)
{
    auto& c = driveCache();
    {
        const juce::ScopedLock sl (c.lock);

        if (done)
            c.waiting.push_back (std::move (done));

        if (c.busy)
            return;     // uma consulta de cada vez (se uma unidade nao responder, so essa thread espera)

        c.busy = true;
    }

    juce::Thread::launch ([]
    {
        std::vector<std::pair<juce::File, juce::String>> found;
        juce::Array<juce::File> roots;
        juce::File::findFileSystemRoots (roots);

        for (auto& root : roots)
        {
            if (! root.isDirectory())
                continue;       // DVD sem disco, leitor de cartao vazio

            const auto label = root.getVolumeLabel();
            found.push_back ({ root, root.getFullPathName() + (label.isNotEmpty() ? "  (" + label + ")" : juce::String()) });
        }

        std::vector<std::function<void()>> callbacks;
        {
            auto& cache = driveCache();
            const juce::ScopedLock sl (cache.lock);
            cache.drives = std::move (found);
            cache.busy = false;
            std::swap (callbacks, cache.waiting);
        }

        for (auto& cb : callbacks)
            juce::MessageManager::callAsync (cb);
    });
}

void ConfigPanel::LibraryPage::refresh()
{
    const juce::ScopedValueSetter<bool> guard (updating, true);

    folders.clear();
    juce::StringArray names;

    auto add = [this, &names] (const juce::File& f, const juce::String& text)
    {
        if (! f.isDirectory() || folders.contains (f))
            return;

        folders.add (f);
        names.add (text);
    };

    const auto current = Settings::musicFolder();

    add (juce::File::getSpecialLocation (juce::File::userMusicDirectory),
         tr (Txt::WindowsMusic, juce::File::getSpecialLocation (juce::File::userMusicDirectory).getFullPathName()));

    // Unidades de disco: C:\, D:\, pen drives... (consultadas fora da janela: veja scanDrives)
    for (auto& d : knownDrives())
        if (! folders.contains (d.root))
        {
            folders.add (d.root);
            names.add (d.text);
        }

    // Pasta escolhida pelo usuario que nao esta na lista
    add (current, current.getFullPathName());

    folderBox.setOptions (names, juce::jmax (0, folders.indexOf (current)));

    infoLabel.setText (tr (Txt::LibraryInfo, current.getFullPathName()), juce::dontSendNotification);
}

void ConfigPanel::LibraryPage::folderChosen()
{
    const int index = folderBox.getSelectedIndex();

    if (updating || ! juce::isPositiveAndBelow (index, folders.size()))
        return;

    Settings::setMusicFolder (folders[index]);
    infoLabel.setText (tr (Txt::LibraryInfo, folders[index].getFullPathName()), juce::dontSendNotification);
    announce (folderBox.choiceText());
}

void ConfigPanel::LibraryPage::browse()
{
    chooser = std::make_unique<juce::FileChooser> (tr (Txt::EscolhaPastaMusicas), Settings::musicFolder());

    // O vigia da janela nao conta a caixa do Windows como travamento.
    auto pausa = std::make_shared<Watchdog::Pausa>();

    CaixaArquivo::vigiar ("Pasta das musicas");     // a caixa nao fica escondida atras do CAF-DJ (0.82-beta4)
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [pausa, this] (const juce::FileChooser& fc)
    {
        auto folder = fc.getResult();

        if (! folder.isDirectory())
            return;

        Settings::setMusicFolder (folder);
        refresh();
        folderBox.grabKeyboardFocus();
        announce (tr (Txt::DefaultFolder, folder.getFullPathName()));
    });
}

void ConfigPanel::LibraryPage::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void ConfigPanel::LibraryPage::resized()
{
    auto r = getLocalBounds().reduced (20);
    folderLabel.setBounds (r.removeFromTop (28));
    folderBox.setBounds (r.removeFromTop (38));
    r.removeFromTop (12);
    browseButton.setBounds (r.removeFromTop (40).withWidth (260));
    r.removeFromTop (16);
    clearRequestsBox.setBounds (r.removeFromTop (32));
    r.removeFromTop (12);
    infoLabel.setBounds (r.removeFromTop (60));
}

//==============================================================================
ConfigPanel::AppearancePage::AppearancePage()
{
    setTitle (tr (Txt::Aparencia));

    avatarLabel.setText (tr (Txt::DjAvatarMixer), juce::dontSendNotification);
    avatarLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (avatarLabel);

    avatarBox.setTitle (tr (Txt::DjAvatar));
    avatarBox.setOptions ({ tr (Txt::DjOculosRosa), tr (Txt::DjAndersonFarias), tr (Txt::Desligado) }, Settings::avatarStyle());
    avatarBox.onChange = [this]
    {
        Settings::setAvatarStyle (avatarBox.getSelectedIndex());
        announce (avatarBox.choiceText());
    };
    addAndMakeVisible (avatarBox);

    // Tamanho da interface (beta2): so o desenho muda, na hora, em todas as janelas.
    interfaceLabel.setText (tr (Txt::InterfaceBox), juce::dontSendNotification);
    interfaceLabel.setColour (juce::Label::textColourId, Tema::gelo);
    interfaceLabel.setAccessible (false);      // o NVDA ja fala o nome da caixa
    addAndMakeVisible (interfaceLabel);
    interfaceBox.setTitle (tr (Txt::InterfaceBox));
    interfaceBox.setHelpText (tr (Txt::InterfaceHint));
    interfaceBox.setOptions (Interface::optionNames (tr (Txt::InterfaceAuto)), Settings::interfaceSize());
    interfaceBox.onChange = [this]
    {
        Settings::setInterfaceSize (interfaceBox.getSelectedIndex());
        Interface::apply (interfaceBox.getSelectedIndex());
    };
    addAndMakeVisible (interfaceBox);

    infoLabel.setText (tr (Txt::AppearanceInfo), juce::dontSendNotification);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (infoLabel);
}

void ConfigPanel::AppearancePage::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void ConfigPanel::AppearancePage::resized()
{
    auto r = getLocalBounds().reduced (20);
    avatarLabel.setBounds (r.removeFromTop (28));
    avatarBox.setBounds (r.removeFromTop (38));
    r.removeFromTop (12);
    interfaceLabel.setBounds (r.removeFromTop (28));
    interfaceBox.setBounds (r.removeFromTop (36).removeFromLeft (360));
    r.removeFromTop (16);
    infoLabel.setBounds (r.removeFromTop (60));
}

//==============================================================================
ConfigPanel::RecordingPage::RecordingPage()
{
    setTitle (tr (Txt::ModeRecord));

    waitBox.setButtonText (tr (Txt::EsperarPlayComecarGravar));
    waitBox.setHelpText (tr (Txt::MarcadoAltIModoGravacao));
    waitBox.setToggleState (Settings::recordWaitForPlay(), juce::dontSendNotification);
    waitBox.onClick = [this] { Settings::setRecordWaitForPlay (waitBox.getToggleState()); };
    addAndMakeVisible (waitBox);

    folderLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (folderLabel);

    changeButton.setButtonText (tr (Txt::TrocarPasta));
    changeButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> (tr (Txt::EscolhaPastaGravacoes), Settings::recordFolder());
        // O vigia da janela nao conta a caixa do Windows como travamento.
        auto pausa = std::make_shared<Watchdog::Pausa>();

        CaixaArquivo::vigiar ("Pasta das gravacoes");     // a caixa nao fica escondida atras do CAF-DJ (0.82-beta4)
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [pausa, this] (const juce::FileChooser& fc)
        {
            auto folder = fc.getResult();

            if (! folder.isDirectory())
                return;

            Settings::setRecordFolder (folder);
            updateInfo();
            changeButton.grabKeyboardFocus();
            announce (tr (Txt::RecordFolderIs, folder.getFullPathName()));
        });
    };
    addAndMakeVisible (changeButton);

    openButton.setButtonText (tr (Txt::AbrirPasta));
    openButton.setHelpText (tr (Txt::AbrePastaGravacoesExplorer));
    openButton.onClick = []
    {
        auto folder = Settings::recordFolder();
        folder.createDirectory();
        folder.startAsProcess();
    };
    addAndMakeVisible (openButton);

    infoLabel.setText (tr (Txt::RecordingInfo),
                       juce::dontSendNotification);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (infoLabel);

    updateInfo();
}

void ConfigPanel::RecordingPage::updateInfo()
{
    folderLabel.setText (tr (Txt::FolderIs, Settings::recordFolder().getFullPathName()), juce::dontSendNotification);
    changeButton.setHelpText (tr (Txt::CurrentFolderIs, Settings::recordFolder().getFullPathName()));
}

void ConfigPanel::RecordingPage::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void ConfigPanel::RecordingPage::resized()
{
    auto r = getLocalBounds().reduced (20);
    waitBox.setBounds (r.removeFromTop (40));
    r.removeFromTop (12);
    folderLabel.setBounds (r.removeFromTop (28));
    auto row = r.removeFromTop (40);
    changeButton.setBounds (row.removeFromLeft (220));
    row.removeFromLeft (12);
    openButton.setBounds (row.removeFromLeft (220));
    r.removeFromTop (16);
    infoLabel.setBounds (r.removeFromTop (90));
}

//==============================================================================
juce::String ConfigPanel::AboutPage::aboutText()
{
    return tr (Txt::AboutText, appVersion());
}

void ConfigPanel::AboutPage::AboutText::focusGained (FocusChangeType cause)
{
    juce::TextEditor::focusGained (cause);

    // O NVDA fala so o nome do campo; o CAF-DJ le o texto inteiro logo depois (sem cortar o NVDA).
    juce::Component::SafePointer<AboutText> safe (this);
    Queda::depois (400, "Sobre: ler o texto", [safe]
    {
        if (safe != nullptr && safe->hasKeyboardFocus (false))
            announce (aboutText(), false);
    });
}

ConfigPanel::AboutPage::AboutPage()
{
    setTitle (tr (Txt::Sobre));

    text.setTitle (tr (Txt::SobreCafDj));
    text.setMultiLine (true, true);
    text.setReadOnly (true);
    text.setCaretVisible (false);
    text.setScrollbarsShown (true);
    text.setPopupMenuEnabled (false);
    // Letra grande, clara no escuro (contraste alto), com margem confortavel.
    text.setFont (juce::FontOptions (22.0f));
    text.setIndents (14, 12);
    text.setColour (juce::TextEditor::outlineColourId, Tema::linha);
    text.setColour (juce::TextEditor::focusedOutlineColourId, Tema::amarelo);
    text.setColour (juce::TextEditor::highlightColourId, Tema::amarelo);
    text.setText (aboutText(), false);
    addAndMakeVisible (text);
}

void ConfigPanel::AboutPage::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void ConfigPanel::AboutPage::resized()
{
    text.setBounds (getLocalBounds().reduced (20));
}

//==============================================================================
ConfigPanel::LanguagePage::LanguagePage()
{
    setTitle (tr (Txt::LanguagesSection));

    // Idioma: o do Windows (automatico) ou um dos arquivos da pasta lang. Vale ao abrir o CAF-DJ de novo.
    {
        const auto list = Lang::scan (Lang::folders());
        juce::String windowsName = Lang::windowsCode();

        for (auto& a : list)
            if (a.code == windowsName)
                windowsName = a.name;

        juce::StringArray names { tr (Txt::LanguageAuto, windowsName.isNotEmpty() ? windowsName : juce::String ("?")) };
        languageCodes = { "auto" };

        for (auto& a : list)
        {
            names.add (a.name);
            languageCodes.add (a.code);
        }

        languageLabel.setText (tr (Txt::LanguageLabel), juce::dontSendNotification);
        languageLabel.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (languageLabel);

        languageBox.setTitle (tr (Txt::LanguageLabel));
        languageBox.setHelpText (tr (Txt::LanguageHint));
        languageBox.setOptions (names, juce::jmax (0, languageCodes.indexOf (Settings::language())));
        languageBox.onChange = [this]
        {
            Settings::setLanguage (languageCodes[languageBox.getSelectedIndex()]);
            announce (languageBox.choiceText() + tr (Txt::LanguageOnRestart));
        };
        addAndMakeVisible (languageBox);
    }

    translateButton.setButtonText (tr (Txt::TranslateButton));
    translateButton.setHelpText (tr (Txt::TranslateHint));
    translateButton.onClick = [this] { TranslationEditor::open (this); };
    addAndMakeVisible (translateButton);

    // Procurar traducoes atualizadas (0.75-beta4): so aqui o CAF-DJ fala com a internet, e so quando o DJ
    // aperta. Baixa do site os idiomas que mudaram; o que o tradutor mexeu no editor nao e substituido.
    atualizarButton.setButtonText (tr (Txt::TraducoesBotao));
    atualizarButton.setHelpText (tr (Txt::TraducoesBotaoHint));
    atualizarButton.onClick = [this]
    {
        // 0.75-beta5 (teste do DJ, 06/12): o botao era desligado durante a procura, e desligar o botao
        // com o foco nele tirava o foco da janela: o Tab parava ate apertar Esc. Agora o botao fica
        // ligado e com o foco; um segundo clique durante a procura e ignorado.
        if (procurando)
            return;

        procurando = true;
        announce (tr (Txt::TraducoesProcurando));
        juce::Component::SafePointer<LanguagePage> eu (this);
        Traducoes::procura ([eu] (const Traducoes::Resultado& r)
        {
            if (eu != nullptr)
                eu->procurando = false;

            // Como o "Logs gerados com sucesso!": um instante depois, para o NVDA nao cortar a fala.
            const auto texto = Traducoes::fala (r);
            Queda::depois (400, "Atualizar traducoes: fala o resultado", [texto] { announce (texto); });
        });
    };
    addAndMakeVisible (atualizarButton);

    infoLabel.setText (tr (Txt::LanguagesInfo), juce::dontSendNotification);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (infoLabel);
}

void ConfigPanel::LanguagePage::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void ConfigPanel::LanguagePage::resized()
{
    auto r = getLocalBounds().reduced (20);
    {
        auto row = r.removeFromTop (40);
        languageLabel.setBounds (row.removeFromLeft (90));
        languageBox.setBounds (row.removeFromLeft (380));
    }
    r.removeFromTop (16);
    translateButton.setBounds (r.removeFromTop (40).removeFromLeft (300));
    r.removeFromTop (12);
    atualizarButton.setBounds (r.removeFromTop (40).removeFromLeft (380));
    r.removeFromTop (16);
    infoLabel.setBounds (r.removeFromTop (140));
}

ConfigPanel::AdvancedPage::AdvancedPage()
{
    setTitle (tr (Txt::Avancado));

    loopMidiBox.setButtonText (tr (Txt::FecharLoopmidiEnquantoCafDj));
    loopMidiBox.setToggleState (Settings::stopLoopMidi(), juce::dontSendNotification);
    loopMidiBox.onClick = [this]
    {
        const bool on = loopMidiBox.getToggleState();
        Settings::setStopLoopMidi (on);

        if (on)
        {
            const int closed = platform::stopLoopMidi();

            if (closed > 0)
            {
                juce::Thread::sleep (500);

                if (auto* hub = ControllerHub::current())
                    hub->reconnectOthers();

                announce (tr (Txt::LoopmidiFechadoControladorasConectadasNovo));
            }
            else
            {
                announce (tr (Txt::LoopmidiNaoEstaAbertoAgora));
            }
        }
        else
        {
            platform::restartLoopMidi();
        }
    };
    addAndMakeVisible (loopMidiBox);

    // O mesmo que tirar e religar o cabo, para a controladora que nao responde.
    reconnectButton.setButtonText (tr (Txt::ReconectarControladoras));
    reconnectButton.setHelpText (tr (Txt::FechaAbreNovoLigacaoControladoras));
    reconnectButton.onClick = []
    {
        if (auto* hub = ControllerHub::current())
        {
            hub->reconnectOthers();
            announce (tr (Txt::ControladorasReconectadas));
        }
    };
    addAndMakeVisible (reconnectButton);

    infoLabel.setText (tr (Txt::LoopMidiInfo), juce::dontSendNotification);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (infoLabel);

    // Gerar Logs (0.75, ideia do DJ): no MSIX da loja a pasta dos registros fica escondida; o
    // botao junta tudo num .zip na pasta que o DJ escolher, para mandar para o suporte.
    logsButton.setButtonText (tr (Txt::GerarLogs));
    logsButton.setHelpText (tr (Txt::GerarLogsHint));
    logsButton.onClick = [this]
    {
        escolhePasta = std::make_unique<juce::FileChooser> (tr (Txt::GerarLogsEscolha),
                                                            juce::File::getSpecialLocation (juce::File::userDocumentsDirectory));
        CaixaArquivo::vigiar ("Gerar Logs: escolher pasta");     // a caixa nao fica escondida atras do CAF-DJ (0.82-beta4)
        escolhePasta->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                   [] (const juce::FileChooser& fc)
        {
            const auto pasta = fc.getResult();

            if (pasta == juce::File())
                return;

            // O aviso espera o Windows fechar a janela da pasta: na hora, o NVDA anunciava a volta do foco
            // ao Config e cortava a fala (teste do DJ, 05/12: "senti falta de um aviso").
            const bool ok = geraLogs (pasta).existsAsFile();
            Queda::depois (900, "Gerar Logs: fala o resultado", [ok] { announce (tr (ok ? Txt::GerarLogsPronto : Txt::GerarLogsFalhou)); });
        });
    };
    addAndMakeVisible (logsButton);

    // Coletar Dados para Suporte (0.75): comeca desmarcada; nada sai do computador sozinho.
    coletaBox.setButtonText (tr (Txt::ColetarDados));
    coletaBox.setHelpText (tr (Txt::ColetarDadosHint));
    coletaBox.setToggleState (Settings::supportData(), juce::dontSendNotification);
    coletaBox.onClick = [this]
    {
        Settings::setSupportAsked (true);
        Settings::setSupportData (coletaBox.getToggleState());
    };
    addAndMakeVisible (coletaBox);
}

juce::File ConfigPanel::gerarLogs (const juce::File& pasta)
{
    return AdvancedPage::geraLogs (pasta);
}

juce::File ConfigPanel::AdvancedPage::geraLogs (const juce::File& pasta)
{
    // So o que ajuda o suporte (decisao do DJ, 04/12): os registros, as configuracoes e as fotos das
    // travadas (dmp, o programa ja guarda so as mais novas). Ficam de fora os dados das musicas
    // (indice da biblioteca, batidas, volume, tons, loops, hot cues), a fila e os atalhos.
    static const char* const registros[] = { "eventos.txt", "lentidao.txt", "diagnostico.txt", "config-mudancas.txt",
                                             "audio.xml", "placas.xml", "mapeamentos.xml" };
    if (auto& retrato = Suporte::retratoAntesDosLogs())
        retrato();                      // o retrato de agora vai junto (beta7)

    EscritaFundo::esperar (5000);       // as ultimas linhas ainda na fila do disco
    juce::ZipFile::Builder zip;
    int quantos = 0;
    const auto dados = Settings::dataFolder();

    for (auto* nome : registros)
        if (auto f = dados.getChildFile (nome); f.existsAsFile())
        {
            zip.addFile (f, 6);
            ++quantos;
        }

    for (auto& f : dados.findChildFiles (juce::File::findFiles, false, "*.dmp"))
    {
        zip.addFile (f, 9);
        ++quantos;
    }

    // As configuracoes vao sem os caminhos (pastas de musica, pedidos, o nome do usuario do Windows).
    if (auto config = dados.getChildFile ("CAF-DJ.xml"); config.existsAsFile())
        if (auto xml = juce::parseXML (config))
        {
            for (auto* v : xml->getChildIterator())
            {
                const auto val = v->getStringAttribute ("val");

                if (val.contains (":\\") || val.contains (":/") || val.startsWith ("\\\\") || val.startsWith ("/"))
                    v->setAttribute ("val", "(caminho omitido)");
            }

            const auto texto = xml->toString();
            zip.addEntry (new juce::MemoryInputStream (juce::MemoryBlock (texto.toRawUTF8(), texto.getNumBytesAsUTF8()), true),
                          6, "CAF-DJ.xml", juce::Time::getCurrentTime());
            ++quantos;
        }

    // 0.75-beta5 (pedido do DJ, 06/12): a lista dos arquivos de idioma, com data, tamanho e versao. O
    // botao Procurar traducoes disse "English tem alteracoes suas" e foi preciso pedir o arquivo ao DJ.
    {
        juce::String t;
        const auto pastas = Lang::folders();

        for (int i = 0; i < 2; ++i)
        {
            t << (i == 0 ? "Pasta do programa (lang ao lado do .exe):\r\n" : "\r\nPasta do usuario (%APPDATA%\\CAF-DJ\\lang):\r\n");

            auto arquivos = pastas[i].findChildFiles (juce::File::findFiles, false, "*.txt");
            arquivos.sort();

            if (arquivos.isEmpty())
                t << "  (vazia ou nao existe)\r\n";

            for (auto& f : arquivos)
            {
                t << "  " << f.getFileName() << ", " << f.getSize() << " bytes, "
                  << f.getLastModificationTime().formatted ("%d/%m/%Y %H:%M");

                // A versao que gravou o arquivo (linha "; Versao:" ou "; Version:" do topo).
                for (auto& l : juce::StringArray::fromLines (f.loadFileAsString().substring (0, 600)))
                    if (l.startsWith ("; Vers"))
                    {
                        t << ", " << l.fromFirstOccurrenceOf (":", false, false).trim();
                        break;
                    }

                // No usuario: igual ao do programa ou diferente (editado ou baixado do site).
                if (i == 1 && f.getFileName() != "baixados.txt")
                {
                    const auto doPrograma = pastas[0].getChildFile (f.getFileName());
                    t << (! doPrograma.existsAsFile() ? ", so existe aqui"
                          : doPrograma.loadFileAsString() == f.loadFileAsString() ? ", igual ao do programa"
                                                                                  : ", diferente do programa");
                }

                t << "\r\n";
            }
        }

        if (auto reg = pastas[1].getChildFile ("baixados.txt"); reg.existsAsFile())
            t << "\r\nbaixados.txt (vindos do site):\r\n" << reg.loadFileAsString();

        zip.addEntry (new juce::MemoryInputStream (juce::MemoryBlock (t.toRawUTF8(), t.getNumBytesAsUTF8()), true),
                      6, "idiomas.txt", juce::Time::getCurrentTime());
    }

    if (quantos == 0)
        return {};

    const auto destino = pasta.getNonexistentChildFile ("CAF-DJ-logs-" + juce::Time::getCurrentTime().formatted ("%Y-%m-%d-%H%M"), ".zip", false);
    juce::FileOutputStream out (destino);

    if (! out.openedOk() || ! zip.writeToStream (out, nullptr))
    {
        out.flush();
        destino.deleteFile();
        return {};
    }

    out.flush();
    return destino;
}

//==============================================================================
ConfigPanel::StemsPage::StemsPage()
{
    setTitle (tr (Txt::StemsGuia));

    // EQ atua como: Equalizador (padrao) ou Stems (agudo = voz, grave = instrumental, medio sem funcao).
    // Sem ajuda falada (DJ, 02/12): a explicacao fica no manual geral (F1 duas vezes).
    eqBox.setTitle (tr (Txt::StemsEqAtuaComo));
    // 0.81-beta5 (DJ, 17/12): a escala do EQ entrou aqui, numa caixa so. As chaves guardadas continuam as mesmas:
    // Isolador = eqActsAs 0 + eqRange 0; Equalizador (-26 dB) = eqActsAs 0 + eqRange 1; Stems = eqActsAs 1.
    eqBox.setOptions ({ tr (Txt::EscalaEqIsolador), tr (Txt::EscalaEqEqualizador), tr (Txt::StemsEqStems) },
                      Settings::eqActsAs() == 1 ? 2 : Settings::eqRange());
    eqBox.onChange = [this]
    {
        const int escolha = eqBox.getSelectedIndex();
        Settings::setEqActsAs (escolha == 2 ? 1 : 0);

        if (escolha < 2)
            Settings::setEqRange (escolha);

        Stems::lerDoConfig();
        DeckEffects::lerEscalaDoConfig();
    };
    addAndMakeVisible (eqBox);

    // Ao carregar uma faixa sem stems, falar "Sem stems. Ctrl+Shift+S prepara" (beta5).
    stemsOfferBox.setTitle (tr (Txt::StemsOferecerLabel));
    stemsOfferBox.setOptions ({ tr (Txt::StemsOferecerSim), tr (Txt::StemsOferecerNao) }, Settings::stemsOffer());
    stemsOfferBox.onChange = [this] { Settings::setStemsOffer (stemsOfferBox.getSelectedIndex()); };
    addAndMakeVisible (stemsOfferBox);

    // Fila guardada (beta8, decisao do DJ de 03/12): marcada, a fila continua ao abrir o CAF-DJ.
    keepQueueBox.setButtonText (tr (Txt::StemsContinuarFila));
    keepQueueBox.setToggleState (Settings::stemsKeepQueue(), juce::dontSendNotification);
    keepQueueBox.onClick = [this]
    {
        Settings::setStemsKeepQueue (keepQueueBox.getToggleState());

        if (auto& guardar = Stems::ligacao().guardarFila)
            guardar();
    };
    addAndMakeVisible (keepQueueBox);

    // "Quanto extrair" (como o VirtualDJ): 0 = separacao rigida (o padrao); 100 = deixa vazar a original.
    tirarField.setHelpText (tr (Txt::StemsTirarHint));
    tirarField.setValue (Settings::stemsBleedRemove());
    tirarField.onChange = [this] { Settings::setStemsBleedRemove (tirarField.getValue()); Stems::lerDoConfig(); };
    addAndMakeVisible (tirarField);

    isolarField.setHelpText (tr (Txt::StemsIsolarHint));
    isolarField.setValue (Settings::stemsBleedIsolate());
    isolarField.onChange = [this] { Settings::setStemsBleedIsolate (isolarField.getValue()); Stems::lerDoConfig(); };
    addAndMakeVisible (isolarField);

    // O teste (etapa 0, beta4): mede quanto tempo este computador leva para separar uma faixa.
    // Enquanto roda, os dois botoes viram "Parar o teste de stems".
    for (int d = 0; d < 2; ++d)
    {
        auto& b = d == 0 ? stemsA : stemsB;
        b.setHelpText (tr (Txt::StemsTestarHint));
        b.onClick = [d]
        {
            if (auto& testar = Stems::ligacao().testar)
                testar (d);
        };
        addAndMakeVisible (b);
    }

    atualizaStems();
    startTimer (500);
}

void ConfigPanel::StemsPage::atualizaStems()
{
    const bool agora = Stems::ligacao().rodando && Stems::ligacao().rodando();

    if (agora == stemsRodando && stemsA.getButtonText().isNotEmpty())
        return;

    stemsRodando = agora;
    stemsA.setButtonText (agora ? tr (Txt::StemsParar) : tr (Txt::StemsTestar, "A"));
    stemsB.setButtonText (agora ? tr (Txt::StemsParar) : tr (Txt::StemsTestar, "B"));
}

void ConfigPanel::StemsPage::timerCallback()
{
    atualizaStems();
}

void ConfigPanel::StemsPage::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);

    // O nome de cada caixa escrito a esquerda (so desenho, beta7: no print do Be My Eyes os campos
    // apareciam so com "0"). O NVDA ja fala o nome de cada uma.
    g.setColour (Tema::gelo);
    g.setFont (Tema::fonte (16.0f));

    for (auto* c : { (juce::Component*) &eqBox, (juce::Component*) &stemsOfferBox,
                     (juce::Component*) &tirarField, (juce::Component*) &isolarField })
        g.drawText (c->getTitle(), juce::Rectangle<int> (20, c->getY(), c->getX() - 32, c->getHeight()),
                    juce::Justification::centredLeft, true);
}

void ConfigPanel::StemsPage::resized()
{
    auto r = getLocalBounds().reduced (20);
    // Os nomes ficam numa coluna a esquerda (desenhados no paint); as caixas a direita.
    const int nomes = juce::jlimit (150, 240, r.getWidth() / 3);
    auto poe = [&] (juce::Component& c, int larg)
    {
        auto l = r.removeFromTop (36);
        l.removeFromLeft (nomes + 12);
        c.setBounds (l.removeFromLeft (larg));
    };

    poe (eqBox, 300);
    r.removeFromTop (12);
    poe (stemsOfferBox, 300);
    r.removeFromTop (8);
    {
        auto l = r.removeFromTop (34);
        keepQueueBox.setBounds (l.removeFromLeft (juce::jmin (l.getWidth(), 520)));
    }
    r.removeFromTop (8);
    poe (tirarField, 120);
    r.removeFromTop (8);
    poe (isolarField, 120);
    r.removeFromTop (16);
    auto linha = r.removeFromTop (40);
    stemsA.setBounds (linha.removeFromLeft (340));
    linha.removeFromLeft (12);
    stemsB.setBounds (linha.removeFromLeft (340));
}

void ConfigPanel::AdvancedPage::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void ConfigPanel::AdvancedPage::resized()
{
    auto r = getLocalBounds().reduced (20);
    loopMidiBox.setBounds (r.removeFromTop (54));
    r.removeFromTop (8);
    reconnectButton.setBounds (r.removeFromTop (40).removeFromLeft (300));
    r.removeFromTop (8);
    logsButton.setBounds (r.removeFromTop (40).removeFromLeft (300));
    r.removeFromTop (8);
    coletaBox.setBounds (r.removeFromTop (54));
    r.removeFromTop (12);
    infoLabel.setBounds (r.removeFromTop (110));
}

//==============================================================================
ConfigPanel::EffectsPage::EffectsPage()
{
    setTitle (tr (Txt::EffectsLabel));

    titleLabel.setText (tr (Txt::AoCarregarFaixa), juce::dontSendNotification);
    titleLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (titleLabel);

    resetEffects.setButtonText (tr (Txt::ZerarEfeitosAoCarregarNova));
    resetEffects.setToggleState (Settings::resetEffectsOnLoad(), juce::dontSendNotification);
    resetEffects.onClick = [this] { Settings::setResetEffectsOnLoad (resetEffects.getToggleState()); };
    addAndMakeVisible (resetEffects);

    resetEq.setButtonText (tr (Txt::ZerarEqualizadorAoCarregarNova));
    resetEq.setToggleState (Settings::resetEqOnLoad(), juce::dontSendNotification);
    resetEq.onClick = [this] { Settings::setResetEqOnLoad (resetEq.getToggleState()); };
    addAndMakeVisible (resetEq);

    tempoBox.setTitle (tr (Txt::TempoAoCarregar));
    tempoBox.setOptions ({ tr (Txt::TempoManter), tr (Txt::TempoZerar), tr (Txt::TempoIgualar) },
                         Settings::tempoOnLoad());
    tempoBox.onChange = [this] { Settings::setTempoOnLoad (tempoBox.getSelectedIndex()); };
    addAndMakeVisible (tempoBox);

    startBox.setButtonText (tr (Txt::PorAgulhaOndeSomComeca));
    startBox.setHelpText (tr (Txt::PulaSilencioInicioFaixaCue));
    startBox.setToggleState (Settings::startAtSound(), juce::dontSendNotification);
    startBox.onClick = [this] { Settings::setStartAtSound (startBox.getToggleState()); };
    addAndMakeVisible (startBox);

    infoLabel.setText (tr (Txt::EffectsInfo), juce::dontSendNotification);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (infoLabel);

    // Eco no backspin e no break (veio da Controladora na beta8).
    tailLabel.setText (tr (Txt::EcoBackspinBreak), juce::dontSendNotification);
    tailLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (tailLabel);
    tailBox.setTitle (tr (Txt::EcoBackspinBreak));
    tailBox.setOptions ({ tr (Txt::EcoNormal), tr (Txt::EcoLeve), tr (Txt::SemEcoPuro) }, Settings::stopEffectEcho());
    tailBox.onChange = [this]
    {
        Settings::setStopEffectEcho (tailBox.getSelectedIndex());
        announce (tailBox.choiceText());
    };
    addAndMakeVisible (tailBox);

    resetEffects.setExplicitFocusOrder (1);
    resetEq.setExplicitFocusOrder (2);
    startBox.setExplicitFocusOrder (3);
    tailBox.setExplicitFocusOrder (4);
}

void ConfigPanel::EffectsPage::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void ConfigPanel::EffectsPage::resized()
{
    auto r = getLocalBounds().reduced (20);
    titleLabel.setBounds (r.removeFromTop (28));
    resetEffects.setBounds (r.removeFromTop (36));
    r.removeFromTop (6);
    resetEq.setBounds (r.removeFromTop (36));
    r.removeFromTop (6);
    tempoBox.setBounds (r.removeFromTop (36));
    r.removeFromTop (6);
    startBox.setBounds (r.removeFromTop (36));
    r.removeFromTop (10);
    auto tailRow = r.removeFromTop (34);
    tailLabel.setBounds (tailRow.removeFromLeft (220));
    tailBox.setBounds (tailRow.withWidth (juce::jmin (tailRow.getWidth(), 360)));
    r.removeFromTop (16);
    infoLabel.setBounds (r.removeFromTop (50));
}

//==============================================================================
ConfigPanel::AutoCafPage::AutoCafPage()
{
    setTitle (tr (Txt::AutoCafTitle));

    fadeField.setValue (Settings::autoCafFadeSeconds());
    fadeField.onChange = [this] { Settings::setAutoCafFadeSeconds (fadeField.getValue()); };
    addAndMakeVisible (fadeField);

    shuffleBox.setButtonText (tr (Txt::AleatorioInicio));
    shuffleBox.setToggleState (Settings::autoCafShuffle(), juce::dontSendNotification);
    shuffleBox.onClick = [this] { Settings::setAutoCafShuffle (shuffleBox.getToggleState()); };
    addAndMakeVisible (shuffleBox);

    repeatBox.setButtonText (tr (Txt::ListaLoop));
    repeatBox.setToggleState (Settings::autoCafRepeat(), juce::dontSendNotification);
    repeatBox.onClick = [this] { Settings::setAutoCafRepeat (repeatBox.getToggleState()); };
    addAndMakeVisible (repeatBox);

    cueBox.setButtonText (tr (Txt::CueDesligaAutoCaf));
    cueBox.setHelpText (tr (Txt::DesmarcadoDuranteAutoCafCue));
    cueBox.setToggleState (Settings::autoCafCueStops(), juce::dontSendNotification);
    cueBox.onClick = [this] { Settings::setAutoCafCueStops (cueBox.getToggleState()); };
    addAndMakeVisible (cueBox);

    folderBox.setButtonText (tr (Txt::LembrarUltimaPastaUsada));
    folderBox.setToggleState (Settings::autoCafRememberFolder(), juce::dontSendNotification);
    folderBox.onClick = [this] { Settings::setAutoCafRememberFolder (folderBox.getToggleState()); };
    addAndMakeVisible (folderBox);

    mergeBox.setButtonText (tr (Txt::MergeListsBox));
    mergeBox.setHelpText (tr (Txt::MergeListsHint));
    mergeBox.setToggleState (Settings::autoCafMergeLists(), juce::dontSendNotification);
    mergeBox.onClick = [this] { Settings::setAutoCafMergeLists (mergeBox.getToggleState()); };
    addAndMakeVisible (mergeBox);

    nextModeLabel.setText (tr (Txt::ModoDesfile), juce::dontSendNotification);
    nextModeLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (nextModeLabel);
    nextModeBox.setTitle (tr (Txt::ModoDesfile));
    nextModeBox.setOptions ({ tr (Txt::DesfileCorteSeco), tr (Txt::DesfileFadeOut) }, Settings::autoCafNextMode());
    nextModeBox.onChange = [this]
    {
        Settings::setAutoCafNextMode (nextModeBox.getSelectedIndex());
        announce (nextModeBox.choiceText());
    };
    addAndMakeVisible (nextModeBox);

    playOnCreateBox.setButtonText (tr (Txt::PlayOnCreateBox));
    playOnCreateBox.setHelpText (tr (Txt::PlayOnCreateHint));
    playOnCreateBox.setToggleState (Settings::autoCafPlayOnCreate(), juce::dontSendNotification);
    playOnCreateBox.onClick = [this] { Settings::setAutoCafPlayOnCreate (playOnCreateBox.getToggleState()); };
    addAndMakeVisible (playOnCreateBox);

    fadeField.setExplicitFocusOrder (1);
    shuffleBox.setExplicitFocusOrder (2);
    repeatBox.setExplicitFocusOrder (3);
    cueBox.setExplicitFocusOrder (4);
    folderBox.setExplicitFocusOrder (5);
    mergeBox.setExplicitFocusOrder (6);
    nextModeBox.setExplicitFocusOrder (7);
    playOnCreateBox.setExplicitFocusOrder (8);
}

void ConfigPanel::AutoCafPage::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
    g.setColour (Tema::linha);
    g.setFont (juce::FontOptions (16.0f));
    g.drawText ("Intervalo", 20, 14, 300, 22, juce::Justification::centredLeft);
}

void ConfigPanel::AutoCafPage::resized()
{
    auto r = getLocalBounds().reduced (20);
    r.removeFromTop (24);
    fadeField.setBounds (r.removeFromTop (38).withWidth (220));
    r.removeFromTop (12);

    for (auto* c : { &shuffleBox, &repeatBox, &cueBox, &folderBox, &mergeBox })
    {
        c->setBounds (r.removeFromTop (34));
        r.removeFromTop (4);
    }

    r.removeFromTop (6);
    auto nextRow = r.removeFromTop (34);
    nextModeLabel.setBounds (nextRow.removeFromLeft (290));
    nextModeBox.setBounds (nextRow.withWidth (juce::jmin (nextRow.getWidth(), 300)));
    r.removeFromTop (6);
    playOnCreateBox.setBounds (r.removeFromTop (34));

    r.removeFromTop (10);
    infoLabel.setBounds (r.removeFromTop (50));
}

//==============================================================================
ConfigPanel::AvisosPage::AvisosPage()
{
    setTitle (tr (Txt::AvisosGuia));

    auto option = [this] (CafCheckBox& box, const juce::String& text, bool value, std::function<void (bool)> store)
    {
        box.setButtonText (text);
        box.setToggleState (value, juce::dontSendNotification);
        box.onClick = [&box, store] { store (box.getToggleState()); };
        addAndMakeVisible (box);
    };

    // Na ordem combinada com o DJ (03/12).
    option (speechBox,   tr (Txt::FalarValorFadersKnobsVolume), Settings::controllerSpeech(), [] (bool v) { Settings::setControllerSpeech (v); });
    option (tempoBpmBox, tr (Txt::FalarBpmAoMexerFader), Settings::speakTempoBpm(), [] (bool v) { Settings::setSpeakTempoBpm (v); });
    option (durationBox, tr (Txt::InformarDuracaoFaixaAoCarrega), Settings::speakDurationOnLoad(), [] (bool v) { Settings::setSpeakDurationOnLoad (v); });
    option (bpmBox,      tr (Txt::InformarBpmFaixaAoCarrega), Settings::speakBpmNotices(), [] (bool v) { Settings::setSpeakBpmNotices (v); });

    // O tom (decisao do DJ, 06/12): uma caixa de escolha com as 5 formas, no lugar da caixa de marcar.
    keyLabel.setText (tr (Txt::TomFormatoTitulo), juce::dontSendNotification);
    keyLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (keyLabel);
    keyFormatBox.setTitle (tr (Txt::TomFormatoTitulo));
    keyFormatBox.setHelpText (tr (Txt::TomFormatoHint));
    keyFormatBox.setOptions ({ tr (Txt::TomNaoInformar), tr (Txt::TomCamelot), tr (Txt::TomNotacao), tr (Txt::TomCifra), tr (Txt::TomAmbas) },
                             Settings::keyFormat());
    keyFormatBox.onChange = [this] { Settings::setKeyFormat (keyFormatBox.getSelectedIndex()); };
    addAndMakeVisible (keyFormatBox);
    option (yearBox,     tr (Txt::InformarAnoFaixa), Settings::speakYearOnLoad(), [] (bool v) { Settings::setSpeakYearOnLoad (v); });
    option (folderBox,   tr (Txt::InformarNumeroItensAoEntrar), Settings::speakFolderCount(), [] (bool v) { Settings::setSpeakFolderCount (v); });
    // Biblioteca, 0.82 (plano de 06/12): o tom na lista e a ordem de cada pasta.
    option (keyListBox,  tr (Txt::InformarTomNaLista), Settings::speakKeyInList(), [] (bool v) { Settings::setSpeakKeyInList (v); });
    orderLabel.setText (tr (Txt::OrdemDasPastasTitulo), juce::dontSendNotification);
    orderLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (orderLabel);
    orderBox.setTitle (tr (Txt::OrdemDasPastasTitulo));
    orderBox.setOptions ({ tr (Txt::MesmaOrdemTodasPastas), tr (Txt::LembrarOrdemCadaPasta) }, Settings::libraryOrderPerFolder() ? 1 : 0);
    orderBox.onChange = [this] { Settings::setLibraryOrderPerFolder (orderBox.getSelectedIndex() == 1); };
    addAndMakeVisible (orderBox);
    option (trackEndBox, tr (Txt::AvisarQuandoFaixaTermina), Settings::speakTrackEnd(), [] (bool v) { Settings::setSpeakTrackEnd (v); });
    option (thirtyBox,   tr (Txt::AvisarQuandoFaltam30Segundos), Settings::speakThirtySeconds(), [] (bool v) { Settings::setSpeakThirtySeconds (v); });
    option (loopBox,     tr (Txt::FalarLoopInLoopOut), Settings::speakLoopInOut(), [] (bool v) { Settings::setSpeakLoopInOut (v); });
    option (jogPosBox,   tr (Txt::FalarPosicaoAoGirarJog), Settings::speakJogPosition(), [] (bool v) { Settings::setSpeakJogPosition (v); });
    option (tapBpmBox,   tr (Txt::FalarBpmDoTap), Settings::speakTapBpm(), [] (bool v) { Settings::setSpeakTapBpm (v); });

    int order = 1;

    for (auto* c : std::initializer_list<juce::Component*> { &speechBox, &tempoBpmBox, &durationBox, &bpmBox, &keyFormatBox, &yearBox,
                                                             &folderBox, &keyListBox, &orderBox, &trackEndBox, &thirtyBox, &loopBox, &jogPosBox, &tapBpmBox })
        c->setExplicitFocusOrder (order++);
}

void ConfigPanel::AvisosPage::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void ConfigPanel::AvisosPage::resized()
{
    auto r = getLocalBounds().reduced (20);

    auto linha = [&r] (juce::Component& c) { c.setBounds (r.removeFromTop (32)); r.removeFromTop (4); };

    for (auto* box : { &speechBox, &tempoBpmBox, &durationBox, &bpmBox })
        linha (*box);

    {
        auto row = r.removeFromTop (36);
        keyLabel.setBounds (row.removeFromLeft (260));
        keyFormatBox.setBounds (row.removeFromLeft (360));
        r.removeFromTop (4);
    }

    for (auto* box : { &yearBox, &folderBox, &keyListBox })
        linha (*box);

    {
        auto row = r.removeFromTop (36);
        orderLabel.setBounds (row.removeFromLeft (260));
        orderBox.setBounds (row.removeFromLeft (360));
        r.removeFromTop (4);
    }

    for (auto* box : { &trackEndBox, &thirtyBox, &loopBox, &jogPosBox, &tapBpmBox })
        linha (*box);
}

//==============================================================================
ConfigPanel::NvdaPage::NvdaPage()
{
    setTitle (tr (Txt::NvdaGuia));

    // Voz do NVDA no fone: o CAF-DJ liga o canal sozinho (em meio segundo) quando ha fone.
    nvdaVoiceBox.setButtonText (tr (Txt::NvdaVoiceBox));
    nvdaVoiceBox.setHelpText (tr (Txt::NvdaVoiceHint));
    nvdaVoiceBox.setToggleState (Settings::nvdaVoiceInPhones(), juce::dontSendNotification);
    nvdaVoiceBox.onClick = [this]
    {
        const bool on = nvdaVoiceBox.getToggleState();
        Settings::setNvdaVoiceInPhones (on);

        if (! on)
            return;

        if (! NvdaVoice::addonInstalled())
            announce (tr (Txt::NvdaVoiceNoAddon));
        else if (Settings::masterPair() == Settings::phonesPair())
            announce (tr (Txt::NvdaVoiceNoPhones));
        else
            announce (tr (Txt::NvdaVoiceOn));
    };
    addAndMakeVisible (nvdaVoiceBox);

    // Quanto a voz abaixa com o knob de fone das mesas MIDI (0.75-beta5, pedido do DJ: de 5 em 5%, ate 95%).
    {
        juce::StringArray opcoes { tr (Txt::NvdaKnobNaoAbaixa) };
        for (int p = 5; p <= 95; p += 5)
            opcoes.add (juce::String (p) + "%");
        knobBox.setTitle (tr (Txt::NvdaKnobTitulo));
        knobBox.setHelpText (tr (Txt::NvdaKnobHint));
        knobBox.setOptions (opcoes, Settings::nvdaVoiceKnobDrop() / 5);
        knobBox.onChange = [this]
        {
            Settings::setNvdaVoiceKnobDrop (knobBox.getSelectedIndex() * 5);
            NvdaVoice::setKnobDropPercent (Settings::nvdaVoiceKnobDrop());
        };
        addAndMakeVisible (knobBox);
    }

    // So le a configuracao do NVDA, na hora do clique (o DJ pode ter acabado de mudar o perfil).
    nvdaButton.setButtonText (tr (Txt::NvdaButton));
    nvdaButton.setHelpText (tr (Txt::NvdaButtonHint));
    nvdaButton.onClick = [] { announce (NvdaInfo::describe (NvdaInfo::read())); };
    addAndMakeVisible (nvdaButton);

    addonButton.setButtonText (tr (Txt::NvdaAddonButton));
    addonButton.setHelpText (tr (Txt::NvdaAddonHint));
    addonButton.onClick = []
    {
        const auto file = NvdaVoice::addonFile();

        if (! file.existsAsFile())
        {
            announce (tr (Txt::NvdaAddonMissing, file.getFileName()));
            return;
        }

        announce (tr (Txt::NvdaAddonOpening));

        // Uma copia na pasta temporaria do Windows (0.75): no MSIX da loja a pasta do programa e
        // protegida, e o NVDA (outro programa) pode nao conseguir abrir o arquivo de la.
        const auto copia = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (file.getFileName());
        const auto abrir = file.copyFileTo (copia) ? copia : file;
        abrir.startAsProcess();     // o Windows entrega o arquivo ao NVDA, que pergunta se instala
    };
    addAndMakeVisible (addonButton);

    nvdaVoiceBox.setExplicitFocusOrder (1);
    knobBox.setExplicitFocusOrder (2);
    nvdaButton.setExplicitFocusOrder (3);
    addonButton.setExplicitFocusOrder (4);

    for (auto* b : { &nvdaButton, &addonButton })
    {
        b->setColour (juce::TextButton::buttonColourId, Tema::botao);
        b->setColour (juce::TextButton::textColourOffId, Tema::gelo);
    }
}

void ConfigPanel::NvdaPage::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void ConfigPanel::NvdaPage::resized()
{
    auto r = getLocalBounds().reduced (20);
    nvdaVoiceBox.setBounds (r.removeFromTop (34));
    r.removeFromTop (12);
    knobBox.setBounds (r.removeFromTop (40).removeFromLeft (360));
    r.removeFromTop (16);
    auto linha = r.removeFromTop (40);
    nvdaButton.setBounds (linha.removeFromLeft (260));
    linha.removeFromLeft (12);
    addonButton.setBounds (linha.removeFromLeft (260));
}

//==============================================================================
ConfigPanel::ControllerPage::ControllerPage (juce::AudioDeviceManager& deviceManager)
    : dm (deviceManager)
{
    setTitle (tr (Txt::Controladora));

    statusLabel.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    statusLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (statusLabel);

    // Avisos falados opcionais.
    auto option = [this] (CafCheckBox& box, const juce::String& text, bool value, std::function<void (bool)> store)
    {
        box.setButtonText (text);
        box.setToggleState (value, juce::dontSendNotification);
        box.onClick = [&box, store] { store (box.getToggleState()); };
        addAndMakeVisible (box);
    };

    option (faderStartBox, tr (Txt::FaderStartCurto), Settings::faderStart(), [] (bool v) { Settings::setFaderStart (v); });
    faderStartBox.setHelpText (tr (Txt::FaderStartDica));   // 0.81-beta3: a explicacao depois do estado
    option (quantizeLoopBox, tr (Txt::QuantizeNosLoopsBeatJump), Settings::loopQuantize(), [] (bool v) { Settings::setLoopQuantize (v); });
    option (keyLockBox,  tr (Txt::KeyLockOnStartBox), Settings::keyLockOnStart(), [] (bool v) { Settings::setKeyLockOnStart (v); });
    option (vinylBox,    tr (Txt::VinylModeFaixaParadaJog), Settings::vinylMode(), [] (bool v) { Settings::setVinylMode (v); });
    option (backspinBox, tr (Txt::BackspinAoSoltarJog), Settings::jogBackspin(), [] (bool v) { Settings::setJogBackspin (v); });
    backspinBox.setHelpText (tr (Txt::BackspinAoSoltarJogDica));   // 0.80-beta4: a explicacao depois do estado
    option (loadCueBox,  tr (Txt::CarregouLigaCueFone), Settings::loadSetsPhonesCue(), [] (bool v) { Settings::setLoadSetsPhonesCue (v); });

    curveLabel.setText (tr (Txt::CurvaCrossfader), juce::dontSendNotification);
    curveLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (curveLabel);
    curveBox.setTitle (tr (Txt::CurvaCrossfader));
    curveBox.setOptions ({ tr (Txt::SuaveFaixasMisturamAosPoucos),
                           tr (Txt::CompletaCentroDuasVolumeCheio),
                           tr (Txt::CorteFaixaEntraHoraScratch),
                           tr (Txt::CurvaDesligado) }, Settings::crossfaderCurve());
    curveBox.onChange = [this]
    {
        Settings::setCrossfaderCurve (curveBox.getSelectedIndex());

        if (auto* mixer = MixerPanel::current())
            mixer->reapplyCrossfaderCurve();

        announce (curveBox.choiceText());
    };
    addAndMakeVisible (curveBox);

    jogLabel.setText (tr (Txt::JogSensibilidade), juce::dontSendNotification);
    jogLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (jogLabel);
    jogBox.setTitle (tr (Txt::JogSensibilidade));
    jogBox.setOptions ({ tr (Txt::JogMuitoLeve), tr (Txt::JogLeve), tr (Txt::JogNormal),
                         tr (Txt::JogForte), tr (Txt::JogMuitoForte) }, Settings::jogSensitivity());
    loadTocandoLabel.setText (tr (Txt::CarregarDeckTocando), juce::dontSendNotification);
    loadTocandoLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (loadTocandoLabel);
    loadTocandoBox.setTitle (tr (Txt::CarregarDeckTocando));
    loadTocandoBox.setOptions ({ tr (Txt::LoadTocandoRecusar), tr (Txt::LoadTocandoParar),
                                 tr (Txt::LoadTocandoPerguntar), tr (Txt::LoadTocandoForaDoAr) }, Settings::loadWhilePlaying());
    loadTocandoBox.onChange = [this]
    {
        Settings::setLoadWhilePlaying (loadTocandoBox.getSelectedIndex());
        announce (loadTocandoBox.choiceText());
    };
    addAndMakeVisible (loadTocandoBox);

    jogBox.onChange = [this]
    {
        Settings::setJogSensitivity (jogBox.getSelectedIndex());
        announce (jogBox.choiceText());
    };
    addAndMakeVisible (jogBox);

    // Mapa da controladora (0.76-beta2): primeiro a mesa, depois o modelo do mapa dela.
    deviceLabel.setText (tr (Txt::MapaMesa), juce::dontSendNotification);
    deviceLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (deviceLabel);
    deviceBox.setTitle (tr (Txt::MapaMesa));
    deviceBox.onChange = [this]
    {
        syncModelBox();
        // So a opcao escolhida, sem o nome da caixa nem a posicao (pedido do DJ, 07/12).
        announce (deviceBox.choiceText());
    };
    addAndMakeVisible (deviceBox);

    modelLabel.setText (tr (Txt::MapaControladora), juce::dontSendNotification);
    modelLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (modelLabel);
    modelBox.setTitle (tr (Txt::MapaControladora));
    models = ControllerMap::allModels();
    // O modelo so vale quando o foco sai da caixa (Tab) ou o Config fecha (0.80, pedido do DJ em 11/12):
    // cada troca reconecta a mesa, e andar pela lista com as setas reconectava ~50 vezes por minuto.
    modelBox.onChange = [this]
    {
        if (device().isEmpty())
            return;

        modeloPendente = true;
        announce (modelBox.choiceText());      // so o modelo (pedido do DJ, 07/12)
    };
    modelBox.onFocusLost = [this] { aplicarModelo(); };
    addAndMakeVisible (modelBox);
    refreshDevices();

    int order = 1;

    for (juce::Component* c : std::initializer_list<juce::Component*> { &deviceBox, &modelBox, &curveBox, &jogBox, &loadTocandoBox, &invertTempoBox, &keyLockBox, &vinylBox, &backspinBox,
                                                                        &loadCueBox, &faderStartBox, &quantizeLoopBox, &micBox })
        c->setExplicitFocusOrder (order++);

    invertTempoBox.setButtonText (tr (Txt::InverterSentidoFaderTempo));
    invertTempoBox.setHelpText (tr (Txt::MarqueFaderTempoAcelerarLado));
    invertTempoBox.setToggleState (Settings::controllerTempoInverted(), juce::dontSendNotification);
    invertTempoBox.onClick = [this] { Settings::setControllerTempoInverted (invertTempoBox.getToggleState()); };
    addAndMakeVisible (invertTempoBox);

    infoLabel.setText (tr (Txt::ControllerInfo), juce::dontSendNotification);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (infoLabel);

    // Microfone da controladora (veio do Audio na beta8): abre a entrada de som da mesma placa (a FLX4 manda o microfone pelo USB).
    micBox.setButtonText (tr (Txt::MicBox));
    micBox.setHelpText (tr (Txt::MicHint));
    micBox.setToggleState (Settings::micEnabled(), juce::dontSendNotification);
    micBox.onClick = [this]
    {
        const bool on = micBox.getToggleState();
        Settings::setMicEnabled (on);
        const auto error = AudioMemory::applyMic (dm);
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        dm.getAudioDeviceSetup (setup);

        if (! on)
            announce (tr (Txt::MicBoxOff));
        else if (error.isNotEmpty())
            announce (tr (Txt::MicBoxError, error));
        else if (setup.inputDeviceName.isEmpty())
            announce (tr (Txt::MicBoxNotFound));
        else
            announce (tr (Txt::MicBoxOn, setup.inputDeviceName));
    };
    addAndMakeVisible (micBox);

    timerCallback();
    startTimer (1000);
}

juce::String ConfigPanel::ControllerPage::device() const
{
    return juce::isPositiveAndBelow (deviceBox.getSelectedIndex(), devices.size()) ? devices[deviceBox.getSelectedIndex()] : juce::String();
}

ConfigPanel::ControllerPage::~ControllerPage()
{
    aplicarModelo();
}

void ConfigPanel::ControllerPage::aplicarModelo()
{
    if (! modeloPendente)
        return;

    modeloPendente = false;
    const auto d = device();

    if (d.isEmpty())
        return;

    const int i = modelBox.getSelectedIndex() - 1;     // 0 = Automatico
    Settings::setControllerModelFor (ControllerMap::baseDeviceName (d),
                                     juce::isPositiveAndBelow (i, (int) models.size()) ? models[(size_t) i].id : juce::String());

    if (auto* hub = ControllerHub::current())
    {
        hub->reloadUserMaps();
        hub->reconnectOthers();
    }
}

void ConfigPanel::ControllerPage::refreshDevices()
{
    const auto now = ControllerHub::availableDevices();

    if (now == devices && ! deviceBox.getItems().isEmpty())
        return;

    aplicarModelo();        // a lista de mesas mudou: a escolha pendente vale para a mesa em que foi feita
    const auto previous = device();
    devices = now;

    // A mesa reconhecida (ou com mapa escolhido) vem primeiro selecionada.
    int selected = devices.indexOf (previous);

    for (int i = 0; selected < 0 && i < devices.size(); ++i)
        if (ControllerMap::knownModel (devices[i]).isNotEmpty())
            selected = i;

    deviceBox.setOptions (devices.isEmpty() ? juce::StringArray (tr (Txt::NenhumaControladoraMidiConectada)) : devices,
                          juce::jmax (0, selected));
    syncModelBox();
}

void ConfigPanel::ControllerPage::syncModelBox()
{
    juce::StringArray names;
    const auto d = device();
    const auto automatic = d.isNotEmpty() ? ControllerMap::autoModel (d) : juce::String();
    names.add (automatic.isNotEmpty() ? tr (Txt::MapaAutomaticoReconhecida, automatic) : tr (Txt::MapaAutomatico));

    for (auto& m : models)
        names.add (m.experimental ? tr (Txt::MapaExperimental, m.label) : m.label);

    const auto chosen = d.isNotEmpty() ? Settings::controllerModelFor (ControllerMap::baseDeviceName (d)) : juce::String();
    int index = 0;

    for (size_t i = 0; i < models.size(); ++i)
        if (models[i].id == chosen)
            index = (int) i + 1;

    modelBox.setOptions (names, index);
    modelBox.setEnabled (d.isNotEmpty());
}

void ConfigPanel::ControllerPage::timerCallback()
{
    refreshDevices();

    const auto name = ControllerHub::current() != nullptr ? ControllerHub::current()->connectedName() : juce::String();
    statusLabel.setText (name.isNotEmpty() ? tr (Txt::ConnectedIs, name) : tr (Txt::NenhumaControladoraConectada),
                         juce::dontSendNotification);
    curveBox.setHelpText (statusLabel.getText());
}

void ConfigPanel::ControllerPage::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void ConfigPanel::ControllerPage::resized()
{
    auto r = getLocalBounds().reduced (20);
    statusLabel.setBounds (r.removeFromTop (30));
    r.removeFromTop (8);
    auto deviceRow = r.removeFromTop (34);
    deviceLabel.setBounds (deviceRow.removeFromLeft (190));
    deviceBox.setBounds (deviceRow);
    r.removeFromTop (4);
    auto modelRow = r.removeFromTop (34);
    modelLabel.setBounds (modelRow.removeFromLeft (190));
    modelBox.setBounds (modelRow);
    r.removeFromTop (4);
    auto curveRow = r.removeFromTop (34);
    curveLabel.setBounds (curveRow.removeFromLeft (190));
    curveBox.setBounds (curveRow);
    r.removeFromTop (4);
    auto jogRow = r.removeFromTop (34);
    jogLabel.setBounds (jogRow.removeFromLeft (190));
    jogBox.setBounds (jogRow);
    r.removeFromTop (4);
    auto loadRow = r.removeFromTop (34);
    loadTocandoLabel.setBounds (loadRow.removeFromLeft (190));
    loadTocandoBox.setBounds (loadRow);
    r.removeFromTop (6);

    for (auto* box : { &invertTempoBox, &keyLockBox, &vinylBox, &backspinBox, &loadCueBox, &faderStartBox, &quantizeLoopBox, &micBox })
    {
        box->setBounds (r.removeFromTop (29));
        r.removeFromTop (1);
    }

    r.removeFromTop (8);
    infoLabel.setBounds (r);
}

//==============================================================================
juce::StringArray ConfigPanel::desistir()
{
    // O que ainda nao foi aplicado (placa escolhida, modelo da controladora) fica de fora.
    for (auto& p : pages)
    {
        if (auto* a = dynamic_cast<AudioSettingsPanel*> (p.get()))
            a->cancelarPendente();
        else if (auto* c = dynamic_cast<ControllerPage*> (p.get()))
            c->cancelarPendente();
    }

    auto chaves = Settings::restaura (retratoAntes);

    // A placa de som: se mudou com o Config aberto, volta a de antes.
    juce::String audioAgora;

    if (auto xml = placas.createStateXml())
        audioAgora = xml->toString();

    if (audioAgora != audioAntes)
    {
        auto antes = juce::XmlDocument::parse (audioAntes);
        placas.initialise (0, 8, antes.get(), true);
        AudioMemory::applyRouting (placas);
        AudioMemory::applyMic (placas);
        chaves.add ("placa de som");
    }

    if (! chaves.isEmpty())
    {
        SlowLog::noteEvent ("Config: Esc desfez " + chaves.joinIntoString (", "));

        if (aoDesfazer)
            aoDesfazer (chaves);
    }

    return chaves;
}

ConfigPanel::ConfigPanel (juce::AudioDeviceManager& deviceManager, const juce::File& audioSettingsFile,
                          AutoCaf& autoCafEngine, bool openAutoCafExplorer, Section startSection)
    : placas (deviceManager), retratoAntes (Settings::retrato())
{
    if (auto xml = deviceManager.createStateXml())
        audioAntes = xml->toString();

    setTitle (tr (Txt::ConfigButton));
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);

    menu.setTitle (tr (Txt::SecoesConfig));
    menu.setRowHeight (30);     // 16 secoes cabem sem rolar (beta8)
    menu.setColour (juce::ListBox::backgroundColourId, Tema::fundoCtrl);
    menu.setExplicitFocusOrder (1);
    addAndMakeVisible (menu);

    // A ordem aqui tem que ser a mesma do enum Section. Cada secao so e montada ao ser aberta
    // (a secao Audio, por exemplo, consulta as placas de som do Windows, o que demora).
    const bool explorerNow = openAutoCafExplorer && startSection == autoCaf;
    juce::AudioDeviceManager* dm = &deviceManager;

    addSection (tr (Txt::LibraryName),    [] { return new LibraryPage(); });
    addSection (tr (Txt::AutoCafTitle),   [&autoCafEngine, explorerNow]
    {
        auto* p = new AutoCafPanel (autoCafEngine, explorerNow);
        p->embedInConfig();
        return p;
    });
    addSection (tr (Txt::OpcoesAutoCaf),  [] { return new AutoCafPage(); });
    addSection (tr (Txt::ModeSampler),    [] { return new SamplerPage(); });
    addSection (tr (Txt::EffectsLabel),   [] { return new EffectsPage(); });
    addSection (tr (Txt::Controladora),   [dm = &deviceManager] { return new ControllerPage (*dm); });
    addSection (tr (Txt::AvisosGuia),     [] { return new AvisosPage(); });
    addSection (tr (Txt::Mappers),        [] { return new MappersPage(); });
    addSection (tr (Txt::Aparencia),      [] { return new AppearancePage(); });
    addSection (tr (Txt::ModeRecord),     [] { return new RecordingPage(); });
    addSection (tr (Txt::Audio),          [dm, audioSettingsFile]
    {
        auto* p = new AudioSettingsPanel (*dm, audioSettingsFile);
        p->embedInConfig();
        return p;
    });
    addSection (tr (Txt::LanguagesSection), [] { return new LanguagePage(); });
    addSection (tr (Txt::StemsGuia),      [] { return new StemsPage(); });
    addSection (tr (Txt::Avancado),       [] { return new AdvancedPage(); });
    addSection (tr (Txt::NvdaGuia),       [] { return new NvdaPage(); });
    addSection (tr (Txt::Sobre),          [] { return new AboutPage(); });

    menu.updateContent();

    closeButton.setButtonText (tr (Txt::Apply));
    closeButton.getProperties().set ("principal", true);
    closeButton.onClick = [this] { closeParentDialog (*this); };
    closeButton.setColour (juce::TextButton::buttonColourId, Tema::botao);
    closeButton.setColour (juce::TextButton::textColourOffId, Tema::gelo);
    closeButton.setExplicitFocusOrder (3);
    addAndMakeVisible (closeButton);

    startedOnSection = startSection != library;

    {
        const juce::ScopedValueSetter<bool> q (quiet, true);
        menu.selectRow ((int) startSection);
    }

    showSection ((int) startSection, false, false);
    setSize (900, 650);
}

void ConfigPanel::addSection (const juce::String& name, std::function<juce::Component*()> makePage)
{
    names.add (name);
    makers.push_back (std::move (makePage));
    pages.emplace_back();
}

juce::Component* ConfigPanel::page (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) pages.size()))
        return nullptr;

    if (pages[(size_t) index] == nullptr)
    {
        const SlowLog::Scope slow ("abrir a secao " + names[index] + " do Config");
        pages[(size_t) index].reset (makers[(size_t) index]());
        auto* p = pages[(size_t) index].get();
        p->setExplicitFocusOrder (2);   // depois do menu, antes do Aplicar
        addChildComponent (p);
        p->setBounds (pageArea);
    }

    return pages[(size_t) index].get();
}

juce::String ConfigPanel::describeSection (int index) const
{
    return tr (Txt::SectionOf, names[index], index + 1, names.size());
}

void ConfigPanel::showSection (int index, bool speak, bool focusControls)
{
    if (names.isEmpty())
        return;

    index = (index % names.size() + names.size()) % names.size();
    current = index;

    page (index);

    for (size_t i = 0; i < pages.size(); ++i)
        if (pages[i] != nullptr)
            pages[i]->setVisible ((int) i == index);

    if (menu.getSelectedRow() != index)
    {
        const juce::ScopedValueSetter<bool> q (quiet, true);
        menu.selectRow (index);
    }

    resized();

    if (speak)
        announce (describeSection (index));

    if (focusControls)
        focusCurrentPage();
}

void ConfigPanel::focusFirst()
{
    // Aberto pelo F2 (Audio) ou F4 (Auto-CAF): o foco vai direto para os controles da secao.
    if (startedOnSection)
    {
        startedOnSection = false;
        focusCurrentPage();
        return;
    }

    // Ao abrir pelo F3, o foco fica no menu: setas escolhem a secao, Tab vai para os controles.
    const juce::ScopedValueSetter<bool> q (quiet, true);
    menu.grabKeyboardFocus();
}

void ConfigPanel::focusCurrentPage()
{
    auto* content = page (current);

    if (auto* page = dynamic_cast<LibraryPage*> (content))
        page->focusFirst();
    else if (auto* page2 = dynamic_cast<AppearancePage*> (content))
        page2->focusFirst();
    else if (auto* pageRec = dynamic_cast<RecordingPage*> (content))
        pageRec->focusFirst();
    else if (auto* pageAbout = dynamic_cast<AboutPage*> (content))
        pageAbout->focusFirst();
    else if (auto* page3 = dynamic_cast<EffectsPage*> (content))
        page3->focusFirst();
    else if (auto* page4 = dynamic_cast<AutoCafPage*> (content))
        page4->focusFirst();
    else if (auto* page5 = dynamic_cast<ControllerPage*> (content))
        page5->focusFirst();
    else if (auto* page6 = dynamic_cast<SamplerPage*> (content))
        page6->focusFirst();
    else if (auto* page7 = dynamic_cast<MappersPage*> (content))
        page7->focusFirst();
    else if (auto* page8 = dynamic_cast<AdvancedPage*> (content))
        page8->focusFirst();
    else if (auto* pageStems = dynamic_cast<StemsPage*> (content))
        pageStems->focusFirst();
    else if (auto* pageAvisos = dynamic_cast<AvisosPage*> (content))
        pageAvisos->focusFirst();
    else if (auto* pageNvda = dynamic_cast<NvdaPage*> (content))
        pageNvda->focusFirst();
    else if (auto* page11 = dynamic_cast<LanguagePage*> (content))
        page11->focusFirst();
    else if (auto* page9 = dynamic_cast<AutoCafPanel*> (content))
        page9->focusFirst();
    else if (auto* page10 = dynamic_cast<AudioSettingsPanel*> (content))
        page10->focusFirst();
}

void ConfigPanel::selectedRowsChanged (int lastRowSelected)
{
    if (quiet || lastRowSelected < 0)
        return;

    showSection (lastRowSelected, true, false);
}

void ConfigPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, names.size()))
        return;

    g.fillAll (selected ? Tema::selecao : Tema::painel);
    g.setColour (Tema::gelo);
    g.setFont (juce::FontOptions (19.0f, selected ? juce::Font::bold : juce::Font::plain));
    g.drawText (names[row], 14, 0, width - 20, height, juce::Justification::centredLeft, true);
}

bool ConfigPanel::SectionMenu::keyPressed (const juce::KeyPress& key)
{
    const int before = getSelectedRow();
    const bool handled = juce::ListBox::keyPressed (key);

    const bool nav = key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey)
                  || key.isKeyCode (juce::KeyPress::homeKey) || key.isKeyCode (juce::KeyPress::endKey);

    // Na primeira ou na ultima secao, a seta repete a secao atual.
    if (nav && getSelectedRow() == before)
        announce (owner.describeSection (owner.current));

    return handled;
}

void ConfigPanel::SectionMenu::focusGained (FocusChangeType cause)
{
    juce::ListBox::focusGained (cause);

    if (! owner.quiet)
        announce (tr (Txt::MenuIs, owner.describeSection (owner.current)));
}

bool ConfigPanel::keyPressed (const juce::KeyPress& key)
{
    // F1 (uma ou duas vezes): o manual geral. Um segundo F1 logo depois nao abre outra janela.
    if (key.isKeyCode (juce::KeyPress::F1Key) && ! key.getModifiers().isAltDown())
    {
        static double ultimo = 0.0;
        const double agora = juce::Time::getMillisecondCounterHiRes();

        if (agora - ultimo > 1500.0 && abrirManual)
        {
            silenceSpeech();
            abrirManual();
        }

        ultimo = agora;
        return true;
    }

    if (key.isKeyCode (juce::KeyPress::tabKey) && key.getModifiers().isCtrlDown())
    {
        showSection (current + (key.getModifiers().isShiftDown() ? -1 : 1), true, true);
        return true;
    }

    return false;
}

void ConfigPanel::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void ConfigPanel::resized()
{
    auto r = getLocalBounds().reduced (10);
    closeButton.setBounds (r.removeFromBottom (44).withSizeKeepingCentre (200, 44));
    r.removeFromBottom (10);

    menu.setBounds (r.removeFromLeft (190));
    r.removeFromLeft (10);

    pageArea = r;

    for (auto& p : pages)
        if (p != nullptr)
            p->setBounds (r);
}
}

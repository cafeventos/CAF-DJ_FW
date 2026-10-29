#include "Dialogs.h"
#include "Loudness.h"
#include "Speech.h"
#include "Theme.h"
#include "Settings.h"
#include "Controller.h"
#include "MixerPanel.h"
#include "AudioMemory.h"
#include "Platform.h"
#include "AutoCafPanel.h"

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
        return juce::String (pair * 2 + 1) + " e " + juce::String (pair * 2 + 2);
    }

    juce::String channelsText (int outs)
    {
        int m = Settings::masterPair();
        const int h = Settings::phonesPair();

        if (m * 2 + 1 >= outs)
            m = 0;

        juce::String s = juce::String (outs) + T (" saídas. Master nos canais ") + pairText (m);

        if (h != m && h * 2 + 1 < outs)
            s << T (", fones nos canais ") << pairText (h) << ".";
        else if (outs < 4)
            s << T (". Sem saída separada para os fones.");
        else
            s << T (". Fones desligados: escolha um par diferente do master.");

        return s;
    }

    juce::String bufferText (int samples, double rate)
    {
        juce::String s = juce::String (samples) + T (" amostras");

        if (rate > 0)
            s << " (" << decimal (samples * 1000.0 / rate, 1) << " ms)";

        return s;
    }
}

//==============================================================================
AudioSettingsPanel::AudioSettingsPanel (juce::AudioDeviceManager& manager, juce::File settingsFile)
    : dm (manager), file (std::move (settingsFile))
{
    setTitle (T ("Áudio"));
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);

    auto setupBox = [this] (CafSelector& box, juce::Label& label, const juce::String& name)
    {
        label.setText (name, juce::dontSendNotification);
        label.attachToComponent (&box, true);
        label.setColour (juce::Label::textColourId, juce::Colours::white);
        label.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (label);

        box.setTitle (name);
        addAndMakeVisible (box);
    };

    setupBox (typeBox,   typeLabel,   T ("Tipo de driver"));
    setupBox (deviceBox, deviceLabel, T ("Placa"));
    setupBox (masterBox, masterLabel, T ("Master"));
    setupBox (phonesBox, phonesLabel, T ("Fones"));
    setupBox (rateBox,   rateLabel,   T ("Taxa de amostragem"));
    setupBox (bufferBox, bufferLabel, T ("Buffer (latência)"));
    setupBox (levelBox,  levelLabel,  T ("Nível do master"));

    // Volume (nao e efeito): nivel do master e ganho automatico por faixa.
    levelBox.setHelpText (T ("Folga para o volume físico da controladora"));
    levelBox.setOptions ({ "0 dB", "-3 dB", "-6 dB", "-9 dB", "-12 dB" }, juce::jlimit (0, 4, -Settings::masterLevelDb() / 3));
    levelBox.onChange = [this]
    {
        const int db = -3 * levelBox.getSelectedIndex();
        Settings::setMasterLevelDb (db);
        Loudness::setMasterLevelDb (db);
        announce (levelBox.describe());
    };

    autoGainBox.setButtonText (T ("Ganho automático: deixar todas as faixas no mesmo volume"));
    autoGainBox.setHelpText (T ("Mede o volume médio de cada faixa (LUFS, padrão EBU R128) e ajusta o deck para -14 LUFS, entre -12 e +6 dB, sem deixar o pico passar de -1 dB"));
    autoGainBox.setColour (juce::ToggleButton::textColourId, juce::Colours::white);
    autoGainBox.setColour (juce::ToggleButton::tickColourId, juce::Colours::white);
    autoGainBox.setColour (juce::ToggleButton::tickDisabledColourId, juce::Colours::white);
    autoGainBox.setToggleState (Settings::autoGain(), juce::dontSendNotification);
    autoGainBox.onClick = [this]
    {
        Settings::setAutoGain (autoGainBox.getToggleState());
        Loudness::setEnabled (autoGainBox.getToggleState());
    };
    addAndMakeVisible (autoGainBox);

    typeBox.onChange   = [this] { announce (typeBox.describe());   schedule ([this] { typeChosen(); }); };
    deviceBox.onChange = [this] { announce (deviceBox.describe()); schedule ([this] { deviceChosen(); }); };
    rateBox.onChange   = [this] { announce (rateBox.describe());   schedule ([this] { rateChosen(); }); };
    // Master e Fones so mudam o caminho do som: valem na hora, sem reabrir a placa.
    // Mesmo par nos dois: avisa na hora que o fone ficou desligado.
    auto samePairWarning = [this]
    {
        return masterBox.getSelectedIndex() == phonesBox.getSelectedIndex()
                   ? T (". Atenção: mesmo par do master, fones desligados") : juce::String();
    };
    masterBox.onChange = [this, samePairWarning] { routingChosen(); announce (masterBox.describe() + samePairWarning()); };
    phonesBox.onChange = [this, samePairWarning] { routingChosen(); announce (phonesBox.describe() + samePairWarning()); };
    bufferBox.onChange = [this] { announce (bufferBox.describe()); schedule ([this] { bufferChosen(); }); };

    for (auto* box : { &typeBox, &deviceBox, &rateBox, &bufferBox })
        box->onFocusLost = [this] { applyPending(); };

    infoLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (infoLabel);

    testButton.setButtonText (T ("Testar som"));
    testButton.onClick = [this]
    {
        dm.playTestSound();
        announce (T ("Tocando som de teste"));
    };
    addAndMakeVisible (testButton);

    defaultButton.setButtonText ("Default");
    defaultButton.setHelpText (T ("Restaura as configurações padrão do Windows"));
    defaultButton.onClick = [this] { restoreDefaults(); };
    addAndMakeVisible (defaultButton);

    closeButton.setButtonText (T ("Aplicar"));
    closeButton.onClick = [this] { closeParentDialog (*this); };
    addAndMakeVisible (closeButton);

    int order = 1;

    for (juce::Component* c : std::initializer_list<juce::Component*> { &typeBox, &deviceBox, &masterBox, &phonesBox, &rateBox,
                                                                        &bufferBox, &levelBox, &autoGainBox, &testButton, &defaultButton, &closeButton })
        c->setExplicitFocusOrder (order++);

    for (auto* b : { &testButton, &defaultButton, &closeButton })
    {
        b->setColour (juce::TextButton::buttonColourId, Brasil::azul);
        b->setColour (juce::TextButton::textColourOffId, Brasil::branco);
    }

    refresh();
    setSize (640, 480);
}

AudioSettingsPanel::~AudioSettingsPanel()
{
    applyPending();
    save();
}

void AudioSettingsPanel::schedule (std::function<void()> apply)
{
    pendingApply = std::move (apply);
    startTimer (600);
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
        infoLabel.setText (T ("Latência aproximada: ") + decimal (latencyMs, 1) + " ms.  " + channelsText (outs),
                           juce::dontSendNotification);
    }
    else
    {
        infoLabel.setText (T ("Nenhuma saída de áudio ativa"), juce::dontSendNotification);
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
    AudioMemory::remember (dm, true);
    refresh();
    announce (T ("Ativo: ") + describe (dm), false);
}

void AudioSettingsPanel::deviceChosen()
{
    if (updating)
        return;

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    dm.getAudioDeviceSetup (setup);
    setup.outputDeviceName = deviceBox.getText();
    setup.useDefaultOutputChannels = true;

    const auto error = applySetup (setup);
    if (error.isNotEmpty())
    {
        announce (T ("Não foi possível usar esta saída: ") + error);
        return;
    }

    // Placa ja conhecida: master e fones voltam como estavam nela.
    AudioMemory::applyRouting (dm);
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
        announce (T ("Erro: ") + error);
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
        announce (T ("Erro: ") + error);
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
        infoLabel.setText (T ("Latência aproximada: ") + decimal (latencyMs, 1) + " ms.  " + channelsText (outputCount (dm)),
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
    announce (T ("Configurações padrão restauradas. ") + describe (dm));
}

juce::String AudioSettingsPanel::describe (juce::AudioDeviceManager& manager)
{
    auto* device = manager.getCurrentAudioDevice();

    if (device == nullptr)
        return T ("Nenhuma saída de áudio ativa.");

    juce::String s;
    s << manager.getCurrentAudioDeviceType() << ", " << device->getName() << ", "
      << juce::roundToInt (device->getCurrentSampleRate()) << " Hz, "
      << T ("buffer ") << bufferText (device->getCurrentBufferSizeSamples(), device->getCurrentSampleRate()) << ". "
      << channelsText (device->getActiveOutputChannels().countNumberOfSetBits());
    return s;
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
    r.removeFromTop (8);

    infoLabel.setBounds (getLocalBounds().reduced (16).withY (r.getY()).withHeight (28));
    r.removeFromTop (40);

    auto buttons = getLocalBounds().reduced (16).removeFromBottom (44);
    const int w = buttons.getWidth() / 3;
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
    list.setTitle (T ("Atalhos do CAF-DJ"));
    list.setRowHeight (30);
    list.setColour (juce::ListBox::backgroundColourId, Brasil::branco);
    addAndMakeVisible (list);

    notepadButton.setButtonText (T ("Abrir no Bloco de Notas"));
    notepadButton.onClick = [this] { openInNotepad(); };
    addAndMakeVisible (notepadButton);

    closeButton.setButtonText (T ("Aplicar"));
    closeButton.onClick = [this] { closeParentDialog (*this); };
    addAndMakeVisible (closeButton);

    for (auto* b : { &notepadButton, &closeButton })
    {
        b->setColour (juce::TextButton::buttonColourId, Brasil::azul);
        b->setColour (juce::TextButton::textColourOffId, Brasil::branco);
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
        g.fillAll (Brasil::azul);

    g.setColour (selected ? Brasil::branco : (heading ? Brasil::verdeEscuro : juce::Colours::black));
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
        announce (T ("Não consegui abrir o Bloco de Notas."));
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
    setTitle (T ("Biblioteca"));

    folderLabel.setText (T ("Pasta padrão das músicas"), juce::dontSendNotification);
    addAndMakeVisible (folderLabel);

    folderBox.setTitle (T ("Pasta padrão das músicas"));
    folderBox.setHelpText (T ("É onde o carregar faixa começa a procurar"));
    folderBox.onChange = [this] { folderChosen(); };
    addAndMakeVisible (folderBox);

    browseButton.setButtonText ("Trocar");
    browseButton.onClick = [this] { browse(); };
    browseButton.setColour (juce::TextButton::buttonColourId, Brasil::azul);
    browseButton.setColour (juce::TextButton::textColourOffId, Brasil::branco);
    addAndMakeVisible (browseButton);

    folderLabel.setColour (juce::Label::textColourId, Brasil::azul);
    infoLabel.setColour (juce::Label::textColourId, juce::Colours::black);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (infoLabel);

    folderBox.setExplicitFocusOrder (1);
    browseButton.setExplicitFocusOrder (2);

    refresh();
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
         T ("Músicas do Windows (") + juce::File::getSpecialLocation (juce::File::userMusicDirectory).getFullPathName() + ")");

    // Unidades de disco: C:\, D:\, pen drives...
    juce::Array<juce::File> roots;
    juce::File::findFileSystemRoots (roots);

    for (auto& root : roots)
    {
        auto label = root.getVolumeLabel();
        add (root, root.getFullPathName() + (label.isNotEmpty() ? "  (" + label + ")" : juce::String()));
    }

    // Pasta escolhida pelo usuario que nao esta na lista
    add (current, current.getFullPathName());

    folderBox.setOptions (names, juce::jmax (0, folders.indexOf (current)));

    infoLabel.setText (T ("O botão Deck A e o botão Deck B abrem a busca de faixas nesta pasta.\n")
                       + T ("Atual: ") + current.getFullPathName(), juce::dontSendNotification);
}

void ConfigPanel::LibraryPage::folderChosen()
{
    const int index = folderBox.getSelectedIndex();

    if (updating || ! juce::isPositiveAndBelow (index, folders.size()))
        return;

    Settings::setMusicFolder (folders[index]);
    infoLabel.setText (T ("O botão Deck A e o botão Deck B abrem a busca de faixas nesta pasta.\n")
                       + T ("Atual: ") + folders[index].getFullPathName(), juce::dontSendNotification);
    announce (folderBox.describe());
}

void ConfigPanel::LibraryPage::browse()
{
    chooser = std::make_unique<juce::FileChooser> (T ("Escolha a pasta das músicas"), Settings::musicFolder());

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
    {
        auto folder = fc.getResult();

        if (! folder.isDirectory())
            return;

        Settings::setMusicFolder (folder);
        refresh();
        folderBox.grabKeyboardFocus();
        announce (T ("Pasta padrão: ") + folder.getFullPathName());
    });
}

void ConfigPanel::LibraryPage::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
}

void ConfigPanel::LibraryPage::resized()
{
    auto r = getLocalBounds().reduced (20);
    folderLabel.setBounds (r.removeFromTop (28));
    folderBox.setBounds (r.removeFromTop (38));
    r.removeFromTop (12);
    browseButton.setBounds (r.removeFromTop (40).withWidth (260));
    r.removeFromTop (16);
    infoLabel.setBounds (r.removeFromTop (60));
}

//==============================================================================
ConfigPanel::AppearancePage::AppearancePage()
{
    setTitle (T ("Aparência"));

    avatarLabel.setText (T ("DJ avatar no mixer"), juce::dontSendNotification);
    avatarLabel.setColour (juce::Label::textColourId, Brasil::azul);
    addAndMakeVisible (avatarLabel);

    avatarBox.setTitle (T ("DJ avatar"));
    avatarBox.setOptions ({ T ("DJ de óculos rosa"), T ("DJ Anderson Farias"), T ("Desligado") }, Settings::avatarStyle());
    avatarBox.onChange = [this]
    {
        Settings::setAvatarStyle (avatarBox.getSelectedIndex());
        announce (avatarBox.describe());
    };
    addAndMakeVisible (avatarBox);

    infoLabel.setText (T ("O DJ avatar dança no ritmo da música, para quem tem baixa visão.\n")
                       + T ("DJ Anderson Farias: depois de cada transição, ele comemora levantando o fone, ora numa mão, ora na outra."), juce::dontSendNotification);
    infoLabel.setColour (juce::Label::textColourId, juce::Colours::black);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (infoLabel);
}

void ConfigPanel::AppearancePage::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
}

void ConfigPanel::AppearancePage::resized()
{
    auto r = getLocalBounds().reduced (20);
    avatarLabel.setBounds (r.removeFromTop (28));
    avatarBox.setBounds (r.removeFromTop (38));
    r.removeFromTop (16);
    infoLabel.setBounds (r.removeFromTop (60));
}

//==============================================================================
ConfigPanel::RecordingPage::RecordingPage()
{
    setTitle (T ("Gravação"));

    waitBox.setButtonText (T ("Esperar o Play para começar a gravar"));
    waitBox.setHelpText (T ("Marcado: o Alt+I do modo Gravação deixa a gravação esperando, e ela começa quando um deck tocar"));
    waitBox.setToggleState (Settings::recordWaitForPlay(), juce::dontSendNotification);
    waitBox.onClick = [this] { Settings::setRecordWaitForPlay (waitBox.getToggleState()); };
    addAndMakeVisible (waitBox);

    folderLabel.setColour (juce::Label::textColourId, Brasil::azul);
    addAndMakeVisible (folderLabel);

    changeButton.setButtonText (T ("Trocar a pasta"));
    changeButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> (T ("Escolha a pasta das gravações"), Settings::recordFolder());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& fc)
        {
            auto folder = fc.getResult();

            if (! folder.isDirectory())
                return;

            Settings::setRecordFolder (folder);
            updateInfo();
            changeButton.grabKeyboardFocus();
            announce (T ("Pasta das gravações: ") + folder.getFullPathName());
        });
    };
    addAndMakeVisible (changeButton);

    openButton.setButtonText (T ("Abrir a pasta"));
    openButton.setHelpText (T ("Abre a pasta das gravações no Explorer"));
    openButton.onClick = []
    {
        auto folder = Settings::recordFolder();
        folder.createDirectory();
        folder.startAsProcess();
    };
    addAndMakeVisible (openButton);

    infoLabel.setText (T ("Modo Gravação: Shift+R (ou F11). Alt+I inicia, Alt+P para e salva, Alt+S fala a duração.\n")
                       + T ("Grava em WAV de 24 bits o som do master, sem depender do knob master da controladora. Cada gravação vira um arquivo com a data e a hora no nome."),
                       juce::dontSendNotification);
    infoLabel.setColour (juce::Label::textColourId, juce::Colours::black);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (infoLabel);

    updateInfo();
}

void ConfigPanel::RecordingPage::updateInfo()
{
    folderLabel.setText (T ("Pasta: ") + Settings::recordFolder().getFullPathName(), juce::dontSendNotification);
    changeButton.setHelpText (T ("Pasta atual: ") + Settings::recordFolder().getFullPathName());
}

void ConfigPanel::RecordingPage::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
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
    return T ("CAF-DJ: Cadê a Faixa DJ? — Versão ") + juce::String (ProjectInfo::versionString) + "\n\n"
         + T ("Idealizado por DJ Anderson Farias para aproximar mais pessoas cegas ou com baixa visão do universo da discotecagem. ")
         + T ("Sem abrir mão de ferramentas completas como o VirtualDJ, o CAF-DJ nasce como uma alternativa leve, acessível e intuitiva, ")
         + T ("desenvolvida para tornar o aprendizado e a prática da mixagem cada vez mais inclusivos.");
}

void ConfigPanel::AboutPage::AboutText::focusGained (FocusChangeType cause)
{
    juce::TextEditor::focusGained (cause);

    // O NVDA fala so o nome do campo; o CAF-DJ le o texto inteiro logo depois (sem cortar o NVDA).
    juce::Component::SafePointer<AboutText> safe (this);
    juce::Timer::callAfterDelay (400, [safe]
    {
        if (safe != nullptr && safe->hasKeyboardFocus (false))
            announce (aboutText(), false);
    });
}

ConfigPanel::AboutPage::AboutPage()
{
    setTitle (T ("Sobre"));

    text.setTitle (T ("Sobre o CAF-DJ"));
    text.setMultiLine (true, true);
    text.setReadOnly (true);
    text.setCaretVisible (false);
    text.setScrollbarsShown (true);
    text.setPopupMenuEnabled (false);
    // Letra grande, preto no branco (contraste alto), com margem confortavel.
    text.setFont (juce::FontOptions (22.0f));
    text.setIndents (14, 12);
    text.setColour (juce::TextEditor::backgroundColourId, juce::Colours::white);
    text.setColour (juce::TextEditor::textColourId, juce::Colours::black);
    text.setColour (juce::TextEditor::outlineColourId, Brasil::azul);
    text.setColour (juce::TextEditor::focusedOutlineColourId, Brasil::verde);
    text.setColour (juce::TextEditor::highlightColourId, Brasil::amarelo);
    text.setColour (juce::TextEditor::highlightedTextColourId, juce::Colours::black);
    text.setText (aboutText(), false);
    addAndMakeVisible (text);
}

void ConfigPanel::AboutPage::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
}

void ConfigPanel::AboutPage::resized()
{
    text.setBounds (getLocalBounds().reduced (20));
}

//==============================================================================
ConfigPanel::AdvancedPage::AdvancedPage()
{
    setTitle (T ("Avançado"));

    loopMidiBox.setButtonText (T ("Fechar o loopMIDI enquanto o CAF-DJ estiver aberto (evita conflito com algumas controladoras)"));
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

                announce (T ("loopMIDI fechado. Controladoras conectadas de novo"));
            }
            else
            {
                announce (T ("O loopMIDI não está aberto agora"));
            }
        }
        else
        {
            platform::restartLoopMidi();
        }
    };
    addAndMakeVisible (loopMidiBox);

    // O mesmo que tirar e religar o cabo, para a controladora que nao responde.
    reconnectButton.setButtonText (T ("Reconectar controladoras"));
    reconnectButton.setHelpText (T ("Fecha e abre de novo a ligação com as controladoras, como tirar e religar o cabo"));
    reconnectButton.onClick = []
    {
        if (auto* hub = ControllerHub::current())
        {
            hub->reconnectOthers();
            announce (T ("Controladoras reconectadas"));
        }
    };
    addAndMakeVisible (reconnectButton);

    infoLabel.setText (T ("O loopMIDI cria portas MIDI virtuais (usadas, por exemplo, com o rekordbox). ")
                       + T ("Com ele aberto, algumas controladoras, como a Numark Mixtrack Pro, conectam mas não mandam nenhum comando.\n")
                       + T ("Marcado: o CAF-DJ fecha o loopMIDI ao abrir e o abre de novo ao sair."), juce::dontSendNotification);
    infoLabel.setColour (juce::Label::textColourId, juce::Colours::black);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (infoLabel);
}

void ConfigPanel::AdvancedPage::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
}

void ConfigPanel::AdvancedPage::resized()
{
    auto r = getLocalBounds().reduced (20);
    loopMidiBox.setBounds (r.removeFromTop (54));
    r.removeFromTop (8);
    reconnectButton.setBounds (r.removeFromTop (40).removeFromLeft (300));
    r.removeFromTop (12);
    infoLabel.setBounds (r.removeFromTop (110));
}

//==============================================================================
ConfigPanel::EffectsPage::EffectsPage()
{
    setTitle (T ("Efeitos"));

    titleLabel.setText (T ("Ao carregar uma faixa"), juce::dontSendNotification);
    titleLabel.setColour (juce::Label::textColourId, Brasil::azul);
    addAndMakeVisible (titleLabel);

    resetEffects.setButtonText (T ("Zerar efeitos ao carregar nova faixa"));
    resetEffects.setToggleState (Settings::resetEffectsOnLoad(), juce::dontSendNotification);
    resetEffects.onClick = [this] { Settings::setResetEffectsOnLoad (resetEffects.getToggleState()); };
    addAndMakeVisible (resetEffects);

    resetEq.setButtonText (T ("Zerar equalizador ao carregar nova faixa"));
    resetEq.setToggleState (Settings::resetEqOnLoad(), juce::dontSendNotification);
    resetEq.onClick = [this] { Settings::setResetEqOnLoad (resetEq.getToggleState()); };
    addAndMakeVisible (resetEq);

    startBox.setButtonText (T ("Pôr a agulha onde o som começa ao carregar nova faixa"));
    startBox.setHelpText (T ("Pula o silêncio do início da faixa; o cue também fica ali"));
    startBox.setToggleState (Settings::startAtSound(), juce::dontSendNotification);
    startBox.onClick = [this] { Settings::setStartAtSound (startBox.getToggleState()); };
    addAndMakeVisible (startBox);

    infoLabel.setText (T ("Efeitos: Filtro LP, Eco, Reverb, Filtro HP, Flanger, Phaser e Loop Out. Equalizador: agudo, médio e grave.\n")
                       + T ("Vale para o Deck A e para o Deck B. Espaço marca e desmarca."), juce::dontSendNotification);
    infoLabel.setColour (juce::Label::textColourId, juce::Colours::black);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (infoLabel);

    resetEffects.setExplicitFocusOrder (1);
    resetEq.setExplicitFocusOrder (2);
    startBox.setExplicitFocusOrder (3);
}

void ConfigPanel::EffectsPage::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
}

void ConfigPanel::EffectsPage::resized()
{
    auto r = getLocalBounds().reduced (20);
    titleLabel.setBounds (r.removeFromTop (28));
    resetEffects.setBounds (r.removeFromTop (36));
    r.removeFromTop (6);
    resetEq.setBounds (r.removeFromTop (36));
    r.removeFromTop (6);
    startBox.setBounds (r.removeFromTop (36));
    r.removeFromTop (16);
    infoLabel.setBounds (r.removeFromTop (50));
}

//==============================================================================
ConfigPanel::AutoCafPage::AutoCafPage()
{
    setTitle ("Auto-CAF");

    fadeField.setValue (Settings::autoCafFadeSeconds());
    fadeField.onChange = [this] { Settings::setAutoCafFadeSeconds (fadeField.getValue()); };
    addAndMakeVisible (fadeField);

    shuffleBox.setButtonText (T ("Aleatório no início"));
    shuffleBox.setToggleState (Settings::autoCafShuffle(), juce::dontSendNotification);
    shuffleBox.onClick = [this] { Settings::setAutoCafShuffle (shuffleBox.getToggleState()); };
    addAndMakeVisible (shuffleBox);

    repeatBox.setButtonText (T ("Lista em loop"));
    repeatBox.setToggleState (Settings::autoCafRepeat(), juce::dontSendNotification);
    repeatBox.onClick = [this] { Settings::setAutoCafRepeat (repeatBox.getToggleState()); };
    addAndMakeVisible (repeatBox);

    cueBox.setButtonText (T ("Cue desliga Auto-CAF"));
    cueBox.setHelpText (T ("Desmarcado: durante o Auto-CAF o Cue fica bloqueado, para não parar a música por engano"));
    cueBox.setToggleState (Settings::autoCafCueStops(), juce::dontSendNotification);
    cueBox.onClick = [this] { Settings::setAutoCafCueStops (cueBox.getToggleState()); };
    addAndMakeVisible (cueBox);

    folderBox.setButtonText (T ("Lembrar última pasta usada"));
    folderBox.setToggleState (Settings::autoCafRememberFolder(), juce::dontSendNotification);
    folderBox.onClick = [this] { Settings::setAutoCafRememberFolder (folderBox.getToggleState()); };
    addAndMakeVisible (folderBox);


    fadeField.setExplicitFocusOrder (1);
    shuffleBox.setExplicitFocusOrder (2);
    repeatBox.setExplicitFocusOrder (3);
    cueBox.setExplicitFocusOrder (4);
    folderBox.setExplicitFocusOrder (5);
}

void ConfigPanel::AutoCafPage::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
    g.setColour (Brasil::azul);
    g.setFont (juce::FontOptions (16.0f));
    g.drawText ("Intervalo", 20, 14, 300, 22, juce::Justification::centredLeft);
}

void ConfigPanel::AutoCafPage::resized()
{
    auto r = getLocalBounds().reduced (20);
    r.removeFromTop (24);
    fadeField.setBounds (r.removeFromTop (38).withWidth (220));
    r.removeFromTop (12);

    for (auto* c : { &shuffleBox, &repeatBox, &cueBox, &folderBox })
    {
        c->setBounds (r.removeFromTop (34));
        r.removeFromTop (4);
    }

    r.removeFromTop (10);
    infoLabel.setBounds (r.removeFromTop (50));
}

//==============================================================================
ConfigPanel::ControllerPage::ControllerPage()
{
    setTitle ("Controladora");

    statusLabel.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    statusLabel.setColour (juce::Label::textColourId, Brasil::azul);
    addAndMakeVisible (statusLabel);

    speechBox.setButtonText (T ("Falar o valor dos faders e knobs (volume, EQ, filtro, crossfader...)"));
    speechBox.setToggleState (Settings::controllerSpeech(), juce::dontSendNotification);
    speechBox.onClick = [this] { Settings::setControllerSpeech (speechBox.getToggleState()); };
    addAndMakeVisible (speechBox);

    // Avisos falados opcionais.
    auto option = [this] (CafCheckBox& box, const juce::String& text, bool value, std::function<void (bool)> store)
    {
        box.setButtonText (text);
        box.setToggleState (value, juce::dontSendNotification);
        box.onClick = [&box, store] { store (box.getToggleState()); };
        addAndMakeVisible (box);
    };

    option (tempoBpmBox, T ("Falar o BPM ao mexer no fader de tempo (\"126 BPM\")"), Settings::speakTempoBpm(), [] (bool v) { Settings::setSpeakTempoBpm (v); });
    option (durationBox, T ("Informar a duração da faixa ao carregá-la"), Settings::speakDurationOnLoad(), [] (bool v) { Settings::setSpeakDurationOnLoad (v); });
    option (trackEndBox, T ("Avisar quando a faixa termina"), Settings::speakTrackEnd(), [] (bool v) { Settings::setSpeakTrackEnd (v); });
    option (thirtyBox,   T ("Avisar quando faltam 30 segundos"), Settings::speakThirtySeconds(), [] (bool v) { Settings::setSpeakThirtySeconds (v); });
    option (bpmBox,      T ("Informar o BPM da faixa ao carregá-la (e quando a detecção terminar)"), Settings::speakBpmNotices(), [] (bool v) { Settings::setSpeakBpmNotices (v); });
    option (keyBox,      T ("Informar o tom da faixa ao carregá-la"), Settings::speakKeyOnLoad(), [] (bool v) { Settings::setSpeakKeyOnLoad (v); });
    option (folderBox,   T ("Informar o número de itens ao entrar numa pasta"), Settings::speakFolderCount(), [] (bool v) { Settings::setSpeakFolderCount (v); });
    option (faderStartBox, T ("Fader start: subir o volume a partir do zero dá Play; descer até o zero volta ao cue"), Settings::faderStart(), [] (bool v) { Settings::setFaderStart (v); });
    option (quantizeLoopBox, T ("Quantize nos loops e no Beat Jump: tudo cai nas batidas da faixa"), Settings::loopQuantize(), [] (bool v) { Settings::setLoopQuantize (v); });
    option (loopBox,     T ("Falar Loop In e Loop Out"), Settings::speakLoopInOut(), [] (bool v) { Settings::setSpeakLoopInOut (v); });
    option (vinylBox,    T ("Vinyl mode: com a faixa parada, o jog toca o som enquanto gira"), Settings::vinylMode(), [] (bool v) { Settings::setVinylMode (v); });
    option (jogPosBox,   T ("Falar a posição ao girar o jog com a faixa parada"), Settings::speakJogPosition(), [] (bool v) { Settings::setSpeakJogPosition (v); });

    curveLabel.setText (T ("Curva do crossfader"), juce::dontSendNotification);
    curveLabel.setColour (juce::Label::textColourId, Brasil::azul);
    addAndMakeVisible (curveLabel);
    curveBox.setTitle (T ("Curva do crossfader"));
    curveBox.setOptions ({ T ("Suave: as faixas se misturam aos poucos"),
                           T ("Completa: no centro, as duas no volume cheio"),
                           T ("Corte: a faixa entra na hora, para scratch") }, Settings::crossfaderCurve());
    curveBox.onChange = [this]
    {
        Settings::setCrossfaderCurve (curveBox.getSelectedIndex());

        if (auto* mixer = MixerPanel::current())
            mixer->reapplyCrossfaderCurve();

        announce (curveBox.describe());
    };
    addAndMakeVisible (curveBox);

    int order = 1;

    for (juce::Component* c : std::initializer_list<juce::Component*> { &curveBox, &speechBox, &tempoBpmBox, &invertTempoBox, &vinylBox, &jogPosBox,
                                                                        &durationBox, &bpmBox, &keyBox, &folderBox, &faderStartBox, &quantizeLoopBox, &trackEndBox, &thirtyBox, &loopBox })
        c->setExplicitFocusOrder (order++);

    invertTempoBox.setButtonText (T ("Inverter o sentido do fader de tempo"));
    invertTempoBox.setHelpText (T ("Marque se o fader de tempo acelerar para o lado errado"));
    invertTempoBox.setToggleState (Settings::controllerTempoInverted(), juce::dontSendNotification);
    invertTempoBox.onClick = [this] { Settings::setControllerTempoInverted (invertTempoBox.getToggleState()); };
    addAndMakeVisible (invertTempoBox);

    infoLabel.setText (T ("Controladoras prontas: Pioneer DDJ-FLX4, Numark Mixtrack Pro e Hercules DJ Console RMX 2.\n")
                       + T ("Basta conectar o cabo. A fala acontece quando o controle para de se mexer.\n")
                       + T ("Outra controladora, ou um botão que você quer trocar: seção Mappers."), juce::dontSendNotification);
    infoLabel.setColour (juce::Label::textColourId, juce::Colours::black);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (infoLabel);

    timerCallback();
    startTimer (1000);
}

void ConfigPanel::ControllerPage::timerCallback()
{
    const auto name = ControllerHub::current() != nullptr ? ControllerHub::current()->connectedName() : juce::String();
    statusLabel.setText (name.isNotEmpty() ? T ("Conectada: ") + name : T ("Nenhuma controladora conectada"),
                         juce::dontSendNotification);
    speechBox.setHelpText (statusLabel.getText());
}

void ConfigPanel::ControllerPage::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
}

void ConfigPanel::ControllerPage::resized()
{
    auto r = getLocalBounds().reduced (20);
    statusLabel.setBounds (r.removeFromTop (30));
    r.removeFromTop (8);
    auto curveRow = r.removeFromTop (34);
    curveLabel.setBounds (curveRow.removeFromLeft (190));
    curveBox.setBounds (curveRow);
    r.removeFromTop (6);

    for (auto* box : { &speechBox, &tempoBpmBox, &invertTempoBox, &vinylBox, &jogPosBox, &durationBox, &bpmBox, &keyBox, &folderBox, &faderStartBox, &quantizeLoopBox, &trackEndBox, &thirtyBox, &loopBox })
    {
        box->setBounds (r.removeFromTop (29));
        r.removeFromTop (1);
    }

    r.removeFromTop (8);
    infoLabel.setBounds (r);
}

//==============================================================================
ConfigPanel::ConfigPanel (juce::AudioDeviceManager& deviceManager, const juce::File& audioSettingsFile,
                          AutoCaf& autoCafEngine, bool openAutoCafExplorer, Section startSection)
{
    setTitle ("Config");
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);

    menu.setTitle (T ("Seções do Config"));
    menu.setRowHeight (40);
    menu.setColour (juce::ListBox::backgroundColourId, Brasil::azul);
    menu.setExplicitFocusOrder (1);
    addAndMakeVisible (menu);

    // A ordem aqui tem que ser a mesma do enum Section.
    auto* autoCafPanel = new AutoCafPanel (autoCafEngine, openAutoCafExplorer && startSection == autoCaf);
    autoCafPanel->embedInConfig();
    auto* audioPanel = new AudioSettingsPanel (deviceManager, audioSettingsFile);
    audioPanel->embedInConfig();

    addSection (T ("Biblioteca"),           new LibraryPage());
    addSection ("Auto-CAF",                 autoCafPanel);
    addSection (T ("Opções do Auto-CAF"),   new AutoCafPage());
    addSection ("Sampler",                  new SamplerPage());
    addSection (T ("Efeitos"),              new EffectsPage());
    addSection ("Controladora",             new ControllerPage());
    addSection ("Mappers",                  new MappersPage());
    addSection (T ("Aparência"),            new AppearancePage());
    addSection (T ("Gravação"),             new RecordingPage());
    addSection (T ("Áudio"),                audioPanel);
    addSection (T ("Avançado"),             new AdvancedPage());
    addSection ("Sobre",                    new AboutPage());

    menu.updateContent();

    closeButton.setButtonText (T ("Aplicar"));
    closeButton.onClick = [this] { closeParentDialog (*this); };
    closeButton.setColour (juce::TextButton::buttonColourId, Brasil::azul);
    closeButton.setColour (juce::TextButton::textColourOffId, Brasil::branco);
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

void ConfigPanel::addSection (const juce::String& name, juce::Component* page)
{
    names.add (name);
    pages.add (page);
    page->setExplicitFocusOrder (2);   // depois do menu, antes do Aplicar
    addChildComponent (page);
}

juce::String ConfigPanel::describeSection (int index) const
{
    return names[index] + ", " + juce::String (index + 1) + T (" de ") + juce::String (names.size());
}

void ConfigPanel::showSection (int index, bool speak, bool focusControls)
{
    if (names.isEmpty())
        return;

    index = (index % names.size() + names.size()) % names.size();
    current = index;

    for (int i = 0; i < pages.size(); ++i)
        pages[i]->setVisible (i == index);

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
    auto* content = pages[current];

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

    g.fillAll (selected ? Brasil::branco : Brasil::azul);
    g.setColour (selected ? Brasil::azul : Brasil::branco);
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
        announce (T ("Menu: ") + owner.describeSection (owner.current));
}

bool ConfigPanel::keyPressed (const juce::KeyPress& key)
{
    if (key.isKeyCode (juce::KeyPress::tabKey) && key.getModifiers().isCtrlDown())
    {
        showSection (current + (key.getModifiers().isShiftDown() ? -1 : 1), true, true);
        return true;
    }

    return false;
}

void ConfigPanel::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
}

void ConfigPanel::resized()
{
    auto r = getLocalBounds().reduced (10);
    closeButton.setBounds (r.removeFromBottom (44).withSizeKeepingCentre (200, 44));
    r.removeFromBottom (10);

    menu.setBounds (r.removeFromLeft (190));
    r.removeFromLeft (10);

    for (auto* p : pages)
        p->setBounds (r);
}
}

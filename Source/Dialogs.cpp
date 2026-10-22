#include "Dialogs.h"
#include "Speech.h"
#include "Theme.h"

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

    auto setupBox = [this] (juce::ComboBox& box, juce::Label& label, const juce::String& name)
    {
        label.setText (name, juce::dontSendNotification);
        label.attachToComponent (&box, true);
        label.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (label);

        box.setTitle (name);
        addAndMakeVisible (box);
    };

    setupBox (typeBox,   typeLabel,   T ("Tipo de driver"));
    setupBox (deviceBox, deviceLabel, T ("Saída de áudio"));
    setupBox (rateBox,   rateLabel,   T ("Taxa de amostragem"));
    setupBox (bufferBox, bufferLabel, T ("Buffer (latência)"));

    typeBox.onChange   = [this] { typeChosen(); };
    deviceBox.onChange = [this] { deviceChosen(); };
    rateBox.onChange   = [this] { rateChosen(); };
    bufferBox.onChange = [this] { bufferChosen(); };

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

    closeButton.setButtonText (T ("Salvar e fechar"));
    closeButton.onClick = [this] { closeParentDialog (*this); };
    addAndMakeVisible (closeButton);

    typeBox.setExplicitFocusOrder (1);
    deviceBox.setExplicitFocusOrder (2);
    rateBox.setExplicitFocusOrder (3);
    bufferBox.setExplicitFocusOrder (4);
    testButton.setExplicitFocusOrder (5);
    defaultButton.setExplicitFocusOrder (6);
    closeButton.setExplicitFocusOrder (7);

    for (auto* b : { &testButton, &defaultButton, &closeButton })
    {
        b->setColour (juce::TextButton::buttonColourId, Brasil::azul);
        b->setColour (juce::TextButton::textColourOffId, Brasil::branco);
    }

    dm.addChangeListener (this);
    refresh();
    setSize (640, 380);
}

AudioSettingsPanel::~AudioSettingsPanel()
{
    dm.removeChangeListener (this);
    save();
}

void AudioSettingsPanel::save()
{
    if (auto xml = dm.createStateXml())
    {
        file.getParentDirectory().createDirectory();
        xml->writeTo (file);
    }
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
    typeBox.clear (juce::dontSendNotification);
    const auto& types = dm.getAvailableDeviceTypes();

    for (int i = 0; i < types.size(); ++i)
    {
        typeBox.addItem (types[i]->getTypeName(), i + 1);

        if (types[i]->getTypeName() == dm.getCurrentAudioDeviceType())
            typeBox.setSelectedId (i + 1, juce::dontSendNotification);
    }

    // Saidas
    deviceBox.clear (juce::dontSendNotification);
    juce::AudioDeviceManager::AudioDeviceSetup setup;
    dm.getAudioDeviceSetup (setup);

    if (auto* type = dm.getCurrentDeviceTypeObject())
    {
        const auto names = type->getDeviceNames (false);

        for (int i = 0; i < names.size(); ++i)
        {
            deviceBox.addItem (names[i], i + 1);

            if (names[i] == setup.outputDeviceName)
                deviceBox.setSelectedId (i + 1, juce::dontSendNotification);
        }
    }

    // Taxa e buffer
    rateBox.clear (juce::dontSendNotification);
    bufferBox.clear (juce::dontSendNotification);
    rates.clear();
    buffers.clear();

    if (auto* device = dm.getCurrentAudioDevice())
    {
        rates = device->getAvailableSampleRates();
        const double currentRate = device->getCurrentSampleRate();

        for (int i = 0; i < rates.size(); ++i)
        {
            rateBox.addItem (juce::String (juce::roundToInt (rates[i])) + " Hz", i + 1);

            if (std::abs (rates[i] - currentRate) < 1.0)
                rateBox.setSelectedId (i + 1, juce::dontSendNotification);
        }

        buffers = device->getAvailableBufferSizes();

        for (int i = 0; i < buffers.size(); ++i)
        {
            bufferBox.addItem (bufferText (buffers[i], currentRate), i + 1);

            if (buffers[i] == device->getCurrentBufferSizeSamples())
                bufferBox.setSelectedId (i + 1, juce::dontSendNotification);
        }

        const double latencyMs = (device->getOutputLatencyInSamples() + device->getCurrentBufferSizeSamples())
                                     * 1000.0 / juce::jmax (1.0, currentRate);
        infoLabel.setText (T ("Latência aproximada: ") + decimal (latencyMs, 1) + " ms", juce::dontSendNotification);
    }
    else
    {
        infoLabel.setText (T ("Nenhuma saída de áudio ativa"), juce::dontSendNotification);
    }

    rateBox.setEnabled (rateBox.getNumItems() > 0);
    bufferBox.setEnabled (bufferBox.getNumItems() > 0);
}

juce::String AudioSettingsPanel::applySetup (juce::AudioDeviceManager::AudioDeviceSetup& setup)
{
    juce::String error;
    {
        const juce::ScopedValueSetter<bool> guard (updating, true);
        error = dm.setAudioDeviceSetup (setup, true);
    }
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
    refresh();
    announce (T ("Tipo de driver: ") + name + ". " + describe (dm));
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
    announce (error.isEmpty() ? T ("Saída: ") + setup.outputDeviceName
                              : T ("Não foi possível usar esta saída: ") + error);
}

void AudioSettingsPanel::rateChosen()
{
    const int index = rateBox.getSelectedId() - 1;

    if (updating || ! juce::isPositiveAndBelow (index, rates.size()))
        return;

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    dm.getAudioDeviceSetup (setup);
    setup.sampleRate = rates[index];

    const auto error = applySetup (setup);
    announce (error.isEmpty() ? juce::String (juce::roundToInt (rates[index])) + " Hz"
                              : T ("Erro: ") + error);
}

void AudioSettingsPanel::bufferChosen()
{
    const int index = bufferBox.getSelectedId() - 1;

    if (updating || ! juce::isPositiveAndBelow (index, buffers.size()))
        return;

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    dm.getAudioDeviceSetup (setup);
    setup.bufferSize = buffers[index];

    const auto error = applySetup (setup);
    double rate = 0;

    if (auto* device = dm.getCurrentAudioDevice())
        rate = device->getCurrentSampleRate();

    announce (error.isEmpty() ? T ("Buffer ") + bufferText (buffers[index], rate)
                              : T ("Erro: ") + error);
}

void AudioSettingsPanel::restoreDefaults()
{
    {
        const juce::ScopedValueSetter<bool> guard (updating, true);

        if (dm.getAvailableDeviceTypes().size() > 0)
            dm.setCurrentAudioDeviceType (dm.getAvailableDeviceTypes()[0]->getTypeName(), true);

        dm.initialiseWithDefaultDevices (0, 2);
    }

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
      << T ("buffer ") << bufferText (device->getCurrentBufferSizeSamples(), device->getCurrentSampleRate()) << ".";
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

    for (auto* box : { &typeBox, &deviceBox, &rateBox, &bufferBox })
    {
        box->setBounds (r.removeFromTop (36));
        r.removeFromTop (12);
    }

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
    : fullText (text), list (T ("Atalhos"), this)
{
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);

    // Uma linha da ajuda = um item da lista (linhas vazias ficam de fora).
    lines.addLines (text);
    lines.removeEmptyStrings();

    list.setTitle (T ("Atalhos do CAF-DJ"));
    list.setRowHeight (30);
    list.setColour (juce::ListBox::backgroundColourId, Brasil::branco);
    addAndMakeVisible (list);

    notepadButton.setButtonText (T ("Abrir no Bloco de Notas"));
    notepadButton.onClick = [this] { openInNotepad(); };
    addAndMakeVisible (notepadButton);

    closeButton.setButtonText (T ("Fechar"));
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
    list.selectRow (0);
    list.grabKeyboardFocus();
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

void HelpViewer::openInNotepad()
{
    auto txt = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("CAF-DJ").getChildFile ("atalhos.txt");
    txt.getParentDirectory().createDirectory();
    txt.deleteFile();

    // UTF-8 com marca inicial, para o Bloco de Notas mostrar os acentos certinhos.
    if (juce::FileOutputStream out (txt); out.openedOk())
    {
        out.writeByte ((char) 0xEF); out.writeByte ((char) 0xBB); out.writeByte ((char) 0xBF);
        out.writeText (fullText.replace ("\n", "\r\n"), false, false, nullptr);
    }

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
}

// Secoes Sampler e Mappers da tela Config.
#include "Dialogs.h"
#include "Settings.h"
#include "Speech.h"
#include "Theme.h"
#include "Sampler.h"
#include "Controller.h"
#include "ControllerMap.h"

namespace cafdj
{
namespace
{
    void styleButton (CafButton& b)
    {
        b.setColour (juce::TextButton::buttonColourId, Brasil::azul);
        b.setColour (juce::TextButton::textColourOffId, Brasil::branco);
    }

    void styleInfo (juce::Label& l)
    {
        l.setColour (juce::Label::textColourId, juce::Colours::black);
        l.setJustificationType (juce::Justification::topLeft);
    }
}

//==============================================================================
ConfigPanel::SpeakingList::SpeakingList()
    : juce::ListBox ({}, nullptr)
{
    setModel (this);
    setRowHeight (30);
    setColour (juce::ListBox::backgroundColourId, Brasil::branco);
    setColour (juce::ListBox::outlineColourId, Brasil::azul);
    setOutlineThickness (1);
}

void ConfigPanel::SpeakingList::speakCurrent()
{
    if (getNumRows() == 0)
        announce (emptyText);
    else if (getSelectedRow() >= 0)
        announce (getNameForRow (getSelectedRow()));
}

void ConfigPanel::SpeakingList::refreshRows()
{
    const juce::ScopedValueSetter<bool> q (quiet, true);
    updateContent();
    repaint();
}

void ConfigPanel::SpeakingList::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool isSelected)
{
    if (isSelected)
        g.fillAll (Brasil::azul);

    g.setColour (isSelected ? Brasil::branco : juce::Colours::black);
    g.setFont (juce::FontOptions (17.0f));
    g.drawText (getNameForRow (row), 10, 0, width - 20, height, juce::Justification::centredLeft, true);
}

bool ConfigPanel::SpeakingList::keyPressed (const juce::KeyPress& key)
{
    const int before = getSelectedRow();
    const bool handled = juce::ListBox::keyPressed (key);

    const bool nav = key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey)
                  || key.isKeyCode (juce::KeyPress::homeKey) || key.isKeyCode (juce::KeyPress::endKey);

    if (nav && getSelectedRow() == before)
        speakCurrent();

    return handled;
}

void ConfigPanel::SpeakingList::focusGained (FocusChangeType cause)
{
    juce::ListBox::focusGained (cause);

    if (quiet)
        return;

    if (getSelectedRow() < 0 && getNumRows() > 0)
        selectRow (0);
    else
        speakCurrent();
}

//==============================================================================
// Sampler
//==============================================================================
ConfigPanel::SamplerPage::SamplerPage()
{
    setTitle ("Sampler");

    styleInfo (infoLabel);
    addAndMakeVisible (infoLabel);

    list.setTitle (T ("Sons do sampler"));
    list.emptyText = T ("Nenhum som. Use o botão Carregar");
    list.rows = [this] { return files.size(); };
    list.text = [this] (int row) { return rowText (row); };
    list.onDelete = [this] (int) { removeSelected(); };
    list.onEnter = [this] (int) { startRename(); };
    addAndMakeVisible (list);

    loadButton.setButtonText ("Carregar");
    loadButton.setHelpText (T ("Abre o Explorer. Dá para escolher vários sons de uma vez com Ctrl ou Shift. Eles são copiados para a pasta Samples."));
    loadButton.onClick = [this] { loadFiles(); };

    renameButton.setButtonText ("Renomear");
    renameButton.setHelpText (T ("Muda o nome do som escolhido na lista. Dica: comece com 01, 02, 03 para escolher o pad"));
    renameButton.onClick = [this] { startRename(); };

    removeButton.setButtonText ("Remover");
    removeButton.setHelpText (T ("Manda o som escolhido para a Lixeira. Atalho na lista: Delete"));
    removeButton.onClick = [this] { removeSelected(); };

    for (auto* b : { &loadButton, &renameButton, &removeButton })
    {
        styleButton (*b);
        addChildComponent (b);
    }

    loadButton.setVisible (true);

    nameLabel.setText (T ("Novo nome"), juce::dontSendNotification);
    nameLabel.setColour (juce::Label::textColourId, Brasil::azul);
    addChildComponent (nameLabel);

    nameEditor.setTitle (T ("Novo nome"));
    nameEditor.setFont (juce::FontOptions (18.0f));
    nameEditor.onReturnKey = [this] { finishRename (true); };
    nameEditor.onEscapeKey = [this] { finishRename (false); };
    addChildComponent (nameEditor);

    list.setExplicitFocusOrder (1);
    loadButton.setExplicitFocusOrder (2);
    renameButton.setExplicitFocusOrder (3);
    removeButton.setExplicitFocusOrder (4);
    nameEditor.setExplicitFocusOrder (5);

    refresh();
}

void ConfigPanel::SamplerPage::focusFirst()
{
    if (files.isEmpty())
        loadButton.grabKeyboardFocus();
    else
        list.grabKeyboardFocus();
}

juce::String ConfigPanel::SamplerPage::rowText (int row) const
{
    if (! juce::isPositiveAndBelow (row, files.size()))
        return {};

    juce::String s;

    if (row < Sampler::slots)
        s << "Pad " << (row + 1) << ": ";
    else
        s << T ("Fora dos pads: ");

    s << files[row].getFileNameWithoutExtension();

    if (durations[row] > 0.0)
        s << ", " << durationForSpeech (durations[row]);

    return s;
}

void ConfigPanel::SamplerPage::refresh (int selectRow)
{
    auto* sampler = Sampler::current();
    files = sampler != nullptr ? sampler->folderFiles() : juce::Array<juce::File>();

    // Duracao de cada som (le so o cabecalho do arquivo).
    durations.clearQuick();
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    for (auto& f : files)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
        durations.add (reader != nullptr && reader->sampleRate > 0 ? (double) reader->lengthInSamples / reader->sampleRate : 0.0);
    }

    const auto folder = sampler != nullptr ? sampler->folder() : juce::File();
    infoLabel.setText (T ("Pasta: ") + folder.getFullPathName() + "\n"
                       + T ("Os 8 primeiros, em ordem alfabética, vão para os pads e para Ctrl+1 a Ctrl+8.\n")
                       + T ("Na lista: Enter renomeia, Delete remove."), juce::dontSendNotification);

    // Renomear e Remover so aparecem quando ha pelo menos um som.
    renameButton.setVisible (! files.isEmpty());
    removeButton.setVisible (! files.isEmpty());

    list.refreshRows();

    if (! files.isEmpty())
    {
        const juce::ScopedValueSetter<bool> q (list.quiet, true);
        list.selectRow (juce::jlimit (0, files.size() - 1, selectRow >= 0 ? selectRow : juce::jmax (0, list.getSelectedRow())));
    }
}

void ConfigPanel::SamplerPage::loadFiles()
{
    auto* sampler = Sampler::current();

    if (sampler == nullptr)
        return;

    chooser = std::make_unique<juce::FileChooser> (T ("Sampler: escolha os sons"), Settings::musicFolder(),
                                                   "*.mp3;*.wav;*.flac;*.ogg;*.aif;*.aiff;*.m4a;*.wma");

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this, safe = juce::Component::SafePointer<SamplerPage> (this)] (const juce::FileChooser& fc)
    {
        if (safe == nullptr)
            return;

        auto chosen = fc.getResults();

        if (chosen.isEmpty())
            return;

        auto* s = Sampler::current();
        const auto folder = s->folder();
        folder.createDirectory();

        juce::MouseCursor::showWaitCursor();
        s->releaseFiles();

        int copied = 0;
        juce::StringArray skipped;
        juce::File last;

        for (auto& f : chosen)
        {
            const auto dest = folder.getChildFile (f.getFileName());

            if (f == dest)
                continue;

            if (dest.existsAsFile())
            {
                skipped.add (f.getFileNameWithoutExtension());
                continue;
            }

            if (f.copyFileTo (dest))
            {
                ++copied;
                last = dest;
            }
        }

        s->reload();
        juce::MouseCursor::hideWaitCursor();
        refresh();

        if (last != juce::File())
            refresh (files.indexOf (last));

        juce::String msg = copied == 1 ? T ("1 som carregado") : juce::String (copied) + T (" sons carregados");
        msg << T (". Total: ") << files.size() << ".";

        if (! skipped.isEmpty())
            msg << T (" Já existiam na pasta: ") << skipped.joinIntoString (", ") << ".";

        if (files.size() > Sampler::slots)
            msg << T (" Atenção: só os 8 primeiros vão para os pads.");

        announce (msg);
        list.grabKeyboardFocus();
    });
}

void ConfigPanel::SamplerPage::startRename()
{
    const int row = list.getSelectedRow();

    if (! juce::isPositiveAndBelow (row, files.size()))
    {
        announce (T ("Escolha um som na lista primeiro."));
        return;
    }

    renaming = files[row];
    nameEditor.setText (renaming.getFileNameWithoutExtension(), false);
    nameLabel.setVisible (true);
    nameEditor.setVisible (true);
    resized();
    nameEditor.grabKeyboardFocus();
    nameEditor.selectAll();
    announce (T ("Novo nome para ") + renaming.getFileNameWithoutExtension() + T (". Digite e aperte Enter. Esc cancela."));
}

void ConfigPanel::SamplerPage::finishRename (bool apply)
{
    nameLabel.setVisible (false);
    nameEditor.setVisible (false);

    if (! apply || renaming == juce::File())
    {
        renaming = juce::File();
        list.grabKeyboardFocus();
        announce (T ("Cancelado"));
        return;
    }

    const auto newName = juce::File::createLegalFileName (nameEditor.getText().trim());

    if (newName.isEmpty() || newName == renaming.getFileNameWithoutExtension())
    {
        renaming = juce::File();
        list.grabKeyboardFocus();
        return;
    }

    const auto dest = renaming.getSiblingFile (newName + renaming.getFileExtension());

    if (dest.exists())
    {
        announce (T ("Já existe um som com o nome ") + newName);
        renaming = juce::File();
        list.grabKeyboardFocus();
        return;
    }

    auto* sampler = Sampler::current();
    sampler->releaseFiles();
    const bool ok = renaming.moveFileTo (dest);
    sampler->reload();

    renaming = juce::File();
    refresh();
    refresh (files.indexOf (dest));
    list.grabKeyboardFocus();

    if (ok)
        announce (T ("Renomeado: ") + rowText (files.indexOf (dest)));
    else
        announce (T ("Não consegui renomear o arquivo"));
}

void ConfigPanel::SamplerPage::removeSelected()
{
    const int row = list.getSelectedRow();

    if (! juce::isPositiveAndBelow (row, files.size()))
    {
        announce (files.isEmpty() ? list.emptyText : T ("Escolha um som na lista primeiro."));
        return;
    }

    const auto file = files[row];
    auto* sampler = Sampler::current();
    sampler->releaseFiles();
    const bool ok = file.moveToTrash();
    sampler->reload();
    refresh (row);

    if (ok)
        announce (T ("Removido: ") + file.getFileNameWithoutExtension() + T (". Restam ") + juce::String (files.size()) + ".");
    else
        announce (T ("Não consegui remover o arquivo"));

    if (files.isEmpty())
        loadButton.grabKeyboardFocus();
    else
        list.grabKeyboardFocus();
}

bool ConfigPanel::SamplerPage::keyPressed (const juce::KeyPress&)
{
    return false;
}

void ConfigPanel::SamplerPage::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
}

void ConfigPanel::SamplerPage::resized()
{
    auto r = getLocalBounds().reduced (16);
    infoLabel.setBounds (r.removeFromTop (64));
    r.removeFromTop (6);

    if (nameEditor.isVisible())
    {
        auto row = r.removeFromBottom (36);
        nameLabel.setBounds (row.removeFromLeft (110));
        nameEditor.setBounds (row);
        r.removeFromBottom (8);
    }

    auto buttons = r.removeFromBottom (40);
    const int w = buttons.getWidth() / 3;
    loadButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    renameButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    removeButton.setBounds (buttons.reduced (4, 0));
    r.removeFromBottom (8);
    list.setBounds (r);
}

//==============================================================================
// Mappers
//==============================================================================
ConfigPanel::MappersPage::MappersPage()
{
    setTitle ("Mappers");

    deviceLabel.setText ("Controladora", juce::dontSendNotification);
    deviceLabel.setColour (juce::Label::textColourId, Brasil::azul);
    addAndMakeVisible (deviceLabel);

    deviceBox.setTitle ("Controladora");
    deviceBox.onChange = [this]
    {
        list.refreshRows();
        announce (deviceBox.describe());
    };
    addAndMakeVisible (deviceBox);

    list.setTitle (T ("Funções"));
    list.emptyText = T ("Nenhuma função");
    list.rows = [] { return (int) ControllerMap::actions().size(); };
    list.text = [this] (int row) { return rowText (row); };
    list.onEnter = [this] (int row) { startLearning (row); };
    list.onDelete = [this] (int row) { clearSelected (row); };
    addAndMakeVisible (list);

    learnButton.setButtonText ("Aprender");
    learnButton.setHelpText (T ("Depois de apertar, mexa o botão, fader ou knob da controladora. Atalho na lista: Enter"));
    learnButton.onClick = [this] { startLearning (list.getSelectedRow()); };

    clearButton.setButtonText ("Apagar");
    clearButton.setHelpText (T ("Apaga o mapeamento da função escolhida. Atalho na lista: Delete"));
    clearButton.onClick = [this] { clearSelected (list.getSelectedRow()); };

    clearAllButton.setButtonText ("Apagar tudo");
    clearAllButton.setHelpText (T ("Apaga todos os mapeamentos desta controladora (o mapa pronto continua valendo)"));
    clearAllButton.onClick = [this] { clearAll(); };

    for (auto* b : { &learnButton, &clearButton, &clearAllButton })
    {
        styleButton (*b);
        addAndMakeVisible (b);
    }

    infoLabel.setText (T ("Escolha a controladora, ande pela lista de funções e aperte Enter (ou Aprender).\n")
                       + T ("Depois mexa o controle da mesa: o CAF-DJ fala o que ficou ligado. Esc cancela.\n")
                       + T ("O que você ensina vale mais que o mapa pronto da mesa."), juce::dontSendNotification);
    styleInfo (infoLabel);
    addAndMakeVisible (infoLabel);

    deviceBox.setExplicitFocusOrder (1);
    list.setExplicitFocusOrder (2);
    learnButton.setExplicitFocusOrder (3);
    clearButton.setExplicitFocusOrder (4);
    clearAllButton.setExplicitFocusOrder (5);

    refreshDevices();
    startTimer (100);
}

ConfigPanel::MappersPage::~MappersPage()
{
    if (learningRow >= 0)
        if (auto* hub = ControllerHub::current())
            hub->stopLearning();
}

juce::String ConfigPanel::MappersPage::device() const
{
    return juce::isPositiveAndBelow (deviceBox.getSelectedIndex(), devices.size()) ? devices[deviceBox.getSelectedIndex()] : juce::String();
}

void ConfigPanel::MappersPage::refreshDevices()
{
    const auto now = ControllerHub::availableDevices();

    if (now == devices && ! devices.isEmpty())
        return;

    const auto previous = device();
    devices = now;

    juce::StringArray names;

    for (auto& d : devices)
    {
        const auto model = ControllerMap::knownModel (d);
        names.add (model.isNotEmpty() && model != d ? model + " (" + d + ")" : d);
    }

    if (names.isEmpty())
        names.add (T ("Nenhuma controladora MIDI conectada"));

    deviceBox.setOptions (names, juce::jmax (0, devices.indexOf (previous)));
    list.refreshRows();
}

juce::String ConfigPanel::MappersPage::rowText (int row) const
{
    const auto& actions = ControllerMap::actions();

    if (! juce::isPositiveAndBelow (row, (int) actions.size()))
        return {};

    const auto& info = actions[(size_t) row];

    if (row == learningRow)
        return info.label + T (": aguardando o controle");

    for (auto& u : ControllerMap::userMap (device()))
        if (u.actionId == info.id)
            return info.label + ": " + ControllerMap::describeMidi (u.status, u.data1);

    return info.label + T (": não mapeado");
}

void ConfigPanel::MappersPage::startLearning (int row)
{
    const auto& actions = ControllerMap::actions();
    auto* hub = ControllerHub::current();

    if (device().isEmpty() || hub == nullptr)
    {
        announce (T ("Nenhuma controladora MIDI conectada."));
        return;
    }

    if (! juce::isPositiveAndBelow (row, (int) actions.size()))
    {
        announce (T ("Escolha uma função na lista primeiro."));
        return;
    }

    learningRow = row;
    learnTicks = 0;
    list.refreshRows();
    list.grabKeyboardFocus();

    hub->startLearning (device(), [safe = juce::Component::SafePointer<MappersPage> (this)] (int status, int data1, int)
    {
        if (safe != nullptr)
            safe->learned (status, data1);
    });

    const auto& info = actions[(size_t) row];
    announce (T ("Mexa ") + (info.continuous ? T ("o fader ou knob") : T ("o botão")) + T (" para ") + info.label
              + T (". Esc cancela."));
}

void ConfigPanel::MappersPage::cancelLearning (const juce::String& message)
{
    if (auto* hub = ControllerHub::current())
        hub->stopLearning();

    learningRow = -1;
    list.refreshRows();

    if (message.isNotEmpty())
        announce (message);
}

void ConfigPanel::MappersPage::learned (int status, int data1)
{
    const auto& actions = ControllerMap::actions();

    if (! juce::isPositiveAndBelow (learningRow, (int) actions.size()))
        return;

    const auto& info = actions[(size_t) learningRow];

    // Fader ou knob precisa mandar "controle" (CC); botao pode ser nota ou controle.
    if (info.continuous && (status & 0xF0) != 0xB0)
    {
        announce (T ("Isso foi um botão. Para ") + info.label + T (", mexa um fader ou knob. Esc cancela."));
        return;
    }

    auto entries = ControllerMap::userMap (device());

    // Um controle faz uma coisa so, e cada funcao fica com um controle.
    entries.erase (std::remove_if (entries.begin(), entries.end(), [&] (const ControllerMap::UserEntry& u)
                   { return (u.status == status && u.data1 == data1) || u.actionId == info.id; }),
                   entries.end());

    entries.push_back ({ status, data1, info.id });
    ControllerMap::setUserMap (device(), entries);

    if (auto* hub = ControllerHub::current())
    {
        hub->stopLearning();
        hub->reloadUserMaps();
    }

    learningRow = -1;
    list.refreshRows();
    announce (info.label + T (" ligado a ") + ControllerMap::describeMidi (status, data1));
}

void ConfigPanel::MappersPage::clearSelected (int row)
{
    const auto& actions = ControllerMap::actions();

    if (! juce::isPositiveAndBelow (row, (int) actions.size()))
        return;

    const auto& info = actions[(size_t) row];
    auto entries = ControllerMap::userMap (device());
    const auto before = entries.size();

    entries.erase (std::remove_if (entries.begin(), entries.end(), [&] (const ControllerMap::UserEntry& u)
                   { return u.actionId == info.id; }), entries.end());

    if (entries.size() == before)
    {
        announce (info.label + T (": não mapeado"));
        return;
    }

    ControllerMap::setUserMap (device(), entries);

    if (auto* hub = ControllerHub::current())
        hub->reloadUserMaps();

    list.refreshRows();
    announce (info.label + T (": mapeamento apagado"));
}

void ConfigPanel::MappersPage::clearAll()
{
    if (device().isEmpty())
        return;

    ControllerMap::setUserMap (device(), {});

    if (auto* hub = ControllerHub::current())
        hub->reloadUserMaps();

    list.refreshRows();
    announce (T ("Todos os mapeamentos desta controladora foram apagados"));
}

bool ConfigPanel::MappersPage::keyPressed (const juce::KeyPress& key)
{
    if (learningRow >= 0 && key.isKeyCode (juce::KeyPress::escapeKey))
    {
        cancelLearning (T ("Cancelado"));
        return true;
    }

    return false;
}

void ConfigPanel::MappersPage::timerCallback()
{
    // Uma controladora ligada ou desligada aparece na lista.
    if (learningRow < 0)
    {
        if (++learnTicks % 20 == 0)
            refreshDevices();

        return;
    }

    // Esperando o controle: desiste depois de 15 segundos.
    if (++learnTicks > 150)
        cancelLearning (T ("Tempo esgotado. Nada foi mudado."));
}

void ConfigPanel::MappersPage::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
}

void ConfigPanel::MappersPage::resized()
{
    auto r = getLocalBounds().reduced (16);
    auto top = r.removeFromTop (36);
    deviceLabel.setBounds (top.removeFromLeft (120));
    deviceBox.setBounds (top);
    r.removeFromTop (8);

    infoLabel.setBounds (r.removeFromBottom (60));
    r.removeFromBottom (6);

    auto buttons = r.removeFromBottom (40);
    const int w = buttons.getWidth() / 3;
    learnButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    clearButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    clearAllButton.setBounds (buttons.reduced (4, 0));
    r.removeFromBottom (8);
    list.setBounds (r);
}
}

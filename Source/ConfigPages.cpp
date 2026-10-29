// Secoes Sampler e Mappers da tela Config.
#include "AudioFormats.h"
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
    {
        if (emptyText.isNotEmpty())
            announce (emptyText);
    }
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

    // So "Samples": o NVDA ja fala que e uma lista (e, vazia, que nao tem itens).
    list.setTitle ("Samples");
    list.rows = [this] { return files.size(); };
    list.text = [this] (int row) { return rowText (row); };
    list.onDelete = [this] (int) { removeSelected(); };
    list.onEnter = [this] (int) { startRename(); };
    addAndMakeVisible (list);

    slotLabel.setText (T ("Posição do Sample"), juce::dontSendNotification);
    slotLabel.setColour (juce::Label::textColourId, Brasil::azul);
    addChildComponent (slotLabel);

    {
        juce::StringArray options { T ("Automático, em ordem alfabética") };

        for (int i = 0; i < Sampler::slots; ++i)
            options.add (Sampler::slotName (i));

        slotBox.setTitle (T ("Posição do Sample"));
        slotBox.setOptions (options, 0);
        slotBox.onChange = [this] { slotChosen(); };
        addChildComponent (slotBox);
    }

    // Do som escolhido na lista.
    loopBox.setButtonText ("Loop");
    loopBox.setHelpText (T ("O som escolhido repete até você parar"));
    loopBox.onClick = [this] { optionChosen(); };
    addChildComponent (loopBox);

    syncBox.setButtonText ("Sync");
    syncBox.setHelpText (T ("O som escolhido acompanha o BPM da faixa que está tocando (sons de até 10 segundos)"));
    syncBox.onClick = [this] { optionChosen(); };
    addChildComponent (syncBox);

    chokeBox.setButtonText ("Corte");
    chokeBox.setHelpText (T ("Com o corte do grupo em \"Só os sons marcados\", os sons marcados da mesma linha calam um ao outro (chimbal aberto e fechado)"));
    chokeBox.onClick = [this] { optionChosen(); };
    addChildComponent (chokeBox);

    // Grupos: cada linha de 4 pads (como numa MPC), com modo, corte e volume proprios.
    groupLabel.setText ("Grupo", juce::dontSendNotification);
    groupLabel.setColour (juce::Label::textColourId, Brasil::azul);
    addAndMakeVisible (groupLabel);
    {
        juce::StringArray names;

        for (int g = 0; g < Sampler::groups; ++g)
            names.add (Sampler::groupName (g));

        groupBox.setTitle ("Grupo");
        groupBox.setOptions (names, 0);
        groupBox.onChange = [this] { groupChosen(); announce (groupBox.describe()); };
        addAndMakeVisible (groupBox);
    }

    modeLabel.setText (T ("Modo do grupo"), juce::dontSendNotification);
    modeLabel.setColour (juce::Label::textColourId, Brasil::azul);
    addAndMakeVisible (modeLabel);
    modeBox.setTitle (T ("Modo do grupo"));
    modeBox.setOptions ({ T ("Liga e desliga: o pad toca e o mesmo pad para"),
                          T ("Segurar: toca enquanto o pad estiver apertado"),
                          T ("Stutter: cada toque recomeça; Shift + pad para"),
                          T ("Toca a cada toque: cada toque soa inteiro, mesmo por cima do anterior (bateria)") }, 0);
    modeBox.onChange = [this]
    {
        Sampler::setGroupMode (groupBox.getSelectedIndex(), (Sampler::Mode) modeBox.getSelectedIndex());
        announce (modeBox.describe());
    };
    addAndMakeVisible (modeBox);

    chokeLabel.setText (T ("Corte"), juce::dontSendNotification);
    chokeLabel.setColour (juce::Label::textColourId, Brasil::azul);
    addAndMakeVisible (chokeLabel);
    chokeModeBox.setTitle (T ("Corte do grupo"));
    chokeModeBox.setOptions ({ T ("Nenhum: os pads da linha tocam juntos"),
                               T ("Todo o grupo: cada pad cala os outros da linha (notas de uma voz só)"),
                               T ("Só os sons marcados com Corte calam um ao outro") }, 0);
    chokeModeBox.onChange = [this]
    {
        Sampler::setGroupChoke (groupBox.getSelectedIndex(), (Sampler::Choke) chokeModeBox.getSelectedIndex());
        announce (chokeModeBox.describe());
    };
    addAndMakeVisible (chokeModeBox);

    groupVolumeLabel.setText ("Volume", juce::dontSendNotification);
    groupVolumeLabel.setColour (juce::Label::textColourId, Brasil::azul);
    addAndMakeVisible (groupVolumeLabel);
    {
        juce::StringArray steps;

        for (int v = 100; v >= 0; v -= 10)
            steps.add (juce::String (v) + "%");

        groupVolumeBox.setTitle (T ("Volume do grupo"));
        groupVolumeBox.setOptions (steps, 0);
        groupVolumeBox.onChange = [this]
        {
            if (auto* sampler = Sampler::current())
                sampler->setGroupVolume (groupBox.getSelectedIndex(), (float) (100 - groupVolumeBox.getSelectedIndex() * 10) / 100.0f);

            announce (groupVolumeBox.describe());
        };
        addAndMakeVisible (groupVolumeBox);
    }

    sixteenBox.setButtonText (T ("16 pads: na FLX4, os pads do Deck B tocam a página seguinte"));
    sixteenBox.setHelpText (T ("Desmarcado, os pads dos dois decks tocam a mesma página"));
    sixteenBox.setToggleState (Settings::samplerSixteenPads(), juce::dontSendNotification);
    sixteenBox.onClick = [this] { Settings::setSamplerSixteenPads (sixteenBox.getToggleState()); };
    addAndMakeVisible (sixteenBox);

    quantizeBox.setButtonText ("Quantize");
    quantizeBox.setHelpText (T ("O som espera a próxima batida da faixa que está tocando"));
    quantizeBox.setToggleState (Sampler::quantize(), juce::dontSendNotification);
    quantizeBox.onClick = [this] { Sampler::setQuantize (quantizeBox.getToggleState()); };
    addAndMakeVisible (quantizeBox);

    loadButton.setButtonText ("Carregar");
    loadButton.setHelpText (T ("Abre o Explorer. Dá para escolher vários sons de uma vez com Ctrl ou Shift. Eles são copiados para a pasta Samples."));
    loadButton.onClick = [this] { loadFiles(); };

    renameButton.setButtonText ("Renomear");
    renameButton.setHelpText (T ("Muda o nome do som escolhido na lista. Dica: comece com 01, 02, 03 para escolher o pad"));
    renameButton.onClick = [this] { startRename(); };

    removeButton.setButtonText ("Remover");
    removeButton.setHelpText (T ("Tira o som do sampler sem apagar: o arquivo vai para a pasta Removidos, dentro da pasta Samples. Atalho na lista: Delete"));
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

    int order = 1;

    for (juce::Component* c : std::initializer_list<juce::Component*> { &list, &slotBox, &loopBox, &syncBox, &chokeBox,
                                                                        &loadButton, &renameButton, &removeButton,
                                                                        &groupBox, &modeBox, &chokeModeBox, &groupVolumeBox,
                                                                        &quantizeBox, &sixteenBox, &nameEditor })
        c->setExplicitFocusOrder (order++);

    groupChosen();

    // Ao andar pela lista, a caixa Lugar mostra o lugar do som escolhido.
    list.onSelectionChanged = [this] (int) { syncSlotBox(); };

    refresh();
}

void ConfigPanel::SamplerPage::groupChosen()
{
    // Mostra o modo, o corte e o volume do grupo escolhido (sem mudar nada).
    const int g = groupBox.getSelectedIndex();
    const auto show = [] (CafSelector& box, int index)
    {
        const auto cb = box.onChange;
        box.onChange = nullptr;
        box.setOptions (box.getItems(), index);
        box.onChange = cb;
    };

    show (modeBox, (int) Sampler::groupMode (g));
    show (chokeModeBox, (int) Sampler::groupChoke (g));
    const float v = Sampler::current() != nullptr ? Sampler::current()->groupVolume (g) : Settings::samplerGroupVolume (g);
    show (groupVolumeBox, juce::jlimit (0, 10, 10 - juce::roundToInt (v * 10.0f)));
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
    const int slot = fileSlots[row];

    if (slot >= 0)
        s << Sampler::slotName (slot) << ": ";
    else
        s << T ("Sem lugar (já há 32 sons): ");

    s << files[row].getFileNameWithoutExtension();

    if (durations[row] > 0.0)
        s << ", " << durationForSpeech (durations[row]);

    if (slot >= 0 && Sampler::chosenSlot (files[row]) == slot)
        s << T (", lugar escolhido");

    if (Sampler::loopOf (files[row]))
        s << ", loop";

    if (Sampler::chokeOf (files[row]))
        s << T (", corte");

    if (Sampler::syncOf (files[row]))
    {
        s << ", sync";

        if (auto* sampler = Sampler::current(); sampler != nullptr && slot >= 0 && sampler->bpmOf (slot) > 0.0)
            s << ", " << juce::String (juce::roundToInt (sampler->bpmOf (slot))) << " BPM";
    }

    return s;
}

void ConfigPanel::SamplerPage::syncSlotBox()
{
    const int row = list.getSelectedRow();

    if (! juce::isPositiveAndBelow (row, files.size()))
        return;

    // So mostra; nao muda nada.
    const auto cb = slotBox.onChange;
    slotBox.onChange = nullptr;
    slotBox.setOptions (slotBox.getItems(), Sampler::chosenSlot (files[row]) + 1);
    slotBox.onChange = cb;

    loopBox.setToggleState (Sampler::loopOf (files[row]), juce::dontSendNotification);
    syncBox.setToggleState (Sampler::syncOf (files[row]), juce::dontSendNotification);
    chokeBox.setToggleState (Sampler::chokeOf (files[row]), juce::dontSendNotification);
}

void ConfigPanel::SamplerPage::optionChosen()
{
    const int row = list.getSelectedRow();

    if (! juce::isPositiveAndBelow (row, files.size()))
        return;

    Sampler::setLoop (files[row], loopBox.getToggleState());
    Sampler::setSync (files[row], syncBox.getToggleState());
    Sampler::setChoke (files[row], chokeBox.getToggleState());

    if (auto* sampler = Sampler::current())
        sampler->refreshOptions();

    list.refreshRows();
}

void ConfigPanel::SamplerPage::slotChosen()
{
    const int row = list.getSelectedRow();
    auto* sampler = Sampler::current();

    if (sampler == nullptr || ! juce::isPositiveAndBelow (row, files.size()))
        return;

    const auto file = files[row];
    const int slot = slotBox.getSelectedIndex() - 1;
    const auto before = sampler->layout();

    Sampler::chooseSlot (file, slot);
    sampler->releaseFiles();
    sampler->reload();
    refresh();
    refresh (files.indexOf (file));

    juce::String msg = slotBox.describe();

    // Quem estava naquele lugar foi para o automatico.
    if (slot >= 0 && before[(size_t) slot] != juce::File() && before[(size_t) slot] != file)
        msg << ". " << before[(size_t) slot].getFileNameWithoutExtension() << T (" foi para o automático");

    announce (msg);
}

void ConfigPanel::SamplerPage::refresh (int selectRow)
{
    auto* sampler = Sampler::current();
    files.clearQuick();
    fileSlots.clearQuick();

    if (sampler != nullptr)
    {
        // Na ordem dos lugares (pagina 1 pad 1, pagina 1 pad 2...); quem nao coube fica no fim.
        const auto places = sampler->layout();

        for (int i = 0; i < Sampler::slots; ++i)
            if (places[(size_t) i] != juce::File())
            {
                files.add (places[(size_t) i]);
                fileSlots.add (i);
            }

        for (auto& f : sampler->folderFiles())
            if (! files.contains (f))
            {
                files.add (f);
                fileSlots.add (-1);
            }
    }

    // Duracao de cada som (le so o cabecalho do arquivo).
    durations.clearQuick();
    juce::AudioFormatManager formats;
    registerAudioFormats (formats);

    for (auto& f : files)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
        durations.add (reader != nullptr && reader->sampleRate > 0 ? (double) reader->lengthInSamples / reader->sampleRate : 0.0);
    }

    const auto folder = sampler != nullptr ? sampler->folder() : juce::File();
    infoLabel.setText (T ("Pasta: ") + folder.getFullPathName() + "\n"
                       + T ("4 páginas de 8 pads; cada linha de 4 pads é um grupo, com modo, corte e volume próprios. A caixa Posição do Sample escolhe o pad de cada som.\n")
                       + T ("Na lista: Enter renomeia, Delete remove. Ctrl+Page Down troca a página."), juce::dontSendNotification);

    // Lugar, Renomear e Remover so aparecem quando ha pelo menos um som.
    renameButton.setVisible (! files.isEmpty());
    removeButton.setVisible (! files.isEmpty());
    slotBox.setVisible (! files.isEmpty());
    slotLabel.setVisible (! files.isEmpty());
    loopBox.setVisible (! files.isEmpty());
    syncBox.setVisible (! files.isEmpty());
    chokeBox.setVisible (! files.isEmpty());

    list.refreshRows();

    if (! files.isEmpty())
    {
        const juce::ScopedValueSetter<bool> q (list.quiet, true);
        list.selectRow (juce::jlimit (0, files.size() - 1, selectRow >= 0 ? selectRow : juce::jmax (0, list.getSelectedRow())));
    }

    syncSlotBox();
}

void ConfigPanel::SamplerPage::loadFiles()
{
    auto* sampler = Sampler::current();

    if (sampler == nullptr)
        return;

    chooser = std::make_unique<juce::FileChooser> (T ("Sampler: escolha os sons"), Settings::musicFolder(),
                                                   "*.mp3;*.wav;*.flac;*.ogg;*.aif;*.aiff;*.m4a;*.aac;*.mp4;*.wma");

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
        announce (files.isEmpty() ? T ("Nenhum som na lista. Use o botão Carregar") : T ("Escolha um som na lista primeiro."));
        return;
    }

    // Tira o som do sampler sem apagar nada: o arquivo vai para a pasta "Removidos", dentro da pasta
    // Samples (o sampler nao le essa pasta). Para voltar, use Carregar e escolha o arquivo de la.
    const auto file = files[row];
    auto* sampler = Sampler::current();
    sampler->releaseFiles();
    const auto removed = file.getParentDirectory().getChildFile ("Removidos");
    removed.createDirectory();
    const bool ok = file.moveFileTo (removed.getChildFile (file.getFileName()).getNonexistentSibling());
    sampler->reload();
    refresh (row);

    if (ok)
        announce (T ("Removido do sampler: ") + file.getFileNameWithoutExtension() + T (". O arquivo ficou guardado na pasta Removidos. Restam ")
                  + juce::String (files.size()) + ".");
    else
        announce (T ("Não consegui remover o som"));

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

    // De baixo para cima: Quantize e 16 pads; grupo (volume, corte, modo, qual grupo); botoes; Loop, Sync e Corte; posicao; lista.
    auto global = r.removeFromBottom (32);
    quantizeBox.setBounds (global.removeFromLeft (150));
    sixteenBox.setBounds (global);
    r.removeFromBottom (6);

    auto row4 = r.removeFromBottom (34);
    groupVolumeLabel.setBounds (row4.removeFromLeft (150));
    groupVolumeBox.setBounds (row4.removeFromLeft (200).reduced (4, 0));
    r.removeFromBottom (4);

    auto row3 = r.removeFromBottom (34);
    chokeLabel.setBounds (row3.removeFromLeft (150));
    chokeModeBox.setBounds (row3.reduced (4, 0));
    r.removeFromBottom (4);

    auto row2 = r.removeFromBottom (34);
    modeLabel.setBounds (row2.removeFromLeft (150));
    modeBox.setBounds (row2.reduced (4, 0));
    r.removeFromBottom (4);

    auto row1 = r.removeFromBottom (34);
    groupLabel.setBounds (row1.removeFromLeft (150));
    groupBox.setBounds (row1.reduced (4, 0));
    r.removeFromBottom (8);

    auto buttons = r.removeFromBottom (40);
    const int w = buttons.getWidth() / 3;
    loadButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    renameButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    removeButton.setBounds (buttons.reduced (4, 0));
    r.removeFromBottom (8);

    auto options = r.removeFromBottom (32);
    const int third = options.getWidth() / 3;
    loopBox.setBounds (options.removeFromLeft (third));
    syncBox.setBounds (options.removeFromLeft (third));
    chokeBox.setBounds (options);
    r.removeFromBottom (6);

    auto slotRow = r.removeFromBottom (36);
    slotLabel.setBounds (slotRow.removeFromLeft (170));
    slotBox.setBounds (slotRow);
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

    learnCounts.clear();
    learnStartedAt = juce::Time::getMillisecondCounterHiRes();

    hub->startLearning (device(), [safe = juce::Component::SafePointer<MappersPage> (this)] (int status, int data1, int value)
    {
        if (safe != nullptr)
            safe->candidate (status, data1, value);
    });

    const auto& info = actions[(size_t) row];
    juce::String msg = T ("Mexa ") + (info.continuous ? T ("o fader ou knob") : T ("o botão")) + T (" para ") + info.label + T (". Esc cancela.");

    // Controladora com mapa pronto: o controle ensinado deixa de fazer o que fazia.
    if (ControllerMap::knownModel (device()).isNotEmpty())
        msg << T (" Atenção: esta controladora já tem mapa pronto. O controle que você mexer passa a fazer só isto.");

    announce (msg);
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

void ConfigPanel::MappersPage::candidate (int status, int data1, int value)
{
    const auto& actions = ControllerMap::actions();

    if (! juce::isPositiveAndBelow (learningRow, (int) actions.size()))
        return;

    // O que ja estava chegando quando o Aprender foi apertado nao conta.
    if (juce::Time::getMillisecondCounterHiRes() - learnStartedAt < 400.0)
        return;

    const auto& info = actions[(size_t) learningRow];
    const bool isCC = (status & 0xF0) == 0xB0;

    if (! info.continuous)
    {
        // Botao: nota apertada, ou controle (CC) com valor maximo, como os botoes mandam.
        // Mensagens de fader, knob ou jog sao ignoradas.
        if (isCC && value != 0x7F)
            return;

        learned (status, data1);
        return;
    }

    if (! isCC)
    {
        learned (status, data1);    // learned avisa que precisa de um fader ou knob
        return;
    }

    // Fader ou knob: so aceita depois de varias mensagens do mesmo controle (ele precisa se mexer),
    // e nunca a parte fina (LSB) de um fader de 14 bits.
    const int key = (status << 8) | data1;
    const int lowerKey = (status << 8) | (data1 - 0x20);

    if (data1 >= 0x20 && data1 < 0x40 && learnCounts.count (lowerKey) > 0)
        return;

    if (++learnCounts[key] >= 3)
        learned (status, data1);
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

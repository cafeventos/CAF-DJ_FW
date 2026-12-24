// Secoes Sampler e Mappers da tela Config.
#include "Tema.h"
#include "Watchdog.h"
#include "Lang.h"
#include "AudioFormats.h"
#include "Dialogs.h"
#include "Settings.h"
#include "Speech.h"
#include "Theme.h"
#include "Sampler.h"
#include "Controller.h"
#include "ControllerMap.h"
#include "CaixaArquivo.h"

namespace cafdj
{
namespace
{
    void styleButton (CafButton& b)
    {
        b.setColour (juce::TextButton::buttonColourId, Tema::botao);
        b.setColour (juce::TextButton::textColourOffId, Tema::gelo);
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
    setColour (juce::ListBox::backgroundColourId, Tema::fundoCtrl);
    setColour (juce::ListBox::outlineColourId, Tema::linha);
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
        g.fillAll (Tema::selecao);

    g.setColour (Tema::gelo);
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
    setTitle (tr (Txt::ModeSampler));

    styleInfo (infoLabel);
    addAndMakeVisible (infoLabel);

    // So "Samples": o NVDA ja fala que e uma lista (e, vazia, que nao tem itens).
    list.setTitle (tr (Txt::Samples));
    list.rows = [this] { return files.size(); };
    list.text = [this] (int row) { return rowText (row); };
    list.onDelete = [this] (int) { removeSelected(); };
    list.onEnter = [this] (int) { startRename(); };
    addAndMakeVisible (list);

    slotLabel.setText (tr (Txt::PosicaoSample), juce::dontSendNotification);
    slotLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addChildComponent (slotLabel);

    {
        juce::StringArray options { tr (Txt::AutomaticoOrdemAlfabetica) };

        for (int i = 0; i < Sampler::slots; ++i)
            options.add (Sampler::slotName (i));

        slotBox.setTitle (tr (Txt::PosicaoSample));
        slotBox.setOptions (options, 0);
        slotBox.onChange = [this] { slotChosen(); };
        addChildComponent (slotBox);
    }

    // Do som escolhido na lista.
    loopBox.setButtonText (tr (Txt::ModeLoop));
    loopBox.setHelpText (tr (Txt::SomEscolhidoRepeteAteVoce));
    loopBox.onClick = [this] { optionChosen(); };
    addChildComponent (loopBox);

    syncBox.setButtonText (tr (Txt::ModeSync));
    syncBox.setHelpText (tr (Txt::SomEscolhidoAcompanhaBpmFaixa));
    syncBox.onClick = [this] { optionChosen(); };
    addChildComponent (syncBox);

    chokeBox.setButtonText (tr (Txt::Corte));
    chokeBox.setHelpText (tr (Txt::CorteGrupoSoSonsMarcados));
    chokeBox.onClick = [this] { optionChosen(); };
    addChildComponent (chokeBox);

    // Grupos: cada linha de 4 pads (como numa MPC), com modo, corte e volume proprios.
    groupLabel.setText (tr (Txt::Grupo), juce::dontSendNotification);
    groupLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (groupLabel);
    {
        juce::StringArray names;

        for (int g = 0; g < Sampler::groups; ++g)
            names.add (Sampler::groupName (g));

        groupBox.setTitle (tr (Txt::Grupo));
        groupBox.setOptions (names, 0);
        groupBox.onChange = [this] { groupChosen(); announce (groupBox.choiceText()); };
        addAndMakeVisible (groupBox);
    }

    modeLabel.setText (tr (Txt::ModoGrupo), juce::dontSendNotification);
    modeLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (modeLabel);
    modeBox.setTitle (tr (Txt::ModoGrupo));
    modeBox.setOptions ({ tr (Txt::LigaDesligaPadTocaMesmo),
                          tr (Txt::SegurarTocaEnquantoPadEstiver),
                          tr (Txt::StutterCadaToqueRecomecaShift),
                          tr (Txt::TocaCadaToqueCadaToque) }, 0);
    modeBox.onChange = [this]
    {
        Sampler::setGroupMode (groupBox.getSelectedIndex(), (Sampler::Mode) modeBox.getSelectedIndex());
        announce (modeBox.choiceText());
    };
    addAndMakeVisible (modeBox);

    chokeLabel.setText (tr (Txt::Corte), juce::dontSendNotification);
    chokeLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (chokeLabel);
    chokeModeBox.setTitle (tr (Txt::CorteGrupo));
    chokeModeBox.setOptions ({ tr (Txt::NenhumPadsLinhaTocamJuntos),
                               tr (Txt::TodoGrupoCadaPadCala),
                               tr (Txt::SoSonsMarcadosCorteCalam) }, 0);
    chokeModeBox.onChange = [this]
    {
        Sampler::setGroupChoke (groupBox.getSelectedIndex(), (Sampler::Choke) chokeModeBox.getSelectedIndex());
        announce (chokeModeBox.choiceText());
    };
    addAndMakeVisible (chokeModeBox);

    groupVolumeLabel.setText (tr (Txt::ModeVolume), juce::dontSendNotification);
    groupVolumeLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (groupVolumeLabel);
    {
        juce::StringArray steps;

        for (int v = 100; v >= 0; v -= 10)
            steps.add (juce::String (v) + "%");

        groupVolumeBox.setTitle (tr (Txt::VolumeGrupo));
        groupVolumeBox.setOptions (steps, 0);
        groupVolumeBox.onChange = [this]
        {
            if (auto* sampler = Sampler::current())
                sampler->setGroupVolume (groupBox.getSelectedIndex(), (float) (100 - groupVolumeBox.getSelectedIndex() * 10) / 100.0f);

            announce (groupVolumeBox.choiceText());
        };
        addAndMakeVisible (groupVolumeBox);
    }

    sixteenBox.setButtonText (tr (Txt::N16PadsFlx4PadsDeck));
    sixteenBox.setHelpText (tr (Txt::DesmarcadoPadsDoisDecksTocam));
    sixteenBox.setToggleState (Settings::samplerSixteenPads(), juce::dontSendNotification);
    sixteenBox.onClick = [this] { Settings::setSamplerSixteenPads (sixteenBox.getToggleState()); };
    addAndMakeVisible (sixteenBox);

    quantizeBox.setButtonText (tr (Txt::Quantize));
    quantizeBox.setHelpText (tr (Txt::SomEsperaProximaBatidaFaixa));
    quantizeBox.setToggleState (Sampler::quantize(), juce::dontSendNotification);
    quantizeBox.onClick = [this] { Sampler::setQuantize (quantizeBox.getToggleState()); };
    addAndMakeVisible (quantizeBox);

    loadButton.setButtonText (tr (Txt::Carregar));
    loadButton.setHelpText (tr (Txt::AbreExplorerEscolherVariosSons));
    loadButton.onClick = [this] { loadFiles(); };

    renameButton.setButtonText (tr (Txt::Renomear));
    renameButton.setHelpText (tr (Txt::MudaNomeSomEscolhidoLista));
    renameButton.onClick = [this] { startRename(); };

    duplicateButton.setButtonText (tr (Txt::DuplicarSom));
    duplicateButton.setHelpText (tr (Txt::DuplicarSomAjuda));
    duplicateButton.onClick = [this] { duplicateSelected(); };

    removeButton.setButtonText (tr (Txt::RemoveButton));
    removeButton.setHelpText (tr (Txt::TiraSomSamplerSemApagar));
    removeButton.onClick = [this] { removeSelected(); };

    for (auto* b : { &loadButton, &renameButton, &duplicateButton, &removeButton })
    {
        styleButton (*b);
        addChildComponent (b);
    }

    loadButton.setVisible (true);

    nameLabel.setText (tr (Txt::NovoNome), juce::dontSendNotification);
    nameLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addChildComponent (nameLabel);

    nameEditor.setTitle (tr (Txt::NovoNome));
    nameEditor.setFont (juce::FontOptions (18.0f));
    nameEditor.onReturnKey = [this] { finishRename (true); };
    nameEditor.onEscapeKey = [this] { finishRename (false); };
    addChildComponent (nameEditor);

    int order = 1;

    for (juce::Component* c : std::initializer_list<juce::Component*> { &list, &slotBox, &loopBox, &syncBox, &chokeBox,
                                                                        &loadButton, &renameButton, &duplicateButton, &removeButton,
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
        s << tr (Txt::SampleNoSlot, Sampler::slots) << ": ";

    s << files[row].getFileNameWithoutExtension();

    if (durations[row] > 0.0)
        s << ", " << durationForSpeech (durations[row]);

    if (slot >= 0 && Sampler::chosenSlot (files[row]) == slot)
        s << tr (Txt::SampleSlotChosen);

    if (Sampler::loopOf (files[row]))
        s << ", loop";

    if (Sampler::chokeOf (files[row]))
        s << tr (Txt::SampleChoke);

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

    juce::String msg = slotBox.choiceText();

    // Quem estava naquele lugar foi para o automatico.
    if (slot >= 0 && before[(size_t) slot] != juce::File() && before[(size_t) slot] != file)
        msg << tr (Txt::SampleMovedToAuto, before[(size_t) slot].getFileNameWithoutExtension());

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
    infoLabel.setText (tr (Txt::SamplerInfo, folder.getFullPathName()), juce::dontSendNotification);

    // Lugar, Renomear e Remover so aparecem quando ha pelo menos um som.
    renameButton.setVisible (! files.isEmpty());
    duplicateButton.setVisible (! files.isEmpty());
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

    chooser = std::make_unique<juce::FileChooser> (tr (Txt::SamplerEscolhaSons), Settings::musicFolder(),
                                                   "*.mp3;*.wav;*.flac;*.ogg;*.aif;*.aiff;*.m4a;*.aac;*.mp4;*.wma");

    // O vigia da janela nao conta a caixa do Windows como travamento.
    auto pausa = std::make_shared<Watchdog::Pausa>();

    CaixaArquivo::vigiar ("Sampler: escolher sons");     // a caixa nao fica escondida atras do CAF-DJ (0.82-beta4)
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [pausa, this, safe = juce::Component::SafePointer<SamplerPage> (this)] (const juce::FileChooser& fc)
    {
        if (safe == nullptr)
            return;

        auto chosen = fc.getResults();

        if (chosen.isEmpty())
            return;

        // Os sons do DJ ficam em Samples\User (os do programa, em Samples\CAF-DJ).
        auto* s = Sampler::current();
        const auto folder = s->userFolder();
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

        juce::String msg = copied == 1 ? tr (Txt::OneSoundLoaded, files.size()) : tr (Txt::SoundsLoaded, copied, files.size());

        if (! skipped.isEmpty())
            msg << tr (Txt::SoundsAlreadyThere, skipped.joinIntoString (", "));

        // Mais sons que lugares: os que sobram ficam sem pad (a lista avisa "Sem lugar").
        if (files.size() > Sampler::slots)
            msg << tr (Txt::TooManySounds, Sampler::slots);

        announce (msg);
        list.grabKeyboardFocus();
    });
}

void ConfigPanel::SamplerPage::startRename()
{
    const int row = list.getSelectedRow();

    if (! juce::isPositiveAndBelow (row, files.size()))
    {
        announce (tr (Txt::EscolhaSomListaPrimeiro));
        return;
    }

    renaming = files[row];
    nameEditor.setText (renaming.getFileNameWithoutExtension(), false);
    nameLabel.setVisible (true);
    nameEditor.setVisible (true);
    resized();
    nameEditor.grabKeyboardFocus();
    nameEditor.selectAll();
    announce (tr (Txt::NewNameFor, renaming.getFileNameWithoutExtension()));
}

void ConfigPanel::SamplerPage::finishRename (bool apply)
{
    nameLabel.setVisible (false);
    nameEditor.setVisible (false);

    if (! apply || renaming == juce::File())
    {
        renaming = juce::File();
        list.grabKeyboardFocus();
        announce (tr (Txt::Cancelado));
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
        announce (tr (Txt::SoundNameExists, newName));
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
        announce (tr (Txt::SoundRenamed, rowText (files.indexOf (dest))));
    else
        announce (tr (Txt::NaoConseguiRenomearArquivo));
}

void ConfigPanel::SamplerPage::duplicateSelected()
{
    // O mesmo som em dois lugares (dois bancos): uma copia do arquivo, com as mesmas opcoes (Loop, Sync,
    // Corte). Um arquivo so ocupa um lugar; a copia ganha o seu, escolhido no "Lugar" logo em seguida.
    const int row = list.getSelectedRow();
    auto* sampler = Sampler::current();

    if (sampler == nullptr || ! juce::isPositiveAndBelow (row, files.size()))
        return;

    const auto source = files[row];
    const auto copy = Sampler::duplicate (source);

    if (copy == juce::File())
    {
        announce (tr (Txt::NaoConseguiDuplicar));
        return;
    }

    sampler->reload();
    refresh();
    refresh (files.indexOf (copy));
    list.grabKeyboardFocus();
    announce (tr (Txt::SomDuplicado, rowText (files.indexOf (copy))));
}

void ConfigPanel::SamplerPage::removeSelected()
{
    const int row = list.getSelectedRow();

    if (! juce::isPositiveAndBelow (row, files.size()))
    {
        announce (files.isEmpty() ? tr (Txt::NenhumSomListaUseBotao) : tr (Txt::EscolhaSomListaPrimeiro));
        return;
    }

    // Tira o som do sampler sem apagar nada: o arquivo vai para a pasta "del_sample", dentro da pasta
    // Samples (o sampler nao le essa pasta). Para voltar, use Carregar e escolha o arquivo de la.
    const auto file = files[row];
    auto* sampler = Sampler::current();
    sampler->releaseFiles();
    // Nome fixo em qualquer idioma (como a pasta lang). A pasta Removidos das versoes antigas vira a del_sample.
    const auto removed = file.getParentDirectory().getChildFile ("del_sample");
    const auto old = file.getParentDirectory().getChildFile ("Removidos");

    if (old.isDirectory() && ! removed.exists())
        old.moveFileTo (removed);

    removed.createDirectory();
    const bool ok = file.moveFileTo (removed.getChildFile (file.getFileName()).getNonexistentSibling());
    sampler->reload();
    refresh (row);

    if (ok)
        announce (tr (Txt::SoundRemoved, file.getFileNameWithoutExtension(), files.size()));
    else
        announce (tr (Txt::NaoConseguiRemoverSom));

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
    g.fillAll (Tema::palco);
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
    const int w = buttons.getWidth() / 4;
    loadButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    renameButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    duplicateButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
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
    setTitle (tr (Txt::Mappers));

    deviceLabel.setText (tr (Txt::Controladora), juce::dontSendNotification);
    deviceLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (deviceLabel);

    deviceBox.setTitle (tr (Txt::Controladora));
    deviceBox.onChange = [this]
    {
        list.refreshRows();
        announce (deviceBox.choiceText());
    };
    addAndMakeVisible (deviceBox);

    list.setTitle (tr (Txt::Funcoes));
    list.emptyText = tr (Txt::NenhumaFuncao);
    list.rows = [] { return (int) ControllerMap::actions().size(); };
    list.text = [this] (int row) { return rowText (row); };
    list.onEnter = [this] (int row) { startLearning (row); };
    list.onDelete = [this] (int row) { clearSelected (row); };
    addAndMakeVisible (list);

    learnButton.setButtonText (tr (Txt::Aprender));
    learnButton.setHelpText (tr (Txt::DepoisApertarMexaBotaoFader));
    learnButton.onClick = [this] { startLearning (list.getSelectedRow()); };

    clearButton.setButtonText (tr (Txt::Apagar));
    clearButton.setHelpText (tr (Txt::ApagaMapeamentoFuncaoEscolhidaAtalho));
    clearButton.onClick = [this] { clearSelected (list.getSelectedRow()); };

    clearAllButton.setButtonText (tr (Txt::ApagarTudo));
    clearAllButton.setHelpText (tr (Txt::ApagaTodosMapeamentosDestaControladora));
    clearAllButton.onClick = [this] { clearAll(); };

    // Exportar e Importar Mapper (0.81-beta3, pedido do DJ de 15/12): antes do Aplicar.
    exportButton.setButtonText (tr (Txt::ExportarMapper));
    exportButton.setHelpText (tr (Txt::ExportarMapperDica));
    exportButton.onClick = [this] { exportMapper(); };

    importButton.setButtonText (tr (Txt::ImportarMapper));
    importButton.setHelpText (tr (Txt::ImportarMapperDica));
    importButton.onClick = [this] { importMapper(); };

    for (auto* b : { &learnButton, &clearButton, &clearAllButton, &exportButton, &importButton })
    {
        styleButton (*b);
        addAndMakeVisible (b);
    }

    infoLabel.setText (tr (Txt::MappersInfo), juce::dontSendNotification);
    styleInfo (infoLabel);
    addAndMakeVisible (infoLabel);

    deviceBox.setExplicitFocusOrder (1);
    list.setExplicitFocusOrder (2);
    learnButton.setExplicitFocusOrder (3);
    clearButton.setExplicitFocusOrder (4);
    clearAllButton.setExplicitFocusOrder (5);
    exportButton.setExplicitFocusOrder (6);
    importButton.setExplicitFocusOrder (7);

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
        names.add (tr (Txt::NenhumaControladoraMidiConectada));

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
        return tr (Txt::MapWaiting, info.label);

    for (auto& u : ControllerMap::userMap (device()))
        if (u.actionId == info.id)
            return tr (Txt::MapMappedTo, info.label, ControllerMap::describeMidi (u.status, u.data1));

    return tr (Txt::MapNotMapped, info.label);
}

void ConfigPanel::MappersPage::startLearning (int row)
{
    const auto& actions = ControllerMap::actions();
    auto* hub = ControllerHub::current();

    if (device().isEmpty() || hub == nullptr)
    {
        announce (tr (Txt::NenhumaControladoraMidiConectada2));
        return;
    }

    if (! juce::isPositiveAndBelow (row, (int) actions.size()))
    {
        announce (tr (Txt::EscolhaFuncaoListaPrimeiro));
        return;
    }

    learningRow = row;
    learnTicks = 0;
    list.refreshRows();
    list.grabKeyboardFocus();

    learnCounts.clear();
    learnBotao = {};
    learnStartedAt = juce::Time::getMillisecondCounterHiRes();

    hub->startLearning (device(), [safe = juce::Component::SafePointer<MappersPage> (this)] (int status, int data1, int value)
    {
        if (safe != nullptr)
            safe->candidate (status, data1, value);
    });

    const auto& info = actions[(size_t) row];
    juce::String msg = tr (info.continuous ? Txt::MoveFaderFor : Txt::PressButtonFor, info.label);

    // Controladora com mapa pronto: o controle ensinado deixa de fazer o que fazia.
    if (ControllerMap::knownModel (device()).isNotEmpty())
        msg << tr (Txt::MapOverridesReady);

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

        // 0.81-beta5 (voluntario da Pro FX): SHIFT + botao (ControllerMap::AprendeBotao).
        const int key = learnBotao.recebe (status, data1, value);

        if (key >= 0)
            learned (key >> 8, key & 0xFF);

        return;
    }

    if (value == 0)
        return;             // soltar de nota: so conta para os botoes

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
        announce (tr (Txt::ThatWasAButton, info.label));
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
    announce (tr (Txt::MapLinked, info.label, ControllerMap::describeMidi (status, data1)));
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
        announce (tr (Txt::MapNotMapped, info.label));
        return;
    }

    ControllerMap::setUserMap (device(), entries);

    if (auto* hub = ControllerHub::current())
        hub->reloadUserMaps();

    list.refreshRows();
    announce (tr (Txt::MapCleared, info.label));
}

void ConfigPanel::MappersPage::clearAll()
{
    if (device().isEmpty())
        return;

    ControllerMap::setUserMap (device(), {});

    if (auto* hub = ControllerHub::current())
        hub->reloadUserMaps();

    list.refreshRows();
    announce (tr (Txt::TodosMapeamentosDestaControladoraForam));
}

namespace
{
    juce::String quantosBotoes (int n)
    {
        return n == 1 ? tr (Txt::MapperUmBotao) : tr (Txt::MapperBotoes, n);
    }
}

void ConfigPanel::MappersPage::exportMapper()
{
    const auto dev = device();

    if (dev.isEmpty())
    {
        announce (tr (Txt::NenhumaControladoraMidiConectada));
        return;
    }

    if (! ControllerMap::hasUserMap (dev))
    {
        announce (tr (Txt::MapperNadaParaExportar));
        return;
    }

    const auto nome = juce::File::createLegalFileName ("Mapper " + ControllerMap::mapperModel (dev) + ".xml");
    mapperChooser = std::make_unique<juce::FileChooser> (tr (Txt::ExportarMapper),
                        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (nome), "*.xml");

    auto pausa = std::make_shared<Watchdog::Pausa>();   // a caixa do Windows nao conta como travamento

    CaixaArquivo::vigiar ("Exportar Mapper");     // a caixa nao fica escondida atras do CAF-DJ (0.82-beta4)
    mapperChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                    | juce::FileBrowserComponent::warnAboutOverwriting,
                                [pausa, dev, safe = juce::Component::SafePointer<MappersPage> (this)] (const juce::FileChooser& fc)
    {
        if (safe == nullptr)
            return;

        auto file = fc.getResult();

        if (file == juce::File())
            return;

        if (! file.hasFileExtension ("xml"))
            file = file.withFileExtension ("xml");

        const int n = ControllerMap::exportUserMap (dev, file);
        announce (n > 0 ? tr (Txt::MapperExportado, quantosBotoes (n)) : tr (Txt::MapperErroGravar));
    });
}

void ConfigPanel::MappersPage::importMapper()
{
    const auto dev = device();

    if (dev.isEmpty())
    {
        announce (tr (Txt::NenhumaControladoraMidiConectada));
        return;
    }

    // Ja tem botoes ensinados: o Importar substitui todos (decisao do DJ). Avisa e espera o segundo aperto.
    const auto agora = juce::Time::getMillisecondCounterHiRes();
    const int ensinados = (int) ControllerMap::userMap (dev).size();

    if (ensinados > 0 && agora - importArmedAt > 10000.0)
    {
        importArmedAt = agora;
        announce (tr (Txt::MapperImportarAviso, quantosBotoes (ensinados)));
        return;
    }

    importArmedAt = 0.0;
    mapperChooser = std::make_unique<juce::FileChooser> (tr (Txt::ImportarMapper),
                        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.xml");

    auto pausa = std::make_shared<Watchdog::Pausa>();

    CaixaArquivo::vigiar ("Importar Mapper");     // a caixa nao fica escondida atras do CAF-DJ (0.82-beta4)
    mapperChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                [pausa, dev, safe = juce::Component::SafePointer<MappersPage> (this)] (const juce::FileChooser& fc)
    {
        if (safe == nullptr)
            return;

        const auto file = fc.getResult();

        if (file == juce::File())
            return;

        int n = 0;
        juce::String modelo;

        switch (ControllerMap::importUserMap (dev, file, n, modelo))
        {
            case ControllerMap::ImportResult::ok:
                if (auto* hub = ControllerHub::current())
                    hub->reloadUserMaps();

                safe->list.refreshRows();
                announce (tr (Txt::MapperImportado, quantosBotoes (n)));
                break;

            case ControllerMap::ImportResult::otherController:
                announce (tr (Txt::MapperOutraControladora, modelo.isNotEmpty() ? modelo : tr (Txt::MapperOutraMesa)));
                break;

            case ControllerMap::ImportResult::empty:
                announce (tr (Txt::MapperSemBotoes));
                break;

            case ControllerMap::ImportResult::unreadable:
            default:
                announce (tr (Txt::MapperArquivoInvalido));
                break;
        }
    });
}

bool ConfigPanel::MappersPage::keyPressed (const juce::KeyPress& key)
{
    if (learningRow >= 0 && key.isKeyCode (juce::KeyPress::escapeKey))
    {
        cancelLearning (tr (Txt::Cancelado));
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
        cancelLearning (tr (Txt::TempoEsgotadoNadaFoiMudado));
}

void ConfigPanel::MappersPage::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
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

    // Duas fileiras: Aprender, Apagar e Apagar tudo; embaixo, Exportar e Importar Mapper.
    auto fileira2 = r.removeFromBottom (40);
    r.removeFromBottom (6);
    auto buttons = r.removeFromBottom (40);
    const int w = buttons.getWidth() / 3;
    learnButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    clearButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    clearAllButton.setBounds (buttons.reduced (4, 0));
    exportButton.setBounds (fileira2.removeFromLeft (fileira2.getWidth() / 2).reduced (4, 0));
    importButton.setBounds (fileira2.reduced (4, 0));
    r.removeFromBottom (8);
    list.setBounds (r);
}
}

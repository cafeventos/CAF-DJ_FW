#include "Tema.h"
#include "Watchdog.h"
#include "AutoCafPanel.h"
#include "Dialogs.h"
#include "Settings.h"
#include "Speech.h"
#include "Lang.h"
#include "Theme.h"
#include "Queda.h"
#include "CaixaArquivo.h"

namespace cafdj
{
AutoCafPanel::AutoCafPanel (AutoCaf& autoCaf, bool openExplorerNow)
    : ac (autoCaf)
{
    setTitle (tr (Txt::AutoCafTitle));
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);

    statusLabel.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    statusLabel.setColour (juce::Label::textColourId, Tema::gelo);
    statusLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (statusLabel);

    list.setTitle (tr (Txt::AutoCafListName));
    list.setRowHeight (30);
    list.setColour (juce::ListBox::backgroundColourId, Tema::fundoCtrl);
    list.setColour (juce::ListBox::outlineColourId, Tema::linha);
    list.setOutlineThickness (1);
    addAndMakeVisible (list);

    addButton.setButtonText (tr (Txt::AddButton));
    addButton.setHelpText (tr (Txt::AddHint));
    addButton.onClick = [this] { addTracks(); };

    removeButton.setButtonText (tr (Txt::RemoveButton));
    removeButton.setHelpText (tr (Txt::RemoveHint));
    removeButton.onClick = [this] { removeSelected(); };

    openButton.setButtonText (tr (Txt::OpenListButton));
    openButton.setHelpText (tr (Txt::OpenListHint));
    openButton.onClick = [this] { openList(); };

    mainButton.onClick = [this] { mainAction(); };

    // Salvar lista: marcado, aparece o campo Nome; a lista e gravada ao Criar (ou ao dar Play).
    saveBox.setButtonText (tr (Txt::SaveListBox));
    saveBox.setHelpText (tr (Txt::SaveListHint));
    // Comeca sempre desmarcada: uma caixa esquecida marcada de outro dia regravava a lista com o
    // nome antigo (o top20 virou a mescla de top10 e top20). Salvar e decisao de cada vez.
    Settings::setAutoCafSaveList (false);
    saveBox.setToggleState (false, juce::dontSendNotification);
    saveBox.onClick = [this]
    {
        Settings::setAutoCafSaveList (saveBox.getToggleState());
        nameLabel.setVisible (saveBox.getToggleState());
        nameEditor.setVisible (saveBox.getToggleState());
    };
    addAndMakeVisible (saveBox);

    nameLabel.setText (tr (Txt::ListNameLabel), juce::dontSendNotification);
    nameLabel.setColour (juce::Label::textColourId, Tema::gelo);
    nameLabel.attachToComponent (&nameEditor, true);
    addChildComponent (nameLabel);
    nameEditor.setTitle (tr (Txt::ListNameLabel));
    nameEditor.setText (Settings::autoCafListName(), juce::dontSendNotification);
    nameEditor.onTextChange = [this] { Settings::setAutoCafListName (nameEditor.getText().trim()); };
    nameEditor.onReturnKey = [this] { mainButton.grabKeyboardFocus(); };
    addChildComponent (nameEditor);
    nameLabel.setVisible (saveBox.getToggleState());
    nameEditor.setVisible (saveBox.getToggleState());

    // Aleatorio: comeca como esta na guia Auto-CAF do Config, e vale para esta lista.
    shuffleBox.setButtonText (tr (Txt::ShuffleBox));
    shuffleBox.setToggleState (ac.shuffle, juce::dontSendNotification);
    shuffleBox.onClick = [this] { ac.shuffle = shuffleBox.getToggleState(); };
    addAndMakeVisible (shuffleBox);

    clearButton.setButtonText (tr (Txt::ClearButton));
    clearButton.onClick = [this] { clearList(); };

    closeButton.setButtonText (tr (Txt::Apply));
    closeButton.getProperties().set ("principal", true);
    closeButton.onClick = [this] { closeParentDialog (*this); };

    // Ordem do Tab: lista, Adicionar, Remover, Abrir lista, Aleatorio, Salvar lista, Nome, Criar (ou Play),
    // Limpar lista, Aplicar.
    int order = 1;
    list.setExplicitFocusOrder (order++);
    addButton.setExplicitFocusOrder (order++);
    removeButton.setExplicitFocusOrder (order++);
    openButton.setExplicitFocusOrder (order++);
    shuffleBox.setExplicitFocusOrder (order++);
    saveBox.setExplicitFocusOrder (order++);
    nameEditor.setExplicitFocusOrder (order++);
    mainButton.setExplicitFocusOrder (order++);
    clearButton.setExplicitFocusOrder (order++);
    closeButton.setExplicitFocusOrder (order++);

    for (auto* b : { &mainButton, &addButton, &removeButton, &openButton, &clearButton, &closeButton })
    {
        b->setColour (juce::TextButton::buttonColourId, Tema::botao);
        b->setColour (juce::TextButton::textColourOffId, Tema::gelo);
        addAndMakeVisible (b);
    }

    mainButton.setColour (juce::TextButton::buttonColourId, Tema::verde);

    updateUi();
    setSize (680, 560);

    // Primeira vez: vai direto para o Explorer escolher as faixas.
    if (openExplorerNow)
        Queda::depois (700, "Auto-CAF: abrir o Explorer", [safe = juce::Component::SafePointer<AutoCafPanel> (this)]
        {
            if (safe != nullptr)
                safe->addTracks();
        });
}

void AutoCafPanel::focusFirst()
{
    const juce::ScopedValueSetter<bool> q (quiet, true);

    if (ac.created || ac.isRunning())
        mainButton.grabKeyboardFocus();
    else if (! ac.playlist.isEmpty())
    {
        list.selectRow (0);
        list.grabKeyboardFocus();
    }
    else
        addButton.grabKeyboardFocus();
}

//==============================================================================
void AutoCafPanel::updateUi()
{
    const int count = ac.playlist.size();

    if (ac.isRunning())
        statusLabel.setText (tr (Txt::ListStatusPlaying, ac.currentName()), juce::dontSendNotification);
    else
        statusLabel.setText (count == 0 ? tr (Txt::ListEmpty)
                                        : (count == 1 ? tr (Txt::OneTrackInList) : tr (Txt::TracksInList, count)),
                             juce::dontSendNotification);

    mainButton.setButtonText (tr (! ac.created ? Txt::CreateButton
                                  : ac.isRunning() ? Txt::StopButton : Txt::PlayButtonAuto));
    mainButton.setHelpText (tr (! ac.created ? Txt::CreateHint
                                : ac.isRunning() ? Txt::StopHint : Txt::PlayHintAuto));

    list.updateContent();
    list.repaint();
}

int AutoCafPanel::getNumRows()
{
    return ac.playlist.size();
}

juce::String AutoCafPanel::getNameForRow (int row)
{
    if (! juce::isPositiveAndBelow (row, ac.playlist.size()))
        return {};

    return tr (ac.isRunning() && row == ac.currentTrack() ? Txt::RowPlaying : Txt::RowTrack,
               row + 1, ac.playlist[row].getFileNameWithoutExtension());
}

void AutoCafPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, ac.playlist.size()))
        return;

    const bool playing = ac.isRunning() && row == ac.currentTrack();

    if (selected)
        g.fillAll (Tema::selecao);
    else if (playing)
        g.fillAll (Tema::amarelo);

    g.setColour (Tema::gelo);
    g.setFont (juce::FontOptions (18.0f, playing ? juce::Font::bold : juce::Font::plain));
    g.drawText (getNameForRow (row), 10, 0, width - 20, height, juce::Justification::centredLeft, true);
}

void AutoCafPanel::speakRow (int row)
{
    if (ac.playlist.isEmpty())
        announce (tr (Txt::ListEmpty));
    else if (juce::isPositiveAndBelow (row, ac.playlist.size()))
        announce (getNameForRow (row));
}

void AutoCafPanel::selectedRowsChanged (int lastRowSelected)
{
    if (! quiet)
        speakRow (lastRowSelected);
}

void AutoCafPanel::deleteKeyPressed (int)
{
    removeSelected();
}

bool AutoCafPanel::TrackList::keyPressed (const juce::KeyPress& key)
{
    const int before = getSelectedRow();
    const bool handled = juce::ListBox::keyPressed (key);

    const bool nav = key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey)
                  || key.isKeyCode (juce::KeyPress::homeKey) || key.isKeyCode (juce::KeyPress::endKey);

    if (nav && getSelectedRow() == before)
        owner.speakRow (before);

    return handled;
}

void AutoCafPanel::TrackList::focusGained (FocusChangeType cause)
{
    juce::ListBox::focusGained (cause);

    if (owner.quiet)
        return;

    if (getSelectedRow() < 0 && ! owner.ac.playlist.isEmpty())
        selectRow (0);
    else
        owner.speakRow (getSelectedRow());
}

//==============================================================================
void AutoCafPanel::addTracks()
{
    // Abre na ultima pasta usada (opcao da guia Auto-CAF) ou na pasta padrao das musicas.
    const auto startFolder = Settings::autoCafRememberFolder() ? Settings::autoCafLastFolder() : Settings::musicFolder();

    chooser = std::make_unique<juce::FileChooser> (tr (Txt::ChooseTracksTitle), startFolder,
                                                   "*.mp3;*.wav;*.flac;*.ogg;*.aif;*.aiff;*.m4a;*.aac;*.mp4;*.wma");

    // O vigia da janela nao conta a caixa do Windows como travamento.
    auto pausa = std::make_shared<Watchdog::Pausa>();

    CaixaArquivo::vigiar ("Auto-CAF: escolher faixas");     // a caixa nao fica escondida atras do CAF-DJ (0.82-beta4)
    chooser->launchAsync (juce::FileBrowserComponent::openMode
                              | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [pausa, safe = juce::Component::SafePointer<AutoCafPanel> (this)] (const juce::FileChooser& fc)
    {
        if (safe == nullptr)
            return;

        int added = 0;

        for (auto& f : fc.getResults())
        {
            if (f.existsAsFile())
            {
                safe->ac.playlist.add (f);
                ++added;
            }
        }

        if (added > 0)
        {
            Settings::setAutoCafLastFolder (fc.getResults().getFirst().getParentDirectory());
            safe->ac.listChanged();
        }

        safe->updateUi();

        if (added == 0)
        {
            announce (tr (safe->ac.playlist.isEmpty() ? Txt::NoneAddedEmpty : Txt::NoneAdded));
            return;
        }

        announce ((added == 1 ? tr (Txt::OneAdded, safe->ac.playlist.size())
                              : tr (Txt::ManyAdded, added, safe->ac.playlist.size()))
                  + (safe->ac.isRunning() ? tr (Txt::AddedToQueue) : juce::String()));

        // O foco volta ao Adicionar: e comum adicionar faixas de varias pastas, uma de cada vez.
        safe->addButton.grabKeyboardFocus();
    });
}

void AutoCafPanel::removeSelected()
{
    if (ac.isRunning())
    {
        announce (tr (Txt::StopToRemove));
        return;
    }

    const int row = list.getSelectedRow();

    if (! juce::isPositiveAndBelow (row, ac.playlist.size()))
    {
        announce (tr (ac.playlist.isEmpty() ? Txt::ListEmpty : Txt::ChooseTrackFirst));
        return;
    }

    const auto name = ac.playlist[row].getFileNameWithoutExtension();
    ac.playlist.remove (row);
    ac.listChanged();
    updateUi();

    {
        const juce::ScopedValueSetter<bool> q (quiet, true);

        if (! ac.playlist.isEmpty())
            list.selectRow (juce::jmin (row, ac.playlist.size() - 1));
    }

    announce (tr (Txt::Removed, name, ac.playlist.size()));
}

void AutoCafPanel::mainAction()
{
    if (! ac.created)
    {
        if (ac.playlist.isEmpty())
        {
            announce (tr (Txt::AddBeforeCreate));
            return;
        }

        ac.created = true;
        const auto saved = saveListIfWanted();

        // Config, secao Avancado: "Dar Play na lista ao criar".
        if (Settings::autoCafPlayOnCreate())
        {
            if (saved.isNotEmpty())
                announce (saved.trimCharactersAtStart (". "));

            ac.start();
            closeParentDialog (*this);
            return;
        }

        announce (tr (Txt::ListCreated, ac.playlist.size()) + saved);
        closeParentDialog (*this);
        return;
    }

    if (ac.isRunning())
    {
        ac.stop();
        updateUi();
        return;
    }

    ac.start();

    if (ac.isRunning())
        closeParentDialog (*this);   // volta para os decks; o Auto-CAF fala cada faixa nova
}

juce::String AutoCafPanel::saveListIfWanted()
{
    if (! saveBox.getToggleState() || ac.playlist.isEmpty())
        return {};

    auto name = juce::File::createLegalFileName (nameEditor.getText().trim());

    if (name.isEmpty())
        name = "CAF-DJ " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M");

    // Nunca por cima de uma lista que ja existe: top20 vira "top20 (2)", "top20 (3)"...
    auto file = AutoCaf::playlistFolder().getChildFile (name + ".m3u8");

    for (int n = 2; file.exists() && n < 1000; ++n)
        file = AutoCaf::playlistFolder().getChildFile (name + " (" + juce::String (n) + ").m3u8");

    name = file.getFileNameWithoutExtension();

    if (! AutoCaf::savePlaylist (ac.playlist, file))
        return tr (Txt::ListSaveFailed, file.getFullPathName());

    return tr (Txt::ListSaved, name);
}

void AutoCafPanel::openList()
{
    const auto folder = AutoCaf::playlistFolder();
    chooser = std::make_unique<juce::FileChooser> (tr (Txt::OpenListTitle), folder.isDirectory() ? folder : Settings::musicFolder(),
                                                   "*.m3u;*.m3u8;*.pls");

    // O vigia da janela nao conta a caixa do Windows como travamento.
    auto pausa = std::make_shared<Watchdog::Pausa>();

    CaixaArquivo::vigiar ("Auto-CAF: abrir lista");     // a caixa nao fica escondida atras do CAF-DJ (0.82-beta4)
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [pausa, safe = juce::Component::SafePointer<AutoCafPanel> (this)] (const juce::FileChooser& fc)
    {
        if (safe == nullptr || fc.getResult() == juce::File())
            return;

        const auto tracks = AutoCaf::readPlaylist (fc.getResult());

        if (tracks.isEmpty())
        {
            announce (tr (Txt::ListNoTracks, fc.getResult().getFileNameWithoutExtension()));
            return;
        }

        const auto name = fc.getResult().getFileNameWithoutExtension();

        // Mesclar (Config, Opcoes do Auto-CAF) junta com a lista que ja esta; senao, a lista aberta
        // substitui a anterior. Tocando, nao da para trocar a lista debaixo dele.
        if (Settings::autoCafMergeLists() || safe->ac.playlist.isEmpty())
        {
            safe->ac.playlist.addArray (tracks);
            safe->ac.listChanged();
            safe->updateUi();
            announce (tr (Txt::ListOpened, name, tracks.size(), safe->ac.playlist.size()));
        }
        else if (safe->ac.isRunning())
        {
            announce (tr (Txt::StopToReplaceList));
            return;
        }
        else
        {
            safe->ac.playlist = tracks;
            safe->ac.forgetPosition();
            safe->ac.listChanged();
            safe->updateUi();
            announce (tr (Txt::ListReplaced, name, tracks.size()));
        }

        safe->mainButton.grabKeyboardFocus();
    });
}

void AutoCafPanel::clearList()
{
    if (ac.isRunning())
    {
        announce (tr (Txt::StopToClear));
        return;
    }

    ac.playlist.clear();
    ac.created = false;
    ac.forgetPosition();
    updateUi();
    announce (tr (Txt::ListCleared));
}

//==============================================================================
void AutoCafPanel::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void AutoCafPanel::resized()
{
    // Na tela, na mesma ordem do Tab: Adicionar, Remover, Aleatorio / Criar, Limpar lista (, Aplicar).
    auto r = getLocalBounds().reduced (12);
    statusLabel.setBounds (r.removeFromTop (32));
    r.removeFromTop (6);

    auto bottom = r.removeFromBottom (44);
    auto saveRow = r.removeFromBottom (44).withTrimmedBottom (6);
    auto top = r.removeFromBottom (54).withTrimmedBottom (10);

    const int w = top.getWidth() / 4;
    addButton.setBounds (top.removeFromLeft (w).reduced (4, 0));
    removeButton.setBounds (top.removeFromLeft (w).reduced (4, 0));
    openButton.setBounds (top.removeFromLeft (w).reduced (4, 0));
    shuffleBox.setBounds (top.reduced (4, 0));

    saveBox.setBounds (saveRow.removeFromLeft (200));
    saveRow.removeFromLeft (70);       // rotulo Nome
    nameEditor.setBounds (saveRow.reduced (4, 4));

    const int third = bottom.getWidth() / 3;
    mainButton.setBounds (bottom.removeFromLeft (third).reduced (4, 0));
    clearButton.setBounds (bottom.removeFromLeft (third).reduced (4, 0));
    closeButton.setBounds (bottom.reduced (4, 0));

    r.removeFromBottom (10);
    list.setBounds (r);
}
}

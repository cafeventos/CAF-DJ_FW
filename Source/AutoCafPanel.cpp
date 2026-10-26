#include "AutoCafPanel.h"
#include "Dialogs.h"
#include "Settings.h"
#include "Speech.h"
#include "Theme.h"

namespace cafdj
{
AutoCafPanel::AutoCafPanel (AutoCaf& autoCaf, bool openExplorerNow)
    : ac (autoCaf)
{
    setTitle ("Auto-CAF");
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);

    statusLabel.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    statusLabel.setColour (juce::Label::textColourId, Brasil::azul);
    statusLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (statusLabel);

    list.setTitle (T ("Faixas do Auto-CAF"));
    list.setRowHeight (30);
    list.setColour (juce::ListBox::backgroundColourId, Brasil::branco);
    list.setColour (juce::ListBox::outlineColourId, Brasil::azul);
    list.setOutlineThickness (1);
    addAndMakeVisible (list);

    addButton.setButtonText ("Adicionar");
    addButton.setHelpText (T ("Abre o Explorer. Dá para escolher várias faixas de uma vez com Ctrl ou Shift."));
    addButton.onClick = [this] { addTracks(); };

    removeButton.setButtonText ("Remover");
    removeButton.setHelpText (T ("Remove a faixa escolhida na lista. Atalho na lista: Delete"));
    removeButton.onClick = [this] { removeSelected(); };

    mainButton.onClick = [this] { mainAction(); };

    // Aleatorio: comeca como esta na guia Auto-CAF do Config, e vale para esta lista.
    shuffleBox.setButtonText (T ("Aleatório"));
    shuffleBox.setToggleState (ac.shuffle, juce::dontSendNotification);
    shuffleBox.onClick = [this] { ac.shuffle = shuffleBox.getToggleState(); };
    addAndMakeVisible (shuffleBox);

    clearButton.setButtonText (T ("Limpar lista"));
    clearButton.onClick = [this] { clearList(); };

    closeButton.setButtonText (T ("Aplicar"));
    closeButton.onClick = [this] { closeParentDialog (*this); };

    // Ordem do Tab: lista, Adicionar, Remover, Aleatorio, Criar (ou Play), Limpar lista, Aplicar.
    int order = 1;
    list.setExplicitFocusOrder (order++);
    addButton.setExplicitFocusOrder (order++);
    removeButton.setExplicitFocusOrder (order++);
    shuffleBox.setExplicitFocusOrder (order++);
    mainButton.setExplicitFocusOrder (order++);
    clearButton.setExplicitFocusOrder (order++);
    closeButton.setExplicitFocusOrder (order++);

    for (auto* b : { &mainButton, &addButton, &removeButton, &clearButton, &closeButton })
    {
        b->setColour (juce::TextButton::buttonColourId, Brasil::azul);
        b->setColour (juce::TextButton::textColourOffId, Brasil::branco);
        addAndMakeVisible (b);
    }

    mainButton.setColour (juce::TextButton::buttonColourId, Brasil::verde);

    updateUi();
    setSize (680, 560);

    // Primeira vez: vai direto para o Explorer escolher as faixas.
    if (openExplorerNow)
        juce::Timer::callAfterDelay (700, [safe = juce::Component::SafePointer<AutoCafPanel> (this)]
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
        statusLabel.setText (T ("Tocando: ") + ac.currentName(), juce::dontSendNotification);
    else
        statusLabel.setText (count == 0 ? T ("Lista vazia")
                                        : juce::String (count) + (count == 1 ? T (" faixa na lista") : T (" faixas na lista")),
                             juce::dontSendNotification);

    mainButton.setButtonText (! ac.created ? T ("Criar")
                              : ac.isRunning() ? T ("Parar Auto-CAF") : T ("Play"));
    mainButton.setHelpText (! ac.created ? T ("Fecha esta janela com a lista pronta")
                            : ac.isRunning() ? T ("Para a mixagem automática; a música continua")
                                             : T ("Começa a mixagem automática da lista"));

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

    juce::String s;
    s << (row + 1) << ". " << ac.playlist[row].getFileNameWithoutExtension();

    if (ac.isRunning() && row == ac.currentTrack())
        s << T (", tocando");

    return s;
}

void AutoCafPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, ac.playlist.size()))
        return;

    const bool playing = ac.isRunning() && row == ac.currentTrack();

    if (selected)
        g.fillAll (Brasil::azul);
    else if (playing)
        g.fillAll (Brasil::amarelo);

    g.setColour (selected ? Brasil::branco : juce::Colours::black);
    g.setFont (juce::FontOptions (18.0f, playing ? juce::Font::bold : juce::Font::plain));
    g.drawText (getNameForRow (row), 10, 0, width - 20, height, juce::Justification::centredLeft, true);
}

void AutoCafPanel::speakRow (int row)
{
    if (ac.playlist.isEmpty())
        announce (T ("Lista vazia"));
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

    chooser = std::make_unique<juce::FileChooser> (T ("Auto-CAF: escolha as faixas"), startFolder,
                                                   "*.mp3;*.wav;*.flac;*.ogg;*.aif;*.aiff;*.m4a;*.aac;*.mp4;*.wma");

    chooser->launchAsync (juce::FileBrowserComponent::openMode
                              | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [safe = juce::Component::SafePointer<AutoCafPanel> (this)] (const juce::FileChooser& fc)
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
            announce (safe->ac.playlist.isEmpty() ? T ("Nenhuma faixa adicionada. A lista está vazia.")
                                                  : T ("Nenhuma faixa adicionada."));
            return;
        }

        announce ((added == 1 ? T ("1 faixa adicionada") : juce::String (added) + T (" faixas adicionadas"))
                      + T (". Total: ") + juce::String (safe->ac.playlist.size()) + ".");

        // Proximo passo natural: Criar (primeira vez) ou Play.
        safe->mainButton.grabKeyboardFocus();
    });
}

void AutoCafPanel::removeSelected()
{
    if (ac.isRunning())
    {
        announce (T ("Pare o Auto-CAF para remover faixas."));
        return;
    }

    const int row = list.getSelectedRow();

    if (! juce::isPositiveAndBelow (row, ac.playlist.size()))
    {
        announce (ac.playlist.isEmpty() ? T ("Lista vazia") : T ("Escolha uma faixa na lista primeiro."));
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

    announce (T ("Removida: ") + name + T (". Restam ") + juce::String (ac.playlist.size()) + ".");
}

void AutoCafPanel::mainAction()
{
    if (! ac.created)
    {
        if (ac.playlist.isEmpty())
        {
            announce (T ("Adicione faixas antes de criar a lista."));
            return;
        }

        ac.created = true;
        announce (T ("Lista do Auto-CAF criada com ") + juce::String (ac.playlist.size())
                  + T (" faixas. Abra o Auto-CAF de novo para tocar."));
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

void AutoCafPanel::clearList()
{
    if (ac.isRunning())
    {
        announce (T ("Pare o Auto-CAF para limpar a lista."));
        return;
    }

    ac.playlist.clear();
    ac.created = false;
    updateUi();
    announce (T ("Lista limpa."));
}

//==============================================================================
void AutoCafPanel::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
}

void AutoCafPanel::resized()
{
    // Na tela, na mesma ordem do Tab: Adicionar, Remover, Aleatorio / Criar, Limpar lista (, Aplicar).
    auto r = getLocalBounds().reduced (12);
    statusLabel.setBounds (r.removeFromTop (32));
    r.removeFromTop (6);

    auto bottom = r.removeFromBottom (44);
    auto top = r.removeFromBottom (54).withTrimmedBottom (10);

    const int w = top.getWidth() / 3;
    addButton.setBounds (top.removeFromLeft (w).reduced (4, 0));
    removeButton.setBounds (top.removeFromLeft (w).reduced (4, 0));
    shuffleBox.setBounds (top.reduced (4, 0));

    const int third = bottom.getWidth() / 3;
    mainButton.setBounds (bottom.removeFromLeft (third).reduced (4, 0));
    clearButton.setBounds (bottom.removeFromLeft (third).reduced (4, 0));
    closeButton.setBounds (bottom.reduced (4, 0));

    r.removeFromBottom (10);
    list.setBounds (r);
}
}

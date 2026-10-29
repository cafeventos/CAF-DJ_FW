#include "Library.h"
#include "Lang.h"
#include "Dialogs.h"
#include "Settings.h"
#include "Theme.h"

namespace cafdj
{
//==============================================================================
bool LibraryBrowser::isAudioFile (const juce::File& f)
{
    return f.hasFileExtension ("mp3;wav;flac;ogg;aif;aiff;m4a;aac;mp4;wma");
}

void LibraryBrowser::ensureScanned()
{
    // Se a pasta padrao mudou em Config, recomeca nela.
    const auto newRoot = Settings::musicFolder();

    if (! scanned || newRoot != root)
    {
        root = newRoot;
        scan (root);
        scanned = true;
    }
}

void LibraryBrowser::scan (const juce::File& folder, const juce::File& select)
{
    dir = folder;
    entries.clearQuick();
    current = 0;

    auto folders = folder.findChildFiles (juce::File::findDirectories | juce::File::ignoreHiddenFiles, false);
    auto files   = folder.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false);

    auto byName = [] (const juce::File& a, const juce::File& b)
    { return a.getFileName().compareNatural (b.getFileName()) < 0; };

    std::sort (folders.begin(), folders.end(), byName);
    std::sort (files.begin(), files.end(), byName);

    entries.addArray (folders);

    for (auto& f : files)
        if (isAudioFile (f))
            entries.add (f);

    if (select != juce::File())
        current = juce::jmax (0, entries.indexOf (select));
}

juce::String LibraryBrowser::nameOf (int i) const
{
    if (! juce::isPositiveAndBelow (i, entries.size()))
        return {};

    const auto& f = entries.getReference (i);
    // Sem a palavra "Pasta": a fala fica curta. Na tela, as pastas aparecem em negrito.
    return f.isDirectory() ? f.getFileName() : f.getFileNameWithoutExtension();
}

juce::String LibraryBrowser::describeCurrent()
{
    ensureScanned();

    if (entries.isEmpty())
        return tr (Txt::EmptyFolder, dir.getFileName());

    return nameOf (current);
}

void LibraryBrowser::setIndex (int i)
{
    ensureScanned();
    current = juce::jlimit (0, juce::jmax (0, entries.size() - 1), i);
}

juce::String LibraryBrowser::move (int delta)
{
    ensureScanned();

    if (entries.isEmpty())
        return describeCurrent();

    current = juce::jlimit (0, entries.size() - 1, current + delta);
    changed();
    return nameOf (current);
}

juce::String LibraryBrowser::enter()
{
    ensureScanned();

    if (entries.isEmpty())
        return describeCurrent();

    const auto f = entries[current];

    if (! f.isDirectory())
        return tr (Txt::TrackChosen, f.getFileNameWithoutExtension());

    scan (f);
    changed();

    if (entries.isEmpty())
        return tr (Txt::FolderEmptyShort, f.getFileName());

    if (! Settings::speakFolderCount())
        return tr (Txt::FolderFirst, f.getFileName(), nameOf (0));

    return entries.size() == 1 ? tr (Txt::FolderOneItem, f.getFileName(), nameOf (0))
                               : tr (Txt::FolderItems, f.getFileName(), entries.size(), nameOf (0));
}

juce::String LibraryBrowser::up()
{
    ensureScanned();

    if (dir == root || ! dir.isAChildOf (root))
        return tr (Txt::AlreadyTop, describeCurrent());

    const auto from = dir;
    scan (dir.getParentDirectory(), from);
    changed();
    return tr (Txt::WentBackTo, dir.getFileName(), describeCurrent());
}

juce::File LibraryBrowser::selectedTrack()
{
    ensureScanned();

    if (! juce::isPositiveAndBelow (current, entries.size()) || entries[current].isDirectory())
        return {};

    return entries[current];
}

//==============================================================================
LibraryPanel::LibraryPanel (LibraryBrowser& b, std::function<void (int, const juce::File&)> loadToDeck)
    : browser (b), loadCallback (std::move (loadToDeck))
{
    setTitle (tr (Txt::LibraryName));
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);

    folderLabel.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    folderLabel.setColour (juce::Label::textColourId, Brasil::azul);
    addAndMakeVisible (folderLabel);

    list.setTitle (tr (Txt::MusicList));
    list.setRowHeight (30);
    list.setColour (juce::ListBox::backgroundColourId, Brasil::branco);
    list.setColour (juce::ListBox::outlineColourId, Brasil::azul);
    list.setOutlineThickness (1);
    addAndMakeVisible (list);

    loadAButton.setButtonText (tr (Txt::LoadIntoA));
    loadAButton.setHelpText (tr (Txt::ShortcutOnly, "Ctrl+L"));
    loadAButton.onClick = [this] { load (0); };

    loadBButton.setButtonText (tr (Txt::LoadIntoB));
    loadBButton.setHelpText (tr (Txt::ShortcutOnly, "Alt+L"));
    loadBButton.onClick = [this] { load (1); };

    upButton.setButtonText (tr (Txt::FolderUp));
    upButton.setHelpText (tr (Txt::ShortcutOnly, "Backspace"));
    upButton.onClick = [this] { goUp(); };

    closeButton.setButtonText (tr (Txt::Apply));
    closeButton.onClick = [this] { closeParentDialog (*this); };

    int order = 1;
    list.setExplicitFocusOrder (order++);

    for (auto* btn : { &loadAButton, &loadBButton, &upButton, &closeButton })
    {
        btn->setColour (juce::TextButton::buttonColourId, Brasil::azul);
        btn->setColour (juce::TextButton::textColourOffId, Brasil::branco);
        btn->setExplicitFocusOrder (order++);
        addAndMakeVisible (btn);
    }

    // O BROWSE da controladora mexe na mesma lista: a janela acompanha.
    browser.onChanged = [safe = juce::Component::SafePointer<LibraryPanel> (this)]
    {
        if (safe != nullptr)
            safe->syncFromBrowser();
    };

    syncFromBrowser();
    setSize (640, 520);
}

LibraryPanel::~LibraryPanel()
{
    browser.onChanged = nullptr;
}

void LibraryPanel::syncFromBrowser()
{
    const juce::ScopedValueSetter<bool> q (quiet, true);
    folderLabel.setText (browser.folder().getFullPathName(), juce::dontSendNotification);
    list.updateContent();

    if (browser.size() > 0)
    {
        list.selectRow (browser.index());
        list.scrollToEnsureRowIsOnscreen (browser.index());
    }
    else
    {
        list.deselectAllRows();
    }

    list.repaint();
}

void LibraryPanel::focusFirst()
{
    // O titulo da janela ja fala a pasta e o item atual.
    syncFromBrowser();
    const juce::ScopedValueSetter<bool> q (quiet, true);
    list.grabKeyboardFocus();
}

void LibraryPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, browser.size()))
        return;

    if (selected)
        g.fillAll (Brasil::azul);

    g.setColour (selected ? Brasil::branco : juce::Colours::black);
    g.setFont (juce::FontOptions (18.0f, browser.isFolder (row) ? juce::Font::bold : juce::Font::plain));
    g.drawText (browser.nameOf (row), 10, 0, width - 20, height, juce::Justification::centredLeft, true);
}

void LibraryPanel::selectedRowsChanged (int row)
{
    if (quiet || row < 0)
        return;

    browser.setIndex (row);
    announce (browser.describeCurrent());
}

void LibraryPanel::enter()
{
    announce (browser.enter());
    list.grabKeyboardFocus();
}

void LibraryPanel::goUp()
{
    announce (browser.up());
    list.grabKeyboardFocus();
}

void LibraryPanel::load (int deck)
{
    const auto track = browser.selectedTrack();

    if (track == juce::File())
    {
        announce (tr (Txt::ChooseTrackFirst));
        return;
    }

    if (loadCallback)
        loadCallback (deck, track);
}

bool LibraryPanel::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const int code = key.getKeyCode();

    if ((code == 'L' || code == 'l') && ! mods.isShiftDown())
    {
        if (mods.isCtrlDown() && ! mods.isAltDown())  { load (0); return true; }
        if (mods.isAltDown() && ! mods.isCtrlDown())  { load (1); return true; }
    }

    if (key.isKeyCode (juce::KeyPress::backspaceKey))
    {
        goUp();
        return true;
    }

    return false;
}

bool LibraryPanel::EntryList::keyPressed (const juce::KeyPress& key)
{
    // Backspace volta uma pasta (a lista do JUCE trataria como Delete).
    if (key.isKeyCode (juce::KeyPress::backspaceKey))
    {
        owner.goUp();
        return true;
    }

    const int before = getSelectedRow();
    const bool handled = juce::ListBox::keyPressed (key);

    const bool nav = key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey)
                  || key.isKeyCode (juce::KeyPress::homeKey) || key.isKeyCode (juce::KeyPress::endKey);

    if (nav && getSelectedRow() == before)
        announce (owner.browser.describeCurrent());

    return handled;
}

void LibraryPanel::EntryList::focusGained (FocusChangeType cause)
{
    juce::ListBox::focusGained (cause);

    if (! owner.quiet)
        announce (owner.browser.describeCurrent());
}

void LibraryPanel::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
}

void LibraryPanel::resized()
{
    auto r = getLocalBounds().reduced (14);
    folderLabel.setBounds (r.removeFromTop (30));
    r.removeFromTop (6);

    auto buttons = r.removeFromBottom (46);
    const int w = buttons.getWidth() / 4;
    loadAButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    loadBButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    upButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    closeButton.setBounds (buttons.reduced (4, 0));

    r.removeFromBottom (10);
    list.setBounds (r);
}
}

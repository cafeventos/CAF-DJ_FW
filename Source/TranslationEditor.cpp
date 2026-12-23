#include "Tema.h"
#include "TranslationEditor.h"
#include "Settings.h"
#include "Speech.h"
#include "Theme.h"
#include "Queda.h"
#include <set>

namespace cafdj
{
namespace
{
    std::set<int> placeholdersOf (const juce::String& s)
    {
        std::set<int> found;

        for (int i = 0; i + 1 < s.length(); ++i)
            if (s[i] == '@' && s[i + 1] >= '1' && s[i + 1] <= '9')
                found.insert (s[i + 1] - '0');

        return found;
    }

    void styleReadOnly (juce::TextEditor& e)
    {
        e.setReadOnly (true);
        e.setMultiLine (true, true);
        e.setCaretVisible (true);     // o NVDA le com as setas
        e.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xfff2f4f8));
        e.setFont (juce::FontOptions (18.0f));
    }
}

//==============================================================================
juce::String TranslationEditor::checkPlaceholders (const juce::String& original, const juce::String& text)
{
    if (text.containsChar ('"'))
        return tr (Txt::EditorNoQuotes);

    const auto want = placeholdersOf (original), have = placeholdersOf (text);

    for (int n : want)
        if (have.count (n) == 0)
            return tr (Txt::EditorMissingValue, "@" + juce::String (n));

    for (int n : have)
        if (want.count (n) == 0)
            return tr (Txt::EditorExtraValue, "@" + juce::String (n));

    return {};
}

juce::String TranslationEditor::sample (const juce::String& text)
{
    // Valores de exemplo: A, 3, 128 BPM... o suficiente para ouvir o ritmo da frase.
    return Lang::fill (text, { "A", "3", "128 BPM", "4", "5", "6", "7", "8", "9" });
}

//==============================================================================
TranslationEditor::TranslationEditor()
{
    setTitle (tr (Txt::EditorTitle));
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);
    destinationFolder = Settings::dataFolder().getChildFile ("lang");

    auto label = [this] (juce::Label& l, Txt t, juce::Component& target)
    {
        l.setText (tr (t), juce::dontSendNotification);
        l.setColour (juce::Label::textColourId, Tema::gelo);
        l.setFont (juce::FontOptions (16.0f, juce::Font::bold));
        l.attachToComponent (&target, false);
        addAndMakeVisible (l);
        target.setTitle (tr (t));
    };

    label (languageLabel, Txt::EditorLanguage, languageBox);
    languageBox.onChange = [this] { choose (languageBox.getSelectedIndex(), filterBox.getSelectedIndex()); showPhrase (true); };
    addAndMakeVisible (languageBox);

    label (filterLabel, Txt::EditorFilter, filterBox);
    filterBox.setOptions ({ tr (Txt::EditorFilterTodo), tr (Txt::EditorFilterReview), tr (Txt::EditorFilterAll) }, 0);
    filterBox.onChange = [this] { choose (languageBox.getSelectedIndex(), filterBox.getSelectedIndex()); showPhrase (true); };
    addAndMakeVisible (filterBox);

    progressLabel.setColour (juce::Label::textColourId, Tema::verde);
    progressLabel.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    addAndMakeVisible (progressLabel);

    label (originalLabel, Txt::EditorOriginal, originalText);
    styleReadOnly (originalText);
    addAndMakeVisible (originalText);

    label (contextLabel, Txt::EditorContext, contextText);
    styleReadOnly (contextText);
    addAndMakeVisible (contextText);

    label (translationLabel, Txt::EditorTranslation, translation);
    translation.setMultiLine (false);
    translation.setColour (juce::TextEditor::outlineColourId, Tema::linha);
    translation.setColour (juce::TextEditor::focusedOutlineColourId, Tema::amarelo);
    translation.setReturnKeyStartsNewLine (false);
    translation.setFont (juce::FontOptions (18.0f));
    translation.setHelpText (tr (Txt::EditorKeysHint));
    addAndMakeVisible (translation);

    label (newNameLabel, Txt::EditorNewName, newName);
    label (newCodeLabel, Txt::EditorNewCode, newCode);
    newCode.setHelpText (tr (Txt::EditorNewCodeHint));
    for (auto* e : { &newName, &newCode })
    {
        e->setColour (juce::TextEditor::outlineColourId, Tema::linha);
        addChildComponent (e);
    }
    newNameLabel.setVisible (false);
    newCodeLabel.setVisible (false);

    previousButton.setButtonText (tr (Txt::EditorPrevious));
    previousButton.onClick = [this] { move (-1); showPhrase (true); };
    nextButton.setButtonText (tr (Txt::EditorNext));
    nextButton.onClick = [this] { move (1); showPhrase (true); };
    listenButton.setButtonText (tr (Txt::EditorListen));
    listenButton.onClick = [this] { announce (sample (translation.getText().isNotEmpty() ? translation.getText()
                                                                                        : originalText.getText())); };
    saveButton.setButtonText (tr (Txt::EditorSave));
    saveButton.onClick = [this] { if (saveCurrent (translation.getText())) showPhrase (true); };
    createButton.setButtonText (tr (Txt::EditorCreate));
    createButton.onClick = [this] { createLanguage(); };
    addChildComponent (createButton);
    closeButton.setButtonText (tr (Txt::EditorClose));
    closeButton.onClick = [this]
    {
        if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
            dw->exitModalState (0);
    };

    for (auto* b : { &previousButton, &nextButton, &listenButton, &saveButton, &closeButton, &createButton })
    {
        b->setColour (juce::TextButton::buttonColourId, Tema::botao);
        b->setColour (juce::TextButton::textColourOffId, Tema::gelo);
        if (b != &createButton)
            addAndMakeVisible (b);
    }

    // Tab: idioma, filtro, original, contexto, traducao, Salvar, Ouvir, Anterior, Proxima, Fechar.
    int order = 1;
    for (juce::Component* c : std::initializer_list<juce::Component*> { &languageBox, &newName, &newCode, &createButton, &filterBox,
                                                                         &originalText, &contextText, &translation, &saveButton,
                                                                         &listenButton, &previousButton, &nextButton, &closeButton })
        c->setExplicitFocusOrder (order++);

    reloadLanguages();
    // Comeca no idioma em uso (se nao for o portugues do Brasil) ou no primeiro da lista.
    int start = 0;

    for (size_t i = 0; i < languages.size(); ++i)
        if (languages[i].code == Lang::currentCode())
            start = (int) i;

    languageBox.setOptions (languageBox.getItems(), start);
    choose (start, 0);
    showPhrase (false);
    setSize (760, 600);
}

TranslationEditor::~TranslationEditor() = default;

void TranslationEditor::open (juce::Component* near)
{
    auto* editor = new TranslationEditor();
    juce::Component::SafePointer<TranslationEditor> safe (editor);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (editor);
    options.dialogTitle = tr (Txt::EditorTitle);
    options.componentToCentreAround = near;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.launchAsync();

    Queda::depois (300, "Editor de traducao: foco na janela", [safe]
    {
        if (safe == nullptr)
            return;

        if (auto* window = safe->getTopLevelComponent())
            window->toFront (true);

        safe->focusFirst();
        announce (tr (Txt::EditorTitle) + ". " + safe->phraseSummary(), false);
    });
}

void TranslationEditor::focusFirst()
{
    if (! phrases.empty())
        translation.grabKeyboardFocus();
    else
        languageBox.grabKeyboardFocus();
}

//==============================================================================
void TranslationEditor::reloadLanguages()
{
    languages.clear();

    for (auto& a : Lang::scan (Lang::folders()))
        if (a.code != "pt-br")
            languages.push_back (a);

    juce::StringArray names;

    for (auto& a : languages)
        names.add (a.name + " (" + a.code + ")");

    names.add (tr (Txt::EditorNewLanguage));
    languageBox.setOptions (names, 0);
}

void TranslationEditor::choose (int languageIndex, int filter)
{
    filterMode = juce::jlimit (0, 2, filter);
    const bool creating = languageIndex >= (int) languages.size();

    for (juce::Component* c : std::initializer_list<juce::Component*> { &newName, &newCode, &createButton, &newNameLabel, &newCodeLabel })
        c->setVisible (creating);

    if (creating)
    {
        languageFile = {};
        languageSource = juce::File();
        phrases.clear();
        index = 0;
        resized();
        return;
    }

    const auto& a = languages[(size_t) juce::jmax (0, languageIndex)];
    languageSource = a.file;
    languageFile = Lang::parse (Lang::readFile (a.file));

    if (languageFile.code.isEmpty())   languageFile.code = a.code;
    if (languageFile.name.isEmpty())   languageFile.name = a.name;

    rebuildPhrases();
    resized();
}

void TranslationEditor::rebuildPhrases()
{
    phrases.clear();

    for (int i = 0; i < Lang::count; ++i)
    {
        const auto t = (Txt) i;
        const bool has = languageFile.translations.count (Lang::entry (t).key) > 0;

        if (filterMode == 2 || (filterMode == 0 && ! has) || (filterMode == 1 && languageFile.needsReview (t)))
            phrases.push_back (t);
    }

    index = juce::jlimit (0, juce::jmax (0, (int) phrases.size() - 1), index);
}

Txt TranslationEditor::currentPhrase() const
{
    return phrases.empty() ? Txt::count : phrases[(size_t) index];
}

void TranslationEditor::move (int delta)
{
    if (phrases.empty())
        return;

    index = juce::jlimit (0, (int) phrases.size() - 1, index + delta);
}

juce::String TranslationEditor::progressText() const
{
    if (languageFile.code.isEmpty())
        return {};

    return tr (Txt::EditorProgress, languageFile.name, languageFile.missing(), languageFile.toReview());
}

juce::String TranslationEditor::phraseSummary() const
{
    if (languageFile.code.isEmpty())
        return tr (Txt::EditorNewLanguageHelp);

    if (phrases.empty())
        return progressText() + ". " + tr (filterMode == 1 ? Txt::EditorNothingToReview : Txt::EditorComplete);

    const auto t = currentPhrase();
    const auto it = languageFile.translations.find (Lang::entry (t).key);
    const auto current = it != languageFile.translations.end() ? it->second.text : juce::String();
    const auto context = Lang::contextFor (t, Lang::currentCode() != "pt-br");

    return tr (Txt::EditorPhrase, index + 1, (int) phrases.size(), Lang::portuguese (t),
               context.isNotEmpty() ? context : tr (Txt::EditorNoContext),
               current.isNotEmpty() ? current : tr (Txt::EditorEmpty));
}

void TranslationEditor::showPhrase (bool speak)
{
    progressLabel.setText (progressText(), juce::dontSendNotification);
    const auto t = currentPhrase();

    if (t == Txt::count)
    {
        originalText.setText ({}, false);
        contextText.setText ({}, false);
        translation.setText ({}, false);
    }
    else
    {
        const auto it = languageFile.translations.find (Lang::entry (t).key);
        originalText.setText (Lang::portuguese (t), false);
        contextText.setText (Lang::contextFor (t, Lang::currentCode() != "pt-br"), false);
        // Sem traducao: o campo comeca vazio (o tradutor escreve do zero, sem apagar o portugues).
        translation.setText (it != languageFile.translations.end() ? it->second.text : juce::String(), false);
        translation.selectAll();
    }

    if (speak)
        announce (phraseSummary());
}

bool TranslationEditor::saveCurrent (const juce::String& text)
{
    const auto t = currentPhrase();

    if (t == Txt::count)
        return false;

    auto value = text.trim();

    if (value.isNotEmpty())
    {
        // Frases que emendam em outra (" Deck A: vazio.") guardam o espaco do original, que o
        // tradutor nem ouve no leitor de tela.
        const auto pt = Lang::portuguese (t);
        value = pt.substring (0, pt.length() - pt.trimStart().length()) + value
              + pt.substring (pt.trimEnd().length());
    }

    if (value.isEmpty())
    {
        announce (tr (Txt::EditorEmptyNotSaved));
        return false;
    }

    if (const auto problem = checkPlaceholders (Lang::portuguese (t), value); problem.isNotEmpty())
    {
        announce (problem);
        return false;
    }

    languageFile.translations[Lang::entry (t).key] = { value, Lang::portuguese (t) };

    if (! writeFile())
    {
        announce (tr (Txt::EditorSaveFailed));
        return false;
    }

    // O idioma em uso: a frase ja vale na hora.
    if (languageFile.code == Lang::currentCode())
        Lang::use (&languageFile);

    // Nos filtros Traduzir e Revisar, a frase salva sai da lista; em Todas, vai para a proxima.
    if (filterMode == 2)
        move (1);
    else
    {
        phrases.erase (phrases.begin() + index);
        index = juce::jlimit (0, juce::jmax (0, (int) phrases.size() - 1), index);
    }

    return true;
}

bool TranslationEditor::writeFile()
{
    languageFile.version = ProjectInfo::versionString;
    destinationFolder.createDirectory();
    const auto dest = destinationFolder.getChildFile (languageFile.code + ".txt");

    // UTF-8 com marca: o Bloco de Notas mostra os acentos certos.
    juce::MemoryOutputStream data;
    data.writeByte ((char) 0xEF); data.writeByte ((char) 0xBB); data.writeByte ((char) 0xBF);
    data.writeText (Lang::write (languageFile), false, false, nullptr);
    return dest.replaceWithData (data.getData(), data.getDataSize());
}

void TranslationEditor::createLanguage()
{
    const auto name = newName.getText().trim();
    const auto code = newCode.getText().trim().toLowerCase().replaceCharacter ('_', '-');

    if (name.isEmpty() || code.isEmpty() || code.containsAnyOf ("\\/:*?\"<>| ") || code == "pt-br")
    {
        announce (tr (Txt::EditorNewInvalid));
        return;
    }

    languageFile = {};
    languageFile.name = name;
    languageFile.code = code;

    if (! writeFile())
    {
        announce (tr (Txt::EditorSaveFailed));
        return;
    }

    reloadLanguages();

    for (size_t i = 0; i < languages.size(); ++i)
        if (languages[i].code == code)
            languageBox.setOptions (languageBox.getItems(), (int) i);

    choose (languageBox.getSelectedIndex(), 0);
    announce (tr (Txt::EditorCreated, name));
    showPhrase (true);
    translation.grabKeyboardFocus();
}

//==============================================================================
bool TranslationEditor::TranslationField::keyPressed (const juce::KeyPress& key)
{
    // 0.75-beta5 (decisao do DJ, 06/12): Enter nao salva mais (um Enter sem querer gravava o idioma
    // inteiro na pasta do usuario, e o botao Procurar traducoes passava a dizer que havia alteracoes).
    // Salva com Ctrl+S ou o botao Salvar; o Enter so lembra como salvar.
    if (key == juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0))
    {
        if (owner.saveCurrent (getText()))
            owner.showPhrase (true);
        return true;
    }

    if (key.isKeyCode (juce::KeyPress::returnKey))
    {
        announce (tr (Txt::EditorEnterHint));
        return true;
    }

    if (key.isKeyCode (juce::KeyPress::pageDownKey) || key.isKeyCode (juce::KeyPress::pageUpKey))
    {
        owner.move (key.isKeyCode (juce::KeyPress::pageDownKey) ? 1 : -1);
        owner.showPhrase (true);
        return true;
    }

    return juce::TextEditor::keyPressed (key);
}

bool TranslationEditor::keyPressed (const juce::KeyPress& key)
{
    if (key.isKeyCode (juce::KeyPress::F9Key))
    {
        listenButton.onClick();
        return true;
    }

    // Ctrl+S de qualquer lugar do editor (0.75-beta5), como o botao Salvar.
    if (key == juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0))
    {
        saveButton.onClick();
        return true;
    }

    return false;
}

void TranslationEditor::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void TranslationEditor::resized()
{
    auto r = getLocalBounds().reduced (16);
    r.removeFromTop (22);
    auto top = r.removeFromTop (36);
    languageBox.setBounds (top.removeFromLeft (top.getWidth() / 2 - 8));
    top.removeFromLeft (16);
    filterBox.setBounds (top);
    r.removeFromTop (8);

    if (newName.isVisible())
    {
        r.removeFromTop (22);
        auto row = r.removeFromTop (34);
        newName.setBounds (row.removeFromLeft (row.getWidth() / 2 - 8));
        row.removeFromLeft (16);
        newCode.setBounds (row.removeFromLeft (row.getWidth() - 160));
        row.removeFromLeft (8);
        createButton.setBounds (row);
        r.removeFromTop (8);
    }

    progressLabel.setBounds (r.removeFromTop (28));
    r.removeFromTop (24);
    originalText.setBounds (r.removeFromTop (80));
    r.removeFromTop (28);
    contextText.setBounds (r.removeFromTop (60));
    r.removeFromTop (28);
    translation.setBounds (r.removeFromTop (40));
    r.removeFromTop (16);

    auto buttons = r.removeFromTop (40);
    const int w = buttons.getWidth() / 5;

    for (auto* b : { &saveButton, &listenButton, &previousButton, &nextButton, &closeButton })
        b->setBounds (buttons.removeFromLeft (w).reduced (4, 0));
}
}

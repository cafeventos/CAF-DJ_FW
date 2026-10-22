#include "MainComponent.h"
#include "Speech.h"

namespace cafdj
{
namespace
{
    const DeckKeys keysA { "Q", "W", "E", "A", "S", "D", "Z", "X", "1", "2" };
    const DeckKeys keysB { "P", "O", "I", "J", "K", "L", "N", "M", "9", "0" };

    constexpr double seekStep    = 5.0;   // segundos
    constexpr double tempoStep   = 0.1;   // porcento
    constexpr double volumeStep  = 5.0;   // porcento
    constexpr double xfaderStep  = 0.1;

    /** Fecha a janela de dialogo que contem este componente. */
    void closeParentDialog (juce::Component& c)
    {
        if (auto* dw = c.findParentComponentOfClass<juce::DialogWindow>())
            dw->exitModalState (0);
    }

    /** Mostra um texto longo numa janela propria, que o NVDA le linha por linha. */
    class TextViewer : public juce::Component
    {
    public:
        explicit TextViewer (const juce::String& text)
        {
            setFocusContainerType (FocusContainerType::keyboardFocusContainer);

            editor.setMultiLine (true);
            editor.setReadOnly (true);
            editor.setCaretVisible (true);
            editor.setScrollbarsShown (true);
            editor.setFont (juce::FontOptions (18.0f));
            editor.setText (text, false);
            editor.setTitle (T ("Atalhos do CAF-DJ"));
            addAndMakeVisible (editor);

            closeButton.setButtonText (T ("Fechar"));
            closeButton.onClick = [this] { closeParentDialog (*this); };
            addAndMakeVisible (closeButton);

            setSize (640, 560);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (8);
            closeButton.setBounds (r.removeFromBottom (40).withSizeKeepingCentre (160, 40));
            r.removeFromBottom (8);
            editor.setBounds (r);
        }

        void focusFirst()
        {
            editor.grabKeyboardFocus();
            editor.moveCaretToTop (false);
        }

    private:
        juce::TextEditor editor;
        juce::TextButton closeButton;
    };

    /** Configuracoes de audio. Ao fechar a janela, salva a escolha para a proxima vez. */
    class AudioSettings : public juce::Component
    {
    public:
        AudioSettings (juce::AudioDeviceManager& dm, juce::File fileToSave)
            : manager (dm), file (std::move (fileToSave)),
              selector (dm, 0, 0, 2, 4, false, false, true, false)
        {
            setFocusContainerType (FocusContainerType::keyboardFocusContainer);
            addAndMakeVisible (selector);

            closeButton.setButtonText (T ("Salvar e fechar"));
            closeButton.onClick = [this] { closeParentDialog (*this); };
            addAndMakeVisible (closeButton);

            setSize (600, 480);
        }

        ~AudioSettings() override
        {
            if (auto xml = manager.createStateXml())
            {
                file.getParentDirectory().createDirectory();
                xml->writeTo (file);
            }
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (8);
            closeButton.setBounds (r.removeFromBottom (40).withSizeKeepingCentre (200, 40));
            selector.setBounds (r);
        }

        void focusFirst()
        {
            // Entrega o foco para o primeiro controle (tipo de dispositivo de audio).
            if (auto traverser = selector.createFocusTraverser())
                if (auto* first = traverser->getDefaultComponent (&selector))
                {
                    first->grabKeyboardFocus();
                    return;
                }

            closeButton.grabKeyboardFocus();
        }

    private:
        juce::AudioDeviceManager& manager;
        juce::File file;
        juce::AudioDeviceSelectorComponent selector;
        juce::TextButton closeButton;
    };

    /** Abre uma janela, avisa pelo NVDA e coloca o foco dentro dela. */
    template <typename ContentType>
    void openDialog (ContentType* content, const juce::String& title, juce::Component* parent)
    {
        juce::Component::SafePointer<ContentType> safe (content);

        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned (content);
        options.dialogTitle = title;
        options.componentToCentreAround = parent;
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = true;
        options.resizable = true;
        options.launchAsync();

        juce::Timer::callAfterDelay (300, [safe, title]
        {
            if (safe == nullptr)
                return;

            if (auto* window = safe->getTopLevelComponent())
                window->toFront (true);

            safe->focusFirst();
            announce (title, false);
        });
    }
}

MainComponent::MainComponent()
    : deckA ("A", engineA, keysA, Palette::deckA()),
      deckB ("B", engineB, keysB, Palette::deckB()),
      mixerPanel (engineA, engineB)
{
    formatManager.registerBasicFormats();
    readAheadThread.startThread (juce::Thread::Priority::high);

    mixer.addInputSource (&engineA.output(), false);
    mixer.addInputSource (&engineB.output(), false);

    setTitle ("CAF-DJ");
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus (true);

    deckA.volumeTextProvider = [this] { return mixerPanel.volumeText (0); };
    deckB.volumeTextProvider = [this] { return mixerPanel.volumeText (1); };

    addAndMakeVisible (deckA);
    addAndMakeVisible (mixerPanel);
    addAndMakeVisible (deckB);

    helpButton.setButtonText (T ("Ajuda (F1)"));
    helpButton.onClick = [this] { showHelp(); };
    addAndMakeVisible (helpButton);

    settingsButton.setButtonText (T ("Configurações de áudio (F2)"));
    settingsButton.onClick = [this] { showAudioSettings(); };
    addAndMakeVisible (settingsButton);

    for (auto* b : { &helpButton, &settingsButton })
    {
        b->setColour (juce::TextButton::buttonColourId, Brasil::azul);
        b->setColour (juce::TextButton::textColourOffId, Brasil::branco);
    }

    // Ordem do Tab: Deck A, Mixer, Deck B, Ajuda, Configuracoes.
    deckA.setExplicitFocusOrder (1);
    mixerPanel.setExplicitFocusOrder (2);
    deckB.setExplicitFocusOrder (3);
    helpButton.setExplicitFocusOrder (4);
    settingsButton.setExplicitFocusOrder (5);

    setSize (1180, 620);

    // Abre o audio com a configuracao salva da ultima vez (se houver).
    auto saved = juce::XmlDocument::parse (settingsFile());
    setAudioChannels (0, 2, saved.get());

    startTimerHz (4);

    juce::Timer::callAfterDelay (800, [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe == nullptr)
            return;

        safe->deckA.focusFirstControl();

        juce::String welcome = T ("CAF-DJ pronto. Pressione F1 para ouvir os atalhos.");

        if (! isNvdaConnected())
            welcome << T (" Aviso: ligação direta com o NVDA não encontrada.");

        announce (welcome, false);
    });
}

MainComponent::~MainComponent()
{
    stopTimer();
    shutdownAudio();
    mixer.removeAllInputs();
    readAheadThread.stopThread (2000);
}

void MainComponent::prepareToPlay (int samplesPerBlockExpected, double sampleRate)
{
    mixer.prepareToPlay (samplesPerBlockExpected, sampleRate);
}

void MainComponent::getNextAudioBlock (const juce::AudioSourceChannelInfo& bufferToFill)
{
    mixer.getNextAudioBlock (bufferToFill);
}

void MainComponent::releaseResources()
{
    mixer.releaseResources();
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();

    if (key.getKeyCode() == juce::KeyPress::F1Key)  { showHelp();          return true; }
    if (key.getKeyCode() == juce::KeyPress::F2Key)  { showAudioSettings(); return true; }

    // Letras e numeros sem Ctrl/Alt (assim nao brigamos com os atalhos do NVDA e do Windows).
    if (mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown())
        return false;

    const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    switch (c)
    {
        // Deck A
        case 'q': deckA.togglePlay();                     return true;
        case 'w': deckA.cue();                            return true;
        case 'e': deckA.chooseFile();                     return true;
        case 'a': deckA.seek (-seekStep);                 return true;
        case 's': deckA.seek (seekStep);                  return true;
        case 'd': deckA.announceStatus();                 return true;
        case 'z': deckA.nudgeTempo (-tempoStep);          return true;
        case 'x': deckA.nudgeTempo (tempoStep);           return true;
        case '1': mixerPanel.nudgeVolume (0, -volumeStep); return true;
        case '2': mixerPanel.nudgeVolume (0, volumeStep);  return true;

        // Deck B
        case 'p': deckB.togglePlay();                     return true;
        case 'o': deckB.cue();                            return true;
        case 'i': deckB.chooseFile();                     return true;
        case 'j': deckB.seek (-seekStep);                 return true;
        case 'k': deckB.seek (seekStep);                  return true;
        case 'l': deckB.announceStatus();                 return true;
        case 'n': deckB.nudgeTempo (-tempoStep);          return true;
        case 'm': deckB.nudgeTempo (tempoStep);           return true;
        case '9': mixerPanel.nudgeVolume (1, -volumeStep); return true;
        case '0': mixerPanel.nudgeVolume (1, volumeStep);  return true;

        // Crossfader
        case 'g': mixerPanel.nudgeCrossfader (-xfaderStep); return true;
        case 'h': mixerPanel.nudgeCrossfader (xfaderStep);  return true;
        case 'c': mixerPanel.centreCrossfader();            return true;

        default:
            break;
    }

    return false;
}

void MainComponent::timerCallback()
{
    deckA.refresh();
    deckB.refresh();
}

juce::String MainComponent::helpText()
{
    return T (
        "CAF-DJ for Windows - atalhos de teclado\n"
        "\n"
        "A tela tem três partes: Deck A à esquerda, Mixer no meio e Deck B à direita.\n"
        "Use Tab para andar entre os controles. Os atalhos abaixo funcionam de qualquer lugar da janela.\n"
        "\n"
        "DECK A (mão esquerda)\n"
        "E: carregar faixa (botão Deck A)\n"
        "Q: Play A, tocar ou pausar\n"
        "W: Cue A. Parado, marca o cue. Tocando, volta ao cue e pausa.\n"
        "A: voltar 5 segundos\n"
        "S: avançar 5 segundos\n"
        "D: falar o status do deck\n"
        "Z: diminuir o tempo em 0,1%\n"
        "X: aumentar o tempo em 0,1%\n"
        "\n"
        "DECK B (mão direita)\n"
        "I: carregar faixa (botão Deck B)\n"
        "P: Play B, tocar ou pausar\n"
        "O: Cue B\n"
        "J: voltar 5 segundos\n"
        "K: avançar 5 segundos\n"
        "L: falar o status do deck\n"
        "N: diminuir o tempo em 0,1%\n"
        "M: aumentar o tempo em 0,1%\n"
        "\n"
        "MIXER\n"
        "1 e 2: diminuir e aumentar o volume A\n"
        "9 e 0: diminuir e aumentar o volume B\n"
        "G: crossfader para o lado A\n"
        "H: crossfader para o lado B\n"
        "C: centralizar o crossfader\n"
        "\n"
        "GERAL\n"
        "F1: esta ajuda\n"
        "F2: configurações de áudio (placa de som, latência)\n"
        "Esc: fecha esta janela\n"
        "\n"
        "O CAF-DJ avisa sozinho quando faltam 30 segundos para a faixa acabar.\n");
}

void MainComponent::showHelp()
{
    openDialog (new TextViewer (helpText()), T ("Ajuda do CAF-DJ"), this);
}

void MainComponent::showAudioSettings()
{
    openDialog (new AudioSettings (deviceManager, settingsFile()), T ("Configurações de áudio"), this);
}

juce::File MainComponent::settingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("CAF-DJ").getChildFile ("audio.xml");
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Brasil::branco);
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced (10);

    auto bottom = area.removeFromBottom (50);
    helpButton.setBounds (bottom.removeFromLeft (bottom.getWidth() / 2).reduced (6));
    settingsButton.setBounds (bottom.reduced (6));

    const int mixerWidth = juce::jlimit (240, 320, area.getWidth() / 4);
    const int deckWidth = (area.getWidth() - mixerWidth) / 2;

    deckA.setBounds (area.removeFromLeft (deckWidth));
    deckB.setBounds (area.removeFromRight (deckWidth));
    mixerPanel.setBounds (area);
}
}

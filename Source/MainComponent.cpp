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

    /** Mostra um texto longo numa janela propria, que o NVDA le linha por linha. */
    class TextViewer : public juce::Component
    {
    public:
        explicit TextViewer (const juce::String& text)
        {
            editor.setMultiLine (true);
            editor.setReadOnly (true);
            editor.setCaretVisible (true);
            editor.setScrollbarsShown (true);
            editor.setFont (juce::FontOptions (18.0f));
            editor.setText (text, false);
            editor.setTitle (T ("Atalhos do CAF-DJ"));
            addAndMakeVisible (editor);
            setSize (620, 520);
        }

        void resized() override         { editor.setBounds (getLocalBounds().reduced (8)); }
        void visibilityChanged() override
        {
            if (isShowing())
                juce::Timer::callAfterDelay (200, [safe = juce::Component::SafePointer<juce::TextEditor> (&editor)]
                {
                    if (safe != nullptr)
                    {
                        safe->grabKeyboardFocus();
                        safe->moveCaretToTop (false);
                    }
                });
        }

    private:
        juce::TextEditor editor;
    };

    /** Configuracoes de audio. Ao fechar a janela, salva a escolha para a proxima vez. */
    class AudioSettings : public juce::Component
    {
    public:
        AudioSettings (juce::AudioDeviceManager& dm, juce::File fileToSave)
            : manager (dm), file (std::move (fileToSave)),
              selector (dm, 0, 0, 2, 4, false, false, true, false)
        {
            addAndMakeVisible (selector);
            setSize (560, 420);
        }

        ~AudioSettings() override
        {
            if (auto xml = manager.createStateXml())
            {
                file.getParentDirectory().createDirectory();
                xml->writeTo (file);
            }
        }

        void resized() override { selector.setBounds (getLocalBounds()); }

    private:
        juce::AudioDeviceManager& manager;
        juce::File file;
        juce::AudioDeviceSelectorComponent selector;
    };

    void openDialog (juce::Component* content, const juce::String& title, juce::Component* parent)
    {
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned (content);
        options.dialogTitle = title;
        options.componentToCentreAround = parent;
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = true;
        options.resizable = true;
        options.launchAsync();
    }
}

MainComponent::MainComponent()
    : deckA (T ("Deck A"), engineA, keysA),
      deckB (T ("Deck B"), engineB, keysB)
{
    formatManager.registerBasicFormats();
    readAheadThread.startThread (juce::Thread::Priority::high);

    mixer.addInputSource (&engineA.output(), false);
    mixer.addInputSource (&engineB.output(), false);

    setTitle ("CAF-DJ");
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus (true);

    addAndMakeVisible (deckA);
    addAndMakeVisible (deckB);

    crossfaderLabel.setText ("Crossfader", juce::dontSendNotification);
    crossfaderLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (crossfaderLabel);

    crossfader.setSliderStyle (juce::Slider::LinearHorizontal);
    crossfader.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 120, 24);
    crossfader.setRange (-1.0, 1.0, 0.05);
    crossfader.setValue (0.0, juce::dontSendNotification);
    crossfader.setDoubleClickReturnValue (true, 0.0);
    crossfader.textFromValueFunction = [] (double v)
    {
        if (std::abs (v) < 0.001)
            return T ("Centro");

        return (v < 0 ? T ("Lado A ") : T ("Lado B ")) + juce::String (juce::roundToInt (std::abs (v) * 100.0)) + "%";
    };
    crossfader.setTitle ("Crossfader");
    crossfader.setHelpText (T ("Atalho: G para o lado A, H para o lado B, C centraliza"));
    crossfader.onValueChange = [this] { applyCrossfader(); };
    addAndMakeVisible (crossfader);

    helpButton.setButtonText (T ("Ajuda (F1)"));
    helpButton.onClick = [this] { showHelp(); };
    addAndMakeVisible (helpButton);

    settingsButton.setButtonText (T ("Configurações de áudio (F2)"));
    settingsButton.onClick = [this] { showAudioSettings(); };
    addAndMakeVisible (settingsButton);

    // Ordem do Tab: Deck A, crossfader, Deck B, ajuda, configuracoes.
    deckA.setExplicitFocusOrder (1);
    crossfader.setExplicitFocusOrder (2);
    deckB.setExplicitFocusOrder (3);
    helpButton.setExplicitFocusOrder (4);
    settingsButton.setExplicitFocusOrder (5);

    applyCrossfader();
    setSize (1000, 520);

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

void MainComponent::applyCrossfader()
{
    // Curva de corte rapido, comum em DJ: no centro os dois decks ficam no volume cheio.
    const double x = crossfader.getValue();
    engineA.setCrossfadeGain ((float) juce::jmin (1.0, 1.0 - x));
    engineB.setCrossfadeGain ((float) juce::jmin (1.0, 1.0 + x));
}

void MainComponent::nudgeCrossfader (double delta)
{
    crossfader.setValue (crossfader.getValue() + delta, juce::sendNotificationSync);
    announce (T ("Crossfader ") + crossfaderText());
}

juce::String MainComponent::crossfaderText()
{
    return crossfader.getTextFromValue (crossfader.getValue());
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();

    if (key == juce::KeyPress::F1Key)  { showHelp();          return true; }
    if (key == juce::KeyPress::F2Key)  { showAudioSettings(); return true; }

    // Letras e numeros sem Ctrl/Alt (assim nao brigamos com os atalhos do NVDA e do Windows).
    if (mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown())
        return false;

    const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    switch (c)
    {
        // Deck A
        case 'q': deckA.togglePlay();                return true;
        case 'w': deckA.cue();                       return true;
        case 'e': deckA.chooseFile();                return true;
        case 'a': deckA.seek (-seekStep);            return true;
        case 's': deckA.seek (seekStep);             return true;
        case 'd': deckA.announceStatus();            return true;
        case 'z': deckA.nudgeTempo (-tempoStep);     return true;
        case 'x': deckA.nudgeTempo (tempoStep);      return true;
        case '1': deckA.nudgeVolume (-volumeStep);   return true;
        case '2': deckA.nudgeVolume (volumeStep);    return true;

        // Deck B
        case 'p': deckB.togglePlay();                return true;
        case 'o': deckB.cue();                       return true;
        case 'i': deckB.chooseFile();                return true;
        case 'j': deckB.seek (-seekStep);            return true;
        case 'k': deckB.seek (seekStep);             return true;
        case 'l': deckB.announceStatus();            return true;
        case 'n': deckB.nudgeTempo (-tempoStep);     return true;
        case 'm': deckB.nudgeTempo (tempoStep);      return true;
        case '9': deckB.nudgeVolume (-volumeStep);   return true;
        case '0': deckB.nudgeVolume (volumeStep);    return true;

        // Crossfader
        case 'g': nudgeCrossfader (-xfaderStep);     return true;
        case 'h': nudgeCrossfader (xfaderStep);      return true;
        case 'c':
            crossfader.setValue (0.0, juce::sendNotificationSync);
            announce (T ("Crossfader no centro"));
            return true;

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
        "Use Tab para andar entre os controles. Os atalhos abaixo funcionam de qualquer lugar da janela.\n"
        "\n"
        "DECK A (mão esquerda)\n"
        "Q: tocar ou pausar\n"
        "W: cue. Parado, marca o cue. Tocando, volta ao cue e pausa.\n"
        "E: carregar faixa\n"
        "A: voltar 5 segundos\n"
        "S: avançar 5 segundos\n"
        "D: falar o status do deck\n"
        "Z: diminuir o tempo em 0,1%\n"
        "X: aumentar o tempo em 0,1%\n"
        "1: diminuir o volume\n"
        "2: aumentar o volume\n"
        "\n"
        "DECK B (mão direita)\n"
        "P: tocar ou pausar\n"
        "O: cue\n"
        "I: carregar faixa\n"
        "J: voltar 5 segundos\n"
        "K: avançar 5 segundos\n"
        "L: falar o status do deck\n"
        "N: diminuir o tempo em 0,1%\n"
        "M: aumentar o tempo em 0,1%\n"
        "9: diminuir o volume\n"
        "0: aumentar o volume\n"
        "\n"
        "CROSSFADER\n"
        "G: mover para o lado A\n"
        "H: mover para o lado B\n"
        "C: centralizar\n"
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
    openDialog (new TextViewer (helpText()), T ("Ajuda - CAF-DJ"), this);
}

void MainComponent::showAudioSettings()
{
    openDialog (new AudioSettings (deviceManager, settingsFile()), T ("Configurações de áudio - CAF-DJ"), this);
}

juce::File MainComponent::settingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("CAF-DJ").getChildFile ("audio.xml");
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced (8);

    auto bottom = area.removeFromBottom (44);
    helpButton.setBounds (bottom.removeFromLeft (bottom.getWidth() / 2).reduced (4));
    settingsButton.setBounds (bottom.reduced (4));

    const int deckWidth = (area.getWidth() - 220) / 2;
    deckA.setBounds (area.removeFromLeft (deckWidth));
    deckB.setBounds (area.removeFromRight (deckWidth));

    auto centre = area.reduced (12).withSizeKeepingCentre (area.getWidth() - 24, 110);
    crossfaderLabel.setBounds (centre.removeFromTop (28));
    crossfader.setBounds (centre);
}
}

#include <JuceHeader.h>
#include "MainComponent.h"
#include "Settings.h"

namespace cafdj
{
    class MainWindow : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (const juce::String& title)
            : DocumentWindow (title,
                              juce::Desktop::getInstance().getDefaultLookAndFeel()
                                  .findColour (juce::ResizableWindow::backgroundColourId),
                              DocumentWindow::allButtons)
        {
            // Barra de titulo nativa do Windows: o NVDA a reconhece normalmente.
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent(), true);
            setResizable (true, true);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
            toFront (true);
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };

    class Application : public juce::JUCEApplication
    {
    public:
        const juce::String getApplicationName() override    { return "CAF-DJ for Windows"; }
        const juce::String getApplicationVersion() override { return ProjectInfo::versionString; }
        bool moreThanOneInstanceAllowed() override          { return false; }

        void initialise (const juce::String&) override
        {
            Settings::initialise();

            // A janela so e criada DEPOIS que a inicializacao termina.
            // Durante a inicializacao, o JUCE nao responde as perguntas do NVDA sobre a janela;
            // se a janela aparecesse nesse momento, o NVDA as vezes ficava sem enxerga-la
            // e o Tab so funcionava depois de sair e voltar para a janela.
            juce::MessageManager::callAsync ([this]
            {
                mainWindow = std::make_unique<MainWindow> (getApplicationName());
            });
        }

        void shutdown() override
        {
            mainWindow = nullptr;
            Settings::shutdown();
        }

        void systemRequestedQuit() override
        {
            // Fecha antes qualquer janela aberta (Ajuda, Audio, Config, Auto-CAF).
            if (auto* mcm = juce::ModalComponentManager::getInstanceWithoutCreating())
                mcm->cancelAllModalComponents();

            quit();
        }

    private:
        std::unique_ptr<MainWindow> mainWindow;
    };
}

START_JUCE_APPLICATION (cafdj::Application)

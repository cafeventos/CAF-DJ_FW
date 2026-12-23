#include <JuceHeader.h>
#include "MainComponent.h"
#include "Abertura.h"
#include "HotCues.h"
#include "Beats.h"
#include "KeyDetect.h"
#include "Loudness.h"
#include "DeckEngine.h"
#include "Settings.h"
#include "Platform.h"
#include "Queda.h"
#include "Speech.h"
#include "Lang.h"
#include "Watchdog.h"
#include "Version.h"
#include "Library.h"
#include "Tema.h"
#include "Interface.h"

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
            Abertura::marca ("mostrar a janela");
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
        const juce::String getApplicationName() override    { return isTestBuild() ? "CAF-DJ for Windows - TESTE" : "CAF-DJ for Windows"; }
        const juce::String getApplicationVersion() override { return appVersion(); }
        // Um CAF-DJ so: quem cuida e o initialise (platform::claimSingleInstance). O jeito do JUCE
        // mandava mensagem para todas as janelas do Windows e fechava a segunda copia em silencio.
        bool moreThanOneInstanceAllowed() override          { return true; }

        void initialise (const juce::String&) override
        {
            Abertura::comeca();
            // O visual do CAF-DJ (cores, fontes e o desenho dos controles) vale para a janela
            // principal e para todas as outras.
            juce::Desktop::getInstance().setDefaultLookAndFeel (&tema);

            // Configuracoes e idioma primeiro: ate o aviso de "ja esta aberto" sai no idioma escolhido.
            Settings::initialise();
            Lang::initialise();

            // O tamanho da interface (Config, Avancado) vale desde a primeira janela.
            Interface::apply (Settings::interfaceSize());
            Abertura::marca ("configuracoes e idioma");

            if (const int other = platform::claimSingleInstance(); other != 0)
            {
                secondCopy = true;

                // A janela do outro CAF-DJ vem para a frente; o NVDA fala ela, e depois o aviso.
                juce::Thread::sleep (other == 1 ? 500 : 0);
                announce (tr (other == 1 ? Txt::AlreadyOpen : Txt::PreviousStillClosing),
                          other != 1);
                juce::Thread::sleep (300);
                setApplicationReturnValue (0);
                quit();
                return;
            }

            // 0.81-beta4 (decisao do DJ, 16/12): na primeira abertura do dia, num HD, a janela demora ate
            // 10 s e o Tab nao faz nada nesse tempo. O NVDA avisa na hora que o CAF-DJ esta abrindo; quando a
            // janela aparece, o proprio NVDA le a janela.
            // 0.82-beta3: se o programa cair, grava a foto da queda (caiu-*.dmp) e uma linha no eventos.txt.
            Queda::instalar();

            announce (tr (Txt::AbrindoCafDj), false);

            // A janela so e criada DEPOIS que a inicializacao termina.
            // Durante a inicializacao, o JUCE nao responde as perguntas do NVDA sobre a janela;
            // se a janela aparecesse nesse momento, o NVDA as vezes ficava sem enxerga-la
            // e o Tab so funcionava depois de sair e voltar para a janela.
            juce::MessageManager::callAsync ([this]
            {
                Abertura::marca ("espera para criar a janela");
                mainWindow = std::make_unique<MainWindow> (getApplicationName());

                // Vigia: se a janela parar de responder de vez, anota e grava a foto do programa.
                // Parada curta (1,2 s, alpha4): anota onde a janela estava, sem foto e sem pausar o som.
                watchdog = std::make_unique<Watchdog> (8000, std::function<void (int)>(), 1200);
                Watchdog::running.store (watchdog.get());
            });
        }

        void shutdown() override
        {
            if (secondCopy)
            {
                juce::Desktop::getInstance().setDefaultLookAndFeel (nullptr);
                Settings::shutdown();     // a segunda copia so leu as configuracoes
                return;
            }

            Watchdog::running.store (nullptr);
            watchdog = nullptr;         // fechar o programa pode demorar: nao e travamento
            mainWindow = nullptr;
            juce::Desktop::getInstance().setDefaultLookAndFeel (nullptr);
            HotCues::shutdown();
            Beats::shutdown();
            KeyDetect::shutdown();
            Loudness::shutdown();
            DeckEngine::shutdownWarmUp();
            LibraryIndex::shutdown();
            Settings::shutdown();
        }

        void systemRequestedQuit() override
        {
            // Com musica tocando, pergunta antes. O som continua ate a resposta.
            auto* mc = mainWindow != nullptr ? dynamic_cast<MainComponent*> (mainWindow->getContentComponent()) : nullptr;

            if (mc != nullptr && mc->isAnythingPlaying())
            {
                if (askingToQuit)
                    return;

                askingToQuit = true;
                mc->askToQuit ([this] (bool yes)
                {
                    askingToQuit = false;

                    if (yes)
                        quitNow();
                });
                return;
            }

            quitNow();
        }

        void quitNow()
        {
            // Fecha antes qualquer janela aberta (Ajuda, Audio, Config, Auto-CAF).
            if (auto* mcm = juce::ModalComponentManager::getInstanceWithoutCreating())
                mcm->cancelAllModalComponents();

            quit();
        }

    private:
        TemaLookAndFeel tema;
        std::unique_ptr<MainWindow> mainWindow;
        std::unique_ptr<Watchdog> watchdog;
        bool askingToQuit = false;
        bool secondCopy = false;
    };
}

START_JUCE_APPLICATION (cafdj::Application)

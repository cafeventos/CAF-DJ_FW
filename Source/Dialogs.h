#pragma once

#include "Widgets.h"

namespace cafdj
{
    /** Tela "Audio": tipo de driver, saida, taxa de amostragem e buffer.
        Cada mudanca e falada pelo NVDA. Tem botoes Testar som, Default e Salvar e fechar. */
    class AudioSettingsPanel : public juce::Component,
                               private juce::ChangeListener
    {
    public:
        AudioSettingsPanel (juce::AudioDeviceManager& manager, juce::File settingsFile);
        ~AudioSettingsPanel() override;

        void focusFirst()       { typeBox.grabKeyboardFocus(); }
        void resized() override;
        void paint (juce::Graphics&) override;

        /** Resumo falado da configuracao atual. */
        static juce::String describe (juce::AudioDeviceManager&);

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void refresh();
        void typeChosen();
        void deviceChosen();
        void rateChosen();
        void bufferChosen();
        void restoreDefaults();
        void save();
        juce::String applySetup (juce::AudioDeviceManager::AudioDeviceSetup&);

        juce::AudioDeviceManager& dm;
        juce::File file;
        bool updating = false;

        juce::Label typeLabel, deviceLabel, rateLabel, bufferLabel, infoLabel;
        juce::ComboBox typeBox, deviceBox, rateBox, bufferBox;
        CafButton testButton, defaultButton, closeButton;

        juce::Array<double> rates;
        juce::Array<int> buffers;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioSettingsPanel)
    };

    /** Ajuda: cada atalho numa linha de uma lista. Setas para cima e para baixo leem linha por linha.
        Tambem pode abrir o mesmo texto no Bloco de Notas. */
    class HelpViewer : public juce::Component,
                       private juce::ListBoxModel
    {
    public:
        explicit HelpViewer (const juce::String& text);

        void focusFirst();
        void resized() override;

    private:
        int getNumRows() override                       { return lines.size(); }
        juce::String getNameForRow (int row) override   { return lines[row]; }
        void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
        void openInNotepad();

        juce::String fullText;
        juce::StringArray lines;
        juce::ListBox list;
        CafButton notepadButton, closeButton;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HelpViewer)
    };

    /** Fecha a janela de dialogo que contem este componente. */
    void closeParentDialog (juce::Component&);
}

#pragma once

#include <JuceHeader.h>
#include "Lang.h"
#include "Widgets.h"

namespace cafdj
{
    /** Editor de traducao (Config, secao Idiomas, botao "Traduzir o CAF-DJ").

        Frase por frase: o original em portugues, o contexto (onde a frase aparece) e o campo da traducao.
        - Enter no campo da traducao: salva e vai para a proxima. Page Down: proxima sem salvar.
          Page Up: anterior. F9: ouvir a frase como vai soar (com valores de exemplo no lugar de @1, @2).
        - Antes de salvar, confere os @1, @2 (nenhum pode faltar ou sobrar) e as aspas.
        - Cada Enter grava o arquivo em %APPDATA%\CAF-DJ\lang\<codigo>.txt, e, se for o idioma em uso,
          a frase ja vale na hora.
        - Filtro: Para traduzir, Para revisar (o original mudou) ou Todas.
        - "Novo idioma": pede o nome e o codigo (es, en, pt-pt...) e comeca um arquivo novo. */
    class TranslationEditor : public juce::Component
    {
    public:
        TranslationEditor();
        ~TranslationEditor() override;

        /** Abre a janela do editor. */
        static void open (juce::Component* near);

        void focusFirst();
        void resized() override;
        void paint (juce::Graphics&) override;
        bool keyPressed (const juce::KeyPress&) override;

        //==============================================================================
        // Para os testes automaticos e para a janela.
        /** Os @1, @2... da traducao batem com os do original? Devolve o problema (vazio = tudo certo). */
        static juce::String checkPlaceholders (const juce::String& original, const juce::String& translation);
        /** A frase com valores de exemplo no lugar de @1, @2 (para ouvir). */
        static juce::String sample (const juce::String& text);

        /** Escolhe o idioma (indice da caixa) e o filtro (0 traduzir, 1 revisar, 2 todas). */
        void choose (int languageIndex, int filter);
        int phraseCount() const                 { return (int) phrases.size(); }
        juce::TextEditor& translationField()     { return translation; }      // testes (0.75-beta5)
        Txt currentPhrase() const;
        /** Salva a traducao da frase atual (e vai para a proxima). Devolve false se o texto tem problema. */
        bool saveCurrent (const juce::String& translation);
        void move (int delta);
        juce::String progressText() const;
        const Lang::File& file() const          { return languageFile; }
        /** Onde o arquivo e gravado (para os testes, pode apontar para outra pasta). */
        juce::File destinationFolder;

    private:
        class TranslationField : public juce::TextEditor
        {
        public:
            explicit TranslationField (TranslationEditor& o) : owner (o) {}
            bool keyPressed (const juce::KeyPress&) override;
        private:
            TranslationEditor& owner;
        };

        void reloadLanguages();
        void rebuildPhrases();
        void showPhrase (bool speak);
        void createLanguage();
        bool writeFile();
        juce::String phraseSummary() const;

        std::vector<Lang::Available> languages;     // sem o portugues do Brasil (que e o original)
        Lang::File languageFile;
        juce::File languageSource;
        std::vector<Txt> phrases;
        int index = 0;
        int filterMode = 0;

        juce::Label languageLabel, filterLabel, progressLabel, originalLabel, contextLabel, translationLabel,
                    newNameLabel, newCodeLabel;
        CafSelector languageBox, filterBox;
        juce::TextEditor originalText, contextText, newName, newCode;
        TranslationField translation { *this };
        CafButton previousButton, nextButton, listenButton, saveButton, createButton, closeButton;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TranslationEditor)
    };
}

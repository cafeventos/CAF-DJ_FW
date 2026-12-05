#pragma once

#include <JuceHeader.h>
#include <initializer_list>
#include <map>
#include <vector>

namespace cafdj
{
    /** Todas as frases do CAF-DJ que podem ser traduzidas, com um nome fixo cada uma.
        A lista fica em Textos.def (secao, nome, texto em portugues e contexto para o tradutor). */
    enum class Txt
    {
       #define TXT(section, key, portuguese, context) key,
       #include "Textos.def"
       #undef TXT
        count
    };

    /** Os idiomas: frases do catalogo, arquivos .txt no formato do MallMuzik e o idioma em uso. */
    namespace Lang
    {
        struct Entry
        {
            const char* section;
            const char* key;
            const char* portuguese;     // UTF-8
            const char* context;        // UTF-8, para o tradutor (vazio = sem nota)
        };

        constexpr int count = (int) Txt::count;

        /** A frase do catalogo (nome, portugues, contexto). */
        const Entry& entry (Txt);
        juce::String portuguese (Txt);
        /** Onde a frase aparece, para quem traduz: em ingles (ContextosEn.def), ou em portugues se nao houver.
            Os arquivos de idioma e o editor (com o programa fora do portugues) usam esta (0.75-beta4). */
        juce::String contextFor (Txt, bool english);
        /** O nome da frase no arquivo ("DeckEmpty"); Txt::count se nao existir. */
        Txt find (const juce::String& key);

        /** A frase no idioma em uso (portugues, se o idioma nao tiver a frase). */
        juce::String text (Txt);

        /** Troca @1, @2... pelos valores (ate @9). */
        juce::String fill (juce::String pattern, std::initializer_list<juce::String> values);

        //==============================================================================
        /** Um arquivo de idioma (lang\es.txt, por exemplo). */
        struct File
        {
            juce::String name;              // "Español"
            juce::String code;              // "es"
            juce::String version;           // versao do CAF-DJ em que o arquivo foi atualizado

            struct Translation
            {
                juce::String text;          // a traducao
                juce::String original;      // o portugues da epoca da traducao (para saber se mudou)
            };

            std::map<juce::String, Translation> translations;     // pelo nome da frase

            /** Frases do catalogo sem traducao neste arquivo. */
            int missing() const;
            /** Frases traduzidas cujo original em portugues mudou depois (para revisar). */
            int toReview() const;
            bool needsReview (Txt) const;
        };

        /** O texto de um arquivo .txt: UTF-8 (com ou sem marca) ou, se nao for, ANSI do Windows. */
        juce::String readFile (const juce::File&);

        /** Le o texto de um arquivo de idioma. As linhas que nao entende sao ignoradas. */
        File parse (const juce::String& content);

        /** O texto do arquivo, com todas as frases do catalogo, por secao, cada uma com o contexto.
            Frase sem traducao sai com o texto em portugues e a marca TRADUZIR; frase com o original
            mudado sai com a marca REVISAR. Com portugueseItself, e o proprio arquivo do portugues. */
        juce::String write (const File&, bool portugueseItself = false);

        /** O arquivo do portugues, montado do catalogo. */
        File portugueseFile();

        //==============================================================================
        /** Um idioma que o DJ pode escolher. */
        struct Available
        {
            juce::String name;          // "Español"
            juce::String code;          // "es"
            juce::File file;            // vazio = o portugues, que vem dentro do programa
        };

        /** O portugues e os arquivos .txt destas pastas (o mesmo codigo numa pasta mais adiante vale mais). */
        std::vector<Available> scan (const juce::Array<juce::File>& folders);

        /** As pastas onde o CAF-DJ procura: lang, ao lado do CAF-DJ.exe, e %APPDATA%\CAF-DJ\lang
            (a do usuario vale mais: a traducao feita por ele nao se perde ao trocar a pasta do programa). */
        juce::Array<juce::File> folders();

        /** O codigo do idioma do Windows, com a regiao ("pt-br", "pt-pt", "es-es"...). */
        juce::String windowsCode();

        /** O idioma que vale: o escolhido (setting), ou, com "auto", o do Windows se houver arquivo,
            senao o portugues. Devolve o codigo. */
        juce::String choose (const juce::String& setting, const juce::String& windows, const std::vector<Available>&);

        /** Ao abrir o programa: escolhe e carrega o idioma (Config, secao Avancado). */
        void initialise();

        /** Passa a usar este idioma (nullptr = portugues). As frases que faltam saem em portugues. */
        void use (const File*);
        /** O codigo do idioma em uso ("pt-br", "es"...). Tambem e o nome do arquivo: lang\\pt-br.txt. */
        juce::String currentCode();
    }

    /** A frase no idioma em uso. */
    inline juce::String tr (Txt t)      { return Lang::text (t); }

    /** A frase no idioma em uso, com os valores no lugar de @1, @2... */
    template <typename... Values>
    juce::String tr (Txt t, const Values&... values)
    {
        return Lang::fill (Lang::text (t), { juce::String (values)... });
    }
}

#include "TagsArquivo.h"

#include <fileref.h>
#include <tag.h>
#include <tpropertymap.h>
#include <mpegfile.h>
#include <wavfile.h>
#include <aifffile.h>

namespace cafdj::TagsArquivo
{
namespace
{
    TagLib::FileName nomeDoArquivo (const juce::File& f)
    {
       #if JUCE_WINDOWS
        return f.getFullPathName().toWideCharPointer();     // pastas com acento no Windows
       #else
        return f.getFullPathName().toRawUTF8();
       #endif
    }

    juce::String deTagLib (const TagLib::String& s)
    {
        return juce::String::fromUTF8 (s.toCString (true)).trim();
    }

    TagLib::String paraTagLib (const juce::String& s)
    {
        return TagLib::String (s.trim().toRawUTF8(), TagLib::String::UTF8);
    }

    juce::String primeiro (const TagLib::PropertyMap& p, const char* chave)
    {
        const auto it = p.find (chave);
        return it != p.end() && ! it->second.isEmpty() ? deTagLib (it->second.front()) : juce::String();
    }

    void poe (TagLib::PropertyMap& p, const char* chave, const juce::String& valor)
    {
        if (valor.trim().isEmpty())
            p.erase (chave);
        else
            p.replace (chave, TagLib::StringList (paraTagLib (valor)));
    }
}

bool formatoSuportado (const juce::File& faixa)
{
    return faixa.hasFileExtension ("mp3;m4a;mp4;aac;wav;aif;aiff;flac;ogg");
}

juce::String textoDoBpm (double bpm)
{
    if (bpm <= 0.0)
        return {};

    const double inteiro = std::round (bpm);
    return std::abs (bpm - inteiro) < 0.005 ? juce::String ((int) inteiro) : juce::String (bpm, 2);
}

bool ler (const juce::File& faixa, Campos& c)
{
    c = Campos();

    if (! formatoSuportado (faixa))
        return false;

    TagLib::FileRef ref (nomeDoArquivo (faixa), false);

    if (ref.isNull())
        return false;

    const auto p = ref.properties();
    c.titulo = primeiro (p, "TITLE");
    c.artista = primeiro (p, "ARTIST");
    c.album = primeiro (p, "ALBUM");
    c.genero = primeiro (p, "GENRE");
    c.comentario = primeiro (p, "COMMENT");
    c.tom = primeiro (p, "INITIALKEY");
    c.ano = primeiro (p, "DATE").substring (0, 4).getIntValue();
    c.bpm = primeiro (p, "BPM").replaceCharacter (',', '.').getDoubleValue();

    if (c.ano < 0)
        c.ano = 0;

    if (c.bpm < 0.0)
        c.bpm = 0.0;

    return true;
}

juce::String gravar (const juce::File& faixa, const Campos& c)
{
    if (! formatoSuportado (faixa))
        return "formato sem suporte: " + faixa.getFileExtension();

    if (! faixa.hasWriteAccess())
        return "arquivo so de leitura";

    {
        // Outro programa (ou um leitor do proprio CAF-DJ) com o arquivo aberto sem deixar escrever: a TagLib
        // abre so para leitura. O Windows (Media Foundation, que le o M4A) segura o arquivo assim; uma analise
        // que ainda esta lendo solta logo. Tenta de novo por ate 1 s antes de desistir.
        std::unique_ptr<TagLib::FileRef> aberto;

        for (int tentativa = 0; tentativa < 5; ++tentativa)
        {
            aberto = std::make_unique<TagLib::FileRef> (nomeDoArquivo (faixa), false);

            if (aberto->isNull() || ! aberto->file()->readOnly())
                break;

            aberto.reset();
            juce::Thread::sleep (250);
        }

        if (aberto == nullptr)
            return "o arquivo esta aberto em outro programa (so deu para abrir para leitura)";

        auto& ref = *aberto;

        if (ref.isNull())
            return "a TagLib nao abriu o arquivo";

        // Pelo mapa de propriedades: so estes campos mudam, o resto do mapa volta como veio.
        auto p = ref.properties();
        poe (p, "TITLE", c.titulo);
        poe (p, "ARTIST", c.artista);
        poe (p, "ALBUM", c.album);
        poe (p, "GENRE", c.genero);
        poe (p, "COMMENT", c.comentario);
        poe (p, "INITIALKEY", c.tom);
        poe (p, "DATE", c.ano > 0 ? juce::String (c.ano) : juce::String());
        // M4A so guarda inteiro, e a TagLib corta as casas ("122.8" virava 122): arredonda aqui (123),
        // como a conferencia espera (0.80-beta4, teste do DJ de 12/12).
        const bool soInteiro = faixa.hasFileExtension ("m4a;mp4;aac");
        poe (p, "BPM", soInteiro && c.bpm > 0.0 ? juce::String ((int) std::round (c.bpm)) : textoDoBpm (c.bpm));
        ref.setProperties (p);

        bool ok = false;

        if (auto* mp3 = dynamic_cast<TagLib::MPEG::File*> (ref.file()))
            ok = mp3->save (TagLib::MPEG::File::AllTags, TagLib::File::StripNone, TagLib::ID3v2::v3,
                            TagLib::File::DoNotDuplicate);
        else if (auto* wav = dynamic_cast<TagLib::RIFF::WAV::File*> (ref.file()))
            ok = wav->save (TagLib::RIFF::WAV::File::AllTags, TagLib::File::StripNone, TagLib::ID3v2::v3);
        else if (auto* aiff = dynamic_cast<TagLib::RIFF::AIFF::File*> (ref.file()))
            ok = aiff->save (TagLib::ID3v2::v3);
        else
            ok = ref.save();

        if (! ok)
            return juce::String ("a TagLib nao conseguiu gravar") + (ref.file()->isValid() ? "" : " (arquivo com defeito)");
    }

    // Confere lendo de novo. O M4A so guarda BPM inteiro (o "tmpo" do iTunes).
    Campos lidos;

    if (! ler (faixa, lidos))
        return "depois de gravar, o arquivo nao abre mais";

    auto esperado = c;
    esperado.titulo = esperado.titulo.trim();
    esperado.artista = esperado.artista.trim();
    esperado.album = esperado.album.trim();
    esperado.genero = esperado.genero.trim();
    esperado.comentario = esperado.comentario.trim();
    esperado.tom = esperado.tom.trim();

    const bool soInteiro = faixa.hasFileExtension ("m4a;mp4;aac");
    const bool bpmCerto = std::abs (lidos.bpm - (soInteiro ? std::round (esperado.bpm) : esperado.bpm)) < 0.01;
    lidos.bpm = esperado.bpm;

    if (! bpmCerto || ! (lidos == esperado))
        return "gravou, mas a leitura de volta nao bate";

    return {};
}
}

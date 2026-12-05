#include "Traducoes.h"
#include "Lang.h"
#include "Settings.h"

namespace cafdj::Traducoes
{
namespace
{
    juce::String normaliza (const juce::String& s)
    {
        auto t = s;

        if (t.startsWithChar ((juce::juce_wchar) 0xFEFF))
            t = t.substring (1);

        return t.replace ("\r\n", "\n");
    }

    juce::String conteudo (const juce::File& f)
    {
        return f.existsAsFile() ? Lang::readFile (f) : juce::String();
    }

    juce::File registro (const juce::File& pastaDoUsuario)
    {
        return pastaDoUsuario.getChildFile ("baixados.txt");     // codigo|md5 do que veio do site
    }

    juce::String baixadoAntes (const juce::File& pastaDoUsuario, const juce::String& codigo)
    {
        for (auto& l : juce::StringArray::fromLines (registro (pastaDoUsuario).loadFileAsString()))
            if (l.upToFirstOccurrenceOf ("|", false, false) == codigo)
                return l.fromFirstOccurrenceOf ("|", false, false).trim();

        return {};
    }

    void anotaBaixado (const juce::File& pastaDoUsuario, const juce::String& codigo, const juce::String& hash)
    {
        juce::StringArray linhas;

        for (auto& l : juce::StringArray::fromLines (registro (pastaDoUsuario).loadFileAsString()))
            if (l.isNotEmpty() && l.upToFirstOccurrenceOf ("|", false, false) != codigo)
                linhas.add (l);

        linhas.add (codigo + "|" + hash);
        registro (pastaDoUsuario).replaceWithText (linhas.joinIntoString ("\n") + "\n");
    }

    bool codigoValido (const juce::String& c)
    {
        return c.isNotEmpty() && c.length() <= 12 && c.containsOnly ("abcdefghijklmnopqrstuvwxyz-") && c != "pt-br";
    }
}

std::vector<Publicada> leLista (const juce::String& texto)
{
    std::vector<Publicada> lista;

    for (auto l : juce::StringArray::fromLines (texto))
    {
        l = l.trim();

        if (l.isEmpty() || l.startsWithChar (';'))
            continue;

        auto partes = juce::StringArray::fromTokens (l, "|", {});

        if (partes.size() >= 3 && codigoValido (partes[0].trim().toLowerCase()))
            lista.push_back ({ partes[0].trim().toLowerCase(), partes[1].trim(), partes[2].trim().toLowerCase() });
    }

    return lista;
}

juce::String md5 (const juce::String& texto)
{
    // Impressao digital FNV-1a de 64 bits dos bytes UTF-8 (o gerador do site calcula igual, em Python).
    // So confere se o arquivo chegou inteiro e se mudou; nao e para seguranca.
    const auto utf8 = normaliza (texto).toStdString();
    juce::uint64 h = 0xcbf29ce484222325ULL;

    for (unsigned char c : utf8)
    {
        h ^= c;
        h *= 0x100000001b3ULL;
    }

    return juce::String::toHexString ((juce::int64) h).paddedLeft ('0', 16);
}

Resultado atualiza (const std::function<juce::String (const juce::String&)>& baixa,
                    const juce::File& pastaDoPrograma, const juce::File& pastaDoUsuario)
{
    Resultado r;
    const auto lista = leLista (baixa ("lista.txt"));

    if (lista.empty())
    {
        r.semSite = true;
        return r;
    }

    for (auto& p : lista)
    {
        const auto arquivo = p.codigo + ".txt";
        const auto doUsuario = pastaDoUsuario.getChildFile (arquivo);
        const auto doPrograma = pastaDoPrograma.getChildFile (arquivo);
        const auto local = doUsuario.existsAsFile() ? conteudo (doUsuario) : conteudo (doPrograma);

        if (local.isNotEmpty() && md5 (local) == p.md5)
            continue;       // em dia

        // O tradutor mexeu (editor de traducao): o arquivo dele nao e o do programa nem o ultimo baixado.
        if (doUsuario.existsAsFile())
        {
            const auto meu = md5 (conteudo (doUsuario));

            if (meu != md5 (conteudo (doPrograma)) && meu != baixadoAntes (pastaDoUsuario, p.codigo))
            {
                r.comEdicoes.add (p.nome);
                continue;
            }
        }

        const auto novo = baixa (arquivo);
        const auto lido = Lang::parse (novo);

        // So vale o arquivo que chegou inteiro (o md5 bate) e e mesmo deste idioma.
        if (novo.isEmpty() || md5 (novo) != p.md5 || lido.code != p.codigo || lido.translations.empty())
        {
            r.falharam.add (p.nome);
            continue;
        }

        pastaDoUsuario.createDirectory();

        if (! doUsuario.replaceWithText (novo, false, false, nullptr))
        {
            r.falharam.add (p.nome);
            continue;
        }

        anotaBaixado (pastaDoUsuario, p.codigo, p.md5);
        r.baixados.add (p.nome);
    }

    return r;
}

void procura (std::function<void (const Resultado&)> pronto)
{
    juce::Thread::launch ([pronto]
    {
        auto baixa = [] (const juce::String& arquivo) -> juce::String
        {
            const juce::URL url (juce::String (endereco) + arquivo);
            auto in = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                 .withConnectionTimeoutMs (8000)
                                                 .withNumRedirectsToFollow (3));

            if (in == nullptr)
                return {};

            juce::MemoryBlock dados;
            in->readIntoMemoryBlock (dados, 2 * 1024 * 1024);     // nenhum arquivo de idioma passa de 2 MB
            return juce::String::fromUTF8 (static_cast<const char*> (dados.getData()), (int) dados.getSize());
        };

        const auto folders = Lang::folders();
        const auto r = atualiza (baixa, folders[0], folders[1]);
        juce::MessageManager::callAsync ([pronto, r] { pronto (r); });
    });
}

juce::String fala (const Resultado& r)
{
    if (r.semSite)
        return tr (Txt::TraducoesSemSite);

    juce::StringArray partes;

    if (! r.baixados.isEmpty())
        partes.add (tr (Txt::TraducoesBaixadas, r.baixados.joinIntoString (", ")));

    if (! r.comEdicoes.isEmpty())
        partes.add (tr (Txt::TraducoesComEdicoes, r.comEdicoes.joinIntoString (", ")));

    if (! r.falharam.isEmpty())
        partes.add (tr (Txt::TraducoesFalharam, r.falharam.joinIntoString (", ")));

    return partes.isEmpty() ? tr (Txt::TraducoesEmDia) : partes.joinIntoString (" ");
}
}

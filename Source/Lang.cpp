#include "Lang.h"
#include "Settings.h"

namespace cafdj::Lang
{
namespace
{
    const Entry entries[] =
    {
       #define TXT(section, key, portuguese, context) { #section, #key, portuguese, context },
       #include "Textos.def"
       #undef TXT
    };

    static_assert (sizeof (entries) / sizeof (entries[0]) == (size_t) count, "catalogo incompleto");

    /** As frases do idioma em uso (vazio = portugues). Trocado so pela janela; lido de qualquer thread. */
    std::shared_ptr<const std::vector<juce::String>> current;
    juce::String currentLanguageCode = "pt-br";
    juce::SpinLock currentLock;

    std::shared_ptr<const std::vector<juce::String>> snapshot()
    {
        const juce::SpinLock::ScopedLockType sl (currentLock);
        return current;
    }

    /** ^ no arquivo = quebra de linha. */
    juce::String fromFile (const juce::String& s)   { return s.replace ("^", "\n"); }
    juce::String toFile (const juce::String& s)     { return s.replace ("\r", "").replace ("\n", "^"); }

    /** O texto entre a primeira e a ultima aspa da linha (aceita aspas no meio). */
    bool quoted (const juce::String& line, juce::String& out)
    {
        const int first = line.indexOfChar ('"');
        const int last = line.lastIndexOfChar ('"');

        if (first < 0 || last <= first)
            return false;

        out = line.substring (first + 1, last);
        return true;
    }

    juce::String headerValue (const juce::String& line, const char* label)
    {
        const auto l = line.trimStart().trimCharactersAtStart (";").trim();

        if (l.startsWithIgnoreCase (juce::String::fromUTF8 (label) + ":"))
            return l.fromFirstOccurrenceOf (":", false, false).trim();

        return {};
    }
}

const Entry& entry (Txt t)
{
    return entries[juce::jlimit (0, count - 1, (int) t)];
}

juce::String portuguese (Txt t)
{
    return fromFile (juce::String::fromUTF8 (entry (t).portuguese));     // ^ = quebra de linha, como no arquivo
}

Txt find (const juce::String& key)
{
    static const std::map<juce::String, Txt> byKey = []
    {
        std::map<juce::String, Txt> m;

        for (int i = 0; i < count; ++i)
            m[entries[i].key] = (Txt) i;

        return m;
    }();

    const auto it = byKey.find (key);
    return it != byKey.end() ? it->second : Txt::count;
}

juce::String text (Txt t)
{
    if (const auto s = snapshot())
    {
        const auto& translated = (*s)[(size_t) juce::jlimit (0, count - 1, (int) t)];

        if (translated.isNotEmpty())
            return translated;
    }

    return portuguese (t);
}

juce::String fill (juce::String pattern, std::initializer_list<juce::String> values)
{
    // Uma passada so: um valor que tenha "@2" no texto (o nome de uma faixa, por exemplo) fica como esta.
    juce::String out;
    auto p = pattern.getCharPointer();

    while (! p.isEmpty())
    {
        const auto c = p.getAndAdvance();

        if (c == '@' && *p >= '1' && *p <= '9')
        {
            const size_t index = (size_t) (*p - '1');

            if (index < values.size())
            {
                out << *(values.begin() + index);
                ++p;
                continue;
            }
        }

        out << juce::String::charToString (c);
    }

    return out;
}

//==============================================================================
int File::missing() const
{
    int n = 0;

    for (int i = 0; i < count; ++i)
        if (translations.find (entries[i].key) == translations.end())
            ++n;

    return n;
}

bool File::needsReview (Txt t) const
{
    const auto it = translations.find (entry (t).key);
    return it != translations.end() && it->second.original.isNotEmpty() && it->second.original.trim() != portuguese (t).trim();   // espaco no comeco ou no fim nao conta
}

int File::toReview() const
{
    int n = 0;

    for (int i = 0; i < count; ++i)
        if (needsReview ((Txt) i))
            ++n;

    return n;
}

juce::String readFile (const juce::File& file)
{
    juce::MemoryBlock data;

    if (! file.loadFileAsData (data))
        return {};

    auto* bytes = static_cast<const char*> (data.getData());
    auto size = data.getSize();

    // Marca de UTF-8 (o Bloco de Notas poe): pula.
    if (size >= 3 && (juce::uint8) bytes[0] == 0xEF && (juce::uint8) bytes[1] == 0xBB && (juce::uint8) bytes[2] == 0xBF)
    {
        bytes += 3;
        size -= 3;
    }

    if (juce::CharPointer_UTF8::isValidString (bytes, (int) size))
        return juce::String::fromUTF8 (bytes, (int) size);

    // Salvo como ANSI: cada byte e uma letra (Windows-1252, quase igual ao Latin-1 nos acentos).
    juce::String text;
    text.preallocateBytes (size * 2);

    for (size_t i = 0; i < size; ++i)
        text += juce::String::charToString ((juce::juce_wchar) (juce::uint8) bytes[i]);

    return text;
}

File parse (const juce::String& content)
{
    File f;
    juce::String pendingOriginal, pendingReview;
    bool pendingTodo = false;

    for (auto line : juce::StringArray::fromLines (content))
    {
        line = line.trim();

        if (line.startsWithChar (';'))
        {
            // "; REVISAR. Antes: ..." continua marcado ate o tradutor apagar a linha.
            if (line.substring (1).trim().startsWithIgnoreCase ("REVISAR"))
                pendingReview = fromFile (line.fromFirstOccurrenceOf (":", false, false).trim());
            else if (auto v = headerValue (line, "Idioma"); v.isNotEmpty())          f.name = v;
            else if (auto c = headerValue (line, "Código"); c.isNotEmpty())     f.code = c.toLowerCase();
            else if (auto r = headerValue (line, "Versão"); r.isNotEmpty())     f.version = r;
            else if (auto o = headerValue (line, "original"); o.isNotEmpty())   pendingOriginal = fromFile (o);
            else if (line.substring (1).trim().equalsIgnoreCase ("TRADUZIR"))  pendingTodo = true;

            continue;
        }

        if (line.startsWithChar ('[') || ! line.containsChar ('='))
            continue;

        const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim();
        juce::String value;

        if (key.isNotEmpty() && quoted (line.fromFirstOccurrenceOf ("=", false, false), value) && ! pendingTodo)
            f.translations[key] = { fromFile (value), pendingReview.isNotEmpty() ? pendingReview : pendingOriginal };

        pendingOriginal.clear();
        pendingReview.clear();
        pendingTodo = false;
    }

    return f;
}

juce::String write (const File& f, bool portugueseItself)
{
    juce::String out;
    out << "; CAF-DJ for Windows - " << juce::String::fromUTF8 ("arquivo de idioma") << "\n"
        << "; Idioma: " << f.name << "\n"
        << juce::String::fromUTF8 ("; Código: ") << f.code << "\n"
        << juce::String::fromUTF8 ("; Versão: ") << f.version << "\n"
        << ";\n"
        << juce::String::fromUTF8 ("; Notas para quem traduz:\n"
                                   "; - Traduza só o texto entre aspas. O nome antes do = não muda.\n"
                                   "; - @1, @2, @3 são valores que o CAF-DJ coloca na hora (o deck, um número, o nome da\n"
                                   ";   faixa...). Deixe todos na frase, na ordem que soar melhor no seu idioma.\n"
                                   "; - ^ é uma quebra de linha.\n"
                                   "; - A linha de comentário acima de cada frase diz onde ela aparece.\n"
                                   "; - TRADUZIR: frase nova, ainda em português. REVISAR: o original mudou depois da\n"
                                   ";   tradução. Traduza ou confira e apague a marca.\n"
                                   "; - As frases são curtas de propósito: muitas são faladas pelo leitor de tela no\n"
                                   ";   meio do baile.\n");

    juce::String section;

    for (int i = 0; i < count; ++i)
    {
        const auto& e = entries[i];
        const auto pt = portuguese ((Txt) i);

        if (section != e.section)
        {
            section = e.section;
            out << "\n[" << section << "]\n";
        }

        if (e.context != nullptr && e.context[0] != 0)
            out << "; " << juce::String::fromUTF8 (e.context) << "\n";

        if (portugueseItself)
        {
            out << e.key << " = \"" << toFile (pt) << "\"\n";
            continue;
        }

        const auto it = f.translations.find (e.key);

        if (it == f.translations.end())
        {
            out << "; TRADUZIR\n"
                << "; original: " << toFile (pt) << "\n"
                << e.key << " = \"" << toFile (pt) << "\"\n";
            continue;
        }

        if (it->second.original.isNotEmpty() && it->second.original.trim() != pt.trim())
            out << "; REVISAR. Antes: " << toFile (it->second.original) << "\n";

        out << "; original: " << toFile (pt) << "\n"
            << e.key << " = \"" << toFile (it->second.text) << "\"\n";
    }

    return out.replace ("\n", "\r\n");
}

File portugueseFile()
{
    File f;
    f.name = juce::String::fromUTF8 ("Português (Brasil)");
    f.code = "pt-br";
    f.version = ProjectInfo::versionString;

    for (int i = 0; i < count; ++i)
        f.translations[entries[i].key] = { portuguese ((Txt) i), portuguese ((Txt) i) };

    return f;
}

std::vector<Available> scan (const juce::Array<juce::File>& dirs)
{
    std::vector<Available> list { { juce::String::fromUTF8 ("Português (Brasil)"), "pt-br", {} } };

    for (auto& dir : dirs)
    {
        for (auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.txt"))
        {
            // So o cabecalho importa aqui (o arquivo inteiro e lido quando o idioma for usado).
            const auto parsed = parse (readFile (f).substring (0, 2000));

            if (parsed.code.isEmpty() || parsed.code == "pt-br")
                continue;       // o portugues do Brasil vem dentro do programa; o pt-br.txt e so referencia

            const auto name = parsed.name.isNotEmpty() ? parsed.name : f.getFileNameWithoutExtension();
            auto same = std::find_if (list.begin(), list.end(), [&] (const Available& a) { return a.code == parsed.code; });

            if (same != list.end())
                *same = { name, parsed.code, f };
            else
                list.push_back ({ name, parsed.code, f });
        }
    }

    return list;
}

juce::Array<juce::File> folders()
{
    return { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory().getChildFile ("lang"),
             Settings::dataFolder().getChildFile ("lang") };
}

juce::String windowsCode()
{
    // "pt-BR", "pt-PT", "es-ES": com a regiao, em minusculas ("pt-br").
    return juce::SystemStats::getDisplayLanguage().replaceCharacter ('_', '-').trim().toLowerCase();
}

juce::String choose (const juce::String& setting, const juce::String& windows, const std::vector<Available>& list)
{
    auto has = [&list] (const juce::String& code)
    {
        return std::any_of (list.begin(), list.end(), [&] (const Available& a) { return a.code == code; });
    };

    if (setting.isNotEmpty() && setting != "auto" && has (setting))
        return setting;

    // O do Windows: primeiro o idioma com a regiao (pt-pt), depois o mesmo idioma de outra regiao
    // (um Windows es-MX usa o es-es ou o es), e por ultimo o portugues do Brasil.
    if (has (windows))
        return windows;

    const auto language = windows.upToFirstOccurrenceOf ("-", false, false);

    for (auto& a : list)
        if (language.isNotEmpty() && a.code.upToFirstOccurrenceOf ("-", false, false) == language)
            return a.code;

    return "pt-br";
}

void initialise()
{
    const auto list = scan (folders());
    const auto code = choose (Settings::language(), windowsCode(), list);

    for (auto& a : list)
    {
        if (a.code != code || a.file == juce::File())
            continue;

        const auto f = parse (readFile (a.file));
        use (&f);
        return;
    }

    use (nullptr);
}

void use (const File* f)
{
    std::shared_ptr<const std::vector<juce::String>> next;
    juce::String code = "pt-br";

    if (f != nullptr && f->code != "pt-br")
    {
        auto v = std::make_shared<std::vector<juce::String>> ((size_t) count);

        for (int i = 0; i < count; ++i)
            if (auto it = f->translations.find (entries[i].key); it != f->translations.end())
                (*v)[(size_t) i] = it->second.text;

        next = std::move (v);
        code = f->code;
    }

    const juce::SpinLock::ScopedLockType sl (currentLock);
    current = std::move (next);
    currentLanguageCode = code;
}

juce::String currentCode()
{
    const juce::SpinLock::ScopedLockType sl (currentLock);
    return currentLanguageCode;
}
}

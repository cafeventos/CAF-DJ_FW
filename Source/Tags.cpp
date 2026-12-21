#include "Tags.h"
#include "Settings.h"
#include "Speech.h"
#include "Lang.h"

namespace cafdj::Tags
{
namespace
{
    int be32 (const juce::uint8* p)       { return (p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
    int be24 (const juce::uint8* p)       { return (p[0] << 16) | (p[1] << 8) | p[2]; }
    int synchsafe (const juce::uint8* p)  { return ((p[0] & 0x7f) << 21) | ((p[1] & 0x7f) << 14) | ((p[2] & 0x7f) << 7) | (p[3] & 0x7f); }

    /** Texto de um quadro ID3 (o primeiro byte diz a codificacao). */
    juce::String id3Text (const juce::uint8* d, int size)
    {
        if (size <= 1)
            return {};

        const int enc = d[0];
        ++d; --size;

        if (enc == 1 || enc == 2)
        {
            // UTF-16 (com marca de ordem, ou big-endian)
            bool bigEndian = enc == 2;

            if (size >= 2 && enc == 1)
            {
                bigEndian = d[0] == 0xFE && d[1] == 0xFF;
                d += 2; size -= 2;
            }

            juce::String s;

            for (int i = 0; i + 1 < size; i += 2)
            {
                const auto c = (juce::juce_wchar) (bigEndian ? (d[i] << 8 | d[i + 1]) : (d[i + 1] << 8 | d[i]));

                if (c == 0)
                    break;

                s += juce::String::charToString (c);
            }

            return s.trim();
        }

        int len = 0;

        while (len < size && d[len] != 0)
            ++len;

        if (enc == 3)
            return juce::String::fromUTF8 ((const char*) d, len).trim();

        juce::String s;     // ISO-8859-1

        for (int i = 0; i < len; ++i)
            s += juce::String::charToString ((juce::juce_wchar) d[i]);

        return s.trim();
    }

    /** Le uma tag ID3v2 que comeca em 'start' (no inicio do MP3, ou dentro de um chunk WAV/AIFF). */
    void readId3 (juce::InputStream& in, juce::int64 start, TrackTags& out)
    {
        in.setPosition (start);
        juce::uint8 h[10];

        if (in.read (h, 10) != 10 || h[0] != 'I' || h[1] != 'D' || h[2] != '3')
            return;

        const int version = h[3];
        const int tagSize = synchsafe (h + 6);

        if (tagSize <= 0 || tagSize > 16 * 1024 * 1024)
            return;

        juce::HeapBlock<juce::uint8> data ((size_t) tagSize);

        if (in.read (data, tagSize) != tagSize)
            return;

        int pos = 0;

        // Cabecalho estendido (raro): pula.
        if ((h[5] & 0x40) != 0 && tagSize >= 4)
            pos += version == 4 ? synchsafe (data) : be32 (data) + 4;

        const bool v22 = version == 2;
        const int headerLen = v22 ? 6 : 10;

        while (pos + headerLen <= tagSize)
        {
            const auto* f = data + pos;

            if (f[0] == 0)
                break;      // acabaram os quadros (resto e enchimento)

            const juce::String id (reinterpret_cast<const char*> (f), v22 ? 3 : 4);
            const int size = v22 ? be24 (f + 3) : (version == 4 ? synchsafe (f + 4) : be32 (f + 4));

            if (size <= 0 || pos + headerLen + size > tagSize)
                break;

            const auto* body = f + headerLen;

            if (id == "TBPM" || id == "TBP")
                out.bpm = id3Text (body, size).replaceCharacter (',', '.').getDoubleValue();
            else if (id == "TKEY" || id == "TKE")
                out.key = id3Text (body, size);
            else if ((id == "TDRC" || id == "TYER" || id == "TYE" || id == "TDOR") && out.year.isEmpty())
                out.year = yearOf (id3Text (body, size));

            pos += headerLen + size;
        }
    }

    /** FLAC: comentarios Vorbis (BPM=..., INITIALKEY=...). */
    void readFlac (juce::InputStream& in, TrackTags& out)
    {
        in.setPosition (4);
        bool last = false;

        while (! last && ! in.isExhausted())
        {
            juce::uint8 h[4];

            if (in.read (h, 4) != 4)
                return;

            last = (h[0] & 0x80) != 0;
            const int type = h[0] & 0x7f;
            const int size = be24 (h + 1);
            const auto next = in.getPosition() + size;

            if (type == 4 && size < 16 * 1024 * 1024)
            {
                juce::MemoryBlock block;
                in.readIntoMemoryBlock (block, size);
                const auto* d = static_cast<const juce::uint8*> (block.getData());
                auto le32 = [d] (int p) { return d[p] | (d[p + 1] << 8) | (d[p + 2] << 16) | (d[p + 3] << 24); };

                int p = 0;
                const int vendor = le32 (p);
                p += 4 + vendor;
                const int count = p + 4 <= size ? le32 (p) : 0;
                p += 4;

                for (int i = 0; i < count && p + 4 <= size; ++i)
                {
                    const int len = le32 (p);
                    p += 4;

                    if (len < 0 || p + len > size)
                        break;

                    const auto entry = juce::String::fromUTF8 ((const char*) d + p, len);
                    const auto name = entry.upToFirstOccurrenceOf ("=", false, false).toUpperCase();
                    const auto value = entry.fromFirstOccurrenceOf ("=", false, false).trim();

                    if ((name == "BPM" || name == "TBPM" || name == "TEMPO") && out.bpm <= 0.0)
                        out.bpm = value.replaceCharacter (',', '.').getDoubleValue();
                    else if (name == "INITIALKEY" || name == "KEY" || name == "INITIAL KEY")
                        out.key = value;
                    else if ((name == "DATE" || name == "YEAR" || name == "ORIGINALDATE") && out.year.isEmpty())
                        out.year = yearOf (value);

                    p += len;
                }
            }

            in.setPosition (next);
        }
    }

    /** WAV e AIFF: procura o chunk "id3 " / "ID3 ". */
    void readChunks (juce::InputStream& in, bool aiff, TrackTags& out)
    {
        in.setPosition (12);

        while (! in.isExhausted())
        {
            char id[4];
            juce::uint8 sz[4];

            if (in.read (id, 4) != 4 || in.read (sz, 4) != 4)
                return;

            const auto size = (juce::int64) (aiff ? (juce::uint32) be32 (sz)
                                                  : (juce::uint32) (sz[0] | (sz[1] << 8) | (sz[2] << 16) | (sz[3] << 24)));
            const auto dataStart = in.getPosition();
            const juce::String name (id, 4);

            if (name.equalsIgnoreCase ("id3 "))
            {
                readId3 (in, dataStart, out);
                return;
            }

            in.setPosition (dataStart + size + (size & 1));
        }
    }

    // --- Tons ---
    // Nomes usuais de cada tom (Re bemol maior, mas Do sustenido menor; Sol sustenido menor...).
    const Txt majorNames[12] = { Txt::NoteC, Txt::NoteDFlat, Txt::NoteD, Txt::NoteEFlat, Txt::NoteE, Txt::NoteF,
                                 Txt::NoteFSharp, Txt::NoteG, Txt::NoteAFlat, Txt::NoteA, Txt::NoteBFlat, Txt::NoteB };
    const Txt minorNames[12] = { Txt::NoteC, Txt::NoteCSharp, Txt::NoteD, Txt::NoteEFlat, Txt::NoteE, Txt::NoteF,
                                 Txt::NoteFSharp, Txt::NoteG, Txt::NoteGSharp, Txt::NoteA, Txt::NoteBFlat, Txt::NoteB };
    // Roda Camelot: numero de cada tom (indice = nota, 0 = Do).
    const int camelotMajor[12] = { 8, 3, 10, 5, 12, 7, 2, 9, 4, 11, 6, 1 };
    const int camelotMinor[12] = { 5, 12, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10 };

    /** Entende "Am", "A min", "F#m", "Bbmaj", "Abm", "8A", "12B", "4m" (Open Key)... */
    bool parseKey (juce::String k, int& note, bool& minor)
    {
        k = k.trim().replace (juce::String::fromUTF8 ("♯"), "#").replace (juce::String::fromUTF8 ("♭"), "b");

        if (k.isEmpty())
            return false;

        // Camelot (8A, 12B) ou Open Key (8m, 3d)
        const int number = k.getIntValue();

        if (number >= 1 && number <= 12 && juce::CharacterFunctions::isDigit (k[0]))
        {
            const auto letter = juce::CharacterFunctions::toUpperCase (k.getLastCharacter());
            const bool openKey = letter == 'M' || letter == 'D';
            minor = letter == 'A' || letter == 'M';

            if (! minor && letter != 'B' && letter != 'D')
                return false;

            // Open Key: 1d = Do maior, 1m = La menor; Camelot: 8B = Do maior, 8A = La menor.
            const int camelot = openKey ? ((number + 6) % 12) + 1 : number;
            const int* table = minor ? camelotMinor : camelotMajor;

            for (int i = 0; i < 12; ++i)
                if (table[i] == camelot)
                {
                    note = i;
                    return true;
                }

            return false;
        }

        const int base[7] = { 9, 11, 0, 2, 4, 5, 7 };   // A B C D E F G
        const auto first = juce::CharacterFunctions::toUpperCase (k[0]);

        if (first < 'A' || first > 'G')
            return false;

        note = base[first - 'A'];
        auto rest = k.substring (1).trim();

        if (rest.startsWith ("#"))       { note = (note + 1) % 12;  rest = rest.substring (1); }
        else if (rest.startsWith ("b"))  { note = (note + 11) % 12; rest = rest.substring (1); }

        rest = rest.trim().toLowerCase();
        minor = rest.startsWith ("m") && ! rest.startsWith ("maj");
        return true;
    }
}

TrackTags read (const juce::File& track)
{
    TrackTags out;
    juce::FileInputStream in (track);

    if (! in.openedOk())
        return out;

    char magic[4] = {};
    in.read (magic, 4);
    const juce::String m (magic, 4);

    if (m.startsWith ("ID3"))
        readId3 (in, 0, out);
    else if (m == "fLaC")
        readFlac (in, out);
    else if (m == "RIFF")
        readChunks (in, false, out);
    else if (m == "FORM")
        readChunks (in, true, out);

    if (out.bpm < 30.0 || out.bpm > 300.0)
        out.bpm = 0.0;

    return out;
}

juce::String yearOf (const juce::String& tagValue)
{
    // O primeiro grupo de 4 algarismos: "1993", "1993-05-01T10:00", "05/1993".
    const auto t = tagValue.trim();

    for (int i = 0; i + 4 <= t.length(); ++i)
    {
        const auto ano = t.substring (i, i + 4);

        if (ano.containsOnly ("0123456789") && (i + 4 == t.length() || ! juce::CharacterFunctions::isDigit (t[i + 4]))
            && (i == 0 || ! juce::CharacterFunctions::isDigit (t[i - 1])))
        {
            const int y = ano.getIntValue();
            return y >= 1900 && y <= 2100 ? ano : juce::String();
        }
    }

    return {};
}

bool keyNote (const juce::String& key, int& note, bool& minor)
{
    return parseKey (key, note, minor);
}

juce::String keyForSpeech (const juce::String& key, int shift)
{
    return keyForSpeech (key, shift, Settings::keyFormat());
}

juce::String keyForSpeech (const juce::String& key, int shift, int format)
{
    int note = 0;
    bool minor = false;

    if (! parseKey (key, note, minor))
        return {};

    note = ((note + shift) % 12 + 12) % 12;

    const int camelot = (minor ? camelotMinor : camelotMajor)[note];
    const auto roda = juce::String (camelot) + (minor ? "A" : "B");
    const Txt nome = (minor ? minorNames : majorNames)[note];

    // Cifra falada (decisao do DJ, 06/12): "A menor", "F sustenido menor", "B bemol maior" - o NVDA le mal
    // "Am" e "F#m". A letra segue o mesmo nome da nota (Re bemol maior = D bemol maior).
    auto cifra = [nome]
    {
        struct Letra { Txt nota; const char* letra; int acidente; };
        static const Letra letras[] = {
            { Txt::NoteC, "C", 0 }, { Txt::NoteCSharp, "C", 1 }, { Txt::NoteDFlat, "D", -1 }, { Txt::NoteD, "D", 0 },
            { Txt::NoteEFlat, "E", -1 }, { Txt::NoteE, "E", 0 }, { Txt::NoteF, "F", 0 }, { Txt::NoteFSharp, "F", 1 },
            { Txt::NoteG, "G", 0 }, { Txt::NoteGSharp, "G", 1 }, { Txt::NoteAFlat, "A", -1 }, { Txt::NoteA, "A", 0 },
            { Txt::NoteBFlat, "B", -1 }, { Txt::NoteB, "B", 0 } };

        for (auto& l : letras)
            if (l.nota == nome)
                return l.acidente > 0 ? tr (Txt::CifraSustenido, l.letra)
                     : l.acidente < 0 ? tr (Txt::CifraBemol, l.letra) : juce::String (l.letra);

        return juce::String();
    };

    switch (format)
    {
        case 1:  return roda;
        case 2:  return tr (minor ? Txt::TomMenor : Txt::TomMaior, tr (nome));
        case 3:  return tr (minor ? Txt::TomMenor : Txt::TomMaior, cifra());
        default: return tr (minor ? Txt::KeyMinor : Txt::KeyMajor, tr (nome), roda);     // 4 e 0: ambas
    }
}
}

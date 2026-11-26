#include "Lang.h"
#include "ShowMe.h"

namespace cafdj::ShowMe
{
namespace
{
    /** Os tipos de imagem que o CAF-DJ mostra. */
    bool isImageFile (const juce::File& f)
    {
        const auto ext = f.getFileExtension().toLowerCase();
        return ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".gif";
    }

    /** Dois bytes do arquivo, do mais alto para o mais baixo (como vem num JPEG). */
    int be16 (const juce::uint8* p)              { return (p[0] << 8) | p[1]; }
    int le16 (const juce::uint8* p)              { return (p[1] << 8) | p[0]; }
    int be32 (const juce::uint8* p)              { return (be16 (p) << 16) | be16 (p + 2); }
    int le32 (const juce::uint8* p)              { return (le16 (p + 2) << 16) | le16 (p); }
    int word (const juce::uint8* p, bool big)    { return big ? be16 (p) : le16 (p); }
    int dword (const juce::uint8* p, bool big)   { return big ? be32 (p) : le32 (p); }

    /** A orientacao EXIF (tag 0x0112) dentro de um bloco APP1 de JPEG.

        Devolve 0 quando este bloco nao e o EXIF (um JPEG pode ter mais de um APP1: muitos celulares
        gravam o EXIF e logo depois o XMP) ou quando o EXIF nao traz a tag. Quem chama tem que
        distinguir isso de uma orientacao 1 de verdade - foi justamente confundir os dois que fazia a
        foto de cabeca para baixo chegar de cabeca para baixo no telao: o XMP vinha depois do EXIF e
        apagava a orientacao que o EXIF tinha acabado de dar. */
    int exifOrientation (const juce::MemoryBlock& app1)
    {
        const auto* d = (const juce::uint8*) app1.getData();
        const auto size = (int) app1.getSize();

        if (size < 14 || memcmp (d, "Exif\0\0", 6) != 0)
            return 0;

        const auto* tiff = d + 6;
        const int tiffSize = size - 6;
        const bool big = tiff[0] == 'M';     // "MM" = do mais alto para o mais baixo; "II" = ao contrario

        if ((tiff[0] != 'M' && tiff[0] != 'I') || tiff[0] != tiff[1])
            return 0;

        const int ifd = dword (tiff + 4, big);

        if (ifd < 8 || ifd + 2 > tiffSize)
            return 0;

        const int entries = word (tiff + ifd, big);

        for (int i = 0; i < entries; ++i)
        {
            const int at = ifd + 2 + i * 12;

            if (at + 12 > tiffSize)
                break;

            if (word (tiff + at, big) == 0x0112)
            {
                const int value = word (tiff + at + 8, big);
                return juce::isPositiveAndBelow (value - 1, 8) ? value : 0;
            }
        }

        return 1;
    }

    /** Tamanho e orientacao de um JPEG lendo so os cabecalhos (as fotos da festa tem muitos megabytes:
        abrir todas inteiras para montar a lista deixaria a tela parada). */
    bool readJpeg (juce::InputStream& in, int& width, int& height, int& orientation)
    {
        juce::uint8 head[2];

        if (in.read (head, 2) != 2 || head[0] != 0xFF || head[1] != 0xD8)
            return false;

        bool gotSize = false, achouExif = false;

        while (! in.isExhausted())
        {
            juce::uint8 marker[2];

            if (in.read (marker, 2) != 2)
                break;

            if (marker[0] != 0xFF)
                break;

            const int type = marker[1];

            if (type == 0xD8 || type == 0x01 || (type >= 0xD0 && type <= 0xD7))
                continue;

            if (type == 0xD9 || type == 0xDA)       // fim, ou comeco da imagem comprimida
                break;

            juce::uint8 lengthBytes[2];

            if (in.read (lengthBytes, 2) != 2)
                break;

            const int length = be16 (lengthBytes) - 2;

            if (length < 0)
                break;

            // SOF (comeco do quadro): aqui estao a altura e a largura.
            if ((type >= 0xC0 && type <= 0xCF) && type != 0xC4 && type != 0xC8 && type != 0xCC)
            {
                juce::uint8 sof[5];

                if (in.read (sof, 5) != 5)
                    break;

                height = be16 (sof + 1);
                width = be16 (sof + 3);
                gotSize = true;
                in.skipNextBytes (length - 5);
            }
            else if (type == 0xE1 && length > 6 && length < 128 * 1024 && ! achouExif)   // APP1: o EXIF
            {
                juce::MemoryBlock app1 ((size_t) length);
                in.read (app1.getData(), length);

                // 0 = este APP1 nao era o EXIF (XMP, por exemplo): continua procurando, e sobretudo
                // nao apaga a orientacao que um APP1 anterior ja tenha dado.
                if (const int o = exifOrientation (app1); o > 0)
                {
                    orientation = o;
                    achouExif = true;
                }
            }
            else
            {
                in.skipNextBytes (length);
            }

            if (gotSize && achouExif)
                break;
        }

        return gotSize && width > 0 && height > 0;
    }

    bool readPng (juce::InputStream& in, int& width, int& height)
    {
        juce::uint8 d[24];

        if (in.read (d, 24) != 24 || memcmp (d, "\x89PNG\r\n\x1a\n", 8) != 0 || memcmp (d + 12, "IHDR", 4) != 0)
            return false;

        width = be32 (d + 16);
        height = be32 (d + 20);
        return width > 0 && height > 0;
    }

    juce::String aspectWord (const Photo& p)
    {
        if (p.shownWidth() == 0 || p.shownHeight() == 0)
            return {};

        const double r = (double) p.shownWidth() / (double) p.shownHeight();
        return r > 1.1 ? tr (Txt::ShowMeLandscape) : (r < 0.9 ? tr (Txt::ShowMePortrait) : tr (Txt::ShowMeSquare));
    }
}

int numberIn (const juce::String& fileName)
{
    const auto name = fileName.upToLastOccurrenceOf (".", false, false);
    juce::String digits;

    // O ultimo numero do nome ("foto12", "IMG_0345", "20261115_007").
    for (int i = name.length(); --i >= 0;)
    {
        const auto c = name[i];

        if (juce::CharacterFunctions::isDigit (c))
            digits = juce::String::charToString (c) + digits;
        else if (digits.isNotEmpty())
            break;
    }

    return digits.isEmpty() ? -1 : digits.getIntValue();
}

bool measure (const juce::File& file, int& width, int& height, int& orientation)
{
    width = height = 0;
    orientation = 1;
    juce::FileInputStream in (file);

    if (! in.openedOk())
        return false;

    const auto ext = file.getFileExtension().toLowerCase();

    if (ext == ".jpg" || ext == ".jpeg")
        return readJpeg (in, width, height, orientation);

    if (ext == ".png")
        return readPng (in, width, height);

    // Os outros tipos que o CAF-DJ mostra (gif): a imagem e pequena, da para abrir inteira.
    in.setPosition (0);
    const auto image = juce::ImageFileFormat::loadFrom (in);

    if (! image.isValid())
        return false;

    width = image.getWidth();
    height = image.getHeight();
    return true;
}

juce::Array<Photo> scan (const juce::File& folder)
{
    juce::Array<Photo> photos;

    if (! folder.isDirectory())
        return photos;

    for (auto& f : folder.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false))
    {
        Photo p;
        p.file = f;
        p.number = numberIn (f.getFileName());
        p.isImage = isImageFile (f) && measure (f, p.width, p.height, p.orientation);
        photos.add (p);
    }

    // A ordem da familia: pelo nome, com ordem numerica. As que nao sao imagem ficam no fim.
    std::sort (photos.begin(), photos.end(), [] (const Photo& a, const Photo& b)
    {
        if (a.isImage != b.isImage)
            return a.isImage;

        return a.file.getFileName().compareNatural (b.file.getFileName()) < 0;
    });

    // Numero repetido: duas fotos com o mesmo numero (a familia mandou "foto7" duas vezes).
    for (int i = 0; i < photos.size(); ++i)
        for (int j = i + 1; j < photos.size(); ++j)
            if (photos[i].isImage && photos[j].isImage && photos[i].number >= 0 && photos[i].number == photos[j].number)
                photos.getReference (i).repeatedNumber = photos.getReference (j).repeatedNumber = true;

    return photos;
}

juce::String rowText (const juce::Array<Photo>& photos, int index)
{
    if (! juce::isPositiveAndBelow (index, photos.size()))
        return {};

    const auto& p = photos[index];
    juce::StringArray parts;
    parts.add (p.file.getFileNameWithoutExtension());

    if (! p.isImage)
    {
        parts.add (tr (Txt::ShowMeNotImage));
    }
    else
    {
        parts.addIfNotAlreadyThere (aspectWord (p));

        if (p.shownWidth() > 0 && p.shownWidth() < smallWidth)
            parts.add (tr (Txt::ShowMeSmall));

        // "girada" conta o resultado final: o que o EXIF manda mais o que o DJ pediu na mao. Se ele
        // girou uma foto ate ela ficar em pe, a linha para de dizer "girada".
        if (p.quarters() != 0)
            parts.add (tr (Txt::ShowMeTurned));

        if (p.extraQuarters != 0)
            parts.add (tr (Txt::ShowMeTurnedByHand, p.extraQuarters * 90));

        if (p.repeatedNumber)
            parts.add (tr (Txt::ShowMeRepeated));
    }

    parts.removeEmptyStrings();
    return tr (Txt::ShowMePhotoRow, index + 1, photos.size(), parts.joinIntoString (", "));
}

juce::String sequenceWarning (const juce::Array<Photo>& photos)
{
    juce::Array<int> numbers;

    for (auto& p : photos)
        if (p.isImage && p.number >= 0)
            numbers.addIfNotAlreadyThere (p.number);

    if (numbers.size() < 3)
        return {};

    std::sort (numbers.begin(), numbers.end());
    juce::StringArray missing;

    for (int i = 1; i < numbers.size() && missing.size() < 10; ++i)
        for (int n = numbers[i - 1] + 1; n < numbers[i] && missing.size() < 10; ++n)
            missing.add (juce::String (n));

    if (missing.isEmpty())
        return {};

    return tr (Txt::ShowMeMissingNumbers, missing.joinIntoString (", "));
}

//==============================================================================
bool Project::save (const juce::File& toFile) const
{
    juce::XmlElement xml ("ShowMe");
    xml.setAttribute ("pasta", folder.getFullPathName());
    xml.setAttribute ("segundosPorFoto", secondsPerPhoto);
    xml.setAttribute ("segundosTransicao", transitionSeconds);
    xml.setAttribute ("deck", deck);
    xml.setAttribute ("falarNomes", speakNames);
    xml.setAttribute ("noFim", atEnd);
    xml.setAttribute ("baixarMusica", fadeOutSeconds);
    xml.setAttribute ("tela", screenName);
    xml.setAttribute ("zoomLento", slowZoom);
    xml.setAttribute ("mensagemFinal", endMessage);
    xml.setAttribute ("estiloMensagem", cardStyle);
    xml.setAttribute ("tiradas", removed.joinIntoString ("|"));

    for (auto& nome : turns.getAllKeys())
        if (turns[nome].getIntValue() != 0)
        {
            auto* g = xml.createNewChildElement ("giro");
            g->setAttribute ("arquivo", nome);
            g->setAttribute ("quartos", turns[nome].getIntValue());
        }

    for (auto& m : music)
        xml.createNewChildElement ("musica")->setAttribute ("arquivo", m.getFullPathName());

    return toFile.getParentDirectory().createDirectory() && xml.writeTo (toFile);
}

Project Project::load (const juce::File& fromFile)
{
    Project p;

    if (auto xml = juce::XmlDocument::parse (fromFile); xml != nullptr && xml->hasTagName ("ShowMe"))
    {
        p.folder = juce::File (xml->getStringAttribute ("pasta"));
        p.secondsPerPhoto = juce::jlimit (2.0, 15.0, xml->getDoubleAttribute ("segundosPorFoto", 6.0));
        p.transitionSeconds = juce::jlimit (0.0, 3.0, xml->getDoubleAttribute ("segundosTransicao", 1.0));
        p.deck = juce::jlimit (0, 1, xml->getIntAttribute ("deck"));
        p.speakNames = xml->getBoolAttribute ("falarNomes");
        p.atEnd = juce::jlimit (0, 2, xml->getIntAttribute ("noFim"));
        p.fadeOutSeconds = juce::jlimit (0.0, 30.0, xml->getDoubleAttribute ("baixarMusica"));
        p.screenName = xml->getStringAttribute ("tela");
        p.slowZoom = xml->getBoolAttribute ("zoomLento", true);     // projeto antigo: zoom ligado, o padrao
        p.endMessage = xml->getStringAttribute ("mensagemFinal");
        p.cardStyle = juce::jlimit (0, (int) CardStyle::count - 1, xml->getIntAttribute ("estiloMensagem", 0));
        p.removed.addTokens (xml->getStringAttribute ("tiradas"), "|", {});
        p.removed.removeEmptyStrings();

        for (auto* g : xml->getChildWithTagNameIterator ("giro"))
            p.turns.set (g->getStringAttribute ("arquivo"),
                         juce::String (g->getIntAttribute ("quartos") & 3));

        for (auto* m : xml->getChildWithTagNameIterator ("musica"))
            p.music.add (juce::File (m->getStringAttribute ("arquivo")));
    }

    return p;
}

juce::Array<Photo> Project::photos() const
{
    auto all = scan (folder);

    for (int i = all.size(); --i >= 0;)
        if (removed.contains (all[i].file.getFileName()))
            all.remove (i);

    // Os giros que o DJ pediu ficam guardados no projeto, pelo nome do arquivo: a foto do arquivo
    // continua como estava, e no telao ela sai em pe.
    for (auto& p : all)
        p.extraQuarters = turns [p.file.getFileName()].getIntValue() & 3;

    return all;
}
}

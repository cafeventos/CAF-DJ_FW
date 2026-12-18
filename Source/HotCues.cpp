#include "HotCues.h"
#include "Settings.h"

namespace cafdj::HotCues
{
namespace
{
    std::unique_ptr<juce::PropertiesFile> store, storeMem;

    juce::PropertiesFile& fileMem()
    {
        if (storeMem == nullptr)
        {
            auto f = Settings::dataFolder().getChildFile ("memorias.xml");
            f.getParentDirectory().createDirectory();

            juce::PropertiesFile::Options o;
            o.millisecondsBeforeSaving = 500;
            o.storageFormat = juce::PropertiesFile::storeAsXML;
            storeMem = std::make_unique<juce::PropertiesFile> (f, o);
        }

        return *storeMem;
    }

    juce::PropertiesFile& file()
    {
        if (store == nullptr)
        {
            auto f = Settings::dataFolder().getChildFile ("hotcues.xml");
            f.getParentDirectory().createDirectory();

            juce::PropertiesFile::Options o;
            o.millisecondsBeforeSaving = 500;
            o.storageFormat = juce::PropertiesFile::storeAsXML;
            store = std::make_unique<juce::PropertiesFile> (f, o);
        }

        return *store;
    }

    juce::String keyFor (const juce::File& track)
    {
        // A chave e o caminho completo (em minusculas, como o Windows trata os nomes).
        return juce::String::toHexString (track.getFullPathName().toLowerCase().hashCode64());
    }
}

Set load (const juce::File& track)
{
    Set cues;
    cues.fill (-1.0);

    auto values = juce::StringArray::fromTokens (file().getValue (keyFor (track)), ";", "");

    for (int i = 0; i < juce::jmin (count, values.size()); ++i)
        cues[(size_t) i] = values[i].isEmpty() ? -1.0 : values[i].getDoubleValue();

    return cues;
}

void save (const juce::File& track, const Set& cues)
{
    juce::StringArray values;
    bool any = false;

    for (double c : cues)
    {
        values.add (c < 0.0 ? juce::String() : juce::String (c, 3));
        any = any || c >= 0.0;
    }

    if (any)
        file().setValue (keyFor (track), values.joinIntoString (";"));
    else
        file().removeValue (keyFor (track));
}

Memorias loadMemorias (const juce::File& track)
{
    Memorias lista;

    // "inicio" ou "inicio-fim", separados por ";".
    for (auto& t : juce::StringArray::fromTokens (fileMem().getValue (keyFor (track)), ";", ""))
    {
        if (t.isEmpty())
            continue;

        Memoria m;
        m.inicio = t.upToFirstOccurrenceOf ("-", false, false).getDoubleValue();
        m.fim = t.containsChar ('-') ? t.fromFirstOccurrenceOf ("-", false, false).getDoubleValue() : -1.0;

        if (m.inicio >= 0.0)
            lista.push_back (m);
    }

    std::sort (lista.begin(), lista.end(), [] (const Memoria& a, const Memoria& b) { return a.inicio < b.inicio; });
    return lista;
}

void saveMemorias (const juce::File& track, const Memorias& lista)
{
    juce::StringArray values;

    for (auto& m : lista)
        values.add (juce::String (m.inicio, 3) + (m.loop() ? "-" + juce::String (m.fim, 3) : juce::String()));

    if (values.isEmpty())
        fileMem().removeValue (keyFor (track));
    else
        fileMem().setValue (keyFor (track), values.joinIntoString (";"));
}

void shutdown()
{
    if (store != nullptr)
        store->saveIfNeeded();

    if (storeMem != nullptr)
        storeMem->saveIfNeeded();

    store.reset();
    storeMem.reset();
}
}

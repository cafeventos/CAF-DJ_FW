#include "HotCues.h"

namespace cafdj::HotCues
{
namespace
{
    std::unique_ptr<juce::PropertiesFile> store;

    juce::PropertiesFile& file()
    {
        if (store == nullptr)
        {
            auto f = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                         .getChildFile ("CAF-DJ").getChildFile ("hotcues.xml");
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

void shutdown()
{
    if (store != nullptr)
        store->saveIfNeeded();

    store.reset();
}
}

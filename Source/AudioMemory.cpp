#include "AudioMemory.h"
#include "Settings.h"

namespace cafdj::AudioMemory
{
namespace
{
    juce::File memoryFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("CAF-DJ").getChildFile ("placas.xml");
    }

    std::unique_ptr<juce::XmlElement> load()
    {
        auto xml = juce::XmlDocument::parse (memoryFile());
        return xml != nullptr ? std::move (xml) : std::make_unique<juce::XmlElement> ("placas");
    }

    juce::XmlElement* find (juce::XmlElement& root, const juce::String& normalisedName)
    {
        for (auto* p : root.getChildWithTagNameIterator ("placa"))
            if (p->getStringAttribute ("nome") == normalisedName)
                return p;

        return nullptr;
    }
}

juce::String normalise (const juce::String& name)
{
    // Tira o numero que o Windows poe na frente: "2- ", "10- ".
    juce::String out;
    const int len = name.length();

    for (int i = 0; i < len; ++i)
    {
        int j = i;

        while (j < len && juce::CharacterFunctions::isDigit (name[j]))
            ++j;

        const bool atWordStart = i == 0 || name[i - 1] == '(' || name[i - 1] == ' ';

        if (j > i && atWordStart && j + 1 < len && name[j] == '-' && name[j + 1] == ' ')
        {
            i = j + 1;     // pula "N- "
            continue;
        }

        out << name[i];
    }

    return out.trim();
}

void remember (juce::AudioDeviceManager& dm)
{
    auto* device = dm.getCurrentAudioDevice();

    if (device == nullptr)
        return;

    auto root = load();
    const auto name = normalise (device->getName());
    auto* p = find (*root, name);

    if (p == nullptr)
    {
        p = root->createNewChildElement ("placa");
        p->setAttribute ("nome", name);
    }

    p->setAttribute ("tipo", dm.getCurrentAudioDeviceType());
    p->setAttribute ("taxa", device->getCurrentSampleRate());
    p->setAttribute ("buffer", device->getCurrentBufferSizeSamples());
    p->setAttribute ("master", Settings::masterPair());
    p->setAttribute ("fones", Settings::phonesPair());

    // A ultima placa configurada e a preferida.
    root->setAttribute ("preferida", name);
    root->setAttribute ("tipoPreferido", dm.getCurrentAudioDeviceType());

    memoryFile().getParentDirectory().createDirectory();
    root->writeTo (memoryFile());
}

void applyRouting (juce::AudioDeviceManager& dm)
{
    auto* device = dm.getCurrentAudioDevice();

    if (device == nullptr)
        return;

    auto root = load();

    if (auto* p = find (*root, normalise (device->getName())))
    {
        Settings::setMasterPair (p->getIntAttribute ("master", 0));
        Settings::setPhonesPair (p->getIntAttribute ("fones", 1));
    }
    else
    {
        // Placa nova: master nos canais 1 e 2, fones nos canais 3 e 4.
        Settings::setMasterPair (0);
        Settings::setPhonesPair (1);
    }
}

juce::String restorePreferred (juce::AudioDeviceManager& dm)
{
    auto root = load();
    const auto preferred = root->getStringAttribute ("preferida");
    const auto typeName = root->getStringAttribute ("tipoPreferido");

    if (preferred.isEmpty())
        return {};

    if (auto* device = dm.getCurrentAudioDevice())
        if (normalise (device->getName()) == preferred)
            return {};

    // Procura a placa preferida, com qualquer numero na frente do nome.
    for (auto* type : dm.getAvailableDeviceTypes())
    {
        if (typeName.isNotEmpty() && type->getTypeName() != typeName)
            continue;

        type->scanForDevices();

        for (auto& name : type->getDeviceNames (false))
        {
            if (normalise (name) != preferred)
                continue;

            if (dm.getCurrentAudioDeviceType() != type->getTypeName())
                dm.setCurrentAudioDeviceType (type->getTypeName(), true);

            juce::AudioDeviceManager::AudioDeviceSetup setup;
            dm.getAudioDeviceSetup (setup);
            setup.outputDeviceName = name;
            setup.useDefaultOutputChannels = true;

            if (auto* p = find (*root, preferred))
            {
                setup.sampleRate = p->getDoubleAttribute ("taxa", setup.sampleRate);
                setup.bufferSize = p->getIntAttribute ("buffer", setup.bufferSize);
            }

            if (dm.setAudioDeviceSetup (setup, true).isNotEmpty())
                return {};

            applyRouting (dm);
            return preferred;
        }
    }

    return {};
}
}

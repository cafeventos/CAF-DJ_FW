#include "AudioMemory.h"
#include "Settings.h"

namespace cafdj::AudioMemory
{
namespace
{
    juce::File memoryFile()
    {
        return Settings::dataFolder().getChildFile ("placas.xml");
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

    juce::XmlElement& findOrCreate (juce::XmlElement& root, const juce::String& normalisedName)
    {
        if (auto* p = find (root, normalisedName))
            return *p;

        auto* p = root.createNewChildElement ("placa");
        p->setAttribute ("nome", normalisedName);
        return *p;
    }

    /** As placas de todas as saidas que existem agora: nome sem numero -> (tipo de driver, nome real). */
    std::vector<std::tuple<juce::String, juce::String, juce::String>> presentCards (juce::AudioDeviceManager& dm)
    {
        std::vector<std::tuple<juce::String, juce::String, juce::String>> cards;

        for (auto* type : dm.getAvailableDeviceTypes())
        {
            type->scanForDevices();

            for (auto& name : type->getDeviceNames (false))
                cards.emplace_back (normalise (name), type->getTypeName(), name);
        }

        return cards;
    }
}

bool belongsToController (const juce::String& cardName)
{
    // A placa de uma controladora tem o nome dela: "Alto-falantes (2- MixTrack Pro)", "Linha (DDJ-FLX4)".
    const auto card = normalise (cardName).toLowerCase();

    for (auto& d : juce::MidiInput::getAvailableDevices())
    {
        const auto midi = normalise (d.name).toLowerCase();

        if (midi.length() >= 4 && card.contains (midi))
            return true;
    }

    return false;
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
    p->setAttribute ("usada", (double) juce::Time::currentTimeMillis());

    // Escolher a placa de uma controladora: ela volta sozinha sempre que a controladora for ligada.
    // Escolher outra placa com uma controladora ligada: a placa dela deixa de entrar sozinha.
    const bool chosenIsController = belongsToController (name);
    p->setAttribute ("automatica", chosenIsController);

    if (! chosenIsController)
        for (auto& [cardName, typeName, realName] : presentCards (dm))
            if (cardName != name && belongsToController (cardName))
                findOrCreate (*root, cardName).setAttribute ("automatica", false);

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

int pickCard (const std::vector<CardInfo>& cards, const juce::XmlElement& memory, const juce::String& currentType)
{
    // Qual placa usar, entre as que estao ligadas agora:
    // 1. a placa de uma controladora ligada (a menos que o DJ tenha preferido outra com ela ligada);
    // 2. senao, a placa configurada mais recentemente.
    const auto legacyPreferred = memory.getStringAttribute ("preferida");
    double bestScore = -1.0;
    int best = -1;

    for (size_t i = 0; i < cards.size(); ++i)
    {
        const auto& c = cards[i];
        const juce::XmlElement* p = nullptr;

        for (auto* e : memory.getChildWithTagNameIterator ("placa"))
            if (e->getStringAttribute ("nome") == c.name)
                p = e;

        const bool controllerCard = c.controller && (p == nullptr || p->getBoolAttribute ("automatica", true));

        if (p == nullptr && ! controllerCard)
            continue;       // placa nunca usada no CAF-DJ

        // O mesmo tipo de driver da ultima vez (ou o atual, se for a primeira vez).
        const auto wantedType = p != nullptr ? p->getStringAttribute ("tipo", currentType) : currentType;

        if (c.type != wantedType)
            continue;

        double score = p != nullptr ? p->getDoubleAttribute ("usada", c.name == legacyPreferred ? 1.0 : 0.0) : 0.0;

        if (controllerCard)
            score += 1.0e15;      // vale mais que qualquer data

        if (score > bestScore)
        {
            bestScore = score;
            best = (int) i;
        }
    }

    return best;
}

juce::String restorePreferred (juce::AudioDeviceManager& dm)
{
    auto root = load();

    std::vector<CardInfo> cards;

    for (auto& [cardName, typeName, realName] : presentCards (dm))
        cards.push_back ({ cardName, typeName, realName, belongsToController (cardName) });

    const int best = pickCard (cards, *root, dm.getCurrentAudioDeviceType());

    if (best < 0)
        return {};

    const auto bestCard = cards[(size_t) best].name;
    const auto bestType = cards[(size_t) best].type;
    const auto bestReal = cards[(size_t) best].realName;

    if (auto* device = dm.getCurrentAudioDevice())
        if (normalise (device->getName()) == bestCard)
            return {};

    if (dm.getCurrentAudioDeviceType() != bestType)
        dm.setCurrentAudioDeviceType (bestType, true);

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    dm.getAudioDeviceSetup (setup);
    setup.outputDeviceName = bestReal;
    setup.useDefaultOutputChannels = true;

    if (auto* p = find (*root, bestCard))
    {
        setup.sampleRate = p->getDoubleAttribute ("taxa", setup.sampleRate);
        setup.bufferSize = p->getIntAttribute ("buffer", setup.bufferSize);
    }

    if (dm.setAudioDeviceSetup (setup, true).isNotEmpty())
        return {};

    applyRouting (dm);
    return bestCard;
}
}

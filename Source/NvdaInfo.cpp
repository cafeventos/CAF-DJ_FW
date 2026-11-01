#include "NvdaInfo.h"
#include "Lang.h"

namespace cafdj::NvdaInfo
{
juce::File defaultFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("nvda");
}

juce::String iniValue (const juce::String& content, const juce::String& section, const juce::String& key)
{
    bool inSection = false;

    for (auto line : juce::StringArray::fromLines (content))
    {
        line = line.trim();

        if (line.isEmpty() || line.startsWithChar ('#') || line.startsWithChar (';'))
            continue;

        if (line.startsWithChar ('['))
        {
            // So secoes de primeiro nivel ([audio]); [[subsecao]] encerra a busca dentro dela.
            inSection = ! line.startsWith ("[[") && line.removeCharacters ("[]").trim().equalsIgnoreCase (section);
            continue;
        }

        if (inSection && line.containsChar ('='))
        {
            const auto k = line.upToFirstOccurrenceOf ("=", false, false).trim().unquoted();

            if (k.equalsIgnoreCase (key))
                return line.fromFirstOccurrenceOf ("=", false, false).trim().unquoted().trim();
        }
    }

    return {};
}

Ducking read (const juce::File& folder)
{
    Ducking d;
    const auto ini = folder.getChildFile ("nvda.ini");

    if (! ini.existsAsFile())
        return d;

    d.found = true;
    d.mode = juce::jlimit (0, 2, iniValue (ini.loadFileAsString(), "audio", "audioDuckingMode").getIntValue());

    // Perfil ligado ao aplicativo: [appProfiles] caf-dj = Nome do perfil
    const auto triggers = folder.getChildFile ("profileTriggers.ini");

    if (triggers.existsAsFile())
    {
        d.profile = iniValue (triggers.loadFileAsString(), "appProfiles", "caf-dj");

        if (d.profile.isNotEmpty())
        {
            const auto profileFile = folder.getChildFile ("profiles").getChildFile (d.profile + ".ini");
            const auto v = profileFile.existsAsFile() ? iniValue (profileFile.loadFileAsString(), "audio", "audioDuckingMode")
                                                      : juce::String();

            if (v.isNotEmpty())
            {
                d.profileSetsMode = true;
                d.mode = juce::jlimit (0, 2, v.getIntValue());
            }
        }
    }

    return d;
}

static juce::String modeText (int mode)
{
    return tr (mode == 2 ? Txt::NvdaModeAlways : Txt::NvdaModeSpeaking);
}

juce::String describe (const Ducking& d)
{
    if (! d.found)
        return tr (Txt::NvdaNotFound);

    if (d.mode == 0)
        return d.profileSetsMode ? tr (Txt::NvdaDuckingOffProfile, d.profile) : tr (Txt::NvdaDuckingOff);

    return tr (Txt::NvdaDuckingOn, modeText (d.mode)) + " " + tr (Txt::NvdaDuckingSteps);
}

juce::String warning (const Ducking& d)
{
    return d.found && d.mode != 0 ? tr (Txt::DiagNvdaDucking, modeText (d.mode)) : juce::String();
}
}

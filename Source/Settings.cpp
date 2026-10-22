#include "Settings.h"

namespace cafdj::Settings
{
namespace
{
    std::unique_ptr<juce::ApplicationProperties> props;

    juce::PropertiesFile* file()
    {
        if (props == nullptr)
            initialise();

        return props->getUserSettings();
    }
}

void initialise()
{
    if (props != nullptr)
        return;

    juce::PropertiesFile::Options options;
    options.applicationName     = "CAF-DJ";
    options.folderName          = "CAF-DJ";
    options.filenameSuffix      = ".xml";
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat       = juce::PropertiesFile::storeAsXML;
    options.millisecondsBeforeSaving = 500;

    props = std::make_unique<juce::ApplicationProperties>();
    props->setStorageParameters (options);
}

void shutdown()
{
    if (props != nullptr)
        props->saveIfNeeded();

    props.reset();
}

juce::File musicFolder()
{
    const auto path = file()->getValue ("musicFolder");

    if (path.isNotEmpty())
    {
        juce::File f (path);

        if (f.isDirectory())
            return f;
    }

    return juce::File::getSpecialLocation (juce::File::userMusicDirectory);
}

void setMusicFolder (const juce::File& folder)
{
    file()->setValue ("musicFolder", folder.getFullPathName());
    file()->saveIfNeeded();
}

bool avatarEnabled()
{
    return file()->getBoolValue ("avatar", true);
}

void setAvatarEnabled (bool shouldShow)
{
    file()->setValue ("avatar", shouldShow);
    file()->saveIfNeeded();
}

bool resetEffectsOnLoad()               { return file()->getBoolValue ("resetEffectsOnLoad", false); }
void setResetEffectsOnLoad (bool on)    { file()->setValue ("resetEffectsOnLoad", on); file()->saveIfNeeded(); }

bool resetEqOnLoad()                    { return file()->getBoolValue ("resetEqOnLoad", false); }
void setResetEqOnLoad (bool on)         { file()->setValue ("resetEqOnLoad", on); file()->saveIfNeeded(); }
}

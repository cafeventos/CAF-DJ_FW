#include "Settings.h"

namespace cafdj::Settings
{
namespace
{
    std::unique_ptr<juce::ApplicationProperties> props;
    std::atomic<int> masterLive { 0 }, phonesLive { 1 };
    std::atomic<bool> monoLive { false };

    juce::PropertiesFile* file()
    {
        if (props == nullptr)
            initialise();

        return props->getUserSettings();
    }
}

namespace { juce::File testFolder; }

juce::File dataFolder()
{
    if (testFolder != juce::File())
        return testFolder;

    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("CAF-DJ");
}

void useTestFolder (const juce::File& folder)
{
    testFolder = folder;
    testFolder.createDirectory();
}

void initialise()
{
    if (props != nullptr)
        return;

    juce::PropertiesFile::Options options;
    options.applicationName     = "CAF-DJ";
    options.folderName          = testFolder != juce::File() ? testFolder.getFullPathName() : juce::String ("CAF-DJ");
    options.filenameSuffix      = ".xml";
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat       = juce::PropertiesFile::storeAsXML;
    options.millisecondsBeforeSaving = 500;

    props = std::make_unique<juce::ApplicationProperties>();
    props->setStorageParameters (options);
    masterLive.store (masterPair());
    monoLive.store (masterMono());
    phonesLive.store (phonesPair());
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

juce::File recordFolder()
{
    const auto path = file()->getValue ("recordFolder");

    if (path.isNotEmpty())
        return juce::File (path);

    // Nome fixo em qualquer idioma. A pasta das versoes antigas (CAF-DJ Gravações) vira a nova.
    const auto music = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    const auto folder = music.getChildFile ("CAF-DJ Recordings");
    const auto old = music.getChildFile (juce::String::fromUTF8 ("CAF-DJ Gravações"));

    if (old.isDirectory() && ! folder.exists())
        old.moveFileTo (folder);

    return folder;
}

void setRecordFolder (const juce::File& folder)
{
    file()->setValue ("recordFolder", folder.getFullPathName());
    file()->saveIfNeeded();
}

bool recordWaitForPlay()                    { return file()->getBoolValue ("recordWaitForPlay", true); }
void setRecordWaitForPlay (bool on)         { file()->setValue ("recordWaitForPlay", on); file()->saveIfNeeded(); }

bool avatarEnabled()
{
    return file()->getBoolValue ("avatar", true);
}

juce::String language()                     { return file()->getValue ("language", "auto"); }
void setLanguage (const juce::String& code) { file()->setValue ("language", code); file()->saveIfNeeded(); }

int avatarStyle()
{
    // Antes so havia ligado (DJ de oculos rosa) ou desligado.
    if (! file()->containsKey ("avatarStyle"))
        return avatarEnabled() ? 0 : 2;

    return juce::jlimit (0, 2, file()->getIntValue ("avatarStyle", 0));
}

void setAvatarStyle (int style)
{
    file()->setValue ("avatarStyle", juce::jlimit (0, 2, style));
    file()->setValue ("avatar", style != 2);
    file()->saveIfNeeded();
}

int jogSensitivity()                    { return juce::jlimit (0, 4, file()->getIntValue ("jogSensitivity", 0)); }
void setJogSensitivity (int v)          { file()->setValue ("jogSensitivity", juce::jlimit (0, 4, v)); file()->saveIfNeeded(); }

double jogSensitivityFactor()
{
    static const double fatores[5] = { 0.25, 0.5, 1.0, 1.5, 2.0 };
    return fatores[jogSensitivity()];
}

juce::String lastShowMeProject()        { return file()->getValue ("lastShowMeProject"); }
void setLastShowMeProject (const juce::String& caminho) { file()->setValue ("lastShowMeProject", caminho); file()->saveIfNeeded(); }

int tempoOnLoad()                       { return juce::jlimit (0, 2, file()->getIntValue ("tempoOnLoad", 0)); }
void setTempoOnLoad (int modo)          { file()->setValue ("tempoOnLoad", juce::jlimit (0, 2, modo)); file()->saveIfNeeded(); }

bool resetEffectsOnLoad()               { return file()->getBoolValue ("resetEffectsOnLoad", false); }
void setResetEffectsOnLoad (bool on)    { file()->setValue ("resetEffectsOnLoad", on); file()->saveIfNeeded(); }

bool resetEqOnLoad()                    { return file()->getBoolValue ("resetEqOnLoad", false); }
void setResetEqOnLoad (bool on)         { file()->setValue ("resetEqOnLoad", on); file()->saveIfNeeded(); }

int autoCafFadeSeconds()                    { return juce::jlimit (0, 60, file()->getIntValue ("autoCafFade", 3)); }
void setAutoCafFadeSeconds (int s)          { file()->setValue ("autoCafFade", juce::jlimit (0, 60, s)); file()->saveIfNeeded(); }

bool autoCafShuffle()                       { return file()->getBoolValue ("autoCafShuffle", false); }
void setAutoCafShuffle (bool on)            { file()->setValue ("autoCafShuffle", on); file()->saveIfNeeded(); }

bool autoCafRepeat()                        { return file()->getBoolValue ("autoCafRepeat", false); }
void setAutoCafRepeat (bool on)             { file()->setValue ("autoCafRepeat", on); file()->saveIfNeeded(); }

int autoCafNextMode()                       { return juce::jlimit (0, 1, file()->getIntValue ("autoCafNextMode", 0)); }
void setAutoCafNextMode (int m)             { file()->setValue ("autoCafNextMode", juce::jlimit (0, 1, m)); file()->saveIfNeeded(); }

bool loadSetsPhonesCue()                    { return file()->getBoolValue ("loadSetsPhonesCue", false); }
void setLoadSetsPhonesCue (bool on)         { file()->setValue ("loadSetsPhonesCue", on); file()->saveIfNeeded(); }

bool autoCafRememberFolder()                { return file()->getBoolValue ("autoCafRememberFolder", true); }
void setAutoCafRememberFolder (bool on)     { file()->setValue ("autoCafRememberFolder", on); file()->saveIfNeeded(); }

juce::File autoCafLastFolder()
{
    juce::File f (file()->getValue ("autoCafLastFolder"));
    return f.isDirectory() ? f : musicFolder();
}

void setAutoCafLastFolder (const juce::File& f)
{
    file()->setValue ("autoCafLastFolder", f.getFullPathName());
    file()->saveIfNeeded();
}

bool autoCafPlayOnCreate()                  { return file()->getBoolValue ("autoCafPlayOnCreate", false); }
void setAutoCafPlayOnCreate (bool on)       { file()->setValue ("autoCafPlayOnCreate", on); file()->saveIfNeeded(); }
bool autoCafSaveList()                      { return file()->getBoolValue ("autoCafSaveList", false); }
void setAutoCafSaveList (bool on)           { file()->setValue ("autoCafSaveList", on); file()->saveIfNeeded(); }
juce::String autoCafListName()              { return file()->getValue ("autoCafListName"); }
void setAutoCafListName (const juce::String& n) { file()->setValue ("autoCafListName", n); file()->saveIfNeeded(); }
juce::StringArray libraryOpenFolders()
{
    return juce::StringArray::fromTokens (file()->getValue ("libraryOpenFolders"), "|", {});
}
void setLibraryOpenFolders (const juce::StringArray& f) { file()->setValue ("libraryOpenFolders", f.joinIntoString ("|")); file()->saveIfNeeded(); }
juce::String libraryFolder()                  { return file()->getValue ("libraryFolder"); }
void setLibraryFolder (const juce::String& f) { file()->setValue ("libraryFolder", f); file()->saveIfNeeded(); }

bool autoCafCueStops()                      { return file()->getBoolValue ("autoCafCueStops", true); }
void setAutoCafCueStops (bool on)           { file()->setValue ("autoCafCueStops", on); file()->saveIfNeeded(); }

bool controllerSpeech()                     { return file()->getBoolValue ("controllerSpeech", true); }
void setControllerSpeech (bool on)          { file()->setValue ("controllerSpeech", on); file()->saveIfNeeded(); }

bool speakTrackEnd()                        { return file()->getBoolValue ("speakTrackEnd", false); }
void setSpeakTrackEnd (bool on)             { file()->setValue ("speakTrackEnd", on); file()->saveIfNeeded(); }
bool speakThirtySeconds()                   { return file()->getBoolValue ("speakThirtySeconds", true); }
void setSpeakThirtySeconds (bool on)        { file()->setValue ("speakThirtySeconds", on); file()->saveIfNeeded(); }
bool speakBpmNotices()                      { return file()->getBoolValue ("speakBpmNotices", true); }
void setSpeakBpmNotices (bool on)           { file()->setValue ("speakBpmNotices", on); file()->saveIfNeeded(); }
bool faderStart()                           { return file()->getBoolValue ("faderStart", false); }
void setFaderStart (bool on)                { file()->setValue ("faderStart", on); file()->saveIfNeeded(); }
bool loopQuantize()                         { return file()->getBoolValue ("loopQuantize", false); }
void setLoopQuantize (bool on)              { file()->setValue ("loopQuantize", on); file()->saveIfNeeded(); }
juce::StringArray libraryRequests()         { return juce::StringArray::fromLines (file()->getValue ("libraryRequests")); }
void setLibraryRequests (const juce::StringArray& list) { file()->setValue ("libraryRequests", list.joinIntoString ("\n")); file()->saveIfNeeded(); }
bool clearRequestsOnClose()                 { return file()->getBoolValue ("clearRequestsOnClose", false); }
void setClearRequestsOnClose (bool on)      { file()->setValue ("clearRequestsOnClose", on); file()->saveIfNeeded(); }
bool autoCafMergeLists()                    { return file()->getBoolValue ("autoCafMergeLists", false); }
void setAutoCafMergeLists (bool on)         { file()->setValue ("autoCafMergeLists", on); file()->saveIfNeeded(); }
bool speakFolderCount()                     { return file()->getBoolValue ("speakFolderCount", true); }
void setSpeakFolderCount (bool on)          { file()->setValue ("speakFolderCount", on); file()->saveIfNeeded(); }
bool speakKeyOnLoad()                       { return file()->getBoolValue ("speakKeyOnLoad", true); }
void setSpeakKeyOnLoad (bool on)            { file()->setValue ("speakKeyOnLoad", on); file()->saveIfNeeded(); }
bool keyLockOnStart()                       { return file()->getBoolValue ("keyLockOnStart", false); }
void setKeyLockOnStart (bool on)            { file()->setValue ("keyLockOnStart", on); file()->saveIfNeeded(); }
bool nvdaVoiceInPhones()                    { return file()->getBoolValue ("nvdaVoiceInPhones", false); }
void setNvdaVoiceInPhones (bool on)         { file()->setValue ("nvdaVoiceInPhones", on); file()->saveIfNeeded(); }
bool speakDurationOnLoad()                  { return file()->getBoolValue ("speakDurationOnLoad", true); }
void setSpeakDurationOnLoad (bool on)       { file()->setValue ("speakDurationOnLoad", on); file()->saveIfNeeded(); }
bool speakLoopInOut()                       { return file()->getBoolValue ("speakLoopInOut", true); }
void setSpeakLoopInOut (bool on)            { file()->setValue ("speakLoopInOut", on); file()->saveIfNeeded(); }

int crossfaderCurve()                       { return juce::jlimit (0, 2, file()->getIntValue ("crossfaderCurve", 1)); }
void setCrossfaderCurve (int c)             { file()->setValue ("crossfaderCurve", c); file()->saveIfNeeded(); }
bool vinylMode()                            { return file()->getBoolValue ("vinylMode", true); }
void setVinylMode (bool on)                 { file()->setValue ("vinylMode", on); file()->saveIfNeeded(); }
bool jogBackspin()                          { return file()->getBoolValue ("jogBackspin", true); }
void setJogBackspin (bool on)               { file()->setValue ("jogBackspin", on); file()->saveIfNeeded(); }
int stopEffectEcho()                        { return juce::jlimit (0, 2, file()->getIntValue ("stopEffectEcho", 0)); }
void setStopEffectEcho (int v)              { file()->setValue ("stopEffectEcho", juce::jlimit (0, 2, v)); file()->saveIfNeeded(); }
bool speakJogPosition()                     { return file()->getBoolValue ("speakJogPosition", true); }
void setSpeakJogPosition (bool on)          { file()->setValue ("speakJogPosition", on); file()->saveIfNeeded(); }
bool autoGain()                             { return file()->getBoolValue ("autoGain", true); }
void setAutoGain (bool on)                  { file()->setValue ("autoGain", on); file()->saveIfNeeded(); }
int masterLevelDb()                         { return juce::jlimit (-12, 0, file()->getIntValue ("masterLevelDb", -3)); }
void setMasterLevelDb (int db)              { file()->setValue ("masterLevelDb", db); file()->saveIfNeeded(); }
bool speakTempoBpm()                        { return file()->getBoolValue ("speakTempoBpm", true); }
void setSpeakTempoBpm (bool on)             { file()->setValue ("speakTempoBpm", on); file()->saveIfNeeded(); }
bool stopLoopMidi()                         { return file()->getBoolValue ("stopLoopMidi", false); }
void setStopLoopMidi (bool on)              { file()->setValue ("stopLoopMidi", on); file()->saveIfNeeded(); }
int interfaceSize()                         { return juce::jlimit (0, 4, file()->getIntValue ("interfaceSize", 0)); }
void setInterfaceSize (int v)               { file()->setValue ("interfaceSize", juce::jlimit (0, 4, v)); file()->saveIfNeeded(); }
bool startAtSound()                         { return file()->getBoolValue ("startAtSound", true); }
void setStartAtSound (bool on)              { file()->setValue ("startAtSound", on); file()->saveIfNeeded(); }

bool controllerTempoInverted()              { return file()->getBoolValue ("controllerTempoInverted", false); }
void setControllerTempoInverted (bool on)   { file()->setValue ("controllerTempoInverted", on); file()->saveIfNeeded(); }

juce::String samplerLoops()                 { return file()->getValue ("samplerLoops"); }
void setSamplerLoops (const juce::String& v){ file()->setValue ("samplerLoops", v); file()->saveIfNeeded(); }
juce::String samplerSyncs()                 { return file()->getValue ("samplerSyncs"); }
void setSamplerSyncs (const juce::String& v){ file()->setValue ("samplerSyncs", v); file()->saveIfNeeded(); }
juce::String samplerBundledInstalled()      { return file()->getValue ("samplerBundledInstalled"); }
void setSamplerBundledInstalled (const juce::String& v) { file()->setValue ("samplerBundledInstalled", v); file()->saveIfNeeded(); }
juce::File samplesFolder()
{
    const auto path = file()->getValue ("samplesFolder");
    return path.isNotEmpty() ? juce::File (path)
                             : juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Samples");
}
void setSamplesFolder (const juce::File& f) { file()->setValue ("samplesFolder", f == juce::File() ? juce::String() : f.getFullPathName()); file()->saveIfNeeded(); }
juce::String samplesAdopted()               { return file()->getValue ("samplesAdopted"); }
void setSamplesAdopted (const juce::String& v) { file()->setValue ("samplesAdopted", v); file()->saveIfNeeded(); }
int samplerMode()                           { return juce::jlimit (0, 3, file()->getIntValue ("samplerMode", 0)); }
int samplerGroupMode (int g)                { return juce::jlimit (0, 3, file()->getIntValue ("samplerGroupMode" + juce::String (g), samplerMode())); }
void setSamplerGroupMode (int g, int m)     { file()->setValue ("samplerGroupMode" + juce::String (g), m); file()->saveIfNeeded(); }
float samplerGroupVolume (int g)            { return (float) juce::jlimit (0.0, 1.0, file()->getDoubleValue ("samplerGroupVolume" + juce::String (g), 1.0)); }
void setSamplerGroupVolume (int g, float v) { file()->setValue ("samplerGroupVolume" + juce::String (g), v); file()->saveIfNeeded(); }
int samplerGroupChoke (int g)               { return juce::jlimit (0, 2, file()->getIntValue ("samplerGroupChoke" + juce::String (g), 0)); }
void setSamplerGroupChoke (int g, int c)    { file()->setValue ("samplerGroupChoke" + juce::String (g), c); file()->saveIfNeeded(); }
juce::String samplerChokes()                { return file()->getValue ("samplerChokes"); }
void setSamplerChokes (const juce::String& v) { file()->setValue ("samplerChokes", v); file()->saveIfNeeded(); }
bool samplerSixteenPads()                   { return file()->getBoolValue ("samplerSixteenPads", true); }
void setSamplerSixteenPads (bool on)        { file()->setValue ("samplerSixteenPads", on); file()->saveIfNeeded(); }
void setSamplerMode (int m)                 { file()->setValue ("samplerMode", m); file()->saveIfNeeded(); }
bool samplerQuantize()                      { return file()->getBoolValue ("samplerQuantize", false); }
void setSamplerQuantize (bool on)           { file()->setValue ("samplerQuantize", on); file()->saveIfNeeded(); }
juce::String samplerPads()                  { return file()->getValue ("samplerPads"); }
void setSamplerPads (const juce::String& v) { file()->setValue ("samplerPads", v); file()->saveIfNeeded(); }
float samplerVolume()                       { return (float) file()->getDoubleValue ("samplerVolume", 0.8); }
void setSamplerVolume (float v)             { file()->setValue ("samplerVolume", v); }

int masterPair()            { return juce::jlimit (0, 15, file()->getIntValue ("masterPair", 0)); }
int phonesPair()            { return juce::jlimit (0, 15, file()->getIntValue ("phonesPair", 1)); }
void setMasterPair (int p)  { file()->setValue ("masterPair", p); masterLive.store (p); }
void setPhonesPair (int p)  { file()->setValue ("phonesPair", p); phonesLive.store (p); }
int masterPairNow()         { return masterLive.load(); }
bool masterMono()           { return file()->getBoolValue ("masterMono", false); }
void setMasterMono (bool on){ file()->setValue ("masterMono", on); file()->saveIfNeeded(); monoLive.store (on); }
bool masterMonoNow()        { return monoLive.load(); }
bool micEnabled()           { return file()->getBoolValue ("micEnabled", false); }
void setMicEnabled (bool on){ file()->setValue ("micEnabled", on); file()->saveIfNeeded(); }
int phonesPairNow()         { return phonesLive.load(); }
}

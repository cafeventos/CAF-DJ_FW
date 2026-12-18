#include "Settings.h"
#include "SlowLog.h"

namespace cafdj::Settings
{
namespace
{
    std::unique_ptr<juce::ApplicationProperties> props;
    std::atomic<int> masterLive { 0 }, phonesLive { 1 };
    std::atomic<bool> monoLive { false };
    std::atomic<int> vinylDeck[2] = { -1, -1 };     // -1 = ainda segue a caixa do Config

    juce::PropertiesFile* file()
    {
        if (props == nullptr)
            initialise();

        return props->getUserSettings();
    }

    /** Opcoes que o proprio programa grava sozinho, o tempo todo (ultima pasta, pastas abertas,
        pedidos...): nao sao escolhas do DJ e so encheriam o registro de mudancas do Config. */
    bool gravadaSozinha (const juce::String& chave)
    {
        static const juce::StringArray chaves { "lastShowMeProject", "autoCafLastFolder", "libraryOpenFolders",
                                                "libraryFolder", "libraryRequests", "samplesAdopted",
                                                "samplerBundledInstalled", "autoCafListName" };
        return chaves.contains (chave);
    }

    /** Grava uma opcao e, se ela mudou, anota em config-mudancas.txt (Shift+F2, beta3). */
    void grava (const juce::String& chave, const juce::var& valor)
    {
        auto* f = file();
        const auto antes = f->getValue (chave);
        f->setValue (chave, valor);
        const auto depois = f->getValue (chave);

        if (antes != depois && ! gravadaSozinha (chave))
            SlowLog::noteConfig (chave, antes, depois);
    }
}

namespace { juce::File testFolder; }

juce::File dataFolder()
{
    if (testFolder != juce::File())
        return testFolder;

    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("CAF-DJ");
}

bool usingTestFolder()                      { return testFolder != juce::File(); }

juce::File stemsFolder()
{
    if (testFolder != juce::File())
        return testFolder.getChildFile ("CAF-DJ Stems");

    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("CAF-DJ Stems");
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

juce::StringPairArray retrato()
{
    return file()->getAllProperties();
}

juce::StringArray restaura (const juce::StringPairArray& antes)
{
    auto* f = file();
    const auto agora = f->getAllProperties();
    juce::StringArray mudaram;

    for (auto& chave : agora.getAllKeys())
        if (! gravadaSozinha (chave) && ! antes.containsKey (chave))
        {
            f->removeValue (chave);
            SlowLog::noteConfig (chave, agora[chave], "(desfeito)");
            mudaram.add (chave);
        }

    for (auto& chave : antes.getAllKeys())
        if (! gravadaSozinha (chave) && agora[chave] != antes[chave])
        {
            grava (chave, antes[chave]);
            mudaram.add (chave);
        }

    if (! mudaram.isEmpty())
    {
        f->saveIfNeeded();
        masterLive.store (masterPair());
        monoLive.store (masterMono());
        phonesLive.store (phonesPair());

        if (mudaram.contains ("vinylMode"))
            vinylDeck[0] = vinylDeck[1] = vinylMode() ? 1 : 0;
    }

    return mudaram;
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
    grava ("musicFolder", folder.getFullPathName());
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
    grava ("recordFolder", folder.getFullPathName());
    file()->saveIfNeeded();
}

int stemsOffer()                            { return juce::jlimit (0, 1, file()->getIntValue ("stemsOffer", 0)); }
int eqActsAs()                              { return juce::jlimit (0, 1, file()->getIntValue ("eqActsAs", 0)); }
void setEqActsAs (int v)                    { grava ("eqActsAs", juce::jlimit (0, 1, v)); file()->saveIfNeeded(); }
int stemsBleedRemove()                      { return juce::jlimit (0, 100, file()->getIntValue ("stemsBleedRemove", 0)); }
void setStemsBleedRemove (int v)            { grava ("stemsBleedRemove", juce::jlimit (0, 100, v)); file()->saveIfNeeded(); }
int stemsBleedIsolate()                     { return juce::jlimit (0, 100, file()->getIntValue ("stemsBleedIsolate", 0)); }
void setStemsBleedIsolate (int v)           { grava ("stemsBleedIsolate", juce::jlimit (0, 100, v)); file()->saveIfNeeded(); }
void setStemsOffer (int v)                  { grava ("stemsOffer", juce::jlimit (0, 1, v)); file()->saveIfNeeded(); }
bool stemsKeepQueue()                       { return file()->getBoolValue ("stemsKeepQueue", false); }
void setStemsKeepQueue (bool on)            { grava ("stemsKeepQueue", on); file()->saveIfNeeded(); }
bool supportData()                          { return file()->getBoolValue ("supportData", false); }
void setSupportData (bool on)               { grava ("supportData", on); file()->saveIfNeeded(); }
bool supportAsked()                         { return file()->getBoolValue ("supportAsked", false); }
void setSupportAsked (bool on)              { grava ("supportAsked", on); file()->saveIfNeeded(); }

bool recordWaitForPlay()                    { return file()->getBoolValue ("recordWaitForPlay", true); }
void setRecordWaitForPlay (bool on)         { grava ("recordWaitForPlay", on); file()->saveIfNeeded(); }

bool avatarEnabled()
{
    return file()->getBoolValue ("avatar", true);
}

juce::String language()                     { return file()->getValue ("language", "auto"); }
void setLanguage (const juce::String& code) { grava ("language", code); file()->saveIfNeeded(); }

int avatarStyle()
{
    // Antes so havia ligado (DJ de oculos rosa) ou desligado.
    if (! file()->containsKey ("avatarStyle"))
        return avatarEnabled() ? 0 : 2;

    return juce::jlimit (0, 2, file()->getIntValue ("avatarStyle", 0));
}

void setAvatarStyle (int style)
{
    grava ("avatarStyle", juce::jlimit (0, 2, style));
    grava ("avatar", style != 2);
    file()->saveIfNeeded();
}

juce::String controllerModelFor (const juce::String& d)  { return file()->getValue ("modeloControladora|" + d); }
void setControllerModelFor (const juce::String& d, const juce::String& model)
{
    if (model.isEmpty())
        file()->removeValue ("modeloControladora|" + d);
    else
        grava ("modeloControladora|" + d, model);

    file()->saveIfNeeded();
}

int jogSensitivity()                    { return juce::jlimit (0, 4, file()->getIntValue ("jogSensitivity", 0)); }
void setJogSensitivity (int v)          { grava ("jogSensitivity", juce::jlimit (0, 4, v)); file()->saveIfNeeded(); }

double jogSensitivityFactor()
{
    static const double fatores[5] = { 0.25, 0.5, 1.0, 1.5, 2.0 };
    return fatores[jogSensitivity()];
}

juce::String lastShowMeProject()        { return file()->getValue ("lastShowMeProject"); }
void setLastShowMeProject (const juce::String& caminho) { grava ("lastShowMeProject", caminho); file()->saveIfNeeded(); }

int tempoOnLoad()                       { return juce::jlimit (0, 2, file()->getIntValue ("tempoOnLoad", 0)); }
void setTempoOnLoad (int modo)          { grava ("tempoOnLoad", juce::jlimit (0, 2, modo)); file()->saveIfNeeded(); }

bool resetEffectsOnLoad()               { return file()->getBoolValue ("resetEffectsOnLoad", false); }
void setResetEffectsOnLoad (bool on)    { grava ("resetEffectsOnLoad", on); file()->saveIfNeeded(); }

bool resetEqOnLoad()                    { return file()->getBoolValue ("resetEqOnLoad", false); }
void setResetEqOnLoad (bool on)         { grava ("resetEqOnLoad", on); file()->saveIfNeeded(); }

int autoCafFadeSeconds()                    { return juce::jlimit (0, 60, file()->getIntValue ("autoCafFade", 3)); }
void setAutoCafFadeSeconds (int s)          { grava ("autoCafFade", juce::jlimit (0, 60, s)); file()->saveIfNeeded(); }

bool autoCafShuffle()                       { return file()->getBoolValue ("autoCafShuffle", false); }
void setAutoCafShuffle (bool on)            { grava ("autoCafShuffle", on); file()->saveIfNeeded(); }

bool autoCafRepeat()                        { return file()->getBoolValue ("autoCafRepeat", false); }
void setAutoCafRepeat (bool on)             { grava ("autoCafRepeat", on); file()->saveIfNeeded(); }

int autoCafNextMode()                       { return juce::jlimit (0, 1, file()->getIntValue ("autoCafNextMode", 0)); }
void setAutoCafNextMode (int m)             { grava ("autoCafNextMode", juce::jlimit (0, 1, m)); file()->saveIfNeeded(); }

bool loadSetsPhonesCue()                    { return file()->getBoolValue ("loadSetsPhonesCue", false); }
void setLoadSetsPhonesCue (bool on)         { grava ("loadSetsPhonesCue", on); file()->saveIfNeeded(); }
int loadWhilePlaying()                      { return juce::jlimit (0, 3, file()->getIntValue ("loadWhilePlaying", 0)); }
void setLoadWhilePlaying (int m)            { grava ("loadWhilePlaying", m); file()->saveIfNeeded(); }

bool autoCafRememberFolder()                { return file()->getBoolValue ("autoCafRememberFolder", true); }
void setAutoCafRememberFolder (bool on)     { grava ("autoCafRememberFolder", on); file()->saveIfNeeded(); }

juce::File autoCafLastFolder()
{
    juce::File f (file()->getValue ("autoCafLastFolder"));
    return f.isDirectory() ? f : musicFolder();
}

void setAutoCafLastFolder (const juce::File& f)
{
    grava ("autoCafLastFolder", f.getFullPathName());
    file()->saveIfNeeded();
}

bool autoCafPlayOnCreate()                  { return file()->getBoolValue ("autoCafPlayOnCreate", false); }
void setAutoCafPlayOnCreate (bool on)       { grava ("autoCafPlayOnCreate", on); file()->saveIfNeeded(); }
bool autoCafSaveList()                      { return file()->getBoolValue ("autoCafSaveList", false); }
void setAutoCafSaveList (bool on)           { grava ("autoCafSaveList", on); file()->saveIfNeeded(); }
juce::String autoCafListName()              { return file()->getValue ("autoCafListName"); }
void setAutoCafListName (const juce::String& n) { grava ("autoCafListName", n); file()->saveIfNeeded(); }
juce::StringArray libraryOpenFolders()
{
    return juce::StringArray::fromTokens (file()->getValue ("libraryOpenFolders"), "|", {});
}
void setLibraryOpenFolders (const juce::StringArray& f) { grava ("libraryOpenFolders", f.joinIntoString ("|")); file()->saveIfNeeded(); }
juce::String libraryFolder()                  { return file()->getValue ("libraryFolder"); }
void setLibraryFolder (const juce::String& f) { grava ("libraryFolder", f); file()->saveIfNeeded(); }

bool autoCafCueStops()                      { return file()->getBoolValue ("autoCafCueStops", true); }
void setAutoCafCueStops (bool on)           { grava ("autoCafCueStops", on); file()->saveIfNeeded(); }

bool controllerSpeech()                     { return file()->getBoolValue ("controllerSpeech", true); }
void setControllerSpeech (bool on)          { grava ("controllerSpeech", on); file()->saveIfNeeded(); }

bool speakTrackEnd()                        { return file()->getBoolValue ("speakTrackEnd", false); }
void setSpeakTrackEnd (bool on)             { grava ("speakTrackEnd", on); file()->saveIfNeeded(); }
bool speakThirtySeconds()                   { return file()->getBoolValue ("speakThirtySeconds", true); }
bool speakTapBpm()                          { return file()->getBoolValue ("speakTapBpm", false); }
void setSpeakTapBpm (bool on)               { grava ("speakTapBpm", on); file()->saveIfNeeded(); }
void setSpeakThirtySeconds (bool on)        { grava ("speakThirtySeconds", on); file()->saveIfNeeded(); }
bool speakBpmNotices()                      { return file()->getBoolValue ("speakBpmNotices", true); }
void setSpeakBpmNotices (bool on)           { grava ("speakBpmNotices", on); file()->saveIfNeeded(); }
bool faderStart()                           { return file()->getBoolValue ("faderStart", false); }
void setFaderStart (bool on)                { grava ("faderStart", on); file()->saveIfNeeded(); }
bool loopQuantize()                         { return file()->getBoolValue ("loopQuantize", true); }    // ligado de fabrica desde a 0.80 (decisao do DJ, 11/12)
void setLoopQuantize (bool on)              { grava ("loopQuantize", on); file()->saveIfNeeded(); }
juce::StringArray libraryRequests()         { return juce::StringArray::fromLines (file()->getValue ("libraryRequests")); }
void setLibraryRequests (const juce::StringArray& list) { grava ("libraryRequests", list.joinIntoString ("\n")); file()->saveIfNeeded(); }
bool clearRequestsOnClose()                 { return file()->getBoolValue ("clearRequestsOnClose", false); }
void setClearRequestsOnClose (bool on)      { grava ("clearRequestsOnClose", on); file()->saveIfNeeded(); }
bool autoCafMergeLists()                    { return file()->getBoolValue ("autoCafMergeLists", false); }
void setAutoCafMergeLists (bool on)         { grava ("autoCafMergeLists", on); file()->saveIfNeeded(); }
bool speakFolderCount()                     { return file()->getBoolValue ("speakFolderCount", true); }
void setSpeakFolderCount (bool on)          { grava ("speakFolderCount", on); file()->saveIfNeeded(); }
bool speakKeyOnLoad()                       { return file()->getBoolValue ("speakKeyOnLoad", true); }
void setSpeakKeyOnLoad (bool on)            { grava ("speakKeyOnLoad", on); file()->saveIfNeeded(); }
int keyFormat()
{
    if (! file()->containsKey ("keyFormat"))
        return speakKeyOnLoad() ? 4 : 0;

    return juce::jlimit (0, 4, file()->getIntValue ("keyFormat", 4));
}
void setKeyFormat (int f)                   { grava ("keyFormat", juce::jlimit (0, 4, f)); file()->saveIfNeeded(); }
void forgetKeyFormat()                      { file()->removeValue ("keyFormat"); file()->saveIfNeeded(); }
bool speakYearOnLoad()                      { return file()->getBoolValue ("speakYearOnLoad", false); }
void setSpeakYearOnLoad (bool on)           { grava ("speakYearOnLoad", on); file()->saveIfNeeded(); }
bool keyLockOnStart()                       { return file()->getBoolValue ("keyLockOnStart", false); }
void setKeyLockOnStart (bool on)            { grava ("keyLockOnStart", on); file()->saveIfNeeded(); }
bool nvdaVoiceInPhones()                    { return file()->getBoolValue ("nvdaVoiceInPhones", false); }
void setNvdaVoiceInPhones (bool on)         { grava ("nvdaVoiceInPhones", on); file()->saveIfNeeded(); }
static int knobDropValido (int p)           { return juce::jlimit (0, 95, (p / 5) * 5); }
int nvdaVoiceKnobDrop()                     { return knobDropValido (file()->getIntValue ("nvdaVoiceKnobDrop", 80)); }
void setNvdaVoiceKnobDrop (int p)           { grava ("nvdaVoiceKnobDrop", knobDropValido (p)); file()->saveIfNeeded(); }
bool speakDurationOnLoad()                  { return file()->getBoolValue ("speakDurationOnLoad", true); }
void setSpeakDurationOnLoad (bool on)       { grava ("speakDurationOnLoad", on); file()->saveIfNeeded(); }
bool speakLoopInOut()                       { return file()->getBoolValue ("speakLoopInOut", true); }
void setSpeakLoopInOut (bool on)            { grava ("speakLoopInOut", on); file()->saveIfNeeded(); }

int crossfaderCurve()                       { return juce::jlimit (0, 3, file()->getIntValue ("crossfaderCurve", 1)); }
void setCrossfaderCurve (int c)             { grava ("crossfaderCurve", c); file()->saveIfNeeded(); }
int eqRange()                               { return juce::jlimit (0, 1, file()->getIntValue ("eqRange", 0)); }
void setEqRange (int v)                     { grava ("eqRange", juce::jlimit (0, 1, v)); file()->saveIfNeeded(); }
bool vinylMode()                            { return file()->getBoolValue ("vinylMode", true); }
void setVinylMode (bool on)                 { grava ("vinylMode", on); file()->saveIfNeeded(); vinylDeck[0] = vinylDeck[1] = on ? 1 : 0; }
bool vinylModeDeck (int d)
{
    const int v = vinylDeck[juce::jlimit (0, 1, d)].load();
    return v < 0 ? vinylMode() : v > 0;
}
void setVinylModeDeck (int d, bool on)      { vinylDeck[juce::jlimit (0, 1, d)] = on ? 1 : 0; }
bool jogBackspin()                          { return file()->getBoolValue ("jogBackspin", true); }
void setJogBackspin (bool on)               { grava ("jogBackspin", on); file()->saveIfNeeded(); }
int stopEffectEcho()                        { return juce::jlimit (0, 2, file()->getIntValue ("stopEffectEcho", 0)); }
void setStopEffectEcho (int v)              { grava ("stopEffectEcho", juce::jlimit (0, 2, v)); file()->saveIfNeeded(); }
bool speakJogPosition()                     { return file()->getBoolValue ("speakJogPosition", true); }
void setSpeakJogPosition (bool on)          { grava ("speakJogPosition", on); file()->saveIfNeeded(); }
bool autoGain()                             { return file()->getBoolValue ("autoGain", true); }
void setAutoGain (bool on)                  { grava ("autoGain", on); file()->saveIfNeeded(); }
int masterLevelDb()                         { return juce::jlimit (-12, 0, file()->getIntValue ("masterLevelDb", -3)); }
void setMasterLevelDb (int db)              { grava ("masterLevelDb", db); file()->saveIfNeeded(); }
bool speakTempoBpm()                        { return file()->getBoolValue ("speakTempoBpm", true); }
void setSpeakTempoBpm (bool on)             { grava ("speakTempoBpm", on); file()->saveIfNeeded(); }
bool stopLoopMidi()                         { return file()->getBoolValue ("stopLoopMidi", false); }
void setStopLoopMidi (bool on)              { grava ("stopLoopMidi", on); file()->saveIfNeeded(); }
int interfaceSize()                         { return juce::jlimit (0, 4, file()->getIntValue ("interfaceSize", 0)); }
bool drawWithCpu()                          { return file()->getBoolValue ("drawWithCpu", false); }
void setDrawWithCpu (bool on)               { grava ("drawWithCpu", on); file()->saveIfNeeded(); }
void setInterfaceSize (int v)               { grava ("interfaceSize", juce::jlimit (0, 4, v)); file()->saveIfNeeded(); }
bool startAtSound()                         { return file()->getBoolValue ("startAtSound", true); }
void setStartAtSound (bool on)              { grava ("startAtSound", on); file()->saveIfNeeded(); }

bool controllerTempoInverted()              { return file()->getBoolValue ("controllerTempoInverted", false); }
void setControllerTempoInverted (bool on)   { grava ("controllerTempoInverted", on); file()->saveIfNeeded(); }

juce::String samplerLoops()                 { return file()->getValue ("samplerLoops"); }
void setSamplerLoops (const juce::String& v){ grava ("samplerLoops", v); file()->saveIfNeeded(); }
juce::String samplerSyncs()                 { return file()->getValue ("samplerSyncs"); }
void setSamplerSyncs (const juce::String& v){ grava ("samplerSyncs", v); file()->saveIfNeeded(); }
juce::String samplerBundledInstalled()      { return file()->getValue ("samplerBundledInstalled"); }
void setSamplerBundledInstalled (const juce::String& v) { grava ("samplerBundledInstalled", v); file()->saveIfNeeded(); }
juce::File samplesFolder()
{
    const auto path = file()->getValue ("samplesFolder");
    return path.isNotEmpty() ? juce::File (path)
                             : juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Samples");
}
void setSamplesFolder (const juce::File& f) { grava ("samplesFolder", f == juce::File() ? juce::String() : f.getFullPathName()); file()->saveIfNeeded(); }
juce::String samplesAdopted()               { return file()->getValue ("samplesAdopted"); }
void setSamplesAdopted (const juce::String& v) { grava ("samplesAdopted", v); file()->saveIfNeeded(); }
int samplerMode()                           { return juce::jlimit (0, 3, file()->getIntValue ("samplerMode", 0)); }
int samplerGroupMode (int g)                { return juce::jlimit (0, 3, file()->getIntValue ("samplerGroupMode" + juce::String (g), samplerMode())); }
void setSamplerGroupMode (int g, int m)     { grava ("samplerGroupMode" + juce::String (g), m); file()->saveIfNeeded(); }
float samplerGroupVolume (int g)            { return (float) juce::jlimit (0.0, 1.0, file()->getDoubleValue ("samplerGroupVolume" + juce::String (g), 1.0)); }
void setSamplerGroupVolume (int g, float v) { grava ("samplerGroupVolume" + juce::String (g), v); file()->saveIfNeeded(); }
int samplerGroupChoke (int g)               { return juce::jlimit (0, 2, file()->getIntValue ("samplerGroupChoke" + juce::String (g), 0)); }
void setSamplerGroupChoke (int g, int c)    { grava ("samplerGroupChoke" + juce::String (g), c); file()->saveIfNeeded(); }
juce::String samplerChokes()                { return file()->getValue ("samplerChokes"); }
void setSamplerChokes (const juce::String& v) { grava ("samplerChokes", v); file()->saveIfNeeded(); }
bool samplerSixteenPads()                   { return file()->getBoolValue ("samplerSixteenPads", true); }
void setSamplerSixteenPads (bool on)        { grava ("samplerSixteenPads", on); file()->saveIfNeeded(); }
void setSamplerMode (int m)                 { grava ("samplerMode", m); file()->saveIfNeeded(); }
bool samplerQuantize()                      { return file()->getBoolValue ("samplerQuantize", false); }
void setSamplerQuantize (bool on)           { grava ("samplerQuantize", on); file()->saveIfNeeded(); }
juce::String samplerPads()                  { return file()->getValue ("samplerPads"); }
void setSamplerPads (const juce::String& v) { grava ("samplerPads", v); file()->saveIfNeeded(); }
float samplerVolume()                       { return (float) file()->getDoubleValue ("samplerVolume", 0.8); }
void setSamplerVolume (float v)             { grava ("samplerVolume", v); }

int masterPair()            { return juce::jlimit (0, 15, file()->getIntValue ("masterPair", 0)); }
int phonesPair()            { return juce::jlimit (0, 15, file()->getIntValue ("phonesPair", 1)); }
void setMasterPair (int p)  { grava ("masterPair", p); masterLive.store (p); }
void setPhonesPair (int p)  { grava ("phonesPair", p); phonesLive.store (p); }
int masterPairNow()         { return masterLive.load(); }
bool masterMono()           { return file()->getBoolValue ("masterMono", false); }
void setMasterMono (bool on){ grava ("masterMono", on); file()->saveIfNeeded(); monoLive.store (on); }
bool masterMonoNow()        { return monoLive.load(); }
bool micEnabled()           { return file()->getBoolValue ("micEnabled", false); }
void setMicEnabled (bool on){ grava ("micEnabled", on); file()->saveIfNeeded(); }
int phonesPairNow()         { return phonesLive.load(); }
}

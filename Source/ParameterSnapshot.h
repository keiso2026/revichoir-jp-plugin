#pragma once
#include <JuceHeader.h>

// Parameter snapshot + user preset file support (shared template
// code - do not rewrite this per plugin).
//
// A ParameterSnapshot is a plain map of parameter ID -> plain value
// for every APVTS parameter EXCEPT the factory preset selector. It is
// used for two things:
//  - the A/B comparison slots (held by the processor, persisted in
//    the DAW state as JSON strings), and
//  - user preset files: one JSON file per preset in
//    userApplicationDataDirectory / "keiso" / JucePlugin_Name /
//    "User Presets" / <sanitised name>.json
//
// The plugin name comes from the JucePlugin_Name macro, so this file
// needs NO per-plugin edits. All functions here run on the message
// thread (or a test thread); nothing is called from the audio thread.
//
// Rename migration (v1.0.4): this plugin was renamed from
// "ReviChoir" to "ReviChoir JP" beside the English edition, which
// moves the preset folder. Presets saved under the old folder are
// still listed and loaded (the new folder wins on a name clash),
// saving writes to the new folder and removes the same-named old
// file, and deleting removes both copies so a deleted preset does
// not come back.
namespace keisoplug
{

struct ParameterSnapshot
{
    bool initialised = false;
    std::map<juce::String, float> values;

    bool operator== (const ParameterSnapshot& other) const
    {
        return initialised == other.initialised && values == other.values;
    }
    bool operator!= (const ParameterSnapshot& other) const { return ! (*this == other); }
};

// --- Serialisation (JSON) -------------------------------------------------

inline juce::var snapshotToVar (const ParameterSnapshot& snapshot)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty ("initialised", snapshot.initialised);
    auto* vals = new juce::DynamicObject();
    for (const auto& [id, value] : snapshot.values)
        vals->setProperty (juce::Identifier (id), value);
    obj->setProperty ("values", juce::var (vals));
    return juce::var (obj);
}

inline ParameterSnapshot snapshotFromVar (const juce::var& v)
{
    ParameterSnapshot snapshot;
    if (auto* obj = v.getDynamicObject())
    {
        snapshot.initialised = (bool) obj->getProperty ("initialised");
        if (auto* vals = obj->getProperty ("values").getDynamicObject())
        {
            for (const auto& prop : vals->getProperties())
                snapshot.values[prop.name.toString()] = (float) prop.value;
        }
    }
    return snapshot;
}

inline juce::String snapshotToJSONString (const ParameterSnapshot& snapshot)
{
    return juce::JSON::toString (snapshotToVar (snapshot), true);
}

inline ParameterSnapshot snapshotFromJSONString (const juce::String& text)
{
    if (text.isEmpty())
        return {};
    return snapshotFromVar (juce::JSON::parse (text));
}

// --- User preset files ----------------------------------------------------

inline juce::File getUserPresetDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
             .getChildFile ("keiso")
             .getChildFile (JucePlugin_Name)
             .getChildFile ("User Presets");
}

// Pre-rename folder (v1.0.3 and earlier). Read-only fallback; see
// the migration note at the top of this file.
inline juce::File getLegacyUserPresetDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
             .getChildFile ("keiso")
             .getChildFile ("ReviChoir")
             .getChildFile ("User Presets");
}

// Keep the file name safe on every OS while leaving ordinary names
// (including Japanese) readable: strip path separators and control
// characters, collapse leading/trailing dots and spaces.
inline juce::String sanitiseUserPresetName (const juce::String& rawName)
{
    auto name = rawName.trim();
    name = name.replaceCharacters ("/\\:*?\"<>|", "---------");
    juce::String cleaned;
    for (auto c : name)
        if (c >= 32 && c != 127)
            cleaned += c;
    while (cleaned.startsWithChar ('.') || cleaned.startsWithChar (' '))
        cleaned = cleaned.substring (1);
    while (cleaned.endsWithChar ('.') || cleaned.endsWithChar (' '))
        cleaned = cleaned.dropLastCharacters (1);
    return cleaned;
}

inline juce::File getUserPresetFile (const juce::String& name)
{
    return getUserPresetDirectory().getChildFile (sanitiseUserPresetName (name) + ".json");
}

inline juce::File getLegacyUserPresetFile (const juce::String& name)
{
    return getLegacyUserPresetDirectory().getChildFile (sanitiseUserPresetName (name) + ".json");
}

inline juce::StringArray listUserPresetNames()
{
    juce::StringArray names;
    for (const auto& dir : { getUserPresetDirectory(), getLegacyUserPresetDirectory() })
    {
        if (dir.isDirectory())
        {
            for (const auto& file : dir.findChildFiles (juce::File::findFiles, false, "*.json"))
                names.addIfNotAlreadyThere (file.getFileNameWithoutExtension());
        }
    }
    names.sortNatural();
    return names;
}

inline bool userPresetExists (const juce::String& name)
{
    return getUserPresetFile (name).existsAsFile()
        || getLegacyUserPresetFile (name).existsAsFile();
}

// Format tag written into each preset file: the plugin name with
// spaces removed + "UserPreset".
inline juce::String getUserPresetFormatTag()
{
    return juce::String (JucePlugin_Name).replace (" ", "") + "UserPreset";
}

inline bool saveUserPreset (const juce::String& name, const ParameterSnapshot& snapshot)
{
    const auto cleanName = sanitiseUserPresetName (name);
    if (cleanName.isEmpty() || ! snapshot.initialised)
        return false;

    auto* root = new juce::DynamicObject();
    root->setProperty ("format", getUserPresetFormatTag());
    root->setProperty ("version", 1);
    root->setProperty ("name", cleanName);
    root->setProperty ("snapshot", snapshotToVar (snapshot));
    const auto text = juce::JSON::toString (juce::var (root));

    const auto file = getUserPresetFile (cleanName);
    if (file.getParentDirectory().createDirectory().failed())
        return false;
    if (! file.replaceWithText (text))
        return false;
    // Complete the rename migration for this name: the stale
    // pre-rename copy must not shadow or resurrect the preset.
    getLegacyUserPresetFile (cleanName).deleteFile();
    return true;
}

inline bool loadUserPreset (const juce::String& name, ParameterSnapshot& outSnapshot)
{
    auto file = getUserPresetFile (name);
    if (! file.existsAsFile())
        file = getLegacyUserPresetFile (name); // pre-rename folder
    if (! file.existsAsFile())
        return false;
    const auto parsed = juce::JSON::parse (file.loadFileAsString());
    if (auto* obj = parsed.getDynamicObject())
    {
        if (! obj->hasProperty ("snapshot"))
            return false;
        outSnapshot = snapshotFromVar (obj->getProperty ("snapshot"));
        return outSnapshot.initialised;
    }
    return false;
}

inline bool deleteUserPreset (const juce::String& name)
{
    // Remove both the current and the pre-rename copy, otherwise a
    // legacy file would make the deleted preset reappear.
    const auto current = getUserPresetFile (name);
    const auto legacy = getLegacyUserPresetFile (name);
    const bool removedCurrent = current.existsAsFile() && current.deleteFile();
    const bool removedLegacy = legacy.existsAsFile() && legacy.deleteFile();
    return removedCurrent || removedLegacy;
}

} // namespace keisoplug

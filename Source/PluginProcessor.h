#pragma once
#include <JuceHeader.h>
#include <array>
#include "ParameterSnapshot.h"
#include "PluginDSP.h"

// ReviChoir JP processor. Instrument (VSTi): no ON checkbox / bypass,
// no Mix (standing instrument rule). Output is excluded from
// factory presets, user presets and A/B snapshots: snapshot
// capture/apply only touches the explicit ID list in the .cpp, so
// an "output" entry in an older snapshot file would be ignored.
// Program change: the audio thread only records the number, the
// message thread applies it (AsyncUpdater).
class ReviChoirAudioProcessor final : public juce::AudioProcessor,
                                      private juce::AsyncUpdater
{
public:
    ReviChoirAudioProcessor();
    ~ReviChoirAudioProcessor() override;
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.3; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;
    juce::AudioProcessorValueTreeState& getValueTreeState() { return apvts; }

    keisoplug::ParameterSnapshot captureParameterSnapshot();
    void applyParameterSnapshot (const keisoplug::ParameterSnapshot& snapshot);
    int getActiveABSlot() const { return activeABSlot; }
    void setActiveABSlot (int slot);
    void copyABSlotAToB();
    const keisoplug::ParameterSnapshot& getABSlot (int slot) const { return slot == 1 ? abSlotB : abSlotA; }
    juce::StringArray getUserPresetNames() const { return keisoplug::listUserPresetNames(); }
    bool userPresetExists (const juce::String& name) const { return keisoplug::userPresetExists (name); }
    bool saveUserPreset (const juce::String& name);
    bool loadUserPreset (const juce::String& name);
    bool deleteUserPreset (const juce::String& name);
    // Editor preset-menu re-selection: choosing the already-current
    // factory preset must re-apply it (template pattern; the editor
    // half is a plain button trigger + the editor's own PopupMenu).
    void requestPresetReapply (int index) { pendingPresetReapply.store (index); }
    // Preset-modified indicator (v1.0.2, shared template /
    // ReviModal pattern): the editor appends " *" to the preset
    // name while the current settings differ from the loaded
    // preset. The reference getters return the values that
    // preset sets (Output and the preset selector are never
    // part of a reference), and currentSettingsMatchReference()
    // compares live parameters against such a reference in
    // normalised (0..1) space with a small tolerance.
    // Message-thread / editor use only.
    keisoplug::ParameterSnapshot getFactoryPresetReference (int index) const;
    bool getUserPresetReference (const juce::String& name,
                                 keisoplug::ParameterSnapshot& outReference) const;
    bool currentSettingsMatchReference (const keisoplug::ParameterSnapshot& reference) const;
    // Applies a program change recorded by processBlock. Called on
    // the message thread via AsyncUpdater; public for the tests.
    void applyPendingProgramChange();
    // Display name of the loaded user preset ("" = factory preset).
    // presetDisplayVersion bumps whenever it changes so the editor
    // timer can sync after a program change.
    juce::String getCurrentUserPresetName() const { return currentUserPresetName; }
    int getPresetDisplayVersion() const { return presetDisplayVersion.load(); }
    void clearCurrentUserPresetName()
    {
        if (currentUserPresetName.isNotEmpty())
        {
            currentUserPresetName.clear();
            presetDisplayVersion.fetch_add (1);
        }
    }

    // Syllable selection, shared by MIDI selectors and GUI buttons.
    void selectConsonant (keisoplug::Cons c) { dsp.selectConsonant (c); }
    void selectVowel (int v) { dsp.selectVowel (v); }
    void togglePalatal() { dsp.togglePalatal(); }
    void selectSpecial (keisoplug::Special s) { dsp.selectSpecial (s); }
    keisoplug::Cons getSelectedCons() const { return dsp.getSelectedCons(); }
    int getSelectedVowel() const { return dsp.getSelectedVowel(); }
    bool getPalatalPending() const { return dsp.getPalatalPending(); }
    keisoplug::Special getSelectedSpecial() const { return dsp.getSelectedSpecial(); }
    juce::String getSyllableRomaji() const { return dsp.getSyllableRomaji(); }
    void panic() { panicRequested.store (true); }

    // Test introspection (not used by the editor).
    int getDebugArticulationCount() const { return dsp.getArticulationCount(); }
    int getDebugActiveVoiceCount() const { return dsp.getActiveVoiceCount(); }
    int getDebugActiveGrainCount() const { return dsp.getActiveGrainCount(); }
    std::uint64_t getDebugGrainLaunchCount() const { return dsp.getGrainLaunchCount(); }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    static const juce::StringArray& factoryPresetNames();
    // Parameter IDs (identifiers: never change after shipping).
    static constexpr const char* engineParameterID = "engine";
    static constexpr const char* formantParameterID = "formant";
    static constexpr const char* bandwidthParameterID = "bandwidth";
    static constexpr const char* grainParameterID = "grain";
    static constexpr const char* brightnessParameterID = "brightness";
    static constexpr const char* breathParameterID = "breath";
    static constexpr const char* consonantLevelParameterID = "consonantLevel";
    static constexpr const char* consonantTimeParameterID = "consonantTime";
    static constexpr const char* glideParameterID = "glide";
    static constexpr const char* voicesParameterID = "voices";
    static constexpr const char* detuneParameterID = "detune";
    static constexpr const char* widthParameterID = "width";
    static constexpr const char* vibratoRateParameterID = "vibratoRate";
    static constexpr const char* vibratoDepthParameterID = "vibratoDepth";
    static constexpr const char* velSensParameterID = "velSens";
    static constexpr const char* outputParameterID = "output";
    static constexpr const char* presetParameterID = "preset";

private:
    void handleAsyncUpdate() override { applyPendingProgramChange(); }
    void applyPresetIfChanged();
    void applyFactoryPreset (int index);
    void setParameterValue (const char* parameterID, float plainValue);
    keisoplug::ChoirParams readChoirParams();
    void handleMidiMessage (const juce::MidiMessage& msg);

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float>* presetParameter = nullptr;
    int lastPreset = -1;
    std::atomic<int> pendingPresetReapply { -1 };
    std::atomic<int> pendingProgram { -1 };
    std::atomic<bool> panicRequested { false };
    keisoplug::ParameterSnapshot abSlotA, abSlotB;
    int activeABSlot = 0;
    juce::String currentUserPresetName;
    std::atomic<int> presetDisplayVersion { 0 };
    double currentSampleRate = 44100.0;
    keisoplug::PluginDSP dsp;
    // Cached parameter pointers (v1.0.3): readChoirParams() runs
    // per block and per MIDI event, and CC handling per CC event;
    // APVTS string lookups there are wasted audio-thread work.
    // Order matches snapIDs in the .cpp, then Output.
    std::array<std::atomic<float>*, 16> rawParams {};
    // CC number -> parameter (nullptr = unassigned). Filled in
    // the constructor; see the CC table in SPEC 3.1 / README.
    std::array<juce::RangedAudioParameter*, 128> ccParams {};
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReviChoirAudioProcessor)
};

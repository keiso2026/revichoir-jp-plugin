#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

// ReviChoir JP processor (SPEC.md). Common template machinery (user
// presets, A/B, preset re-selection) with instrument adaptations:
// no bypass/Mix, Output excluded from snapshots, MIDI selector
// mapping identical to the companion beeper voice instrument
// (SPEC 3.1), program change and MIDI CC assignments
// (CC1/CC11/CC74 plus CC20-30, SPEC 3.1 table).

ReviChoirAudioProcessor::ReviChoirAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createParameterLayout())
{
    presetParameter = apvts.getRawParameterValue (presetParameterID);
    const char* const rawIDs[16] = {
        engineParameterID, formantParameterID, bandwidthParameterID,
        grainParameterID, brightnessParameterID, breathParameterID,
        consonantLevelParameterID, consonantTimeParameterID,
        glideParameterID, voicesParameterID, detuneParameterID,
        widthParameterID, vibratoRateParameterID,
        vibratoDepthParameterID, velSensParameterID, outputParameterID
    };
    for (int i = 0; i < 16; ++i)
        rawParams[(size_t) i] = apvts.getRawParameterValue (rawIDs[i]);
    // MIDI CC assignments (v1.0.3, SPEC 3.1). CC20-30 are
    // undefined in the MIDI spec (general purpose), so they do
    // not collide with sustain (64), all-notes-off (120/123) or
    // other standard uses; the contiguous block is easy to set
    // up as DAW automation lanes. CC74 keeps its v1.0.0 role.
    // Engine and Voices are latched at note start, so they are
    // deliberately not assigned: a CC would only take effect on
    // the next note, which reads as a malfunction while playing.
    const struct { int cc; const char* id; } ccTable[] = {
        { 20, bandwidthParameterID },      // 50..200 %
        { 21, grainParameterID },          // 0..100
        { 22, brightnessParameterID },     // 0..100
        { 23, breathParameterID },         // 0..100 %
        { 24, consonantLevelParameterID }, // -24..+12 dB
        { 25, consonantTimeParameterID },  // 50..200 %
        { 26, glideParameterID },          // 0..300 ms
        { 27, detuneParameterID },         // 0..30 cents
        { 28, widthParameterID },          // 0..100
        { 29, vibratoRateParameterID },    // 3..8 Hz
        { 30, velSensParameterID },        // 0..100
        { 74, formantParameterID },        // -50..+50 %
    };
    for (const auto& e : ccTable)
        ccParams[(size_t) e.cc] = apvts.getParameter (e.id);
}
ReviChoirAudioProcessor::~ReviChoirAudioProcessor() = default;

const juce::StringArray& ReviChoirAudioProcessor::factoryPresetNames()
{
    // Display names carry the 1-based number matching program
    // change + 1 (PC 0 = "001: FOF Choir"). 001 is the power-on
    // default (SPEC section 5).
    static const juce::StringArray names {
        "001: FOF Choir", "002: Soprano Solo", "003: Cathedral Choir",
        "004: VOSIM Choir", "005: VOSIM Organ Voice", "006: PAF Choir",
        "007: PAF Solo", "008: Child Choir", "009: Deep Choir",
        "010: Whisper Choir", "011: Bright Choir", "012: Dark Choir",
        "013: Vibrato Choir", "014: Grain Texture"
    };
    return names;
}

juce::AudioProcessorValueTreeState::ParameterLayout
ReviChoirAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    auto pct = juce::AudioParameterFloatAttributes().withLabel ("%")
        .withStringFromValueFunction ([] (float v, int) { return juce::String ((int) std::lround (v)) + " %"; });
    auto signedPct = juce::AudioParameterFloatAttributes().withLabel ("%")
        .withStringFromValueFunction ([] (float v, int)
        {
            return (v > 0 ? "+" : "") + juce::String ((int) std::lround (v)) + " %";
        });
    auto db = juce::AudioParameterFloatAttributes().withLabel ("dB")
        .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1) + " dB"; });
    auto plain = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction ([] (float v, int) { return juce::String ((int) std::lround (v)); });
    auto cents = juce::AudioParameterFloatAttributes().withLabel ("cents")
        .withStringFromValueFunction ([] (float v, int) { return juce::String ((int) std::lround (v)) + " cents"; });

    // Parameter defaults are the 001 FOF Choir values, so a fresh
    // instance, double-click reset and the displayed preset agree.
    // Order follows the signal flow (SPEC section 4).
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { engineParameterID, 1 }, "Engine",
        juce::StringArray { "FOF", "VOSIM", "PAF" }, 0));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { formantParameterID, 1 }, "Formant",
        juce::NormalisableRange<float> (-50.0f, 50.0f, 0.5f), 0.0f, signedPct));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { bandwidthParameterID, 1 }, "Bandwidth",
        juce::NormalisableRange<float> (50.0f, 200.0f, 1.0f), 100.0f, pct));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { grainParameterID, 1 }, "Grain",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 50.0f, plain));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { brightnessParameterID, 1 }, "Brightness",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 50.0f, plain));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { breathParameterID, 1 }, "Breath",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 20.0f, pct));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { consonantLevelParameterID, 1 }, "Consonant Level",
        juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f, db));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { consonantTimeParameterID, 1 }, "Consonant Time",
        juce::NormalisableRange<float> (50.0f, 200.0f, 1.0f), 100.0f, pct));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { glideParameterID, 1 }, "Glide",
        juce::NormalisableRange<float> (0.0f, 300.0f, 1.0f), 60.0f,
        juce::AudioParameterFloatAttributes().withLabel ("ms")
            .withStringFromValueFunction ([] (float v, int) { return juce::String ((int) std::lround (v)) + " ms"; })));
    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { voicesParameterID, 1 }, "Voices", 1, 4, 3));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { detuneParameterID, 1 }, "Detune",
        juce::NormalisableRange<float> (0.0f, 30.0f, 0.5f), 12.0f, cents));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { widthParameterID, 1 }, "Width",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 60.0f, plain));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { vibratoRateParameterID, 1 }, "Vibrato Rate",
        juce::NormalisableRange<float> (3.0f, 8.0f, 0.05f), 5.5f,
        juce::AudioParameterFloatAttributes().withLabel ("Hz")
            .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 2) + " Hz"; })));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { vibratoDepthParameterID, 1 }, "Vibrato Depth",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 25.0f, cents));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { velSensParameterID, 1 }, "Vel Sens",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 70.0f, plain));
    // Output: excluded from presets/A/B (see header). Bottom-right
    // in the GUI (standing rule).
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { outputParameterID, 1 }, "Output",
        juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f, db));
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { presetParameterID, 1 }, "Preset",
        factoryPresetNames(), 0));
    return layout;
}

void ReviChoirAudioProcessor::setParameterValue (const char* id, float v)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (v));
}

namespace
{
// Parameters captured in A/B snapshots and user presets. Output is
// deliberately NOT in this list: preset changes must not reset the
// output level, and A/B must not mix in a volume difference. A
// snapshot file containing an "output" entry has it ignored,
// because apply only reads the IDs below. Output is still
// saved/restored as part of the DAW project state (whole APVTS).
const char* const snapIDs[] = {
    ReviChoirAudioProcessor::engineParameterID,
    ReviChoirAudioProcessor::formantParameterID,
    ReviChoirAudioProcessor::bandwidthParameterID,
    ReviChoirAudioProcessor::grainParameterID,
    ReviChoirAudioProcessor::brightnessParameterID,
    ReviChoirAudioProcessor::breathParameterID,
    ReviChoirAudioProcessor::consonantLevelParameterID,
    ReviChoirAudioProcessor::consonantTimeParameterID,
    ReviChoirAudioProcessor::glideParameterID,
    ReviChoirAudioProcessor::voicesParameterID,
    ReviChoirAudioProcessor::detuneParameterID,
    ReviChoirAudioProcessor::widthParameterID,
    ReviChoirAudioProcessor::vibratoRateParameterID,
    ReviChoirAudioProcessor::vibratoDepthParameterID,
    ReviChoirAudioProcessor::velSensParameterID
};
} // namespace

keisoplug::ParameterSnapshot ReviChoirAudioProcessor::captureParameterSnapshot()
{
    keisoplug::ParameterSnapshot s;
    s.initialised = true;
    for (auto* id : snapIDs)
        if (auto* r = apvts.getRawParameterValue (id))
            s.values[id] = r->load();
    return s;
}

void ReviChoirAudioProcessor::applyParameterSnapshot (const keisoplug::ParameterSnapshot& s)
{
    if (! s.initialised)
        return;
    for (auto* id : snapIDs)
    {
        auto it = s.values.find (id);
        if (it != s.values.end())
            setParameterValue (id, it->second);
    }
}

void ReviChoirAudioProcessor::setActiveABSlot (int slot)
{
    slot = juce::jlimit (0, 1, slot);
    if (slot == activeABSlot)
        return;
    auto cur = captureParameterSnapshot();
    (activeABSlot == 0 ? abSlotA : abSlotB) = cur;
    activeABSlot = slot;
    auto& incoming = (slot == 0 ? abSlotA : abSlotB);
    if (! incoming.initialised)
        incoming = cur;
    else
        applyParameterSnapshot (incoming);
}

void ReviChoirAudioProcessor::copyABSlotAToB()
{
    if (activeABSlot == 0 || ! abSlotA.initialised)
        abSlotA = captureParameterSnapshot();
    abSlotB = abSlotA;
}

bool ReviChoirAudioProcessor::saveUserPreset (const juce::String& name)
{
    if (! keisoplug::saveUserPreset (name, captureParameterSnapshot()))
        return false;
    currentUserPresetName = keisoplug::sanitiseUserPresetName (name);
    presetDisplayVersion.fetch_add (1);
    return true;
}

bool ReviChoirAudioProcessor::loadUserPreset (const juce::String& name)
{
    keisoplug::ParameterSnapshot s;
    if (! keisoplug::loadUserPreset (name, s))
        return false;
    applyParameterSnapshot (s);
    currentUserPresetName = keisoplug::sanitiseUserPresetName (name);
    presetDisplayVersion.fetch_add (1);
    return true;
}

bool ReviChoirAudioProcessor::deleteUserPreset (const juce::String& name)
{
    const bool ok = keisoplug::deleteUserPreset (name);
    if (ok && currentUserPresetName == keisoplug::sanitiseUserPresetName (name))
        clearCurrentUserPresetName();
    return ok;
}

void ReviChoirAudioProcessor::applyPresetIfChanged()
{
    const int p = (int) presetParameter->load();
    if (lastPreset < 0)
    {
        lastPreset = p;
        pendingPresetReapply.exchange (-1);
        return;
    }
    // Explicit re-apply of the current preset (editor menu
    // re-selection / program change): applies even though the
    // preset parameter value itself did not change. A request for
    // any other index is stale and dropped.
    const bool reapply = pendingPresetReapply.exchange (-1) == p;
    if (p == lastPreset && ! reapply)
        return;
    lastPreset = p;
    applyFactoryPreset (p);
}

namespace
{
// Factory preset values in snapIDs order (SPEC section 5: every
// preset sets ALL fifteen sound parameters, Engine included;
// Output and the selected syllable are never touched). One
// table feeds both applyFactoryPreset() and the preset-modified
// reference, so the " *" indicator can never disagree with
// what applying the preset does.
struct FactoryPresetValues
{
    float engine, formant, bandwidth, grain, brightness, breath,
          consLevel, consTime, glide, voices, detune, width,
          vibRate, vibDepth, velSens;
};
//        eng form  bw grain bright breath consL consT glide voi det width vibR  vibD velS
const FactoryPresetValues factoryPresets[14] = {
    { 0,   0, 100, 50, 50, 20,  0, 100, 60, 3, 12, 60, 5.5f, 25, 70 }, // 001 FOF Choir (default)
    { 0,  10,  90, 55, 60, 15,  0, 100, 80, 1,  0, 20, 5.8f, 45, 80 }, // 002 Soprano Solo
    { 0,  -5, 110, 40, 45, 35, -2, 110, 90, 4, 18, 90, 5.2f, 30, 60 }, // 003 Cathedral Choir
    { 1,   0, 100, 50, 50, 15,  0, 100, 60, 3, 12, 60, 5.5f, 25, 70 }, // 004 VOSIM Choir
    { 1,  -5,  80, 65, 55,  5, -6,  90, 40, 2,  6, 40, 5.5f, 10, 60 }, // 005 VOSIM Organ Voice
    { 2,   0, 100, 50, 55, 20,  0, 100, 60, 3, 12, 60, 5.5f, 25, 70 }, // 006 PAF Choir
    { 2,   8,  90, 60, 65, 12,  0, 100, 70, 1,  0, 20, 5.8f, 40, 80 }, // 007 PAF Solo
    { 0,  35, 100, 55, 65, 25,  2, 100, 50, 3, 14, 60, 6.0f, 30, 70 }, // 008 Child Choir
    { 0, -30, 110, 45, 35, 12, -2, 110, 80, 3, 10, 55, 5.0f, 20, 70 }, // 009 Deep Choir
    { 0,   5, 120, 35, 40, 85, -4, 110, 70, 3, 12, 70, 5.5f, 15, 60 }, // 010 Whisper Choir
    { 0,  12,  90, 80, 90, 18,  2,  95, 50, 3, 12, 65, 5.6f, 25, 75 }, // 011 Bright Choir
    { 0, -12, 150, 30, 20, 15, -3, 110, 80, 4, 14, 70, 5.2f, 25, 65 }, // 012 Dark Choir
    { 0,   0, 100, 50, 55, 20,  0, 100, 70, 4, 20, 75, 6.2f, 70, 70 }, // 013 Vibrato Choir
    { 0,   0,  50, 100, 70, 25, -6,  90, 30, 2, 24, 80, 4.5f, 35, 60 }, // 014 Grain Texture
};
} // namespace

void ReviChoirAudioProcessor::applyFactoryPreset (int index)
{
    const auto& pr = factoryPresets[juce::jlimit (0, 13, index)];
    const float values[15] = { pr.engine, pr.formant, pr.bandwidth,
        pr.grain, pr.brightness, pr.breath, pr.consLevel, pr.consTime,
        pr.glide, pr.voices, pr.detune, pr.width, pr.vibRate,
        pr.vibDepth, pr.velSens };
    for (int i = 0; i < 15; ++i)
        setParameterValue (snapIDs[i], values[i]);
}

keisoplug::ParameterSnapshot
ReviChoirAudioProcessor::getFactoryPresetReference (int index) const
{
    keisoplug::ParameterSnapshot s;
    s.initialised = true;
    const auto& pr = factoryPresets[juce::jlimit (0, 13, index)];
    const float values[15] = { pr.engine, pr.formant, pr.bandwidth,
        pr.grain, pr.brightness, pr.breath, pr.consLevel, pr.consTime,
        pr.glide, pr.voices, pr.detune, pr.width, pr.vibRate,
        pr.vibDepth, pr.velSens };
    for (int i = 0; i < 15; ++i)
        s.values[snapIDs[i]] = values[i];
    return s;
}

bool ReviChoirAudioProcessor::getUserPresetReference (
    const juce::String& name,
    keisoplug::ParameterSnapshot& outReference) const
{
    return keisoplug::loadUserPreset (name, outReference);
}

bool ReviChoirAudioProcessor::currentSettingsMatchReference (
    const keisoplug::ParameterSnapshot& reference) const
{
    if (! reference.initialised)
        return true;
    for (const auto& [id, value] : reference.values)
    {
        // Output and the preset selector are outside presets, so
        // changing them alone never marks a preset as modified.
        if (id == outputParameterID || id == presetParameterID)
            continue;
        auto* param = apvts.getParameter (id);
        if (param == nullptr)
            continue;
        // Normalised space: one tolerance covers every range;
        // 1e-4 is far below the smallest parameter step yet far
        // above float round-trip error through state restore.
        if (std::abs (param->getValue() - param->convertTo0to1 (value)) > 1.0e-4f)
            return false;
    }
    return true;
}

// MIDI program change -> preset (SPEC 3.1). processBlock (audio
// thread) only records the number and triggers this; the change
// itself happens here on the message thread. PC 0..13 = factory
// presets, PC 14.. = user presets in menu (name-sorted) order.
// Out-of-range PCs are ignored.
void ReviChoirAudioProcessor::applyPendingProgramChange()
{
    const int prog = pendingProgram.exchange (-1);
    const int numFactory = factoryPresetNames().size();
    if (prog < 0)
        return;
    if (prog < numFactory)
    {
        clearCurrentUserPresetName();
        setParameterValue (presetParameterID, (float) prog);
        requestPresetReapply (prog);
        presetDisplayVersion.fetch_add (1);
        return;
    }
    const auto userNames = getUserPresetNames();
    const int userIndex = prog - numFactory;
    if (userIndex < userNames.size())
        loadUserPreset (userNames[userIndex]);
}

keisoplug::ChoirParams ReviChoirAudioProcessor::readChoirParams()
{
    keisoplug::ChoirParams cp;
    auto get = [this] (int i) { return rawParams[(size_t) i]->load(); };
    cp.engine = (int) get (0);
    cp.formantPct = get (1);
    cp.bandwidthPct = get (2);
    cp.grain = get (3);
    cp.brightness = get (4);
    cp.breathPct = get (5);
    cp.consonantLevelDb = get (6);
    cp.consonantTimePct = get (7);
    cp.glideMs = get (8);
    cp.voices = (int) get (9);
    cp.detuneCents = get (10);
    cp.widthPct = get (11);
    cp.vibratoRateHz = get (12);
    cp.vibratoDepthCents = get (13);
    cp.velSensPct = get (14);
    cp.outputDb = get (15);
    return cp;
}

void ReviChoirAudioProcessor::handleMidiMessage (const juce::MidiMessage& msg)
{
    using keisoplug::Cons;
    using keisoplug::Special;
    if (msg.isNoteOn())
    {
        const int note = msg.getNoteNumber();
        if (note >= 48)
        {
            dsp.noteOn (note, msg.getFloatVelocity());
        }
        else if (note >= 36)
        {
            // Second consonant group (SPEC 3.1).
            switch (note - 36)
            {
                case 0: dsp.selectConsonant (Cons::Y); break;  // C
                case 1: dsp.selectConsonant (Cons::R); break;  // C#
                case 2: dsp.selectConsonant (Cons::W); break;  // D
                case 3: dsp.togglePalatal(); break;            // D#
                case 4: dsp.selectSpecial (Special::MoraicN); break;  // E
                case 5: dsp.selectSpecial (Special::SmallTsu); break; // F
                case 6: dsp.selectSpecial (Special::Breath); break;   // F#
                default: break; // G..B reserved
            }
        }
        else if (note >= 24)
        {
            // Main consonant group: white keys = gojuon rows,
            // black keys = voiced/related.
            static const Cons table[12] = {
                Cons::None, Cons::G, Cons::K, Cons::Z, Cons::S, Cons::T,
                Cons::D, Cons::N, Cons::B, Cons::H, Cons::P, Cons::M
            };
            dsp.selectConsonant (table[note - 24]);
        }
        else if (note >= 12)
        {
            // Vowel group: white keys C D E F G = a i u e o.
            switch (note - 12)
            {
                case 0: dsp.selectVowel (0); break;
                case 2: dsp.selectVowel (1); break;
                case 4: dsp.selectVowel (2); break;
                case 5: dsp.selectVowel (3); break;
                case 7: dsp.selectVowel (4); break;
                default: break; // reserved
            }
        }
        // Notes below 12: ignored.
    }
    else if (msg.isNoteOff())
    {
        const int note = msg.getNoteNumber();
        if (note >= 48)
            dsp.noteOff (note);
        // Selector note-offs do nothing (latched selection).
    }
    else if (msg.isPitchWheel())
    {
        const float semis = ((float) msg.getPitchWheelValue() - 8192.0f) / 8192.0f * 2.0f;
        dsp.setPitchBendSemitones (semis);
    }
    else if (msg.isProgramChange())
    {
        pendingProgram.store (msg.getProgramChangeNumber());
        triggerAsyncUpdate();
    }
    else if (msg.isController())
    {
        const int cc = msg.getControllerNumber();
        const int value = msg.getControllerValue();
        switch (cc)
        {
            case 1:  dsp.setModWheel ((float) value / 127.0f); break;
            case 11: dsp.setExpression ((float) value / 127.0f); break;
            case 120: case 123: // all sound off / all notes off
                dsp.panic();
                break;
            default:
                // Assigned CCs (CC20-30, CC74) write the parameter
                // itself, so the GUI knob follows and the preset
                // " *" indicator sees the change, exactly like
                // CC74 did before. All assigned ranges are linear,
                // so the normalised value is value/127. The DSP
                // smooths the sounding-voice parameters (~5 ms),
                // so stepped CCs do not zipper.
                if (auto* param = ccParams[(size_t) cc])
                    param->setValueNotifyingHost ((float) value / 127.0f);
                break;
        }
    }
}

void ReviChoirAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    dsp.setParams (readChoirParams());
    dsp.prepare (sampleRate, samplesPerBlock);
    // Remember the preset that is current at prepare time, so a
    // preset change made before the first processBlock still
    // applies. After a state restore, lastPreset is -1 and the
    // first block only records it, because the APVTS values were
    // restored along with the preset index.
    lastPreset = (int) presetParameter->load();
    setLatencySamples (dsp.getLatencySamples());
}

void ReviChoirAudioProcessor::releaseResources() {}

bool ReviChoirAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono()
        || out == juce::AudioChannelSet::stereo();
}

void ReviChoirAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                            juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    applyPresetIfChanged();
    dsp.setParams (readChoirParams());
    dsp.applyPendingSelectionChanges();
    if (panicRequested.exchange (false))
        dsp.panic();

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples == 0 || numChannels == 0)
        return;

    int pos = 0;
    auto renderRange = [&] (int from, int to)
    {
        for (int n = from; n < to; ++n)
        {
            float l, r;
            dsp.processSampleStereo (l, r);
            buffer.setSample (0, n, l);
            if (numChannels > 1)
                buffer.setSample (1, n, r);
        }
    };

    for (const auto metadata : midiMessages)
    {
        const int at = juce::jlimit (0, numSamples, metadata.samplePosition);
        if (at > pos)
        {
            renderRange (pos, at);
            pos = at;
        }
        handleMidiMessage (metadata.getMessage());
        // A CC in this block should be audible in this block.
        dsp.setParams (readChoirParams());
    }
    renderRange (pos, numSamples);
}

juce::AudioProcessorEditor* ReviChoirAudioProcessor::createEditor()
{
    return new ReviChoirAudioProcessorEditor (*this);
}

void ReviChoirAudioProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto state = apvts.copyState(); state.isValid())
    {
        juce::ValueTree ab ("ABState");
        ab.setProperty ("activeSlot", activeABSlot, nullptr);
        ab.setProperty ("slotA", keisoplug::snapshotToJSONString (abSlotA), nullptr);
        ab.setProperty ("slotB", keisoplug::snapshotToJSONString (abSlotB), nullptr);
        state.addChild (ab, -1, nullptr);
        std::unique_ptr<juce::XmlElement> xml (state.createXml());
        copyXmlToBinary (*xml, dest);
    }
}

void ReviChoirAudioProcessor::setStateInformation (const void* data, int size)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, size));
    if (xml != nullptr && xml->hasTagName (apvts.state.getType()))
    {
        auto tree = juce::ValueTree::fromXml (*xml);
        auto ab = tree.getChildWithName ("ABState");
        abSlotA = {};
        abSlotB = {};
        activeABSlot = 0;
        if (ab.isValid())
        {
            abSlotA = keisoplug::snapshotFromJSONString (ab.getProperty ("slotA", "").toString());
            abSlotB = keisoplug::snapshotFromJSONString (ab.getProperty ("slotB", "").toString());
            activeABSlot = juce::jlimit (0, 1, (int) ab.getProperty ("activeSlot", 0));
        }
        apvts.replaceState (tree);
        lastPreset = -1;
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ReviChoirAudioProcessor();
}

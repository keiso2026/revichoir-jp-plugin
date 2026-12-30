#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

// =====================================================================
// ReviChoir JP DSP core (SPEC.md sections 2-3).
//
// Formant-grain choir: instead of filtering a glottal source, each
// formant is generated directly as a train of short grains launched
// once per pitch period. Three classic engines share one vowel table
// and one syllable-selection interface (the same MIDI mapping as the
// companion beeper voice instrument, so its example MIDIs and the
// score-conversion output drive this instrument unchanged):
//
//   FOF   - decaying sinusoid grains with a raised-cosine attack;
//           decay rate sets the formant bandwidth, attack time sets
//           the skirt width. Grains overlap in a bounded pool.
//   VOSIM - trains of sin^2 pulses whose width is the formant
//           period, decaying pulse by pulse, then silence for the
//           rest of the pitch period. The theoretical mean of each
//           train is subtracted so the output carries no DC.
//   PAF   - a waveshaped pulse (one per pitch period) multiplied
//           by a carrier interpolated between the two harmonics
//           nearest the formant centre, so every formant peaks in
//           phase at the start of the period.
//
// Implementation is written from the published formulas of these
// 1970s-1990s methods; no existing implementation code is copied.
// No recorded material is used anywhere.
//
// Polyphony: 16 pitch notes, each with up to 4 ensemble sub-voices
// (detune / pan / formant / vibrato spread, deterministic pseudo
// random from note number + onset count). The consonant segment is
// a global articulation timeline: the first note after silence
// articulates the syllable, notes added while others are held join
// the current syllable without repeating the consonant, and a
// single overlapping melody note with consonant = none glides
// (legato) instead of re-articulating.
// =====================================================================
namespace keisoplug
{

enum class Engine : int { FOF = 0, VOSIM, PAF };

// Base consonants selectable from MIDI / GUI (SPEC 3.1).
enum class Cons : int
{
    None = 0, K, G, S, Z, T, D, N, H, B, P, M, Y, R, W, Count
};
// Special syllables (override the consonant while selected).
enum class Special : int { None = 0, MoraicN, SmallTsu, Breath };

// Resolved articulation after allophone / palatal rules.
enum class Art : int
{
    None, K, G, S, Sh, Z, J, T, Ch, Ts, D, N, H, F, B, P, M, Y, R, W,
    Ky, Gy, Ny, Hy, My, Ry, By, Py, MoraicN, SmallTsu, Breath
};

inline Art resolveArticulation (Cons cons, bool palatal, int vowel)
{
    // vowel: 0=a 1=i 2=u 3=e 4=o. Allophones first (SPEC 2):
    // s+i=shi, t+i=chi, t+u=tsu, h+u=fu, z+i=ji.
    if (! palatal)
    {
        if (cons == Cons::S && vowel == 1) return Art::Sh;
        if (cons == Cons::T && vowel == 1) return Art::Ch;
        if (cons == Cons::T && vowel == 2) return Art::Ts;
        if (cons == Cons::H && vowel == 2) return Art::F;
        if (cons == Cons::Z && vowel == 1) return Art::J;
    }
    switch (cons)
    {
        case Cons::None: return Art::None;
        case Cons::K: return palatal ? Art::Ky : Art::K;
        case Cons::G: return palatal ? Art::Gy : Art::G;
        case Cons::S: return palatal ? Art::Sh : Art::S;
        case Cons::Z: return palatal ? Art::J  : Art::Z;
        case Cons::T: return palatal ? Art::Ch : Art::T;
        case Cons::D: return palatal ? Art::J  : Art::D;
        case Cons::N: return palatal ? Art::Ny : Art::N;
        case Cons::H: return palatal ? Art::Hy : Art::H;
        case Cons::B: return palatal ? Art::By : Art::B;
        case Cons::P: return palatal ? Art::Py : Art::P;
        case Cons::M: return palatal ? Art::My : Art::M;
        case Cons::Y: return Art::Y;
        case Cons::R: return palatal ? Art::Ry : Art::R;
        case Cons::W: return Art::W;
        case Cons::Count: return Art::None;
        default: return Art::None;
    }
}

inline const char* vowelName (int vowel)
{
    static const char* names[5] = { "a", "i", "u", "e", "o" };
    return names[juce::jlimit (0, 4, vowel)];
}

// Romaji for the GUI syllable display.
inline juce::String syllableRomaji (Cons cons, bool palatal, Special special, int vowel)
{
    if (special == Special::MoraicN)  return "n";
    if (special == Special::SmallTsu) return "(tsu)";
    if (special == Special::Breath)   return juce::String ("(") + vowelName (vowel) + ")";
    const Art art = resolveArticulation (cons, palatal, vowel);
    const char* head = "";
    switch (art)
    {
        case Art::None: head = "";   break;
        case Art::K:  head = "k";  break;  case Art::G:  head = "g";  break;
        case Art::S:  head = "s";  break;  case Art::Sh: head = "sh"; break;
        case Art::Z:  head = "z";  break;  case Art::J:  head = "j";  break;
        case Art::T:  head = "t";  break;  case Art::Ch: head = "ch"; break;
        case Art::Ts: head = "ts"; break;  case Art::D:  head = "d";  break;
        case Art::N:  head = "n";  break;  case Art::H:  head = "h";  break;
        case Art::F:  head = "f";  break;  case Art::B:  head = "b";  break;
        case Art::P:  head = "p";  break;  case Art::M:  head = "m";  break;
        case Art::Y:  head = "y";  break;  case Art::R:  head = "r";  break;
        case Art::W:  head = "w";  break;
        case Art::Ky: head = "ky"; break;  case Art::Gy: head = "gy"; break;
        case Art::Ny: head = "ny"; break;  case Art::Hy: head = "hy"; break;
        case Art::My: head = "my"; break;  case Art::Ry: head = "ry"; break;
        case Art::By: head = "by"; break;  case Art::Py: head = "py"; break;
        case Art::MoraicN: case Art::SmallTsu: case Art::Breath: break;
        default: break;
    }
    // head+vowel already spells shi, chi, tsu, fu, ji correctly.
    return juce::String (head) + vowelName (vowel);
}

struct ChoirParams
{
    int   engine = 0;              // Engine enum, latched per note
    float formantPct = 0.0f;
    float bandwidthPct = 100.0f;
    float grain = 50.0f;
    float brightness = 50.0f;
    float breathPct = 20.0f;
    float consonantLevelDb = 0.0f;
    float consonantTimePct = 100.0f;
    float glideMs = 60.0f;
    int   voices = 3;              // ensemble sub-voices, latched per note
    float detuneCents = 12.0f;
    float widthPct = 60.0f;
    float vibratoRateHz = 5.5f;
    float vibratoDepthCents = 25.0f;
    float velSensPct = 70.0f;
    float outputDb = 0.0f;
};

class PluginDSP
{
public:
    static constexpr int maxVoices = 16;
    static constexpr int maxSubVoices = 4;
    static constexpr int grainPoolSize = 768;

    // Consonant formant locus for a following vowel (0=a 1=i 2=u
    // 3=e 4=o). Exposed for tests; see locusFormants().
    static void consonantLocus (Art art, int vowel, float& f1, float& f2)
    {
        locusFormants (art, vowel, f1, f2);
    }

    void prepare (double newSampleRate, int /*maxBlockSize*/)
    {
        sampleRate = newSampleRate > 0 ? newSampleRate : 44100.0;
        // Smoothing coefficients depend only on the sample rate
        // (v1.0.3 CPU work): computing exp() for them on every
        // sample was pure waste. Values are identical to the
        // per-sample formulas they replace.
        const float sr = (float) sampleRate;
        auto coeff = [sr] (float tau) { return 1.0f - std::exp (-1.0f / (tau * sr)); };
        coeffParam = coeff (0.005f);
        coeffGain = coeff (0.003f);
        coeffGate = coeff (0.0015f);
        coeffEnvAttack = coeff (0.005f);
        coeffEnvRelease = coeff (0.035f);
        coeffVoiceAttack = coeff (0.008f);
        coeffVoiceRelease = coeff (0.090f);
        cachedFormantTau = -1.0f; // force recompute
        cachedGlideMs = -1.0f;
        cachedOutputDb = 1.0e30f;
        setupFixedFilters();
        reset();
    }

    void reset()
    {
        for (auto& v : voices) v = NoteVoice {};
        for (auto& g : grains) { g.active = false; g.inActiveList = false; }
        activeGrainCount = 0;
        grainCursor = 0;
        heldCount = 0;
        stage = Stage::Idle;
        stageSamplesLeft = 0;
        gains = {};
        gainTargets = {};
        globalEnv = 0.0f;
        pitchBend = pitchBendTarget = 0.0f;
        expression = expressionTarget = 1.0f;
        modWheel = 0.0f;
        noiseHp.reset(); noiseSh.reset(); noiseMid.reset(); noiseLow.reset();
        for (auto& f : noiseFormFilters) f.reset();
        noiseFormCoeffCountdown = 0;
        const auto vf = vowelFormants (selectedVowel.load());
        for (int i = 0; i < 5; ++i)
        {
            formantFreq[i] = formantTarget[i] = vf.f[i];
            formantGain[i] = formantGainTarget[i] = vf.g[i];
        }
        // Smoothed parameters start at the current targets.
        smFormantPct = params.formantPct;
        smBandwidthPct = params.bandwidthPct;
        smGrain = params.grain;
        smBrightness = params.brightness;
        smBreathPct = params.breathPct;
        smDetuneCents = params.detuneCents;
        smWidthPct = params.widthPct;
        smOutputGain = juce::Decibels::decibelsToGain (params.outputDb);
    }

    void setParams (const ChoirParams& p) { params = p; }
    int getLatencySamples() const { return 0; }

    // --- Selection (MIDI selectors and GUI buttons share this) ---
    void selectConsonant (Cons c)
    {
        selectedCons.store ((int) c);
        selectedSpecial.store ((int) Special::None);
        if (c == Cons::None)
            palatalPending.store (false);
    }
    void selectVowel (int v)
    {
        selectedVowel.store (juce::jlimit (0, 4, v));
        vowelMorphPending.store (true);
    }
    void togglePalatal()
    {
        palatalPending.store (! palatalPending.load());
        if (palatalPending.load())
            selectedSpecial.store ((int) Special::None);
    }
    void selectSpecial (Special s)
    {
        selectedSpecial.store ((int) s);
        palatalPending.store (false);
    }
    Cons getSelectedCons() const { return (Cons) selectedCons.load(); }
    int getSelectedVowel() const { return selectedVowel.load(); }
    bool getPalatalPending() const { return palatalPending.load(); }
    Special getSelectedSpecial() const { return (Special) selectedSpecial.load(); }
    juce::String getSyllableRomaji() const
    {
        return syllableRomaji (getSelectedCons(), getPalatalPending(),
                               getSelectedSpecial(), getSelectedVowel());
    }
    bool isSounding() const { return heldCount > 0; }

    void panic()
    {
        heldCount = 0;
        for (auto& v : voices) { v.active = false; v.held = false; v.env = 0.0f; v.envTarget = 0.0f; }
        for (auto& g : grains) { g.active = false; g.inActiveList = false; }
        activeGrainCount = 0;
        stage = Stage::Idle;
        stageSamplesLeft = 0;
        gains = {};
        gainTargets = {};
        globalEnv = 0.0f;
    }

    void setPitchBendSemitones (float semis) { pitchBendTarget = juce::jlimit (-2.0f, 2.0f, semis); }
    void setModWheel (float v01) { modWheel = juce::jlimit (0.0f, 1.0f, v01); }
    void setExpression (float v01) { expressionTarget = juce::jlimit (0.0f, 1.0f, v01); }

    // --- Notes (pitch zone only; selectors handled by caller) ---
    void noteOn (int note, float velocity)
    {
        // Same pitch already held: release that voice first so the
        // new note is a fresh onset (its tail keeps fading).
        releaseVoiceForNote (note);
        removeHeld (note);

        const bool anyHeld = heldCount > 0;
        const auto special = getSelectedSpecial();
        const auto cons = getSelectedCons();

        if (! anyHeld || stage == Stage::TsuSilence)
        {
            // First note after silence (or after a small-tsu rest):
            // articulate the selected syllable for the whole choir.
            heldCount = 0;
            articulate();
            if (special != Special::SmallTsu)
                startVoice (note, velocity);
            pushHeld (note);
            return;
        }

        if (special == Special::SmallTsu)
        {
            // A small tsu while notes are held cuts the choir.
            articulate();
            heldCount = 0;
            pushHeld (note);
            return;
        }

        // Legato: a single held melody note with consonant = none
        // glides to the new pitch instead of re-articulating.
        if (cons == Cons::None && special == Special::None
            && heldCount == 1 && stage == Stage::Vowel)
        {
            if (auto* v = findHeldVoice (heldNotes[0]))
            {
                removeHeld (heldNotes[0]);
                v->note = note;
                v->targetNote = (float) note;
                v->velGain = velocityGainFor (velocity);
                v->envTarget = v->velGain;
                pushHeld (note);
                applyVowelMorphIfPending();
                return;
            }
        }

        // Chord addition: join the current syllable from the vowel
        // (or wherever the articulation timeline currently is)
        // without repeating the consonant.
        startVoice (note, velocity);
        pushHeld (note);
    }

    void noteOff (int note)
    {
        removeHeld (note);
        releaseVoiceForNote (note);
        if (heldCount == 0 && stage != Stage::Idle && stage != Stage::TsuSilence)
        {
            stage = Stage::Release;
            stageSamplesLeft = (int) (0.25 * sampleRate);
            gainTargets.voice = 0.0f;
            gainTargets.nasal = 0.0f;
            gainTargets.noiseForm = 0.0f;
            gainTargets.hp = gainTargets.sh = gainTargets.mid = gainTargets.low = 0.0f;
            // gate stays open so grain tails ring through the release.
        }
    }

    // Called at the start of each block so GUI vowel-button changes
    // morph a sounding vowel even without MIDI traffic.
    void applyPendingSelectionChanges() { applyVowelMorphIfPending(); }

    // --- Debug / test introspection (not used by the processor) ---
    int getArticulationCount() const { return articulationCount; }
    int getActiveVoiceCount() const
    {
        int n = 0;
        for (const auto& v : voices) if (v.active) ++n;
        return n;
    }
    int getActiveGrainCount() const
    {
        int n = 0;
        for (const auto& g : grains) if (g.active) ++n;
        return n;
    }
    std::uint64_t getGrainLaunchCount() const { return grainLaunchCount; }
    int getHeldCount() const { return heldCount; }
    // VOSIM pulse count for one formant, as used by the renderer:
    // the grain knob caps the train length, the pitch period caps
    // how many whole pulses fit.
    static int vosimPulseCount (float grainKnob, double f0, double formantFreq)
    {
        if (formantFreq <= f0 || f0 <= 0.0)
            return 0;
        const int cap = (int) std::lround (2.0 + juce::jlimit (0.0f, 100.0f, grainKnob) * 0.14);
        const int fit = (int) std::floor (formantFreq / f0);
        return juce::jmax (1, juce::jmin (cap, fit));
    }

    void processSampleStereo (float& outL, float& outR)
    {
        const float sr = (float) sampleRate;
        // Parameter smoothing (~5 ms one-pole, cached coefficient).
        const float pc = coeffParam;
        auto smoothP = [pc] (float& cur, float target) { cur += (target - cur) * pc; };
        smoothP (smFormantPct, params.formantPct);
        smoothP (smBandwidthPct, params.bandwidthPct);
        smoothP (smGrain, params.grain);
        smoothP (smBrightness, params.brightness);
        smoothP (smBreathPct, params.breathPct);
        smoothP (smDetuneCents, params.detuneCents);
        smoothP (smWidthPct, params.widthPct);
        if (params.outputDb != cachedOutputDb)
        {
            cachedOutputDb = params.outputDb;
            cachedOutputGain = juce::Decibels::decibelsToGain (params.outputDb);
        }
        smoothP (smOutputGain, cachedOutputGain);
        pitchBend += (pitchBendTarget - pitchBend) * 0.002f;
        expression += (expressionTarget - expression) * pc;

        // Stage machine.
        if (stageSamplesLeft > 0 && --stageSamplesLeft == 0)
            advanceStage();

        // Gain smoothing (~3 ms, cached coefficient).
        const float gc = coeffGain;
        auto smoothG = [gc] (float& cur, float target) { cur += (target - cur) * gc; };
        smoothG (gains.voice, gainTargets.voice);
        smoothG (gains.nasal, gainTargets.nasal);
        smoothG (gains.noiseForm, gainTargets.noiseForm);
        smoothG (gains.hp, gainTargets.hp);
        smoothG (gains.sh, gainTargets.sh);
        smoothG (gains.mid, gainTargets.mid);
        smoothG (gains.low, gainTargets.low);
        // Gate moves faster (~1.5 ms) so stop closures stay silent
        // even though FOF grains launched earlier are still ringing.
        gains.gate += (gainTargets.gate - gains.gate) * coeffGate;
        if (stage == Stage::Burst || stage == Stage::FricationBurst)
        {
            gainTargets.hp *= burstDecayCoeff;
            gainTargets.sh *= burstDecayCoeff;
            gainTargets.mid *= burstDecayCoeff;
            gainTargets.low *= burstDecayCoeff;
        }
        if (aspirationSamplesLeft > 0)
        {
            --aspirationSamplesLeft;
            const float t = (float) aspirationSamplesLeft
                            / (float) juce::jmax (1, aspirationTotal);
            gainTargets.noiseForm = breathNoiseLevel()
                                    + (aspirationStart - breathNoiseLevel()) * t;
            if (currentArt == Art::R || currentArt == Art::Ry)
            {
                gainTargets.mid *= aspirationMidDecay;
                gainTargets.hp *= aspirationMidDecay;
            }
        }
        float flapDip = 1.0f;
        if (stage == Stage::GlideSeg && (currentArt == Art::R || currentArt == Art::Ry))
        {
            // Japanese r is a brief tongue-tip tap: a near-closure
            // with a flat contact, not a smooth shallow swell. The
            // old sin^2 dip (min 0.25) read as an l/w-like glide,
            // so use a trapezoid contact (min 0.08) instead.
            const float p = 1.0f - (float) stageSamplesLeft
                                   / (float) juce::jmax (1, stageTotalSamples);
            // Before u/e/o, deepen the contact and widen the
            // flat part: the same dip that reads as a tap in
            // ra/ri disappears into a back vowel.
            const bool backR = currentArt == Art::R && currentVowel >= 2;
            // v1.0.5: narrower edges (longer flat contact) and a
            // deeper floor. The Gemini blind check heard the old
            // dip as a voiced stop or nothing at all; a tap needs
            // a clearly bounded near-silence, but the release
            // noise below keeps it from reading as a stop.
            const float edge = backR ? 0.18f : 0.24f;
            const float depth = backR ? 0.98f : 0.96f;
            const float in  = juce::jlimit (0.0f, 1.0f, p / edge);
            const float out = juce::jlimit (0.0f, 1.0f, (1.0f - p) / edge);
            const float contact = std::min (in, out);
            const float s = contact * contact * (3.0f - 2.0f * contact);
            flapDip = 1.0f - depth * s;
        }

        // Global envelope for the noise bus (attack 5 ms, release 35 ms).
        const float envTarget = (heldCount > 0 && stage != Stage::TsuSilence) ? 1.0f : 0.0f;
        // v1.0.5: the small-tsu cut must read as true silence, so
        // the noise envelope falls at attack speed there instead
        // of the 35 ms release tail.
        globalEnv += (envTarget - globalEnv)
                     * (envTarget > globalEnv ? coeffEnvAttack
                        : stage == Stage::TsuSilence ? coeffEnvAttack
                                                     : coeffEnvRelease);

        // Formant trajectory slew (coefficient cached by tau).
        if (formantTau != cachedFormantTau)
        {
            cachedFormantTau = formantTau;
            coeffFormant = 1.0f - std::exp (-1.0f / (formantTau * sr));
        }
        const float fc = coeffFormant;
        for (int i = 0; i < 5; ++i)
        {
            formantFreq[i] += (formantTarget[i] - formantFreq[i]) * fc;
            formantGain[i] += (formantGainTarget[i] - formantGain[i]) * fc;
        }

        // Per-voice stereo accumulators (FOF grains mix into these).
        float accum[maxVoices][2] = {};

        const float formantScale = 1.0f + smFormantPct * 0.01f;
        const float bandwidthScale = juce::jlimit (0.5f, 2.0f, smBandwidthPct * 0.01f);
        if (params.glideMs != cachedGlideMs)
        {
            cachedGlideMs = params.glideMs;
            const float glideTau = juce::jmax (0.001f, params.glideMs * 0.001f / 3.0f);
            coeffGlide = 1.0f - std::exp (-1.0f / (glideTau * sr));
        }
        const float glideCoeff = coeffGlide;

        // Per-sample engine constants shared by every sub-voice
        // (v1.0.3): VOSIM decay powers and pulse cap, PAF skirt
        // multiplier. Previously recomputed with pow() for every
        // formant of every sub-voice.
        VosimConsts vosimConsts;
        {
            const float decayBase = 0.55f + 0.40f * (smGrain * 0.01f);
            vosimConsts.decay = std::pow (decayBase, bandwidthScale);
            vosimConsts.decayPow[0] = 1.0f;
            for (int i = 1; i <= 16; ++i)
                vosimConsts.decayPow[i] = vosimConsts.decayPow[i - 1]
                                          * vosimConsts.decay;
            vosimConsts.invOneMinusDecay =
                1.0f / juce::jmax (0.01f, 1.0f - vosimConsts.decay);
            vosimConsts.cap = (int) std::lround (
                2.0 + juce::jlimit (0.0f, 100.0f, smGrain) * 0.14);
        }
        const float pafBwMult = std::pow (2.0f, (smGrain - 50.0f) / 50.0f);

        for (int vi = 0; vi < maxVoices; ++vi)
        {
            auto& v = voices[(size_t) vi];
            if (! v.active)
                continue;
            // Envelope: always from the current level.
            v.env += (v.envTarget - v.env)
                     * (v.envTarget > v.env ? coeffVoiceAttack
                                            : coeffVoiceRelease);
            if (! v.held && v.env < 0.0005f)
            {
                v.active = false;
                v.env = 0.0f;
                continue;
            }
            if (stage == Stage::Vowel || stage == Stage::Moraic)
                v.vibRamp = juce::jmin (1.0f, v.vibRamp + 1.0f / (0.35f * sr));
            v.noteFloat += (v.targetNote - v.noteFloat) * glideCoeff;
            // Brightness multipliers depend on the voice (velocity
            // brightness), not the sub-voice: compute once here
            // instead of 3 pow() per sub-voice.
            const float bright = smBrightness + v.velBright * 30.0f;
            float brightMult[5];
            for (int i = 0; i < 5; ++i)
                brightMult[i] = brightnessMult (i, bright);

            for (int si = 0; si < v.subCount; ++si)
            {
                auto& sub = v.subs[(size_t) si];
                sub.vibPhase += params.vibratoRateHz * sub.vibRateFactor / sampleRate;
                if (sub.vibPhase >= 1.0) sub.vibPhase -= 1.0;
                const float depthCents = (params.vibratoDepthCents + modWheel * 100.0f)
                                         * v.vibRamp;
                const float vibSemis = depthCents * 0.01f
                    * std::sin (2.0f * juce::MathConstants<float>::pi * (float) sub.vibPhase);
                const float detuneSemis = sub.detunePattern * smDetuneCents * 0.01f;
                const double f0 = 440.0 * std::exp2 (
                    ((double) v.noteFloat + pitchBend + vibSemis + detuneSemis - 69.0) / 12.0);

                // Effective formants for this sub-voice.
                float effFreq[5], effAmp[5], effBw[5];
                for (int i = 0; i < 5; ++i)
                {
                    float f = formantFreq[i] * formantScale * sub.formantScale;
                    if (i == 0 && f0 > (double) f)
                        f = (float) (f0 * 1.03); // F1 resonance tuning
                    effFreq[i] = f;
                    const float nyqFade = juce::jlimit (0.0f, 1.0f,
                        (0.5f * sr - f) / (0.05f * sr));
                    effAmp[i] = formantGain[i] * brightMult[i] * nyqFade;
                    if (i == 0)
                        effAmp[i] *= 1.0f + gains.nasal;
                    effBw[i] = baseBandwidth[i] * bandwidthScale;
                }
                const float pan = sub.panPattern * smWidthPct * 0.01f;
                const float panL = std::sqrt (juce::jmax (0.0f, 0.5f * (1.0f - pan)));
                const float panR = std::sqrt (juce::jmax (0.0f, 0.5f * (1.0f + pan)));

                sub.phase += f0 / sampleRate;
                const bool periodStart = sub.phase >= 1.0;
                if (periodStart)
                    sub.phase -= std::floor (sub.phase);

                switch ((Engine) v.engine)
                {
                    case Engine::FOF:
                        if (periodStart && gains.voice > 0.001f)
                        {
                            // Fractional onset: the wrap happened
                            // sub.phase of a period ago (< 1 sample),
                            // so start the grains already aged by
                            // that fraction instead of quantising
                            // the launch to the sample grid (which
                            // would jitter the period audibly).
                            const float delaySamples = (float) (sub.phase * sampleRate / f0);
                            launchGrains (vi, f0, effFreq, effAmp, effBw,
                                          panL, panR, delaySamples);
                        }
                        break;
                    case Engine::VOSIM:
                    {
                        const float s = renderVosim (sub.phase, f0, effFreq, effAmp,
                                                     vosimConsts)
                                        * gains.voice;
                        accum[vi][0] += s * panL;
                        accum[vi][1] += s * panR;
                        break;
                    }
                    case Engine::PAF:
                    {
                        const float s = renderPaf (sub.phase, f0, effFreq, effAmp, effBw,
                                                   pafBwMult)
                                        * gains.voice;
                        accum[vi][0] += s * panL;
                        accum[vi][1] += s * panR;
                        break;
                    }
                }
            }
        }

        // FOF grain pool: iterate only the active grains
        // (v1.0.3). Scanning all 768 pool slots every sample --
        // including in VOSIM/PAF, where no grains exist -- was a
        // fixed cost on every engine. Summation order changes,
        // so output can differ in the last float bits only.
        for (int gi = 0; gi < activeGrainCount; )
        {
            auto& g = grains[(size_t) activeGrains[(size_t) gi]];
            float attackEnv = 1.0f;
            if (g.age < g.attackSamples)
            {
                attackEnv = 0.5f * (1.0f - g.atkCos);
                const float nc = g.atkCos * g.atkRotCos - g.atkSin * g.atkRotSin;
                const float ns = g.atkCos * g.atkRotSin + g.atkSin * g.atkRotCos;
                g.atkCos = nc; g.atkSin = ns;
            }
            const float s = g.zi * attackEnv;
            accum[g.voiceIdx][0] += s * g.panL;
            accum[g.voiceIdx][1] += s * g.panR;
            const float nzr = g.zr * g.rotR - g.zi * g.rotI;
            const float nzi = g.zr * g.rotI + g.zi * g.rotR;
            g.zr = nzr; g.zi = nzi;
            if (++g.age >= g.lifeSamples)
            {
                g.active = false;
                g.inActiveList = false;
                activeGrains[(size_t) gi] =
                    activeGrains[(size_t) --activeGrainCount];
                continue; // swapped-in grain still needs its sample
            }
            ++gi;
        }

        float mixL = 0.0f, mixR = 0.0f;
        const float voiceGate = gains.gate * flapDip;
        for (int vi = 0; vi < maxVoices; ++vi)
        {
            const auto& v = voices[(size_t) vi];
            if (! v.active)
                continue;
            mixL += accum[vi][0] * v.env * voiceGate;
            mixR += accum[vi][1] * v.env * voiceGate;
        }

        // Noise bus: consonant colour channels + formant-coloured
        // breath / h noise.
        const float noise = nextNoise() * 0.5f;
        float noiseOut = noiseHp.process (noise * gains.hp) * 0.85f
                       + noiseSh.process (noise * gains.sh) * 0.85f
                       + noiseMid.process (noise * gains.mid) * 0.85f
                       + noiseLow.process (noise * gains.low) * 0.85f;
        if (--noiseFormCoeffCountdown <= 0)
        {
            noiseFormCoeffCountdown = 32;
            for (int i = 0; i < 3; ++i)
            {
                const float f = juce::jlimit (60.0f, sr * 0.45f,
                                              formantFreq[i] * formantScale);
                noiseFormFilters[(size_t) i].setResonator (f, baseBandwidth[i] * 1.6f, sampleRate);
            }
        }
        float noiseForm = 0.0f;
        for (int i = 0; i < 3; ++i)
            noiseForm += noiseFormFilters[(size_t) i].process (noise)
                         * formantGain[i] * (i == 0 ? 2.2f : 1.6f);
        noiseOut += noiseForm * gains.noiseForm * 0.55f;
        noiseOut *= globalEnv;

        float l = (mixL + noiseOut) * expression;
        float r = (mixR + noiseOut) * expression;
        l = 0.95f * std::tanh (l / 0.95f) * smOutputGain;
        r = 0.95f * std::tanh (r / 0.95f) * smOutputGain;
        if (! std::isfinite (l) || ! std::isfinite (r))
        {
            panic();
            outL = outR = 0.0f;
            return;
        }
        outL = l;
        outR = r;
    }

private:
    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        float x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        float lastFreq = -1, lastQ = -1;
        void reset() { x1 = x2 = y1 = y2 = 0; }
        void setCoeffs (float nb0, float nb1, float nb2, float na1, float na2)
        { b0 = nb0; b1 = nb1; b2 = nb2; a1 = na1; a2 = na2; }
        // RBJ bandpass, constant 0 dB peak gain.
        void setResonator (float freq, float bandwidth, double sr)
        {
            const float q = juce::jmax (0.5f, freq / bandwidth);
            if (std::abs (freq - lastFreq) < 0.5f && std::abs (q - lastQ) < 0.01f)
                return;
            lastFreq = freq; lastQ = q;
            const float w = 2.0f * juce::MathConstants<float>::pi * freq / (float) sr;
            const float alpha = std::sin (w) / (2.0f * q);
            const float a0 = 1.0f + alpha;
            setCoeffs (alpha / a0, 0.0f, -alpha / a0, -2.0f * std::cos (w) / a0,
                       (1.0f - alpha) / a0);
        }
        float process (float x)
        {
            const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            if (std::abs (y1) < 1.0e-15f) y1 = 0.0f;
            if (std::abs (y2) < 1.0e-15f) y2 = 0.0f;
            return y;
        }
    };

    static void setButterworth (Biquad& f, int type, float freq, float q, double sr)
    {
        // type: 0 lowpass, 1 highpass, 2 bandpass (constant 0 dB peak)
        const float w = 2.0f * juce::MathConstants<float>::pi * freq / (float) sr;
        const float alpha = std::sin (w) / (2.0f * q);
        const float cw = std::cos (w);
        const float a0 = 1.0f + alpha;
        if (type == 0)
            f.setCoeffs ((1 - cw) * 0.5f / a0, (1 - cw) / a0, (1 - cw) * 0.5f / a0,
                         -2 * cw / a0, (1 - alpha) / a0);
        else if (type == 1)
            f.setCoeffs ((1 + cw) * 0.5f / a0, -(1 + cw) / a0, (1 + cw) * 0.5f / a0,
                         -2 * cw / a0, (1 - alpha) / a0);
        else
            f.setCoeffs (alpha / a0, 0.0f, -alpha / a0, -2 * cw / a0, (1 - alpha) / a0);
        f.lastFreq = freq; f.lastQ = q;
    }
    static void setBandpassEdges (Biquad& f, float lo, float hi, double sr)
    {
        const float centre = std::sqrt (lo * hi);
        const float q = centre / juce::jmax (1.0f, hi - lo);
        setButterworth (f, 2, centre, juce::jmax (0.4f, q), sr);
    }

    void setupFixedFilters()
    {
        setButterworth (noiseHp, 1, 4500.0f, 0.7071f, sampleRate);
        setBandpassEdges (noiseSh, 2600.0f, 6800.0f, sampleRate);
        setBandpassEdges (noiseMid, 1100.0f, 3000.0f, sampleRate);
        setBandpassEdges (noiseLow, 350.0f, 1300.0f, sampleRate);
        for (auto& f : noiseFormFilters)
            f.lastFreq = -1.0f;
    }

    struct VowelDef { float f[5]; float g[5]; };
    static VowelDef vowelFormants (int vowel)
    {
        // SPEC 3.2 initial table (frequencies) with starting gains;
        // both are expected to need one tuning round after listening.
        static const VowelDef table[5] = {
            { { 730, 1090, 2440, 3400, 4500 }, { 1.00f, 0.55f, 0.30f, 0.16f, 0.08f } }, // a
            { { 270, 2290, 3010, 3500, 4500 }, { 0.45f, 0.85f, 0.55f, 0.25f, 0.12f } }, // i
            { { 300,  870, 2240, 3400, 4500 }, { 0.70f, 0.50f, 0.25f, 0.12f, 0.06f } }, // u
            { { 530, 1840, 2480, 3400, 4500 }, { 0.85f, 0.65f, 0.40f, 0.20f, 0.10f } }, // e
            { { 570,  840, 2410, 3400, 4500 }, { 0.95f, 0.50f, 0.28f, 0.14f, 0.07f } }, // o
        };
        return table[juce::jlimit (0, 4, vowel)];
    }
    static constexpr float baseBandwidth[5] = { 90.0f, 110.0f, 160.0f, 220.0f, 300.0f };

    // Consonant locus depends on the following vowel (v1.0.1):
    // a fixed high F2 locus for plain consonants sweeps down to a
    // back vowel (a/u/o) like a y-glide, so "ko" was heard as
    // "kyo". Plain (non-palatal) loci are therefore capped at the
    // vowel's own F2 plus a consonant-specific margin, which only
    // bites before back vowels; before i/e the original locus
    // stands. Palatal articulations and Y keep their high locus,
    // so "kyo" stays clearly apart from "ko".
    static void locusFormants (Art art, int vowel, float& f1, float& f2)
    {
        switch (art)
        {
            case Art::K: case Art::G:   f1 = 250; f2 = 2300; break;
            case Art::Ky: case Art::Gy: f1 = 280; f2 = 2350; break;
            case Art::T: case Art::D:   f1 = 250; f2 = 1700; break;
            case Art::Ch: f1 = 280; f2 = 2100; break;
            case Art::Ts: f1 = 280; f2 = 1600; break;
            case Art::P: case Art::B:   f1 = 250; f2 = 800;  break;
            case Art::Py: case Art::By: f1 = 280; f2 = 2000; break;
            case Art::S: case Art::Z:   f1 = 300; f2 = 1800; break;
            case Art::Sh: case Art::J:  f1 = 300; f2 = 2100; break;
            case Art::N:  f1 = 280; f2 = 1600; break;
            case Art::M:  f1 = 280; f2 = 1000; break;
            case Art::Ny: f1 = 280; f2 = 2100; break;
            case Art::H:  f1 = 350; f2 = 1400; break;
            case Art::F:  f1 = 320; f2 = 1100; break;
            case Art::Hy: f1 = 300; f2 = 2100; break;
            case Art::My: f1 = 280; f2 = 1900; break;
            case Art::Y:  f1 = 270; f2 = 2300; break;
            case Art::W:  f1 = 300; f2 = 600;  break;
            case Art::R:  f1 = 350; f2 = 1600; break;
            case Art::Ry: f1 = 320; f2 = 2000; break;
            default:      f1 = 400; f2 = 1400; break;
        }
        float margin = -1.0f; // <0: no cap (palatal / already low)
        switch (art)
        {
            case Art::K: case Art::G:   margin = 450.0f; break;
            case Art::T: case Art::D:   margin = 500.0f; break;
            case Art::S: case Art::Z:   margin = 550.0f; break;
            case Art::Ts:               margin = 450.0f; break;
            case Art::N:                margin = 450.0f; break;
            // The flap's F2 locus sits closer to the vowel than a
            // stop's. +280 before a/i (ra/ri read well), but
            // before u/e/o that left too little transition and
            // ru/re/ro read as plain vowels, so restore +450
            // there (ro 1120->1290, ru 1150->1320 Hz).
            case Art::R:
                margin = vowel >= 2 ? 450.0f : 280.0f;
                break;
            case Art::H:                margin = 350.0f; break;
            default: break;
        }
        if (margin >= 0.0f)
            f2 = juce::jmin (f2, vowelFormants (vowel).f[1] + margin);
    }

    static float brightnessMult (int formantIndex, float brightness)
    {
        if (formantIndex < 2)
            return 1.0f;
        const float t = juce::jlimit (-1.2f, 1.2f, (brightness - 50.0f) / 50.0f);
        return std::pow (2.0f, t * 0.55f * (float) (formantIndex - 1));
    }

    enum class Stage
    {
        Idle, Closure, Burst, FricationBurst, Frication, NasalMurmur,
        GlideSeg, Vowel, Moraic, BreathSeg, TsuSilence, Release
    };
    struct Gains
    {
        float voice = 0, nasal = 0, noiseForm = 0;
        float hp = 0, sh = 0, mid = 0, low = 0;
        float gate = 0;
    };

    struct SubVoice
    {
        double phase = 0.0;          // pitch period phase 0..1
        double vibPhase = 0.0;
        float vibRateFactor = 1.0f;
        float detunePattern = 0.0f;  // -1..1, scaled by Detune knob
        float panPattern = 0.0f;     // -1..1, scaled by Width knob
        float formantScale = 1.0f;
    };
    struct NoteVoice
    {
        bool active = false;
        bool held = false;
        int note = -1;
        int engine = 0;
        int subCount = 1;
        std::array<SubVoice, maxSubVoices> subs {};
        float noteFloat = 60.0f;
        float targetNote = 60.0f;
        float env = 0.0f;
        float envTarget = 0.0f;
        float velGain = 1.0f;
        float velBright = 0.0f;
        float vibRamp = 0.0f;
        std::uint64_t age = 0;
    };
    struct Grain
    {
        bool active = false;
        bool inActiveList = false;
        int voiceIdx = 0;
        float panL = 0.7071f, panR = 0.7071f;
        float zr = 0, zi = 0;              // decaying complex sinusoid
        float rotR = 1, rotI = 0;          // per-sample rotation x decay
        float atkCos = 1, atkSin = 0;      // attack raised-cosine state
        float atkRotCos = 1, atkRotSin = 0;
        int age = 0;
        int attackSamples = 1;
        int lifeSamples = 1;
    };

    float breathNoiseLevel() const
    {
        return juce::jlimit (0.0f, 1.0f, smBreathPct * 0.01f) * 0.45f;
    }
    float consonantGain() const
    {
        return juce::Decibels::decibelsToGain (params.consonantLevelDb);
    }
    float velocityGainFor (float velocity) const
    {
        const float sens = juce::jlimit (0.0f, 1.0f, params.velSensPct * 0.01f);
        const float curve = std::pow (juce::jlimit (0.0f, 1.0f, velocity), 1.2f);
        return (1.0f - sens) * 0.85f + sens * (0.30f + 0.70f * curve);
    }

    // Deterministic pseudo random in -1..1 from note/onset/sub.
    static float hashRand (int note, std::uint64_t onset, int sub, int salt)
    {
        std::uint32_t h = (std::uint32_t) (note * 2654435761u)
                        ^ (std::uint32_t) (onset * 2246822519u)
                        ^ (std::uint32_t) ((sub + 1) * 3266489917u)
                        ^ (std::uint32_t) ((salt + 1) * 668265263u);
        h ^= h >> 13; h *= 1274126177u; h ^= h >> 16;
        return (float) (h & 0xffffff) / (float) 0x800000 - 1.0f;
    }

    void startVoice (int note, float velocity)
    {
        // Find a free voice, else steal the quietest / oldest.
        int idx = -1;
        for (int i = 0; i < maxVoices; ++i)
            if (! voices[(size_t) i].active) { idx = i; break; }
        if (idx < 0)
        {
            float bestScore = 1.0e30f;
            for (int i = 0; i < maxVoices; ++i)
            {
                const auto& v = voices[(size_t) i];
                const float score = v.env * 1000.0f
                                    + (float) (onsetCounter - v.age) * 0.001f
                                    + (v.held ? 100.0f : 0.0f);
                if (score < bestScore) { bestScore = score; idx = i; }
            }
        }
        auto& v = voices[(size_t) idx];
        const float keepEnv = v.active ? v.env : 0.0f; // steal/retrigger: no env reset
        v = NoteVoice {};
        v.active = true;
        v.held = true;
        v.note = note;
        v.engine = juce::jlimit (0, 2, params.engine);
        v.subCount = juce::jlimit (1, maxSubVoices, params.voices);
        v.noteFloat = v.targetNote = (float) note;
        v.env = keepEnv;
        v.velGain = velocityGainFor (velocity);
        v.envTarget = v.velGain;
        v.velBright = juce::jlimit (0.0f, 1.0f, velocity)
                      * juce::jlimit (0.0f, 1.0f, params.velSensPct * 0.01f);
        v.vibRamp = 0.0f;
        v.age = onsetCounter;
        for (int si = 0; si < v.subCount; ++si)
        {
            auto& sub = v.subs[(size_t) si];
            const float spread = v.subCount > 1
                ? ((float) si / (float) (v.subCount - 1) * 2.0f - 1.0f) : 0.0f;
            sub.detunePattern = juce::jlimit (-1.0f, 1.0f,
                spread * 0.8f + hashRand (note, onsetCounter, si, 1) * 0.35f);
            sub.panPattern = juce::jlimit (-1.0f, 1.0f,
                spread * 0.85f + hashRand (note, onsetCounter, si, 2) * 0.25f);
            sub.formantScale = 1.0f + hashRand (note, onsetCounter, si, 3) * 0.025f;
            sub.vibRateFactor = 1.0f + hashRand (note, onsetCounter, si, 4) * 0.04f;
            sub.vibPhase = 0.5 + 0.5 * hashRand (note, onsetCounter, si, 5);
            sub.phase = v.subCount > 1
                ? 0.5 + 0.5 * hashRand (note, onsetCounter, si, 6) : 0.0;
        }
        ++onsetCounter;
    }

    NoteVoice* findHeldVoice (int note)
    {
        for (auto& v : voices)
            if (v.active && v.held && v.note == note)
                return &v;
        return nullptr;
    }
    void releaseVoiceForNote (int note)
    {
        if (auto* v = findHeldVoice (note))
        {
            v->held = false;
            v->envTarget = 0.0f;
        }
    }
    void pushHeld (int note)
    {
        removeHeld (note);
        if (heldCount < (int) heldNotes.size())
            heldNotes[(size_t) heldCount++] = note;
    }
    void removeHeld (int note)
    {
        for (int i = 0; i < heldCount; ++i)
            if (heldNotes[(size_t) i] == note)
            {
                for (int j = i + 1; j < heldCount; ++j)
                    heldNotes[(size_t) j - 1] = heldNotes[(size_t) j];
                --heldCount;
                return;
            }
    }

    // --- Engines ---
    void launchGrains (int voiceIdx, double f0,
                       const float effFreq[5], const float effAmp[5],
                       const float effBw[5], float panL, float panR,
                       float delaySamples)
    {
        const float sr = (float) sampleRate;
        // Grain knob: attack time 8 ms (soft) .. 0.7 ms (hard).
        const float attackSec = 0.008f * std::pow (0.0875f, smGrain * 0.01f);
        const int attackSamples = juce::jmax (1, (int) (attackSec * sr));
        const float atkStep = juce::MathConstants<float>::pi / (float) attackSamples;
        // Overlap grows as f0 rises; pull the launch level down so
        // the steady vowel level stays roughly pitch-independent.
        const float f0Norm = juce::jlimit (0.55f, 1.5f,
                                           std::sqrt (180.0f / (float) juce::jmax (40.0, f0)));
        for (int i = 0; i < 5; ++i)
        {
            if (effAmp[i] <= 0.0005f || effFreq[i] >= sr * 0.5f)
                continue;
            const int grainIdx = grainCursor;
            auto& g = grains[(size_t) grainIdx];
            grainCursor = (grainCursor + 1) % grainPoolSize;
            if (! g.inActiveList && activeGrainCount < grainPoolSize)
            {
                g.inActiveList = true;
                activeGrains[(size_t) activeGrainCount++] = grainIdx;
            }
            const float alpha = juce::MathConstants<float>::pi * effBw[i]; // decay rate /s
            const float omega = 2.0f * juce::MathConstants<float>::pi * effFreq[i] / sr;
            const float decay = std::exp (-alpha / sr);
            g.active = true;
            g.voiceIdx = voiceIdx;
            g.panL = panL; g.panR = panR;
            const float amp0 = effAmp[i] * fofLevel * f0Norm * gains.voice;
            // Age the grain by the fractional onset delay.
            const float startPhase = omega * delaySamples;
            const float startDecay = std::exp (-alpha * delaySamples / sr);
            g.zr = amp0 * startDecay * std::cos (startPhase);
            g.zi = amp0 * startDecay * std::sin (startPhase);
            g.rotR = decay * std::cos (omega);
            g.rotI = decay * std::sin (omega);
            const float atkPhase = atkStep * delaySamples;
            g.atkCos = std::cos (atkPhase);
            g.atkSin = std::sin (atkPhase);
            g.atkRotCos = std::cos (atkStep);
            g.atkRotSin = std::sin (atkStep);
            g.age = 0;
            g.attackSamples = attackSamples;
            // Life until the decay reaches about -70 dB, capped.
            const float lifeSec = juce::jmin (0.09f, 8.06f / juce::jmax (1.0f, alpha));
            g.lifeSamples = juce::jmax (attackSamples + 1, (int) (lifeSec * sr));
            ++grainLaunchCount;
        }
    }

    // VOSIM constants shared by all sub-voices within one sample.
    struct VosimConsts
    {
        float decay = 0.75f;
        float decayPow[17] = {}; // decay^0 .. decay^16 (cap max)
        float invOneMinusDecay = 4.0f;
        int cap = 9;
    };

    float renderVosim (double phase, double f0,
                       const float effFreq[5], const float effAmp[5],
                       const VosimConsts& vc) const
    {
        const double tInPeriod = phase / juce::jmax (20.0, f0); // seconds
        float sum = 0.0f;
        for (int i = 0; i < 5; ++i)
        {
            const double fc = effFreq[i];
            if (effAmp[i] <= 0.0005f || fc <= f0)
                continue;
            const int fit = (int) std::floor (fc / f0);
            const int count = juce::jmax (1, juce::jmin (vc.cap, fit));
            const double pulsePos = tInPeriod * fc; // in pulse widths
            const int k = (int) std::floor (pulsePos);
            float value = 0.0f;
            if (k < count)
            {
                const float frac = (float) (pulsePos - k);
                const float s = std::sin (juce::MathConstants<float>::pi * frac);
                value = s * s * vc.decayPow[k];
            }
            // Subtract the train's theoretical mean (DC removal):
            // integral of sin^2 over one pulse is half its width.
            const float mean = 0.5f * (float) (f0 / fc)
                * (1.0f - vc.decayPow[count]) * vc.invOneMinusDecay;
            sum += (value - mean) * effAmp[i];
        }
        return sum * vosimLevel;
    }

    float renderPaf (double phase, double f0,
                     const float effFreq[5], const float effAmp[5],
                     const float effBw[5], float bwMult) const
    {
        const float sr = (float) sampleRate;
        // Float cos() (v1.0.3): double cos() x10 per sub-voice
        // was the PAF bottleneck. The argument is still formed
        // in double so the phase stays accurate at large k.
        const double theta = 2.0 * juce::MathConstants<double>::pi * phase;
        const float sinHalf = (float) std::sin (theta * 0.5);
        float sum = 0.0f;
        for (int i = 0; i < 5; ++i)
        {
            const double fc = effFreq[i];
            if (effAmp[i] <= 0.0005f || fc >= sr * 0.5f)
                continue;
            const double ratio = fc / juce::jmax (20.0, f0);
            const int k = (int) std::floor (ratio);
            const float frac = (float) (ratio - k);
            // Carrier: interpolation between harmonics k and k+1,
            // both phase-aligned (cosine) at the period start.
            // Direct cos() (v1.0.3): the old repeated complex
            // multiplication ran k steps per formant per
            // sub-voice, and k reaches ~30 for low notes.
            const float cosK = std::cos ((float) ((double) k * theta));
            const float cosK1 = std::cos ((float) ((double) (k + 1) * theta));
            const float carrier = (1.0f - frac) * cosK + frac * cosK1;
            // Waveshaped pulse: 1 / (1 + (a sin(theta/2))^2),
            // peak 1 at theta = 0, width set by the bandwidth.
            const float bw = juce::jmax (10.0f, effBw[i] * bwMult);
            const float g = std::exp (-(float) f0 / bw);
            const float a = 2.0f * std::sqrt (g) / juce::jmax (0.01f, 1.0f - g);
            const float x = a * sinHalf;
            const float modulator = 1.0f / (1.0f + x * x);
            sum += modulator * carrier * effAmp[i];
        }
        return sum * pafLevel;
    }

    // --- Articulation timeline ---
    void setFormantTarget (const VowelDef& v)
    {
        for (int i = 0; i < 5; ++i)
        {
            formantTarget[i] = v.f[i];
            formantGainTarget[i] = v.g[i];
        }
    }
    void setFormantCurrent (float f1, float f2, const VowelDef& v)
    {
        formantFreq[0] = f1;
        formantFreq[1] = f2;
        for (int i = 2; i < 5; ++i)
            formantFreq[i] = v.f[i];
        for (int i = 0; i < 5; ++i)
            formantGain[i] = v.g[i];
    }

    void applyVowelMorphIfPending()
    {
        if (! vowelMorphPending.exchange (false))
            return;
        if (stage == Stage::Vowel || stage == Stage::BreathSeg
            || (stage == Stage::Frication && (currentArt == Art::H || currentArt == Art::Hy)))
        {
            formantTau = 0.020f; // ~60 ms morph (SPEC 3.1)
            setFormantTarget (vowelFormants (selectedVowel.load()));
            if (stage == Stage::Vowel)
                gainTargets.noiseForm = breathNoiseLevel();
        }
        // During a consonant segment the new vowel is picked up
        // when the vowel stage starts (re-read there).
    }

    void articulate()
    {
        const auto special = getSelectedSpecial();
        const bool palatal = palatalPending.exchange (false);
        currentVowel = selectedVowel.load();
        aspirationSamplesLeft = 0;
        if (getSelectedCons() != Cons::None || special != Special::None)
            ++articulationCount;

        if (special == Special::SmallTsu)
        {
            currentArt = Art::SmallTsu;
            // v1.0.5: a touch longer and scaled by Consonant
            // Time like every other consonant segment (the old
            // fixed 120 ms did not register as a mora of
            // silence in the Gemini blind check).
            const float timeScale = juce::jlimit (
                0.5f, 2.0f, params.consonantTimePct * 0.01f);
            enterStage (Stage::TsuSilence, 0.14f * timeScale);
            return;
        }
        if (special == Special::MoraicN)
        {
            currentArt = Art::MoraicN;
            enterStage (Stage::Moraic, 0.0f);
            return;
        }
        if (special == Special::Breath)
        {
            currentArt = Art::Breath;
            enterStage (Stage::BreathSeg, 0.0f);
            return;
        }

        currentArt = resolveArticulation (getSelectedCons(), palatal, currentVowel);
        const float timeScale = juce::jlimit (0.5f, 2.0f, params.consonantTimePct * 0.01f);
        switch (currentArt)
        {
            case Art::None:
                enterStage (Stage::Vowel, 0.0f);
                break;
            case Art::K: case Art::G: case Art::T: case Art::D:
            case Art::P: case Art::B: case Art::Ky: case Art::Gy:
            case Art::Py: case Art::By:
                enterStage (Stage::Closure, 0.053f * timeScale);
                break;
            case Art::Ch: case Art::Ts:
                enterStage (Stage::Closure, 0.070f * timeScale);
                break;
            case Art::S: case Art::Sh: case Art::Z: case Art::J:
            case Art::H: case Art::F:
                enterStage (Stage::Frication, 0.115f * timeScale);
                break;
            case Art::Hy:
                // Palatal fricative [c]: a little longer than h
                // so the palatal colour has time to register.
                enterStage (Stage::Frication, 0.125f * timeScale);
                break;
            case Art::N: case Art::M: case Art::Ny: case Art::My:
                enterStage (Stage::NasalMurmur, 0.075f * timeScale);
                break;
            case Art::Y: case Art::W:
                enterStage (Stage::GlideSeg, 0.060f * timeScale);
                break;
            case Art::R:
                // Before u/e/o the tap needs more time to register
                // (ru/re/ro read as plain vowels at 38 ms).
                // v1.0.5: slightly shorter overall -- a real tap
                // contact is brief; the longer segment smeared
                // into a glide/stop percept.
                enterStage (Stage::GlideSeg,
                            (currentVowel >= 2 ? 0.046f : 0.034f)
                                * timeScale);
                break;
            case Art::Ry:
                // Tap plus palatal transition needs a touch more
                // time than the plain flap.
                enterStage (Stage::GlideSeg, 0.044f * timeScale);
                break;
            default:
                enterStage (Stage::Vowel, 0.0f);
                break;
        }
    }

    void advanceStage()
    {
        const float timeScale = juce::jlimit (0.5f, 2.0f, params.consonantTimePct * 0.01f);
        switch (stage)
        {
            case Stage::Closure:
                if (currentArt == Art::Ch || currentArt == Art::Ts)
                    enterStage (Stage::FricationBurst, 0.055f * timeScale);
                else if (currentArt == Art::K || currentArt == Art::G
                         || currentArt == Art::Ky || currentArt == Art::Gy)
                    // Velar burst runs longer (v1.0.2): the release
                    // + aspiration is what makes ka/ko read as a
                    // ka-row syllable.
                    enterStage (Stage::Burst, 0.030f * timeScale);
                else
                    enterStage (Stage::Burst, 0.022f * timeScale);
                break;
            case Stage::Burst:
            case Stage::FricationBurst:
            case Stage::Frication:
            case Stage::NasalMurmur:
            case Stage::GlideSeg:
                enterStage (Stage::Vowel, 0.0f);
                break;
            case Stage::TsuSilence:
            case Stage::Release:
                stage = Stage::Idle;
                stageSamplesLeft = 0;
                gainTargets = {};
                break;
            default:
                break; // sustaining stages have no timer
        }
    }

    void enterStage (Stage newStage, float durationSec)
    {
        stage = newStage;
        stageTotalSamples = durationSec > 0.0f
            ? juce::jmax (1, (int) (durationSec * sampleRate)) : 0;
        stageSamplesLeft = stageTotalSamples;
        gainTargets = {};
        gainTargets.gate = 1.0f;
        const float cg = consonantGain();
        const auto vf = vowelFormants (currentVowel);
        float locus1, locus2;
        locusFormants (currentArt, currentVowel, locus1, locus2);
        const bool palatalised = currentArt == Art::Ky || currentArt == Art::Gy
                              || currentArt == Art::Ny || currentArt == Art::Hy
                              || currentArt == Art::My || currentArt == Art::Ry
                              || currentArt == Art::By || currentArt == Art::Py;
        if (palatalised) { locus1 = 280.0f; locus2 = 2350.0f; }
        const bool voicedStop = currentArt == Art::G || currentArt == Art::D
                             || currentArt == Art::B || currentArt == Art::Gy
                             || currentArt == Art::By;

        switch (newStage)
        {
            case Stage::Closure:
                if (voicedStop)
                {
                    gainTargets.voice = 0.45f * cg;
                    gainTargets.nasal = 0.5f;
                    gainTargets.gate = 0.30f; // low voicing bar only
                }
                else
                {
                    gainTargets.gate = 0.0f; // true silence
                }
                setFormantCurrent (locus1, locus2, vf);
                formantTarget[0] = locus1;
                formantTarget[1] = locus2;
                break;
            case Stage::Burst:
            case Stage::FricationBurst:
            {
                const float amp = (voicedStop ? 0.45f : 0.85f) * cg;
                switch (currentArt)
                {
                    case Art::K: case Art::Ky:
                        // v1.0.2: velar burst was mid-band only at
                        // the same level as t/p and decayed fast,
                        // so ka/ko sounded weak. Stronger mid
                        // crack plus a high component.
                        gainTargets.mid = 1.60f * cg;
                        gainTargets.hp = 0.80f * cg;
                        break;
                    case Art::G: case Art::Gy:
                        gainTargets.mid = 0.95f * cg;
                        gainTargets.hp = 0.40f * cg;
                        break;
                    case Art::T: case Art::D:
                        gainTargets.hp = amp; break;
                    case Art::P: case Art::B: case Art::Py: case Art::By:
                        gainTargets.low = amp; break;
                    case Art::Ch:
                        gainTargets.sh = amp; gainTargets.hp = 0.35f * cg; break;
                    case Art::Ts:
                        gainTargets.mid = amp; gainTargets.hp = 0.35f * cg; break;
                    default: break;
                }
                burstDecayCoeff = std::pow (0.35f,
                    1.0f / (float) juce::jmax (1, stageTotalSamples));
                break;
            }
            case Stage::Frication:
                switch (currentArt)
                {
                    case Art::S:
                        gainTargets.hp = 0.95f * cg; gainTargets.sh = 0.35f * cg; break;
                    case Art::Sh:
                        gainTargets.sh = 1.00f * cg; gainTargets.hp = 0.30f * cg; break;
                    case Art::Z:
                        gainTargets.hp = 0.60f * cg;
                        gainTargets.voice = 0.45f;
                        setFormantCurrent (locus1, locus2, vf);
                        formantTarget[0] = locus1; formantTarget[1] = locus2;
                        break;
                    case Art::J:
                        gainTargets.sh = 0.60f * cg;
                        gainTargets.voice = 0.45f;
                        setFormantCurrent (locus1, locus2, vf);
                        formantTarget[0] = locus1; formantTarget[1] = locus2;
                        break;
                    case Art::H:
                        gainTargets.noiseForm = 0.85f * cg;
                        setFormantTarget (vf);
                        formantTau = 0.010f;
                        break;
                    case Art::Hy:
                        // [c] is a true palatal fricative, not h
                        // plus a vowel: the old code shared the H
                        // branch, so the palatal locus was never
                        // used and hya read as ha. Start the noise
                        // formants at the palatal locus, sweep to
                        // the vowel, and add the palatal friction
                        // band (softer than sh).
                        // But [c] is softer and lower than s: at
                        // sh 0.65 + hp 0.30 hya read as sa-row.
                        // Keep the formant-coloured noise (swept
                        // from the palatal locus) as the body and
                        // only a little friction band on top.
                        gainTargets.noiseForm = 0.95f * cg;
                        gainTargets.sh = 0.22f * cg;
                        gainTargets.hp = 0.05f * cg;
                        setFormantCurrent (locus1, locus2, vf);
                        setFormantTarget (vf);
                        formantTau = 0.022f;
                        break;
                    case Art::F:
                        gainTargets.mid = 0.55f * cg; gainTargets.hp = 0.25f * cg; break;
                    default: break;
                }
                break;
            case Stage::NasalMurmur:
                gainTargets.voice = 0.55f;
                gainTargets.nasal = 0.8f;
                setFormantCurrent (280.0f, 1100.0f, vf);
                formantGain[0] = 1.0f; formantGain[1] = 0.35f;
                formantGain[2] = 0.12f; formantGain[3] = 0.05f; formantGain[4] = 0.02f;
                formantTarget[0] = locus1;
                formantTarget[1] = locus2;
                formantTau = 0.025f;
                break;
            case Stage::GlideSeg:
                gainTargets.voice = 0.90f;
                setFormantCurrent (locus1, locus2, vf);
                setFormantTarget (vf);
                formantTau = juce::jmax (0.008f, durationSec / 3.0f);
                if (currentArt == Art::R || currentArt == Art::Ry)
                {
                    // v1.0.5: F3 dip. A tongue-tip tap pulls F3
                    // down sharply at contact and lets it spring
                    // back into the vowel; without it the segment
                    // is just an amplitude dip and reads as a
                    // stop or a glide. Start F3 low and quiet,
                    // target stays the vowel value set above.
                    formantFreq[2] = juce::jmin (vf.f[2], 1700.0f);
                    formantGain[2] = vf.g[2] * 0.55f;
                }
                break;
            case Stage::Vowel:
            {
                currentVowel = selectedVowel.load();
                const auto vNow = vowelFormants (currentVowel);
                const float breathNorm = juce::jlimit (0.0f, 1.0f, smBreathPct * 0.01f);
                gainTargets.voice = 1.0f - 0.40f * breathNorm * breathNorm;
                gainTargets.noiseForm = breathNoiseLevel();
                setFormantTarget (vNow);
                formantTau = 0.018f;
                const bool afterStop = currentArt == Art::K || currentArt == Art::T
                                    || currentArt == Art::P || currentArt == Art::Ch
                                    || currentArt == Art::Ts || currentArt == Art::Ky
                                    || currentArt == Art::Py;
                if (afterStop)
                {
                    // Velars get stronger, longer aspiration
                    // (v1.0.2); other stops keep the v1.0.1 values.
                    const bool velar = currentArt == Art::K
                                    || currentArt == Art::Ky;
                    aspirationStart = (velar ? 0.60f : 0.25f) * cg;
                    gainTargets.noiseForm = aspirationStart;
                    aspirationTotal = aspirationSamplesLeft =
                        (int) ((velar ? 0.045 : 0.030) * sampleRate);
                    aspirationMidDecay = std::pow (0.1f, 1.0f
                        / (float) juce::jmax (1, aspirationTotal));
                }
                else if (currentArt == Art::R || currentArt == Art::Ry)
                {
                    // Small release noise as the tongue tip leaves
                    // the ridge; without it the tap has no edge.
                    // Before u/e/o it needs to be stronger and
                    // longer, plus a mid-band tick, or ru/re/ro
                    // read as plain vowels.
                    const bool backR = currentArt == Art::R
                                       && currentVowel >= 2;
                    // v1.0.5: stronger release for every r (the
                    // front-vowel rows had none of the mid tick
                    // and vanished word-initially).
                    aspirationStart = (backR ? 0.42f : 0.30f) * cg;
                    gainTargets.mid = (backR ? 0.30f : 0.18f) * cg;
                    const double aspSec = backR ? 0.032 : 0.026;
                    gainTargets.noiseForm = aspirationStart;
                    aspirationTotal = aspirationSamplesLeft =
                        (int) (aspSec * sampleRate);
                    aspirationMidDecay = std::pow (0.1f, 1.0f
                        / (float) juce::jmax (1, aspirationTotal));
                }
                break;
            }
            case Stage::Moraic:
                gainTargets.voice = 0.60f;
                gainTargets.nasal = 0.9f;
                setFormantCurrent (280.0f, 1100.0f, vf);
                formantFreq[2] = 2400.0f;
                formantGain[0] = 1.0f; formantGain[1] = 0.35f;
                formantGain[2] = 0.12f; formantGain[3] = 0.05f; formantGain[4] = 0.02f;
                formantTarget[0] = 280.0f;
                formantTarget[1] = 1100.0f;
                formantTarget[2] = 2400.0f;
                formantGainTarget[0] = 1.0f; formantGainTarget[1] = 0.35f;
                formantGainTarget[2] = 0.12f; formantGainTarget[3] = 0.05f;
                formantGainTarget[4] = 0.02f;
                break;
            case Stage::BreathSeg:
                gainTargets.noiseForm = 1.15f;
                setFormantTarget (vf);
                formantTau = 0.015f;
                break;
            case Stage::TsuSilence:
                gainTargets.gate = 0.0f;
                // v1.0.5: cut faster than the smoothing tails so
                // the gap is heard as silence, and arm a stronger
                // attack on the following consonant (a geminate
                // release is tenser than a plain one).
                gains.gate *= 0.2f;
                globalEnv *= 0.3f;
                tsuBoostPending = true;
                break;
            case Stage::Release:
            case Stage::Idle:
                break;
        }
        if (tsuBoostPending && newStage != Stage::TsuSilence
            && newStage != Stage::Closure)
        {
            if (newStage == Stage::Burst
                || newStage == Stage::FricationBurst
                || newStage == Stage::Frication)
            {
                gainTargets.hp *= 1.35f;
                gainTargets.sh *= 1.35f;
                gainTargets.mid *= 1.35f;
                gainTargets.low *= 1.35f;
                gainTargets.noiseForm *= 1.35f;
                // Keep pending so the vowel-stage aspiration
                // after a stop is boosted too.
                if (newStage == Stage::Frication)
                    tsuBoostPending = false;
            }
            else if (newStage == Stage::Vowel
                     && aspirationSamplesLeft > 0)
            {
                aspirationStart *= 1.3f;
                gainTargets.noiseForm = aspirationStart;
                tsuBoostPending = false;
            }
            else
                tsuBoostPending = false;
        }
    }

    float nextNoise()
    {
        // xorshift32 white noise, -1..1
        noiseState ^= noiseState << 13;
        noiseState ^= noiseState >> 17;
        noiseState ^= noiseState << 5;
        return (float) ((std::int32_t) noiseState) * (1.0f / 2147483648.0f);
    }

    // Engine level calibration (measured with the test harness:
    // single voice, vowel a, note 60, defaults; see PROGRESS.md).
    static constexpr float fofLevel = 0.85f;
    static constexpr float vosimLevel = 0.50f;
    static constexpr float pafLevel = 0.40f;

    double sampleRate = 44100.0;
    ChoirParams params;

    // Smoothed parameter copies.
    float smFormantPct = 0, smBandwidthPct = 100, smGrain = 50;
    float smBrightness = 50, smBreathPct = 20, smDetuneCents = 12;
    float smWidthPct = 60, smOutputGain = 1.0f;

    std::atomic<int> selectedCons { (int) Cons::None };
    std::atomic<int> selectedVowel { 0 };
    std::atomic<int> selectedSpecial { (int) Special::None };
    std::atomic<bool> palatalPending { false };
    std::atomic<bool> vowelMorphPending { false };

    std::array<NoteVoice, maxVoices> voices {};
    std::array<Grain, grainPoolSize> grains {};
    std::array<int, grainPoolSize> activeGrains {};
    int activeGrainCount = 0;
    int grainCursor = 0;
    // Cached smoothing coefficients (set in prepare()).
    float coeffParam = 0.0f, coeffGain = 0.0f, coeffGate = 0.0f;
    float coeffEnvAttack = 0.0f, coeffEnvRelease = 0.0f;
    float coeffVoiceAttack = 0.0f, coeffVoiceRelease = 0.0f;
    float coeffFormant = 0.0f, cachedFormantTau = -1.0f;
    float coeffGlide = 0.0f, cachedGlideMs = -1.0f;
    float cachedOutputDb = 1.0e30f, cachedOutputGain = 1.0f;
    std::uint64_t grainLaunchCount = 0;
    std::uint64_t onsetCounter = 0;
    int articulationCount = 0;

    std::array<int, 32> heldNotes {};
    int heldCount = 0;

    Stage stage = Stage::Idle;
    Art currentArt = Art::None;
    int currentVowel = 0;
    int stageSamplesLeft = 0;
    int stageTotalSamples = 0;
    float burstDecayCoeff = 1.0f;
    int aspirationSamplesLeft = 0;
    int aspirationTotal = 1;
    float aspirationStart = 0.0f;
    float aspirationMidDecay = 1.0f;
    bool tsuBoostPending = false; // geminate attack boost (v1.0.5)

    Gains gains, gainTargets;
    float globalEnv = 0.0f;
    float formantFreq[5] = { 730, 1090, 2440, 3400, 4500 };
    float formantTarget[5] = { 730, 1090, 2440, 3400, 4500 };
    float formantGain[5] = { 1.0f, 0.55f, 0.30f, 0.16f, 0.08f };
    float formantGainTarget[5] = { 1.0f, 0.55f, 0.30f, 0.16f, 0.08f };
    float formantTau = 0.018f;

    float pitchBend = 0.0f, pitchBendTarget = 0.0f;
    float modWheel = 0.0f;
    float expression = 1.0f, expressionTarget = 1.0f;
    std::uint32_t noiseState = 0x12345678u;
    int noiseFormCoeffCountdown = 0;

    Biquad noiseHp, noiseSh, noiseMid, noiseLow;
    std::array<Biquad, 3> noiseFormFilters;
};

} // namespace keisoplug

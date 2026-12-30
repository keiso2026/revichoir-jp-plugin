// Headless DSP tests for ReviChoir JP (SPEC section 9).
// Build with -DREVICHOIR_BUILD_TESTS=ON and run from the project
// folder (the example-MIDI test reads examples/). With
// --render-samples [dir] it instead writes the listening WAVs
// (vowel morph / consonant phrase / chord / engine comparison).
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/ParameterSnapshot.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

namespace
{
constexpr double SR = 48000.0;
int failures = 0;
int checks = 0;
void check (bool ok, const juce::String& what)
{
    ++checks;
    std::printf ("%s %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}
using P = ReviChoirAudioProcessor;
void setParam (P& p, const char* id, float v)
{
    if (auto* pr = p.getValueTreeState().getParameter (id))
        pr->setValueNotifyingHost (pr->convertTo0to1 (v));
}
float getParam (P& p, const char* id)
{
    return p.getValueTreeState().getRawParameterValue (id)->load();
}

struct Ev { int sample; juce::MidiMessage msg; };
Ev noteOnAt (double t, int note, float vel = 0.9f, double sr = SR)
{ return { (int) std::llround (t * sr), juce::MidiMessage::noteOn (1, note, vel) }; }
Ev noteOffAt (double t, int note, double sr = SR)
{ return { (int) std::llround (t * sr), juce::MidiMessage::noteOff (1, note) }; }
Ev ccAt (double t, int cc, int value, double sr = SR)
{ return { (int) std::llround (t * sr),
           juce::MidiMessage::controllerEvent (1, cc, value) }; }

// Renders scheduled MIDI events through the processor.
juce::AudioBuffer<float> renderEvents (P& proc, std::vector<Ev> events,
                                       double seconds, double sr = SR)
{
    std::stable_sort (events.begin(), events.end(),
                      [] (const Ev& a, const Ev& b) { return a.sample < b.sample; });
    const int total = (int) std::llround (seconds * sr);
    juce::AudioBuffer<float> out (2, juce::jmax (1, total));
    out.clear();
    const int bs = 512;
    juce::AudioBuffer<float> buf (2, bs);
    size_t ei = 0;
    for (int pos = 0; pos < total; pos += bs)
    {
        const int n = juce::jmin (bs, total - pos);
        buf.clear();
        juce::MidiBuffer midi;
        while (ei < events.size() && events[ei].sample < pos + n)
        {
            midi.addEvent (events[ei].msg,
                           juce::jlimit (0, n - 1, events[ei].sample - pos));
            ++ei;
        }
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), 2, n);
        proc.processBlock (view, midi);
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom (ch, pos, view, ch, 0, n);
    }
    return out;
}

struct Stats { double peak = 0, rms = 0, mean = 0; bool finite = true; };
Stats statsOf (const juce::AudioBuffer<float>& buf, double t0 = 0.0,
               double t1 = -1.0, double sr = SR)
{
    const int a = juce::jlimit (0, buf.getNumSamples(), (int) (t0 * sr));
    const int b = t1 < 0 ? buf.getNumSamples()
                         : juce::jlimit (a, buf.getNumSamples(), (int) (t1 * sr));
    Stats s;
    double sum = 0, sumSq = 0;
    long long count = 0;
    for (int n = a; n < b; ++n)
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            const float v = buf.getSample (ch, n);
            if (! std::isfinite (v)) s.finite = false;
            s.peak = std::max (s.peak, (double) std::abs (v));
            sum += v; sumSq += (double) v * v; ++count;
        }
    if (count > 0)
    {
        s.mean = sum / (double) count;
        s.rms = std::sqrt (sumSq / (double) count);
    }
    return s;
}

// Mono mixdown segment for spectral analysis.
std::vector<float> monoSegment (const juce::AudioBuffer<float>& buf,
                                double t0, int numSamples, double sr = SR)
{
    std::vector<float> seg ((size_t) numSamples, 0.0f);
    const int a = (int) (t0 * sr);
    for (int n = 0; n < numSamples; ++n)
    {
        const int idx = a + n;
        if (idx >= 0 && idx < buf.getNumSamples())
            seg[(size_t) n] = 0.5f * (buf.getSample (0, idx) + buf.getSample (1, idx));
    }
    return seg;
}

// Iterative FFT magnitude spectrum (Hann window), size power of 2.
std::vector<double> magnitudeSpectrum (std::vector<float> x)
{
    const int n = (int) x.size();
    for (int i = 0; i < n; ++i)
        x[(size_t) i] *= 0.5f * (1.0f - std::cos (2.0f * juce::MathConstants<float>::pi
                                                   * (float) i / (float) (n - 1)));
    std::vector<std::complex<double>> a ((size_t) n);
    for (int i = 0; i < n; ++i)
        a[(size_t) i] = x[(size_t) i];
    // Bit-reversal permutation.
    for (int i = 1, j = 0; i < n; ++i)
    {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap (a[(size_t) i], a[(size_t) j]);
    }
    for (int len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * juce::MathConstants<double>::pi / len;
        const std::complex<double> wlen (std::cos (ang), std::sin (ang));
        for (int i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0, 0.0);
            for (int j = 0; j < len / 2; ++j)
            {
                const auto u = a[(size_t) (i + j)];
                const auto v = a[(size_t) (i + j + len / 2)] * w;
                a[(size_t) (i + j)] = u + v;
                a[(size_t) (i + j + len / 2)] = u - v;
                w *= wlen;
            }
        }
    }
    std::vector<double> mag ((size_t) (n / 2));
    for (int i = 0; i < n / 2; ++i)
        mag[(size_t) i] = std::abs (a[(size_t) i]);
    return mag;
}

// Peak frequency/magnitude inside [lo, hi] Hz.
std::pair<double, double> peakInBand (const std::vector<double>& mag,
                                      double lo, double hi, double sr = SR)
{
    const double binHz = sr / (2.0 * (double) mag.size());
    const int a = juce::jlimit (1, (int) mag.size() - 1, (int) (lo / binHz));
    const int b = juce::jlimit (a, (int) mag.size() - 1, (int) (hi / binHz));
    int best = a;
    for (int i = a; i <= b; ++i)
        if (mag[(size_t) i] > mag[(size_t) best])
            best = i;
    return { best * binHz, mag[(size_t) best] };
}

// Non-harmonic (aliasing + leakage) energy relative to harmonic
// energy, in dB. Bins within +-2 of a harmonic count as harmonic.
double aliasRatioDb (const std::vector<double>& mag, double f0, double sr = SR)
{
    const double binHz = sr / (2.0 * (double) mag.size());
    double harm = 0, other = 0;
    for (int i = 1; i < (int) mag.size(); ++i)
    {
        const double f = i * binHz;
        if (f < 80.0 || f > 20000.0)
            continue;
        const double k = std::round (f / f0);
        const bool isHarm = k >= 1 && std::abs (f - k * f0) <= 2.5 * binHz;
        const double e = mag[(size_t) i] * mag[(size_t) i];
        if (isHarm) harm += e; else other += e;
    }
    return 10.0 * std::log10 (juce::jmax (1.0e-20, other) / juce::jmax (1.0e-20, harm));
}

double spectralCentroid (const std::vector<double>& mag, double lo, double hi,
                         double sr = SR)
{
    const double binHz = sr / (2.0 * (double) mag.size());
    double num = 0, den = 0;
    for (int i = 1; i < (int) mag.size(); ++i)
    {
        const double f = i * binHz;
        if (f < lo || f > hi)
            continue;
        num += f * mag[(size_t) i];
        den += mag[(size_t) i];
    }
    return den > 0 ? num / den : 0.0;
}

// Fresh processor with measurement-friendly settings.
std::unique_ptr<P> makeProc (int engine, double sr = SR)
{
    auto p = std::make_unique<P>();
    p->prepareToPlay (sr, 512);
    setParam (*p, P::engineParameterID, (float) engine);
    setParam (*p, P::voicesParameterID, 1.0f);
    setParam (*p, P::detuneParameterID, 0.0f);
    setParam (*p, P::widthParameterID, 0.0f);
    setParam (*p, P::breathParameterID, 0.0f);
    setParam (*p, P::vibratoDepthParameterID, 0.0f);
    return p;
}
const char* engineName (int e) { return e == 0 ? "FOF" : e == 1 ? "VOSIM" : "PAF"; }
const int vowelSelectorNote[5] = { 12, 14, 16, 17, 19 }; // a i u e o

bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& buf)
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::WavAudioFormat format;
    std::unique_ptr<juce::FileOutputStream> stream (file.createOutputStream());
    if (stream == nullptr)
        return false;
    std::unique_ptr<juce::AudioFormatWriter> writer (
        format.createWriterFor (stream.get(), SR, 2, 16, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release();
    return writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
}

// Three words containing hya/hyu/hyo, FOF then PAF:
// hyakka-jiten / hyuuman / seiseki-hyou. Selector notes:
// none=24 g=25 k=26 z=27 h=33 m=35 t=29 palatal=39
// moraic-n=40 small-tsu=41; vowels a=12 i=14 u=16 e=17 o=19.
juce::AudioBuffer<float> renderHyaPhrases()
{
    struct Syl { int consNote; int vowelNote; bool palatal;
                 int pitch; double dur; };
    // consNote < 0: special selector only (tsu / moraic n),
    // vowelNote < 0: keep current vowel.
    const std::vector<std::vector<Syl>> words = {
        // hya-kka-ji-te-n (ji = z + i allophone)
        { { 33, 12, true, 64, 0.32 }, { -41, -1, false, 64, 0.18 },
          { 26, 12, false, 62, 0.32 }, { 27, 14, false, 62, 0.32 },
          { 29, 17, false, 60, 0.32 }, { -40, -1, false, 59, 0.34 } },
        // hyuu-ma-n (long u held on one note)
        { { 33, 16, true, 64, 0.64 }, { 35, 12, false, 62, 0.32 },
          { -40, -1, false, 60, 0.36 } },
        // se-i-se-ki-hyo-u (i / u are vowel-only morae)
        { { 28, 17, false, 64, 0.32 }, { 24, 14, false, 64, 0.32 },
          { 28, 17, false, 62, 0.32 }, { 26, 14, false, 62, 0.32 },
          { 33, 19, true, 60, 0.32 }, { 24, 16, false, 59, 0.40 } },
    };
    const double wordGap = 0.50;
    double oneEngine = 0.10;
    for (const auto& w : words)
    {
        for (const auto& s : w)
            oneEngine += s.dur;
        oneEngine += wordGap;
    }
    oneEngine += 0.30; // tail
    juce::AudioBuffer<float> all (2, (int) std::llround (2.0 * oneEngine * SR));
    all.clear();
    int writePos = 0;
    for (int engine : { 0, 2 }) // FOF, PAF
    {
        P p; p.prepareToPlay (SR, 512);
        setParam (p, P::engineParameterID, (float) engine);
        std::vector<Ev> ev;
        double t = 0.10;
        for (const auto& w : words)
        {
            for (const auto& s : w)
            {
                if (s.palatal)
                    ev.push_back (noteOnAt (t, 39));
                ev.push_back (noteOnAt (t, std::abs (s.consNote)));
                if (s.vowelNote >= 0)
                    ev.push_back (noteOnAt (t, s.vowelNote));
                ev.push_back (noteOnAt (t + 0.02, s.pitch, 0.9f));
                ev.push_back (noteOffAt (t + s.dur - 0.03, s.pitch));
                t += s.dur;
            }
            t += wordGap;
        }
        auto buf = renderEvents (p, ev, oneEngine);
        const int n = juce::jmin (buf.getNumSamples(),
                                  all.getNumSamples() - writePos);
        for (int ch = 0; ch < 2; ++ch)
            all.copyFrom (ch, writePos, buf, ch, 0, n);
        writePos += (int) std::llround (oneEngine * SR);
    }
    return all;
}

// Word/sentence renders for the Gemini listening check
// (gemini-listening-check.md) and the r-row / sokuon A/B.
// Syllables are romaji tokens; "Q" is the small tsu, "N" the
// moraic n. Selector notes: none=24 g=25 k=26 z=27 s=28 t=29
// d=30 n=31 b=32 h=33 p=34 m=35 y=36 r=37 w=38 palatal=39
// moraic-n=40 small-tsu=41; vowels a=12 i=14 u=16 e=17 o=19.
juce::AudioBuffer<float> renderRomajiLines (
    const std::vector<juce::String>& lines, double moraSec,
    double gapSec)
{
    auto consNote = [] (char c) -> int
    {
        switch (c)
        {
            case 'g': return 25; case 'k': return 26;
            case 'z': case 'j': return 27; case 's': return 28;
            case 't': return 29; case 'd': return 30;
            case 'n': return 31; case 'b': return 32;
            case 'h': case 'f': return 33; case 'p': return 34;
            case 'm': return 35; case 'y': return 36;
            case 'r': return 37; case 'w': return 38;
            default: return 24;
        }
    };
    auto vowelNote = [] (char c) -> int
    {
        switch (c)
        {
            case 'a': return 12; case 'i': return 14;
            case 'u': return 16; case 'e': return 17;
            default: return 19; // o
        }
    };
    std::vector<Ev> ev;
    double t = 0.10;
    int moraIndex = 0;
    const int pitches[4] = { 62, 64, 61, 63 };
    for (const auto& line : lines)
    {
        auto tokens = juce::StringArray::fromTokens (line, " ", "");
        for (const auto& tok : tokens)
        {
            const int pitch = pitches[moraIndex++ % 4];
            if (tok == "Q" || tok == "N")
            {
                ev.push_back (noteOnAt (t, tok == "Q" ? 41 : 40));
            }
            else
            {
                const auto s = tok.toStdString();
                const char vowel = s.back();
                juce::String cons = tok.dropLastCharacters (1);
                bool palatal = false;
                int cn = 24;
                if (cons == "sh")      { cn = 28; palatal = true; }
                else if (cons == "ch") { cn = 29; }
                else if (cons == "ts") { cn = 29; }
                else if (cons.length() == 2 && cons[1] == 'y')
                {
                    cn = consNote ((char) cons[0]);
                    palatal = true;
                }
                else if (cons.isNotEmpty())
                    cn = consNote ((char) cons[0]);
                if (palatal)
                    ev.push_back (noteOnAt (t, 39));
                ev.push_back (noteOnAt (t, cn));
                ev.push_back (noteOnAt (t, vowelNote (vowel)));
            }
            ev.push_back (noteOnAt (t + 0.02, pitch, 0.9f));
            ev.push_back (noteOffAt (t + moraSec - 0.03, pitch));
            t += moraSec;
        }
        t += gapSec;
    }
    P p; p.prepareToPlay (SR, 512); // FOF default preset
    return renderEvents (p, ev, t + 0.40);
}

int renderGeminiCheck (const juce::File& dir)
{
    dir.createDirectory();
    const std::vector<juce::String> words = {
        "ko bu na", "kyo bu na", "sa ku ra", "ra ku da",
        "ri N go", "ryu u", "ryo u ri", "hya ku", "hyo u",
        "de N sha", "ga Q ko u", "shi N bu N", "tsu ku e",
        "fu ji sa N", "chi zu", "ji ka N", "ha na bi",
        "yu ki", "so ra", "de N wa", "ki Q pu", "re mo N",
        "ro ku ga tsu", "byo u i N",
    };
    const std::vector<juce::String> sentences = {
        "kyo u wa i i te N ki de su ne",
        "hya ku e N no ri N go o ka i ma shi ta",
        "sa ku ra no ha na ga sa ki ma shi ta",
        "ryo u ri o ta be te de N sha de ka e ri ma su",
    };
    const std::vector<juce::String> compare = {
        "ra ri ru re ro", "rya ryu ryo", "sa ku ra", "ra ku da",
        "ri N go", "ryo u ri", "so ra", "re mo N",
        "ro ku ga tsu", "ki Q pu", "ga Q ko u", "ki Q te",
        "za Q shi", "ga Q ki",
    };
    int ok = 0;
    ok += writeWav (dir.getChildFile ("gemini-check-words.wav"),
                    renderRomajiLines (words, 0.34, 0.90)) ? 1 : 0;
    ok += writeWav (dir.getChildFile ("gemini-check-sentences.wav"),
                    renderRomajiLines (sentences, 0.32, 1.20)) ? 1 : 0;
    ok += writeWav (dir.getChildFile ("r-tsu-compare.wav"),
                    renderRomajiLines (compare, 0.34, 0.70)) ? 1 : 0;
    std::printf ("wrote %d/3 gemini-check WAVs to %s\n", ok,
                 dir.getFullPathName().toRawUTF8());
    return ok == 3 ? 0 : 1;
}

int renderSamples (const juce::File& dir)
{
    dir.createDirectory();
    int written = 0;
    // 1. Vowel morph a-i-u-e-o on one held note (default preset).
    {
        P p; p.prepareToPlay (SR, 512);
        std::vector<Ev> ev;
        ev.push_back (noteOnAt (0.05, 12));       // vowel a
        ev.push_back (noteOnAt (0.10, 60, 0.85f));
        const int sel[4] = { 14, 16, 17, 19 };    // i u e o
        for (int i = 0; i < 4; ++i)
            ev.push_back (noteOnAt (0.85 + 0.75 * i, sel[i]));
        ev.push_back (noteOnAt (3.85, 12));
        ev.push_back (noteOffAt (4.45, 60));
        auto buf = renderEvents (p, ev, 4.9);
        if (writeWav (dir.getChildFile ("vowel-morph.wav"), buf)) ++written;
    }
    // 2. Consonant phrase: ka shi tsu ji fu (selector + melody).
    {
        P p; p.prepareToPlay (SR, 512);
        struct Syl { int consNote; int vowelNote; int pitch; };
        // k=26, s=28 + i, t=29 + u, z=27 + i, h=33 + u
        const Syl phrase[5] = { { 26, 12, 60 }, { 28, 14, 62 }, { 29, 16, 64 },
                                { 27, 14, 65 }, { 33, 16, 67 } };
        std::vector<Ev> ev;
        double t = 0.10;
        for (const auto& s : phrase)
        {
            ev.push_back (noteOnAt (t, s.consNote));
            ev.push_back (noteOnAt (t, s.vowelNote));
            ev.push_back (noteOnAt (t + 0.02, s.pitch, 0.9f));
            ev.push_back (noteOffAt (t + 0.42, s.pitch));
            t += 0.50;
        }
        auto buf = renderEvents (p, ev, t + 0.4);
        if (writeWav (dir.getChildFile ("consonant-phrase.wav"), buf)) ++written;
    }
    // 3. Chord: C major, first note articulates "ka", others join,
    //    vowel morphs a -> o -> a.
    {
        P p; p.prepareToPlay (SR, 512);
        std::vector<Ev> ev;
        ev.push_back (noteOnAt (0.05, 26)); // k
        ev.push_back (noteOnAt (0.05, 12)); // a
        ev.push_back (noteOnAt (0.10, 60, 0.9f));
        ev.push_back (noteOnAt (0.16, 64, 0.8f));
        ev.push_back (noteOnAt (0.22, 67, 0.8f));
        ev.push_back (noteOnAt (0.28, 72, 0.7f));
        ev.push_back (noteOnAt (1.30, 19)); // o
        ev.push_back (noteOnAt (2.20, 12)); // a
        for (int n : { 60, 64, 67, 72 })
            ev.push_back (noteOffAt (3.10, n));
        auto buf = renderEvents (p, ev, 3.7);
        if (writeWav (dir.getChildFile ("chord.wav"), buf)) ++written;
    }
    // 4. Engine comparison: same short phrase FOF / VOSIM / PAF.
    {
        juce::AudioBuffer<float> all (2, (int) (7.5 * SR));
        all.clear();
        int writePos = 0;
        for (int engine = 0; engine < 3; ++engine)
        {
            P p; p.prepareToPlay (SR, 512);
            setParam (p, P::engineParameterID, (float) engine);
            std::vector<Ev> ev;
            const int pitches[3] = { 60, 64, 67 };
            const int cons[3] = { 26, 28, 29 };   // k, s, t
            const int vows[3] = { 12, 14, 16 };   // a, i, u
            double t = 0.10;
            for (int i = 0; i < 3; ++i)
            {
                ev.push_back (noteOnAt (t, cons[i]));
                ev.push_back (noteOnAt (t, vows[i]));
                ev.push_back (noteOnAt (t + 0.02, pitches[i], 0.9f));
                ev.push_back (noteOffAt (t + 0.55, pitches[i]));
                t += 0.65;
            }
            auto buf = renderEvents (p, ev, 2.3);
            const int n = juce::jmin (buf.getNumSamples(),
                                      all.getNumSamples() - writePos);
            for (int ch = 0; ch < 2; ++ch)
                all.copyFrom (ch, writePos, buf, ch, 0, n);
            writePos += (int) (2.5 * SR);
        }
        if (writeWav (dir.getChildFile ("engine-compare.wav"), all)) ++written;
    }
    // 5. v1.0.1 locus check: ko-bu-na vs kyo-bu-na, FOF then PAF.
    {
        juce::AudioBuffer<float> all (2, (int) (7.2 * SR));
        all.clear();
        int writePos = 0;
        const int engines[2] = { 0, 2 }; // FOF, PAF
        for (int engine : engines)
            for (int palatal = 0; palatal < 2; ++palatal)
            {
                P p; p.prepareToPlay (SR, 512);
                setParam (p, P::engineParameterID, (float) engine);
                // k=26, b=32, n=31, palatal modifier=39;
                // vowels o=19, u=16, a=12.
                struct Syl { int consNote; int vowelNote; int pitch; bool pal; };
                const Syl phrase[3] = { { 26, 19, 60, palatal != 0 },
                                        { 32, 16, 62, false },
                                        { 31, 12, 64, false } };
                std::vector<Ev> ev;
                double t = 0.10;
                for (const auto& s : phrase)
                {
                    if (s.pal)
                        ev.push_back (noteOnAt (t, 39));
                    ev.push_back (noteOnAt (t, s.consNote));
                    ev.push_back (noteOnAt (t, s.vowelNote));
                    ev.push_back (noteOnAt (t + 0.02, s.pitch, 0.9f));
                    ev.push_back (noteOffAt (t + 0.42, s.pitch));
                    t += 0.50;
                }
                auto buf = renderEvents (p, ev, 1.8);
                const int n = juce::jmin (buf.getNumSamples(),
                                          all.getNumSamples() - writePos);
                for (int ch = 0; ch < 2; ++ch)
                    all.copyFrom (ch, writePos, buf, ch, 0, n);
                writePos += (int) (1.8 * SR);
            }
        if (writeWav (dir.getChildFile ("kobuna-vs-kyobuna.wav"), all))
            ++written;
    }
    // 6. v1.0.2 ka-row check: ka-ki-ku-ke-ko then ko-bu-na,
    //    FOF then PAF.
    {
        juce::AudioBuffer<float> all (2, (int) (10.4 * SR));
        all.clear();
        int writePos = 0;
        const int engines[2] = { 0, 2 }; // FOF, PAF
        for (int engine : engines)
        {
            P p; p.prepareToPlay (SR, 512);
            setParam (p, P::engineParameterID, (float) engine);
            // k=26, b=32, n=31; vowels a=12 i=14 u=16 e=17 o=19.
            struct Syl { int consNote; int vowelNote; int pitch; };
            const Syl phrase[8] = { { 26, 12, 60 }, { 26, 14, 62 },
                                    { 26, 16, 64 }, { 26, 17, 65 },
                                    { 26, 19, 67 }, { 26, 19, 60 },
                                    { 32, 16, 62 }, { 31, 12, 64 } };
            std::vector<Ev> ev;
            double t = 0.10;
            for (const auto& s : phrase)
            {
                ev.push_back (noteOnAt (t, s.consNote));
                ev.push_back (noteOnAt (t, s.vowelNote));
                ev.push_back (noteOnAt (t + 0.02, s.pitch, 0.9f));
                ev.push_back (noteOffAt (t + 0.42, s.pitch));
                t += 0.60;
            }
            auto buf = renderEvents (p, ev, 5.2);
            const int n = juce::jmin (buf.getNumSamples(),
                                      all.getNumSamples() - writePos);
            for (int ch = 0; ch < 2; ++ch)
                all.copyFrom (ch, writePos, buf, ch, 0, n);
            writePos += (int) (5.2 * SR);
        }
        if (writeWav (dir.getChildFile ("ka-row-check.wav"), all))
            ++written;
    }
    // 6b. v1.0.2 extra check: ra-ri-ru-re-ro, hya-hyu-hyo,
    //     rya-ryu-ryo, FOF then PAF.
    {
        juce::AudioBuffer<float> all (2, (int) (13.2 * SR));
        all.clear();
        int writePos = 0;
        const int engines[2] = { 0, 2 }; // FOF, PAF
        for (int engine : engines)
        {
            P p; p.prepareToPlay (SR, 512);
            setParam (p, P::engineParameterID, (float) engine);
            // r=37, h=33, palatal=39; vowels a=12 i=14 u=16 e=17 o=19.
            struct Syl { int consNote; int vowelNote; bool pal; };
            const Syl phrase[11] = { { 37, 12, false }, { 37, 14, false },
                                     { 37, 16, false }, { 37, 17, false },
                                     { 37, 19, false }, { 33, 12, true },
                                     { 33, 16, true },  { 33, 19, true },
                                     { 37, 12, true },  { 37, 16, true },
                                     { 37, 19, true } };
            std::vector<Ev> ev;
            double t = 0.10;
            for (const auto& s : phrase)
            {
                if (s.pal)
                    ev.push_back (noteOnAt (t, 39));
                ev.push_back (noteOnAt (t, s.consNote));
                ev.push_back (noteOnAt (t, s.vowelNote));
                ev.push_back (noteOnAt (t + 0.02, 60, 0.9f));
                ev.push_back (noteOffAt (t + 0.42, 60));
                t += 0.55;
            }
            auto buf = renderEvents (p, ev, 6.6);
            const int n = juce::jmin (buf.getNumSamples(),
                                      all.getNumSamples() - writePos);
            for (int ch = 0; ch < 2; ++ch)
                all.copyFrom (ch, writePos, buf, ch, 0, n);
            writePos += (int) (6.6 * SR);
        }
        if (writeWav (dir.getChildFile ("r-hy-ry-check.wav"), all))
            ++written;
    }
    // 7/8. Syllable chart (v1.0.2 request): every gojuon row,
    // palatal rows, voiced rows and the p-row, FOF and PAF.
    // All through the real MIDI selector path (consonant /
    // vowel / palatal / moraic-n selector notes + pitch 60).
    {
        // Selector notes: none=24 g=25 k=26 z=27 s=28 t=29 d=30
        // n=31 b=32 h=33 p=34 m=35 y=36 r=37 w=38 palatal=39
        // moraic-n=40; vowels a=12 i=14 u=16 e=17 o=19.
        struct Syl { int consNote; int vowelNote; bool palatal; };
        std::vector<Syl> chart;
        auto row5 = [&chart] (int cons, bool pal = false)
        {
            for (int v : { 12, 14, 16, 17, 19 })
                chart.push_back ({ cons, v, pal });
        };
        auto rowPal = [&chart] (int cons)   // ya/yu/yo columns
        {
            for (int v : { 12, 16, 19 })
                chart.push_back ({ cons, v, true });
        };
        row5 (24);                          // a i u e o
        for (int c : { 26, 28, 29, 31, 33, 35 }) row5 (c); // ka sa ta na ha ma
        for (int v : { 12, 16, 19 }) chart.push_back ({ 36, v, false }); // ya yu yo
        row5 (37);                          // ra ri ru re ro
        chart.push_back ({ 38, 12, false }); // wa
        chart.push_back ({ 38, 19, false }); // wo
        chart.push_back ({ 40, 12, false }); // moraic n (special)
        for (int c : { 26, 28, 29, 31, 33, 35, 37 }) rowPal (c); // kya sha cha nya hya mya rya
        for (int c : { 25, 27, 30, 32 }) row5 (c);  // ga za da ba
        row5 (34);                          // pa pi pu pe po
        for (int c : { 25, 27, 32, 34 }) rowPal (c); // gya ja bya pya
        const double step = 0.55;
        const double total = 0.2 + step * (double) chart.size() + 0.4;
        const int engines[2] = { 0, 2 }; // FOF, PAF
        const char* names[2] = { "syllable-chart-fof.wav",
                                 "syllable-chart-paf.wav" };
        for (int e = 0; e < 2; ++e)
        {
            P p; p.prepareToPlay (SR, 512);
            setParam (p, P::engineParameterID, (float) engines[e]);
            std::vector<Ev> ev;
            double t = 0.10;
            for (const auto& s : chart)
            {
                if (s.palatal)
                    ev.push_back (noteOnAt (t, 39));
                ev.push_back (noteOnAt (t, s.consNote));
                ev.push_back (noteOnAt (t, s.vowelNote));
                ev.push_back (noteOnAt (t + 0.02, 60, 0.9f));
                ev.push_back (noteOffAt (t + 0.42, 60));
                t += step;
            }
            auto buf = renderEvents (p, ev, total);
            if (writeWav (dir.getChildFile (names[e]), buf))
                ++written;
            std::printf ("INFO syllable chart %s: %d syllables, %.1f s\n",
                         names[e], (int) chart.size(), total);
        }
    }
    // 8b. v1.0.3 CC demo: held "ka" chord while CC74 (formant),
    //     CC23 (breath), CC22 (brightness), CC28 (width) and
    //     CC27 (detune) sweep, then settle back.
    {
        P p; p.prepareToPlay (SR, 512);
        std::vector<Ev> ev;
        ev.push_back (noteOnAt (0.05, 26)); // k
        ev.push_back (noteOnAt (0.05, 12)); // a
        for (int n : { 59, 62, 66, 71 })    // B minor chord
            ev.push_back (noteOnAt (0.10, n, 0.85f));
        auto sweep = [&ev] (int cc, double t0, double t1, int v0, int v1)
        {
            const int steps = 40;
            for (int i = 0; i <= steps; ++i)
            {
                const double t = t0 + (t1 - t0) * i / steps;
                const int v = v0 + (v1 - v0) * i / steps;
                ev.push_back (ccAt (t, cc, juce::jlimit (0, 127, v)));
            }
        };
        sweep (74, 0.6, 2.2, 64, 110);   // formant up (smaller voice)
        sweep (23, 2.2, 3.4, 25, 110);   // breath up
        sweep (22, 3.4, 4.6, 64, 120);   // brightness up
        sweep (28, 4.6, 5.6, 76, 127);   // width full
        sweep (27, 5.6, 6.6, 51, 120);   // detune wide
        sweep (74, 6.6, 8.0, 110, 40);   // formant down (deeper)
        sweep (23, 6.6, 8.0, 110, 25);
        for (int n : { 59, 62, 66, 71 })
            ev.push_back (noteOffAt (8.4, n));
        auto buf = renderEvents (p, ev, 8.9);
        if (writeWav (dir.getChildFile ("cc-demo.wav"), buf)) ++written;
        std::printf ("INFO cc-demo rms %.4f peak %.3f\n",
                     statsOf (buf).rms, statsOf (buf).peak);
    }
    // 9. Hya phrases (listening check): hyakka-jiten,
    //    hyuuman, seiseki-hyou -- FOF then PAF, through the
    //    real MIDI selector path.
    if (writeWav (dir.getChildFile ("hya-phrases.wav"),
                  renderHyaPhrases()))
        ++written;
    std::printf ("wrote %d sample WAVs to %s\n", written,
                 dir.getFullPathName().toRawUTF8());
    return written == 11 ? 0 : 1;
}

// Renders a slice of an example MIDI file (FOF, default preset)
// for listening checks: --render-midi in.mid out.wav bpm
// skipBars bars beatsPerBar. Timestamps in the file are ticks;
// the slice starts at skipBars and runs for bars bars.
int renderMidiFile (const juce::File& in, const juce::File& out,
                    double bpm, int skipBars, int bars, int beatsPerBar)
{
    juce::FileInputStream stream (in);
    juce::MidiFile midi;
    if (! stream.openedOk() || ! midi.readFrom (stream))
    {
        std::printf ("FAILED to read %s\n", in.getFullPathName().toRawUTF8());
        return 1;
    }
    const int ppq = midi.getTimeFormat();
    if (ppq <= 0)
    {
        std::printf ("FAILED: SMPTE time format not supported\n");
        return 1;
    }
    const double secPerTick = 60.0 / bpm / (double) ppq;
    const double startTick = (double) skipBars * beatsPerBar * ppq;
    const double endTick = startTick + (double) bars * beatsPerBar * ppq;
    std::vector<Ev> ev;
    for (int t = 0; t < midi.getNumTracks(); ++t)
    {
        const auto* seq = midi.getTrack (t);
        for (int i = 0; i < seq->getNumEvents(); ++i)
        {
            const auto& msg = seq->getEventPointer (i)->message;
            const double tick = msg.getTimeStamp();
            if (tick < startTick - ppq || tick >= endTick)
                continue; // keep selector pickups just before the slice
            if (! (msg.isNoteOn() || msg.isNoteOff()))
                continue;
            const double sec = juce::jmax (0.0, (tick - startTick) * secPerTick);
            ev.push_back ({ (int) std::llround ((sec + 0.05) * SR), msg });
        }
    }
    P p; p.prepareToPlay (SR, 512);
    const double seconds = (endTick - startTick) * secPerTick + 0.6;
    auto buf = renderEvents (p, ev, seconds);
    const bool ok = writeWav (out, buf);
    std::printf ("%s %s (%.1f s, %d events)\n", ok ? "wrote" : "FAILED",
                 out.getFullPathName().toRawUTF8(), seconds, (int) ev.size());
    return ok ? 0 : 1;
}
} // namespace

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    for (int i = 1; i < argc; ++i)
        if (juce::String (argv[i]) == "--render-samples")
        {
            const auto dir = i + 1 < argc
                ? juce::File (argv[i + 1])
                : juce::File::getCurrentWorkingDirectory().getChildFile ("samples");
            return renderSamples (dir);
        }
    for (int i = 1; i < argc; ++i)
        if (juce::String (argv[i]) == "--render-hya-phrases")
        {
            const auto dir = i + 1 < argc
                ? juce::File (argv[i + 1])
                : juce::File::getCurrentWorkingDirectory().getChildFile ("samples");
            dir.createDirectory();
            const bool ok = writeWav (dir.getChildFile ("hya-phrases.wav"),
                                      renderHyaPhrases());
            std::printf ("%s hya-phrases.wav\n", ok ? "wrote" : "FAILED");
            return ok ? 0 : 1;
        }
    for (int i = 1; i < argc; ++i)
        if (juce::String (argv[i]) == "--render-gemini-check")
        {
            const auto dir = i + 1 < argc
                ? juce::File (argv[i + 1])
                : juce::File::getCurrentWorkingDirectory().getChildFile ("samples");
            return renderGeminiCheck (dir);
        }
    for (int i = 1; i < argc; ++i)
        if (juce::String (argv[i]) == "--render-midi" && i + 6 < argc)
            return renderMidiFile (juce::File (argv[i + 1]),
                                   juce::File (argv[i + 2]),
                                   juce::String (argv[i + 3]).getDoubleValue(),
                                   juce::String (argv[i + 4]).getIntValue(),
                                   juce::String (argv[i + 5]).getIntValue(),
                                   juce::String (argv[i + 6]).getIntValue());

    // --- Factory preset count and defaults (SPEC 5) ---
    {
        P p;
        int count = 0;
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (
                p.getValueTreeState().getParameter (P::presetParameterID)))
            count = choice->choices.size();
        check (count == 14, "factory presets == 14");
        check (getParam (p, P::engineParameterID) == 0.0f
               && getParam (p, P::voicesParameterID) == 3.0f
               && getParam (p, P::presetParameterID) == 0.0f,
               "startup defaults == 001 FOF Choir");
    }

    // --- Vowel-dependent consonant locus (v1.0.1): plain "ko"
    // must start far below palatal "kyo" so no y-glide is heard,
    // while front-vowel loci keep their original height. ---
    {
        using keisoplug::Art;
        using keisoplug::PluginDSP;
        auto locusF2 = [] (Art art, int vowel)
        {
            float f1 = 0, f2 = 0;
            PluginDSP::consonantLocus (art, vowel, f1, f2);
            return f2;
        };
        // vowel: 0=a 1=i 2=u 3=e 4=o
        check (locusF2 (Art::K, 4) < locusF2 (Art::Ky, 4) - 800.0f,
               "ko locus F2 far below kyo locus F2");
        check (locusF2 (Art::K, 4) <= 1500.0f
               && locusF2 (Art::K, 2) <= 1500.0f
               && locusF2 (Art::K, 0) <= 1600.0f,
               "ka/ku/ko locus F2 capped for back vowels");
        check (locusF2 (Art::K, 1) == 2300.0f
               && locusF2 (Art::K, 3) >= 2250.0f,
               "ki/ke locus F2 stays high");
        check (locusF2 (Art::Ky, 4) == 2350.0f
               && locusF2 (Art::Y, 4) == 2300.0f,
               "kyo/yo locus F2 stays high");
        check (locusF2 (Art::T, 4) < 1700.0f
               && locusF2 (Art::S, 4) < 1800.0f
               && locusF2 (Art::N, 4) < 1600.0f
               && locusF2 (Art::R, 4) < 1600.0f
               && locusF2 (Art::H, 4) < 1400.0f
               && locusF2 (Art::Ts, 2) < 1600.0f,
               "to/so/no/ro/ho/tsu locus F2 capped for back vowels");
    }

    // --- Vowel formant peaks, 5 vowels x 3 engines (FFT) ---
    {
        const double formants[5][2] = { { 730, 1090 }, { 270, 2290 },
                                        { 300, 870 }, { 530, 1840 },
                                        { 570, 840 } };
        const char* vnames[5] = { "a", "i", "u", "e", "o" };
        for (int engine = 0; engine < 3; ++engine)
            for (int v = 0; v < 5; ++v)
            {
                auto p = makeProc (engine);
                auto buf = renderEvents (*p,
                    { noteOnAt (0.0, vowelSelectorNote[v]),
                      noteOnAt (0.02, 48, 0.95f) }, 1.4);
                auto mag = magnitudeSpectrum (monoSegment (buf, 0.9, 16384));
                const double globalPeak = *std::max_element (mag.begin(), mag.end());
                bool ok = true;
                juce::String detail;
                for (int f = 0; f < 2; ++f)
                {
                    const double target = formants[v][f];
                    const double lo = f == 1
                        ? std::sqrt (formants[v][0] * formants[v][1])
                        : target * 0.6;
                    auto [peakFreq, peakMag] = peakInBand (mag, lo,
                                                           target * 1.45);
                    const double ratio = peakFreq / target;
                    const double relDb = 20.0 * std::log10 (
                        juce::jmax (1.0e-12, peakMag) / juce::jmax (1.0e-12, globalPeak));
                    detail += juce::String::formatted (" F%d %.0f->%.0fHz %.1fdB",
                                                       f + 1, target, peakFreq, relDb);
                    if (ratio < 0.72 || ratio > 1.35 || relDb < -32.0)
                        ok = false;
                }
                check (ok, juce::String (engineName (engine)) + " vowel " + vnames[v]
                           + " formant peaks:" + detail);
            }
    }

    // --- Engine level calibration print (single voice, note 60) ---
    for (int engine = 0; engine < 3; ++engine)
    {
        auto p = makeProc (engine);
        auto buf = renderEvents (*p, { noteOnAt (0.02, 60, 0.9f) }, 1.2);
        auto s = statsOf (buf, 0.6, 1.1);
        std::printf ("INFO level %s note60 vowel a peak %.3f rms %.3f mean %.5f\n",
                     engineName (engine), s.peak, s.rms, s.mean);
        check (s.finite && s.peak > 0.08 && s.peak < 1.2,
               juce::String (engineName (engine)) + " single-voice level sane");
    }

    // --- FOF grain launch period ---
    {
        auto p = makeProc (0);
        renderEvents (*p, { noteOnAt (0.0, 60, 0.9f) }, 0.4);
        const auto before = p->getDebugGrainLaunchCount();
        renderEvents (*p, {}, 1.0);
        const auto launched = p->getDebugGrainLaunchCount() - before;
        const double expected = 5.0 * 261.63; // 5 formants x f0 per second
        std::printf ("INFO FOF grains/s %llu expected %.0f active grains %d\n",
                     (unsigned long long) launched, expected,
                     p->getDebugActiveGrainCount());
        check (std::abs ((double) launched - expected) < expected * 0.06,
               "FOF grain launch rate == 5 formants x f0");
        check (p->getDebugActiveGrainCount() <= keisoplug::PluginDSP::grainPoolSize,
               "FOF grain pool bounded");
    }

    // --- VOSIM pulse count + DC removal ---
    {
        using keisoplug::PluginDSP;
        check (PluginDSP::vosimPulseCount (50.0f, 261.63, 730.0) == 2,
               "VOSIM pulse count fits period (730Hz at f0 262 -> 2)");
        check (PluginDSP::vosimPulseCount (100.0f, 130.81, 4500.0) == 16,
               "VOSIM pulse count cap at Grain 100 -> 16");
        check (PluginDSP::vosimPulseCount (50.0f, 1046.5, 730.0) == 0,
               "VOSIM skips formant below f0");
        auto p = makeProc (1);
        auto buf = renderEvents (*p, { noteOnAt (0.02, 60, 0.9f) }, 1.2);
        auto s = statsOf (buf, 0.6, 1.1);
        std::printf ("INFO VOSIM DC mean %.6f\n", s.mean);
        check (std::abs (s.mean) < 0.01, "VOSIM DC removed (|mean| < 0.01)");
    }

    // --- PAF phase alignment (folded waveform peaks at period start) ---
    {
        auto p = makeProc (2);
        const double f0 = 130.81; // note 48
        auto buf = renderEvents (*p, { noteOnAt (0.1, 48, 0.95f) }, 1.4);
        double bins[100] = {};
        int counts[100] = {};
        const int startSample = (int) (0.1 * SR);
        for (int n = (int) (0.7 * SR); n < (int) (1.3 * SR); ++n)
        {
            const double phase = std::fmod ((n - startSample) * f0 / SR, 1.0);
            const int bin = juce::jlimit (0, 99, (int) (phase * 100.0));
            bins[bin] += 0.5 * (buf.getSample (0, n) + buf.getSample (1, n));
            ++counts[bin];
        }
        int peakBin = 0;
        for (int i = 0; i < 100; ++i)
        {
            bins[i] /= juce::jmax (1, counts[i]);
            if (bins[i] > bins[peakBin])
                peakBin = i;
        }
        std::printf ("INFO PAF folded peak bin %d/100 (0 = period start)\n", peakBin);
        check (peakBin <= 10 || peakBin >= 90,
               "PAF formants phase-aligned at period start (within 10%)");
    }

    // --- Aliasing measurement, high pitch, hard grain ---
    for (int engine = 0; engine < 3; ++engine)
    {
        auto p = makeProc (engine);
        setParam (*p, P::grainParameterID, 100.0f);
        setParam (*p, P::bandwidthParameterID, 200.0f);
        setParam (*p, P::brightnessParameterID, 100.0f);
        auto buf = renderEvents (*p, { noteOnAt (0.02, 84, 0.95f) }, 1.2);
        auto mag = magnitudeSpectrum (monoSegment (buf, 0.7, 16384));
        const double ratio = aliasRatioDb (mag, 1046.50);
        std::printf ("INFO alias %s note84 grain100 bw200 bright100: %.1f dB\n",
                     engineName (engine), ratio);
        check (ratio < -30.0,
               juce::String (engineName (engine)) + " aliasing below -30 dB at note 84");
    }
    // Default settings at a singing pitch, for the record.
    for (int engine = 0; engine < 3; ++engine)
    {
        auto p = makeProc (engine);
        auto buf = renderEvents (*p, { noteOnAt (0.02, 72, 0.9f) }, 1.2);
        auto mag = magnitudeSpectrum (monoSegment (buf, 0.7, 16384));
        std::printf ("INFO alias %s note72 defaults: %.1f dB\n",
                     engineName (engine), aliasRatioDb (mag, 523.25));
    }

    // --- Consonant segments: ka closure/burst/vowel, s frication ---
    {
        auto p = makeProc (0);
        auto buf = renderEvents (*p,
            { noteOnAt (0.0, 26), noteOnAt (0.0, 12), noteOnAt (0.10, 60, 0.9f) },
            0.8);
        const double closure = statsOf (buf, 0.115, 0.145).rms;
        const double onset = statsOf (buf, 0.16, 0.22).rms;
        const double vowel = statsOf (buf, 0.35, 0.6).rms;
        std::printf ("INFO ka rms closure %.4f onset %.4f vowel %.4f\n",
                     closure, onset, vowel);
        check (closure < 0.02, "ka closure is (near) silent");
        check (onset > 0.03 && vowel > 0.05, "ka burst+vowel follow the closure");
    }
    double centroidS = 0, centroidSh = 0;
    for (int which = 0; which < 2; ++which)
    {
        auto p = makeProc (0);
        // s + a, then s + i (= shi)
        auto buf = renderEvents (*p,
            { noteOnAt (0.0, 28), noteOnAt (0.0, which == 0 ? 12 : 14),
              noteOnAt (0.10, 60, 0.9f) }, 0.8);
        const double fric = statsOf (buf, 0.13, 0.19).rms;
        auto mag = magnitudeSpectrum (monoSegment (buf, 0.12, 4096));
        const double centroid = spectralCentroid (mag, 500.0, 12000.0);
        std::printf ("INFO %s frication rms %.4f centroid %.0f Hz\n",
                     which == 0 ? "sa" : "shi", fric, centroid);
        check (fric > 0.02, juce::String (which == 0 ? "s" : "shi")
                             + " frication noise before vowel");
        if (which == 0) centroidS = centroid; else centroidSh = centroid;
    }
    check (centroidSh < centroidS, "shi noise band lower than s (allophone)");

    // --- v1.0.2 extra: ra-row flap, hya palatal fricative, rya ---
    {
        // Flap: deep near-closure dip in the middle of the
        // segment, then the vowel. Note at 0.10, segment 38 ms.
        auto p = makeProc (0);
        auto buf = renderEvents (*p,
            { noteOnAt (0.0, 37), noteOnAt (0.0, 12), noteOnAt (0.10, 60, 0.9f) },
            0.8);
        const double dip = statsOf (buf, 0.112, 0.128).rms;
        const double vowel = statsOf (buf, 0.35, 0.6).rms;
        std::printf ("INFO ra dip rms %.4f vowel %.4f ratio %.3f\n",
                     dip, vowel, dip / vowel);
        check (dip < vowel * 0.45, "ra flap dip is a near-closure");
        check (vowel > 0.05, "ra vowel follows the flap");
        // Flap locus sits closer to the vowel than a stop's.
        float f1 = 0, f2 = 0;
        keisoplug::PluginDSP::consonantLocus (keisoplug::Art::R, 4, f1, f2);
        check (f2 >= 840.0f + 400.0f && f2 <= 840.0f + 500.0f,
               "ro locus F2 keeps a transition (not plain vowel)");
    }
    {
        // hya must carry palatal friction that ha does not:
        // compare frication-band centroid and level.
        double centHa = 0, centHya = 0, rmsHa = 0, rmsHya = 0;
        for (int which = 0; which < 2; ++which)
        {
            auto p = makeProc (0);
            std::vector<Ev> ev { noteOnAt (0.0, 33), noteOnAt (0.0, 12) };
            if (which == 1)
                ev.push_back (noteOnAt (0.0, 39)); // palatal
            ev.push_back (noteOnAt (0.10, 60, 0.9f));
            auto buf = renderEvents (*p, ev, 0.8);
            const double fric = statsOf (buf, 0.13, 0.20).rms;
            auto mag = magnitudeSpectrum (monoSegment (buf, 0.12, 4096));
            const double centroid = spectralCentroid (mag, 500.0, 12000.0);
            std::printf ("INFO %s frication rms %.4f centroid %.0f Hz\n",
                         which == 0 ? "ha" : "hya", fric, centroid);
            if (which == 0) { centHa = centroid; rmsHa = fric; }
            else { centHya = centroid; rmsHya = fric; }
        }
        check (rmsHya > 0.02, "hya palatal frication present");
        check (centHya > centHa * 1.15,
               "hya friction band higher than ha (palatal)");
        // ...but clearly softer and lower than the s row, or
        // hya reads as sa (user listening check).
        check (centHya < centroidS * 0.85,
               "hya friction centroid well below sa");
        check (rmsHya < 0.10, "hya friction softer than sa row");
    }
    {
        // rya: flap dip still present with the palatal glide.
        auto p = makeProc (0);
        auto buf = renderEvents (*p,
            { noteOnAt (0.0, 37), noteOnAt (0.0, 12), noteOnAt (0.0, 39),
              noteOnAt (0.10, 60, 0.9f) }, 0.8);
        const double dip = statsOf (buf, 0.114, 0.134).rms;
        const double vowel = statsOf (buf, 0.35, 0.6).rms;
        std::printf ("INFO rya dip rms %.4f vowel %.4f ratio %.3f\n",
                     dip, vowel, dip / vowel);
        check (dip < vowel * 0.45, "rya flap dip is a near-closure");
        check (vowel > 0.05, "rya vowel follows the flap");
    }

    {
        // ru/re/ro: the tap must register before back vowels
        // too (they read as plain u/e/o). Segment is 52 ms, so
        // the contact sits around 0.115-0.140.
        for (int vnote : { 16, 17, 19 }) // u e o
        {
            auto p = makeProc (0);
            auto buf = renderEvents (*p,
                { noteOnAt (0.0, 37), noteOnAt (0.0, vnote),
                  noteOnAt (0.10, 60, 0.9f) }, 0.8);
            const double dip = statsOf (buf, 0.118, 0.140).rms;
            const double vowel = statsOf (buf, 0.35, 0.6).rms;
            const double rel = statsOf (buf, 0.152, 0.182).rms;
            std::printf ("INFO r+vowel%d dip %.4f rel %.4f vowel %.4f\n",
                         vnote, dip, rel, vowel);
            check (dip < vowel * 0.30,
                   "ru/re/ro flap dip is a near-closure");
            check (rel > vowel * 0.55,
                   "ru/re/ro vowel onset abrupt after the tap");
        }
    }

    // --- Selector latching + romaji / allophones ---
    {
        P p; p.prepareToPlay (SR, 512);
        auto select = [&p] (std::vector<Ev> ev) { renderEvents (p, ev, 0.05); };
        select ({ noteOnAt (0, 28), noteOnAt (0, 14) });
        check (p.getSyllableRomaji() == "shi", "romaji s+i = shi");
        select ({ noteOnAt (0, 29), noteOnAt (0, 14) });
        check (p.getSyllableRomaji() == "chi", "romaji t+i = chi");
        select ({ noteOnAt (0, 29), noteOnAt (0, 16) });
        check (p.getSyllableRomaji() == "tsu", "romaji t+u = tsu");
        select ({ noteOnAt (0, 33), noteOnAt (0, 16) });
        check (p.getSyllableRomaji() == "fu", "romaji h+u = fu");
        select ({ noteOnAt (0, 27), noteOnAt (0, 14) });
        check (p.getSyllableRomaji() == "ji", "romaji z+i = ji");
        select ({ noteOnAt (0, 26), noteOnAt (0, 12), noteOnAt (0, 39) }); // k a palatal
        check (p.getSyllableRomaji() == "kya", "romaji palatal k+a = kya");
        select ({ noteOffAt (0, 26), noteOffAt (0, 12) });
        check (p.getSyllableRomaji() == "kya", "selector note-offs keep the latch");
        select ({ noteOnAt (0, 40) }); // moraic n
        check (p.getSyllableRomaji() == "n", "romaji moraic n");
        select ({ noteOnAt (0, 42) }); // breath
        check (p.getSyllableRomaji() == "(a)", "romaji breath (a)");
        // GUI path shares the same state.
        p.selectConsonant (keisoplug::Cons::K);
        p.selectVowel (0);
        check (p.getSyllableRomaji() == "ka", "GUI selection shares MIDI state");
    }

    // --- Chord consonant rule + legato + vowel morph ---
    {
        P p; p.prepareToPlay (SR, 512);
        renderEvents (p, { noteOnAt (0, 26), noteOnAt (0, 12),
                           noteOnAt (0.02, 60, 0.9f) }, 0.3);
        check (p.getDebugArticulationCount() == 1,
               "chord: first note articulates the consonant");
        renderEvents (p, { noteOnAt (0, 64, 0.85f), noteOnAt (0.05, 67, 0.85f) }, 0.3);
        check (p.getDebugArticulationCount() == 1,
               "chord: added notes do not repeat the consonant");
        check (p.getDebugActiveVoiceCount() >= 3, "chord: three voices sounding");
        renderEvents (p, { noteOffAt (0, 60), noteOffAt (0, 64), noteOffAt (0, 67) }, 0.5);
        renderEvents (p, { noteOnAt (0.02, 60, 0.9f) }, 0.3);
        check (p.getDebugArticulationCount() == 2,
               "chord: after all released the next note articulates again");
        // Vowel morph while sounding: no re-articulation.
        auto buf = renderEvents (p, { noteOnAt (0.05, 19) }, 0.5); // -> o
        check (p.getDebugArticulationCount() == 2,
               "vowel selector morphs without re-articulation");
        check (statsOf (buf, 0.2, 0.45).rms > 0.03, "vowel morph keeps sounding");
    }
    {
        P p; p.prepareToPlay (SR, 512);
        renderEvents (p, { noteOnAt (0, 24), noteOnAt (0, 12),
                           noteOnAt (0.02, 60, 0.9f) }, 0.35);
        auto buf = renderEvents (p, { noteOnAt (0.0, 64, 0.9f),
                                      noteOffAt (0.05, 60) }, 0.4);
        check (p.getDebugArticulationCount() == 0,
               "legato: overlapping melody note does not re-articulate");
        check (p.getDebugActiveVoiceCount() == 1,
               "legato: single voice glides to the new pitch");
        check (statsOf (buf, 0.0, 0.35).rms > 0.03, "legato: no gap in sound");
    }

    // --- Moraic n / small tsu / breath syllables ---
    {
        auto p = makeProc (0);
        auto buf = renderEvents (*p, { noteOnAt (0, 40), noteOnAt (0.05, 60, 0.9f) }, 0.8);
        check (statsOf (buf, 0.3, 0.6).rms > 0.02, "moraic n hums");
    }
    {
        auto p = makeProc (0);
        auto buf = renderEvents (*p,
            { noteOnAt (0, 26), noteOnAt (0, 12), noteOnAt (0.05, 60, 0.9f),
              noteOnAt (0.5, 41), noteOnAt (0.52, 62, 0.9f) }, 1.0);
        const double before = statsOf (buf, 0.35, 0.48).rms;
        const double during = statsOf (buf, 0.56, 0.62).rms;
        std::printf ("INFO small tsu rms before %.4f during %.4f\n", before, during);
        check (before > 0.03 && during < 0.02, "small tsu cuts the choir");
    }
    {
        // v1.0.5: geminate attack after a small tsu is tenser
        // than a plain onset, and the tsu gap itself is silent
        // almost immediately. ka alone vs ga-Q-ko style sequence
        // simplified to ka / Q+ka with identical timing.
        auto renderKa = [] (bool withTsu)
        {
            auto p = makeProc (0);
            std::vector<Ev> ev;
            if (withTsu)
            {
                ev.push_back (noteOnAt (0.0, 41));
                ev.push_back (noteOnAt (0.02, 62, 0.9f));
                ev.push_back (noteOffAt (0.30, 62));
            }
            ev.push_back (noteOnAt (0.34, 26));
            ev.push_back (noteOnAt (0.34, 12));
            ev.push_back (noteOnAt (0.36, 62, 0.9f));
            return renderEvents (*p, ev, 1.0);
        };
        auto plain = renderKa (false);
        auto gem = renderKa (true);
        // Burst window: closure 53 ms after the 0.36 note-on.
        const double plainBurst = statsOf (plain, 0.413, 0.470).rms;
        const double gemBurst = statsOf (gem, 0.413, 0.470).rms;
        const double gap = statsOf (gem, 0.10, 0.30).rms;
        std::printf ("INFO tsu gap %.4f burst plain %.4f geminate %.4f\n",
                     gap, plainBurst, gemBurst);
        check (gap < 0.01, "small tsu gap is near-silent");
        check (gemBurst > plainBurst * 1.10,
               "geminate burst stronger after small tsu");
    }
    {
        // v1.0.5: r release noise present before a front vowel
        // too (ra onset window carries the release tick).
        auto p = makeProc (0);
        auto buf = renderEvents (*p,
            { noteOnAt (0.0, 37), noteOnAt (0.0, 12),
              noteOnAt (0.10, 60, 0.9f) }, 0.8);
        const double rel = statsOf (buf, 0.134, 0.170).rms;
        const double vowel = statsOf (buf, 0.35, 0.6).rms;
        std::printf ("INFO ra release rms %.4f vowel %.4f\n", rel, vowel);
        check (rel > vowel * 0.55, "ra release onset abrupt after tap");
    }
    {
        auto p = makeProc (0);
        auto buf = renderEvents (*p, { noteOnAt (0, 42), noteOnAt (0.05, 60, 0.9f) }, 0.8);
        auto s = statsOf (buf, 0.3, 0.6);
        check (s.finite && s.rms > 0.005, "breath syllable is whispered noise");
    }

    // --- Panic ---
    {
        P p; p.prepareToPlay (SR, 512);
        renderEvents (p, { noteOnAt (0.02, 60, 0.9f), noteOnAt (0.02, 64, 0.9f) }, 0.4);
        p.panic();
        auto buf = renderEvents (p, {}, 0.3);
        check (statsOf (buf).peak < 0.001, "PANIC silences all voices");
    }

    // --- CC74 writes Formant; CC1/CC11 stay finite ---
    {
        P p; p.prepareToPlay (SR, 512);
        std::vector<Ev> ev;
        ev.push_back ({ 0, juce::MidiMessage::controllerEvent (1, 74, 127) });
        ev.push_back ({ 0, juce::MidiMessage::controllerEvent (1, 1, 127) });
        ev.push_back ({ 0, juce::MidiMessage::controllerEvent (1, 11, 64) });
        ev.push_back (noteOnAt (0.02, 60, 0.9f));
        auto buf = renderEvents (p, ev, 0.6);
        check (std::abs (getParam (p, P::formantParameterID) - 50.0f) < 1.0f,
               "CC74 writes the Formant parameter");
        check (statsOf (buf).finite, "CC1/CC11 render finite");
    }

    // --- Deterministic ensemble (same performance, same result) ---
    {
        auto renderPhrase = []
        {
            P p; p.prepareToPlay (SR, 512);
            return renderEvents (p, { noteOnAt (0, 26), noteOnAt (0.02, 60, 0.9f),
                                      noteOnAt (0.1, 64, 0.8f),
                                      noteOnAt (0.2, 67, 0.8f) }, 0.8);
        };
        auto a = renderPhrase();
        auto b = renderPhrase();
        double maxDiff = 0;
        for (int n = 0; n < a.getNumSamples(); ++n)
            maxDiff = std::max (maxDiff, (double) std::abs (a.getSample (0, n)
                                                            - b.getSample (0, n)));
        check (maxDiff == 0.0, "ensemble spread is deterministic");
    }

    // --- Parameter extremes + sample rates ---
    for (int engine = 0; engine < 3; ++engine)
    {
        auto p = makeProc (engine);
        setParam (*p, P::voicesParameterID, 4.0f);
        setParam (*p, P::formantParameterID, engine == 1 ? -50.0f : 50.0f);
        setParam (*p, P::bandwidthParameterID, engine == 2 ? 50.0f : 200.0f);
        setParam (*p, P::grainParameterID, engine == 1 ? 0.0f : 100.0f);
        setParam (*p, P::brightnessParameterID, 100.0f);
        setParam (*p, P::breathParameterID, 100.0f);
        setParam (*p, P::consonantLevelParameterID, 12.0f);
        setParam (*p, P::detuneParameterID, 30.0f);
        setParam (*p, P::widthParameterID, 100.0f);
        setParam (*p, P::vibratoDepthParameterID, 100.0f);
        setParam (*p, P::outputParameterID, 12.0f);
        std::vector<Ev> ev { noteOnAt (0, 28), noteOnAt (0, 14) };
        for (int n = 0; n < 8; ++n)
            ev.push_back (noteOnAt (0.05 + 0.03 * n, 55 + n * 2, 1.0f));
        auto buf = renderEvents (*p, ev, 1.0);
        auto s = statsOf (buf);
        std::printf ("INFO extremes %s peak %.3f rms %.3f\n",
                     engineName (engine), s.peak, s.rms);
        check (s.finite && s.peak < 4.0 && s.rms > 0.01,
               juce::String (engineName (engine)) + " extremes finite, bounded, sounding");
    }
    for (double sr : { 44100.0, 96000.0, 192000.0 })
    {
        auto p = makeProc (0, sr);
        auto buf = renderEvents (*p, { noteOnAt (0.02, 60, 0.9f, sr) }, 0.6, sr);
        auto s = statsOf (buf, 0.3, 0.55, sr);
        check (s.finite && s.rms > 0.02,
               juce::String::formatted ("sample rate %.0f finite and sounding", sr));
    }

    // --- CPU worst case: 16 notes x 4 ensemble voices ---
    for (int engine = 0; engine < 3; ++engine)
    {
        P p; p.prepareToPlay (SR, 512);
        setParam (p, P::engineParameterID, (float) engine);
        setParam (p, P::voicesParameterID, 4.0f);
        std::vector<Ev> ev;
        for (int n = 0; n < 16; ++n)
            ev.push_back (noteOnAt (0.02, 48 + n, 0.9f));
        renderEvents (p, ev, 0.5); // settle / fill grain pool
        const auto t0 = std::chrono::steady_clock::now();
        auto buf = renderEvents (p, {}, 2.0);
        const double wall = std::chrono::duration<double> (
            std::chrono::steady_clock::now() - t0).count();
        std::printf ("INFO CPU %s 16 notes x 4 voices: %.1f%% of realtime "
                     "(2.0 s audio in %.3f s wall, active grains %d)\n",
                     engineName (engine), wall / 2.0 * 100.0, wall,
                     p.getDebugActiveGrainCount());
        check (statsOf (buf).finite && wall < 2.0,
               juce::String (engineName (engine)) + " worst case faster than realtime");
    }

    // --- Every factory preset sets every sound parameter ---
    {
        P p; p.prepareToPlay (SR, 512);
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        auto runBlock = [&] { buf.clear(); p.processBlock (buf, midi); };
        const char* snapIds[] = {
            P::engineParameterID, P::formantParameterID, P::bandwidthParameterID,
            P::grainParameterID, P::brightnessParameterID, P::breathParameterID,
            P::consonantLevelParameterID, P::consonantTimeParameterID,
            P::glideParameterID, P::voicesParameterID, P::detuneParameterID,
            P::widthParameterID, P::vibratoRateParameterID,
            P::vibratoDepthParameterID, P::velSensParameterID
        };
        bool allOk = true;
        for (int preset = 0; preset < 14; ++preset)
        {
            setParam (p, P::presetParameterID, (float) preset);
            p.requestPresetReapply (preset);
            runBlock();
            std::vector<float> captured;
            for (auto* id : snapIds)
                captured.push_back (getParam (p, id));
            // Scramble everything, including Output.
            for (auto* id : snapIds)
                setParam (p, id, getParam (p, id) + 7.0f);
            setParam (p, P::outputParameterID, -6.0f);
            p.requestPresetReapply (preset);
            runBlock();
            for (size_t i = 0; i < captured.size(); ++i)
                if (std::abs (getParam (p, snapIds[i]) - captured[i]) > 0.01f)
                    allOk = false;
            if (std::abs (getParam (p, P::outputParameterID) + 6.0f) > 0.01f)
                allOk = false;
        }
        check (allOk, "all 14 presets set all 15 sound params, Output untouched");
    }

    // --- Snapshot / A-B / user preset, Output excluded ---
    {
        P p; p.prepareToPlay (SR, 512);
        setParam (p, P::grainParameterID, 33.0f);
        setParam (p, P::outputParameterID, -9.0f);
        auto snap = p.captureParameterSnapshot();
        setParam (p, P::grainParameterID, 77.0f);
        setParam (p, P::outputParameterID, 3.0f);
        p.applyParameterSnapshot (snap);
        check (std::abs (getParam (p, P::grainParameterID) - 33.0f) < 0.01f,
               "snapshot round-trip restores values");
        check (std::abs (getParam (p, P::outputParameterID) - 3.0f) < 0.01f,
               "snapshot excludes Output");

        setParam (p, P::grainParameterID, 25.0f);
        p.copyABSlotAToB();
        check (p.getABSlot (1).initialised, "A/B copy initialises slot B");
        setParam (p, P::grainParameterID, 60.0f);
        p.setActiveABSlot (1);
        check (std::abs (getParam (p, P::grainParameterID) - 25.0f) < 0.01f,
               "switching to B restores the copied values");
        p.setActiveABSlot (0);
        check (std::abs (getParam (p, P::grainParameterID) - 60.0f) < 0.01f,
               "switching back to A restores A's edits");

        const juce::String name = "ReviChoir Self Test";
        keisoplug::deleteUserPreset (name);
        setParam (p, P::grainParameterID, 42.0f);
        setParam (p, P::outputParameterID, -4.0f);
        check (p.saveUserPreset (name), "user preset save");
        check (p.userPresetExists (name), "user preset exists after save");
        setParam (p, P::grainParameterID, 5.0f);
        setParam (p, P::outputParameterID, 2.0f);
        check (p.loadUserPreset (name)
               && std::abs (getParam (p, P::grainParameterID) - 42.0f) < 0.01f
               && std::abs (getParam (p, P::outputParameterID) - 2.0f) < 0.01f,
               "user preset load restores values, Output untouched");
        check (p.deleteUserPreset (name), "user preset delete");
    }

    // --- Rename to ReviChoir JP (v1.0.4): display name and
    //     legacy user-preset folder migration ---
    {
        P p; p.prepareToPlay (SR, 512);
        check (p.getName() == "ReviChoir JP",
               "rename: display name is ReviChoir JP");
        check (keisoplug::getUserPresetDirectory().getParentDirectory()
                   .getFileName() == "ReviChoir JP",
               "rename: user preset folder follows the new name");

        // Simulate a preset saved before the rename: write the
        // file into the legacy folder only.
        const juce::String name = "ReviChoir JP Legacy Test";
        keisoplug::deleteUserPreset (name);
        setParam (p, P::grainParameterID, 58.0f);
        check (p.saveUserPreset (name), "legacy test: save to new folder");
        const auto newFile = keisoplug::getUserPresetFile (name);
        const auto legacyFile = keisoplug::getLegacyUserPresetFile (name);
        legacyFile.getParentDirectory().createDirectory();
        check (newFile.copyFileTo (legacyFile) && newFile.deleteFile(),
               "legacy test: preset moved to legacy folder only");
        check (p.userPresetExists (name)
               && p.getUserPresetNames().contains (name),
               "legacy preset is listed and exists");
        setParam (p, P::grainParameterID, 5.0f);
        check (p.loadUserPreset (name)
               && std::abs (getParam (p, P::grainParameterID) - 58.0f) < 0.01f,
               "legacy preset loads from the old folder");
        // Saving again migrates it: new folder written, legacy gone.
        setParam (p, P::grainParameterID, 61.0f);
        check (p.saveUserPreset (name) && newFile.existsAsFile()
               && ! legacyFile.existsAsFile(),
               "saving migrates the preset to the new folder");
        // Delete removes both copies so it cannot reappear.
        legacyFile.getParentDirectory().createDirectory();
        newFile.copyFileTo (legacyFile);
        check (p.deleteUserPreset (name) && ! newFile.existsAsFile()
               && ! legacyFile.existsAsFile()
               && ! p.getUserPresetNames().contains (name),
               "delete removes new and legacy copies");
    }

    // --- Program change: factory and user ---
    {
        P p; p.prepareToPlay (SR, 512);
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::programChange (1, 5), 0); // 006 PAF Choir
        p.processBlock (buf, midi);
        p.applyPendingProgramChange();
        juce::MidiBuffer empty;
        p.processBlock (buf, empty);
        check (getParam (p, P::engineParameterID) == 2.0f
               && getParam (p, P::presetParameterID) == 5.0f,
               "PC5 loads 006 PAF Choir");
        const juce::String name = "ReviChoir PC Test";
        keisoplug::deleteUserPreset (name);
        setParam (p, P::grainParameterID, 66.0f);
        p.saveUserPreset (name);
        setParam (p, P::grainParameterID, 10.0f);
        // First user preset in name order may not be ours if others
        // exist; find its index.
        const auto names = p.getUserPresetNames();
        const int idx = names.indexOf (name);
        juce::MidiBuffer midi2;
        midi2.addEvent (juce::MidiMessage::programChange (1, 14 + idx), 0);
        p.processBlock (buf, midi2);
        p.applyPendingProgramChange();
        check (idx >= 0 && std::abs (getParam (p, P::grainParameterID) - 66.0f) < 0.01f,
               "PC14+ loads user preset in menu order");
        p.deleteUserPreset (name);
    }

    // --- State save/restore round-trip ---
    {
        P p; p.prepareToPlay (SR, 512);
        setParam (p, P::engineParameterID, 2.0f);
        setParam (p, P::grainParameterID, 71.0f);
        setParam (p, P::outputParameterID, -3.0f);
        p.copyABSlotAToB();
        juce::MemoryBlock state;
        p.getStateInformation (state);
        P q; q.prepareToPlay (SR, 512);
        q.setStateInformation (state.getData(), (int) state.getSize());
        check (getParam (q, P::engineParameterID) == 2.0f
               && std::abs (getParam (q, P::grainParameterID) - 71.0f) < 0.01f
               && std::abs (getParam (q, P::outputParameterID) + 3.0f) < 0.01f
               && q.getABSlot (1).initialised,
               "state round-trip restores params and A/B");
    }

    // --- Example MIDIs from the companion instrument play back ---
    {
        const auto examplesDir = juce::File::getCurrentWorkingDirectory()
                                     .getChildFile ("examples");
        const auto files = examplesDir.findChildFiles (juce::File::findFiles,
                                                       false, "*.mid");
        check (files.size() >= 4, "example MIDIs present in examples/");
        for (const auto& file : files)
        {
            juce::FileInputStream stream (file);
            juce::MidiFile midiFile;
            const bool read = stream.openedOk() && midiFile.readFrom (stream);
            check (read, "example MIDI readable: " + file.getFileName());
            if (! read)
                continue;
            midiFile.convertTimestampTicksToSeconds();
            std::vector<Ev> ev;
            double lastTime = 0;
            for (int track = 0; track < midiFile.getNumTracks(); ++track)
                if (auto* seq = midiFile.getTrack (track))
                    for (int i = 0; i < seq->getNumEvents(); ++i)
                    {
                        auto* holder = seq->getEventPointer (i);
                        const double t = holder->message.getTimeStamp();
                        lastTime = std::max (lastTime, t);
                        ev.push_back ({ (int) std::llround (t * SR), holder->message });
                    }
            P p; p.prepareToPlay (SR, 512);
            auto buf = renderEvents (p, ev, juce::jmin (60.0, lastTime + 1.0));
            auto s = statsOf (buf);
            std::printf ("INFO example %s %.1f s peak %.3f rms %.4f\n",
                         file.getFileName().toRawUTF8(), lastTime, s.peak, s.rms);
            check (s.finite && s.peak > 0.05 && s.rms > 0.005,
                   "example MIDI plays finite and sounding: " + file.getFileName());
        }
    }

    // --- Ka-row burst/aspiration strength (v1.0.2) ---
    {
        // RMS over burst + aspiration + vowel onset window,
        // same pitch/vowel/velocity for every stop.
        auto onsetRms = [] (int consNote, int vowelNote)
        {
            auto p = makeProc (0);
            std::vector<Ev> ev { noteOnAt (0.05, consNote),
                                 noteOnAt (0.05, vowelNote),
                                 noteOnAt (0.07, 60, 0.9f),
                                 noteOffAt (0.70, 60) };
            auto buf = renderEvents (*p, ev, 0.9);
            std::printf ("INFO onset cons=%d vow=%d burst %.4f asp %.4f all %.4f\n", consNote, vowelNote, statsOf (buf, 0.12, 0.16).rms, statsOf (buf, 0.15, 0.20).rms, statsOf (buf, 0.12, 0.22).rms);
            return statsOf (buf, 0.12, 0.16).rms;
        };
        const double ka = onsetRms (26, 12), ko = onsetRms (26, 19);
        const double ga = onsetRms (25, 12);
        const double ta = onsetRms (29, 12), pa = onsetRms (34, 12);
        std::printf ("INFO onset rms ka %.4f ko %.4f ga %.4f ta %.4f pa %.4f\n",
                     ka, ko, ga, ta, pa);
        check (ka > ta * 0.90 && ka > pa * 1.20,
               "ka burst+aspiration stronger than ta/pa onset");
        check (ko > ta * 0.90 && ko > pa * 1.20,
               "ko burst+aspiration stronger than ta onset");
        check (ga > pa,
               "ga onset stronger than pa onset");
    }

    // --- Preset-modified reference (v1.0.2, processor level) ---
    {
        P p; p.prepareToPlay (SR, 512);
        const auto ref = p.getFactoryPresetReference (0);
        check (p.currentSettingsMatchReference (ref),
               "preset reference: startup matches 001");
        setParam (p, P::outputParameterID, -6.0f);
        check (p.currentSettingsMatchReference (ref),
               "preset reference: Output change does not modify");
        setParam (p, P::grainParameterID, 51.0f);
        check (! p.currentSettingsMatchReference (ref),
               "preset reference: grain change modifies");
        setParam (p, P::grainParameterID, 50.0f);
        check (p.currentSettingsMatchReference (ref),
               "preset reference: returning value clears");
    }

    // --- MIDI CC assignments (v1.0.3): CC20-30 + CC74 write
    // the parameter (full range, linear); standard CCs that are
    // not assigned (64 sustain) must not move anything. ---
    {
        struct CcCase { int cc; const char* id; float lo, hi; };
        const CcCase cases[] = {
            { 20, P::bandwidthParameterID, 50.0f, 200.0f },
            { 21, P::grainParameterID, 0.0f, 100.0f },
            { 22, P::brightnessParameterID, 0.0f, 100.0f },
            { 23, P::breathParameterID, 0.0f, 100.0f },
            { 24, P::consonantLevelParameterID, -24.0f, 12.0f },
            { 25, P::consonantTimeParameterID, 50.0f, 200.0f },
            { 26, P::glideParameterID, 0.0f, 300.0f },
            { 27, P::detuneParameterID, 0.0f, 30.0f },
            { 28, P::widthParameterID, 0.0f, 100.0f },
            { 29, P::vibratoRateParameterID, 3.0f, 8.0f },
            { 30, P::velSensParameterID, 0.0f, 100.0f },
            { 74, P::formantParameterID, -50.0f, 50.0f },
        };
        bool allOk = true;
        for (const auto& c : cases)
        {
            P p; p.prepareToPlay (SR, 512);
            juce::AudioBuffer<float> buf (2, 512);
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::controllerEvent (1, c.cc, 127), 0);
            p.processBlock (buf, midi);
            const float tolHi = (c.hi - c.lo) * 0.01f + 0.6f;
            if (std::abs (getParam (p, c.id) - c.hi) > tolHi)
                allOk = false;
            juce::MidiBuffer midi0;
            midi0.addEvent (juce::MidiMessage::controllerEvent (1, c.cc, 0), 0);
            p.processBlock (buf, midi0);
            if (std::abs (getParam (p, c.id) - c.lo) > tolHi)
                allOk = false;
            // Mid value lands near the middle of the range.
            juce::MidiBuffer midiMid;
            midiMid.addEvent (juce::MidiMessage::controllerEvent (1, c.cc, 64), 0);
            p.processBlock (buf, midiMid);
            const float mid = c.lo + (c.hi - c.lo) * 64.0f / 127.0f;
            if (std::abs (getParam (p, c.id) - mid) > tolHi)
                allOk = false;
        }
        check (allOk, "CC20-30/CC74 map full range to their parameters");
        // Unassigned standard CCs move nothing; CC1/CC11 keep
        // their performance roles without touching parameters.
        P p; p.prepareToPlay (SR, 512);
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 0);
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, 127), 10);
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 11, 0), 20);
        p.processBlock (buf, midi);
        check (std::abs (getParam (p, P::grainParameterID) - 50.0f) < 0.01f
               && std::abs (getParam (p, P::vibratoDepthParameterID) - 25.0f) < 0.01f,
               "CC64/CC1/CC11 do not write parameters");
        // CC change marks the preset as modified (reference check).
        const auto ref = p.getFactoryPresetReference (0);
        check (p.currentSettingsMatchReference (ref),
               "CC test: startup still matches 001");
        juce::MidiBuffer midiCc;
        midiCc.addEvent (juce::MidiMessage::controllerEvent (1, 23, 127), 0);
        p.processBlock (buf, midiCc);
        check (! p.currentSettingsMatchReference (ref),
               "CC23 change marks preset modified");
    }

    // --- Editor sequence tests (through the editor paths) ---
    {
        P p; p.prepareToPlay (SR, 512);
        std::unique_ptr<juce::AudioProcessorEditor> editorBase (p.createEditor());
        auto* editor = dynamic_cast<ReviChoirAudioProcessorEditor*> (editorBase.get());
        check (editor != nullptr, "editor created");
        if (editor != nullptr)
        {
            check (editor->getWidth() == 860 && editor->getHeight() == 540,
                   "editor size 860x540");
            int presenterCalls = 0;
            std::function<void (int)> menuCallback;
            editor->setPresetMenuPresenter (
                [&] (juce::PopupMenu, std::function<void (int)> cb)
                {
                    ++presenterCalls;
                    menuCallback = std::move (cb);
                });
            // Menu opens repeatedly; dismissing changes nothing.
            const float grainBefore = getParam (p, P::grainParameterID);
            editor->openPresetMenu();
            menuCallback (0);
            editor->openPresetMenu();
            menuCallback (0);
            check (presenterCalls == 2 && editor->getPresetMenuOpenCount() == 2,
                   "editor: preset menu opens repeatedly");
            check (getParam (p, P::grainParameterID) == grainBefore,
                   "editor: dismissing the menu changes nothing");
            // Select 003, edit, re-select 003: preset value returns.
            juce::AudioBuffer<float> buf (2, 512);
            juce::MidiBuffer midi;
            editor->openPresetMenu();
            menuCallback (3); // 003 Cathedral Choir, grain 40
            p.processBlock (buf, midi);
            check (std::abs (getParam (p, P::grainParameterID) - 40.0f) < 0.01f,
                   "editor: menu selection applies 003");
            editor->refreshPresetSelectionDisplay(); // timer tick after apply
            check (editor->getDisplayedPresetText() == "003: Cathedral Choir",
                   "editor: preset display shows numbered name");
            setParam (p, P::grainParameterID, 11.0f);
            editor->openPresetMenu();
            menuCallback (3);
            p.processBlock (buf, midi);
            check (std::abs (getParam (p, P::grainParameterID) - 40.0f) < 0.01f,
                   "editor: re-selecting same preset restores its values");
            // Preset-modified asterisk (v1.0.2).
            editor->refreshPresetSelectionDisplay();
            check (editor->getDisplayedPresetText() == "003: Cathedral Choir",
                   "editor: no asterisk right after preset apply");
            setParam (p, P::outputParameterID, -6.0f);
            editor->refreshPresetSelectionDisplay();
            check (editor->getDisplayedPresetText() == "003: Cathedral Choir",
                   "editor: Output change adds no asterisk");
            setParam (p, P::grainParameterID, 41.0f);
            editor->refreshPresetSelectionDisplay();
            check (editor->getDisplayedPresetText() == "003: Cathedral Choir *",
                   "editor: parameter edit adds asterisk");
            setParam (p, P::grainParameterID, 40.0f);
            editor->refreshPresetSelectionDisplay();
            check (editor->getDisplayedPresetText() == "003: Cathedral Choir",
                   "editor: returning value clears asterisk");
            // A CC-driven change also adds the asterisk (v1.0.3),
            // and the knob parameter itself has moved (GUI follows
            // through the attachment).
            {
                juce::MidiBuffer ccMidi;
                ccMidi.addEvent (juce::MidiMessage::controllerEvent (1, 21, 127), 0);
                p.processBlock (buf, ccMidi);
                editor->refreshPresetSelectionDisplay();
                check (std::abs (getParam (p, P::grainParameterID) - 100.0f) < 0.6f
                       && editor->getDisplayedPresetText() == "003: Cathedral Choir *",
                       "editor: CC21 moves grain and adds asterisk");
                setParam (p, P::grainParameterID, 40.0f);
                editor->refreshPresetSelectionDisplay();
            }
            // A/B: edit in A, switch to B, back to A: edit survives.
            setParam (p, P::grainParameterID, 23.0f);
            p.setActiveABSlot (1);
            setParam (p, P::grainParameterID, 88.0f);
            p.setActiveABSlot (0);
            check (std::abs (getParam (p, P::grainParameterID) - 23.0f) < 0.01f,
                   "editor: A/B switch away and back keeps A's edit");
        }
    }

    std::printf ("%d checks, %d failures\n", checks, failures);
    std::printf (failures == 0 ? "ALL CHECKS PASSED\n" : "SOME CHECKS FAILED\n");
    return failures == 0 ? 0 : 1;
}

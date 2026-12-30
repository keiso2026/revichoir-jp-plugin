#!/usr/bin/env python3
"""Sample-song example MIDIs for ReviChoir JP: Kojo no Tsuki + Chatsumi.

Rights (checked 2026-12-29, see sample-song-candidates.md):
- Kojo no Tsuki: lyrics Bansui Doi (d.1952), music Rentaro Taki
  (d.1903); both copyrights expired. Original key B minor and the
  original melody (including the raised 4th degree) are used, not
  the later D-minor arrangement by another arranger (d.1965),
  whose arrangement rights would still run. Note values are
  doubled from the original eighth-note writing (16 bars/verse),
  the way the song is commonly sung today; the exact dotted
  rhythm of phrase 3 is reconstructed, see PROGRESS.md.
- Chatsumi: Monbusho shoka, words/music unknown, first published
  1912; public domain. Key G major, 4/4, tempo 104 in the source
  score; melody/rhythm follow the public-domain score printed on
  the Japanese Wikipedia article (LilyPond source). Played here
  at 116 BPM for a lighter feel.

Standing MIDI rules: song starts at file bar 5 (first 4 bars
empty except selector pickups), melody and selector on separate
tracks, same MIDI channel, all internal text ASCII only, English
section markers. Selector notes sit 48 ticks before each melody
note (PPQ 480).
"""
import os
import struct
import sys

PPQ = 480
SEL_LEAD = 48          # ticks before the melody note
SEL_DUR = 38
GATE = 0.90

CONS_NOTE = {
    'none': 24, 'g': 25, 'k': 26, 'z': 27, 's': 28, 't': 29,
    'd': 30, 'n': 31, 'b': 32, 'h': 33, 'p': 34, 'm': 35,
    'y': 36, 'r': 37, 'w': 38, 'palatal': 39, 'moraic': 40,
    'tsu': 41, 'breath': 42,
}
VOWEL_NOTE = {'a': 12, 'i': 14, 'u': 16, 'e': 17, 'o': 19}
NOTE_CONS = {v: k for k, v in CONS_NOTE.items()}
NOTE_VOWEL = {v: k for k, v in VOWEL_NOTE.items()}


def parse_syllable(s):
    """Romaji syllable -> list of selector notes.

    '+zo' palatal, 'N' moraic n, '=u' vowel-only mora (long vowel),
    'Qpo' sokuon + po (the small tsu is an articulation, not a
    separate pitched note), 'shi/chi/tsu/fu/ji' allophones.
    """
    notes = []
    if s.startswith('Q'):
        notes.append(CONS_NOTE['tsu'])
        s = s[1:]
    palatal = s.startswith('+')
    if palatal:
        notes.append(CONS_NOTE['palatal'])
        s = s[1:]
    if s == 'N':
        return notes + [CONS_NOTE['moraic']]
    if s.startswith('='):
        return notes + [CONS_NOTE['none'], VOWEL_NOTE[s[1]]]
    special = {'shi': ('s', 'i'), 'chi': ('t', 'i'), 'tsu': ('t', 'u'),
               'fu': ('h', 'u'), 'ji': ('z', 'i')}
    if s in special:
        cons, vowel = special[s]
    elif len(s) == 1:
        cons, vowel = 'none', s
    else:
        cons, vowel = s[0], s[1]
        assert cons in CONS_NOTE and vowel in VOWEL_NOTE, s
    return notes + [CONS_NOTE[cons], VOWEL_NOTE[vowel]]


# ---------------------------------------------------------------- Kojo
# B minor. Melody (48 notes, one per mora) and rhythm per phrase.
# Phrases 1/2/4 share the rhythm; phrase 3 starts dotted
# ("chi-yo no matsugae" in the common singing form).
KOJO_BPM = 76
KOJO_MELODY = [
    # phrase 1: ha ru ko =u ro =u no ha na no e N
    66, 66, 71, 73, 74, 73, 71, 67, 67, 66, 65, 66,
    # phrase 2
    66, 66, 71, 73, 74, 73, 71, 67, 64, 66, 66, 59,
    # phrase 3
    62, 62, 61, 59, 67, 67, 66, 64, 66, 67, 67, 66,
    # phrase 4 (= phrase 2 shape)
    66, 66, 71, 73, 74, 73, 71, 67, 64, 66, 66, 59,
]
KOJO_RHYTHM = [
    [1, 1, 2, 1, 1.5, 0.5, 2, 1, 1, 1, 1, 3],
    [1, 1, 2, 1, 1.5, 0.5, 2, 1, 1, 1, 1, 3],
    [1.5, 0.5, 2, 1, 1.5, 0.5, 2, 1, 1, 1, 1, 3],
    [1, 1, 2, 1, 1.5, 0.5, 2, 1, 1, 1, 1, 3],
]
KOJO_VERSES = [
    "ha ru ko =u ro =u no ha na no e N "
    "me gu ru sa ka zu ki ka ge sa shi te "
    "chi yo no ma tsu ga e wa ke i de shi "
    "mu ka shi no hi ka ri i ma i zu ko",
    "a ki ji N e i mo no shi no i ro "
    "na ki yu ku ka ri no ka zu mi se te "
    "=u =u ru tsu ru gi ni te ri so i shi "
    "mu ka shi no hi ka ri i ma i zu ko",
    "i ma ko =u +zo =u no yo wa no tsu ki "
    "ka wa ra nu hi ka ri ta ga ta me zo "
    "ka ki ni no ko ru wa ta da ka zu ra "
    "ma tsu ni =u ta =u wa ta da a ra shi",
    "te N +zo =u ka ge wa ka wa ra ne do "
    "e i ko wa =u tsu ru yo no su ga ta "
    "=u tsu sa N to te ka i ma mo na o "
    "a a ko =u +zo =u no yo wa no tsu ki",
]

# ------------------------------------------------------------- Chatsumi
# G major, 4/4. Melody/rhythm from the public-domain score
# (LilyPond): r4 d g a | b4. b8 b4 b | d4. d8 d4 b | a g a r4 |
# r4 b4 b d | b4. b8 b4 a | b4. b8 a4 g | e e d r4 | (repeat
# first half) ... | r4 d4 d b | a4. a8 g4 e | d g a4. b8 | g2. r4
# Encoded as (pitch or None for rest, beats); 54 pitched notes.
CHATSUMI_BPM = 116
CHATSUMI_MELODY = [
    (None, 1), (62, 1), (67, 1), (69, 1),
    (71, 1.5), (71, 0.5), (71, 1), (71, 1),
    (74, 1.5), (74, 0.5), (74, 1), (71, 1),
    (69, 1), (67, 1), (69, 1), (None, 1),
    (None, 1), (71, 1), (71, 1), (74, 1),
    (71, 1.5), (71, 0.5), (71, 1), (69, 1),
    (71, 1.5), (71, 0.5), (69, 1), (67, 1),
    (64, 1), (64, 1), (62, 1), (None, 1),
    (None, 1), (62, 1), (67, 1), (69, 1),
    (71, 1.5), (71, 0.5), (71, 1), (71, 1),
    (74, 1.5), (74, 0.5), (74, 1), (71, 1),
    (69, 1), (67, 1), (69, 1), (None, 1),
    (None, 1), (74, 1), (74, 1), (71, 1),
    (69, 1.5), (69, 0.5), (67, 1), (64, 1),
    (62, 1), (67, 1), (69, 1.5), (71, 0.5),
    (67, 3), (None, 1),
]
CHATSUMI_VERSES = [
    "na tsu mo chi ka zu ku ha chi +zu =u ha chi ya "
    "no ni mo ya ma ni mo wa ka ba ga shi ge ru "
    "a re ni mi e ru wa +ta tsu mi +za na i ka "
    "a ka ne da su ki ni su ge no ka sa",
    "hi yo ri tsu zu ki no +ko =u ko no go ro wo "
    "ko ko ro no do ka ni tsu mi tsu tsu =u ta =u "
    "tsu me yo tsu me tsu me tsu ma ne ba na ra nu "
    "tsu ma +na ni Qpo N no +ta ni na ra nu",
]


def vlq(n):
    out = [n & 0x7F]
    n >>= 7
    while n:
        out.append(0x80 | (n & 0x7F))
        n >>= 7
    return bytes(reversed(out))


def track(events):
    events = sorted(events, key=lambda e: e[0])
    data = b''
    last = 0
    for tick, payload in events:
        data += vlq(tick - last) + payload
        last = tick
    data += vlq(0) + b'\xff\x2f\x00'
    return b'MTrk' + struct.pack('>I', len(data)) + data


def meta(kind, text):
    b = text.encode('ascii')
    return b'\xff' + bytes([kind]) + vlq(len(b)) + b


def note_on(note, vel=100):
    return bytes([0x90, note, vel])


def note_off(note):
    return bytes([0x80, note, 0])


def build(path, bpm, beats_per_bar, verses, verse_events):
    """verse_events: list per verse of (syllable, pitch, beats, tick_in_verse)."""
    bar_ticks = PPQ * beats_per_bar
    start = 4 * bar_ticks
    verse_ticks = verse_events[0][-1][3] + int(verse_events[0][-1][2] * PPQ)
    assert verse_ticks % bar_ticks == 0, verse_ticks
    tempo_us = round(60_000_000 / bpm)
    conductor = [
        (0, meta(0x03, 'Conductor')),
        (0, bytes([0xFF, 0x58, 0x04, beats_per_bar, 0x02, 0x18, 0x08])),
        (0, b'\xff\x51\x03' + struct.pack('>I', tempo_us)[1:]),
        (0, meta(0x06, 'Intro (empty)')),
    ]
    melody = [(0, meta(0x03, 'Melody'))]
    selector = [(0, meta(0x03, 'Selector'))]
    notes = 0
    for vi, events in enumerate(verse_events):
        vstart = start + vi * verse_ticks
        conductor.append((vstart, meta(0x06, 'Verse %d' % (vi + 1))))
        for syllable, pitch, beats, off in events:
            if pitch is None:
                continue
            assert pitch >= 48, (syllable, pitch)
            tick = vstart + off
            dur = int(beats * PPQ)
            gate = int(dur * GATE)
            melody.append((tick, note_on(pitch, 100)))
            melody.append((tick + gate, note_off(pitch)))
            for note in parse_syllable(syllable):
                selector.append((tick - SEL_LEAD, note_on(note, 80)))
                selector.append((tick - SEL_LEAD + SEL_DUR, note_off(note)))
            notes += 1
    header = b'MThd' + struct.pack('>IHHH', 6, 1, 3, PPQ)
    data = header + track(conductor) + track(melody) + track(selector)
    with open(path, 'wb') as f:
        f.write(data)
    bars = verse_ticks // bar_ticks * len(verse_events)
    print('wrote %s: %d bytes, %d melody notes, %d song bars '
          '(file bars 5-%d)' % (path, len(data), notes, bars, 4 + bars))
    return bars


def kojo_events():
    out = []
    for verse in KOJO_VERSES:
        syl = verse.split()
        assert len(syl) == 48, (len(syl), verse)
        events = []
        tick = 0
        i = 0
        for phrase in KOJO_RHYTHM:
            assert abs(sum(phrase) - 16) < 1e-9
            for beats in phrase:
                events.append((syl[i], KOJO_MELODY[i], beats, tick))
                tick += int(beats * PPQ)
                i += 1
        out.append(events)
    return out


def chatsumi_events():
    pitched = [(p, b) for p, b in CHATSUMI_MELODY if p is not None]
    assert len(pitched) == 54, len(pitched)
    assert abs(sum(b for _, b in CHATSUMI_MELODY) - 64) < 1e-9
    out = []
    for verse in CHATSUMI_VERSES:
        syl = verse.split()
        assert len(syl) == 54, (len(syl), verse)
        events = []
        tick = 0
        i = 0
        for pitch, beats in CHATSUMI_MELODY:
            if pitch is None:
                events.append((None, None, beats, tick))
            else:
                events.append((syl[i], pitch, beats, tick))
                i += 1
            tick += int(beats * PPQ)
        out.append(events)
    return out


def read_tracks(path):
    data = open(path, 'rb').read()
    assert data[:4] == b'MThd'
    fmt, ntracks, ppq = struct.unpack('>HHH', data[8:14])
    assert fmt == 1 and ppq == PPQ
    pos = 14
    tracks = []
    for _ in range(ntracks):
        assert data[pos:pos + 4] == b'MTrk'
        length = struct.unpack('>I', data[pos + 4:pos + 8])[0]
        tracks.append(data[pos + 8:pos + 8 + length])
        pos += 8 + length
    return tracks


def parse_track(raw):
    events = []
    tick = 0
    i = 0
    running = None
    while i < len(raw):
        delta = 0
        while True:
            delta = (delta << 7) | (raw[i] & 0x7F)
            i += 1
            if not raw[i - 1] & 0x80:
                break
        tick += delta
        if raw[i] & 0x80:
            running = raw[i]
            i += 1
        status = running
        if status == 0xFF:
            kind = raw[i]
            i += 1
            length = 0
            while True:
                length = (length << 7) | (raw[i] & 0x7F)
                i += 1
                if not raw[i - 1] & 0x80:
                    break
            events.append((tick, 'meta', kind, raw[i:i + length]))
            i += length
            running = None
        elif status in (0xF0, 0xF7):
            length = raw[i]
            i += 1 + length
            running = None
        else:
            ndata = 1 if status & 0xF0 in (0xC0, 0xD0) else 2
            events.append((tick, 'midi', status, raw[i:i + ndata]))
            i += ndata
    return events


def reconstruct(selector_ons):
    """Selector note-on groups -> romaji syllable list."""
    groups = []
    for tick, note in selector_ons:
        if groups and groups[-1][0] == tick:
            groups[-1][1].append(note)
        else:
            groups.append([tick, [note]])
    syl = []
    for _, notes in groups:
        s = ''
        if CONS_NOTE['tsu'] in notes:
            s += 'Q'
            notes = [n for n in notes if n != CONS_NOTE['tsu']]
        if CONS_NOTE['palatal'] in notes:
            s += '+'
            notes = [n for n in notes if n != CONS_NOTE['palatal']]
        if notes == [CONS_NOTE['moraic']]:
            syl.append(s + 'N')
            continue
        cons = NOTE_CONS[notes[0]]
        vowel = NOTE_VOWEL[notes[1]]
        if cons == 'none':
            syl.append(s + '=' + vowel)
        elif (cons, vowel) == ('s', 'i'):
            syl.append(s + 'shi')
        elif (cons, vowel) == ('t', 'i'):
            syl.append(s + 'chi')
        elif (cons, vowel) == ('t', 'u'):
            syl.append(s + 'tsu')
        elif (cons, vowel) == ('h', 'u'):
            syl.append(s + 'fu')
        elif (cons, vowel) == ('z', 'i'):
            syl.append(s + 'ji')
        else:
            syl.append(s + cons + vowel)
    return syl


def verify(path, beats_per_bar, verses):
    tracks = read_tracks(path)
    assert len(tracks) == 3
    parsed = [parse_track(t) for t in tracks]
    # ASCII meta everywhere
    for events in parsed:
        for tick, kind, a, b in events:
            if kind == 'meta' and a in (0x01, 0x03, 0x06):
                assert all(c < 128 for c in b), b
    bar_ticks = PPQ * beats_per_bar
    start = 4 * bar_ticks
    melody_ons = [(t, b[0]) for t, k, a, b in parsed[1]
                  if k == 'midi' and a == 0x90 and b[1] > 0]
    selector_ons = [(t, b[0]) for t, k, a, b in parsed[2]
                    if k == 'midi' and a == 0x90 and b[1] > 0]
    assert melody_ons and melody_ons[0][0] >= start, melody_ons[0]
    assert all(p >= 48 for _, p in melody_ons)
    assert all(12 <= n <= 42 for _, n in selector_ons)
    # selector groups lead each melody note by SEL_LEAD ticks
    groups = sorted(set(t for t, _ in selector_ons))
    assert len(groups) == len(melody_ons), (len(groups), len(melody_ons))
    for (mt, _), gt in zip(melody_ons, groups):
        assert mt - gt == SEL_LEAD, (mt, gt)
    expected = []
    for v in verses:
        # bare vowel morae are encoded as vowel-only ('=e' etc.)
        expected += [('=' + s) if len(s) == 1 and s in VOWEL_NOTE else s
                     for s in v.split()]
    got = reconstruct(selector_ons)
    assert got == expected, (got, expected)
    pitches = [p for _, p in melody_ons]
    print('verified %s: ASCII meta OK, first melody tick %d '
          '(bar %d), pitch range %d-%d, %d syllables reconstructed '
          '== lyrics' % (os.path.basename(path), melody_ons[0][0],
                         melody_ons[0][0] // bar_ticks + 1,
                         min(pitches), max(pitches), len(got)))


def main():
    out_dir = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                           '..', 'examples')
    kojo = os.path.join(
        out_dir, 'revichoir_example_kojo-no-tsuki_%dbpm_start-at-bar5.mid'
        % KOJO_BPM)
    chatsumi = os.path.join(
        out_dir, 'revichoir_example_chatsumi_%dbpm_start-at-bar5.mid'
        % CHATSUMI_BPM)
    build(kojo, KOJO_BPM, 4, KOJO_VERSES, kojo_events())
    build(chatsumi, CHATSUMI_BPM, 4, CHATSUMI_VERSES, chatsumi_events())
    verify(kojo, 4, KOJO_VERSES)
    verify(chatsumi, 4, CHATSUMI_VERSES)


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""Chord example MIDI for ReviChoir JP: Furusato with harmony voices.

Song: lyrics/music copyright expired (lyricist 1876-1947,
composer 1878-1941). Verse 1, C major, 3/4, 80 BPM. The melody
and syllables are the same verified data as the companion beeper
voice instrument's example MIDI (copied in examples/), so the two
instruments can be compared on identical input.

Arrangement rule (SPEC 3.1 chord articulation): the melody note
starts each syllable and articulates the consonant; the two
harmony voices enter a fraction of a beat later and join from the
vowel without repeating the consonant. Harmony follows the melody
rhythm and gate, so every syllable gap releases all voices and
the next melody note articulates again.

Standing MIDI rules: C major, song starts at file bar 5 (first
4 bars empty except the first selector pickup), melody / selector
/ harmony on separate tracks, same MIDI channel, all internal
text ASCII only, English section marker.
"""
import os
import struct

PPQ = 480
BPM = 80
BEATS_PER_BAR = 3
OUT_FILE = 'revichoir_example_furusato-chord_80bpm_start-at-bar5.mid'

CONS_NOTE = {
    'none': 24, 'g': 25, 'k': 26, 'z': 27, 's': 28, 't': 29,
    'd': 30, 'n': 31, 'b': 32, 'h': 33, 'p': 34, 'm': 35,
    'y': 36, 'r': 37, 'w': 38, 'palatal': 39, 'moraic': 40,
    'tsu': 41, 'breath': 42,
}
VOWEL_NOTE = {'a': 12, 'i': 14, 'u': 16, 'e': 17, 'o': 19}
REST = (None, None, 1)

# (syllable, melody pitch, beats) per bar.
BARS = [
    [('u', 60, 1), ('sa', 60, 1), ('gi', 60, 1)],
    [('o', 62, 1.5), ('i', 64, 0.5), ('shi', 62, 1)],
    [('ka', 64, 1), ('no', 64, 1), ('ya', 65, 1)],
    [('ma', 67, 2), REST],
    [('ko', 65, 1), ('bu', 67, 1), ('na', 69, 1)],
    [('tsu', 64, 1.5), ('ri', 65, 0.5), ('shi', 64, 1)],
    [('ka', 62, 1), ('no', 62, 1), ('ka', 59, 1)],
    [('wa', 60, 2), REST],
    [('yu', 62, 0.5), ('me', 60, 0.5), ('wa', 62, 1), ('i', 55, 1)],
    [('ma', 60, 0.5), ('mo', 62, 0.5), ('me', 64, 1), ('gu', 64, 1)],
    [('ri', 65, 0.5), ('te', 64, 0.5), ('=e', 65, 1.5), ('=e', 69, 0.5)],
    [('=e', 67, 0.5), ('=e', 65, 0.5), ('=e', 64, 1), REST],
    [('wa', 67, 1), ('su', 67, 1), ('re', 67, 1)],
    [('ga', 60, 1.5), ('ta', 62, 0.5), ('ki', 64, 1)],
    [('fu', 65, 1), ('ru', 65, 1), ('sa', 62, 1)],
    [('to', 60, 2), REST],
]
# Two harmony pitches per bar (chord tones below the melody).
# C = 48/52, F = 53/57, G = 50/55 (root/fifth-ish voicings,
# all pitch notes >= 48 as the mapping requires).
HARMONY = [
    (48, 52),  # C
    (50, 55),  # G
    (48, 52),  # C
    (48, 52),  # C
    (53, 57),  # F
    (48, 52),  # C
    (50, 55),  # G
    (48, 52),  # C
    (50, 59),  # G (melody dips to 55 in this bar)
    (48, 52),  # C
    (53, 57),  # F
    (48, 52),  # C
    (48, 52),  # C
    (48, 52),  # C
    (50, 55),  # G
    (48, 52),  # C
]


def parse_syllable(s):
    """Return (consonant, vowel, palatal) for a syllable string."""
    palatal = s.startswith('+')
    if palatal:
        s = s[1:]
    if s == 'N':
        return 'moraic', None, palatal
    if s == 'Q':
        return 'tsu', None, palatal
    if s.startswith('='):
        return 'none', s[1], palatal
    special = {'shi': ('s', 'i'), 'chi': ('t', 'i'), 'tsu': ('t', 'u'),
               'fu': ('h', 'u'), 'ji': ('z', 'i')}
    if s in special:
        cons, vowel = special[s]
        return cons, vowel, palatal
    if s[0] in VOWEL_NOTE:
        assert len(s) == 1, s
        return 'none', s, palatal
    assert len(s) == 2 and s[1] in VOWEL_NOTE, s
    return s[0], s[1], palatal


def vlq(n):
    out = [n & 0x7F]
    n >>= 7
    while n:
        out.append(0x80 | (n & 0x7F))
        n >>= 7
    return bytes(reversed(out))


def track(events):
    """events: list of (tick, bytes) -> MTrk chunk."""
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


def build(out_dir):
    bar_ticks = PPQ * BEATS_PER_BAR
    start = 4 * bar_ticks  # bar 5
    tempo_us = round(60_000_000 / BPM)
    conductor = [
        (0, meta(0x03, 'Conductor')),
        (0, bytes([0xFF, 0x58, 0x04, BEATS_PER_BAR, 0x02, 0x18, 0x08])),
        (0, b'\xff\x51\x03' + struct.pack('>I', tempo_us)[1:]),
        (0, meta(0x06, 'Intro (empty)')),
        (start, meta(0x06, 'Verse')),
    ]
    melody = [(0, meta(0x03, 'Melody'))]
    selector = [(0, meta(0x03, 'Selector'))]
    harmony = [(0, meta(0x03, 'Harmony'))]

    notes = 0
    for bar_index, bar in enumerate(BARS):
        total = sum(beats for _, _, beats in bar)
        assert abs(total - BEATS_PER_BAR) < 1e-9, (bar_index + 1, total)
        tick = start + bar_index * bar_ticks
        for syllable, pitch, beats in bar:
            dur = int(beats * PPQ)
            if pitch is not None:
                assert pitch >= 48, (syllable, pitch)
                cons, vowel, palatal = parse_syllable(syllable)
                gate = int(dur * 0.88)
                melody.append((tick, note_on(pitch, 100)))
                melody.append((tick + gate, note_off(pitch)))
                # Harmony joins just after the melody onset, so the
                # melody articulates the consonant alone (SPEC 3.1).
                join = tick + int(0.06 * PPQ)
                for hp in HARMONY[bar_index]:
                    assert 48 <= hp < pitch or hp != pitch, (bar_index, hp, pitch)
                    harmony.append((join, note_on(hp, 72)))
                    harmony.append((tick + gate, note_off(hp)))
                # Selector pickup in the gap before the note.
                sel_tick = tick - int(0.10 * PPQ)
                sel_dur = int(0.08 * PPQ)
                sel_notes = [CONS_NOTE[cons]]
                if vowel is not None:
                    sel_notes.append(VOWEL_NOTE[vowel])
                if palatal:
                    sel_notes.append(CONS_NOTE['palatal'])
                for note in sel_notes:
                    selector.append((sel_tick, note_on(note, 80)))
                    selector.append((sel_tick + sel_dur, note_off(note)))
                notes += 1
            tick += dur

    header = b'MThd' + struct.pack('>IHHH', 6, 1, 4, PPQ)
    data = (header + track(conductor) + track(melody)
            + track(selector) + track(harmony))
    path = os.path.join(out_dir, OUT_FILE)
    with open(path, 'wb') as f:
        f.write(data)
    print(f"wrote {path}: {len(data)} bytes, {notes} melody notes, "
          f"{len(BARS)} song bars (file bars 5-{4 + len(BARS)})")
    return path


def verify(path):
    """Read the file back and check the standing MIDI rules."""
    data = open(path, 'rb').read()
    assert data[:4] == b'MThd'
    fmt, ntracks, ppq = struct.unpack('>HHH', data[8:14])
    assert fmt == 1 and ppq == PPQ, (fmt, ppq)
    pos = 14
    tracks = []
    for _ in range(ntracks):
        assert data[pos:pos + 4] == b'MTrk'
        length = struct.unpack('>I', data[pos + 4:pos + 8])[0]
        tracks.append(data[pos + 8:pos + 8 + length])
        pos += 8 + length
    assert len(tracks) == 4, len(tracks)

    def parse_track(raw):
        events = []
        tick = 0
        i = 0
        running = None
        while i < len(raw):
            delta = 0
            while True:
                b = raw[i]
                i += 1
                delta = (delta << 7) | (b & 0x7F)
                if not b & 0x80:
                    break
            tick += delta
            status = raw[i]
            if status == 0xFF:
                kind = raw[i + 1]
                j = i + 2
                length = 0
                while True:
                    b = raw[j]
                    j += 1
                    length = (length << 7) | (b & 0x7F)
                    if not b & 0x80:
                        break
                payload = raw[j:j + length]
                if kind in (0x03, 0x06):  # track name / marker
                    assert all(c < 128 for c in payload), payload
                    events.append((tick, 'meta', kind, payload.decode('ascii')))
                i = j + length
                running = None
            elif status in (0xF0, 0xF7):
                raise AssertionError('sysex not expected')
            else:
                if status & 0x80:
                    running = status
                    i += 1
                else:
                    status = running
                kind = status & 0xF0
                channel = status & 0x0F
                nbytes = 1 if kind in (0xC0, 0xD0) else 2
                d1 = raw[i]
                d2 = raw[i + 1] if nbytes == 2 else 0
                i += nbytes
                events.append((tick, 'midi', status, channel, d1, d2))
        return events

    parsed = [parse_track(t) for t in tracks]
    names = [next(e[3] for e in ev if e[1] == 'meta' and e[2] == 0x03)
             for ev in parsed]
    assert names == ['Conductor', 'Melody', 'Selector', 'Harmony'], names
    bar_ticks = PPQ * BEATS_PER_BAR
    start = 4 * bar_ticks
    # Melody/harmony: pitch notes >= 48, channel 0, start at bar 5.
    for ti in (1, 3):
        ons = [e for e in parsed[ti] if e[1] == 'midi' and e[2] == 0x90]
        assert ons and all(e[4] >= 48 for e in ons), names[ti]
        assert all(e[3] == 0 for e in ons), names[ti]
        assert min(e[0] for e in ons) >= start, names[ti]
    melody_first = min(e[0] for e in parsed[1]
                       if e[1] == 'midi' and e[2] == 0x90)
    assert melody_first == start, melody_first
    # Selector: notes < 48 only, channel 0.
    sel_ons = [e for e in parsed[2] if e[1] == 'midi' and e[2] == 0x90]
    assert sel_ons and all(e[4] < 48 for e in sel_ons)
    assert all(e[3] == 0 for e in sel_ons)
    # Harmony joins after each melody onset, never before it.
    melody_ons = sorted(e[0] for e in parsed[1]
                        if e[1] == 'midi' and e[2] == 0x90)
    harmony_ons = sorted(e[0] for e in parsed[3]
                         if e[1] == 'midi' and e[2] == 0x90)
    assert len(harmony_ons) == 2 * len(melody_ons)
    for m_tick, h_tick in zip(melody_ons, harmony_ons[::2]):
        assert m_tick < h_tick < m_tick + PPQ // 2, (m_tick, h_tick)
    markers = [(e[0], e[3]) for e in parsed[0]
               if e[1] == 'meta' and e[2] == 0x06]
    assert (start, 'Verse') in markers, markers
    print(f"verified {path}: 4 tracks {names}, melody {len(melody_ons)} notes "
          f"from tick {melody_first} (bar 5), harmony {len(harmony_ons)} notes, "
          f"selector {len(sel_ons)} notes, ASCII meta only, channel 0")


def main():
    project = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_dir = os.path.join(project, 'examples')
    os.makedirs(out_dir, exist_ok=True)
    path = build(out_dir)
    verify(path)


if __name__ == '__main__':
    main()

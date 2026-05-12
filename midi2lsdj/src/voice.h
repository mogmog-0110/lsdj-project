#pragma once

#include <cstdint>
#include <vector>

#include "MidiFile.h"

namespace m2l {

// One note that started at this step, with the step at which it ends. off_step
// is the index of the FIRST step that no longer sustains the note — i.e. the
// step where a K command should be issued so the GB hardware actually goes
// silent. midifile's linkNotePairs() pairs note-on with the matching note-off.
struct AttackEvent {
    int pitch;     // MIDI 0..127
    int off_step;  // > on_step, clamped to grid size
};

// Outer index = step, inner = events starting at that step.
using TrackVoices = std::vector<std::vector<AttackEvent>>;

// quantize_steps_per_quarter is typically 4 (16th-note) or 8 (32nd-note).
// Caller must have called mf.linkNotePairs() / doTimeAnalysis() beforehand.
TrackVoices collect_track_voices(const smf::MidiFile& mf,
                                 int track_idx,
                                 int quantize_steps_per_quarter);

// One voice rendered to two parallel per-step grids:
//   notes[i] = LSDJ note byte for an attack at step i (0 = no attack)
//   kills[i] = non-zero iff a K command should fire at step i (note-off)
// LSDJ semantics: a new note attack implicitly stops the previous note, so
// kills are only effectful on cells without an attack. The packer applies
// that rule when serializing.
struct VoiceGrid {
    std::vector<std::uint8_t> notes;
    std::vector<std::uint8_t> kills;
};

// Pick the Nth-highest event from a step's chord. voice_n = 0 → top, 1 → 2nd,
// ..., -1 → bottom. Returns nullptr if the step has no event at that voice.
const AttackEvent* pick_voice_event(const std::vector<AttackEvent>& chord, int voice_n);

// Convenience: returns just the LSDJ note byte (or 0 for rest).
std::uint8_t pick_voice(const std::vector<AttackEvent>& chord, int voice_n);

// Materialize one voice's note + kill grid.
VoiceGrid extract_voice(const TrackVoices& voices, int voice_n);

// LSDJ note byte: 0 = rest, 1 = "C 3" enum (= MIDI 36), each subsequent value
// = +1 semitone. Range 1..156 covers up to "B F". Out-of-range → rest.
std::uint8_t midi_to_lsdj_note(int midi_pitch);

}  // namespace m2l

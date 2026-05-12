#include "voice.h"

#include <algorithm>
#include <functional>

#include "lsdj_compat.h"

namespace m2l {

std::uint8_t midi_to_lsdj_note(int midi_pitch) {
    if (midi_pitch < 36 || midi_pitch > 36 + 155) return LSDJ_PHRASE_NO_NOTE;
    return static_cast<std::uint8_t>(midi_pitch - 35);
}

TrackVoices collect_track_voices(const smf::MidiFile& mf,
                                 int track_idx,
                                 int quantize_steps_per_quarter) {
    const int tpq = mf.getTicksPerQuarterNote();
    if (tpq <= 0 || quantize_steps_per_quarter <= 0) return {};
    const int ticks_per_step = tpq / quantize_steps_per_quarter;
    if (ticks_per_step <= 0) return {};
    if (track_idx < 0 || track_idx >= mf.getTrackCount()) return {};

    const auto& track = mf[track_idx];
    int max_tick = 0;
    for (int i = 0; i < track.getEventCount(); ++i) {
        if (track[i].tick > max_tick) max_tick = track[i].tick;
    }
    const std::size_t total_steps =
        static_cast<std::size_t>((max_tick + ticks_per_step - 1) / ticks_per_step) + 1;

    auto quantize = [&](int t) {
        return (t + ticks_per_step / 2) / ticks_per_step;
    };

    TrackVoices grid(total_steps);
    for (int i = 0; i < track.getEventCount(); ++i) {
        const auto& ev = track[i];
        if (!ev.isNoteOn() || ev.getVelocity() == 0) continue;
        const int on_step = quantize(ev.tick);
        if (on_step < 0 || static_cast<std::size_t>(on_step) >= grid.size()) continue;

        // midifile's linkNotePairs sets a "linked" pointer on the note-on event
        // to the matching note-off. ev.getTickDuration() returns 0 if unlinked,
        // otherwise the duration in ticks.
        int off_step = on_step + 1;
        const int dur_ticks = ev.getTickDuration();
        if (dur_ticks > 0) {
            const int off_tick = ev.tick + dur_ticks;
            off_step = quantize(off_tick);
            if (off_step <= on_step) off_step = on_step + 1;
            if (static_cast<std::size_t>(off_step) > total_steps) {
                off_step = static_cast<int>(total_steps);
            }
        }
        grid[on_step].push_back({ev.getKeyNumber(), off_step});
    }
    return grid;
}

const AttackEvent* pick_voice_event(const std::vector<AttackEvent>& chord, int voice_n) {
    if (chord.empty()) return nullptr;
    std::vector<const AttackEvent*> sorted;
    sorted.reserve(chord.size());
    for (const auto& e : chord) sorted.push_back(&e);
    std::sort(sorted.begin(), sorted.end(),
              [](const AttackEvent* a, const AttackEvent* b) { return a->pitch > b->pitch; });
    int idx = voice_n;
    if (voice_n < 0) idx = static_cast<int>(sorted.size()) - 1;
    if (idx < 0 || idx >= static_cast<int>(sorted.size())) return nullptr;
    return sorted[idx];
}

std::uint8_t pick_voice(const std::vector<AttackEvent>& chord, int voice_n) {
    const auto* e = pick_voice_event(chord, voice_n);
    return e ? midi_to_lsdj_note(e->pitch) : LSDJ_PHRASE_NO_NOTE;
}

VoiceGrid extract_voice(const TrackVoices& voices, int voice_n) {
    VoiceGrid g;
    g.notes.assign(voices.size(), LSDJ_PHRASE_NO_NOTE);
    g.kills.assign(voices.size(), 0);
    for (std::size_t s = 0; s < voices.size(); ++s) {
        const AttackEvent* e = pick_voice_event(voices[s], voice_n);
        if (!e) continue;
        const std::uint8_t note = midi_to_lsdj_note(e->pitch);
        if (note == LSDJ_PHRASE_NO_NOTE) continue;
        g.notes[s] = note;
        const auto off = static_cast<std::size_t>(e->off_step);
        if (off > s && off < g.kills.size()) {
            g.kills[off] = 1;
        }
    }
    return g;
}

}  // namespace m2l

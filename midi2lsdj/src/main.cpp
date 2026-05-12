// midi2lsdj — Phase 5
//
// CLI orchestrator. Parses args, reads MIDI, hands per-track voice grids to
// the PhrasePacker (which dedups and writes into the LSDJ song), extracts the
// MIDI tempo, and writes a playable .sav.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "MidiFile.h"

#include "args.h"
#include "instruments.h"
#include "lsdj_compat.h"
#include "packer.h"
#include "voice.h"

namespace {

int extract_first_tempo_bpm(const smf::MidiFile& mf) {
    for (int t = 0; t < mf.getTrackCount(); ++t) {
        const auto& track = mf[t];
        for (int i = 0; i < track.getEventCount(); ++i) {
            if (track[i].isTempo()) {
                return static_cast<int>(std::lround(track[i].getTempoBPM()));
            }
        }
    }
    return 0;
}

int build_and_write_sav(const lsdj_song_t& song, const m2l::Args& args) {
    lsdj_sav_t* sav = nullptr;
    if (lsdj_error_t e = lsdj_sav_new(&sav, nullptr); e != LSDJ_SUCCESS || !sav) {
        std::fprintf(stderr, "error: lsdj_sav_new failed (err=%d)\n", e);
        return 2;
    }
    lsdj_sav_set_working_memory_song(sav, &song);

    lsdj_project_t* project = nullptr;
    if (lsdj_error_t e = lsdj_project_new(&project, nullptr); e != LSDJ_SUCCESS || !project) {
        std::fprintf(stderr, "error: lsdj_project_new failed (err=%d)\n", e);
        lsdj_sav_free(sav);
        return 3;
    }
    lsdj_project_set_name(project, args.project_name.c_str());
    lsdj_project_set_song(project, &song);
    if (lsdj_error_t e = lsdj_sav_set_project_copy(sav, 0, project, nullptr); e != LSDJ_SUCCESS) {
        std::fprintf(stderr, "error: lsdj_sav_set_project_copy failed (err=%d)\n", e);
        lsdj_project_free(project);
        lsdj_sav_free(sav);
        return 4;
    }
    lsdj_sav_set_active_project_index(sav, 0);

    if (lsdj_error_t e = lsdj_sav_write_to_file(sav, args.output.c_str(), nullptr);
        e != LSDJ_SUCCESS) {
        std::fprintf(stderr, "error: lsdj_sav_write_to_file failed (err=%d)\n", e);
        lsdj_project_free(project);
        lsdj_sav_free(sav);
        return 5;
    }
    lsdj_project_free(project);
    lsdj_sav_free(sav);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    m2l::Args args;
    if (!m2l::parse_args(argc, argv, args)) {
        m2l::print_usage(argv[0]);
        return 64;
    }

    smf::MidiFile mf;
    if (!mf.read(args.input)) {
        std::fprintf(stderr, "error: failed to read MIDI: %s\n", args.input.c_str());
        return 1;
    }
    mf.doTimeAnalysis();
    mf.linkNotePairs();

    std::printf("MIDI: %s, TPQ=%d, %d tracks, quantize=%d (1/%d note)\n",
                args.input.c_str(), mf.getTicksPerQuarterNote(), mf.getTrackCount(),
                args.quantize_steps_per_quarter,
                args.quantize_steps_per_quarter * 4);

    lsdj_song_t song{};
    std::memcpy(song.bytes, LSDJ_SONG_NEW_BYTES, LSDJ_SONG_BYTE_COUNT);
    m2l::setup_default_instruments(song);
    m2l::setup_groove_for_quantize(song, args.quantize_steps_per_quarter);

    // Cache per-track voices.
    std::vector<int> tracks_seen;
    std::vector<m2l::TrackVoices> track_voices;
    auto voices_for = [&](int idx) -> const m2l::TrackVoices& {
        for (std::size_t i = 0; i < tracks_seen.size(); ++i) {
            if (tracks_seen[i] == idx) return track_voices[i];
        }
        tracks_seen.push_back(idx);
        track_voices.push_back(m2l::collect_track_voices(mf, idx, args.quantize_steps_per_quarter));
        return track_voices.back();
    };

    // Stack the chord lists of multiple tracks into one TrackVoices. Useful
    // when a single LSDJ channel should carry several MIDI instrument tracks
    // (e.g. piano + strings + e.piano combined onto PU2).
    auto stacked_voices = [&](const std::vector<int>& indices) -> m2l::TrackVoices {
        std::size_t max_len = 0;
        for (int i : indices) max_len = std::max(max_len, voices_for(i).size());
        m2l::TrackVoices out(max_len);
        for (int i : indices) {
            const auto& v = voices_for(i);
            for (std::size_t s = 0; s < v.size(); ++s) {
                out[s].insert(out[s].end(), v[s].begin(), v[s].end());
            }
        }
        return out;
    };

    m2l::PhrasePacker packer(song, args.fuzzy, args.ignore_kills_in_dedup);

    for (const auto& m : args.mappings) {
        for (int idx : m.track_indices) {
            if (idx < 0 || idx >= mf.getTrackCount()) {
                std::fprintf(stderr, "error: track %d out of range\n", idx);
                return 1;
            }
        }
        const std::uint8_t inst = m2l::default_instrument_for(m.channel);
        std::string tracks_str;
        for (std::size_t k = 0; k < m.track_indices.size(); ++k) {
            if (k) tracks_str += "+";
            tracks_str += std::to_string(m.track_indices[k]);
        }
        std::printf("tracks %s -> %s (voice=%s, inst=%u)\n",
                    tracks_str.c_str(), m2l::channel_name(m.channel),
                    m2l::voice_name(m.voice_n), inst);

        m2l::TrackVoices voices_local;
        const m2l::TrackVoices* voices_ref = nullptr;
        if (m.track_indices.size() == 1) {
            voices_ref = &voices_for(m.track_indices[0]);
        } else {
            voices_local = stacked_voices(m.track_indices);
            voices_ref = &voices_local;
        }
        if (voices_ref->empty()) {
            std::fprintf(stderr, "warning: tracks %s have no quantizable notes (skipping)\n",
                         tracks_str.c_str());
            continue;
        }
        auto grid = m2l::extract_voice(*voices_ref, m.voice_n);
        if (!packer.add_voice(grid, m.channel, inst)) return 1;
    }

    const int bpm = args.forced_tempo > 0 ? args.forced_tempo : extract_first_tempo_bpm(mf);
    if (bpm > 0) {
        const auto clamped = static_cast<unsigned short>(std::clamp(bpm, 40, 295));
        if (lsdj_song_set_tempo(&song, clamped)) {
            std::printf("tempo: %u BPM\n", clamped);
        } else {
            std::fprintf(stderr, "warning: lsdj_song_set_tempo(%u) rejected\n", clamped);
        }
    }

    if (int rc = build_and_write_sav(song, args); rc != 0) return rc;

    const auto& s = packer.stats();
    const int phrase_total = s.phrases_allocated + s.phrases_reused;
    const int chain_total  = s.chains_allocated + s.chains_reused;
    std::printf("budget: %d/%d phrases (%d new + %d exact + %d K-merge + %d xpose + %d fuzzy reused, %d%% used)\n",
                s.phrases_allocated, LSDJ_PHRASE_COUNT,
                s.phrases_allocated, s.phrases_reused, s.phrases_kill_merged,
                s.phrases_transposed, s.phrases_fuzzy,
                100 * s.phrases_allocated / LSDJ_PHRASE_COUNT);
    std::printf("        %d/%d chains  (%d new + %d reused, %d%% used)\n",
                s.chains_allocated, LSDJ_CHAIN_COUNT,
                s.chains_allocated, s.chains_reused,
                100 * s.chains_allocated / LSDJ_CHAIN_COUNT);
    std::printf("        %d-row song on the busiest channel\n", s.sequence_rows_max);
    std::printf("        %d total phrase refs, %d total chain refs across all voices\n",
                phrase_total, chain_total);
    std::printf("        %d K commands emitted (note-off articulation)\n", s.kills_emitted);
    std::printf("wrote %s (project '%s')\n", args.output.c_str(), args.project_name.c_str());
    return 0;
}

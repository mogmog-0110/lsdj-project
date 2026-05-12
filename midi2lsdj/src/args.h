#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lsdj_compat.h"

namespace m2l {

struct TrackMapping {
    // One channel can be fed by 1+ MIDI tracks (e.g. piano + strings stacked
    // onto PU2). Voice extraction picks across the union of all listed tracks.
    std::vector<int> track_indices;
    lsdj_channel_t channel = LSDJ_CHANNEL_WAVE;
    int voice_n = 0;  // 0 = top, 1 = 2nd from top, -1 = bottom
};

struct Args {
    std::string input;
    std::string output;
    std::vector<TrackMapping> mappings;
    std::string project_name = "MIDI2L";
    int forced_tempo = 0;                  // 0 = use MIDI tempo
    int quantize_steps_per_quarter = 4;    // 4 = 16th notes (default), 8 = 32nd notes
    int fuzzy = 0;                         // 0 = exact dedup; N>0 allows up to N cells to differ
    bool ignore_kills_in_dedup = false;    // merge phrases that match notes+instruments even if K positions differ
};

bool parse_args(int argc, char** argv, Args& out);
void print_usage(const char* prog);

std::optional<lsdj_channel_t> parse_channel(std::string_view s);
const char* voice_name(int voice_n);

}  // namespace m2l

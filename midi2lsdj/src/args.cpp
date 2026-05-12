#include "args.h"

#include <cstdio>
#include <cstdlib>

namespace m2l {

std::optional<lsdj_channel_t> parse_channel(std::string_view s) {
    if (s == "pu1") return LSDJ_CHANNEL_PULSE1;
    if (s == "pu2") return LSDJ_CHANNEL_PULSE2;
    if (s == "wav") return LSDJ_CHANNEL_WAVE;
    if (s == "noi") return LSDJ_CHANNEL_NOISE;
    return std::nullopt;
}

const char* voice_name(int voice_n) {
    static thread_local char buf[16];
    if (voice_n == 0)  return "top";
    if (voice_n == -1) return "bottom";
    std::snprintf(buf, sizeof(buf), "nth(%d)", voice_n);
    return buf;
}

namespace {

std::optional<TrackMapping> parse_mapping(std::string_view s) {
    // Format: TRACKS:CHANNEL[:VOICE]
    //   TRACKS = N or N+M+K... (multiple tracks stacked onto same LSDJ channel)
    //   VOICE  = 'top' | 'bottom' | integer N (0 = top, 1 = 2nd, ...)
    const auto first = s.find(':');
    if (first == std::string_view::npos) return std::nullopt;
    const auto second = s.find(':', first + 1);

    TrackMapping m;
    m.track_indices.clear();
    std::string tracks_str = std::string(s.substr(0, first));
    std::size_t pos = 0;
    while (pos < tracks_str.size()) {
        std::size_t plus = tracks_str.find('+', pos);
        std::string token = tracks_str.substr(pos, plus - pos);
        m.track_indices.push_back(std::atoi(token.c_str()));
        if (plus == std::string::npos) break;
        pos = plus + 1;
    }
    if (m.track_indices.empty()) return std::nullopt;

    const auto ch_end = (second == std::string_view::npos) ? s.size() : second;
    auto ch = parse_channel(s.substr(first + 1, ch_end - first - 1));
    if (!ch) return std::nullopt;
    m.channel = *ch;

    if (second != std::string_view::npos) {
        std::string_view v = s.substr(second + 1);
        if (v == "top")          m.voice_n = 0;
        else if (v == "bottom")  m.voice_n = -1;
        else                     m.voice_n = std::atoi(std::string(v).c_str());
    }
    return m;
}

}  // namespace

bool parse_args(int argc, char** argv, Args& out) {
    // First pass: handle --help anywhere on the command line.
    for (int i = 1; i < argc; ++i) {
        std::string_view a = argv[i];
        if (a == "--help" || a == "-h") {
            print_usage(argv[0]);
            std::exit(0);
        }
    }

    if (argc < 3) return false;
    out.input  = argv[1];
    out.output = argv[2];
    for (int i = 3; i < argc; ++i) {
        std::string_view a = argv[i];
        if (a == "--map" && i + 1 < argc) {
            if (auto m = parse_mapping(argv[++i])) {
                out.mappings.push_back(*m);
            } else {
                std::fprintf(stderr, "error: bad --map value '%s' (expected TRACK:CHANNEL[:VOICE])\n",
                             argv[i]);
                return false;
            }
        } else if (a == "--name" && i + 1 < argc) {
            out.project_name = argv[++i];
        } else if (a == "--tempo" && i + 1 < argc) {
            out.forced_tempo = std::atoi(argv[++i]);
        } else if (a == "--ignore-kills") {
            out.ignore_kills_in_dedup = true;
        } else if (a == "--fuzzy" && i + 1 < argc) {
            out.fuzzy = std::atoi(argv[++i]);
            if (out.fuzzy < 0 || out.fuzzy > LSDJ_PHRASE_LENGTH) {
                std::fprintf(stderr, "error: --fuzzy must be in [0, %d]\n", LSDJ_PHRASE_LENGTH);
                return false;
            }
        } else if (a == "--quantize" && i + 1 < argc) {
            // q is the LSDJ-conventional name: 16 = 16th-note, 32 = 32nd-note,
            // 12 = triplet 8th (1/12 whole), 24 = triplet 16th. The math is:
            // steps_per_quarter = q / 4. We accept any q divisible by 4 in
            // the range that produces a usable groove value (1..15).
            const int q = std::atoi(argv[++i]);
            const int steps = q / 4;
            if (q <= 0 || q % 4 != 0 || steps < 1 || steps > 24) {
                std::fprintf(stderr,
                    "error: --quantize must be a multiple of 4 (8,12,16,24,32,...), got %d\n", q);
                return false;
            }
            out.quantize_steps_per_quarter = steps;
        } else {
            std::fprintf(stderr, "error: unknown arg '%.*s'\n",
                         static_cast<int>(a.size()), a.data());
            return false;
        }
    }
    if (out.mappings.empty()) {
        std::fprintf(stderr, "error: at least one --map TRACK:CHANNEL required\n");
        return false;
    }

    // Reject duplicate channel mappings (use TRACKS:CH:V with + to stack instead).
    for (std::size_t i = 0; i < out.mappings.size(); ++i) {
        for (std::size_t j = i + 1; j < out.mappings.size(); ++j) {
            if (out.mappings[i].channel == out.mappings[j].channel) {
                std::fprintf(stderr,
                    "error: channel %s is mapped twice; stack tracks with '+' (e.g. 7+1:pu2)\n",
                    out.mappings[i].channel == LSDJ_CHANNEL_PULSE1 ? "pu1" :
                    out.mappings[i].channel == LSDJ_CHANNEL_PULSE2 ? "pu2" :
                    out.mappings[i].channel == LSDJ_CHANNEL_WAVE   ? "wav" : "noi");
                return false;
            }
        }
    }
    return true;
}

void print_usage(const char* prog) {
    std::fprintf(stderr,
        "usage: %s <input.mid> <output.sav>\n"
        "         --map TRACKS:CHANNEL[:VOICE] [--map ...]\n"
        "         [--name STR] [--tempo BPM] [--quantize 16|32] [--fuzzy N] [--ignore-kills]\n"
        "  TRACKS:    one or more 0-based track indices joined by '+' (e.g. 7+1+2)\n"
        "  channels:  pu1 pu2 wav noi\n"
        "  voice:     top (default) | bottom | N  (N=0 top, 1=2nd from top, ...)\n"
        "  quantize:  16 = 16th (default), 32 = 32nd, 12 = triplet 8th, 24 = triplet 16th\n"
        "  fuzzy:     N = allow phrases that differ by up to N cells to share (lossy)\n"
        "  --ignore-kills  merge phrases whose notes+instruments match even if\n"
        "                  K (note-off) positions differ (melody-lossless, K-lossy)\n"
        "  example (4ch full-band, stack strings+piano on PU2):\n"
        "    %s in.mid out.sav --map 10:pu1:top --map 7+1:pu2:top \\\n"
        "                       --map 6:wav:bottom --map 11:noi:bottom --quantize 32\n",
        prog, prog);
}

}  // namespace m2l

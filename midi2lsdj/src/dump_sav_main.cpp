// dump_sav — read a .sav file and print its structure for inspection.
//
// Useful for:
// - Verifying what midi2lsdj produced
// - Comparing two savs to find differences
// - Inspecting third-party savs to learn from them
//
// Usage:
//   dump_sav <input.sav> [--slot N] [--phrases] [--chains] [--instruments]
//
// With no --phrases/--chains/--instruments flags, prints all of them.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

#include "lsdj_compat.h"

namespace {

void print_usage(const char* prog) {
    std::fprintf(stderr,
        "usage: %s <input.sav> [--slot N] [--working] [--phrases] [--chains] [--instruments] [--sequence]\n"
        "  --slot N   inspect project slot N (default: active project)\n"
        "  --working  inspect the working memory song instead of any project slot\n"
        "  flags filter what to print; with none, prints everything\n",
        prog);
}

const char* type_name(lsdj_instrument_type_t t) {
    switch (t) {
        case LSDJ_INSTRUMENT_TYPE_PULSE: return "pulse";
        case LSDJ_INSTRUMENT_TYPE_WAVE:  return "wave";
        case LSDJ_INSTRUMENT_TYPE_KIT:   return "kit";
        case LSDJ_INSTRUMENT_TYPE_NOISE: return "noise";
    }
    return "?";
}

const char* channel_name(lsdj_channel_t c) {
    switch (c) {
        case LSDJ_CHANNEL_PULSE1: return "PU1";
        case LSDJ_CHANNEL_PULSE2: return "PU2";
        case LSDJ_CHANNEL_WAVE:   return "WAV";
        case LSDJ_CHANNEL_NOISE:  return "NOI";
    }
    return "??";
}

// LSDJ note byte → printable name. byte 0 = rest, 1 = "C 3", 2 = "C#3", ...
std::string note_to_string(std::uint8_t n) {
    if (n == 0) return "---";
    static const char* pitches[] = {"C ","C#","D ","D#","E ","F ","F#","G ","G#","A ","A#","B "};
    const int idx = (n - 1) % 12;
    const int oct = 3 + (n - 1) / 12;
    char buf[4];
    static const char hex[] = "0123456789ABCDEF";
    if (oct < 0 || oct > 15) return "???";
    std::snprintf(buf, sizeof(buf), "%s%c", pitches[idx], hex[oct]);
    return buf;
}

void print_sequence(const lsdj_song_t& song) {
    std::printf("\n=== SONG (sequence) ===\n");
    std::printf("    PU1 PU2 WAV NOI\n");
    int last_nonempty = -1;
    for (int row = 0; row < 256; ++row) {
        bool any = false;
        for (int c = 0; c < 4; ++c) {
            if (lsdj_row_get_chain(&song, static_cast<std::uint8_t>(row),
                                   static_cast<lsdj_channel_t>(c)) != LSDJ_SONG_NO_CHAIN) {
                any = true; break;
            }
        }
        if (any) last_nonempty = row;
    }
    for (int row = 0; row <= last_nonempty; ++row) {
        std::printf(" %02X ", row);
        for (int c = 0; c < 4; ++c) {
            const auto chain = lsdj_row_get_chain(&song, static_cast<std::uint8_t>(row),
                                                  static_cast<lsdj_channel_t>(c));
            if (chain == LSDJ_SONG_NO_CHAIN) std::printf(" -- ");
            else                              std::printf(" %02X ", chain);
        }
        std::printf("\n");
    }
}

void print_chains(const lsdj_song_t& song) {
    std::printf("\n=== CHAINS ===\n");
    for (int ch = 0; ch < LSDJ_CHAIN_COUNT; ++ch) {
        if (!lsdj_chain_is_allocated(&song, static_cast<std::uint8_t>(ch))) continue;
        std::printf(" CHAIN %02X:", ch);
        for (int s = 0; s < LSDJ_CHAIN_LENGTH; ++s) {
            const auto p = lsdj_chain_get_phrase(&song, static_cast<std::uint8_t>(ch),
                                                 static_cast<std::uint8_t>(s));
            if (p == 0xFF) std::printf(" --");
            else            std::printf(" %02X", p);
        }
        std::printf("\n");
    }
}

void print_phrases(const lsdj_song_t& song) {
    std::printf("\n=== PHRASES ===\n");
    int count = 0;
    for (int ph = 0; ph < LSDJ_PHRASE_COUNT; ++ph) {
        if (!lsdj_phrase_is_allocated(&song, static_cast<std::uint8_t>(ph))) continue;
        ++count;
        std::printf(" PHRASE %02X: ", ph);
        for (int s = 0; s < LSDJ_PHRASE_LENGTH; ++s) {
            const auto n = lsdj_phrase_get_note(&song, static_cast<std::uint8_t>(ph),
                                                static_cast<std::uint8_t>(s));
            const auto i = lsdj_phrase_get_instrument(&song, static_cast<std::uint8_t>(ph),
                                                      static_cast<std::uint8_t>(s));
            if (n == 0) std::printf("---     ");
            else if (i == 0xFF) std::printf("%s     ", note_to_string(n).c_str());
            else                std::printf("%s I%02X ", note_to_string(n).c_str(), i);
        }
        std::printf("\n");
    }
    std::printf(" (%d phrases allocated of %d)\n", count, LSDJ_PHRASE_COUNT);
}

void print_instruments(const lsdj_song_t& song) {
    std::printf("\n=== INSTRUMENTS ===\n");
    for (int i = 0; i < LSDJ_INSTRUMENT_COUNT; ++i) {
        if (!lsdj_instrument_is_allocated(&song, static_cast<std::uint8_t>(i))) continue;
        const auto* name = lsdj_instrument_get_name(&song, static_cast<std::uint8_t>(i));
        const auto t = lsdj_instrument_get_type(&song, static_cast<std::uint8_t>(i));
        std::printf(" I%02X %-5.5s %-6s", i, name ? name : "?", type_name(t));
        if (t == LSDJ_INSTRUMENT_TYPE_PULSE || t == LSDJ_INSTRUMENT_TYPE_NOISE) {
            std::printf(" env=0x%02X", lsdj_instrument_get_envelope(&song, static_cast<std::uint8_t>(i)));
        }
        std::printf("\n");
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) { print_usage(argv[0]); return 64; }
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--help" || std::string_view(argv[i]) == "-h") {
            print_usage(argv[0]); return 0;
        }
    }

    std::string path = argv[1];
    int slot = -2;  // -2 = active, -1 = working memory
    bool show_seq = false, show_ch = false, show_ph = false, show_inst = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a = argv[i];
        if (a == "--slot" && i + 1 < argc) { slot = std::atoi(argv[++i]); }
        else if (a == "--working") { slot = -1; }
        else if (a == "--sequence")    { show_seq = true; }
        else if (a == "--chains")      { show_ch = true; }
        else if (a == "--phrases")     { show_ph = true; }
        else if (a == "--instruments") { show_inst = true; }
        else { std::fprintf(stderr, "unknown arg '%s'\n", argv[i]); return 64; }
    }
    if (!show_seq && !show_ch && !show_ph && !show_inst) {
        show_seq = show_ch = show_ph = show_inst = true;
    }

    lsdj_sav_t* sav = nullptr;
    if (lsdj_error_t e = lsdj_sav_read_from_file(path.c_str(), &sav, nullptr); e != LSDJ_SUCCESS || !sav) {
        std::fprintf(stderr, "error: failed to read sav: %s (err=%d)\n", path.c_str(), e);
        return 1;
    }

    if (slot == -2) slot = lsdj_sav_get_active_project_index(sav);
    std::printf("file: %s\n", path.c_str());
    std::printf("active project slot: %d\n", lsdj_sav_get_active_project_index(sav));

    lsdj_song_t* song_to_dump = nullptr;
    if (slot == -1) {
        std::printf("inspecting: working memory song\n");
        song_to_dump = lsdj_sav_get_working_memory_song(sav);
    } else if (slot >= 0 && slot < 32) {
        lsdj_project_t* p = lsdj_sav_get_project(sav, static_cast<std::uint8_t>(slot));
        if (!p) {
            std::printf("inspecting: slot %d (EMPTY)\n", slot);
        } else {
            std::printf("inspecting: slot %d, name='%.8s'\n", slot, lsdj_project_get_name(p));
            song_to_dump = lsdj_project_get_song(p);
        }
    }

    if (song_to_dump) {
        if (show_seq)  print_sequence(*song_to_dump);
        if (show_ch)   print_chains(*song_to_dump);
        if (show_ph)   print_phrases(*song_to_dump);
        if (show_inst) print_instruments(*song_to_dump);
    }

    lsdj_sav_free(sav);
    return 0;
}

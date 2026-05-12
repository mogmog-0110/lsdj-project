#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "lsdj_compat.h"
#include "voice.h"

namespace m2l {

struct PackerStats {
    int phrases_allocated   = 0;
    int phrases_reused      = 0;   // exact-match dedup hits
    int phrases_transposed  = 0;   // transpose-match dedup hits
    int phrases_kill_merged = 0;   // K-ignored dedup hits (melody preserved, K positions lossy)
    int phrases_fuzzy       = 0;   // fuzzy-match dedup hits (lossy on notes too)
    int chains_allocated    = 0;
    int chains_reused       = 0;
    int sequence_rows_max   = 0;
    int kills_emitted       = 0;
};

// PhrasePacker installs voice grids into an lsdj_song_t, allocating phrases
// and chains from a shared cursor and deduplicating phrases whose 16-cell
// content (notes + instruments + commands) is identical, with optional
// transpose- and fuzzy-tolerant matching.
class PhrasePacker {
public:
    // fuzzy_threshold: 0 = exact match only. >0 allows up to N cells to
    // differ when looking up a phrase, sacrificing precision for compression.
    explicit PhrasePacker(lsdj_song_t& song,
                          int fuzzy_threshold = 0,
                          bool ignore_kills = false);

    // Pack one voice onto the given channel. Returns false if the phrase or
    // chain budget is exhausted.
    bool add_voice(const VoiceGrid& grid,
                   lsdj_channel_t channel,
                   std::uint8_t instrument);

    const PackerStats& stats() const { return stats_; }

private:
    struct StoredPhrase {
        std::uint8_t phrase_idx;
        std::uint8_t base_first_note;  // Value of the first non-rest cell when stored.
    };

    lsdj_song_t& song_;
    int fuzzy_threshold_ = 0;
    bool ignore_kills_ = false;
    std::uint8_t next_phrase_ = 0;
    std::uint8_t next_chain_  = 0;
    // 48-byte exact-content key (notes + instruments + commands) → phrase idx.
    std::unordered_map<std::string, std::uint8_t> phrase_dedup_;
    // 32-byte K-ignored key (notes + instruments) → phrase idx. Same melody
    // with different note-off positions all hit this map.
    std::unordered_map<std::string, std::uint8_t> phrase_dedup_no_k_;
    // Transpose-normalized content key → (phrase idx, original first-note value).
    std::unordered_map<std::string, StoredPhrase> phrase_dedup_xpose_;
    // 32-byte chain-content key (16 phrase refs + 16 transpose bytes) → chain idx.
    std::unordered_map<std::string, std::uint8_t> chain_dedup_;
    PackerStats stats_;
};

const char* channel_name(lsdj_channel_t c);

}  // namespace m2l

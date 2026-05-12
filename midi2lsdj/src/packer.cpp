#include "packer.h"

#include <algorithm>
#include <cstdio>

namespace m2l {

namespace {

// liblsdj keeps allocation tables private; flip the bits ourselves at the
// offsets pulled from liblsdj/src/song_offsets.h.
constexpr std::size_t kPhraseAllocOffset = 0x3E82;
constexpr std::size_t kChainAllocOffset  = 0x3EA2;

void set_alloc_bit(lsdj_song_t& song, std::size_t base, std::uint8_t index, bool on) {
    auto& byte = song.bytes[base + (index / 8)];
    const std::uint8_t bit = static_cast<std::uint8_t>(1u << (index % 8));
    byte = on ? static_cast<std::uint8_t>(byte | bit)
              : static_cast<std::uint8_t>(byte & ~bit);
}

// Build a 48-byte key for dedup: 16 notes + 16 instruments + 16 commands.
// Identical content → identical key → reuses existing phrase index.
std::string phrase_key(const std::uint8_t* notes,
                       const std::uint8_t* insts,
                       const std::uint8_t* cmds) {
    std::string k;
    k.reserve(LSDJ_PHRASE_LENGTH * 3);
    for (std::size_t i = 0; i < LSDJ_PHRASE_LENGTH; ++i) k.push_back(static_cast<char>(notes[i]));
    for (std::size_t i = 0; i < LSDJ_PHRASE_LENGTH; ++i) k.push_back(static_cast<char>(insts[i]));
    for (std::size_t i = 0; i < LSDJ_PHRASE_LENGTH; ++i) k.push_back(static_cast<char>(cmds[i]));
    return k;
}

// Find the first non-rest note's value, or 0 if the phrase is all rests.
std::uint8_t first_note_value(const std::uint8_t* notes) {
    for (std::size_t i = 0; i < LSDJ_PHRASE_LENGTH; ++i) {
        if (notes[i] != LSDJ_PHRASE_NO_NOTE) return notes[i];
    }
    return 0;
}

// Build a transpose-normalized phrase key. Notes are shifted so the first
// non-rest note becomes 1 (LSDJ's lowest note). Two phrases with identical
// rhythm + intervals + instruments + commands but different absolute pitches
// produce the same key, so they can share a phrase entry with a chain-step
// transpose covering the pitch offset.
//
// Returns false if normalization would push any cell out of LSDJ's [1, 156]
// note range — in that case the caller should not transpose-dedup.
bool normalized_phrase_key(const std::uint8_t* notes,
                           const std::uint8_t* insts,
                           const std::uint8_t* cmds,
                           std::uint8_t first_note,
                           std::string& out_key) {
    out_key.clear();
    out_key.reserve(LSDJ_PHRASE_LENGTH * 3);
    if (first_note == 0) {
        // All-rest phrase: nothing to transpose, normalized == raw.
        for (std::size_t i = 0; i < LSDJ_PHRASE_LENGTH; ++i) out_key.push_back(0);
    } else {
        const int shift = 1 - static_cast<int>(first_note);  // brings first_note to 1
        for (std::size_t i = 0; i < LSDJ_PHRASE_LENGTH; ++i) {
            if (notes[i] == LSDJ_PHRASE_NO_NOTE) {
                out_key.push_back(0);
                continue;
            }
            const int v = static_cast<int>(notes[i]) + shift;
            if (v < 1 || v > 156) return false;
            out_key.push_back(static_cast<char>(v));
        }
    }
    for (std::size_t i = 0; i < LSDJ_PHRASE_LENGTH; ++i) out_key.push_back(static_cast<char>(insts[i]));
    for (std::size_t i = 0; i < LSDJ_PHRASE_LENGTH; ++i) out_key.push_back(static_cast<char>(cmds[i]));
    return true;
}

// Encode a signed semitone delta in the byte LSDJ uses for chain transpose.
// LSDJ stores transpose as one byte; negative values are two's-complement.
// Range we accept: [-128, 127]; out-of-range falls back to 0 (caller decides
// to skip transpose-dedup in that case).
std::uint8_t encode_transpose(int delta) {
    if (delta < -128 || delta > 127) return 0;
    return static_cast<std::uint8_t>(static_cast<std::int8_t>(delta));
}

// 32-byte chain key: 16 phrase refs followed by 16 transpose bytes.
std::string chain_key(const std::uint8_t* phrase_refs, const std::uint8_t* transposes) {
    std::string k;
    k.reserve(LSDJ_CHAIN_LENGTH * 2);
    for (std::size_t i = 0; i < LSDJ_CHAIN_LENGTH; ++i) k.push_back(static_cast<char>(phrase_refs[i]));
    for (std::size_t i = 0; i < LSDJ_CHAIN_LENGTH; ++i) k.push_back(static_cast<char>(transposes[i]));
    return k;
}

// 32-byte phrase key WITHOUT commands: notes + instruments only. Used for
// "ignore-kills" dedup: same melody with different K positions still match.
std::string phrase_key_no_k(const std::uint8_t* notes, const std::uint8_t* insts) {
    std::string k;
    k.reserve(LSDJ_PHRASE_LENGTH * 2);
    for (std::size_t i = 0; i < LSDJ_PHRASE_LENGTH; ++i) k.push_back(static_cast<char>(notes[i]));
    for (std::size_t i = 0; i < LSDJ_PHRASE_LENGTH; ++i) k.push_back(static_cast<char>(insts[i]));
    return k;
}

}  // namespace

const char* channel_name(lsdj_channel_t c) {
    switch (c) {
        case LSDJ_CHANNEL_PULSE1: return "PU1";
        case LSDJ_CHANNEL_PULSE2: return "PU2";
        case LSDJ_CHANNEL_WAVE:   return "WAV";
        case LSDJ_CHANNEL_NOISE:  return "NOI";
    }
    return "??";
}

PhrasePacker::PhrasePacker(lsdj_song_t& song, int fuzzy_threshold, bool ignore_kills)
    : song_(song), fuzzy_threshold_(fuzzy_threshold), ignore_kills_(ignore_kills) {}

bool PhrasePacker::add_voice(const VoiceGrid& grid,
                             lsdj_channel_t channel,
                             std::uint8_t instrument) {
    // Pre-build per-phrase note + instrument + command arrays so we can hash
    // before committing — duplicates don't burn an allocation.
    const std::size_t total = grid.notes.size();
    const std::size_t needed_phrases =
        (total + LSDJ_PHRASE_LENGTH - 1) / LSDJ_PHRASE_LENGTH;

    // Per-phrase chunk: ref + transpose-byte to apply at chain-step level.
    std::vector<std::uint8_t> chain_phrase_refs(needed_phrases);
    std::vector<std::uint8_t> chain_phrase_xpose(needed_phrases, 0);

    for (std::size_t pi = 0; pi < needed_phrases; ++pi) {
        std::uint8_t notes[LSDJ_PHRASE_LENGTH];
        std::uint8_t insts[LSDJ_PHRASE_LENGTH];
        std::uint8_t cmds[LSDJ_PHRASE_LENGTH];
        for (std::size_t step = 0; step < LSDJ_PHRASE_LENGTH; ++step) {
            const std::size_t src = pi * LSDJ_PHRASE_LENGTH + step;
            const std::uint8_t note = src < total ? grid.notes[src] : LSDJ_PHRASE_NO_NOTE;
            const std::uint8_t kill = src < total ? grid.kills[src] : 0;
            notes[step] = note;
            insts[step] = note != LSDJ_PHRASE_NO_NOTE ? instrument : LSDJ_PHRASE_NO_INSTRUMENT;
            if (kill && note == LSDJ_PHRASE_NO_NOTE) {
                cmds[step] = static_cast<std::uint8_t>(LSDJ_COMMAND_K);
            } else {
                cmds[step] = static_cast<std::uint8_t>(LSDJ_COMMAND_NONE);
            }
        }

        const std::string key = phrase_key(notes, insts, cmds);
        std::uint8_t phrase_idx;
        std::uint8_t xpose_byte = 0;
        bool reused_exact = false;
        bool reused_xpose = false;

        // (1) Exact-content match — no transpose needed.
        if (auto it = phrase_dedup_.find(key); it != phrase_dedup_.end()) {
            phrase_idx = it->second;
            reused_exact = true;
            ++stats_.phrases_reused;
        }

        // (1a) K-ignored match: notes + instruments identical, K positions may
        // differ. Lossless on melody, lossy on note-off timing.
        if (!reused_exact && ignore_kills_) {
            const std::string nk_key = phrase_key_no_k(notes, insts);
            if (auto it = phrase_dedup_no_k_.find(nk_key); it != phrase_dedup_no_k_.end()) {
                phrase_idx = it->second;
                reused_exact = true;
                ++stats_.phrases_kill_merged;
            }
        }

        // (1b) Fuzzy match (notes only, ignores instruments + commands).
        if (!reused_exact && fuzzy_threshold_ > 0) {
            for (const auto& [stored_key, stored_idx] : phrase_dedup_) {
                int diffs = 0;
                for (std::size_t i = 0; i < LSDJ_PHRASE_LENGTH; ++i) {
                    if (stored_key[i] != key[i]) {
                        ++diffs;
                        if (diffs > fuzzy_threshold_) break;
                    }
                }
                if (diffs <= fuzzy_threshold_) {
                    phrase_idx = stored_idx;
                    reused_exact = true;
                    ++stats_.phrases_fuzzy;
                    break;
                }
            }
        }

        // (2) Transpose-normalized match — reuse stored phrase, chain transpose.
        const std::uint8_t cur_first = first_note_value(notes);
        std::string norm_key;
        const bool can_normalize = !reused_exact &&
            normalized_phrase_key(notes, insts, cmds, cur_first, norm_key);
        if (!reused_exact && can_normalize && cur_first != 0) {
            if (auto xit = phrase_dedup_xpose_.find(norm_key); xit != phrase_dedup_xpose_.end()) {
                const int delta = static_cast<int>(cur_first) -
                                  static_cast<int>(xit->second.base_first_note);
                if (delta >= -128 && delta <= 127) {
                    phrase_idx = xit->second.phrase_idx;
                    xpose_byte = encode_transpose(delta);
                    reused_xpose = true;
                    ++stats_.phrases_transposed;
                }
            }
        }

        // (3) Allocate a fresh phrase if nothing matched.
        if (!reused_exact && !reused_xpose) {
            if (next_phrase_ >= LSDJ_PHRASE_COUNT) {
                std::fprintf(stderr, "error: phrase budget exhausted at chunk %zu\n", pi);
                return false;
            }
            phrase_idx = next_phrase_++;
            ++stats_.phrases_allocated;
            phrase_dedup_.emplace(key, phrase_idx);
            if (ignore_kills_) {
                phrase_dedup_no_k_.emplace(phrase_key_no_k(notes, insts), phrase_idx);
            }
            if (can_normalize && cur_first != 0) {
                phrase_dedup_xpose_.emplace(norm_key, StoredPhrase{phrase_idx, cur_first});
            }
            set_alloc_bit(song_, kPhraseAllocOffset, phrase_idx, true);
            for (std::size_t step = 0; step < LSDJ_PHRASE_LENGTH; ++step) {
                const auto step8 = static_cast<std::uint8_t>(step);
                lsdj_phrase_set_note(&song_, phrase_idx, step8, notes[step]);
                lsdj_phrase_set_instrument(&song_, phrase_idx, step8, insts[step]);
                if (cmds[step] != LSDJ_COMMAND_NONE) {
                    lsdj_phrase_set_command(&song_, phrase_idx, step8,
                                            static_cast<lsdj_command_t>(cmds[step]));
                    lsdj_phrase_set_command_value(&song_, phrase_idx, step8, 0);
                    ++stats_.kills_emitted;
                }
            }
        }

        chain_phrase_refs[pi]  = phrase_idx;
        chain_phrase_xpose[pi] = xpose_byte;
    }

    const std::size_t needed_chains =
        (needed_phrases + LSDJ_CHAIN_LENGTH - 1) / LSDJ_CHAIN_LENGTH;

    // Build each chain's 16-(phrase, transpose) array, hash, reuse if seen.
    std::vector<std::uint8_t> chain_indices(needed_chains);
    for (std::size_t ci = 0; ci < needed_chains; ++ci) {
        std::uint8_t refs[LSDJ_CHAIN_LENGTH];
        std::uint8_t xpose[LSDJ_CHAIN_LENGTH];
        for (std::size_t step = 0; step < LSDJ_CHAIN_LENGTH; ++step) {
            const std::size_t pi = ci * LSDJ_CHAIN_LENGTH + step;
            if (pi < needed_phrases) {
                refs[step]  = chain_phrase_refs[pi];
                xpose[step] = chain_phrase_xpose[pi];
            } else {
                refs[step]  = 0xFF;
                xpose[step] = 0;
            }
        }
        const std::string key = chain_key(refs, xpose);

        std::uint8_t chain_idx;
        if (auto it = chain_dedup_.find(key); it != chain_dedup_.end()) {
            chain_idx = it->second;
            ++stats_.chains_reused;
        } else {
            if (next_chain_ >= LSDJ_CHAIN_COUNT) {
                std::fprintf(stderr, "error: chain budget exhausted (chunk %zu)\n", ci);
                return false;
            }
            chain_idx = next_chain_++;
            chain_dedup_.emplace(key, chain_idx);
            ++stats_.chains_allocated;
            set_alloc_bit(song_, kChainAllocOffset, chain_idx, true);
            for (std::size_t step = 0; step < LSDJ_CHAIN_LENGTH; ++step) {
                lsdj_chain_set_phrase(&song_, chain_idx,
                                      static_cast<std::uint8_t>(step), refs[step]);
                if (xpose[step] != 0) {
                    lsdj_chain_set_transposition(&song_, chain_idx,
                                                 static_cast<std::uint8_t>(step), xpose[step]);
                }
            }
        }
        chain_indices[ci] = chain_idx;
    }

    for (std::size_t r = 0; r < chain_indices.size(); ++r) {
        lsdj_row_set_chain(&song_, static_cast<std::uint8_t>(r), channel, chain_indices[r]);
    }
    if (static_cast<int>(chain_indices.size()) > stats_.sequence_rows_max) {
        stats_.sequence_rows_max = static_cast<int>(chain_indices.size());
    }

    std::printf("  %s: %zu cells -> %zu phrase chunks, %zu chain chunks; chains used: ",
                channel_name(channel), total, needed_phrases, chain_indices.size());
    for (auto i : chain_indices) std::printf("%u ", i);
    std::printf("\n");
    return true;
}

}  // namespace m2l

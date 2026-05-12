#pragma once

#include <cstdint>

#include "lsdj_compat.h"

namespace m2l {

// Reserved instrument slots for the four channel archetypes. Picked at the
// low end of the table so the user has plenty of free slots above for
// hand-authored variations inside LSDJ.
constexpr std::uint8_t kInstPulse1 = 0;  // PU1 — thin lead (25% width)
constexpr std::uint8_t kInstPulse2 = 1;  // PU2 — full square (50% width)
constexpr std::uint8_t kInstWave   = 2;  // WAV
constexpr std::uint8_t kInstNoise  = 3;  // NOI

// Allocates and writes default ADSR/wave/noise parameters into slots 0..2 of
// the song. Idempotent — calling it on a song that already has these slots
// populated will overwrite with our defaults.
void setup_default_instruments(lsdj_song_t& song);

// Map an LSDJ channel to its default instrument index.
std::uint8_t default_instrument_for(lsdj_channel_t channel);

// Configure groove 0 so that one phrase step equals one quantizer cell. The
// LSDJ default groove (6/6) makes a step last 1/16 of a quarter note; if our
// grid is finer (e.g. 1/32-spaced for quantize=32) we must shorten the step
// or the song plays slower than the source MIDI.
//
// quantize_steps_per_quarter = 4 → default 16th-note groove (step=6)
//                             = 8 → 32nd-note groove (step=3)
void setup_groove_for_quantize(lsdj_song_t& song, int quantize_steps_per_quarter);

}  // namespace m2l

#include "instruments.h"

#include <cstddef>

namespace m2l {

namespace {

// liblsdj keeps INSTRUMENT_ALLOCATION_TABLE_OFFSET in a private header. The
// alloc table is one byte per instrument (non-zero = allocated). Mirrored
// here so we can flip the bit ourselves.
constexpr std::size_t kInstrumentAllocOffset = 0x2040;

void allocate(lsdj_song_t& song, std::uint8_t inst) {
    song.bytes[kInstrumentAllocOffset + inst] = 1;
}

}  // namespace

void setup_default_instruments(lsdj_song_t& song) {
    // ---- Slot 0: pulse 1 (PU1) — 12.5% pulse width = nasal/thin lead that
    // cuts through. Panned LEFT. envelope 0xA0 = max volume, no decay →
    // notes ring until the next attack. Triangle vibrato @ TICK speed adds a
    // subtle "singing" expression on sustained melody notes — typical for
    // chiptune leads.
    allocate(song, kInstPulse1);
    lsdj_instrument_set_type(&song, kInstPulse1, LSDJ_INSTRUMENT_TYPE_PULSE);
    lsdj_instrument_set_name(&song, kInstPulse1, "LEAD");
    lsdj_instrument_set_envelope(&song, kInstPulse1, 0xA0);
    lsdj_instrument_set_panning(&song, kInstPulse1, LSDJ_PAN_LEFT);
    lsdj_instrument_pulse_set_pulse_width(&song, kInstPulse1, LSDJ_INSTRUMENT_PULSE_WIDTH_125);
    lsdj_instrument_pulse_set_length(&song, kInstPulse1, LSDJ_INSTRUMENT_PULSE_LENGTH_INFINITE);
    lsdj_instrument_set_vibrato_direction(&song, kInstPulse1, LSDJ_INSTRUMENT_VIBRATO_UP);
    lsdj_instrument_set_vibrato_shape_and_plv_speed(&song, kInstPulse1,
                                                    LSDJ_INSTRUMENT_VIBRATO_TRIANGLE,
                                                    LSDJ_INSTRUMENT_PLV_TICK);

    // ---- Slot 1: pulse 2 (PU2) — classic 50% square. Panned RIGHT.
    // Combined with PU1's narrow pulse + opposite panning, melody and
    // harmony are unambiguously separated.
    allocate(song, kInstPulse2);
    lsdj_instrument_set_type(&song, kInstPulse2, LSDJ_INSTRUMENT_TYPE_PULSE);
    lsdj_instrument_set_name(&song, kInstPulse2, "HARMO");
    lsdj_instrument_set_envelope(&song, kInstPulse2, 0xA0);
    lsdj_instrument_set_panning(&song, kInstPulse2, LSDJ_PAN_RIGHT);
    lsdj_instrument_pulse_set_pulse_width(&song, kInstPulse2, LSDJ_INSTRUMENT_PULSE_WIDTH_50);
    lsdj_instrument_pulse_set_length(&song, kInstPulse2, LSDJ_INSTRUMENT_PULSE_LENGTH_INFINITE);

    // ---- Slot 2: wave (WAV). Centered (LR), max volume. References synth 0
    // which we configure below to a sawtooth → fat, harmonically rich bass
    // (sine alone sounds underwhelming on Game Boy WAV channel).
    allocate(song, kInstWave);
    lsdj_instrument_set_type(&song, kInstWave, LSDJ_INSTRUMENT_TYPE_WAVE);
    lsdj_instrument_set_name(&song, kInstWave, "WAV");
    lsdj_instrument_set_panning(&song, kInstWave, LSDJ_PAN_LEFT_RIGHT);
    lsdj_instrument_wave_set_volume(&song, kInstWave, LSDJ_INSTRUMENT_WAVE_VOLUME_3);
    lsdj_instrument_wave_set_synth(&song, kInstWave, 0);

    // Synth 0: sawtooth waveform with full volume start/end → consistent loud
    // bass. The "wave_overwritten" flag tells LSDJ this synth controls the
    // wavetable so the wave instrument actually uses our synth output.
    lsdj_synth_set_waveform(&song, 0, LSDJ_SYNTH_WAVEFORM_SAW);
    lsdj_synth_set_volume_start(&song, 0, 0x10);
    lsdj_synth_set_volume_end(&song, 0, 0x10);
    lsdj_synth_set_wave_overwritten(&song, 0, false);

    // ---- Slot 3: noise (NOI). Centered, snappy envelope for drum hits.
    allocate(song, kInstNoise);
    lsdj_instrument_set_type(&song, kInstNoise, LSDJ_INSTRUMENT_TYPE_NOISE);
    lsdj_instrument_set_name(&song, kInstNoise, "NOI");
    lsdj_instrument_set_envelope(&song, kInstNoise, 0xA1);
    lsdj_instrument_set_panning(&song, kInstNoise, LSDJ_PAN_LEFT_RIGHT);
}

std::uint8_t default_instrument_for(lsdj_channel_t channel) {
    switch (channel) {
        case LSDJ_CHANNEL_PULSE1: return kInstPulse1;
        case LSDJ_CHANNEL_PULSE2: return kInstPulse2;
        case LSDJ_CHANNEL_WAVE:   return kInstWave;
        case LSDJ_CHANNEL_NOISE:  return kInstNoise;
    }
    return kInstPulse1;
}

void setup_groove_for_quantize(lsdj_song_t& song, int quantize_steps_per_quarter) {
    // LSDJ groove value = number of internal ticks per step. The default of 6
    // produces a 16th-note step (= 4 steps per quarter). Scale linearly:
    //   step_ticks = 24 / steps_per_quarter
    // so quantize=4 → 6 (default), quantize=8 → 3 (32nd).
    if (quantize_steps_per_quarter <= 0) return;
    int v = 24 / quantize_steps_per_quarter;
    if (v < 1) v = 1;
    if (v > 15) v = 15;
    const auto step_value = static_cast<std::uint8_t>(v);
    for (std::uint8_t step = 0; step < LSDJ_GROOVE_LENGTH; ++step) {
        lsdj_groove_set_step(&song, 0, step, step_value);
    }
}

}  // namespace m2l

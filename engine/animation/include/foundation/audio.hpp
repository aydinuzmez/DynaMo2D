#pragma once
#include "foundation/project.hpp"
#include <cstddef>
#include <span>

namespace foundation {
/// PCM WAV decoded to interleaved signed 16-bit samples.
struct PcmWave {
    unsigned sample_rate{};
    unsigned channels{};
    std::vector<std::int16_t> samples;
    /// Peak absolute amplitudes, grouped by time across all channels.
    std::vector<double> waveform_peaks(std::size_t max_bins) const;
};
/// Accept RIFF PCM mono/stereo, 8/16/24/32-bit, at most 256 MiB.
ProjectResult<PcmWave> decode_pcm_wav(std::span<const std::byte> bytes);
/// Map a bounded signed animation tick to a sample frame, rounded toward negative infinity.
std::int64_t audio_timeline_frame(AnimationTick tick, unsigned rate);
/// Quantize a bounded reference offset to the nearest frame, with ties away from zero.
std::int64_t audio_offset_frame(AnimationTick tick, unsigned rate);
/// Export the clip interval as PCM16, padding any uncovered duration with silence.
ProjectResult<std::vector<std::byte>> encode_timeline_wav(const PcmWave& wave, AnimationTick offset,
                                                         AnimationTick duration);
/// Export the half-open timeline interval on the same sample grid as playback.
ProjectResult<std::vector<std::byte>> encode_timeline_wav(const PcmWave& wave, AnimationTick offset,
                                                         AnimationTick first, AnimationTick end);
}

#include "foundation/audio.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace foundation {
namespace {
constexpr std::size_t byte_limit = 256u * 1024 * 1024;
auto fail(const char* detail) { return std::unexpected(ProjectError{ProjectErrorCode::malformed, detail}); }
unsigned read(std::span<const std::byte> data, std::size_t at, unsigned count) {
    unsigned result = 0;
    for (unsigned i = 0; i < count; ++i) result |= std::to_integer<unsigned>(data[at+i]) << (8*i);
    return result;
}
bool tag(std::span<const std::byte> data, std::size_t at, const char* value) {
    for (unsigned i = 0; i < 4; ++i)
        if (std::to_integer<unsigned>(data[at+i]) != static_cast<unsigned char>(value[i])) return false;
    return true;
}
void append(std::vector<std::byte>& out, unsigned value, unsigned count) {
    for (unsigned i = 0; i < count; ++i) out.push_back(static_cast<std::byte>((value >> (8*i)) & 255u));
}
void append_tag(std::vector<std::byte>& out, const char* value) {
    for (unsigned i=0;i<4;++i) out.push_back(static_cast<std::byte>(value[i]));
}
bool valid_wave(const PcmWave& wave) {
    return wave.sample_rate >= 8000 && wave.sample_rate <= 192000 &&
        (wave.channels == 1 || wave.channels == 2) && wave.samples.size() % wave.channels == 0;
}
}
ProjectResult<PcmWave> decode_pcm_wav(std::span<const std::byte> data) {
    if (data.size() < 12 || data.size() > byte_limit || !tag(data,0,"RIFF") || !tag(data,8,"WAVE") ||
        read(data,4,4) != data.size()-8) return fail("Invalid RIFF WAV header or size");
    PcmWave wave;
    unsigned bits = 0, alignment = 0;
    bool format_seen = false, samples_seen = false;
    std::span<const std::byte> samples;
    for (std::size_t at=12; at<data.size();) {
        if (data.size()-at < 8) return fail("Truncated WAV chunk");
        const auto length = read(data,at+4,4);
        const auto padded = static_cast<std::size_t>(length) + (length & 1);
        if (padded > data.size()-at-8) return fail("Truncated WAV payload");
        if (tag(data,at,"fmt ")) {
            if (format_seen || length < 16 || read(data,at+8,2)!=1) return fail("Expected one PCM format chunk");
            format_seen=true;
            wave.channels=read(data,at+10,2);
            wave.sample_rate=read(data,at+12,4);
            alignment=read(data,at+20,2);
            bits=read(data,at+22,2);
            if (!valid_wave(wave) || (bits!=8&&bits!=16&&bits!=24&&bits!=32) ||
                alignment!=wave.channels*(bits/8) || read(data,at+16,4)!=wave.sample_rate*alignment)
                return fail("Unsupported PCM format");
        } else if (tag(data,at,"data")) {
            if (samples_seen) return fail("Multiple WAV data chunks");
            samples_seen=true;
            samples=data.subspan(at+8,length);
        }
        at+=8+padded;
    }
    if (!format_seen || !samples_seen || samples.empty() || samples.size()%alignment)
        return fail("Missing or incomplete PCM frames");
    const unsigned width=bits/8;
    if (samples.size()/width > byte_limit/2) return fail("Decoded PCM exceeds memory limit");
    wave.samples.reserve(samples.size()/width);
    for (std::size_t at=0;at<samples.size();at+=width) {
        const auto value=read(samples,at,width);
        const unsigned high=value >> (bits>16 ? bits-16 : 0);
        wave.samples.push_back(bits==8 ? static_cast<std::int16_t>((static_cast<int>(value)-128)*256) :
            static_cast<std::int16_t>(high < 32768 ? static_cast<int>(high) : static_cast<int>(high)-65536));
    }
    return wave;
}
std::vector<double> PcmWave::waveform_peaks(std::size_t max_bins) const {
    if (!valid_wave(*this) || max_bins==0) return {};
    const auto frames=samples.size()/channels;
    const auto bins=std::min(frames,max_bins);
    std::vector<double> peaks(bins);
    for (std::size_t frame=0;frame<frames;++frame)
        for (unsigned channel=0;channel<channels;++channel) {
            auto& peak=peaks[frame*bins/frames];
            peak=std::max(peak,std::abs(static_cast<double>(samples[frame*channels+channel]))/32768.0);
        }
    return peaks;
}
std::int64_t audio_timeline_frame(AnimationTick tick, unsigned rate) {
    const auto scaled = (tick % animation_ticks_per_second) * rate;
    const auto whole = (tick / animation_ticks_per_second) * rate;
    return whole + scaled / animation_ticks_per_second - (scaled % animation_ticks_per_second < 0);
}

std::int64_t audio_offset_frame(AnimationTick tick, unsigned rate) {
    const auto scaled = (tick % animation_ticks_per_second) * rate;
    const auto half = animation_ticks_per_second / 2;
    return (tick / animation_ticks_per_second) * rate +
           (scaled + (scaled < 0 ? -half : half)) / animation_ticks_per_second;
}

ProjectResult<std::vector<std::byte>> encode_timeline_wav(const PcmWave& wave, AnimationTick offset, AnimationTick duration) {
    return encode_timeline_wav(wave, offset, 0, duration);
}

ProjectResult<std::vector<std::byte>> encode_timeline_wav(const PcmWave& wave, AnimationTick offset,
                                                         AnimationTick first, AnimationTick end) {
    if (!valid_wave(wave) || offset < -max_animation_tick || offset > max_animation_tick ||
        first < 0 || end < first || end > max_animation_tick) return fail("Invalid audio timeline");
    const auto first_frame = audio_timeline_frame(first, wave.sample_rate);
    const auto frames = static_cast<std::uint64_t>(audio_timeline_frame(end, wave.sample_rate) - first_frame);
    if (frames > (byte_limit-44)/(wave.channels*2)) return fail("Audio export exceeds size limit");
    const auto data_bytes=static_cast<unsigned>(frames*wave.channels*2);
    // Round the reference offset to the nearest source-frame boundary.
    const auto start=audio_offset_frame(offset, wave.sample_rate);
    std::vector<std::byte> out;
    out.reserve(44+data_bytes);
    append_tag(out,"RIFF"); append(out,36+data_bytes,4); append_tag(out,"WAVE");
    append_tag(out,"fmt "); append(out,16,4); append(out,1,2); append(out,wave.channels,2);
    append(out,wave.sample_rate,4); append(out,wave.sample_rate*wave.channels*2,4);
    append(out,wave.channels*2,2); append(out,16,2); append_tag(out,"data"); append(out,data_bytes,4);
    for (std::uint64_t frame=0;frame<frames;++frame) {
        const auto source=first_frame + static_cast<std::int64_t>(frame) - start;
        for (unsigned channel=0;channel<wave.channels;++channel) {
            const auto value=source>=0 && static_cast<std::uint64_t>(source)<wave.samples.size()/wave.channels ?
                wave.samples[static_cast<std::size_t>(source)*wave.channels+channel] : 0;
            append(out,static_cast<std::uint16_t>(value),2);
        }
    }
    return out;
}
}

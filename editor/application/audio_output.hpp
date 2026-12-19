#pragma once

#include <cstdint>
#include <cstring>
#include <span>

#if defined(__APPLE__)
#include <AudioToolbox/AudioToolbox.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <vector>
#endif

namespace foundation::editor {

// Owns the platform output buffer until playback is stopped. All calls are
// made on the editor thread; the device callback never touches editor state.
class AudioOutput {
public:
    AudioOutput() = default;
    ~AudioOutput() { stop(); }
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    bool play(std::span<const std::int16_t> samples, unsigned rate, unsigned channels) {
        stop();
        if (samples.empty()) return true;
        if (samples.size_bytes() > UINT32_MAX) return false;
#if defined(__APPLE__)
        AudioStreamBasicDescription format{};
        format.mSampleRate = rate;
        format.mFormatID = kAudioFormatLinearPCM;
        format.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
        format.mBytesPerPacket = format.mBytesPerFrame = channels * 2;
        format.mFramesPerPacket = 1;
        format.mChannelsPerFrame = channels;
        format.mBitsPerChannel = 16;
        if (AudioQueueNewOutput(&format, [](void*, AudioQueueRef, AudioQueueBufferRef) {},
                                nullptr, nullptr, nullptr, 0, &queue_) != noErr) return false;
        AudioQueueBufferRef buffer{};
        if (AudioQueueAllocateBuffer(queue_, static_cast<UInt32>(samples.size_bytes()), &buffer) != noErr) {
            stop();
            return false;
        }
        std::memcpy(buffer->mAudioData, samples.data(), samples.size_bytes());
        buffer->mAudioDataByteSize = static_cast<UInt32>(samples.size_bytes());
        if (AudioQueueEnqueueBuffer(queue_, buffer, 0, nullptr) != noErr ||
            AudioQueueStart(queue_, nullptr) != noErr) {
            stop();
            return false;
        }
        return true;
#elif defined(_WIN32)
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = static_cast<WORD>(channels);
        format.nSamplesPerSec = rate;
        format.nBlockAlign = static_cast<WORD>(channels * 2);
        format.nAvgBytesPerSec = rate * format.nBlockAlign;
        format.wBitsPerSample = 16;
        if (waveOutOpen(&device_, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) return false;
        storage_.assign(samples.begin(), samples.end());
        header_ = {};
        header_.lpData = reinterpret_cast<LPSTR>(storage_.data());
        header_.dwBufferLength = static_cast<DWORD>(samples.size_bytes());
        if (waveOutPrepareHeader(device_, &header_, sizeof(header_)) != MMSYSERR_NOERROR ||
            waveOutWrite(device_, &header_, sizeof(header_)) != MMSYSERR_NOERROR) {
            stop();
            return false;
        }
        return true;
#endif
    }

    void stop() {
#if defined(__APPLE__)
        if (queue_) {
            AudioQueueStop(queue_, true);
            AudioQueueDispose(queue_, true);
            queue_ = nullptr;
        }
#elif defined(_WIN32)
        if (device_) {
            waveOutReset(device_);
            if (header_.dwFlags & WHDR_PREPARED)
                waveOutUnprepareHeader(device_, &header_, sizeof(header_));
            waveOutClose(device_);
            device_ = nullptr;
            storage_.clear();
        }
#endif
    }

private:
#if defined(__APPLE__)
    AudioQueueRef queue_{};
#elif defined(_WIN32)
    HWAVEOUT device_{};
    WAVEHDR header_{};
    std::vector<std::int16_t> storage_;
#endif
};

} // namespace foundation::editor

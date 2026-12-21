// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
}

namespace android {

// One complete access unit in, one interleaved stereo PCM buffer out.
// A single access unit may contain multiple syncframes.
class Ac3Decoder {
public:
    static constexpr size_t kMaxInputBytes = 32768;

    explicit Ac3Decoder(AVCodecID id);
    ~Ac3Decoder();
    Ac3Decoder(const Ac3Decoder&) = delete;
    Ac3Decoder& operator=(const Ac3Decoder&) = delete;

    bool ready() const { return mContext != nullptr; }
    void flush();
    bool decode(const uint8_t* data, size_t size);
    const std::vector<int16_t>& pcm() const { return mPcm; }
    int sampleRate() const { return mSampleRate; }

private:
    bool appendFrame();

    AVCodecContext* mContext = nullptr;
    AVFrame* mFrame = nullptr;
    AVPacket* mPacket = nullptr;
    SwrContext* mConverter = nullptr;
    std::vector<int16_t> mPcm;
    int mSampleRate = 0;
    uint64_t mChannelMask = 0;
};

}  // namespace android

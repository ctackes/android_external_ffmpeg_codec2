// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include <cstring>
#include <cerrno>
#include <vector>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
}

namespace android {

// Handles complete access units from a demuxer, including Media3's 16-unit
// groups. Keep FFmpeg's native channel presentation until the stereo mix.
class PacketAudioPcm {
public:
    PacketAudioPcm() = default;
    PacketAudioPcm(const PacketAudioPcm&) = delete;
    PacketAudioPcm& operator=(const PacketAudioPcm&) = delete;
    ~PacketAudioPcm() { reset(); }

    void reset() {
        swr_free(&mMix);
        av_packet_free(&mPacket);
        av_channel_layout_uninit(&mLayout);
        mRate = 0;
        mFormat = AV_SAMPLE_FMT_NONE;
        mOut = AV_SAMPLE_FMT_NONE;
    }

    // Input timestamp belongs to the whole group. One output block per work.
    int decode(AVCodecContext* ctx, AVFrame* frame, const uint8_t* data,
               size_t size, AVSampleFormat out, std::vector<uint8_t>& pcm,
               int& rate, int& skipped) {
        pcm.clear();
        rate = skipped = 0;
        if (!ctx || !frame || !data || !size || size > 131072 ||
            av_sample_fmt_is_planar(out) || av_get_bytes_per_sample(out) <= 0)
            return AVERROR(EINVAL);
        const bool dts = ctx->codec_id == AV_CODEC_ID_DTS;
        if (!dts && ctx->codec_id != AV_CODEC_ID_TRUEHD) return AVERROR(EINVAL);
        if (dts && size < 16) return AVERROR_INVALIDDATA;
        if (!mPacket && !(mPacket = av_packet_alloc())) return AVERROR(ENOMEM);
        unsigned units = 0;
        while (size) {
            if (size < 4 || ++units > 64) return AVERROR_INVALIDDATA;
            // Never split DTS at the core boundary. The extension substream
            // belongs to the same packet. TrueHD sizes are in 16-bit words.
            const size_t bytes = dts ? size : 2u * (((data[0] & 15u) << 8) | data[1]);
            if (bytes < 4 || bytes > size) return AVERROR_INVALIDDATA;
            // av_new_packet also provides the required zero padding.
            int rc = av_new_packet(mPacket, static_cast<int>(bytes));
            if (rc < 0) return rc;
            std::memcpy(mPacket->data, data, bytes);
            rc = avcodec_send_packet(ctx, mPacket);
            av_packet_unref(mPacket);
            if (rc < 0) return rc;
            const size_t before = pcm.size();
            while ((rc = avcodec_receive_frame(ctx, frame)) == 0) {
                const int status = append(frame, out, pcm, rate, dts);
                av_frame_unref(frame);
                if (status < 0) return status;
            }
            if (rc != AVERROR(EAGAIN)) return rc;
            // After a seek FFmpeg can skip units until the next major sync.
            if (dts && pcm.empty()) return AVERROR_INVALIDDATA;
            if (pcm.empty()) ++skipped;
            else if (before == pcm.size()) return AVERROR_INVALIDDATA;
            data += bytes;
            size -= bytes;
        }
        return 0;
    }

private:
    int append(AVFrame* f, AVSampleFormat out, std::vector<uint8_t>& pcm, int& rate, bool dts) {
        const int hz = f->sample_rate;
        const int channels = f->ch_layout.nb_channels;
        const auto format = static_cast<AVSampleFormat>(f->format);
        const bool rateOk = hz == 48000 || hz == 96000 || hz == 192000 ||
                (dts && (hz == 32000 || hz == 44100 || hz == 88200));
        if (!rateOk ||
            (rate && rate != hz) || channels < 1 || channels > 8 ||
            f->nb_samples <= 0 || f->nb_samples > (dts ? 16384 : 256) || !av_channel_layout_check(&f->ch_layout))
            return AVERROR_INVALIDDATA;
        rate = hz;
        if (!mMix || mRate != hz || mFormat != format || mOut != out ||
            av_channel_layout_compare(&mLayout, &f->ch_layout) != 0) {
            swr_free(&mMix);
            av_channel_layout_uninit(&mLayout);
            if (av_channel_layout_copy(&mLayout, &f->ch_layout) < 0) return AVERROR(ENOMEM);
            AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
            int rc = swr_alloc_set_opts2(&mMix, &stereo, out, hz, &mLayout, format, hz, 0, nullptr);
            if (rc >= 0) rc = swr_init(mMix);
            if (rc < 0) {
                swr_free(&mMix);
                return rc;
            }
            mRate = hz;
            mFormat = format;
            mOut = out;
        }
        const int bytes = av_samples_get_buffer_size(nullptr, 2, f->nb_samples, out, 1);
        if (bytes <= 0 || pcm.size() + static_cast<size_t>(bytes) > 131072)
            return AVERROR_INVALIDDATA;
        const size_t offset = pcm.size();
        pcm.resize(offset + bytes);
        uint8_t* dst[] = {pcm.data() + offset};
        const uint8_t* src[8] = {};
        const int planes = av_sample_fmt_is_planar(format) ? channels : 1;
        for (int i = 0; i < planes; ++i) src[i] = f->extended_data[i];
        const int n = swr_convert(mMix, dst, f->nb_samples, src, f->nb_samples);
        return n == f->nb_samples ? 0 : AVERROR_INVALIDDATA;
    }

    AVPacket* mPacket = nullptr;
    SwrContext* mMix = nullptr;
    AVChannelLayout mLayout{};
    int mRate = 0;
    AVSampleFormat mFormat = AV_SAMPLE_FMT_NONE;
    AVSampleFormat mOut = AV_SAMPLE_FMT_NONE;
};
} // namespace android

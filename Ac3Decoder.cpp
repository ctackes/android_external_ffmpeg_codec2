// SPDX-License-Identifier: Apache-2.0
#include "Ac3Decoder.h"

#include <cstring>

extern "C" {
#include <libavcodec/ac3_parser.h>
}

namespace android {

Ac3Decoder::Ac3Decoder(AVCodecID id) {
    if (id != AV_CODEC_ID_AC3 && id != AV_CODEC_ID_EAC3) return;
    const AVCodec* codec = avcodec_find_decoder(id);
    // This synchronous component cannot associate delayed frames with later work.
    if (!codec || (codec->capabilities & AV_CODEC_CAP_DELAY)) return;
    mFrame = av_frame_alloc();
    mPacket = av_packet_alloc();
    mContext = avcodec_alloc_context3(codec);
    if (!mFrame || !mPacket || !mContext || avcodec_open2(mContext, codec, nullptr) < 0) {
        avcodec_free_context(&mContext);
    }
}

Ac3Decoder::~Ac3Decoder() {
    swr_free(&mConverter);
    av_frame_free(&mFrame);
    av_packet_free(&mPacket);
    avcodec_free_context(&mContext);
}

void Ac3Decoder::flush() {
    if (mContext) avcodec_flush_buffers(mContext);
    if (mFrame) av_frame_unref(mFrame);
    swr_free(&mConverter);
    mPcm.clear();
    mSampleRate = 0;
}

bool Ac3Decoder::decode(const uint8_t* data, size_t size) {
    mPcm.clear();
    if (!ready() || !data || !size || size > kMaxInputBytes) return false;

    // Verify boundaries without separating dependent E-AC-3 substreams from
    // their parent. The decoder consumes each group from the same AVPacket.
    for (size_t offset = 0; offset < size;) {
        uint8_t bsid;
        uint16_t bytes;
        if (av_ac3_parse_header(data + offset, size - offset, &bsid, &bytes) < 0 ||
            bytes < 7 || bytes > size - offset ||
            (bsid > 10 && mContext->codec_id == AV_CODEC_ID_AC3)) {
            return false;
        }
        offset += bytes;
    }
    // FFmpeg requires zero padding past the input. A C2 mapping may end exactly
    // at the last byte of the packet.
    if (av_new_packet(mPacket, size) < 0) return false;
    std::memcpy(mPacket->data, data, size);
    int result = avcodec_send_packet(mContext, mPacket);
    av_packet_unref(mPacket);
    if (result >= 0) {
        while ((result = avcodec_receive_frame(mContext, mFrame)) == 0) {
            if (!appendFrame()) break;
        }
        if (result == AVERROR(EAGAIN) && !mPcm.empty()) return true;
    }
    flush();
    return false;
}

bool Ac3Decoder::appendFrame() {
    // Bound expansion even for many small, low-bitrate frames in one input.
    constexpr size_t kMaxSamplesPerChannel = 32 * 1536;
    const int rate = mFrame->sample_rate;
    const int count = mFrame->nb_samples;
    if (mFrame->decode_error_flags || count <= 0 || rate <= 0 ||
        mPcm.size() / 2 + count > kMaxSamplesPerChannel ||
        (!mPcm.empty() && mSampleRate != rate)) return false;

    // This only changes layout and sample format. No rate conversion or
    // delayed samples are allowed, including on the last packet before EOS.
    AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    // Both FFmpeg float decoders emit planar floats in native channel order.
    // Rebuild the matrix on a layout switch even if the sample rate is unchanged.
    if (mFrame->ch_layout.nb_channels > (mContext->codec_id == AV_CODEC_ID_AC3 ? 6 : 8) ||
        mFrame->format != AV_SAMPLE_FMT_FLTP ||
        mFrame->ch_layout.order != AV_CHANNEL_ORDER_NATIVE) return false;
    if (!mConverter || mSampleRate != rate || mChannelMask != mFrame->ch_layout.u.mask) {
        swr_free(&mConverter);
        if (swr_alloc_set_opts2(&mConverter, &stereo, AV_SAMPLE_FMT_S16, rate,
                &mFrame->ch_layout, AV_SAMPLE_FMT_FLTP,
                rate, 0, nullptr) < 0 || swr_init(mConverter) < 0) return false;
        mSampleRate = rate;
        mChannelMask = mFrame->ch_layout.u.mask;
    }
    const size_t start = mPcm.size();
    mPcm.resize(start + 2 * count);
    uint8_t* out = reinterpret_cast<uint8_t*>(mPcm.data() + start);
    return swr_convert(mConverter, &out, count, mFrame->extended_data, count) == count;
}

}  // namespace android

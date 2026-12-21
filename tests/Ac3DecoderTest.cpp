// SPDX-License-Identifier: Apache-2.0
#include "Ac3Decoder.h"

#include <algorithm>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>

extern "C" {
#include <libavcodec/ac3_parser.h>
}

using android::Ac3Decoder;
using Bytes = std::vector<uint8_t>;

static Bytes readClip(const char* path, unsigned frames) {
    std::ifstream file(path, std::ios::binary);
    assert(file);
    Bytes clip(std::istreambuf_iterator<char>(file), {});
    // Some encoders append a padding frame on flush.
    size_t end = 0;
    for (unsigned i = 0; i < frames; ++i) {
        uint16_t length;
        uint8_t bsid;
        assert(end < clip.size());
        assert(av_ac3_parse_header(clip.data() + end, clip.size() - end, &bsid, &length) == 0);
        assert(length && length <= clip.size() - end);
        end += length;
    }
    clip.resize(end);
    return clip;
}

static void check(AVCodecID id, const Bytes& surround, const Bytes& stereo) {
    Ac3Decoder single(id), grouped(id);
    assert(single.ready() && grouped.ready());
    std::vector<int16_t> expected;
    for (size_t offset = 0; offset < surround.size();) {
        uint16_t length;
        uint8_t bsid;
        const auto* data = surround.data() + offset;
        assert(av_ac3_parse_header(data, surround.size() - offset, &bsid, &length) == 0);
        assert(length && length <= surround.size() - offset);
        assert(single.decode(data, length));
        assert(single.sampleRate() == 48000);
        expected.insert(expected.end(), single.pcm().begin(), single.pcm().end());
        offset += length;
    }
    assert(expected.size() == 4 * 1536 * 2);
    assert(std::any_of(expected.begin(), expected.end(), [](int16_t x) { return x > 100; }));
    assert(grouped.decode(surround.data(), surround.size()));
    assert(grouped.pcm() == expected);

    // A layout change at the same sample rate needs a fresh mixing matrix.
    assert(grouped.decode(stereo.data(), stereo.size()));
    assert(grouped.pcm().size() == 1536 * 2);
    grouped.flush();
    assert(grouped.pcm().empty());
    assert(!grouped.decode(nullptr, 0));
    assert(!grouped.decode(surround.data(), surround.size() - 1));
    Bytes oversized(Ac3Decoder::kMaxInputBytes + 1);
    assert(!grouped.decode(oversized.data(), oversized.size()));
    assert(!grouped.decode(oversized.data(), 128));
    assert(grouped.decode(surround.data(), surround.size()));
    assert(grouped.pcm().size() == expected.size());
    std::cout << avcodec_get_name(id) << " passed, " << expected.size() / 2
              << " stereo sample frames per grouped input\n";
}

int main(int argc, char** argv) {
    assert(argc == 5);
    assert(!Ac3Decoder(AV_CODEC_ID_AAC).ready());
    check(AV_CODEC_ID_AC3, readClip(argv[1], 4), readClip(argv[2], 1));
    check(AV_CODEC_ID_EAC3, readClip(argv[3], 4), readClip(argv[4], 1));
}

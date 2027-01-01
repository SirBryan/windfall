// SPDX-License-Identifier: MIT
#pragma once
// What the video decoder of a VCN 2.0, 4.0 or 5.0 block (RDNA1, RDNA3, RDNA4) is told, for H.264 and HEVC pictures (4:2:0; HEVC also with 10 bits).
// Portable, without any access to a card. video/stream.hpp makes a Picture out of a coded one.
// The structures and commands follow Mesa's ac_vcn_dec.c, ac_vcn_dec.h and si_video_dec.c (MIT, Copyright Advanced Micro
// Devices, Inc.): one surface for each reference ("dynamic DPB, tier 2"), and the shown picture as a linear copy.
// VCN 2.0 has one buffer for all references, which its firmware divides by itself ("tier 0").
#include <cstring>

#include "vcn_encode.hpp"

namespace windfall::vcn {

constexpr uint32_t kMaxSlots = 17; // 16 references and the picture itself

struct CodedFormat {
    uint32_t hevc = 0;
    uint32_t width = 0, height = 0; // as coded, before cropping
    uint32_t bits = 8;              // 10: the pictures come as P010
    uint32_t slots = 2;             // surfaces for references and the picture itself
    bool operator==(const CodedFormat &) const = default;
};
constexpr bool usable(const CodedFormat &f) {
    const uint32_t unit = f.hevc ? 8 : 16, most = f.hevc ? 8192 : 4096;
    return f.hevc <= 1 && f.width >= 64 && f.height >= 64 && f.width <= most && f.height <= (f.hevc ? 4352 : 4096) &&
           !(f.width % unit) && !(f.height % unit) && (f.bits == 8 || (f.hevc && f.bits == 10)) && f.slots >= 1 && f.slots <= kMaxSlots;
}

// Sizes of the buffers a decoding session needs in VRAM.
struct CodedLayout {
    uint32_t sample;                        // bytes
    uint32_t refPitch, refHeight, refLuma;  // a reference, in tiles of 256 bytes: samples, lines, bytes
    uint32_t reference;                     // bytes of each
    uint64_t references;                    // of all
    uint32_t pitch, output;                 // the shown picture (NV12 or P010): bytes per line, bytes
    uint32_t context;                       // the decoder's own
    uint32_t bitstream;
    explicit CodedLayout(const CodedFormat &f, uint32_t generation = 4) { // of VCN; only the references depend on it
        const uint32_t unit = f.bits > 8 || generation >= 5 ? 64 : 32, width = align(f.width, 16), height = align(f.height, 16);
        sample = f.bits > 8 ? 2 : 1;
        refPitch = align(f.width, unit), refHeight = align(f.height, unit), refLuma = refPitch * refHeight * sample;
        reference = align(refLuma / 2 * 3, 4096), references = uint64_t(reference) * f.slots;
        pitch = align(f.width * sample, 256);
        output = align(pitch * height / 2 * 3, 4096);
        if (generation == 2) { // as many references as level 5.1 may have
            const uint32_t pixels = f.width * f.height, blocks = width / 16 * (height / 16);
            const uint32_t pictures = std::max(f.slots, !f.hevc ? std::min(17u, 184320 / blocks + 1) : pixels >= 4096 * 2000 ? 8u : 17u);
            refHeight = align(f.height, 64), refLuma = refPitch * refHeight * sample;
            reference = align(refPitch * refHeight / 4 * (f.bits > 8 ? 9 : 6), 1024);
            references = (uint64_t(reference) * pictures + 4095) & ~4095ull;
        }
        if (!f.hevc) context = kMaxSlots * align(width / 16 * align(height / 16, 2) * 192, 256);
        else if (f.bits == 8) context = (width + 255) / 16 * ((height + 255) / 16) * 16 * kMaxSlots + (52u << 10);
        else
            context = kMaxSlots * align((width + 63) / 64 * 256, 256) * ((height + 63) / 64) + 256 * 96 +
                      2 * (align(height * 8, 2048) / 2048 * 4096 + 1024);
        context = align(context, 4096);
        bitstream = align(width * height * 3 / 2 * sample + 4096, 4096);
    }
};

// rvcn_dec_message_avc_t
struct AvcMessage {
    uint32_t profile, level, spsFlags, ppsFlags;
    uint8_t chromaFormat, lumaBits, chromaBits, frameNumBits; // minus 8, minus 8, log2 minus 4
    uint8_t pocType, pocBits, refFrames, reserved0;
    int8_t qp, qs, cbOffset, crOffset; // qp and qs: minus 26
    uint8_t sliceGroups, sliceGroupType, active0, active1; // minus 1, but for the type
    uint16_t sliceGroupRate, reserved1;
    uint8_t unusedLists[6 * 16 + 2 * 64]; // they are in ScalingLists
    uint32_t frameNum, frameNums[16];
    int32_t poc[2], pocs[16][2];
    uint32_t slot, references;
    uint8_t slots[16]; // 0x80: a long-term reference; 0xff: none
    uint32_t reserved2[122];
    uint32_t views[35];
    uint16_t missing;  // a bit for each reference: a gap in frame_num
    uint32_t fields;   // two bits for each reference
};
// rvcn_dec_message_hevc_t
struct HevcMessage {
    uint32_t spsFlags, ppsFlags;
    uint8_t chromaFormat, lumaBits, chromaBits, pocBits;
    uint8_t dpbPictures, minBlock, blockRange, minTransform;
    uint8_t transformRange, interDepth, intraDepth, pcmLumaBits;
    uint8_t pcmChromaBits, minPcm, pcmRange, extraSliceBits;
    uint8_t shortSets, longPictures, active0, active1;
    int8_t cbOffset, crOffset, beta, tc;
    uint8_t qpDeltaDepth, tileColumns, tileRows, mergeLevel;
    uint16_t columns[19], rows[21];
    int8_t qp;
    uint8_t deltaPocs, slot, reserved0;
    int32_t poc;
    uint8_t slots[16]; // 0x7f: none
    int32_t pocs[16];
    uint8_t before[8], after[8], longTerm[8]; // indices into slots; 0xff: none
    uint8_t dc16[6], dc32[2];
    uint8_t highestLayer, notReference, p010, high, lumaTo8, chromaTo8, reserved1[2];
    uint8_t direct[2][15];
    uint32_t setBits;
    uint8_t reserved2[15];
};
static_assert(offsetof(AvcMessage, frameNum) == 260 && offsetof(AvcMessage, reserved2) == 488 && sizeof(AvcMessage) == 1124);
static_assert(offsetof(HevcMessage, poc) == 120 && offsetof(HevcMessage, setBits) == 276 && sizeof(HevcMessage) == 296);

struct ScalingLists { // H.264: 4x4 and two of 8x8, by rows; HEVC: all, in the order of the stream
    uint8_t small[6][16], medium[6][64], large[6][64], huge[2][64];
};

// One coded picture. The slots in it are surfaces that a reference holds; the picture itself goes to `slot`.
struct Picture {
    uint32_t bytes = 0; // of its slices in the bitstream buffer, each with a start code, zeros up to a multiple of 128
    uint32_t slot = 0, references = 0; // `references`: how many entries of the message's list count
    union {
        AvcMessage avc;
        HevcMessage hevc;
    };
    ScalingLists lists{};
    // Only for NVDEC (nvidia/nvdec.hpp)
    enum Flag : uint32_t { REFERENCE = 1, IDR = 2, KEY = 4, DEBLOCKING_CONTROL = 8 }; // KEY: any that decoding can start at
    uint32_t flags = 0;
    uint32_t headerBits = 0; // HEVC: of the slice header, from behind the slice's type to the end of the reference picture sets
    Picture() { memset(static_cast<void *>(&avc), 0, sizeof avc); } // the larger one
};
constexpr uint32_t kCodedMessageBytes = 8192, kListsAt = 4096, kFeedbackAt = 6144; // the last one: VCN 2

// One decoding session. What it returns goes to VideoBlock::run; `message` goes to the message buffer before.
class Decoder {
public:
    struct Buffers { uint64_t session, context, message, bitstream, output, references; }; // the card's addresses

    Decoder(const CodedFormat &f, uint32_t handle, uint32_t generation = 4)
        : f_(f), l_(f, generation), handle_(handle), two_(generation == 2), tiles_(generation >= 5 ? 1 : 2) {}
    virtual ~Decoder() = default;
    const CodedLayout &layout() const { return l_; }

    virtual std::vector<uint32_t> begin(const Buffers &b, std::vector<uint32_t> &message) const {
        const uint32_t header = 40, bytes = 16;
        message = {header, header + bytes, 1, 0, handle_, 0, /* index: */ 1, header, bytes, 0, codec(), 0, f_.width, f_.height};
        if (two_) return Packets().set(5, b.session).set(0, b.message).ib();
        Commands c;
        c.set(SESSION, b.session), c.set(MESSAGE, b.message);
        return c.ib();
    }

    // Empty: the picture doesn't fit the session.
    virtual std::vector<uint32_t> frame(const Buffers &b, const Picture &p, std::vector<uint32_t> &message) const {
        const uint8_t *slots = f_.hevc ? p.hevc.slots : p.avc.slots;
        const uint32_t none = f_.hevc ? 0x7f : 0xff, mask = f_.hevc ? 0xff : 0x7f;
        if (p.slot >= f_.slots || p.references > 16 || !p.bytes || p.bytes > l_.bitstream || p.bytes % 128) return {};
        if (p.slot != (f_.hevc ? p.hevc.slot : p.avc.slot)) return {};
        for (uint32_t i = 0; i < 16; ++i)
            if (slots[i] != none && (slots[i] & mask) >= f_.slots) return {};

        // Three parts after the header and its two further indices: the decode message, the surfaces, the codec's message
        constexpr uint32_t header = 40, decodeAt = header + 32, decodeBytes = 47 * 4, surfacesAt = decodeAt + decodeBytes,
                           surfacesBytes = 42 * 4, codecAt = surfacesAt + surfacesBytes;
        const uint32_t codecBytes = f_.hevc ? sizeof(HevcMessage) : sizeof(AvcMessage);
        message.assign(kCodedMessageBytes / 4, 0);
        uint32_t *m = message.data();
        const uint32_t head[] = {header, codecAt + codecBytes, 3, 1, handle_, 0, /* the indices: */ 2, decodeAt, decodeBytes, 0,
                                 f_.hevc ? 0xdu : 6u, codecAt, codecBytes, 0, 0x10, surfacesAt, surfacesBytes, 0};
        memcpy(m, head, sizeof head);

        uint32_t *d = m + decodeAt / 4; // rvcn_dec_message_decode_t
        d[0] = codec(), d[1] = 1;       // each reference has its own surface
        d[2] = f_.width, d[3] = f_.height, d[4] = p.bytes;
        d[6] = l_.output, d[9] = l_.context, d[10] = kSessionBytes;
        d[17] = 1 | 4 | 8 | 0x200 | 0x800; // the buffers below, without the session
        d[18] = l_.refPitch, d[19] = l_.refHeight, d[21] = tiles_, d[22] = 3;
        d[25] = l_.pitch / l_.sample, d[26] = l_.pitch / l_.sample / 2, d[29] = 3; // d[28]: linear
        d[36] = l_.pitch * align(f_.height, 16);
        d[40] = 1, d[41] = l_.refPitch / 2; // combined writes, as Mesa sets it since VCN 3.0

        uint32_t *s = m + surfacesAt / 4; // rvcn_dec_message_dynamic_dpb_t2_t
        const auto at = [&](uint32_t slot) { return b.references + uint64_t(slot) * l_.reference; };
        s[1] = l_.refPitch, s[2] = l_.refHeight, s[3] = l_.refLuma;
        s[4] = l_.refPitch / 2, s[5] = l_.refHeight / 2, s[6] = l_.refLuma / 2;
        s[7] = p.references;
        s[8] = uint32_t(at(p.slot)), s[9] = uint32_t(at(p.slot) >> 32);
        for (uint32_t i = 0; i < 16; ++i) { // an unused one points somewhere harmless
            const uint64_t a = at(slots[i] == none ? p.slot : slots[i] & mask);
            s[10 + i] = uint32_t(a), s[26 + i] = uint32_t(a >> 32);
        }

        memcpy(m + codecAt / 4, f_.hevc ? static_cast<const void *>(&p.hevc) : &p.avc, codecBytes);
        auto *lists = reinterpret_cast<uint8_t *>(m) + kListsAt;
        if (f_.hevc) memcpy(lists, &p.lists, sizeof p.lists);
        else memcpy(lists, p.lists.small, 6 * 16), memcpy(lists + 6 * 16, p.lists.medium, 2 * 64);

        if (two_) {
            m[2] = 2; // without the surfaces
            d[1] = 0, d[5] = uint32_t(l_.references), d[17] = 0, d[21] = d[22] = d[29] = 0; // tiled as the firmware likes; RDECODE_ARRAY_MODE_ADDRLIB_SEL_GFX10
            d[40] = 0, d[41] = align(f_.width / 2, f_.bits > 8 ? 64 : 32);
            if (!f_.hevc) m[codecAt / 4 + offsetof(AvcMessage, spsFlags) / 4] |= 1u << 7; // RDECODE_SPS_INFO_H264_EXTENSION_SUPPORT_FLAG
            m[kFeedbackAt / 4] = m[kFeedbackAt / 4 + 1] = 44; // rvcn_dec_feedback_header_t
            return Packets().set(5, b.session).set(0, b.message).set(1, b.references).set(0x206, b.context).set(0x204, b.message + kListsAt)
                .set(3, b.message + kFeedbackAt).set(0x100, b.bitstream).set(2, b.output).ib(true);
        }
        Commands c;
        c.set(SESSION, b.session), c.set(MESSAGE, b.message), c.set(CONTEXT, b.context), c.set(LISTS, b.message + kListsAt);
        c.set(BITSTREAM, b.bitstream), c.set(TARGET, b.output);
        return c.ib();
    }
    // Empty: the block needs no word of it.
    virtual std::vector<uint32_t> end(const Buffers &, std::vector<uint32_t> &) const { return {}; }

protected:
    enum Buffer { MESSAGE, TARGET, SESSION, BITSTREAM, CONTEXT, LISTS };
    struct Commands { // the engine, then one rvcn_decode_buffer_t
        std::vector<uint32_t> p = std::vector<uint32_t>(4 + 2 + 33);
        Commands() { p[0] = 16, p[1] = 0x30000001, p[2] = 3, p[3] = uint32_t(p.size() * 4), p[4] = 35 * 4, p[5] = 1; }
        void set(Buffer what, uint64_t at) {
            constexpr struct { uint32_t flag, place; } k[] = {{1, 1}, {8, 5}, {0x100000, 7}, {4, 9}, {0x800, 11}, {0x200, 21}};
            p[6] |= k[what].flag, p[6 + k[what].place] = uint32_t(at >> 32), p[7 + k[what].place] = uint32_t(at);
        }
        std::vector<uint32_t> ib() { return std::move(p); }
    };
    // VCN 2: type 0 packets, each a register of the block by its own address and a value; RDECODE_CMD_*
    struct Packets {
        static constexpr uint32_t kCommand = 0x503, kData0 = 0x504, kData1 = 0x505, kControl = 0x506, kNothing = 0x53f;
        std::vector<uint32_t> p;
        Packets &set(uint32_t what, uint64_t at) {
            p.insert(p.end(), {kData0, uint32_t(at), kData1, uint32_t(at >> 32), kCommand, what << 1});
            return *this;
        }
        std::vector<uint32_t> ib(bool starts = false) {
            if (starts) p.insert(p.end(), {kControl, 1});
            while (p.size() % 16) p.insert(p.end(), {kNothing, 0});
            return std::move(p);
        }
    };
    uint32_t codec() const { return f_.hevc ? 0x10 : 7; } // RDECODE_CODEC_H265, RDECODE_CODEC_H264_PERF

    CodedFormat f_;
    CodedLayout l_;
    uint32_t handle_;
    bool two_;
    uint32_t tiles_; // how references are tiled: ADDR_SW_256B_D of GFX11, or RDECODE_VCN5_256B_D
};

} // namespace windfall::vcn

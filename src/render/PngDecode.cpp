#include "render/PngDecode.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

namespace pv {

namespace {

using Bytes = std::vector<uint8_t>;

// Larger pictures than this are refused, so a damaged header can't ask for all the memory.
constexpr uint64_t kMaxPixels = 64ull * 1024 * 1024;

// ---- inflate (RFC 1951)

class Inflater {
public:
    Inflater(const Bytes& in, size_t start, size_t limit) : in_(in), pos_(start), limit_(limit) {}

    // Unpacks every block into `out`. Returns false if the data is damaged or longer than the limit.
    bool run(Bytes& out) {
        bool last = false;
        while (!last) {
            last = bits(1) != 0;
            const uint32_t kind = bits(2);
            bool ok = false;
            if (kind == 0) ok = stored(out);
            if (kind == 1) ok = fixed(out);
            if (kind == 2) ok = dynamic(out);
            if (!ok || bad_) return false;
        }
        return true;
    }

private:
    // A Huffman code, kept as the number of codes of each length and the symbols in code order.
    struct Code {
        std::array<uint16_t, 16> count{};
        std::vector<uint16_t> symbols;
    };

    uint32_t bits(int n) {
        while (held_ < n) {
            if (pos_ >= in_.size()) {
                bad_ = true;
                return 0;
            }
            buffer_ |= static_cast<uint32_t>(in_[pos_++]) << held_;
            held_ += 8;
        }
        const uint32_t v = buffer_ & ((1u << n) - 1);
        buffer_ >>= n;
        held_ -= n;
        return v;
    }

    static Code makeCode(const uint8_t* lengths, size_t n) {
        Code code;
        for (size_t i = 0; i < n; ++i) ++code.count[lengths[i]];
        code.count[0] = 0;
        std::array<uint16_t, 16> next{};
        for (size_t len = 1; len < 15; ++len) next[len + 1] = static_cast<uint16_t>(next[len] + code.count[len]);
        code.symbols.resize(n);
        for (size_t i = 0; i < n; ++i) {
            if (lengths[i]) code.symbols[next[lengths[i]]++] = static_cast<uint16_t>(i);
        }
        return code;
    }

    int symbol(const Code& code) {
        int value = 0, first = 0, index = 0;
        for (size_t len = 1; len < 16; ++len) {
            value |= static_cast<int>(bits(1));
            if (bad_) return -1;
            const int count = code.count[len];
            if (value - count < first) return code.symbols[static_cast<size_t>(index + value - first)];
            index += count;
            first = (first + count) << 1;
            value <<= 1;
        }
        bad_ = true;
        return -1;
    }

    bool stored(Bytes& out) {
        buffer_ = 0;
        held_ = 0;
        if (pos_ + 4 > in_.size()) return false;
        const size_t len = in_[pos_] | (in_[pos_ + 1] << 8);
        const size_t check = in_[pos_ + 2] | (in_[pos_ + 3] << 8);
        pos_ += 4;
        if (len != (~check & 0xFFFF) || pos_ + len > in_.size() || out.size() + len > limit_) return false;
        out.insert(out.end(), in_.begin() + static_cast<std::ptrdiff_t>(pos_),
                   in_.begin() + static_cast<std::ptrdiff_t>(pos_ + len));
        pos_ += len;
        return true;
    }

    bool fixed(Bytes& out) {
        std::array<uint8_t, 288> lengths;
        for (size_t i = 0; i < 288; ++i) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        std::array<uint8_t, 30> distances;
        distances.fill(5);
        return codes(out, makeCode(lengths.data(), 288), makeCode(distances.data(), 30));
    }

    bool dynamic(Bytes& out) {
        static const uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const size_t literals = bits(5) + 257;
        const size_t distances = bits(5) + 1;
        const size_t used = bits(4) + 4;
        if (bad_ || literals > 286 || distances > 30) return false;
        std::array<uint8_t, 320> lengths{};
        for (size_t i = 0; i < used; ++i) lengths[kOrder[i]] = static_cast<uint8_t>(bits(3));
        const Code lengthCode = makeCode(lengths.data(), 19);
        lengths.fill(0);
        size_t i = 0;
        while (i < literals + distances) {
            const int s = symbol(lengthCode);
            if (s < 0) return false;
            if (s < 16) {
                lengths[i++] = static_cast<uint8_t>(s);
                continue;
            }
            if (s == 16 && i == 0) return false;
            const uint8_t value = s == 16 ? lengths[i - 1] : 0;
            size_t repeat = s == 16 ? 3 + bits(2) : s == 17 ? 3 + bits(3) : 11 + bits(7);
            if (bad_ || i + repeat > literals + distances) return false;
            while (repeat-- > 0) lengths[i++] = value;
        }
        return codes(out, makeCode(lengths.data(), literals), makeCode(lengths.data() + literals, distances));
    }

    bool codes(Bytes& out, const Code& literal, const Code& distance) {
        static const uint16_t kLength[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                             31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const uint8_t kLengthBits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const uint16_t kDistance[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,
                                               33,  49,  65,  97,  129, 193,  257,  385,  513,  769,
                                               1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static const uint8_t kDistanceBits[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                                  6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        while (true) {
            const int s = symbol(literal);
            if (s < 0) return false;
            if (s == 256) return true;
            if (s < 256) {
                if (out.size() >= limit_) return false;
                out.push_back(static_cast<uint8_t>(s));
                continue;
            }
            if (s > 285) return false;
            const size_t len = kLength[s - 257] + bits(kLengthBits[s - 257]);
            const int d = symbol(distance);
            if (d < 0 || d > 29) return false;
            const size_t back = kDistance[d] + bits(kDistanceBits[d]);
            if (bad_ || back > out.size() || out.size() + len > limit_) return false;
            for (size_t i = 0; i < len; ++i) out.push_back(out[out.size() - back]);
        }
    }

    const Bytes& in_;
    size_t pos_;
    size_t limit_;
    uint32_t buffer_ = 0;
    int held_ = 0;
    bool bad_ = false;
};

// ---- PNG

uint32_t readU32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | p[3];
}

uint8_t paeth(int a, int b, int c) {
    const int p = a + b - c;
    const int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return static_cast<uint8_t>(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

}  // namespace

bool decodePng(const std::string& path, Sprite& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    const Bytes file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    static const uint8_t kMagic[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (file.size() < 8 || std::memcmp(file.data(), kMagic, 8) != 0) return false;

    uint32_t width = 0, height = 0;
    int depth = 0, type = -1;
    Bytes packed, palette, alpha;
    for (size_t at = 8; at + 12 <= file.size();) {
        const size_t len = readU32(&file[at]);
        const uint8_t* body = file.data() + at + 8;
        if (len > file.size() - at - 12) return false;
        const std::string name(reinterpret_cast<const char*>(&file[at + 4]), 4);
        if (name == "IHDR") {
            if (len != 13 || body[12] != 0) return false;  // body[12]: interlaced
            width = readU32(body);
            height = readU32(body + 4);
            depth = body[8];
            type = body[9];
        } else if (name == "PLTE") {
            palette.assign(body, body + len);
        } else if (name == "tRNS") {
            alpha.assign(body, body + len);
        } else if (name == "IDAT") {
            packed.insert(packed.end(), body, body + len);
        } else if (name == "IEND") {
            break;
        }
        at += len + 12;
    }

    const int channels = type == 0 || type == 3 ? 1 : type == 2 ? 3 : type == 4 ? 2 : type == 6 ? 4 : 0;
    const bool small = depth == 1 || depth == 2 || depth == 4;
    if (channels == 0 || width == 0 || height == 0 || !(depth == 8 || (small && channels == 1))) return false;
    if (static_cast<uint64_t>(width) * height > kMaxPixels || packed.size() < 2) return false;

    const size_t stride = (static_cast<size_t>(width) * static_cast<size_t>(channels * depth) + 7) / 8;
    const size_t size = (stride + 1) * height;
    Bytes raw;
    if (!Inflater(packed, 2, size).run(raw) || raw.size() != size) return false;  // 2: the zlib header

    // Undo the filters: each byte was stored as a difference from its neighbours.
    const size_t step = channels * depth >= 8 ? static_cast<size_t>(channels) : 1;
    for (size_t y = 0; y < height; ++y) {
        uint8_t* row = &raw[y * (stride + 1) + 1];
        const uint8_t* above = y > 0 ? row - stride - 1 : nullptr;
        const uint8_t filter = row[-1];
        if (filter > 4) return false;
        for (size_t i = 0; i < stride; ++i) {
            const int a = i >= step ? row[i - step] : 0;
            const int b = above ? above[i] : 0;
            const int c = above && i >= step ? above[i - step] : 0;
            const int add = filter == 1 ? a : filter == 2 ? b : filter == 3 ? (a + b) / 2 : filter == 4 ? paeth(a, b, c) : 0;
            row[i] = static_cast<uint8_t>(row[i] + add);
        }
    }

    out.w = static_cast<int>(width);
    out.h = static_cast<int>(height);
    out.pixels.resize(static_cast<size_t>(width) * height);
    for (size_t y = 0; y < height; ++y) {
        const uint8_t* row = &raw[y * (stride + 1) + 1];
        for (size_t x = 0; x < width; ++x) {
            Color& to = out.pixels[y * width + x];
            if (channels == 1) {
                const size_t bit = x * static_cast<size_t>(depth);
                const int value = (row[bit / 8] >> (8 - depth - static_cast<int>(bit % 8))) & ((1 << depth) - 1);
                if (type == 3) {
                    const size_t entry = static_cast<size_t>(value);
                    if (entry * 3 + 2 >= palette.size()) return false;
                    to = rgba(palette[entry * 3], palette[entry * 3 + 1], palette[entry * 3 + 2],
                              entry < alpha.size() ? alpha[entry] : 255);
                } else {
                    const uint8_t grey = static_cast<uint8_t>(value * 255 / ((1 << depth) - 1));
                    const bool clear = alpha.size() >= 2 && value == ((alpha[0] << 8) | alpha[1]);
                    to = rgba(grey, grey, grey, clear ? 0 : 255);
                }
                continue;
            }
            const uint8_t* p = row + x * static_cast<size_t>(channels);
            if (type == 4) {
                to = rgba(p[0], p[0], p[0], p[1]);
            } else if (type == 6) {
                to = rgba(p[0], p[1], p[2], p[3]);
            } else {
                const bool clear = alpha.size() >= 6 && p[0] == alpha[1] && p[1] == alpha[3] && p[2] == alpha[5];
                to = rgba(p[0], p[1], p[2], clear ? 0 : 255);
            }
        }
    }
    return true;
}

}  // namespace pv

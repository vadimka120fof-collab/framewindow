// Minimal standalone GDR2 (.gdr2) reader. No Geode dependencies.
// Layout per maxnut/GDReplayFormat README:
//   "GDR", version(varint), inputTag(cstr)
//   author, description, duration, gameVersion, framerate, seed, coins,
//   ldm(u8), platformer(u8), botName, botVersion, levelId, levelName,
//   extSize + ext bytes
//   deathCount + delta-encoded death frames
//   inputCount, p1InputCount, then packed inputs (P1 first, then P2)
// A few fields are described ambiguously (duration / framerate may be varint
// or raw float), so parse() tries a few variants and accepts the one that
// consumes the file exactly.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

namespace gdr2 {

struct Input {
    uint64_t frame = 0;
    uint8_t button = 1; // 1 jump, 2 left, 3 right
    bool p2 = false;
    bool down = false;
};

struct Macro {
    std::string author, description, botName, levelName, inputTag;
    uint64_t version = 0, duration = 0, gameVersion = 0, seed = 0, coins = 0;
    uint64_t botVersion = 0, levelId = 0;
    double framerate = 240.0;
    bool ldm = false, platformer = false;
    std::vector<uint64_t> deaths;
    std::vector<Input> inputs; // sorted by frame

    uint64_t lastInputFrame() const { return inputs.empty() ? 0 : inputs.back().frame; }
    uint64_t totalFrames() const { return std::max<uint64_t>(duration, lastInputFrame()); }
};

namespace detail {

struct Reader {
    const uint8_t* d;
    size_t n, pos = 0;
    bool ok = true;
    Reader(const uint8_t* data, size_t size) : d(data), n(size) {}

    uint8_t u8() {
        if (pos >= n) { ok = false; return 0; }
        return d[pos++];
    }
    uint64_t varint() {
        uint64_t v = 0;
        for (int shift = 0; shift < 70; shift += 7) {
            uint8_t b = u8();
            if (!ok) return 0;
            if (shift < 64) v |= uint64_t(b & 0x7F) << shift;
            if (!(b & 0x80)) return v;
        }
        ok = false;
        return 0;
    }
    std::string cstr() {
        std::string s;
        while (true) {
            uint8_t b = u8();
            if (!ok) return {};
            if (b == 0) break;
            s.push_back(char(b));
            if (s.size() > (1u << 20)) { ok = false; return {}; }
        }
        return s;
    }
    void skip(uint64_t count) {
        if (count > n - pos) { ok = false; return; }
        pos += size_t(count);
    }
    double f32() {
        if (n - pos < 4) { ok = false; return 0; }
        float f; std::memcpy(&f, d + pos, 4); pos += 4; return f;
    }
    double f64() {
        if (n - pos < 8) { ok = false; return 0; }
        double f; std::memcpy(&f, d + pos, 8); pos += 8; return f;
    }
};

// durMode: 0 varint, 1 float32.  fpsMode: 0 varint, 1 float32, 2 float64.
// extMode: 0 inputs carry an extension block iff inputTag is non-empty,
//          1 the opposite.
inline bool parseWith(const uint8_t* data, size_t size, int durMode, int fpsMode, int extMode, Macro& m) {
    Reader r(data, size);
    if (size < 4 || data[0] != 'G' || data[1] != 'D' || data[2] != 'R') return false;
    r.pos = 3;
    m = Macro{};
    m.version = r.varint();
    m.inputTag = r.cstr();
    m.author = r.cstr();
    m.description = r.cstr();
    m.duration = durMode == 0 ? r.varint() : uint64_t(std::max(0.0, r.f32()));
    m.gameVersion = r.varint();
    m.framerate = fpsMode == 0 ? double(r.varint()) : fpsMode == 1 ? r.f32() : r.f64();
    m.seed = r.varint();
    m.coins = r.varint();
    m.ldm = r.u8() != 0;
    m.platformer = r.u8() != 0;
    m.botName = r.cstr();
    m.botVersion = r.varint();
    m.levelId = r.varint();
    m.levelName = r.cstr();
    r.skip(r.varint());
    if (!r.ok) return false;

    uint64_t deathCount = r.varint();
    if (!r.ok || deathCount > size) return false;
    uint64_t prev = 0;
    for (uint64_t i = 0; i < deathCount; ++i) {
        prev += r.varint();
        m.deaths.push_back(prev);
    }

    uint64_t count = r.varint();
    uint64_t p1Count = r.varint();
    if (!r.ok || count > size || p1Count > count) return false;

    bool hasExt = (extMode == 0) ? !m.inputTag.empty() : m.inputTag.empty();
    uint64_t frame = 0;
    m.inputs.reserve(size_t(count));
    for (uint64_t i = 0; i < count; ++i) {
        if (i == p1Count) frame = 0;
        uint8_t b = r.u8();
        Input in;
        in.p2 = i >= p1Count;
        in.down = (b & 2) != 0;
        uint64_t delta;
        if (m.platformer) {
            in.button = (b >> 2) & 3;
            delta = b >> 4;
            if (b & 1) delta |= r.varint() << 4;
        } else {
            in.button = 1;
            delta = b >> 2;
            if (b & 1) delta |= r.varint() << 6;
        }
        frame += delta;
        in.frame = frame;
        if (hasExt) r.skip(r.varint());
        if (!r.ok || frame > 1000000000ull) return false;
        m.inputs.push_back(in);
    }
    if (!r.ok || r.pos != size) return false;
    if (!(m.framerate >= 1.0 && m.framerate <= 100000.0)) return false;

    std::stable_sort(m.inputs.begin(), m.inputs.end(),
        [](const Input& a, const Input& b) { return a.frame < b.frame; });
    return true;
}

} // namespace detail

// Returns true on success. On failure `err` says why.
inline bool parse(const uint8_t* data, size_t size, Macro& out, std::string& err) {
    if (size < 4 || data[0] != 'G' || data[1] != 'D' || data[2] != 'R') {
        err = "not a GDR2 file (missing GDR header)";
        return false;
    }
    for (int ext = 0; ext < 2; ++ext)
        for (int dur = 0; dur < 2; ++dur)
            for (int fps = 0; fps < 3; ++fps)
                if (detail::parseWith(data, size, dur, fps, ext, out)) return true;
    err = "could not parse macro (unsupported GDR2 variant or corrupted file)";
    return false;
}

inline bool parse(const std::vector<uint8_t>& v, Macro& out, std::string& err) {
    return parse(v.data(), v.size(), out, err);
}

} // namespace gdr2

#pragma once
// Native Vita (and iOS) save conversion, shared by the four ports. No game/renderer types
// or subprocesses: prepare validates everything before install touches the
// profile.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/locking.h>
#include <sys/stat.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif
// Some Android zlib headers define the old near/far compatibility macros.
// Keep those implementation details out of the engine's camera/geometry code.
#pragma push_macro("near")
#pragma push_macro("far")
#include <zlib.h>
#pragma pop_macro("far")
#pragma pop_macro("near")

namespace vitaimport {
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
using Bag = std::map<int, int>;
struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
};
struct Plan {
    std::map<std::string, std::string> files;
    std::vector<std::string> warnings;
    int slots = 0;
    std::string summary() const {
        std::string s = "Found " + std::to_string(slots) + " save slot" + (slots == 1 ? "." : "s.");
        if (!warnings.empty())
            s += " An invalid suspend save was skipped.";
        return s;
    }
};
inline Bytes read(const fs::path &p) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec)) // (a pipe or device named like a save would block the open)
        throw Error("Cannot read " + p.filename().u8string());
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f)
        throw Error("Cannot read " + p.filename().u8string());
    const auto n = f.tellg();
    if (n < 0 || n > 16 * 1024 * 1024)
        throw Error("Invalid save file size.");
    Bytes b(static_cast<size_t>(n));
    f.seekg(0);
    if (!b.empty() && !f.read(reinterpret_cast<char *>(b.data()), n))
        throw Error("Cannot read the save completely.");
    return b;
}
inline uint32_t u32(const Bytes &b, size_t o) {
    if (o > b.size() || b.size() - o < 4)
        throw Error("Truncated save.");
    return uint32_t(b[o]) | uint32_t(b[o + 1]) << 8 | uint32_t(b[o + 2]) << 16 | uint32_t(b[o + 3]) << 24;
}
inline int32_t i32(const Bytes &b, size_t o) { return int32_t(u32(b, o)); }
inline uint16_t u16(const Bytes &b, size_t o) {
    if (o > b.size() || b.size() - o < 2)
        throw Error("Truncated save.");
    return uint16_t(b[o] | uint16_t(b[o + 1]) << 8);
}
inline float real(const Bytes &b, size_t o) {
    const uint32_t v = u32(b, o);
    float f;
    std::memcpy(&f, &v, 4);
    if (!std::isfinite(f))
        throw Error("Invalid field position or rotation.");
    return f;
}
inline uint16_t crc(const Bytes &b) {
    uint16_t c = 0xffff;
    for (size_t i = 2; i < b.size(); ++i) {
        c ^= uint16_t(b[i]) << 8;
        for (int k = 0; k < 8; ++k)
            c = uint16_t(c & 0x8000 ? (c << 1) ^ 0x1021 : c << 1);
    }
    return uint16_t(~c);
}
inline Bytes binary(const fs::path &p, size_t size) {
    Bytes b = read(p);
    if (b.size() != size || u16(b, 2) != 0x3f6)
        throw Error(p.filename().u8string() + ": wrong size or version.");
    if (u16(b, 0) != crc(b))
        throw Error(p.filename().u8string() + ": checksum mismatch.");
    return b;
}
inline std::ostringstream text() {
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::setprecision(9);
    return o;
}
inline int64_t now() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}
inline bool flag(const Bytes &b, size_t base, int n) { return (b.at(base + size_t(n / 8)) & (1 << (n % 8))) != 0; }
inline void flags(std::ostream &o, const Bytes &b, size_t base, int words, bool hex) {
    o << "flags";
    if (hex) {
        for (int i = 0; i < words; ++i)
            o << ' ' << std::hex << std::setfill('0') << std::setw(8) << u32(b, base + size_t(i) * 4);
        o << std::dec << std::setfill(' ');
    } else
        for (int n = 0; n < words * 32; ++n)
            if (flag(b, base, n))
                o << ' ' << n;
    o << '\n';
}
inline void bagLine(std::ostream &o, const char *key, const Bag &b) {
    o << key;
    for (const auto &[id, n] : b)
        if (n > 0)
            o << ' ' << id << '=' << n;
    o << '\n';
}
inline Bag bag(const Bytes &b, size_t base, size_t size, bool omega = false) {
    Bag result;
    for (size_t i = base; i < base + size; i += omega ? 4 : 2) {
        const int v = u16(b, i), id = omega ? v : v & 511, count = omega ? u16(b, i + 2) : v >> 9;
        if (id && count) {
            result[id] += count;
            if (result[id] > 99)
                throw Error("Invalid inventory count.");
        }
    }
    return result;
}
inline Bag add(Bag a, const Bag &b) {
    for (const auto &[id, n] : b)
        a[id] += n;
    return a;
}
inline std::vector<std::string> party(const Bytes &b, size_t base, int count, bool omega, int active = 0) {
    // (Omega's records 3 .. 9 at the start: the growth counts from max(20, that) - Dante's in scenario 0 starts at 32 -, as
    // the port adds it back; 0 .. 2 are the active scenario's block)
    static const int start[] = {3, 1, 5, 32, 1, 1, 1};
    std::vector<std::string> result;
    for (int c = 0; c < count; ++c) {
        const size_t p = base + size_t(c) * 0x4c;
        int level = u16(b, p + 0x48);
        if (!level && omega && c == 3)
            level = 1;
        if (level < 1 || level > (omega ? 255 : 100))
            throw Error("Invalid character level.");
        auto o = text();
        o << level << ' ' << i32(b, p) << ' ' << i32(b, p + 8) << ' ' << u16(b, p + 0x14);
        for (int i = 0; i < 3; ++i)
            o << ' ' << u16(b, p + 0x2a + size_t(i) * 2);
        o << " 0 0 0 0";
        for (int i = 0; i < 4; ++i)
            o << ' ' << u16(b, p + 0x30 + size_t(i) * 2);
        const int from = omega ? std::max(20, start[(c < 3 ? 4 + active * 3 + c : c) - 3]) : 20;
        const int n = std::max(level - from, 0);
        const int grow = omega ? n : n * (n + 1) / 2;
        const int64_t hp = int64_t(i32(b, p + 0xc)) - int64_t(grow) * 10; // (in 64 bits: a stored value near INT32_MIN can't overflow)
        if (hp < INT32_MIN || hp > INT32_MAX)
            throw Error("Invalid character stats.");
        o << ' ' << hp;
        for (int offset : {0x16, 0x1c, 0x20, 0x24, 0x28})
            o << ' ' << int(u16(b, p + size_t(offset))) - grow;
        result.push_back(o.str());
    }
    return result;
}
inline std::map<std::string, std::string> firstGames(const Bytes &b, bool omega) {
    const int routes = omega ? 2 : 4, active = b.at(omega ? 0x1550 : 0xc18);
    if (active >= routes)
        throw Error("Invalid active scenario.");
    std::vector<Bag> bags;
    for (int r = 0; r < routes; ++r)
        bags.push_back(
            bag(b, (omega ? 0x79c : 0x580) + size_t(r) * (omega ? 0x500 : 0x100), omega ? 0x500 : 0x100, omega));
    Bag common = bag(b, omega ? 0x119c : 0x980, omega ? 0x300 : 0x140, omega), gear;
    if (omega) {
        static const int own[7][8] = {{85, 114, 116, 0, 135, 187, 189, 0}, {86, 82, 117, 0, 136, 188, 190, 0},
                                      {119, 0, 0, 0, 0, 0, 0, 0},          {85, 87, 83, 0, 135, 137, 131, 0},
                                      {86, 82, 84, 0, 136, 190, 132, 0},   {114, 81, 116, 0, 187, 189, 133, 0},
                                      {82, 88, 117, 0, 188, 134, 138, 0}};
        for (int r = 0; r < 2; ++r)
            for (int j = 0; j < (r ? 4 : 3); ++j)
                for (int k = 0; k < 8; ++k) {
                    const int item = own[j + (r ? 3 : 0)][k];
                    if (item && flag(b, 0x24, (r ? 0x1024 : 0x1004) + j * 8 + k))
                        bags[size_t(r)][item] = 1;
                }
    } else
        for (const Bag &a : bags)
            for (const auto &[id, n] : a)
                if (id >= 201 && id <= 424)
                    gear[id] = n;
    auto members = party(b, omega ? 0x4a4 : 0x320, omega ? 10 : 8, omega, active);
    if (omega)
        for (int k = 0; k < 3; ++k)
            members[size_t(4 + active * 3 + k)] = members[size_t(k)];
    auto base = text();
    if (omega)
        base << "wornbag 1\nscenario_genes 1\n";
    flags(base, b, omega ? 0x24 : 0x20, omega ? 160 : 128, true);
    base << "vars";
    for (int k = 0; k < (omega ? 128 : 64); ++k)
        if (const int n = i32(b, (omega ? 0x2a4 : 0x220) + size_t(k) * 4))
            base << ' ' << k << '=' << n;
    base << "\nwalkexp";
    for (int r = 0; r < 4; ++r)
        base << ' ' << (r < routes ? i32(b, (omega ? 0x149c : 0xac0) + size_t(r) * 4) : 0);
    base << "\nnoencounters";
    for (int r = 0; r < 4; ++r)
        base << ' ' << (r < routes ? int(b.at((omega ? 0x1548 : 0xc1b) + size_t(r))) : 0);
    base << '\n';
    if (!omega)
        base << "bands " << int(b[0xc10]) << ' ' << int(b[0xc11]) << ' ' << int(b[0xc12]) << ' ' << int(b[0xc13])
             << '\n';
    for (int r = 0; r < routes; ++r) {
        base << "treasure " << r;
        for (int k = 0; k < 30; ++k)
            base << ' ' << int16_t(u16(b, (omega ? 0x14cc : 0xb20) + size_t(r) * 0x3c + size_t(k) * 2));
        base << '\n';
    }
    std::map<std::string, std::string> saves;
    for (int r = 0; r < routes; ++r) {
        if (!b.at((omega ? 0x1546 : 0xc14) + size_t(r)))
            continue;
        const size_t pos = (omega ? 0x14a4 : 0xad0) + size_t(r) * 0x14;
        Bag items = add(common, bags[size_t(r)]);
        if (!omega) {
            for (auto it = items.begin(); it != items.end();)
                if (it->first >= 201 && it->first <= 424)
                    it = items.erase(it);
                else
                    ++it;
            items = add(items, gear);
            for (int id = 81; id <= 88; ++id)
                if (flag(b, 0x20, id + r * 16 + 0xf59))
                    items[id] = 1;
            for (int id = 131; id <= 138; ++id)
                if (flag(b, 0x20, id + r * 16 + 0xf2f))
                    items[id] = 1;
        }
        auto o = text();
        o << "CRSAVE 1\narea " << u16(b, pos + 16) << "\nmap " << u16(b, pos + 18) << "\npos " << real(b, pos) << ' '
          << real(b, pos + 4) << ' ' << real(b, pos + 8) << "\nyaw " << real(b, pos + 12) * 0.017453292519943295
          << "\nleader " << (omega ? int(b[0x154e + size_t(r)]) : r * 2) << "\nplay "
          << i32(b, 4) * 3600.0 + i32(b, 8) / 1000.0 << "\nsaved " << now() << '\n';
        bagLine(o, "items", items);
        o << "oz " << i32(b, 0xc + (omega ? size_t(r) * 4 : 0)) << '\n';
        if (omega) {
            o << "scenario " << r;
            for (int k = 0; k < 4; ++k)
                o << ' ' << int(int8_t(b[0x154a + size_t(k)]));
            o << ' ' << int(b[0x154e]) << ' ' << int(b[0x154f]) << ' ' << i32(b, 0xc + size_t(1 - r) * 4) << ' '
              << int(b[0x1544]) << ' ' << int(b[0x1545]) << '\n';
            bagLine(o, "otherbag", bags[size_t(1 - r)]);
        }
        o << base.str();
        for (size_t c = 0; c < members.size(); ++c)
            o << "party " << c << ' ' << members[omega && c < 3 ? size_t(4 + r * 3) + c : c] << '\n';
        saves["save" + std::to_string(r + 1) + ".dat"] = o.str();
    }
    const auto at = saves.find("save" + std::to_string(active + 1) + ".dat");
    if (at == saves.end())
        throw Error("The active route has no saved position.");
    saves["resume.dat"] = at->second;
    return saves;
}
inline std::string secondGame(const Bytes &b, const Bytes &sys) {
    auto o = text();
    o << "CR2-U save 1\nflags";
    for (int n = 0; n < 992; ++n)
        if (flag(sys, 4, n))
            o << ' ' << n;
    for (int n = 1001; n < 4000; ++n)
        if (flag(b, 0x630, n))
            o << ' ' << n;
    const int dungeon = i32(b, 0x5f0), area = i32(b, 0x5f4);
    if (dungeon < 0 || dungeon > 99 || area < 0 || area > 98)
        throw Error("Invalid CR2 map.");
    o << "\nparty " << int(int8_t(b[0x37])) << ' ' << int(int8_t(b[0x38])) << "\nactive " << i32(b, 0x5f8) << ' '
      << int(b[0x622]) << ' ' << int(b[0x623]) << ' ' << int(b[0x620]) << '\n';
    for (int k = 0; k < 3; ++k)
        o << "pairs " << k << ' ' << int(int8_t(b[0x39 + size_t(k) * 2])) << ' ' << int(int8_t(b[0x3a + size_t(k) * 2]))
          << '\n';
    for (int id = 1; id < 300; ++id)
        if (const int n = int16_t(u16(b, 0x40 + size_t(id) * 2)))
            o << "item " << id << ' ' << n << '\n';
    o << "oz " << i32(b, 0x298) << '\n';
    for (int c = 0; c < 9; ++c) {
        const size_t p = 0x340 + size_t(c) * 0x4c;
        const int mp = int16_t(u16(b, p + 0x10)), most = int16_t(u16(b, p + 0x12));
        o << "chara " << c << ' ' << i32(b, p) << ' ' << i32(b, p + 4) << ' ' << (mp >= most ? -1 : mp);
        for (int k = 0; k < 8; ++k)
            o << ' ' << int16_t(u16(b, p + 0x3c + size_t(k) * 2));
        for (int k = 0; k < 5; ++k)
            o << ' ' << int16_t(u16(b, p + 0x1e + size_t(k) * 2));
        o << '\n';
    }
    for (int k = 0; k < 32; ++k)
        o << "sopia " << k << ' ' << int(b[0x2a0 + size_t(k)]) << ' ' << i32(b, 0x2c0 + size_t(k) * 4) << '\n';
    o << "owned " << u32(b, 0x29c) << "\ndifficulty " << int(b[0x34]) << "\nboxes " << i32(b, 0x8a4);
    for (int kind = 0; kind < 3; ++kind)
        for (int k = 0; k < 10; ++k) {
            const size_t p = (kind == 0 ? 0x8a8 : kind == 1 ? 0x8bc : 0x8c2) + size_t(k) * 2;
            o << ' ' << (k < (kind ? 3 : 10) ? int(b[p] != 0) + 2 * int(b[p + 1] != 0) : 0);
        }
    o << "\nglobal";
    for (int k = 0; k < 32; ++k)
        o << ' ' << i32(b, 0x824 + size_t(k) * 4);
    o << "\nmap ";
    if (dungeon == 0)
        o << "t01";
    else
        o << 'd' << std::setfill('0') << std::setw(2) << dungeon;
    o << std::setfill('0') << std::setw(2) << area + 1 << std::setfill(' ') << "\nplace " << real(b, 0x600) << ' '
      << real(b, 0x604) << ' ' << real(b, 0x608) << ' ' << 2 * std::atan2(real(b, 0x614), real(b, 0x61c)) << "\nsaved "
      << now() << "\nplaytime " << u32(b, 0x10) << "\noptions";
    for (int k = 0; k < 5; ++k)
        o << ' ' << i32(sys, 0x80 + size_t(k) * 4);
    o << '\n';
    return o.str();
}

// Small strict JSON DOM for CR3's save documents; numbers retain 64-bit
// timestamps.
struct Json {
    enum Kind { Null, Number, String, Object, Array, Boolean } kind = Null;
    double number = 0;
    std::string string;
    std::map<std::string, Json> object;
    std::vector<Json> array;
    const Json &operator[](const std::string &k) const {
        static const Json none;
        auto it = object.find(k);
        return it == object.end() ? none : it->second;
    }
    const Json &operator[](size_t k) const {
        if (k >= array.size())
            throw Error("Incomplete CR3 record.");
        return array[k];
    }
    int64_t n(int64_t fallback = 0) const {
        if (kind != Number && kind != Boolean)
            return fallback;
        if (number < -9007199254740991.0 || number > 9007199254740991.0)
            throw Error("CR3 number out of range.");
        return int64_t(number);
    }
    std::string s() const { return string; }
    bool has(const std::string &k) const { return object.count(k) != 0; }
};
class JsonParser {
    const std::string &text_;
    size_t p_ = 0;
    void ws() {
        while (p_ < text_.size() && (text_[p_] == ' ' || text_[p_] == '\n' || text_[p_] == '\r' || text_[p_] == '\t'))
            ++p_;
    }
    char take() {
        if (p_ >= text_.size())
            throw Error("Truncated CR3 JSON.");
        return text_[p_++];
    }
    void expect(char c) {
        ws();
        if (take() != c)
            throw Error("Invalid CR3 JSON.");
    }
    uint32_t hex() {
        uint32_t v = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = take();
            int n = c >= '0' && c <= '9'   ? c - '0'
                    : c >= 'a' && c <= 'f' ? c - 'a' + 10
                    : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                           : -1;
            if (n < 0)
                throw Error("Invalid Unicode escape.");
            v = v * 16 + uint32_t(n);
        }
        return v;
    }
    static void utf8(std::string &s, uint32_t c) {
        if (c < 0x80)
            s += char(c);
        else if (c < 0x800) {
            s += char(0xc0 | (c >> 6));
            s += char(0x80 | (c & 63));
        } else if (c < 0x10000) {
            s += char(0xe0 | (c >> 12));
            s += char(0x80 | ((c >> 6) & 63));
            s += char(0x80 | (c & 63));
        } else {
            s += char(0xf0 | (c >> 18));
            s += char(0x80 | ((c >> 12) & 63));
            s += char(0x80 | ((c >> 6) & 63));
            s += char(0x80 | (c & 63));
        }
    }
    std::string str() {
        expect('"');
        std::string s;
        for (;;) {
            char c = take();
            if (c == '"')
                return s;
            if (uint8_t(c) < 32)
                throw Error("Control character in JSON string.");
            if (c != '\\') {
                s += c;
                continue;
            }
            c = take();
            switch (c) {
            case '"':
            case '\\':
            case '/':
                s += c;
                break;
            case 'b':
                s += '\b';
                break;
            case 'f':
                s += '\f';
                break;
            case 'n':
                s += '\n';
                break;
            case 'r':
                s += '\r';
                break;
            case 't':
                s += '\t';
                break;
            case 'u': {
                uint32_t a = hex();
                if (a >= 0xd800 && a <= 0xdbff) {
                    if (take() != '\\' || take() != 'u')
                        throw Error("Invalid Unicode pair.");
                    uint32_t b = hex();
                    if (b < 0xdc00 || b > 0xdfff)
                        throw Error("Invalid Unicode pair.");
                    a = 0x10000 + ((a - 0xd800) << 10) + (b - 0xdc00);
                } else if (a >= 0xdc00 && a <= 0xdfff)
                    throw Error("Invalid Unicode pair.");
                utf8(s, a);
                break;
            }
            default:
                throw Error("Invalid JSON escape.");
            }
        }
    }
    Json value(int depth) {
        if (depth > 64)
            throw Error("CR3 JSON nesting too deep.");
        ws();
        if (p_ >= text_.size())
            throw Error("Missing CR3 JSON value.");
        Json j;
        char c = text_[p_];
        if (c == '{') {
            ++p_;
            j.kind = Json::Object;
            ws();
            if (p_ < text_.size() && text_[p_] == '}') {
                ++p_;
                return j;
            }
            for (;;) {
                ws();
                std::string k = str();
                expect(':');
                j.object[k] = value(depth + 1); // The original writer repeats vipTime/vipTrial;
                                                // the last value wins.
                ws();
                c = take();
                if (c == '}')
                    return j;
                if (c != ',')
                    throw Error("Invalid JSON object.");
            }
        }
        if (c == '[') {
            ++p_;
            j.kind = Json::Array;
            ws();
            if (p_ < text_.size() && text_[p_] == ']') {
                ++p_;
                return j;
            }
            for (;;) {
                j.array.push_back(value(depth + 1));
                ws();
                c = take();
                if (c == ']')
                    return j;
                if (c != ',')
                    throw Error("Invalid JSON array.");
            }
        }
        if (c == '"') {
            j.kind = Json::String;
            j.string = str();
            return j;
        }
        for (const char *word : {"true", "false", "null"}) {
            size_t n = std::strlen(word);
            if (text_.compare(p_, n, word) == 0) {
                p_ += n;
                j.kind = word[0] == 'n' ? Json::Null : Json::Boolean;
                j.number = word[0] == 't' ? 1 : 0;
                return j;
            }
        }
        const size_t start = p_;
        if (c == '-')
            ++p_;
        if (p_ >= text_.size())
            throw Error("Invalid JSON number.");
        if (text_[p_] == '0')
            ++p_;
        else {
            if (text_[p_] < '1' || text_[p_] > '9')
                throw Error("Invalid JSON number.");
            while (p_ < text_.size() && text_[p_] >= '0' && text_[p_] <= '9')
                ++p_;
        }
        if (p_ < text_.size() && text_[p_] == '.') {
            ++p_;
            size_t a = p_;
            while (p_ < text_.size() && text_[p_] >= '0' && text_[p_] <= '9')
                ++p_;
            if (a == p_)
                throw Error("Invalid JSON fraction.");
        }
        if (p_ < text_.size() && (text_[p_] == 'e' || text_[p_] == 'E')) {
            ++p_;
            if (p_ < text_.size() && (text_[p_] == '+' || text_[p_] == '-'))
                ++p_;
            size_t a = p_;
            while (p_ < text_.size() && text_[p_] >= '0' && text_[p_] <= '9')
                ++p_;
            if (a == p_)
                throw Error("Invalid JSON exponent.");
        }
        std::istringstream in(text_.substr(start, p_ - start));
        in.imbue(std::locale::classic());
        in >> j.number;
        if (!in || !std::isfinite(j.number))
            throw Error("Invalid JSON number.");
        j.kind = Json::Number;
        return j;
    }

  public:
    explicit JsonParser(const std::string &s) : text_(s) {}
    Json parse() {
        Json j = value(0);
        ws();
        if (p_ != text_.size() || j.kind != Json::Object)
            throw Error("Invalid CR3 JSON document.");
        return j;
    }
};
inline std::string inflate(const std::string &data) {
    z_stream z{};
    z.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.data()));
    z.avail_in = uInt(data.size());
    if (inflateInit(&z) != Z_OK)
        throw Error("Cannot initialize save decompression.");
    std::string result;
    int status = Z_OK;
    char buf[8192];
    do {
        z.next_out = reinterpret_cast<Bytef *>(buf);
        z.avail_out = sizeof(buf);
        status = ::inflate(&z, Z_NO_FLUSH);
        result.append(buf, sizeof(buf) - z.avail_out);
        if (result.size() > 16 * 1024 * 1024) {
            inflateEnd(&z);
            throw Error("Decompressed save too large.");
        }
    } while (status == Z_OK);
    const bool good = status == Z_STREAM_END && z.avail_in == 0;
    inflateEnd(&z);
    if (!good)
        throw Error("Invalid compressed save.");
    return result;
}
inline std::string base64(const std::string &s) {
    const std::string table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (s.empty() || s.size() % 4)
        throw Error("Invalid CR3 base64.");
    std::string out;
    for (size_t i = 0; i < s.size(); i += 4) {
        uint32_t v = 0;
        int pad = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s[i + size_t(k)];
            if (c == '=') {
                if (i + 4 != s.size() || k < 2)
                    throw Error("Invalid base64 padding.");
                ++pad;
                v <<= 6;
            } else {
                size_t at = table.find(c);
                if (at == std::string::npos || pad)
                    throw Error("Invalid CR3 base64.");
                v = (v << 6) | uint32_t(at);
            }
        }
        out += char(v >> 16);
        if (pad < 2)
            out += char(v >> 8);
        if (!pad)
            out += char(v);
    }
    return out;
}
// CR3's JSON from its save's text (the iOS file's whole content, the Vita's payload)
inline std::string cr3Text(const std::string &s) {
    if (s.size() % 2)
        throw Error("Invalid CR3 encoded length.");
    std::string d;
    const char *key = "mediavision";
    for (size_t i = 0; i < s.size(); i += 2) {
        int a = ((uint8_t(s[i]) + 1) & 255) ^ key[i % 11], c = ((uint8_t(s[i + 1]) + 1) & 255) ^ key[(i + 1) % 11];
        if (a > 15 || c > 15)
            throw Error("Invalid CR3 encoded nibble.");
        d += char(a * 16 + c);
    }
    if (d.empty())
        throw Error("Empty CR3 save.");
    if (d[0] != '{')
        d = inflate(base64(d));
    return d;
}
inline std::string cr3Document(const Bytes &b) {
    const size_t n = u32(b, 0);
    if (!n || n > b.size() - 4)
        throw Error("Invalid CR3 payload length.");
    std::string s(reinterpret_cast<const char *>(b.data() + 4), n);
    if (s.compare(0, 16, "^q7@#=0TmLx3MC5$") == 0) {
        if (s.size() < 20 || u32(b, 20) != s.size() - 20)
            throw Error("Invalid CR3 compressed length.");
        s = inflate(s.substr(20));
    }
    return cr3Text(s);
}
inline void numbers(std::ostream &o, const Json &j) {
    for (const Json &v : j.array)
        o << ' ' << v.n();
}
inline void gene(std::ostream &o, const Json &g, int uid, bool stocked) {
    if (g["commands"].array.size() != 16 || g["add"].array.size() != 4 || g["masterId"].n() <= 0)
        throw Error("Incomplete CR3 gene.");
    o << g["masterId"].n() << ' ' << g["exp"].n() << ' ' << (g["locking"].n() != 0) << ' ' << stocked << " 0";
    numbers(o, g["commands"]);
    numbers(o, g["add"]);
    o << ' ' << uid;
}
inline std::string thirdGame(const Json &d) {
    const Json &sd = d["savedata"], &profile = d["profile"], &f = sd["field"];
    if (sd.kind != Json::Object || profile.kind != Json::Object || f.kind != Json::Object || !d.has("flags"))
        throw Error("Not a CR3 gameplay save.");
    static const char *prefix[] = {"t01", "t02", "t03", "t04", "t05", "d01", "d02", "d03", "d04", "d05", "d06", "d07",
                                   "d08", "d09", "d10", "d11", "d12", "d13", "d14", "d15", "d16", "d17", "e00"};
    static const char *names[] = {"", "NA", "LE", "DA", "EL", "AL", "JO"};
    const int64_t dungeon64 = f["nDungeonNum"].n(-1), area64 = f["nAreaNum"].n(-1); // (checked before narrowing: 2^32 + 5 is not map 5)
    if (dungeon64 < 0 || dungeon64 > 22 || area64 < 0 || area64 > 98)
        throw Error("Invalid CR3 field or party.");
    const int dungeon = int(dungeon64), area = int(area64);
    if ( f["vPosition"].array.size() != 3 ||
        f["qRotation"].array.size() != 4 || sd["main_parties"].array.size() != 5)
        throw Error("Invalid CR3 field or party.");
    auto o = text();
    o << "CR3-U save 1\nflags";
    numbers(o, d["flags"]);
    o << "\ncr3party";
    numbers(o, sd["main_parties"]);
    o << "\nactive " << f["nActivePC"].n() << ' ' << f["bChangeCharacterEnable"].n(1) << ' ' << f["bTabMenuEnable"].n(1)
      << ' ' << f["bEncountEnable"].n(1) << "\nselect " << dungeon << ' ' << f["nDungeonLevel"].n() << "\narea "
      << prefix[dungeon] << std::setfill('0') << std::setw(2) << area + 1 << std::setfill(' ') << "\nplace";
    for (const Json &p : f["vPosition"].array)
        o << ' ' << p.number;
    o << ' ' << 2 * std::atan2(f["qRotation"][1].number, f["qRotation"][3].number) << "\nglobal";
    for (int k = 0; k < 100; ++k)
        o << ' ' << d["workFlags"][std::to_string(k)].n();
    o << "\nsaved " << d["clientTime"].n() / 1000 << "\nplaytime " << profile["playtime"].n() * 20 << "\ncr3team "
      << profile["teamLevel"].n(1) << ' ' << profile["value"].n() << '\n';
    for (const auto &p : std::map<std::string, std::string>{
             {"name", "mainChar"}, {"team", "teamName"}, {"pet", "petName"}, {"food", "foodName"}}) {
        const std::string s = profile[p.second].s();
        if (s.find_first_of(std::string("\r\n\0", 3)) != std::string::npos)
            throw Error("Invalid player name.");
        o << "cr3name " << p.first << ' ' << s << '\n';
    }
    Bag counts;
    for (const Json &item : d["items"].array) {
        const int64_t master64 = item["masterId"].n(), count = item["count"].n();
        if (master64 < INT32_MIN || master64 > INT32_MAX)
            throw Error("Invalid CR3 inventory count.");
        const int master = int(master64), cat = master / 100000;
        const int64_t sum = int64_t(counts[master]) + count; // (checked before narrowing, the sum of repeated entries too)
        if (sum < INT32_MIN || sum > INT32_MAX)
            throw Error("Invalid CR3 inventory count.");
        counts[master] = int(sum);
        const std::string tag = item["tag"].s();
        if (cat >= 1 && cat <= 3)
            for (int ch = 1; ch <= 6; ++ch)
                if (tag.find(std::string("-M") + names[ch]) != std::string::npos)
                    o << (cat == 1   ? "cr3weapon "
                          : cat == 2 ? "cr3armour "
                                     : "cr3accessory ")
                      << ch << ' ' << master % 100000 << '\n';
        if (item["enforceRemain"].n() > 0)
            o << "cr3attach " << master << ' ' << item["enforceItem"].n() << ' ' << item["enforceRemain"].n() << '\n';
    }
    for (const auto &[id, n] : counts)
        if (n)
            o << "cr3item " << id << ' ' << n << '\n';
    int uid = 0;
    for (int stock = 0; stock < 2; ++stock)
        for (const Json &g : d[stock ? "geneStocks" : "genes"].array) {
            o << "cr3gene ";
            gene(o, g, ++uid, stock != 0);
            o << '\n';
            if (!stock)
                for (int ch = 1; ch <= 6; ++ch)
                    if (g["tag"].s().find(std::string("-M") + names[ch]) != std::string::npos)
                        o << "cr3geneof " << ch << ' ' << uid << '\n';
        }
    o << "cr3geneuid " << uid << "\ncr3book";
    numbers(o, d["geneCollections"]);
    o << "\ncr3seen";
    std::set<int64_t> marks;
    for (const Json &v : d["geneCollectionMarks"].array)
        marks.insert(v.n());
    for (const Json &v : d["geneCollections"].array)
        if (!marks.count(v.n()))
            o << ' ' << v.n();
    o << "\ncr3money " << d["gold"].n() << ' ' << d["coin"].n() << ' ' << d["usedCoin"].n() << ' ' << d["GP"].n() << ' '
      << d["usedGP"].n() << ' ' << d["geneStock"].n() << "\ncr3days 0 " << d["vipDays"].n() << ' ' << d["vipTrial"].n()
      << ' ' << d["lastTime"].n() << ' ' << d["cheer"].n() << '\n';
    for (const Json &s : d["itemsheets"].array) {
        const std::string id = s["_id"].s();
        if (id.empty() || id.find_first_of(std::string(" \t\r\n\0", 5)) != std::string::npos)
            throw Error("Invalid CR3 item sheet."); // (one word on its record's line, as the reader splits it)
        o << "cr3sheet " << id << ' ' << s["full"].n() << " 0 1 " << s["items"].array.size();
        for (const Json &v : s["items"].array)
            o << ' ' << v.n() << ' ' << (v.n() > 0);
        o << '\n';
    }
    for (const Json &ch : d["characters"].array)
        o << "cr3mp " << ch["chara_id"].n() << ' ' << ch["MP"].n() << '\n';
    for (const Json &p : d["presents"].array) {
        bool g = p["category"].n() == 1;
        o << "cr3present " << p["masterId"].n() << ' ' << p["count"].n(1) << ' ' << p["from"].n() << ' ' << g;
        if (g) {
            o << ' ';
            gene(o, p.has("gene") ? p["gene"] : p, 0, false);
        }
        o << '\n';
    }
    const Json &q = d["quest"];
    o << "cr3begun";
    numbers(o, q["accepted"]);
    o << "\ncr3ended";
    numbers(o, q["completed"]);
    o << "\ncr3offered";
    for (const Json &v : q["orders"].array)
        if (v.n())
            o << ' ' << v.n();
    o << "\ncr3quests 0 " << profile["questCount"].n() << " -100\n";
    const Json &v = d["vs"], &m = v["mission"], &season = v["season"];
    o << "cr3vs " << v["score"].n() << ' ' << v["totalScore"].n() << ' ' << v["rewardsTotalScore"].n() << ' '
      << v["resetTime"].n() << ' ' << m["_id"].n() << ' ' << m["score"].n() << ' ' << m["totalScore"].n() << ' '
      << m["goal"].n() << ' ' << m["level"].n() << ' ' << m["type"].n() << ' ' << m["reward"].n() << ' '
      << m["earned"].n() << ' ' << m["geneLevel"].n(1) << ' ' << m["teamLevel"].n(1) << ' ' << m["geneLevelMax"].n(1)
      << ' ' << m["teamLevelMax"].n(1) << ' ' << m["count"].n() << ' ' << season["_id"].n(-1) << ' '
      << season["totalScore"].n() << ' ' << season["count"].n() << " 0 " << (v["state"].n() != 0) << ' '
      << (v["earned"].n() != 0) << ' ' << v["tournament"].n() << ' ' << d["vs_prev_normal_tournament"].n(-1) << ' '
      << d["vs_prev_special_tournament"].n(-1) << "\ncr3vsboosts";
    for (const Json &x : v["items"].array)
        o << ' ' << x["masterId"].n() << ' ' << x["count"].n();
    o << "\ncr3vscleared";
    numbers(o, v["completed"]);
    o << "\ncr3records";
    for (const char *k : {"playtime", "killCount", "maxDamage", "vsTournamentCount", "acquiredGeneCount",
                          "mergedGeneCount", "mergedGiftCount"})
        o << ' ' << sd["records"][k].n();
    o << '\n';
    for (const char *k : {"tboxes", "gboxes"})
        for (const Json &box : d[k].array) {
            std::string name = box["place"].s();
            if (name.compare(0, 8, "ragdoll_") == 0)
                name.erase(0, 8);
            if (name.find_first_of(" \t\r\n") != std::string::npos)
                throw Error("Invalid treasure box name.");
            o << "cr3box " << box["area_no"].n() << ' ' << name << ' ' << box["box_type"].n() << ' ' << (k[0] == 'g')
              << ' ' << box["item_type"].n(-1) << ' ' << box["item_no"].n(-1) << ' ' << box["is_open"].n() << '\n';
        }
    const Json &op = sd["option"];
    o << "options " << op["language"].n() << ' ' << op["graphLevel"].n(1);
    for (const char *k : {"volumeBGM", "volumeSE", "volumeVoice"})
        o << ' ' << op[k].n(100);
    o << '\n';
    return o.str();
}
// The iOS apps keep the same saves in their Documents folder under other names. CR1's, Omega's and CR2's are the Vita's
// records byte for byte: system.dat, data.dat (CR2: game.dat) - the manual save -, cont.dat - the suspend one. CR3's
// data001.bin .. data003.bin are its slots 1 .. 3 (its title numbers them so): the Vita's text alone, no length before it
inline std::string iosName(const std::string &game, int n) {
    if (game == "cr3")
        return "data00" + std::to_string(n) + ".bin";
    return n == 0 ? "system.dat" : n == 2 ? "cont.dat" : game == "cr2" ? "game.dat" : "data.dat";
}
inline size_t recordSize(const std::string &game) { return game == "cr2" ? 0x910 : game == "omega" ? 0x1558 : 0xc24; }
// `dir` holds the game's iOS saves (CR1's and Omega's data.dat share the name - the ports' own one too -: told by the size)
inline bool iosSaves(const fs::path &dir, const std::string &game) {
    std::error_code ec;
    if (game == "cr3") {
        for (int k = 1; k <= 3; ++k)
            if (fs::is_regular_file(dir / iosName(game, k), ec))
                return true;
        return false;
    }
    const fs::path p = dir / iosName(game, 1);
    if (!fs::is_regular_file(p, ec))
        return false;
    const auto size = fs::file_size(p, ec);
    return !ec && size == recordSize(game);
}
// The folder of the game's iOS saves: the one chosen, its Documents, or a folder in it (the parent of several games', as
// for the Vita's); empty if there is none
inline fs::path iosFolder(const fs::path &chosen, const std::string &game) {
    for (const fs::path &p : {chosen, chosen / "Documents"})
        if (iosSaves(p, game))
            return p;
    fs::path found;
    std::error_code ec;
    for (fs::directory_iterator it(chosen, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
        for (const fs::path &p : {it->path(), it->path() / "Documents"})
            if (iosSaves(p, game)) {
                if (!found.empty())
                    throw Error("Several folders here hold iOS saves of this game: choose one of them.");
                found = p;
                break;
            }
    return found;
}
inline Plan prepare(const std::string &folder, const std::string &game) {
    const std::map<std::string, std::pair<std::string, int>> titles = {{"cr1", {"PCSG00497", 0}},
                                                                       {"omega", {"PCSG00499", 10}},
                                                                       {"cr2", {"PCSG00498", 20}},
                                                                       {"cr3", {"PCSG00457", 30}}};
    auto entry = titles.find(game);
    if (entry == titles.end())
        throw Error("Unknown game.");
    fs::path root = fs::u8path(folder);
    if (!fs::is_directory(root))
        throw Error("Choose an exported save folder.");
    const fs::path chosen = root;
    if (fs::is_directory(root / entry->second.first))
        root /= entry->second.first;
    bool ios = false;
    const int slot = entry->second.second;
    auto file = [&](int n) {
        if (ios)
            return root / iosName(game, n);
        auto o = text();
        o << "SAVEDATA" << std::setfill('0') << std::setw(4) << slot + n << ".bin";
        return root / o.str();
    };
    std::error_code none;
    bool vita = false;
    for (int k = 1; k <= (game == "cr3" ? 3 : 1); ++k)
        vita = vita || fs::exists(file(k), none);
    if (!vita) {
        const fs::path found = iosFolder(chosen, game);
        if (found.empty() && (game == "cr3" || !fs::is_regular_file(chosen / iosName(game, 1), none)))
            throw Error("No saves of this game here (Vita: " + file(1).filename().string() + ", iOS: " + iosName(game, 1) + ").");
        root = found.empty() ? chosen : found; // (one of another size - another game's: told so below)
        ios = true;
    }
    Plan plan;
    if (game == "cr3") {
        for (int k = 1; k <= 3; ++k)
            if (fs::exists(file(k))) {
                const Bytes b = read(file(k));
                std::string doc = ios ? cr3Text(std::string(b.begin(), b.end())) : cr3Document(b);
                Json parsed = JsonParser(doc).parse();
                plan.files["save" + std::to_string(k) + ".txt"] = thirdGame(parsed);
                plan.files[(ios ? "ios-slot" : "vita-slot") + std::to_string(k) + ".json"] = doc;
                ++plan.slots;
            }
    } else {
        const bool omega = game == "omega", second = game == "cr2";
        Bytes sys;
        const size_t size = recordSize(game);
        if (second) {
            sys = read(file(0));
            if (sys.size() != 0x98 && sys.size() != 0xb8)
                throw Error("Invalid CR2 system save size.");
            sys = binary(file(0), sys.size());
            auto o = text();
            o << "CR2-U system 1\n";
            flags(o, sys, 4, 31, false);
            o << "options";
            for (int k = 0; k < 5; ++k)
                o << ' ' << i32(sys, 0x80 + size_t(k) * 4);
            o << '\n';
            plan.files["system.txt"] = o.str();
        }
        Bytes manual = binary(file(1), size);
        if (second) {
            plan.files["save1.txt"] = secondGame(manual, sys);
            plan.files["cont.txt"] = plan.files["save1.txt"];
            plan.slots = 1;
        } else {
            plan.files = firstGames(manual, omega);
            plan.slots = int(plan.files.size()) - 1;
        }
        std::error_code missing;
        if (fs::exists(file(2), missing)) // (a lookup that fails: no suspend save, not a failed import)
            try {
                Bytes b = binary(file(2), size);
                if (second)
                    plan.files["cont.txt"] = secondGame(b, sys);
                else
                    plan.files["resume.dat"] = firstGames(b, omega).at("resume.dat");
            } catch (const Error &e) {
                plan.warnings.push_back(e.what());
            }
    }
    if (!plan.slots)
        throw Error("No gameplay saves for this game were found.");
    return plan;
}
inline std::string unique() {
    static std::atomic<unsigned> n{0};
    return std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count()) + "-" +
           std::to_string(n++);
}
inline void write(const fs::path &p, const std::string &s) {
    std::ofstream f(p, std::ios::binary);
    if (!f || !f.write(s.data(), std::streamsize(s.size())) || !f.flush())
        throw Error("Cannot write imported saves.");
    f.close(); // (a close that fails - the last bytes not written - fails the import before install publishes it)
    if (f.fail())
        throw Error("Cannot write imported saves.");
}
// An import under way (tools/import_vita_save.py's name and record - "backup", "outputs" -): put in place
// whole before the first save is replaced, removed once every one is - the game's import: once the game has made it its
// own too (Commit: CR1's data.dat made from it), or taken it back. The native installer's also names its stage ("stage"),
// each staged file's size, CRC-32 and whether it replaced a save ("files"), and the game's own files as they were when it
// began ("watch"): a start that finds it finishes the import from there (resume). Its folders are named as they lie
// beside it, in the profile folder. While one is there tools/import_vita_save.py begins no other import in the profile; the
// game's import (install) keeps it beside its own, renamed kPendingAside + a unique part + ".json" (a phone's player can't
// delete the hidden file): resume never looks at one of those - never replayed, never told again -, its record of where
// that import's backup is kept for the player
inline constexpr const char kPending[] = ".vita-import-pending.json";
inline constexpr const char kPendingAside[] = ".vita-import-pending-";
// The profile's import lock, beside the marker: one import or recovery in a profile at a time - the game's (install,
// resume) and tools/import_vita_save.py's -, held from before the marker is looked at until the files are in place, the game's
// step done and the marker gone. The system lets go of it when the run ends, however it ends; the file stays (`busy`: another run
// holds it - not when the file can't be made). POSIX: flock LOCK_EX | LOCK_NB; Windows: its first byte, _locking
// _LK_NBLCK (the tool's msvcrt.locking)
inline constexpr const char kLock[] = ".vita-import.lock";
struct ImportLock {
    bool held = false, busy = false;
    int fd = -1;
    explicit ImportLock(const fs::path &folder) {
        const fs::path p = folder / kLock;
#ifdef _WIN32
        if (_wsopen_s(&fd, p.wstring().c_str(), _O_CREAT | _O_RDWR | _O_BINARY | _O_NOINHERIT, _SH_DENYNO,
                      _S_IREAD | _S_IWRITE) != 0)
            fd = -1;
        held = fd >= 0 && _locking(fd, _LK_NBLCK, 1) == 0;
        busy = fd >= 0 && !held && errno == EACCES;
#else
        fd = ::open(p.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0644);
        held = fd >= 0 && ::flock(fd, LOCK_EX | LOCK_NB) == 0;
        busy = fd >= 0 && !held && errno == EWOULDBLOCK;
#endif
    }
    ~ImportLock() {
#ifdef _WIN32
        if (fd >= 0) {
            if (held && _lseek(fd, 0, SEEK_SET) == 0)
                _locking(fd, _LK_UNLCK, 1);
            _close(fd);
        }
#else
        if (fd >= 0)
            ::close(fd);
#endif
    }
    ImportLock(const ImportLock &) = delete;
    ImportLock &operator=(const ImportLock &) = delete;
};
inline uint32_t crc32Of(const std::string &s) {
    uLong c = ::crc32(0L, Z_NULL, 0);
    for (size_t at = 0; at < s.size(); at += 1u << 20) {
        const size_t n = std::min<size_t>(s.size() - at, 1u << 20);
        c = ::crc32(c, reinterpret_cast<const Bytef *>(s.data() + at), uInt(n));
    }
    return uint32_t(c);
}
inline std::string jsonString(const std::string &s) {
    std::string o = "\"";
    for (const char ch : s) {
        const auto c = uint8_t(ch);
        if (c == '"' || c == '\\')
            o += '\\', o += ch;
        else if (c < 0x20) {
            char u[8];
            std::snprintf(u, sizeof u, "\\u%04x", unsigned(c));
            o += u;
        } else
            o += ch;
    }
    return o + '"';
}
// A file's state as the marker records it: its size and CRC-32
inline std::string fileRecord(const std::string &data) {
    return "{\"size\": " + std::to_string(data.size()) + ", \"crc32\": " + std::to_string(crc32Of(data)) + "}";
}
// `replaced`: the files the import puts over a save there before it (each one's copy in `backup`); `watch`: files of the
// game's own save the import doesn't write, each as it was when the import began (std::nullopt: none there)
inline std::string pendingRecord(const std::string &stage, const std::string &backup,
                                 const std::map<std::string, std::string> &files, const std::set<std::string> &replaced = {},
                                 const std::map<std::string, std::optional<std::string>> &watch = {}) {
    std::string outputs, sums, watched;
    for (const auto &[name, data] : files) {
        outputs += (outputs.empty() ? "\n    " : ",\n    ") + jsonString(name);
        std::string r = fileRecord(data);
        r.insert(r.size() - 1, std::string(", \"replaced\": ") + (replaced.count(name) ? "true" : "false"));
        sums += (sums.empty() ? "\n    " : ",\n    ") + jsonString(name) + ": " + r;
    }
    for (const auto &[name, data] : watch)
        watched += (watched.empty() ? "\n    " : ",\n    ") + jsonString(name) + ": " + (data ? fileRecord(*data) : "null");
    return "{\n  \"backup\": " + (backup.empty() ? std::string("null") : jsonString(backup)) + ",\n  \"outputs\": [" +
           outputs + "\n  ],\n  \"stage\": " + jsonString(stage) + ",\n  \"files\": {" + sums + "\n  },\n  \"watch\": {" +
           watched + "\n  }\n}\n";
}
// (one name in the profile folder: no folder above or below it)
inline bool plainName(const std::string &name, const char *prefix = "") {
    return !name.empty() && name != "." && name != ".." && name.compare(0, std::strlen(prefix), prefix) == 0 &&
           name.find_first_of("/\\:") == std::string::npos && fs::u8path(name).filename().u8string() == name;
}
// The import's `names` taken back, each on its own (one failing doesn't stop the others): one it put over a save
// (`replaced`) gets the backup's copy back - copied into the stage first, then renamed over: a copy failing halfway leaves
// the live file as it is, not half a save -, one it added is removed. A replaced one whose copy can't be read (no backup,
// one gone or unreadable) is left as it is - never removed. false: not every one taken back (the backup stays either way)
inline bool takeBack(const fs::path &dest, const fs::path &stage, const fs::path &backup,
                     const std::vector<std::string> &names, const std::set<std::string> &replaced) {
    bool restored = true;
    for (const auto &name : names)
        try {
            const auto target = dest / fs::u8path(name);
            if (replaced.count(name)) {
                if (backup.empty())
                    throw Error("No backup.");
                const auto temporary = stage / fs::u8path(".restore-" + name);
                try {
                    fs::copy_file(backup / fs::u8path(name), temporary, fs::copy_options::overwrite_existing);
                    fs::rename(temporary, target);
                } catch (...) {
                    std::error_code ignored;
                    fs::remove(temporary, ignored);
                    throw;
                }
            } else
                fs::remove(target);
        } catch (...) {
            restored = false;
        }
    return restored;
}
// The game's step that makes an import its own once every file of it is in place (CR1: data.dat made from them) - run
// under the profile's lock, the marker still there, so an import stopped before it is done is done at the next start
// (resume). `files`: the import's; `savedSince`: a file install was told to watch changed since the import began (the game
// saved since - or this step was done before, the start stopped before the marker went). "" done, else what to tell the
// player: the import is taken back
using Commit = std::function<std::string(const std::vector<std::string> &files, bool savedSince)>;
// `placed`: told after each file is put in place (how many so far) - a test's stop there. `leftover`: set when every
// file is in place but the marker couldn't be removed (the import done; the next start finds them all in place).
// `commit`: the game's step (above), the import taken back if it refuses; `watch`: the files it looks at, recorded
inline std::string install(const Plan &plan, const std::string &destination,
                           const std::function<void(size_t)> &placed = {}, std::string *leftover = nullptr,
                           const Commit &commit = {}, const std::vector<std::string> &watch = {}) {
    if (plan.files.empty())
        throw Error("No saves prepared.");
    const fs::path dest = fs::u8path(destination);
    fs::create_directories(dest);
    // (the profile's import this one's until it returns: not over another's - its marker, its files - while that runs)
    const ImportLock lock(dest);
    if (!lock.held)
        throw Error(lock.busy ? "Another import into this profile is running." : "Cannot write imported saves.");
    const fs::path stage = dest / (".vita-import-" + unique()), backup = dest / ("vita-backup-" + unique()),
                   pending = dest / kPending;
    fs::path aside; // (an earlier import's marker, set aside below: put back if this one is taken back whole)
    std::map<std::string, std::optional<std::string>> watched;
    for (const auto &name : watch) {
        if (!plainName(name) || plan.files.count(name) || name == kPending || name == kLock)
            throw Error("Invalid output filename.");
        std::error_code e;
        if (fs::symlink_status(dest / fs::u8path(name), e).type() == fs::file_type::not_found)
            watched[name] = std::nullopt;
        else {
            const Bytes b = read(dest / fs::u8path(name));
            watched[name] = std::string(b.begin(), b.end());
        }
    }
    fs::create_directory(stage);
    std::set<std::string> existing;
    std::vector<std::string> written;
    bool marked = false;
    try {
        for (const auto &[name, data] : plan.files) {
            if (!plainName(name) || name == kPending || name == kLock)
                throw Error("Invalid output filename.");
            write(stage / fs::u8path(name), data);
            if (fs::exists(dest / fs::u8path(name)))
                existing.insert(name);
        }
        if (!existing.empty()) {
            fs::create_directory(backup);
            for (const auto &name : existing)
                fs::copy_file(dest / fs::u8path(name), backup / fs::u8path(name));
        }
        // (the marker, every file staged and backed up: written whole in the stage, then put in place. One already there -
        // an earlier import the start couldn't finish: the converter's cut short, one that can't be read, its stage gone or
        // damaged; one it can finish was finished at the start - is kept beside it, renamed (CRO-U dcecac0, CR3-U bd4875d):
        // its record of where that import's backup is never lost, and never refused either - a phone's player can't delete
        // the hidden file to import again. resume() looks at kPending alone: one set aside is never replayed nor told again)
        write(stage / kPending, pendingRecord(stage.filename().u8string(),
                                              existing.empty() ? std::string() : backup.filename().u8string(),
                                              plan.files, existing, watched));
        if (std::error_code had; fs::symlink_status(pending, had).type() != fs::file_type::not_found) { // (one that can't be looked at: there)
            const fs::path to = dest / (kPendingAside + unique() + ".json");
            fs::rename(pending, to); // (throws: nothing placed yet, undone - the earlier marker where it was)
            aside = to;
        }
        fs::rename(stage / kPending, pending);
        marked = true;
        for (const auto &[name, data] : plan.files) {
            (void)data;
            written.push_back(name);
            const auto target = dest / fs::u8path(name);
            fs::rename(stage / fs::u8path(name), target); // (over the live file in one step: no moment it is missing)
            if (placed)
                placed(written.size());
        }
        if (commit) { // (every file in place, the marker still there: the game's step - one it refuses taken back below)
            if (const std::string why = commit(written, false); !why.empty())
                throw Error(why);
        }
        // (every file in place: the import done whatever of this fails - a marker left is finished at the
        // next start, its files all found in place; told, and its stage kept with it)
        std::error_code ignored, left;
        fs::remove(pending, left);
        if (left && leftover)
            *leftover = "every file is in place, but " + pending.u8string() + " can't be removed: " + left.message();
        if (!left)
            fs::remove_all(stage, ignored);
        return existing.empty() ? std::string() : backup.u8string();
    } catch (...) {
        const bool restored = takeBack(dest, stage, existing.empty() ? fs::path() : backup, written, existing);
        std::error_code ignored;
        if (restored) { // (not all put back: the marker and the stage stay for the next start, the backup kept)
            if (marked)
                fs::remove(pending, ignored);
            fs::remove_all(stage, ignored);
            // (the earlier import's marker set aside back in its place: the profile as it was before this one - never
            // over a marker still there)
            if (!aside.empty() && fs::symlink_status(pending, ignored).type() == fs::file_type::not_found)
                fs::rename(aside, pending, ignored);
        }
        if (!restored)
            throw Error("Import failed. Restore your previous saves from " + backup.u8string());
        throw;
    }
}
// What a start did with an import the app was stopped in (install's marker)
struct Resumed {
    enum Outcome {
        None,
        Finished,
        Partial,    // (not finished, some of its files in place - `placed` -, the rest the previous saves as they were)
        Failed,     // (not finished, none of its files in place)
        MarkerLeft, // (every file in place, the marker couldn't be removed: the stage kept with it)
        Unknown,    // (a marker this game doesn't finish - the converter's, one that can't be read -: how many of its files
                    // are in place isn't known; left as it is for the player to put right - `backup` the one it names)
        Undone      // (every file in place, but the game's step (Commit) refused it - `detail` what it said -: taken back,
                    // the marker and the stage removed; `restored` false: not every file could be)
    } outcome = None;
    std::string detail; // (Partial, Failed: why. Nothing unchecked was put in place; the marker, the stage and the backup stay)
    size_t placed = 0;
    std::string backup; // (the previous saves' folder, the marker's; "" if it names none)
    std::vector<std::string> files; // (Finished, MarkerLeft, Undone: the import's files)
    bool restored = true;
};
// At the start, before the profile is read: an import cut short (its marker in `destination`) finished
// from its stage, under the profile's import lock - every staged file checked against the marker's size and CRC-32
// first, those already in place too, and each slot it goes into checked to be as the import found it (the backup's
// copy, or none: not a save made since - after a start that couldn't finish it -, which it would replace); then the
// rest put in place, each in one step over the slot, the game's step run (`commit`, under the lock still: refused, the
// import taken back), and the marker and the stage removed. The backup is never touched. One that can't be finished (a
// staged file missing or not the one recorded, a slot saved since) is left as it is; the converter's - no stage named -
// is never acted on
inline Resumed resume(const std::string &destination, const Commit &commit = {}) {
    const fs::path dest = fs::u8path(destination), pending = dest / kPending;
    std::error_code ec;
    if (fs::symlink_status(pending, ec).type() == fs::file_type::not_found)
        return {}; // (no lock file made where there's nothing to finish)
    const ImportLock lock(dest);
    if (!lock.held)
        return {Resumed::Failed, lock.busy ? "another import or recovery is under way in " + dest.u8string()
                                           : (dest / kLock).u8string() + " can't be taken", 0, {}, {}};
    const fs::file_status marker = fs::symlink_status(pending, ec);
    if (marker.type() == fs::file_type::not_found)
        return {}; // (the one that held the lock finished it)
    std::string backupName;
    size_t placed = 0; // (the import's files in place)
    auto failed = [&](const std::string &why) {
        Resumed r{placed ? Resumed::Partial : Resumed::Failed, why, placed, {}, {}};
        if (!backupName.empty()) {
            r.backup = (dest / fs::u8path(backupName)).u8string();
            r.detail += "; the previous saves are in " + r.backup;
        }
        return r;
    };
    try {
        if (ec || !fs::is_regular_file(marker))
            return {Resumed::Unknown, pending.u8string() + " is not a file", 0, {}, {}};
        Json record;
        try {
            const Bytes text = read(pending);
            record = JsonParser(std::string(text.begin(), text.end())).parse();
        } catch (const std::exception &e) {
            return {Resumed::Unknown, pending.u8string() + ": " + e.what(), 0, {}, {}};
        }
        if (record["backup"].kind == Json::String && plainName(record["backup"].s(), "vita-backup-"))
            backupName = record["backup"].s();
        const Json &files = record["files"];
        if (record["stage"].kind != Json::String || !plainName(record["stage"].s(), ".vita-import-") ||
            files.kind != Json::Object || files.object.empty()) {
            // (the converter's - tools/import_vita_save.py's names no stage: it is never replayed here -, told with its
            // backup - the converter's names it in full)
            Resumed r{Resumed::Unknown, pending.u8string() + " names no stage to finish from", 0, {}, {}};
            if (record["backup"].kind == Json::String)
                r.backup = backupName.empty() ? record["backup"].s() : (dest / fs::u8path(backupName)).u8string();
            return r;
        }
        const fs::path stage = dest / fs::u8path(record["stage"].s());
        auto same = [](const fs::path &p, const Bytes &want) { // (a plain file of these bytes)
            std::error_code e;
            if (!fs::is_regular_file(fs::symlink_status(p, e)) || e)
                return false;
            try {
                return read(p) == want;
            } catch (const std::exception &) {
                return false;
            }
        };
        // (a slot as the import found it: none there, or the backup's copy - which it was, if the backup has one; a
        // file there that the backup lacks, or other bytes, is a save made since)
        auto unchanged = [&](const std::string &name) {
            const fs::path live = dest / fs::u8path(name);
            std::error_code e;
            if (fs::symlink_status(live, e).type() == fs::file_type::not_found)
                return true;
            if (backupName.empty())
                return false;
            try {
                return same(live, read(dest / fs::u8path(backupName) / fs::u8path(name)));
            } catch (const std::exception &) {
                return false;
            }
        };
        // (a file's record: its size and CRC-32, false if not valid - a number JSON holds past 2^53 too, as one below 0)
        auto recorded = [](const Json &want, int64_t &size, int64_t &sum) {
            try {
                size = want["size"].n(-1), sum = want["crc32"].n(-1);
            } catch (const std::exception &) {
                return false;
            }
            return size >= 0 && sum >= 0 && sum <= int64_t(UINT32_MAX);
        };
        auto whole = [](const fs::path &p, int64_t size, int64_t sum) { // (a plain file, the size and the CRC-32 recorded)
            std::error_code e;
            if (!fs::is_regular_file(fs::symlink_status(p, e)) || e || fs::file_size(p, e) != uint64_t(size) || e)
                return false;
            try {
                const Bytes b = read(p);
                return b.size() == uint64_t(size) && crc32Of(std::string(b.begin(), b.end())) == uint32_t(sum);
            } catch (const std::exception &) {
                return false;
            }
        };
        std::vector<std::string> staged;
        std::set<std::string> replaced; // (those put over a save: on a take-back, the backup's copy put back)
        std::string problem; // (the first; the rest still looked at, for how many are in place)
        for (const auto &[name, want] : files.object) {
            int64_t size = -1, sum = -1;
            if (!plainName(name) || name == kPending || name == kLock || !recorded(want, size, sum)) {
                problem = problem.empty() ? pending.u8string() + ": an invalid file record" : problem;
                continue;
            }
            // (one not recorded either way is taken as replaced: a take-back never removes it)
            if (want["replaced"].kind != Json::Boolean || want["replaced"].n() != 0)
                replaced.insert(name);
            const fs::path from = stage / fs::u8path(name);
            std::error_code e;
            const bool inStage = fs::symlink_status(from, e).type() != fs::file_type::not_found;
            if (!inStage && whole(dest / fs::u8path(name), size, sum)) // (gone from the stage: put in place before)
                ++placed;
            else if (!inStage || !whole(from, size, sum))
                problem = problem.empty() ? name + ": the staged copy is missing or not the one recorded" : problem;
            else if (!unchanged(name))
                problem = problem.empty() ? name + ": saved since the import began - not replaced" : problem;
            else
                staged.push_back(name);
        }
        // (the files it watches as they were when it began: one changed - or gone, or there now - is told to commit)
        bool savedSince = false;
        for (const auto &[name, want] : record["watch"].object) {
            int64_t size = -1, sum = -1;
            if (!plainName(name) || files.has(name) || name == kPending || name == kLock ||
                (want.kind != Json::Null && !recorded(want, size, sum))) {
                problem = problem.empty() ? pending.u8string() + ": an invalid watched file record" : problem;
                continue;
            }
            const fs::path live = dest / fs::u8path(name);
            std::error_code e;
            const bool gone = fs::symlink_status(live, e).type() == fs::file_type::not_found;
            savedSince = savedSince || (want.kind == Json::Null ? !gone : !whole(live, size, sum));
        }
        if (!problem.empty())
            return failed(problem);
        for (const auto &name : staged) {
            // (one rename over the slot - never removed first: if it fails, the slot keeps the previous save)
            std::error_code e;
            fs::rename(stage / fs::u8path(name), dest / fs::u8path(name), e);
            if (e) // (those put in place so far are the import's own, checked: the next start goes on)
                return failed(name + ": " + e.message());
            ++placed;
        }
        std::vector<std::string> names; // (every one in place)
        for (const auto &file : files.object)
            names.push_back(file.first);
        const std::string backupPath = backupName.empty() ? std::string() : (dest / fs::u8path(backupName)).u8string();
        if (commit) // (the game's step, the marker still there: stopped in it, the next start runs it again)
            if (const std::string why = commit(names, savedSince); !why.empty()) {
                // (refused: every file taken back under the lock still, then the marker and the stage removed - the import
                // over, the player told. One that can't all be taken back is told so - the backup kept: the marker would
                // only have the next start call the rest a half-finished import)
                std::error_code e;
                fs::create_directories(stage, e);
                Resumed r{Resumed::Undone, why, placed, backupPath, names};
                r.restored = takeBack(dest, stage, backupName.empty() ? fs::path() : dest / fs::u8path(backupName), names,
                                      replaced);
                fs::remove(pending, e);
                fs::remove_all(stage, e);
                return r;
            }
        fs::remove(pending, ec);
        if (ec) // (the import done; the stage stays with the marker)
            return {Resumed::MarkerLeft,
                    "every file is in place, but " + pending.u8string() + " can't be removed: " + ec.message(), placed,
                    backupPath, names};
        fs::remove_all(stage, ec);
        return {Resumed::Finished, std::to_string(files.object.size()) + " file(s), " + std::to_string(staged.size()) +
                                       " put in place now, from " + stage.u8string(),
                placed, backupPath, names};
    } catch (const std::exception &e) { // (a path that can't be made, the game's step thrown: left as it is)
        return failed(pending.u8string() + ": " + e.what());
    }
}
} // namespace vitaimport

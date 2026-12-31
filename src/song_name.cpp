#include "spidy/song_name.hpp"
#include <algorithm>
#include <cstring>
#include <iterator>
#include <vector>

namespace spidy {
std::u32string letters(const std::string& text) {
    std::u32string out;
    const auto byte = [&](size_t k) { return static_cast<unsigned char>(text[k]); };
    for (size_t i = 0; i < text.size();) {
        const unsigned char b = byte(i++);
        const size_t more = b >= 0xc0 && b < 0xe0 ? 1 : b >= 0xe0 && b < 0xf0 ? 2 : b >= 0xf0 && b < 0xf8 ? 3 : 0;
        char32_t c = b < 0x80 ? b : 0xfffd;
        if (more && i + more <= text.size()) {
            char32_t whole = b & (0x3fu >> more);
            bool good = true;
            for (size_t k = 0; k < more; ++k) {
                good = good && (byte(i + k) & 0xc0) == 0x80;
                whole = whole << 6 | (byte(i + k) & 0x3fu);
            }
            if (good) {
                c = whole;
                i += more;
            }
        }
        out += c;
    }
    return out;
}
std::string utf8(const std::u32string& text) {
    std::string out;
    for (const char32_t c : text) {
        const auto rest = [&](int shift) { out += static_cast<char>(0x80 | (c >> shift & 0x3f)); };
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xc0 | c >> 6);
            rest(0);
        } else if (c < 0x10000) {
            out += static_cast<char>(0xe0 | c >> 12);
            rest(6);
            rest(0);
        } else {
            out += static_cast<char>(0xf0 | (c >> 18 & 7));
            rest(12);
            rest(6);
            rest(0);
        }
    }
    return out;
}
void fill(char* field, size_t bytes, const std::string& text) {
    size_t n = std::min(text.size(), bytes - 1);
    // Not within a letter.
    while (n && n < text.size() && (static_cast<unsigned char>(text[n]) & 0xc0) == 0x80)
        --n;
    std::memcpy(field, text.data(), n);
    std::memset(field + n, 0, bytes - n);
}

namespace {
bool digit(char c) {
    return c >= '0' && c <= '9';
}
std::string trimmed(const std::string& s) {
    const auto from = s.find_first_not_of(" \t\r\n"), to = s.find_last_not_of(" \t\r\n");
    return from == std::string::npos ? std::string{} : s.substr(from, to - from + 1);
}
// Without a track's number in front: "03 - ", "3. ", "03) ", "03 " - and "99 Luftballons" and "1-800" as they are.
std::string unnumbered(const std::string& s) {
    size_t n = 0;
    while (n < s.size() && digit(s[n]))
        ++n;
    if (!n || n > 3 || n == s.size())
        return s;
    const auto rest = s.find_first_not_of(' ', n);
    if (rest == std::string::npos)
        return s;
    const bool sign = s[rest] == '.' || s[rest] == ')' || s[rest] == '-';
    if (sign ? rest + 1 < s.size() && digit(s[rest + 1]) : s[0] != '0' || rest == n)
        return s;
    const auto after = trimmed(s.substr(sign ? rest + 1 : rest));
    return after.empty() ? s : after;
}
} // namespace

SongName songOfFile(const std::string& fileName) {
    std::string name = fileName;
    if (const auto slash = name.find_last_of("\\/"); slash != std::string::npos)
        name.erase(0, slash + 1);
    if (const auto dot = name.find_last_of('.'); dot != std::string::npos && dot > 0)
        name.erase(dot);
    // Runs of spaces and underscores as one space.
    std::string plain;
    for (const char c : name) {
        const char one = c == '_' ? ' ' : c;
        if (one != ' ' || (!plain.empty() && plain.back() != ' '))
            plain += one;
    }
    plain = unnumbered(trimmed(plain));
    // Its parts, numbers alone left out: "Artist - 03 - Title".
    std::vector<std::string> parts;
    for (size_t from = 0; from <= plain.size();) {
        const auto to = std::min(plain.find(" - ", from), plain.size());
        const auto part = trimmed(plain.substr(from, to - from));
        if (!part.empty() && !(part.size() < 4 && std::all_of(part.begin(), part.end(), digit)))
            parts.push_back(part);
        from = to + 3;
    }
    if (parts.size() < 2)
        return {parts.empty() ? plain : parts[0], {}};
    SongName song{parts[1], parts[0]};
    for (size_t i = 2; i < parts.size(); ++i)
        song.title += " - " + parts[i];
    return song;
}

namespace {
uint32_t big(const unsigned char* p, int bytes) {
    uint32_t v{};
    for (int i = 0; i < bytes; ++i)
        v = v << 8 | p[i];
    return v;
}
// Seven bits a byte, as a tag's sizes are, so that no player takes them for sound.
uint32_t seven(const unsigned char* p) {
    return (p[0] & 127u) << 21 | (p[1] & 127u) << 14 | (p[2] & 127u) << 7 | (p[3] & 127u);
}
std::string narrow(const SongFile& file, std::string text) {
    text.erase(std::find(text.begin(), text.end(), '\0'), text.end());
    if (std::all_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; }))
        return trimmed(text);
    if (file.local)
        return trimmed(file.local(text));
    std::u32string wide;
    for (const char c : text)
        wide += static_cast<unsigned char>(c);
    return trimmed(utf8(wide));
}
std::string utf16(const unsigned char* p, size_t bytes, bool bigEnd) {
    std::u32string wide;
    char32_t first{};
    for (size_t i = 0; i + 1 < bytes; i += 2) {
        const char32_t unit = bigEnd ? p[i] << 8 | p[i + 1] : p[i + 1] << 8 | p[i];
        if (!unit)
            break;
        if (unit >= 0xd800 && unit < 0xdc00)
            first = unit;
        else if (unit >= 0xdc00 && unit < 0xe000)
            wide += first ? 0x10000 + ((first - 0xd800) << 10) + (unit - 0xdc00) : 0xfffd;
        else
            wide += unit;
    }
    return trimmed(utf8(wide));
}
// A text of an ID3 tag: its first byte says how it is written.
std::string id3Text(const SongFile& file, const unsigned char* p, size_t bytes) {
    if (bytes < 2)
        return {};
    const auto how = *p++;
    --bytes;
    if (how == 1 && bytes >= 2) {
        const bool bigEnd = p[0] == 0xfe && p[1] == 0xff, marked = bigEnd || (p[0] == 0xff && p[1] == 0xfe);
        return utf16(p + (marked ? 2 : 0), bytes - (marked ? 2 : 0), bigEnd);
    }
    if (how == 2)
        return utf16(p, bytes, true);
    std::string text(reinterpret_cast<const char*>(p), bytes);
    if (how != 3)
        return narrow(file, text);
    text.erase(std::find(text.begin(), text.end(), '\0'), text.end());
    return trimmed(text);
}
SongName id3(const SongFile& file, const unsigned char (&head)[10]) {
    SongName song;
    const int version = head[3];
    const uint32_t size = std::min(seven(head + 6), 8u << 20);
    std::vector<unsigned char> tag(size);
    if (version < 2 || version > 4 || !size || !file.read(sizeof(head), tag.data(), size))
        return song;
    const auto joined = [](std::vector<unsigned char>& bytes) { // the zeros behind an 0xff taken out again
        size_t to = 0;
        for (size_t i = 0; i < bytes.size(); ++i) {
            bytes[to++] = bytes[i];
            if (bytes[i] == 0xff && i + 1 < bytes.size() && !bytes[i + 1])
                ++i;
        }
        bytes.resize(to);
    };
    const bool stuffed = (head[5] & 0x80) != 0;
    if (stuffed && version < 4)
        joined(tag);
    size_t at = 0;
    if ((head[5] & 0x40) && version > 2 && tag.size() > 4)
        at = version == 3 ? 4ull + big(tag.data(), 4) : seven(tag.data());
    const size_t named = version == 2 ? 3 : 4, begins = version == 2 ? 6 : 10;
    while (at + begins < tag.size() && tag[at]) {
        const unsigned char* frame = &tag[at];
        const size_t bytes = version == 2 ? big(frame + 3, 3) : version == 3 ? big(frame + 4, 4) : seven(frame + 4);
        at += begins;
        if (!bytes || bytes > tag.size() - at)
            break;
        const std::string name(reinterpret_cast<const char*>(frame), named);
        std::string* const into = name == "TIT2" || name == "TT2"   ? &song.title
                                  : name == "TPE1" || name == "TP1" ? &song.artist
                                                                    : nullptr;
        if (into && into->empty()) {
            size_t skip = 0;
            std::vector<unsigned char> own(&tag[at], &tag[at] + bytes);
            if (version == 4) {
                skip = frame[9] & 1 ? 4 : 0; // its length once more
                if (stuffed || (frame[9] & 2))
                    joined(own);
            }
            // Packed or in code: not for us.
            if (version == 2 || !(frame[9] & (version == 3 ? 0xc0 : 0x0c)))
                if (own.size() > skip)
                    *into = id3Text(file, own.data() + skip, own.size() - skip);
        }
        at += bytes;
    }
    return song;
}
// An m4a is boxes in boxes: a size, a name, what is in it. The one of that name between two places.
struct Box {
    uint64_t from{}, to{};
    explicit operator bool() const {
        return to > from;
    }
};
Box box(const SongFile& file, Box in, const char* name) {
    for (int most = 0; in.from + 8 <= in.to && most < 4096; ++most) {
        unsigned char head[16];
        if (!file.read(in.from, head, 8))
            break;
        uint64_t size = big(head, 4), begins = 8;
        if (size == 1) {
            if (!file.read(in.from + 8, head + 8, 8))
                break;
            size = static_cast<uint64_t>(big(head + 8, 4)) << 32 | big(head + 12, 4);
            begins = 16;
        } else if (!size) {
            size = in.to - in.from;
        }
        if (size < begins || size > in.to - in.from)
            break;
        if (!std::memcmp(head + 4, name, 4))
            return {in.from + begins, in.from + size};
        in.from += size;
    }
    return {};
}
std::string m4aText(const SongFile& file, Box list, const char* name) {
    const Box data = box(file, box(file, list, name), "data");
    if (data.to < data.from + 9 || data.to - data.from > 4096)
        return {};
    std::string text(static_cast<size_t>(data.to - data.from - 8), '\0');
    return file.read(data.from + 8, text.data(), text.size()) ? trimmed(text) : std::string{};
}
SongName m4a(const SongFile& file) {
    Box meta = box(file, box(file, box(file, {0, file.size}, "moov"), "udta"), "meta");
    if (!meta)
        return {};
    // Behind four bytes of its own, but not in every file.
    unsigned char first[8]{};
    if (file.read(meta.from, first, 8) && std::memcmp(first + 4, "hdlr", 4))
        meta.from += 4;
    const Box list = box(file, meta, "ilst");
    if (!list)
        return {};
    SongName song{m4aText(file, list, "\xa9nam"), m4aText(file, list, "\xa9" "ART")};
    if (song.artist.empty())
        song.artist = m4aText(file, list, "aART");
    return song;
}
} // namespace

SongName songOfTags(const SongFile& file) {
    SongName song;
    unsigned char head[10]{};
    if (!file.read || !file.read(0, head, sizeof(head)))
        return song;
    if (!std::memcmp(head + 4, "ftyp", 4))
        return m4a(file);
    if (!std::memcmp(head, "ID3", 3))
        song = id3(file, head);
    // The oldest kind, at the end of the file: thirty letters each.
    char last[128]{};
    if (song.title.empty() && file.size > sizeof(last) && file.read(file.size - sizeof(last), last, sizeof(last)) &&
        !std::memcmp(last, "TAG", 3)) {
        song.title = narrow(file, std::string(last + 3, 30));
        if (song.artist.empty())
            song.artist = narrow(file, std::string(last + 33, 30));
    }
    return song;
}

namespace {
// Arabic's letters as they join: the first of a letter's forms (alone, at the end, at the start, in the middle), and
// how many it has. With two it joins only the one before it.
struct Joined {
    char16_t letter, forms;
    uint8_t count;
};
constexpr Joined joinedLetters[] = {
    {0x621, 0xfe80, 1}, {0x622, 0xfe81, 2}, {0x623, 0xfe83, 2}, {0x624, 0xfe85, 2}, {0x625, 0xfe87, 2},
    {0x626, 0xfe89, 4}, {0x627, 0xfe8d, 2}, {0x628, 0xfe8f, 4}, {0x629, 0xfe93, 2}, {0x62a, 0xfe95, 4},
    {0x62b, 0xfe99, 4}, {0x62c, 0xfe9d, 4}, {0x62d, 0xfea1, 4}, {0x62e, 0xfea5, 4}, {0x62f, 0xfea9, 2},
    {0x630, 0xfeab, 2}, {0x631, 0xfead, 2}, {0x632, 0xfeaf, 2}, {0x633, 0xfeb1, 4}, {0x634, 0xfeb5, 4},
    {0x635, 0xfeb9, 4}, {0x636, 0xfebd, 4}, {0x637, 0xfec1, 4}, {0x638, 0xfec5, 4}, {0x639, 0xfec9, 4},
    {0x63a, 0xfecd, 4}, {0x641, 0xfed1, 4}, {0x642, 0xfed5, 4}, {0x643, 0xfed9, 4}, {0x644, 0xfedd, 4},
    {0x645, 0xfee1, 4}, {0x646, 0xfee5, 4}, {0x647, 0xfee9, 4}, {0x648, 0xfeed, 2}, {0x649, 0xfeef, 2},
    {0x64a, 0xfef1, 4}, {0x67e, 0xfb56, 4}, {0x686, 0xfb7a, 4}, {0x698, 0xfb8a, 2}, {0x6a9, 0xfb8e, 4},
    {0x6af, 0xfb92, 4}, {0x6cc, 0xfbfc, 4}};
std::u32string joined(const std::u32string& text) {
    const auto of = [](char32_t c) {
        const auto* at = std::find_if(std::begin(joinedLetters), std::end(joinedLetters),
                                      [&](const Joined& j) { return j.letter == c; });
        return at == std::end(joinedLetters) ? nullptr : at;
    };
    constexpr char32_t tie = 0x640, lam = 0x644;
    std::u32string out;
    bool before{}; // the last letter joins this one
    for (size_t i = 0; i < text.size(); ++i) {
        const char32_t c = text[i], next = i + 1 < text.size() ? text[i + 1] : 0;
        const auto* one = of(c);
        if (!one) {
            before = c == tie;
            out += c;
            continue;
        }
        const char32_t both = c != lam       ? 0
                              : next == 0x622 ? 0xfef5
                              : next == 0x623 ? 0xfef7
                              : next == 0x625 ? 0xfef9
                              : next == 0x627 ? 0xfefb
                                              : 0;
        if (both) { // written as one
            out += both + (before ? 1 : 0);
            before = false;
            ++i;
            continue;
        }
        const auto* other = of(next);
        const bool on = one->count == 4 && (next == tie || (other && other->count > 1));
        const bool from = before && one->count > 1;
        out += one->forms + static_cast<char32_t>(from ? (on ? 3 : 1) : on ? 2 : 0);
        before = one->count == 4;
    }
    return out;
}
bool fromRight(char32_t c) {
    return (c >= 0x590 && c < 0x900) || (c >= 0xfb1d && c < 0xfe00) || (c >= 0xfe70 && c < 0xff00);
}
// Marks on a letter: points and vowel signs, which nobody misses in a song's name.
bool mark(char32_t c) {
    return (c >= 0x591 && c < 0x5be) || c == 0x5bf || (c >= 0x5c1 && c < 0x5c8 && c != 0x5c3 && c != 0x5c6) ||
           (c >= 0x610 && c < 0x61b) || (c >= 0x64b && c < 0x660) || c == 0x670 || (c >= 0x200b && c < 0x2010) ||
           (c >= 0x202a && c < 0x202f);
}
char32_t mirrored(char32_t c) {
    constexpr char32_t pairs[] = U"()[]{}<>\u00ab\u00bb";
    for (size_t i = 0; i + 1 < std::size(pairs); ++i)
        if (pairs[i] == c)
            return pairs[i ^ 1];
    return c;
}
} // namespace

SeenLine asSeen(const std::string& line) {
    SeenLine seen{letters(line)};
    auto& text = seen.letters;
    if (std::none_of(text.begin(), text.end(), fromRight))
        return seen;
    std::erase_if(text, mark);
    text = joined(text);
    // Which way each is read: a letter by what it is; a number from the left, and among words from the left as one of
    // them; signs and spaces as what is on both sides of them, or else as the whole line.
    enum Way : uint8_t { left, right, number, either };
    std::vector<Way> ways;
    for (const char32_t c : text) {
        const bool latin = (c | 32) >= 'a' && (c | 32) <= 'z';
        const bool sign = c < 0x80 ? !latin : c == 0xa0 || c == 0xab || c == 0xbb || (c >= 0x2010 && c < 0x2070);
        const bool figure = (c >= '0' && c <= '9') || (c >= 0x660 && c < 0x66a) || (c >= 0x6f0 && c < 0x6fa);
        ways.push_back(figure ? number : fromRight(c) ? right : sign ? either : left);
    }
    const size_t n = ways.size();
    const auto first = std::find_if(ways.begin(), ways.end(), [](Way w) { return w == left || w == right; });
    const Way whole = first == ways.end() ? left : *first;
    seen.fromRight = whole == right;
    Way last = whole;
    for (Way& w : ways)
        if (w == left || w == right)
            last = w;
        else if (w == number && last == left)
            w = left;
    for (size_t i = 1; i + 1 < n; ++i) // "24.5", "12:30"
        if (ways[i] == either && ways[i - 1] == number && ways[i + 1] == number && text[i] != ' ')
            ways[i] = number;
    // A pair of brackets is the line's, unless what is before it and in it goes the other way.
    Way behind = whole;
    for (size_t i = 0; i < n; ++i) {
        const char32_t closing = mirrored(text[i]);
        const size_t end = ways[i] == either && closing > text[i] ? text.find(closing, i + 1) : text.npos;
        if (end != text.npos) {
            const bool own = std::any_of(ways.begin() + i, ways.begin() + end,
                                         [&](Way w) { return w != either && (w == left) == (whole == left); });
            ways[i] = ways[end] = own ? whole : behind;
        }
        if (ways[i] != either)
            behind = ways[i] == left ? left : right;
    }
    for (size_t i = 0; i < n;) {
        size_t to = i;
        while (to < n && ways[to] == either)
            ++to;
        if (to == i) {
            ++i;
            continue;
        }
        const Way before = !i ? whole : ways[i - 1] == left ? left : right;
        const Way after = to == n ? whole : ways[to] == left ? left : right;
        for (; i < to; ++i)
            ways[i] = before == after ? before : whole;
    }
    // How deep it lies: a line from the right (1) in one from the left, and what is from the left (2) in that.
    const auto depth = [&](size_t i) { return ways[i] == right ? 1 : ways[i] == number || whole == right ? 2 : 0; };
    for (size_t i = 0; i < n; ++i)
        if (ways[i] == right)
            text[i] = mirrored(text[i]);
    // The deepest turned round first, and then with all about it.
    for (int level = 2; level >= 1; --level)
        for (size_t i = 0; i < n;) {
            size_t to = i;
            while (to < n && depth(to) >= level)
                ++to;
            std::reverse(text.begin() + i, text.begin() + to);
            i = std::max(to, i + 1);
        }
    return seen;
}
} // namespace spidy

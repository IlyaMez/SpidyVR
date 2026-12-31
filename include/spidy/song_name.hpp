#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

// What the phone (phone.hpp) calls a song, and its letters in the order they are painted. All UTF-8.
namespace spidy {
struct SongName {
    std::string title, artist;
};
// By its file's name: "Artist - Title", without the folder, the extension and a track's number in front, an underscore
// as a space.
SongName songOfFile(const std::string& fileName);
// By what the file says of itself, an mp3's ID3 tag or an m4a's: either is empty where it says nothing.
struct SongFile {
    uint64_t size{};
    // `bytes` of the file from `at` on; false past its end.
    std::function<bool(uint64_t at, void* to, size_t bytes)> read;
    // A tag's text of no said alphabet, which is the PC's own: as UTF-8. Without it, as Latin-1.
    std::function<std::string(const std::string&)> local;
};
SongName songOfTags(const SongFile& file);
// A line's letters from the left to the right as they are seen: Hebrew and Arabic, which are read from the right, the
// other way round with the numbers and the foreign words in them left as they are, and Arabic's letters joined.
struct SeenLine {
    std::u32string letters;
    bool fromRight{}; // the line as a whole: its beginning is at the right
};
SeenLine asSeen(const std::string& line);
// The letters of UTF-8 text; a byte that begins none is U+FFFD.
std::u32string letters(const std::string& text);
std::string utf8(const std::u32string& letters);
// `text` into a field of `bytes`, cut behind a whole letter where it is too long, and ended.
void fill(char* field, size_t bytes, const std::string& text);
template <size_t bytes> void fill(char (&field)[bytes], const std::string& text) {
    fill(field, bytes, text);
}
} // namespace spidy

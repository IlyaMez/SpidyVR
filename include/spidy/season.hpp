#pragma once
// The time of the year Spidy dresses up for, by the PC's own date: the launcher's Christmas look
// (apps/launcher/christmas.hpp) and the Santa hat of the main menu's Spider-Man (title_costume.hpp).
#include <optional>
#include <string_view>
#include <utility>

namespace spidy::season {

struct Date {
    int year{}, month{}, day{}; // month 1-12, day 1-31
    friend constexpr bool operator==(const Date&, const Date&) = default;
};

// From December 1 to January 6, the twelfth day after Christmas Day.
constexpr bool christmas(Date date) {
    return date.month == 12 || (date.month == 1 && date.day <= 6);
}

// What the launcher wishes the player in that time: the New Year's from the day after Boxing Day on.
constexpr const char* greeting(Date date) {
    return date.month == 12 && date.day <= 26 ? "Merry Christmas, neighbor!" : "Happy New Year, neighbor!";
}

// "2026-12-24" (a day set by hand, to see another one's look); nothing when that is no day of the calendar.
constexpr std::optional<Date> parse(std::string_view text) {
    if (text.size() != 10 || text[4] != '-' || text[7] != '-')
        return std::nullopt;
    int parts[3]{};
    constexpr std::pair<int, int> places[] = {{0, 4}, {5, 7}, {8, 10}};
    for (int i = 0; i < 3; ++i)
        for (int at = places[i].first; at < places[i].second; ++at) {
            if (text[at] < '0' || text[at] > '9')
                return std::nullopt;
            parts[i] = parts[i] * 10 + (text[at] - '0');
        }
    const auto [year, month, day] = parts;
    if (month < 1 || month > 12)
        return std::nullopt;
    constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    if (day < 1 || day > days[month - 1] + (month == 2 && leap ? 1 : 0))
        return std::nullopt;
    return Date{year, month, day};
}

} // namespace spidy::season

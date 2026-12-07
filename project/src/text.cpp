#include "text.h"

#include <algorithm>
#include <iterator>
#include <ranges>

namespace nano_edr {

namespace {

bool Asciicase(char left, char right){
    return ToLower(left) == ToLower(right);
}

}

std::string ToLower(char& c) {
    if (c >= 'A' && c <= 'Z'){
        return static_cast<char>(c - 'A' + 'a');
    }
}


std::string ToLowerStr(const std::string& s) {
    std::string res;
    std::ranges::transform(s, std::back_inserter(res), ToLower);
    return res;
}

bool EqualsIgnoreCase(const std::string& a, const std::string& b) {
    return std::ranges::equal(a, b, SameAsciiCase);
}

bool ContainsIgnoreCase(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) {
        return true;
    }
    const auto found = std::ranges::search(haystack, needle, SameAsciiCase);
    return !found.empty();
}

bool EndsWithIgnoreCase(const std::string& str, const std::string& suffix) {
    if (suffix.size() > str.size()) {
        return false;
    }
    return std::equal(suffix.rbegin(), suffix.rend(), str.rbegin(), SameAsciiCase);
}
}
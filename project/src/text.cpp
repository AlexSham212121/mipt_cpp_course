#include "text.h"

#include <algorithm>
#include <iterator>
#include <string>

namespace nano_edr {

namespace {

bool SameNoCase(char left, char right) {
    return ToLower(left) == ToLower(right);
}

}

char ToLower(char c) {
    if (c >= 'A' && c <= 'Z') {
        return static_cast<char>(c - 'A' + 'a');
    }
    return c;
}

std::string ToLowerStr(const std::string& s) {
    std::string res = s;
    for (char& c : res) {
        c = ToLower(c);
    }
    return res;
}

bool EqualsIgnoreCase(const std::string& a, const std::string& b) {
    return std::ranges::equal(a, b, SameNoCase);
}

bool ContainsIgnoreCase(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) {
        return true;
    }
    return !std::ranges::search(haystack, needle, SameNoCase).empty();
}

bool EndsWithIgnoreCase(const std::string& str, const std::string& suffix) {
    if (suffix.size() > str.size()) {
        return false;
    }
    return std::equal(suffix.rbegin(), suffix.rend(), str.rbegin(), SameNoCase);
}

}
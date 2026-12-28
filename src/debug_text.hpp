#pragma once
#include <string>
#include <string_view>
#include <sstream>
#include <iomanip>
#include <stdexcept>

namespace tessel::detail {
inline std::string quote(std::string_view s) {
    std::string out = "\"";
    constexpr auto hex = "0123456789abcdef";
    for (unsigned char c : s) {
        if (c=='"' || c=='\\') { out+='\\'; out+=char(c); }
        else if (c<32 || c=='<' || c=='>' || c=='&') {
            out+="\\u00";
            out+=hex[c>>4];
            out+=hex[c&15];
        } else out+=char(c);
    }
    return out+'"';
}
// Keep writers and readers in sync. Fields can include newlines and UTF-8.
inline constexpr std::size_t maxFieldSize=16*1024*1024;
inline std::string field(std::string_view v) {
    if (v.size()>maxFieldSize) throw std::invalid_argument("recording field too large");
    return std::to_string(v.size())+":"+std::string(v);
}
inline std::string readField(std::istream& stream) {
    std::size_t n;
    if (!(stream>>n) || n>maxFieldSize || stream.get()!=':') throw std::invalid_argument("invalid recording field");
    std::string data(n,' ');
    if (!stream.read(data.data(),n)) throw std::invalid_argument("truncated recording");
    return data;
}
inline std::ostringstream output() {
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s<<std::setprecision(17);
    return s;
}
}

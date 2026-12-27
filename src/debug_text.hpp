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
// Length-delimited fields allow spaces, newlines and arbitrary UTF-8 keys.
inline std::string field(std::string_view v) { return std::to_string(v.size())+":"+std::string(v); }
inline std::string readField(std::istream& stream) {
    std::size_t n;
    if (!(stream>>n) || n>16*1024*1024 || stream.get()!=':') throw std::invalid_argument("invalid recording field");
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

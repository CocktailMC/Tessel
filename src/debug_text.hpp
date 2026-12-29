#pragma once
#include <string>
#include <string_view>
#include <sstream>
#include <iomanip>
#include <stdexcept>

namespace tessel::detail {
// Keep writers and readers in sync. Fields can include newlines and UTF-8.
inline constexpr std::size_t maxFieldSize=16*1024*1024;
inline constexpr std::size_t maxTapeSize=64*1024*1024;
struct RecordingLimit : std::invalid_argument {
    explicit RecordingLimit(std::size_t limit=maxFieldSize)
        : std::invalid_argument(limit==maxFieldSize ? "recording field too large" : "recording too large") {}
};

// Each JSON document is a single tape field. Account for escapes before
// copying large values. Standalone inspection has no tape budget.
struct JsonQuote {
    const std::ostringstream& stream;
    std::size_t limit;
    static bool unicodeEscape(unsigned char c) {
        return c<32 || c=='<' || c=='>' || c=='&';
    }
    std::string operator()(std::string_view s) const {
        auto used=stream.view().size();
        if (used>limit || limit-used<2 || s.size()>limit-used-2) throw RecordingLimit{};
        auto remaining=limit-used-2;
        auto length=s.size();
        if (length>remaining/6) {
            for (unsigned char c:s) {
                if (unicodeEscape(c)) length+=5;
                else if (c=='"' || c=='\\') ++length;
                if (length>remaining) throw RecordingLimit{};
            }
        }
        std::string out;
        out.reserve(length+2);
        out+='"';
        constexpr auto hex = "0123456789abcdef";
        for (unsigned char c:s) {
            if (c=='"' || c=='\\') { out+='\\'; out+=char(c); }
            else if (unicodeEscape(c)) {
                out+="\\u00";
                out+=hex[c>>4];
                out+=hex[c&15];
            } else out+=char(c);
        }
        out+='"';
        return out;
    }
};
inline void appendField(std::string& out,std::string_view v,std::size_t limit=maxTapeSize) {
    if (v.size()>maxFieldSize) throw RecordingLimit{};
    auto length=std::to_string(v.size());
    if (out.size()>limit || v.size()+length.size()+2>limit-out.size()) throw RecordingLimit{limit};
    out+=' ';
    out+=length;
    out+=':';
    out+=v;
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

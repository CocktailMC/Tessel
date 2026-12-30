#pragma once
#include <string>
#include <string_view>
#include <sstream>
#include <streambuf>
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

struct JsonQuote { std::string_view text; };

// Use the same serializer for inspection, recording and replay. Only the first
// two need to retain the output. During replay the expected bytes stay borrowed.
class JsonOutput final : private std::streambuf {
    char block[4096];
    std::string* result;
    std::string_view expected;
    std::size_t budget;
    const std::size_t outputLimit;
    bool equal=true;
    std::ostream out{this};

    JsonOutput(std::string* result,std::string_view expected,std::size_t limit)
        : result(result),expected(expected),budget(limit),
          outputLimit(limit==std::string::npos ? std::string::npos : maxTapeSize) {
        setp(block,block+sizeof block);
        out.exceptions(std::ios::badbit|std::ios::failbit);
        out.imbue(std::locale::classic());
        out<<std::setprecision(17);
    }
    std::size_t pending() const { return std::size_t(pptr()-pbase()); }
    void drain() {
        std::string_view bytes(pbase(),pending());
        if (bytes.size()>budget) throw RecordingLimit{};
        budget-=bytes.size();
        if (result) {
            if (result->size()>outputLimit-bytes.size()) throw RecordingLimit{outputLimit};
            result->append(bytes);
        } else if (equal) {
            equal=expected.starts_with(bytes);
            if (equal) expected.remove_prefix(bytes.size());
        }
        setp(block,block+sizeof block);
    }
    int_type overflow(int_type c) override {
        drain();
        if (!traits_type::eq_int_type(c,traits_type::eof())) sputc(traits_type::to_char_type(c));
        return traits_type::not_eof(c);
    }
    static bool unicodeEscape(unsigned char c) {
        return c<32 || c=='<' || c=='>' || c=='&';
    }
    // Reject oversized labels before allocating their escaped representation.
    // Replay only needs the raw lower bound. drain() checks all emitted bytes.
    void checkSize(std::string_view s) const {
        if (pending()>budget || budget-pending()<2) throw RecordingLimit{};
        auto remaining=budget-pending()-2;
        auto length=s.size();
        if (length>remaining) throw RecordingLimit{};
        if (result && length>remaining/6) {
            for (unsigned char c:s) {
                if (unicodeEscape(c)) length+=5;
                else if (c=='"' || c=='\\') ++length;
                if (length>remaining) throw RecordingLimit{};
            }
        }
    }
public:
    static void append(std::string& result,auto emit,std::size_t limit=std::string::npos) {
        JsonOutput sink(&result,{},limit);
        emit(sink);
        sink.drain();
    }
    static bool matches(std::string_view expected,auto emit) {
        JsonOutput sink(nullptr,expected,maxFieldSize);
        emit(sink);
        sink.drain();
        return sink.equal && sink.expected.empty();
    }
    JsonOutput& operator<<(const auto& value) {
        out<<value;
        return *this;
    }
    JsonOutput& operator<<(JsonQuote value) {
        checkSize(value.text);
        sputc('"');
        constexpr auto hex="0123456789abcdef";
        for (unsigned char c:value.text) {
            if (c=='"' || c=='\\') { sputc('\\'); sputc(char(c)); }
            else if (unicodeEscape(c)) {
                const char escape[]={'\\','u','0','0',hex[c>>4],hex[c&15]};
                sputn(escape,sizeof escape);
            } else sputc(char(c));
        }
        sputc('"');
        return *this;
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
inline void appendJsonField(std::string& out,auto emit) {
    // The caller owns rollback. Write directly into the tape, then insert
    // the decimal byte count before the colon without staging a second copy.
    out+=" :";
    auto start=out.size();
    JsonOutput::append(out,emit,maxFieldSize);
    auto length=std::to_string(out.size()-start);
    if (out.size()>maxTapeSize-length.size()) throw RecordingLimit{maxTapeSize};
    out.insert(start-1,length);
}
inline std::ostringstream output() {
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s<<std::setprecision(17);
    return s;
}
}

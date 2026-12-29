#pragma once
#include <string_view>

namespace tessel::detail {
// The caller has already validated a non-empty UTF-8 string.
inline std::string_view lastScalarBytes(std::string_view bytes) {
    auto i=bytes.size()-1;
    while (i && (static_cast<unsigned char>(bytes[i])&0xc0)==0x80) --i;
    return bytes.substr(i);
}
// Consume one scalar. Layout replaces malformed input, editors also check validity.
inline char32_t nextScalar(std::string_view& bytes, bool* valid=nullptr) {
    auto invalid=[&]() -> char32_t { if (valid) *valid=false; return 0xfffd; };
    unsigned char lead=bytes.front();
    bytes.remove_prefix(1);
    if (lead<128) return lead;
    if (lead<0xc2 || lead>0xf4) return invalid();
    int n=lead<0xe0 ? 1 : lead<0xf0 ? 2 : 3;
    char32_t cp=lead & (0x7f >> (n+1));
    for (int i=0; i<n; ++i) {
        if (bytes.empty()) return invalid();
        unsigned char b=bytes.front();
        if ((b&0xc0)!=0x80) return invalid();
        bytes.remove_prefix(1);
        cp=(cp<<6)|(b&63);
    }
    if ((n==2 && cp<0x800) || (n==3 && cp<0x10000) ||
        cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff)) return invalid();
    return cp;
}
}

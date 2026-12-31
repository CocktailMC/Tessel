#pragma once
#include <bit>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace tessel::detail {
inline bool singleLineScalar(char32_t cp) {
    return cp>=32 && (cp<127 || cp>159) && cp!=0x2028 && cp!=0x2029 && cp!=0xfffe && cp!=0xffff;
}
inline bool continuationByte(char byte) {
    return (static_cast<unsigned char>(byte)&0xc0)==0x80;
}
// Eight available bytes of validated UTF-8, possibly unaligned or split
// across scalars. A continuation has top bits 10 in either byte order.
inline int scalarStartsIn8(const char* bytes) {
    std::uint64_t word;
    std::memcpy(&word,bytes,8);
    auto continuations=word & ~(word<<1) & 0x8080808080808080ULL;
    return 8-std::popcount(continuations);
}
// Last candidate in a non-empty string. An unvalidated suffix can contain
// stray continuation bytes, so never look back more than four bytes.
inline std::string_view lastScalarBytes(std::string_view bytes) {
    auto i=bytes.size()-1;
    while (i && bytes.size()-i<4 && continuationByte(bytes[i])) --i;
    return bytes.substr(i);
}
// Consume one scalar. Layout replaces malformed input, editors also check validity.
inline char32_t nextScalar(std::string_view& bytes, bool* valid=nullptr) {
    auto invalid=[&]() -> char32_t { if (valid) *valid=false; return 0xfffd; };
    unsigned char lead=bytes.front();
    bytes.remove_prefix(1);
    if (lead<128) return lead;
    if (lead<0xc2 || lead>0xf4) return invalid();
    // Keep the next lead byte available when a continuation is missing.
    auto continuation=[&](char32_t& cp) {
        if (bytes.empty()) return false;
        unsigned char b=bytes.front();
        if ((b&0xc0)!=0x80) return false;
        bytes.remove_prefix(1);
        cp=(cp<<6)|(b&63);
        return true;
    };
    if (lead<0xe0) {
        char32_t cp=lead&31;
        return continuation(cp) ? cp : invalid();
    }
    if (lead<0xf0) {
        char32_t cp=lead&15;
        if (!continuation(cp) || !continuation(cp) || cp<0x800 || (cp>=0xd800 && cp<=0xdfff))
            return invalid();
        return cp;
    }
    char32_t cp=lead&7;
    if (!continuation(cp) || !continuation(cp) || !continuation(cp) || cp<0x10000 || cp>0x10ffff)
        return invalid();
    return cp;
}
}

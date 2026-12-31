#include "two_way.hpp"
#include <algorithm>

namespace tessel::detail {
// Compare the current maximal suffix at i with a challenger at j.
// k bytes agree. Jump over whole repeats of the current period.
TwoWaySearch::Factor TwoWaySearch::maximalSuffix(std::string_view s,bool reverse) {
    std::size_t i=0, j=1, k=0, period=1;
    while (k<s.size()-j) {
        unsigned char a=s[i+k], b=s[j+k];
        if (a==b) {
            if (++k==period) {
                j+=period;
                k=0;
            }
        } else if (reverse ? a<b : a>b) {
            j+=k+1;
            k=0;
            period=j-i;
        } else {
            i=j;
            ++j;
            k=0;
            period=1;
        }
    }
    return {i,period};
}

TwoWaySearch::TwoWaySearch(std::string_view query):pattern(query),factor{0,1} {
    if (query.empty()) return;
    // The later of the maximal suffixes under opposite byte orders
    // gives a critical cut. Check if its period extends to the left.
    auto a=maximalSuffix(query,false), b=maximalSuffix(query,true);
    factor=a.cut>b.cut ? a : b;
    auto [cut,period]=factor;
    if (query.substr(0,cut)==query.substr(period,cut))
        overlap=query.size()-period;
    else
        factor.period=std::max(cut,query.size()-cut+1);
}

bool TwoWaySearch::contains(std::string_view text) const {
    auto [cut,period]=factor;
    std::size_t known=0;
    while (text.size()>=pattern.size()) {
        // Check the right side forwards. A mismatch rules out every
        // intervening start up to and including this displacement.
        auto right=std::max(cut,known);
        while (right<pattern.size() && pattern[right]==text[right]) ++right;
        if (right<pattern.size()) {
            if (right==cut) {
                // A one-byte shift can skip directly to the next
                // occurrence of the first byte of the right side.
                auto next=text.find(pattern[cut],cut+1);
                if (next==text.npos) return false;
                text.remove_prefix(next-cut);
            } else text.remove_prefix(right-cut+1);
            known=0;
            continue;
        }
        // Check the left side backwards. After a period shift the
        // overlapping prefix is already known, even for "ababab...".
        auto left=cut;
        while (left>known && pattern[left-1]==text[left-1]) --left;
        if (left<=known) return true;
        text.remove_prefix(period);
        known=overlap;
    }
    return false;
}
}

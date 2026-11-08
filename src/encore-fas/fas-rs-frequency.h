// Copyright 2026 Pixel adaptation contributors. Apache-2.0.
#pragma once
#include <algorithm>
#include <vector>
inline long pixel_quantize_floor(std::vector<long> choices, long requested, long ceiling) {
    choices.erase(std::remove_if(choices.begin(), choices.end(), [ceiling](long f) { return f <= 0 || f > ceiling; }), choices.end());
    if (choices.empty()) return 0;
    std::sort(choices.begin(), choices.end());
    auto at = std::lower_bound(choices.begin(), choices.end(), requested);
    return at == choices.end() ? choices.back() : *at;
}
inline int pixel_frequency_boost_level(long requested, long baseline, long maximum) {
    if (requested <= baseline || maximum <= baseline) return 0;
    long step = (maximum - baseline) / 3;
    if (step <= 0) step = 1;
    if (requested >= maximum) return 3;
    if (requested >= baseline + 2 * step) return 2;
    if (requested >= baseline + step) return 1;
    return 0;
}

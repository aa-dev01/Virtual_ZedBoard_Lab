#include "bench/3d/hud_layout.hpp"

#include <array>

namespace vzlab::bench::d3d {

bool HudRegionAllocator::overlaps_reserved(const HudRect& r) const noexcept {
    for (const HudRect& f : reserved_) if (r.overlaps(f)) return true;
    return false;
}

std::optional<HudRect> HudRegionAllocator::place_card(
    float w, float h, const HudPoint& anchor, const HudPoint& cursor, float elbow) const noexcept {
    if (!(w > 0.0f) || !(h > 0.0f)) return std::nullopt;
    const HudRect area{bounds_.x0 + margin_, bounds_.y0 + margin_, bounds_.x1 - margin_, bounds_.y1 - margin_};
    if (area.width() < w || area.height() < h) return std::nullopt;

    std::optional<HudRect> best;
    float best_score = 1e30f;
    auto consider = [&](const HudRect& r, float penalty) noexcept {
        if (overlaps_reserved(r) || r.inflated(7.0f).contains(cursor.x, cursor.y) || r.inflated(7.0f).contains(anchor.x, anchor.y)) return;
        const float cx = (r.x0 + r.x1) * 0.5f, cy = (r.y0 + r.y1) * 0.5f;
        const float adx = cx - anchor.x, ady = cy - anchor.y, cdx = cx - cursor.x, cdy = cy - cursor.y;
        const float score = (adx * adx + ady * ady) + penalty - 0.25f * (cdx * cdx + cdy * cdy);
        if (score < best_score) { best_score = score; best = r; }
    };

    for (const auto& d : std::array<std::array<float, 2>, 4>{{{1.f, -1.f}, {1.f, 1.f}, {-1.f, -1.f}, {-1.f, 1.f}}}) {
        const float x = std::clamp((d[0] > 0.0f) ? (anchor.x + elbow) : (anchor.x - elbow - w), area.x0, std::max(area.x0, area.x1 - w));
        const float y = std::clamp((d[1] > 0.0f) ? (anchor.y + elbow * 0.5f) : (anchor.y - elbow * 0.5f - h), area.y0, std::max(area.y0, area.y1 - h));
        consider(HudRect::from_size(x, y, w, h), 0.0f);
    }
    if (best.has_value()) return best;

    for (int iy = 0; iy <= 12; ++iy)
        for (int ix = 0; ix <= 12; ++ix)
            consider(HudRect::from_size(area.x0 + (area.width() - w) * (ix / 12.0f), area.y0 + (area.height() - h) * (iy / 12.0f), w, h), 1e6f);
    return best;
}

} // namespace vzlab::bench::d3d

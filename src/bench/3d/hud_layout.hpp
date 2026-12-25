#pragma once

#include <algorithm>
#include <optional>
#include <vector>

namespace vzlab::bench::d3d {

struct HudRect {
    float x0{0.0f}, y0{0.0f}, x1{0.0f}, y1{0.0f};
    constexpr float width() const noexcept { return x1 - x0; }
    constexpr float height() const noexcept { return y1 - y0; }
    constexpr bool empty() const noexcept { return !(x1 > x0) || !(y1 > y0); }
    constexpr bool overlaps(const HudRect& o) const noexcept { return x0 < o.x1 && o.x0 < x1 && y0 < o.y1 && o.y0 < y1; }
    constexpr bool contains(float px, float py) const noexcept { return px >= x0 && px <= x1 && py >= y0 && py <= y1; }
    constexpr HudRect inflated(float d) const noexcept { return {x0 - d, y0 - d, x1 + d, y1 + d}; }
    static constexpr HudRect from_size(float x, float y, float w, float h) noexcept { return {x, y, x + w, y + h}; }
};

struct HudPoint { float x{0.0f}, y{0.0f}; };

class HudRegionAllocator {
public:
    explicit HudRegionAllocator(const HudRect& bounds, float margin = 10.0f) noexcept
        : bounds_(bounds), margin_(std::max(0.0f, margin)) {}

    const HudRect& bounds() const noexcept { return bounds_; }
    const std::vector<HudRect>& reserved() const noexcept { return reserved_; }
    void reserve(const HudRect& r) { if (!r.empty()) reserved_.push_back(r); }
    bool overlaps_reserved(const HudRect& r) const noexcept;
    std::optional<HudRect> place_card(
        float w, float h, const HudPoint& anchor, const HudPoint& cursor, float elbow = 44.0f) const noexcept;

private:
    HudRect bounds_{};
    float margin_{10.0f};
    std::vector<HudRect> reserved_{};
};

} // namespace vzlab::bench::d3d

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

namespace vzlab::bench::d3d {

// Viewport HUD placement (pure, GL/ImGui-free so it is unit-tested headlessly).
//
// Z-order contract for apps/bench3d (see tests `bench3d.overlay-zorder`):
//   L5 tooltip            one at a time, delayed, anchored to the item, never over a popup
//   L4 popovers           menus / combos / context menus / palette
//   L3 docked chrome      top bar, deck, drawers
//   L2 viewport HUD       ONE "##ViewportHUD" window right after "##Viewport3D" (camera dock,
//                         hover card, selection badge, hint chip, telemetry, toast, rim pulse)
//   L1 annotations        AR labels in the "##Viewport3D" draw list
//   L0 canvas             3D image
// GetForegroundDrawList() is banned in apps/bench3d: ImGui paints it above every popup.
//
// Fixed HUD elements reserve their rect first; the hover card is placed last into free space.

struct HudRect {
    float x0{0.0f};
    float y0{0.0f};
    float x1{0.0f};
    float y1{0.0f};

    constexpr float width() const noexcept { return x1 - x0; }
    constexpr float height() const noexcept { return y1 - y0; }
    constexpr bool empty() const noexcept { return !(x1 > x0) || !(y1 > y0); }
    constexpr bool overlaps(const HudRect& o) const noexcept {
        return x0 < o.x1 && o.x0 < x1 && y0 < o.y1 && o.y0 < y1;
    }
    constexpr bool contains(float px, float py) const noexcept {
        return px >= x0 && px <= x1 && py >= y0 && py <= y1;
    }
    constexpr HudRect inflated(float d) const noexcept { return {x0 - d, y0 - d, x1 + d, y1 + d}; }
    static constexpr HudRect from_size(float x, float y, float w, float h) noexcept {
        return {x, y, x + w, y + h};
    }
};

struct HudPoint {
    float x{0.0f};
    float y{0.0f};
};

class HudRegionAllocator {
public:
    // `bounds` = the viewport area the HUD may use (the safe viewport); `margin` keeps cards off
    // the edges.
    explicit HudRegionAllocator(const HudRect& bounds, float margin = 10.0f) noexcept
        : bounds_(bounds), margin_(std::max(0.0f, margin)) {}

    const HudRect& bounds() const noexcept { return bounds_; }
    const std::vector<HudRect>& reserved() const noexcept { return reserved_; }

    // Reserve a fixed HUD rect (camera dock, toast / hint, telemetry...). Empty rects are ignored.
    void reserve(const HudRect& r) {
        if (!r.empty()) {
            reserved_.push_back(r);
        }
    }

    bool overlaps_reserved(const HudRect& r) const noexcept {
        for (const HudRect& f : reserved_) {
            if (r.overlaps(f)) {
                return true;
            }
        }
        return false;
    }

    // Place a w x h card for a part anchored at `anchor` while the cursor sits at `cursor`. The
    // result never overlaps a reserved rect, never covers the anchor or the cursor, and stays
    // inside the bounds. Candidates hug the anchor (right/left x above/below, like a leader
    // elbow); when none is free the largest free spot on a coarse grid is used. nullopt = no room.
    std::optional<HudRect> place_card(
        float w,
        float h,
        const HudPoint& anchor,
        const HudPoint& cursor,
        float elbow = 44.0f) const noexcept {
        if (!(w > 0.0f) || !(h > 0.0f)) {
            return std::nullopt;
        }
        const HudRect area{bounds_.x0 + margin_, bounds_.y0 + margin_, bounds_.x1 - margin_, bounds_.y1 - margin_};
        if (area.width() < w || area.height() < h) {
            return std::nullopt;
        }
        const float keep_out = 14.0f; // radius kept clear around the cursor and the anchor dot

        auto acceptable = [&](const HudRect& r) noexcept {
            return !overlaps_reserved(r) &&
                   !r.inflated(keep_out * 0.5f).contains(cursor.x, cursor.y) &&
                   !r.inflated(keep_out * 0.5f).contains(anchor.x, anchor.y);
        };
        auto clamp_to_area = [&](float x, float y) noexcept {
            const float cx = std::clamp(x, area.x0, std::max(area.x0, area.x1 - w));
            const float cy = std::clamp(y, area.y0, std::max(area.y0, area.y1 - h));
            return HudRect::from_size(cx, cy, w, h);
        };
        auto dist2 = [&](const HudRect& r) noexcept {
            const float dx = (r.x0 + r.x1) * 0.5f - anchor.x;
            const float dy = (r.y0 + r.y1) * 0.5f - anchor.y;
            return dx * dx + dy * dy;
        };

        std::optional<HudRect> best;
        float best_score = 1e30f;
        auto consider = [&](const HudRect& r, float penalty) noexcept {
            if (!acceptable(r)) {
                return;
            }
            // Prefer cards near the anchor but away from the cursor.
            const float cdx = (r.x0 + r.x1) * 0.5f - cursor.x;
            const float cdy = (r.y0 + r.y1) * 0.5f - cursor.y;
            const float score = dist2(r) + penalty - 0.25f * (cdx * cdx + cdy * cdy);
            if (score < best_score) {
                best_score = score;
                best = r;
            }
        };

        // 1. Leader-elbow candidates around the anchor (right/left, above/below).
        const std::array<std::array<float, 2>, 4> dirs{{{1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, -1.0f}, {-1.0f, 1.0f}}};
        for (const auto& d : dirs) {
            const float x = (d[0] > 0.0f) ? anchor.x + elbow : anchor.x - elbow - w;
            const float y = (d[1] > 0.0f) ? anchor.y + elbow * 0.5f : anchor.y - elbow * 0.5f - h;
            consider(clamp_to_area(x, y), 0.0f);
        }
        if (best.has_value()) {
            return best;
        }

        // 2. Coarse grid over the free area (largest free region wins; ties -> nearest the anchor).
        constexpr int kSteps = 12;
        for (int iy = 0; iy <= kSteps; ++iy) {
            for (int ix = 0; ix <= kSteps; ++ix) {
                const float x = area.x0 + (area.width() - w) * static_cast<float>(ix) / static_cast<float>(kSteps);
                const float y = area.y0 + (area.height() - h) * static_cast<float>(iy) / static_cast<float>(kSteps);
                consider(HudRect::from_size(x, y, w, h), 1.0e6f);
            }
        }
        return best;
    }

private:
    HudRect bounds_{};
    float margin_{10.0f};
    std::vector<HudRect> reserved_{};
};

} // namespace vzlab::bench::d3d

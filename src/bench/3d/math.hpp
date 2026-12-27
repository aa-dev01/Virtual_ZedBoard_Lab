#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace vzlab::bench::d3d {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kDegToRad = kPi / 180.0f;
inline constexpr float kRadToDeg = 180.0f / kPi;

struct Vec2 {
    float x{}, y{};
    constexpr Vec2 operator+(const Vec2& o) const noexcept { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(const Vec2& o) const noexcept { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(float s) const noexcept { return {x * s, y * s}; }
    constexpr Vec2 operator/(float s) const noexcept { return {x / s, y / s}; }
    constexpr Vec2 operator-() const noexcept { return {-x, -y}; }
};
inline constexpr Vec2 operator*(float s, const Vec2& v) noexcept { return {v.x * s, v.y * s}; }
inline constexpr float dot(const Vec2& a, const Vec2& b) noexcept { return a.x * b.x + a.y * b.y; }

struct Vec3 {
    float x{}, y{}, z{};
    constexpr Vec3 operator+(const Vec3& o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(const Vec3& o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator*(float s) const noexcept { return {x * s, y * s, z * s}; }
    constexpr Vec3 operator/(float s) const noexcept { return {x / s, y / s, z / s}; }
    constexpr Vec3 operator-() const noexcept { return {-x, -y, -z}; }
    constexpr Vec3& operator+=(const Vec3& o) noexcept { x += o.x; y += o.y; z += o.z; return *this; }
    constexpr Vec3& operator-=(const Vec3& o) noexcept { x -= o.x; y -= o.y; z -= o.z; return *this; }
    constexpr Vec3& operator*=(float s) noexcept { x *= s; y *= s; z *= s; return *this; }
};
inline constexpr Vec3 operator*(float s, const Vec3& v) noexcept { return {v.x * s, v.y * s, v.z * s}; }
inline constexpr float dot(const Vec3& a, const Vec3& b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline constexpr Vec3 cross(const Vec3& a, const Vec3& b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline constexpr float length_sq(const Vec3& v) noexcept { return dot(v, v); }
inline float length(const Vec3& v) noexcept { return std::sqrt(length_sq(v)); }
inline Vec3 normalized(const Vec3& v) noexcept {
    const float len = length(v);
    return len <= 1e-8f ? Vec3{} : v * (1.0f / len);
}
inline constexpr Vec3 lerp(const Vec3& a, const Vec3& b, float t) noexcept {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

struct Vec4 {
    float x{}, y{}, z{}, w{};
    constexpr Vec4 operator+(const Vec4& o) const noexcept { return {x + o.x, y + o.y, z + o.z, w + o.w}; }
    constexpr Vec4 operator-(const Vec4& o) const noexcept { return {x - o.x, y - o.y, z - o.z, w - o.w}; }
    constexpr Vec4 operator*(float s) const noexcept { return {x * s, y * s, z * s, w * s}; }
    constexpr Vec4 operator-() const noexcept { return {-x, -y, -z, -w}; }
};
inline constexpr float dot(const Vec4& a, const Vec4& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

/// Column-major 4x4 matrix: element (row, col) is at m[col * 4 + row].
struct Mat4 {
    std::array<float, 16> m{};

    constexpr float at(int r, int c) const noexcept { return m[static_cast<std::size_t>(c) * 4u + static_cast<std::size_t>(r)]; }
    constexpr float& at(int r, int c) noexcept { return m[static_cast<std::size_t>(c) * 4u + static_cast<std::size_t>(r)]; }

    static constexpr Mat4 identity() noexcept {
        return {{1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1}};
    }
    static constexpr Mat4 mul(const Mat4& a, const Mat4& b) noexcept {
        Mat4 r{};
        for (int c = 0; c < 4; ++c)
            for (int row = 0; row < 4; ++row)
                r.at(row, c) = a.at(row, 0) * b.at(0, c) + a.at(row, 1) * b.at(1, c)
                             + a.at(row, 2) * b.at(2, c) + a.at(row, 3) * b.at(3, c);
        return r;
    }
    constexpr Mat4 operator*(const Mat4& o) const noexcept { return mul(*this, o); }

    constexpr Vec4 transform_vec4(const Vec4& v) const noexcept {
        return {at(0, 0) * v.x + at(0, 1) * v.y + at(0, 2) * v.z + at(0, 3) * v.w,
                at(1, 0) * v.x + at(1, 1) * v.y + at(1, 2) * v.z + at(1, 3) * v.w,
                at(2, 0) * v.x + at(2, 1) * v.y + at(2, 2) * v.z + at(2, 3) * v.w,
                at(3, 0) * v.x + at(3, 1) * v.y + at(3, 2) * v.z + at(3, 3) * v.w};
    }
    constexpr Vec3 transform_point(const Vec3& p) const noexcept {
        const Vec4 r = transform_vec4({p.x, p.y, p.z, 1.0f});
        if (r.w != 0.0f && r.w != 1.0f) { const float iw = 1.0f / r.w; return {r.x * iw, r.y * iw, r.z * iw}; }
        return {r.x, r.y, r.z};
    }
    constexpr Vec3 transform_dir(const Vec3& d) const noexcept {
        return {at(0, 0) * d.x + at(0, 1) * d.y + at(0, 2) * d.z,
                at(1, 0) * d.x + at(1, 1) * d.y + at(1, 2) * d.z,
                at(2, 0) * d.x + at(2, 1) * d.y + at(2, 2) * d.z};
    }

    static constexpr Mat4 translate(const Vec3& t) noexcept {
        Mat4 r = identity(); r.at(0, 3) = t.x; r.at(1, 3) = t.y; r.at(2, 3) = t.z; return r;
    }
    static constexpr Mat4 scale(const Vec3& s) noexcept {
        Mat4 r{}; r.at(0, 0) = s.x; r.at(1, 1) = s.y; r.at(2, 2) = s.z; r.at(3, 3) = 1.0f; return r;
    }
    static Mat4 rotate_x(float rad) noexcept {
        const float c = std::cos(rad), s = std::sin(rad);
        Mat4 r = identity(); r.at(1, 1) = c; r.at(1, 2) = -s; r.at(2, 1) = s; r.at(2, 2) = c; return r;
    }
    static Mat4 rotate_y(float rad) noexcept {
        const float c = std::cos(rad), s = std::sin(rad);
        Mat4 r = identity(); r.at(0, 0) = c; r.at(0, 2) = s; r.at(2, 0) = -s; r.at(2, 2) = c; return r;
    }
    static Mat4 rotate_z(float rad) noexcept {
        const float c = std::cos(rad), s = std::sin(rad);
        Mat4 r = identity(); r.at(0, 0) = c; r.at(0, 1) = -s; r.at(1, 0) = s; r.at(1, 1) = c; return r;
    }
    static Mat4 perspective(float fov_y_rad, float aspect, float z_near, float z_far) noexcept {
        const float sa = aspect > 1e-6f ? aspect : 1.0f, th = std::tan(fov_y_rad * 0.5f);
        const float f = std::abs(th) > 1e-6f ? 1.0f / th : 1.0f, dz = z_near - z_far;
        Mat4 r{};
        r.at(0, 0) = f / sa; r.at(1, 1) = f; r.at(3, 2) = -1.0f;
        r.at(2, 2) = std::abs(dz) > 1e-6f ? (z_far + z_near) / dz : -1.0f;
        r.at(2, 3) = std::abs(dz) > 1e-6f ? (2.0f * z_far * z_near) / dz : -2.0f * z_near;
        return r;
    }
    static constexpr Mat4 ortho(float l, float r_, float b, float t, float zn, float zf) noexcept {
        const float dx = r_ - l, dy = t - b, dz = zf - zn;
        Mat4 r = identity();
        if (dx != 0.0f && dy != 0.0f && dz != 0.0f) {
            r.at(0, 0) = 2.0f / dx; r.at(1, 1) = 2.0f / dy; r.at(2, 2) = -2.0f / dz;
            r.at(0, 3) = -(r_ + l) / dx; r.at(1, 3) = -(t + b) / dy; r.at(2, 3) = -(zf + zn) / dz;
        }
        return r;
    }
    static Mat4 look_at(const Vec3& eye, const Vec3& target, const Vec3& up) noexcept {
        const Vec3 f = normalized(target - eye);
        Vec3 s = normalized(cross(f, up));
        if (length_sq(s) < 1e-8f) s = normalized(cross(f, std::abs(f.y) < 0.99f ? Vec3{0, 1, 0} : Vec3{0, 0, -1}));
        const Vec3 u = cross(s, f);
        Mat4 r = identity();
        r.at(0, 0) = s.x; r.at(0, 1) = s.y; r.at(0, 2) = s.z; r.at(0, 3) = -dot(s, eye);
        r.at(1, 0) = u.x; r.at(1, 1) = u.y; r.at(1, 2) = u.z; r.at(1, 3) = -dot(u, eye);
        r.at(2, 0) = -f.x; r.at(2, 1) = -f.y; r.at(2, 2) = -f.z; r.at(2, 3) = dot(f, eye);
        return r;
    }
    static constexpr Mat4 inverse(const Mat4& in) noexcept {
        const auto& m = in.m;
        // 2x2 sub-determinants (Laplace expansion)
        const float s0 = m[0]*m[5] - m[4]*m[1],  s1 = m[0]*m[6] - m[4]*m[2],  s2 = m[0]*m[7] - m[4]*m[3];
        const float s3 = m[1]*m[6] - m[5]*m[2],  s4 = m[1]*m[7] - m[5]*m[3],  s5 = m[2]*m[7] - m[6]*m[3];
        const float c5 = m[10]*m[15] - m[14]*m[11], c4 = m[9]*m[15] - m[13]*m[11], c3 = m[9]*m[14] - m[13]*m[10];
        const float c2 = m[8]*m[15] - m[12]*m[11],  c1 = m[8]*m[14] - m[12]*m[10], c0 = m[8]*m[13] - m[12]*m[9];
        const float det = s0*c5 - s1*c4 + s2*c3 + s3*c2 - s4*c1 + s5*c0;
        if (det > -1e-12f && det < 1e-12f) return identity();
        const float d = 1.0f / det;
        return {{( m[5]*c5 - m[6]*c4 + m[7]*c3)*d, (-m[1]*c5 + m[2]*c4 - m[3]*c3)*d, ( m[13]*s5 - m[14]*s4 + m[15]*s3)*d, (-m[9]*s5 + m[10]*s4 - m[11]*s3)*d,
                 (-m[4]*c5 + m[6]*c2 - m[7]*c1)*d, ( m[0]*c5 - m[2]*c2 + m[3]*c1)*d, (-m[12]*s5 + m[14]*s2 - m[15]*s1)*d, ( m[8]*s5 - m[10]*s2 + m[11]*s1)*d,
                 ( m[4]*c4 - m[5]*c2 + m[7]*c0)*d, (-m[0]*c4 + m[1]*c2 - m[3]*c0)*d, ( m[12]*s4 - m[13]*s2 + m[15]*s0)*d, (-m[8]*s4 + m[9]*s2 - m[11]*s0)*d,
                 (-m[4]*c3 + m[5]*c1 - m[6]*c0)*d, ( m[0]*c3 - m[1]*c1 + m[2]*c0)*d, (-m[12]*s3 + m[13]*s1 - m[14]*s0)*d, ( m[8]*s3 - m[9]*s1 + m[10]*s0)*d}};
    }
    constexpr Mat4 inverse() const noexcept { return inverse(*this); }
};

struct Ray { Vec3 origin{}, dir{0.0f, 0.0f, -1.0f}; };

struct OBB {
    Vec3 center{}, half_extents{};
    Vec3 axis_x{1, 0, 0}, axis_y{0, 1, 0}, axis_z{0, 0, 1};
    static OBB from_center_size_yaw(Vec3 center, Vec3 full_size, float yaw_deg) noexcept {
        const float r = yaw_deg * kDegToRad, c = std::cos(r), s = std::sin(r);
        return {center, full_size * 0.5f, {c, 0, -s}, {0, 1, 0}, {s, 0, c}};
    }
};

inline Ray screen_to_ray(float mx, float my, float vx, float vy, float vw, float vh, const Mat4& inv_vp) noexcept {
    if (vw <= 1e-4f || vh <= 1e-4f) return {};
    const float nx = 2.0f * (mx - vx) / vw - 1.0f, ny = 1.0f - 2.0f * (my - vy) / vh;
    const Vec3 np = inv_vp.transform_point({nx, ny, -1.0f}), fp = inv_vp.transform_point({nx, ny, 1.0f});
    return {np, normalized(fp - np)};
}

inline std::optional<float> intersect_ray_obb(const Ray& ray, const OBB& obb) noexcept {
    const Vec3 p = obb.center - ray.origin;
    const std::array<Vec3, 3> ax{obb.axis_x, obb.axis_y, obb.axis_z};
    const std::array<float, 3> he{obb.half_extents.x, obb.half_extents.y, obb.half_extents.z};
    float tmin = -1e30f, tmax = 1e30f;
    for (std::size_t i = 0; i < 3u; ++i) {
        const float e = dot(ax[i], p), f = dot(ax[i], ray.dir), h = he[i];
        if (std::abs(f) > 1e-6f) {
            float t1 = (e - h) / f, t2 = (e + h) / f;
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1); tmax = std::min(tmax, t2);
            if (tmin > tmax) return std::nullopt;
        } else if (e - h > 0.0f || e + h < 0.0f) {
            return std::nullopt;
        }
    }
    return tmax < 0.0f ? std::nullopt : std::optional<float>(tmin >= 0.0f ? tmin : tmax);
}

struct CriticallyDampedSpring {
    float pos{}, vel{};
    void step(float target, float dt, float omega = 42.0f) noexcept {
        if (dt <= 0.0f) return;
        const float d = std::min(dt, 0.25f), x = pos - target, e = std::exp(-omega * d), t = (vel + omega * x) * d;
        vel = (vel - omega * t) * e;
        pos = target + (x + t) * e;
    }
    bool settled(float target, float eps = 1e-3f) const noexcept {
        return std::abs(pos - target) <= eps && std::abs(vel) <= eps;
    }
};

inline uint64_t fnv1a64_bytes(const void* data, std::size_t bytes, uint64_t seed = 14695981039346656037ULL) noexcept {
    if (!data || bytes == 0u) return seed;
    const auto* p = static_cast<const uint8_t*>(data);
    for (std::size_t i = 0; i < bytes; ++i) { seed ^= p[i]; seed *= 1099511628211ULL; }
    return seed;
}
template <typename T> inline uint64_t fnv1a64_val(const T& v, uint64_t seed) noexcept { return fnv1a64_bytes(&v, sizeof(T), seed); }
inline uint64_t fnv1a64_float(float v, uint64_t seed) noexcept {
    const float clean = (v == 0.0f) ? 0.0f : v;
    return fnv1a64_bytes(&clean, sizeof(float), seed);
}

} // namespace vzlab::bench::d3d

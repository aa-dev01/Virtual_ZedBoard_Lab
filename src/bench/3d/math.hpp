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
    float x{};
    float y{};

    constexpr Vec2 operator+(const Vec2& o) const noexcept { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(const Vec2& o) const noexcept { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(float s) const noexcept { return {x * s, y * s}; }
    constexpr Vec2 operator/(float s) const noexcept { return {x / s, y / s}; }
    constexpr Vec2 operator-() const noexcept { return {-x, -y}; }
};

inline constexpr Vec2 operator*(float s, const Vec2& v) noexcept {
    return {v.x * s, v.y * s};
}

inline constexpr float dot(const Vec2& a, const Vec2& b) noexcept {
    return a.x * b.x + a.y * b.y;
}

struct Vec3 {
    float x{};
    float y{};
    float z{};

    constexpr Vec3 operator+(const Vec3& o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(const Vec3& o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator*(float s) const noexcept { return {x * s, y * s, z * s}; }
    constexpr Vec3 operator/(float s) const noexcept { return {x / s, y / s, z / s}; }
    constexpr Vec3 operator-() const noexcept { return {-x, -y, -z}; }

    constexpr Vec3& operator+=(const Vec3& o) noexcept {
        x += o.x;
        y += o.y;
        z += o.z;
        return *this;
    }
    constexpr Vec3& operator-=(const Vec3& o) noexcept {
        x -= o.x;
        y -= o.y;
        z -= o.z;
        return *this;
    }
    constexpr Vec3& operator*=(float s) noexcept {
        x *= s;
        y *= s;
        z *= s;
        return *this;
    }
};

inline constexpr Vec3 operator*(float s, const Vec3& v) noexcept {
    return {v.x * s, v.y * s, v.z * s};
}

inline constexpr float dot(const Vec3& a, const Vec3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline constexpr Vec3 cross(const Vec3& a, const Vec3& b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

inline constexpr float length_sq(const Vec3& v) noexcept {
    return dot(v, v);
}

inline float length(const Vec3& v) noexcept {
    return std::sqrt(length_sq(v));
}

inline Vec3 normalized(const Vec3& v) noexcept {
    const float len = length(v);
    if (len <= 1e-8f) {
        return {0.0f, 0.0f, 0.0f};
    }
    const float inv = 1.0f / len;
    return {v.x * inv, v.y * inv, v.z * inv};
}

inline constexpr Vec3 lerp(const Vec3& a, const Vec3& b, float t) noexcept {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

struct Vec4 {
    float x{};
    float y{};
    float z{};
    float w{};

    constexpr Vec4 operator+(const Vec4& o) const noexcept { return {x + o.x, y + o.y, z + o.z, w + o.w}; }
    constexpr Vec4 operator-(const Vec4& o) const noexcept { return {x - o.x, y - o.y, z - o.z, w - o.w}; }
    constexpr Vec4 operator*(float s) const noexcept { return {x * s, y * s, z * s, w * s}; }
    constexpr Vec4 operator-() const noexcept { return {-x, -y, -z, -w}; }
};

inline constexpr float dot(const Vec4& a, const Vec4& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

/// Column-major 4x4 matrix: element (row, col) is stored at m[col * 4 + row].
struct Mat4 {
    std::array<float, 16> m{};

    constexpr float at(int row, int col) const noexcept {
        return m[static_cast<std::size_t>(col) * 4u + static_cast<std::size_t>(row)];
    }

    constexpr float& at(int row, int col) noexcept {
        return m[static_cast<std::size_t>(col) * 4u + static_cast<std::size_t>(row)];
    }

    static constexpr Mat4 identity() noexcept {
        Mat4 r{};
        r.m = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f,
        };
        return r;
    }

    static constexpr Mat4 mul(const Mat4& a, const Mat4& b) noexcept {
        Mat4 r{};
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                r.at(row, col) =
                    a.at(row, 0) * b.at(0, col) +
                    a.at(row, 1) * b.at(1, col) +
                    a.at(row, 2) * b.at(2, col) +
                    a.at(row, 3) * b.at(3, col);
            }
        }
        return r;
    }

    constexpr Mat4 operator*(const Mat4& o) const noexcept {
        return mul(*this, o);
    }

    constexpr Vec4 transform_vec4(const Vec4& v) const noexcept {
        return {
            at(0, 0) * v.x + at(0, 1) * v.y + at(0, 2) * v.z + at(0, 3) * v.w,
            at(1, 0) * v.x + at(1, 1) * v.y + at(1, 2) * v.z + at(1, 3) * v.w,
            at(2, 0) * v.x + at(2, 1) * v.y + at(2, 2) * v.z + at(2, 3) * v.w,
            at(3, 0) * v.x + at(3, 1) * v.y + at(3, 2) * v.z + at(3, 3) * v.w,
        };
    }

    constexpr Vec3 transform_point(const Vec3& p) const noexcept {
        const Vec4 r = transform_vec4({p.x, p.y, p.z, 1.0f});
        if (r.w != 0.0f && r.w != 1.0f) {
            const float inv_w = 1.0f / r.w;
            return {r.x * inv_w, r.y * inv_w, r.z * inv_w};
        }
        return {r.x, r.y, r.z};
    }

    constexpr Vec3 transform_dir(const Vec3& d) const noexcept {
        return {
            at(0, 0) * d.x + at(0, 1) * d.y + at(0, 2) * d.z,
            at(1, 0) * d.x + at(1, 1) * d.y + at(1, 2) * d.z,
            at(2, 0) * d.x + at(2, 1) * d.y + at(2, 2) * d.z,
        };
    }

    static constexpr Mat4 translate(const Vec3& t) noexcept {
        Mat4 r = identity();
        r.at(0, 3) = t.x;
        r.at(1, 3) = t.y;
        r.at(2, 3) = t.z;
        return r;
    }

    static constexpr Mat4 scale(const Vec3& s) noexcept {
        Mat4 r{};
        r.at(0, 0) = s.x;
        r.at(1, 1) = s.y;
        r.at(2, 2) = s.z;
        r.at(3, 3) = 1.0f;
        return r;
    }

    static Mat4 rotate_x(float rad) noexcept {
        const float c = std::cos(rad);
        const float s = std::sin(rad);
        Mat4 r = identity();
        r.at(1, 1) = c;
        r.at(1, 2) = -s;
        r.at(2, 1) = s;
        r.at(2, 2) = c;
        return r;
    }

    static Mat4 rotate_y(float rad) noexcept {
        const float c = std::cos(rad);
        const float s = std::sin(rad);
        Mat4 r = identity();
        r.at(0, 0) = c;
        r.at(0, 2) = s;
        r.at(2, 0) = -s;
        r.at(2, 2) = c;
        return r;
    }

    static Mat4 rotate_z(float rad) noexcept {
        const float c = std::cos(rad);
        const float s = std::sin(rad);
        Mat4 r = identity();
        r.at(0, 0) = c;
        r.at(0, 1) = -s;
        r.at(1, 0) = s;
        r.at(1, 1) = c;
        return r;
    }

    static Mat4 perspective(float fov_y_rad, float aspect, float z_near, float z_far) noexcept {
        const float safe_aspect = (aspect > 1e-6f) ? aspect : 1.0f;
        const float tan_half = std::tan(fov_y_rad * 0.5f);
        const float f = (std::abs(tan_half) > 1e-6f) ? (1.0f / tan_half) : 1.0f;
        const float dz = z_near - z_far;
        Mat4 r{};
        r.at(0, 0) = f / safe_aspect;
        r.at(1, 1) = f;
        r.at(2, 2) = (std::abs(dz) > 1e-6f) ? ((z_far + z_near) / dz) : -1.0f;
        r.at(2, 3) = (std::abs(dz) > 1e-6f) ? ((2.0f * z_far * z_near) / dz) : -2.0f * z_near;
        r.at(3, 2) = -1.0f;
        return r;
    }

    static constexpr Mat4 ortho(float left, float right, float bottom, float top, float z_near, float z_far) noexcept {
        const float dx = right - left;
        const float dy = top - bottom;
        const float dz = z_far - z_near;
        Mat4 r = identity();
        if (dx != 0.0f && dy != 0.0f && dz != 0.0f) {
            r.at(0, 0) = 2.0f / dx;
            r.at(1, 1) = 2.0f / dy;
            r.at(2, 2) = -2.0f / dz;
            r.at(0, 3) = -(right + left) / dx;
            r.at(1, 3) = -(top + bottom) / dy;
            r.at(2, 3) = -(z_far + z_near) / dz;
        }
        return r;
    }

    static Mat4 look_at(const Vec3& eye, const Vec3& target, const Vec3& up) noexcept {
        const Vec3 f = normalized(target - eye);
        Vec3 s = normalized(cross(f, up));
        if (length_sq(s) < 1e-8f) {
            const Vec3 fallback = (std::abs(f.y) < 0.99f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{0.0f, 0.0f, -1.0f};
            s = normalized(cross(f, fallback));
        }
        const Vec3 u = cross(s, f);
        Mat4 r = identity();
        r.at(0, 0) = s.x;
        r.at(0, 1) = s.y;
        r.at(0, 2) = s.z;
        r.at(1, 0) = u.x;
        r.at(1, 1) = u.y;
        r.at(1, 2) = u.z;
        r.at(2, 0) = -f.x;
        r.at(2, 1) = -f.y;
        r.at(2, 2) = -f.z;
        r.at(0, 3) = -dot(s, eye);
        r.at(1, 3) = -dot(u, eye);
        r.at(2, 3) = dot(f, eye);
        return r;
    }

    static constexpr Mat4 inverse(const Mat4& in) noexcept {
        const auto& m = in.m;
        std::array<float, 16> inv{};

        inv[0] = m[5]  * m[10] * m[15] - m[5]  * m[11] * m[14] - m[9]  * m[6]  * m[15]
               + m[9]  * m[7]  * m[14] + m[13] * m[6]  * m[11] - m[13] * m[7]  * m[10];
        inv[4] = -m[4] * m[10] * m[15] + m[4]  * m[11] * m[14] + m[8]  * m[6]  * m[15]
               - m[8]  * m[7]  * m[14] - m[12] * m[6]  * m[11] + m[12] * m[7]  * m[10];
        inv[8] = m[4]  * m[9]  * m[15] - m[4]  * m[11] * m[13] - m[8]  * m[5]  * m[15]
               + m[8]  * m[7]  * m[13] + m[12] * m[5]  * m[11] - m[12] * m[7]  * m[9];
        inv[12] = -m[4] * m[9] * m[14] + m[4]  * m[10] * m[13] + m[8]  * m[5]  * m[14]
                - m[8]  * m[6] * m[13] - m[12] * m[5]  * m[10] + m[12] * m[6]  * m[9];

        inv[1] = -m[1] * m[10] * m[15] + m[1]  * m[11] * m[14] + m[9]  * m[2]  * m[15]
               - m[9]  * m[3]  * m[14] - m[13] * m[2]  * m[11] + m[13] * m[3]  * m[10];
        inv[5] = m[0]  * m[10] * m[15] - m[0]  * m[11] * m[14] - m[8]  * m[2]  * m[15]
               + m[8]  * m[3]  * m[14] + m[12] * m[2]  * m[11] - m[12] * m[3]  * m[10];
        inv[9] = -m[0] * m[9]  * m[15] + m[0]  * m[11] * m[13] + m[8]  * m[1]  * m[15]
               - m[8]  * m[3]  * m[13] - m[12] * m[1]  * m[11] + m[12] * m[3]  * m[9];
        inv[13] = m[0] * m[9]  * m[14] - m[0]  * m[10] * m[13] - m[8]  * m[1]  * m[14]
                + m[8] * m[2]  * m[13] + m[12] * m[1]  * m[10] - m[12] * m[2]  * m[9];

        inv[2] = m[1]  * m[6]  * m[15] - m[1]  * m[7]  * m[14] - m[5]  * m[2]  * m[15]
               + m[5]  * m[3]  * m[14] + m[13] * m[2]  * m[7]  - m[13] * m[3]  * m[6];
        inv[6] = -m[0] * m[6]  * m[15] + m[0]  * m[7]  * m[14] + m[4]  * m[2]  * m[15]
               - m[4]  * m[3]  * m[14] - m[12] * m[2]  * m[7]  + m[12] * m[3]  * m[6];
        inv[10] = m[0] * m[5]  * m[15] - m[0]  * m[7]  * m[13] - m[4]  * m[1]  * m[15]
                + m[4] * m[3]  * m[13] + m[12] * m[1]  * m[7]  - m[12] * m[3]  * m[5];
        inv[14] = -m[0] * m[5] * m[14] + m[0]  * m[6]  * m[13] + m[4]  * m[1]  * m[14]
                - m[4]  * m[2] * m[13] - m[12] * m[1]  * m[6]  + m[12] * m[2]  * m[5];

        inv[3] = -m[1] * m[6]  * m[11] + m[1]  * m[7]  * m[10] + m[5]  * m[2]  * m[11]
               - m[5]  * m[3]  * m[10] - m[9]  * m[2]  * m[7]  + m[9]  * m[3]  * m[6];
        inv[7] = m[0]  * m[6]  * m[11] - m[0]  * m[7]  * m[10] - m[4]  * m[2]  * m[11]
               + m[4]  * m[3]  * m[10] + m[8]  * m[2]  * m[7]  - m[8]  * m[3]  * m[6];
        inv[11] = -m[0] * m[5] * m[11] + m[0]  * m[7]  * m[9]  + m[4]  * m[1]  * m[11]
                - m[4]  * m[3] * m[9]  - m[8]  * m[1]  * m[7]  + m[8]  * m[3]  * m[5];
        inv[15] = m[0] * m[5]  * m[10] - m[0]  * m[6]  * m[9]  - m[4]  * m[1]  * m[10]
                + m[4] * m[2]  * m[9]  + m[8]  * m[1]  * m[6]  - m[8]  * m[2]  * m[5];

        const float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
        if (det > -1e-12f && det < 1e-12f) {
            return identity();
        }
        const float inv_det = 1.0f / det;
        Mat4 out{};
        for (std::size_t i = 0; i < 16u; ++i) {
            out.m[i] = inv[i] * inv_det;
        }
        return out;
    }

    constexpr Mat4 inverse() const noexcept {
        return inverse(*this);
    }
};

struct Ray {
    Vec3 origin{};
    Vec3 dir{0.0f, 0.0f, -1.0f};
};

struct OBB {
    Vec3 center{};
    Vec3 half_extents{};
    Vec3 axis_x{1.0f, 0.0f, 0.0f};
    Vec3 axis_y{0.0f, 1.0f, 0.0f};
    Vec3 axis_z{0.0f, 0.0f, 1.0f};

    static OBB from_center_size_yaw(Vec3 center, Vec3 full_size, float yaw_deg) noexcept {
        const float rad = yaw_deg * kDegToRad;
        const float c = std::cos(rad);
        const float s = std::sin(rad);
        return {
            center,
            full_size * 0.5f,
            {c, 0.0f, -s},
            {0.0f, 1.0f, 0.0f},
            {s, 0.0f, c},
        };
    }
};

inline Ray screen_to_ray(
    float mouse_x,
    float mouse_y,
    float vp_x,
    float vp_y,
    float vp_w,
    float vp_h,
    const Mat4& inv_view_proj) noexcept {
    if (vp_w <= 1e-4f || vp_h <= 1e-4f) {
        return {};
    }
    const float ndc_x = 2.0f * (mouse_x - vp_x) / vp_w - 1.0f;
    const float ndc_y = 1.0f - 2.0f * (mouse_y - vp_y) / vp_h;
    const Vec3 near_pt = inv_view_proj.transform_point({ndc_x, ndc_y, -1.0f});
    const Vec3 far_pt = inv_view_proj.transform_point({ndc_x, ndc_y, 1.0f});
    return {near_pt, normalized(far_pt - near_pt)};
}

inline std::optional<float> intersect_ray_obb(const Ray& ray, const OBB& obb) noexcept {
    const Vec3 p = obb.center - ray.origin;
    const std::array<Vec3, 3> axes{obb.axis_x, obb.axis_y, obb.axis_z};
    const std::array<float, 3> half{obb.half_extents.x, obb.half_extents.y, obb.half_extents.z};

    float t_min = -1e30f;
    float t_max = 1e30f;

    for (std::size_t i = 0; i < 3u; ++i) {
        const float e = dot(axes[i], p);
        const float f = dot(axes[i], ray.dir);
        const float h = half[i];
        if (std::abs(f) > 1e-6f) {
            float t1 = (e - h) / f;
            float t2 = (e + h) / f;
            if (t1 > t2) {
                std::swap(t1, t2);
            }
            t_min = std::max(t_min, t1);
            t_max = std::min(t_max, t2);
            if (t_min > t_max) {
                return std::nullopt;
            }
        } else {
            if (e - h > 0.0f || e + h < 0.0f) {
                return std::nullopt;
            }
        }
    }

    if (t_max < 0.0f) {
        return std::nullopt;
    }
    return (t_min >= 0.0f) ? t_min : t_max;
}

struct CriticallyDampedSpring {
    float pos{};
    float vel{};

    void step(float target, float dt, float omega = 42.0f) noexcept {
        if (dt <= 0.0f) {
            return;
        }
        const float clamped_dt = std::min(dt, 0.25f);
        const float x = pos - target;
        const float exp_term = std::exp(-omega * clamped_dt);
        const float temp = (vel + omega * x) * clamped_dt;
        vel = (vel - omega * temp) * exp_term;
        pos = target + (x + temp) * exp_term;
    }

    bool settled(float target, float eps = 1e-3f) const noexcept {
        return std::abs(pos - target) <= eps && std::abs(vel) <= eps;
    }
};

inline uint64_t fnv1a64_bytes(
    const void* data,
    std::size_t bytes,
    uint64_t seed = 14695981039346656037ULL) noexcept {
    if (data == nullptr || bytes == 0u) {
        return seed;
    }
    const auto* ptr = static_cast<const uint8_t*>(data);
    uint64_t h = seed;
    for (std::size_t i = 0; i < bytes; ++i) {
        h ^= static_cast<uint64_t>(ptr[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

template <typename T>
inline uint64_t fnv1a64_val(const T& v, uint64_t seed) noexcept {
    return fnv1a64_bytes(&v, sizeof(T), seed);
}

inline uint64_t fnv1a64_float(float v, uint64_t seed) noexcept {
    const float clean = (v == 0.0f) ? 0.0f : v;
    return fnv1a64_bytes(&clean, sizeof(float), seed);
}

} // namespace vzlab::bench::d3d

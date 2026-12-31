#pragma once

#include <array>
#include <cmath>

namespace purple {

struct Vec3 {
    float x = 0, y = 0, z = 0;
};

constexpr Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
constexpr float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline Vec3 normalise(Vec3 a) { return a * (1.0f / length(a)); }

// Stored by columns and multiplied by column vectors: projection * view * position.
// The game's world is left-handed: x right, y up, z forward.
struct Mat4 {
    std::array<float, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    [[nodiscard]] constexpr float at(std::size_t row, std::size_t column) const {
        return m[column * 4 + row];
    }
};

constexpr Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 out;
    for (std::size_t column = 0; column < 4; ++column) {
        for (std::size_t row = 0; row < 4; ++row) {
            float sum = 0;
            for (std::size_t i = 0; i < 4; ++i) sum += a.at(row, i) * b.at(i, column);
            out.m[column * 4 + row] = sum;
        }
    }
    return out;
}

inline Mat4 look_at(Vec3 eye, Vec3 target, Vec3 up = {0, 1, 0}) {
    const Vec3 z = normalise(target - eye);
    const Vec3 x = normalise(cross(up, z));
    const Vec3 y = cross(z, x);
    return {{x.x, y.x, z.x, 0, x.y, y.y, z.y, 0, x.z, y.z, z.z, 0, -dot(x, eye), -dot(y, eye),
             -dot(z, eye), 1}};
}

// `field_of_view` is vertical, in radians. Depth goes from 0 (near) to 1 (far).
inline Mat4 perspective(float field_of_view, float aspect, float near, float far) {
    const float scale = 1.0f / std::tan(field_of_view / 2);
    const float depth = far / (far - near);
    return {{scale / aspect, 0, 0, 0, 0, scale, 0, 0, 0, 0, depth, 1, 0, 0, -near * depth, 0}};
}

}  // namespace purple

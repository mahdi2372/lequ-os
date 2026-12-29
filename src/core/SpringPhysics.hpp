#pragma once
#include <algorithm>
#include <cmath>

namespace lequ {

struct ColorF {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

inline ColorF LerpColor(const ColorF& c0, const ColorF& c1, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return {
        c0.r + (c1.r - c0.r) * t,
        c0.g + (c1.g - c0.g) * t,
        c0.b + (c1.b - c0.b) * t,
        c0.a + (c1.a - c0.a) * t,
    };
}

inline unsigned long ColorToARGB(const ColorF& c) {
    auto clampByte = [](float v) -> unsigned long {
        return static_cast<unsigned long>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
    };
    return (clampByte(c.a) << 24) | (clampByte(c.r) << 16) | (clampByte(c.g) << 8) | clampByte(c.b);
}

inline unsigned long ColorToABGR(const ColorF& c) {
    auto clampByte = [](float v) -> unsigned long {
        return static_cast<unsigned long>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
    };
    return (clampByte(c.a) << 24) | (clampByte(c.b) << 16) | (clampByte(c.g) << 8) | clampByte(c.r);
}

// Critically / smoothly damped spring for Apple-style fluid physics
struct SpringFloat {
    float value = 0.0f;
    float target = 0.0f;
    float velocity = 0.0f;
    float stiffness = 260.0f;
    float damping = 24.0f;

    void Reset(float v) {
        value = v;
        target = v;
        velocity = 0.0f;
    }

    // Returns true while still visibly animating
    bool Step(float dt) {
        dt = std::clamp(dt, 0.0f, 0.05f);
        if (dt <= 0.0f) return IsMoving();
        // Sub-step once for numerical stability on variable frame intervals
        const int substeps = 2;
        const float h = dt / static_cast<float>(substeps);
        for (int i = 0; i < substeps; ++i) {
            const float force = (target - value) * stiffness;
            const float accel = force - velocity * damping;
            velocity += accel * h;
            value += velocity * h;
        }
        if (std::fabs(target - value) < 0.0008f && std::fabs(velocity) < 0.002f) {
            value = target;
            velocity = 0.0f;
            return false;
        }
        return true;
    }

    bool IsMoving() const {
        return std::fabs(target - value) >= 0.0008f || std::fabs(velocity) >= 0.002f;
    }
};

inline float SmoothStep(float edge0, float edge1, float x) {
    if (edge1 <= edge0) return x >= edge1 ? 1.0f : 0.0f;
    float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

} // namespace lequ

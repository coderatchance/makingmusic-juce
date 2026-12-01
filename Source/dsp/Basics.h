#pragma once

#include <cmath>
#include <algorithm>
#include <cstdint>

// Small real-time-safe building blocks: no allocation, no locks.
namespace mm
{
inline constexpr float twoPi = 6.28318530718f;

inline float midiToHz (float note) { return 440.0f * std::exp2 ((note - 69.0f) / 12.0f); }
inline float centsToRatio (float cents) { return std::exp2 (cents / 1200.0f); }

// One-pole exponential approach: x moves toward target with time constant tau (like WebAudio setTargetAtTime).
inline float onePoleCoeff (float tauSeconds, double sampleRate)
{
    return tauSeconds <= 0.0f ? 1.0f : 1.0f - std::exp (-1.0f / (tauSeconds * (float) sampleRate));
}

// Zero-delay-feedback state-variable low-pass (Cytomic/Simper). Stable under fast cutoff modulation.
struct SvfLowpass
{
    float ic1 = 0.0f, ic2 = 0.0f;
    float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, k = 1.0f;

    void reset() { ic1 = ic2 = 0.0f; }

    void set (float cutoffHz, float q, double sampleRate)
    {
        const float fc = std::clamp (cutoffHz, 20.0f, 0.45f * (float) sampleRate);
        const float g = std::tan (3.14159265f * fc / (float) sampleRate);
        k = 1.0f / std::max (0.5f, q);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    float process (float v0)
    {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        return v2;
    }
};

// PolyBLEP band-limited saw / square.
inline float polyBlep (float t, float dt)
{
    if (t < dt)        { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

struct BlepOsc
{
    float phase = 0.0f;

    float next (float freq, double sampleRate, bool square)
    {
        const float dt = std::min (0.5f, freq / (float) sampleRate);
        float y;
        if (! square)
        {
            y = 2.0f * phase - 1.0f - polyBlep (phase, dt);
        }
        else
        {
            y = phase < 0.5f ? 1.0f : -1.0f;
            y += polyBlep (phase, dt);
            float t2 = phase + 0.5f; if (t2 >= 1.0f) t2 -= 1.0f;
            y -= polyBlep (t2, dt);
        }
        phase += dt;
        if (phase >= 1.0f) phase -= 1.0f;
        return y;
    }
};

// Cheap deterministic noise for the bow.
struct Noise
{
    uint32_t s = 0x12345678u;
    float next() { s = s * 1664525u + 1013904223u; return (float) (s >> 8) * (2.0f / 16777216.0f) - 1.0f; }
};
} // namespace mm

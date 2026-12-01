#pragma once

#include "Basics.h"
#include <array>

namespace mm
{
inline constexpr int numBoards = 16;
inline constexpr float handThreshold = 0.12f; // board Z below this counts as "no hand" (prototype THR)

// Where a hand is: pos is the position along the strip in boards (0..16, board i covers [i, i+1)),
// z is the height signal (0 = nothing seen, 1 = very close). Matches the STM32 master's CC output.
struct Hand
{
    float pos = 8.0f;
    float z = 0.0f;
};

// How much one hand is seen by board i (same falloff as the prototype's contrib()).
inline float boardZ (const Hand& h, int i)
{
    const float d = h.pos - ((float) i + 0.5f);
    return std::max (0.0f, h.z * (1.0f - std::max (0.0f, std::abs (d) - 0.3f) * 1.4f));
}

// Scanned synthesis mesh: 16 masses in a closed loop, one per sensor board, joined by springs.
// The mesh moves slowly (physics at 1 kHz, audible motion well under 15 Hz). Hands push the masses
// at their boards; a "bow" keeps exciting them with noise while a hand is there. The audio-rate
// scanner (ScanVoice) reads the current shape as one period of the waveform.
class ScanMesh
{
public:
    static constexpr float physicsRate = 1000.0f;

    struct Settings { float k = 600, m = 1, d = 0.6f, c = 20, bow = 1.2f, handForce = 1.0f, drift = 0.0f; };

    void prepare (double sr)
    {
        sampleRate = sr;
        stepPerSample = physicsRate / (float) sr;
        reset();
    }

    void reset()
    {
        x.fill (0.0f); v.fill (0.0f);
        shapePrev.fill (0.0f); shapeCur.fill (0.0f);
        // tiny asymmetric starting shape so the scanner is never pure silence
        for (int i = 0; i < numBoards; ++i)
            x[(size_t) i] = 0.02f * std::sin (twoPi * (float) i / numBoards);
        frac = 1.0f; scale = 1.0f; time = 0.0;
        takeSnapshot();
        shapePrev = shapeCur;
    }

    void setSettings (const Settings& s) { set = s; }

    // Strike: a quick downward velocity kick at one board, half as much at its neighbours.
    void kick (int board, float velocity01)
    {
        const float a = velocity01 * 6.0f;
        const auto i = (size_t) ((board % numBoards + numBoards) % numBoards);
        v[i] -= a;
        v[(i + 1) % numBoards] -= a * 0.5f;
        v[(i + numBoards - 1) % numBoards] -= a * 0.5f;
    }

    // Advance by one audio sample. Runs a physics step whenever 1 ms has passed.
    void tick (const Hand* hands, int numHands)
    {
        frac += stepPerSample;
        while (frac >= 1.0f)
        {
            frac -= 1.0f;
            shapePrev = shapeCur;
            step (hands, numHands);
            takeSnapshot();
        }
    }

    // Scanned value at loop phase 0..1 (Catmull-Rom across the 16 points, blended over the last physics step).
    float read (float phase) const
    {
        const float p = phase * numBoards;
        const int i1 = (int) p;
        const float t = p - (float) i1;
        auto at = [this] (int i)
        {
            const auto k = (size_t) ((i + numBoards) % numBoards);
            return shapePrev[k] + (shapeCur[k] - shapePrev[k]) * frac;
        };
        const float y0 = at (i1 - 1), y1 = at (i1), y2 = at (i1 + 1), y3 = at (i1 + 2);
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }

    // Normalised shape for the display (copy, so the UI never touches the audio state).
    const std::array<float, numBoards>& shape() const { return shapeCur; }

private:
    void step (const Hand* hands, int numHands)
    {
        constexpr float dt = 1.0f / physicsRate;
        time += dt;
        const float ts = (float) time;
        // slow wandering stiffness/centring ("Mesh drift"), as in the prototype
        const float kf = 1.0f + set.drift * 0.45f * std::sin (ts * 0.23f) * std::sin (ts * 0.071f + 1.0f);
        const float cf = 1.0f + set.drift * 0.6f * std::sin (ts * 0.17f + 2.0f);
        const float m = std::max (0.05f, set.m);

        std::array<float, numBoards> acc {};
        for (int i = 0; i < numBoards; ++i)
        {
            float z = 0.0f;
            for (int h = 0; h < numHands; ++h)
                z = std::max (z, boardZ (hands[h], i));

            const auto k = (size_t) i;
            const float l = x[(k + numBoards - 1) % numBoards], r = x[(k + 1) % numBoards];
            float F = set.k * kf * (l - 2.0f * x[k] + r) - set.c * cf * x[k] - set.d * v[k] - 8.0f * set.handForce * z;
            if (set.bow > 0.0f && z > handThreshold)
                F += noise.next() * set.bow * 40.0f * z;
            acc[k] = F / m;
        }

        for (size_t i = 0; i < numBoards; ++i)
        {
            v[i] += acc[i] * dt; // semi-implicit Euler
            x[i] += v[i] * dt;
            if (! std::isfinite (x[i]) || std::abs (x[i]) > 1.0e3f) { x[i] = 0.0f; v[i] = 0.0f; }
        }
    }

    void takeSnapshot()
    {
        float mean = 0.0f;
        for (auto xi : x) mean += xi;
        mean /= numBoards;
        float pk = 0.0f;
        for (auto xi : x) pk = std::max (pk, std::abs (xi - mean));
        // smooth the auto-gain so loudness never jumps (anti-pop)
        const float target = 0.9f / std::max (0.15f, pk);
        scale += (target - scale) * 0.05f;
        for (size_t i = 0; i < numBoards; ++i)
            shapeCur[i] = std::clamp ((x[i] - mean) * scale, -1.5f, 1.5f);
    }

    Settings set;
    double sampleRate = 48000.0, time = 0.0;
    float stepPerSample = 1000.0f / 48000.0f, frac = 1.0f, scale = 1.0f;
    std::array<float, numBoards> x {}, v {}, shapePrev {}, shapeCur {};
    Noise noise;
};
} // namespace mm

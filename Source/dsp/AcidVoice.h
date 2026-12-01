#pragma once

#include "Basics.h"
#include <array>

namespace mm
{
struct AcidSettings
{
    bool square = false;
    float cutoff = 320.0f, res = 14.0f, env = 0.6f, accent = 0.6f, decay = 0.22f, level = 0.7f;
};

// 303-style mono voice: one saw/square into two resonant low-passes.
// Accent = louder, brighter, shorter filter decay. Slide = pitch glides and the envelope is not retriggered.
class AcidVoice
{
public:
    void prepare (double sr) { sampleRate = sr; reset(); }
    void reset() { gate = false; amp = 0.0f; ampTarget = 0.0f; f1.reset(); f2.reset(); }

    void noteOn (float pitch, bool accent, bool slide, const AcidSettings& s)
    {
        targetPitch = pitch;
        if (slide && gate)
        {
            sliding = true;
            return; // filter keeps falling, no new pluck
        }
        sliding = false;
        curPitch = pitch; // a note that is not slid into jumps straight to its pitch
        acc = accent ? s.accent : 0.0f;
        env = 1.0f;
        envHold = 0.008f;
        ampTarget = 0.3f + acc * 0.25f;
        ampTau = 0.003f;
        gate = true;
    }

    void noteOff (float tau = 0.012f) { gate = false; ampTarget = 0.0f; ampTau = tau; }
    bool isGateOn() const { return gate; }

    // cutoffMul scales the base cutoff (hand height), level is the output gain.
    void render (const AcidSettings& s, float cutoffMul, float* left, float* right, int n)
    {
        if (! gate && amp < 1.0e-5f) { amp = 0.0f; return; }
        const auto sr = (float) sampleRate;
        const float slideCoeff = onePoleCoeff (sliding ? 0.035f : 0.0f, sampleRate);
        const float envCoeff = onePoleCoeff (s.decay * (acc > 0.0f ? 0.6f : 1.0f), sampleRate);
        const float ampCoeff = onePoleCoeff (ampTau, sampleRate);
        const float base = std::min (8000.0f, s.cutoff * cutoffMul);
        const float top = std::min (16000.0f, base * (1.0f + (s.env + acc) * 9.0f));
        const float q2 = std::max (0.7f, s.res * 0.35f);
        // high resonance adds a lot of level at the filter peak; scale down so the limiter has headroom
        const float g = s.level * 1.1f / (1.0f + s.res * 0.03f);

        for (int i = 0; i < n; ++i)
        {
            curPitch += (targetPitch - curPitch) * slideCoeff;
            if (envHold > 0.0f) envHold -= 1.0f / sr;
            else env -= env * envCoeff;
            if ((i & 15) == 0)
            {
                const float fc = base + (top - base) * env;
                f1.set (fc, s.res, sampleRate);
                f2.set (fc, q2, sampleRate);
            }
            amp += (ampTarget - amp) * ampCoeff;
            const float y = f2.process (f1.process (osc.next (midiToHz (curPitch), sampleRate, s.square))) * amp * g;
            left[i] += y;
            right[i] += y;
        }
    }

private:
    double sampleRate = 48000.0;
    BlepOsc osc;
    SvfLowpass f1, f2;
    bool gate = false, sliding = false;
    float curPitch = 45.0f, targetPitch = 45.0f, acc = 0.0f;
    float env = 0.0f, envHold = 0.0f;
    float amp = 0.0f, ampTarget = 0.0f, ampTau = 0.003f;
};

// Looping 16-step acid pattern (the prototype's default). Hand height opens the filter while it plays.
class AcidSequencer
{
public:
    struct Step { int note; bool rest, accent, slide; };

    std::array<Step, 16> pattern {{
        { 45, false, true,  false }, { 45, false, false, false }, { 57, false, false, true  }, { 45, false, false, false },
        { 45, true,  false, false }, { 48, false, true,  false }, { 45, false, false, true  }, { 43, false, false, false },
        { 45, false, true,  false }, { 45, true,  false, false }, { 52, false, false, true  }, { 53, false, false, false },
        { 45, false, false, false }, { 57, false, true,  true  }, { 55, false, false, false }, { 48, false, false, false },
    }};

    void prepare (double sr) { sampleRate = sr; voice.prepare (sr); reset(); }
    void reset() { step = 0; samplesToNext = 0.0; gateOffAt = -1.0; voice.reset(); running = false; }

    int currentStep() const { return running ? (step + 15) % 16 : -1; }

    void render (bool on, float bpm, int transpose, const AcidSettings& s, float cutoffMul, float* l, float* r, int n)
    {
        if (! on)
        {
            if (running) { voice.noteOff (0.02f); running = false; step = 0; samplesToNext = 0.0; }
            voice.render (s, cutoffMul, l, r, n);
            return;
        }
        running = true;
        const double stepLen = sampleRate * 60.0 / std::max (20.0f, bpm) / 4.0;
        int pos = 0;
        while (pos < n)
        {
            // next event: either a step boundary or the gate-off point inside the step
            double until = samplesToNext;
            if (gateOffAt >= 0.0 && gateOffAt < until) until = gateOffAt;
            const int chunk = (int) std::min ((double) (n - pos), std::max (0.0, std::ceil (until)));
            if (chunk > 0)
            {
                voice.render (s, cutoffMul, l + pos, r + pos, chunk);
                pos += chunk; samplesToNext -= chunk;
                if (gateOffAt >= 0.0) gateOffAt -= chunk;
            }
            if (gateOffAt >= 0.0 && gateOffAt <= 0.0) { voice.noteOff(); gateOffAt = -1.0; }
            if (samplesToNext <= 0.0)
            {
                const Step& st = pattern[(size_t) step];
                const Step& pv = pattern[(size_t) ((step + 15) % 16)];
                if (st.rest) voice.noteOff (0.008f);
                else
                {
                    const bool tied = pv.slide && ! pv.rest;
                    voice.noteOn ((float) (st.note + transpose), st.accent, tied, s);
                    gateOffAt = st.slide ? -1.0 : stepLen * 0.65;
                }
                step = (step + 1) % 16;
                samplesToNext += stepLen;
            }
        }
    }

private:
    double sampleRate = 48000.0, samplesToNext = 0.0, gateOffAt = -1.0;
    int step = 0;
    bool running = false;
    AcidVoice voice;
};
} // namespace mm

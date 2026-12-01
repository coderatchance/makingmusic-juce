#pragma once

#include <juce_dsp/juce_dsp.h>
#include "Basics.h"
#include <vector>

namespace mm
{
struct FxSettings { float drive = 0, chorus = 0, delay = 0, reverb = 0.1f, master = 0.8f; };

// drive -> (dry + chorus + delay + reverb) -> master -> compressor -> brickwall limiter.
// All amounts are smoothed so moving a knob or switching a preset never clicks.
class FxChain
{
public:
    void prepare (double sr, int maxBlock)
    {
        sampleRate = sr;
        const auto spec = juce::dsp::ProcessSpec { sr, (juce::uint32) maxBlock, 2 };
        reverb.prepare (spec);
        juce::dsp::Reverb::Parameters rp;
        rp.roomSize = 0.82f; rp.damping = 0.45f; rp.wetLevel = 1.0f; rp.dryLevel = 0.0f; rp.width = 1.0f;
        reverb.setParameters (rp);
        comp.prepare (spec);
        comp.setThreshold (-10.0f); comp.setRatio (8.0f); comp.setAttack (3.0f); comp.setRelease (150.0f);
        limiter.prepare (spec);
        limiter.setThreshold (-0.5f); limiter.setRelease (80.0f);

        chorusBuf.assign (2, std::vector<float> ((size_t) (sr * 0.05) + 4, 0.0f));
        delayBuf.assign (2, std::vector<float> ((size_t) (sr * 1.0) + 4, 0.0f));
        revL.assign ((size_t) maxBlock, 0.0f); revR.assign ((size_t) maxBlock, 0.0f);
        cw = 0; dw = 0; chPhase = 0.0f;

        for (auto* s : { &sDrive, &sChorus, &sDelay, &sReverb, &sMaster })
            s->reset (sr, 0.05);
    }

    void process (float* l, float* r, int n, const FxSettings& p)
    {
        sDrive.setTargetValue (p.drive); sChorus.setTargetValue (p.chorus * 0.7f);
        sDelay.setTargetValue (p.delay * 0.5f); sReverb.setTargetValue (p.reverb * 0.6f);
        sMaster.setTargetValue (p.master);

        if ((int) revL.size() < n) return; // never happens: host keeps to maxBlock

        const auto chLen = (int) chorusBuf[0].size();
        const auto dLen = (int) delayBuf[0].size();
        const float dlySamples = 0.33f * (float) sampleRate;
        const float chInc = 0.8f / (float) sampleRate;

        for (int i = 0; i < n; ++i)
        {
            float x[2] = { l[i], r[i] };

            // drive: tanh waveshaper, crossfaded in so drive = 0 is exactly clean.
            // Voices here peak near 1 (the prototype's were ~0.2), hence k = 1 + drive*8 instead of 1 + drive*24.
            const float d = sDrive.getNextValue();
            if (d > 0.001f)
            {
                const float k = 1.0f + d * 8.0f, norm = 1.0f / std::tanh (k);
                const float mix = std::min (1.0f, d * 10.0f);
                for (auto& v : x) v += (std::tanh (k * v) * norm * 0.8f - v) * mix;
            }

            // chorus: 15 ms +/- 4 ms, LFO 0.8 Hz, opposite phase per side
            chPhase += chInc; if (chPhase >= 1.0f) chPhase -= 1.0f;
            const float chW = sChorus.getNextValue();
            float y[2] = { x[0], x[1] };
            for (int c = 0; c < 2; ++c)
            {
                auto& buf = chorusBuf[(size_t) c];
                buf[(size_t) cw] = x[c];
                const float mod = std::sin (twoPi * (chPhase + 0.5f * (float) c));
                const float delay = (0.015f + 0.004f * mod) * (float) sampleRate;
                float rp = (float) cw - delay; while (rp < 0.0f) rp += (float) chLen;
                const int i0 = (int) rp; const float fr = rp - (float) i0;
                const float a = buf[(size_t) i0], b = buf[(size_t) ((i0 + 1) % chLen)];
                y[c] += (a + (b - a) * fr) * chW;
            }
            cw = (cw + 1) % chLen;

            // delay: 330 ms, feedback 0.38, slight ping-pong
            const float dW = sDelay.getNextValue();
            int rd = dw - (int) dlySamples; if (rd < 0) rd += dLen;
            const float tapL = delayBuf[0][(size_t) rd], tapR = delayBuf[1][(size_t) rd];
            delayBuf[0][(size_t) dw] = x[0] + tapR * 0.38f;
            delayBuf[1][(size_t) dw] = x[1] + tapL * 0.38f;
            dw = (dw + 1) % dLen;
            y[0] += tapL * dW; y[1] += tapR * dW;

            revL[(size_t) i] = x[0]; revR[(size_t) i] = x[1];
            l[i] = y[0]; r[i] = y[1];
        }

        // reverb on the driven signal, added with a smoothed wet amount
        float* revCh[] = { revL.data(), revR.data() };
        juce::dsp::AudioBlock<float> rb (revCh, 2, (size_t) n);
        reverb.process (juce::dsp::ProcessContextReplacing<float> (rb));
        for (int i = 0; i < n; ++i)
        {
            const float w = sReverb.getNextValue(), m = sMaster.getNextValue();
            l[i] = (l[i] + revL[(size_t) i] * w) * m;
            r[i] = (r[i] + revR[(size_t) i] * w) * m;
        }

        float* outCh[] = { l, r };
        juce::dsp::AudioBlock<float> ob (outCh, 2, (size_t) n);
        juce::dsp::ProcessContextReplacing<float> ctx (ob);
        comp.process (ctx);
        limiter.process (ctx);

        // the limiter has no look-ahead, so the first milliseconds of a hard strike can overshoot:
        // a soft knee above 0.7 keeps every sample below 0.98 without audible clicking
        for (auto* ch : { l, r })
            for (int i = 0; i < n; ++i)
            {
                const float a = std::abs (ch[i]);
                if (a > 0.7f) ch[i] = std::copysign (0.7f + 0.28f * std::tanh ((a - 0.7f) / 0.28f), ch[i]);
            }
    }

private:
    double sampleRate = 48000.0;
    juce::dsp::Reverb reverb;
    juce::dsp::Compressor<float> comp;
    juce::dsp::Limiter<float> limiter;
    std::vector<std::vector<float>> chorusBuf, delayBuf;
    std::vector<float> revL, revR;
    int cw = 0, dw = 0;
    float chPhase = 0.0f;
    juce::SmoothedValue<float> sDrive, sChorus, sDelay, sReverb, sMaster;
};
} // namespace mm

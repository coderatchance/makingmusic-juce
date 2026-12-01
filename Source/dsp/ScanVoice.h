#pragma once

#include "ScanMesh.h"

namespace mm
{
// Per-block settings shared by all scanned voices (read from parameters once per block).
struct VoiceSettings
{
    int layerType = 0;           // 0 off, 1 saw, 2 square
    float layerMix = 0.0f;
    int unison = 1;
    float detuneCents = 0.0f, spread = 0.0f;
    float cutoff = 12000.0f, res = 0.7f, filterEnv = 0.0f;
    float decay = 0.25f, release = 0.12f;
    bool glide = true;
};

// One note: scanner over the mesh + optional detuned unison saw/square layer
// -> two cascaded resonant low-passes (24 dB) with an envelope -> amp envelope.
class ScanVoice
{
public:
    static constexpr int maxUnison = 7;

    int note = -1;          // MIDI note, -1 when free
    int channel = 1;
    bool held = false;
    uint64_t age = 0;       // for voice stealing

    bool isActive() const { return stage != Stage::idle; }

    void prepare (double sr) { sampleRate = sr; }

    void start (int midiNote, int midiChannel, float velocity01, float notePitch, uint64_t order, bool legatoGlide)
    {
        const bool wasSounding = isActive();
        note = midiNote; channel = midiChannel; held = true; age = order;
        targetPitch = notePitch;
        if (! (legatoGlide && wasSounding))
        {
            pitch = notePitch;
            scanPhase = 0.0f;
            for (int u = 0; u < maxUnison; ++u) uni[u].phase = (float) u / maxUnison;
            f1.reset(); f2.reset(); f3.reset(); f4.reset();
            amp = 0.0f;
        }
        peak = 0.3f + 0.7f * velocity01;
        sustain = peak * 0.45f;
        envCut = 1.0f;          // filter envelope starts open and falls back to the cutoff
        envTime = 0.0f;
        stage = Stage::attack;
    }

    void release() { held = false; if (stage != Stage::idle) stage = Stage::release; }
    void kill() { stage = Stage::idle; note = -1; held = false; }

    // filterCents: hand height + LFO modulation for this voice, bend: pitch bend in semitones.
    void render (const ScanMesh& mesh, const VoiceSettings& s, float filterCents, float bendSemis,
                 float* left, float* right, int n)
    {
        if (stage == Stage::idle) return;

        const auto sr = (float) sampleRate;
        const float glideCoeff = onePoleCoeff (s.glide ? 0.035f : 0.0f, sampleRate);
        const float attackStep = 1.0f / (0.01f * sr);
        const float decCoeff = onePoleCoeff (s.decay, sampleRate);
        const float relCoeff = onePoleCoeff (s.release * 0.35f, sampleRate);
        const float envCoeff = onePoleCoeff (s.decay, sampleRate);

        const int U = s.layerType == 0 ? 0 : std::clamp (s.unison, 1, maxUnison);
        const float mainGain = s.layerType == 0 ? 1.0f : 1.0f - s.layerMix * 0.6f;
        const float layerGain = U > 0 ? s.layerMix * 0.7f / std::sqrt ((float) U) : 0.0f;
        const float cutMod = centsToRatio (filterCents);
        float ratio[maxUnison], panL[maxUnison], panR[maxUnison];
        for (int u = 0; u < U; ++u)
        {
            const float sp = U > 1 ? (float) u / (float) (U - 1) * 2.0f - 1.0f : 0.0f;
            ratio[u] = centsToRatio (sp * s.detuneCents);
            const float pan = sp * s.spread; // -1..1
            panL[u] = std::sqrt (0.5f * (1.0f - pan)) * layerGain;
            panR[u] = std::sqrt (0.5f * (1.0f + pan)) * layerGain;
        }

        for (int i = 0; i < n; ++i)
        {
            pitch += (targetPitch - pitch) * glideCoeff;
            const float f0 = midiToHz (pitch + bendSemis);

            // scanner
            scanPhase += f0 / sr;
            if (scanPhase >= 1.0f) scanPhase -= std::floor (scanPhase);
            const float sc = mesh.read (scanPhase) * mainGain;
            float l = sc, r = sc;

            // unison layer
            for (int u = 0; u < U; ++u)
            {
                const float y = uni[u].next (f0 * ratio[u], sampleRate, s.layerType == 2);
                l += y * panL[u];
                r += y * panR[u];
            }

            // filter: top = cutoff * (1 + env*12) falling back to cutoff
            if ((i & 15) == 0)
            {
                envTime += 16.0f / sr;
                const float top = std::min (18000.0f, s.cutoff * (1.0f + s.filterEnv * 12.0f));
                const float fc = (s.cutoff + (top - s.cutoff) * envCut) * cutMod;
                f1.set (fc, s.res, sampleRate); f3.set (fc, s.res, sampleRate);
                const float q2 = std::max (0.5f, s.res * 0.4f);
                f2.set (fc, q2, sampleRate); f4.set (fc, q2, sampleRate);
            }
            if (envTime > 0.012f) envCut -= envCut * envCoeff;
            l = f2.process (f1.process (l));
            r = f4.process (f3.process (r));

            // amp envelope: 10 ms attack to peak, exponential decay to sustain, exponential release
            switch (stage)
            {
                case Stage::attack:  amp += peak * attackStep; if (amp >= peak) { amp = peak; stage = Stage::decay; } break;
                case Stage::decay:   amp += (sustain - amp) * decCoeff; break;
                case Stage::release: amp -= amp * relCoeff; if (amp < 1.0e-4f) { kill(); return; } break;
                case Stage::idle:    return;
            }

            left[i] += l * amp;
            right[i] += r * amp;
        }
    }

private:
    enum class Stage { idle, attack, decay, release };
    Stage stage = Stage::idle;
    double sampleRate = 48000.0;
    float pitch = 60.0f, targetPitch = 60.0f, scanPhase = 0.0f;
    float amp = 0.0f, peak = 1.0f, sustain = 0.4f, envCut = 0.0f, envTime = 0.0f;
    BlepOsc uni[maxUnison];
    SvfLowpass f1, f2, f3, f4;
};
} // namespace mm

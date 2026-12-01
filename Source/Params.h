#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// All plugin parameters in one place. Presets are not parameters: loading one sets the parameters below.
// Ranges and defaults follow the browser prototype (gui/note-map.html).
namespace params
{
// ---- engine ----
inline constexpr auto engine      = "engine";      // Scan | Acid
inline constexpr auto glide       = "glide";       // pitch glides between notes (Glide mode) instead of retriggering
inline constexpr auto bendRange   = "bendRange";   // pitch bend range in semitones
inline constexpr auto master      = "master";

// ---- scanned mesh ----
inline constexpr auto stiffness   = "stiffness";
inline constexpr auto mass        = "mass";
inline constexpr auto damping     = "damping";
inline constexpr auto centring    = "centring";
inline constexpr auto bow         = "bow";
inline constexpr auto handForce   = "handForce";
inline constexpr auto drift       = "drift";

// ---- voice / layers ----
inline constexpr auto layerType   = "layerType";   // off | saw | square
inline constexpr auto layerMix    = "layerMix";
inline constexpr auto unison      = "unison";
inline constexpr auto detune      = "detune";
inline constexpr auto spread      = "spread";
inline constexpr auto cutoff      = "cutoff";
inline constexpr auto resonance   = "resonance";
inline constexpr auto filterEnv   = "filterEnv";
inline constexpr auto handMacro   = "handMacro";   // hand height -> filter
inline constexpr auto lfoRate     = "lfoRate";
inline constexpr auto lfoDepth    = "lfoDepth";
inline constexpr auto decay       = "decay";
inline constexpr auto release     = "release";

// ---- effects ----
inline constexpr auto drive       = "drive";
inline constexpr auto chorus      = "chorus";
inline constexpr auto delay       = "delay";
inline constexpr auto reverb      = "reverb";

// ---- acid ----
inline constexpr auto acidWave    = "acidWave";    // saw | square
inline constexpr auto acidCutoff  = "acidCutoff";
inline constexpr auto acidRes     = "acidRes";
inline constexpr auto acidEnv     = "acidEnv";
inline constexpr auto acidAccent  = "acidAccent";
inline constexpr auto acidDecay   = "acidDecay";
inline constexpr auto acidHand    = "acidHand";    // hand height -> cutoff
inline constexpr auto acidLevel   = "acidLevel";
inline constexpr auto seqOn       = "seqOn";       // looping acid pattern
inline constexpr auto seqBpm      = "seqBpm";
inline constexpr auto seqSync     = "seqSync";     // follow host tempo when available

inline const juce::StringArray meshPresetNames  { "Bowed string", "Bell", "Pad", "Plucked" };
inline const juce::StringArray soundPresetNames { "Dry", "Scan pad", "Glass bell", "Hollow lead", "Dirty scan" };

struct MeshPreset { float k, m, d, c, bow; };
inline constexpr MeshPreset meshPresets[] = {
    { 600.0f,  1.0f, 0.6f,  20.0f,  1.2f }, // Bowed string
    { 2200.0f, 0.6f, 0.12f, 300.0f, 0.0f }, // Bell
    { 120.0f,  3.0f, 1.2f,  4.0f,   0.3f }, // Pad
    { 900.0f,  1.0f, 1.8f,  40.0f,  0.0f }, // Plucked
};

struct SoundPreset
{
    int mesh; // index into meshPresets, -1 = leave mesh alone
    int layer; float mix, uni, det, spr, cut, res, env, drive, cho, dly, rev, lfoR, lfoD, drift, macro;
};
inline constexpr SoundPreset soundPresets[] = {
    { -1, 0, 0.0f,  1, 0,  0.0f, 12000, 0.7f, 0.0f, 0.0f, 0.0f, 0.0f,  0.1f,  0.2f,  0.0f,  0.0f, 0.4f }, // Dry
    {  2, 1, 0.5f,  5, 18, 0.8f, 1400,  3.0f, 0.3f, 0.0f, 0.5f, 0.2f,  0.6f,  0.15f, 0.5f,  0.5f, 0.8f }, // Scan pad
    {  1, 0, 0.0f,  1, 0,  0.0f, 9000,  1.0f, 0.2f, 0.0f, 0.3f, 0.35f, 0.5f,  0.3f,  0.1f,  0.2f, 0.5f }, // Glass bell
    {  0, 2, 0.35f, 3, 8,  0.5f, 900,   8.0f, 0.7f, 0.1f, 0.2f, 0.3f,  0.25f, 0.25f, 0.2f,  0.3f, 1.0f }, // Hollow lead
    {  3, 1, 0.4f,  2, 6,  0.3f, 2000,  6.0f, 0.5f, 0.7f, 0.0f, 0.15f, 0.15f, 0.4f,  0.15f, 0.3f, 0.8f }, // Dirty scan
};

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;

    auto f = [&l] (const char* id, const char* name, float lo, float hi, float def, float skewCentre = -1.0f, const char* unit = "")
    {
        NormalisableRange<float> r (lo, hi);
        if (skewCentre > 0.0f) r.setSkewForCentre (skewCentre);
        auto toText = [] (float v, int)
        {
            const float a = std::abs (v);
            return String (v, a >= 100.0f ? 0 : (a >= 10.0f ? 1 : 2));
        };
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
                                                     AudioParameterFloatAttributes().withLabel (unit)
                                                                                    .withStringFromValueFunction (toText)));
    };
    auto c = [&l] (const char* id, const char* name, StringArray items, int def)
    {
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def));
    };
    auto b = [&l] (const char* id, const char* name, bool def)
    {
        l.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def));
    };
    auto i = [&l] (const char* id, const char* name, int lo, int hi, int def)
    {
        l.add (std::make_unique<AudioParameterInt> (ParameterID { id, 1 }, name, lo, hi, def));
    };

    c (engine, "Engine", { "Scan", "Acid" }, 0);
    b (glide, "Glide", true);
    i (bendRange, "Bend range", 1, 12, 2);
    f (master, "Master", 0.0f, 1.0f, 0.8f);

    f (stiffness, "Stiffness", 20.0f, 3000.0f, 600.0f, 600.0f);
    f (mass, "Mass", 0.2f, 5.0f, 1.0f, 1.0f);
    f (damping, "Damping", 0.0f, 5.0f, 0.6f, 1.0f);
    f (centring, "Centring force", 0.0f, 500.0f, 20.0f, 50.0f);
    f (bow, "Bow", 0.0f, 3.0f, 1.2f);
    f (handForce, "Hand push", 0.0f, 3.0f, 1.0f);
    f (drift, "Mesh drift", 0.0f, 1.0f, 0.0f);

    c (layerType, "Layer", { "Off", "Saw", "Square" }, 0);
    f (layerMix, "Layer level", 0.0f, 1.0f, 0.0f);
    i (unison, "Unison voices", 1, 7, 1);
    f (detune, "Detune", 0.0f, 50.0f, 0.0f, -1.0f, "ct");
    f (spread, "Stereo spread", 0.0f, 1.0f, 0.0f);
    f (cutoff, "Filter cutoff", 80.0f, 12000.0f, 12000.0f, 1500.0f, "Hz");
    f (resonance, "Resonance", 0.5f, 20.0f, 0.7f, 4.0f);
    f (filterEnv, "Filter envelope", 0.0f, 1.0f, 0.0f);
    f (handMacro, "Hand height -> filter", 0.0f, 1.0f, 0.4f);
    f (lfoRate, "LFO rate", 0.02f, 4.0f, 0.2f, 0.5f, "Hz");
    f (lfoDepth, "LFO depth", 0.0f, 1.0f, 0.0f);
    f (decay, "Decay", 0.02f, 2.0f, 0.25f, 0.3f, "s");
    f (release, "Release", 0.01f, 3.0f, 0.12f, 0.3f, "s");

    f (drive, "Drive", 0.0f, 1.0f, 0.0f);
    f (chorus, "Chorus", 0.0f, 1.0f, 0.0f);
    f (delay, "Delay", 0.0f, 1.0f, 0.0f);
    f (reverb, "Reverb", 0.0f, 1.0f, 0.1f);

    c (acidWave, "Acid wave", { "Saw", "Square" }, 0);
    f (acidCutoff, "Acid cutoff", 60.0f, 3000.0f, 320.0f, 500.0f, "Hz");
    f (acidRes, "Acid resonance", 1.0f, 25.0f, 14.0f);
    f (acidEnv, "Acid env mod", 0.0f, 1.0f, 0.6f);
    f (acidAccent, "Acid accent", 0.0f, 1.0f, 0.6f);
    f (acidDecay, "Acid decay", 0.05f, 0.8f, 0.22f, -1.0f, "s");
    b (acidHand, "Acid hand -> cutoff", true);
    f (acidLevel, "Acid level", 0.0f, 1.0f, 0.7f);
    b (seqOn, "Acid pattern", false);
    f (seqBpm, "Pattern tempo", 70.0f, 160.0f, 124.0f, -1.0f, "BPM");
    b (seqSync, "Pattern follows host tempo", true);

    return l;
}
} // namespace params

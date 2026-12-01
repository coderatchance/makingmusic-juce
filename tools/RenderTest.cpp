// Offline smoke test: plays a short gesture through every sound preset and the acid voice,
// checks the output is finite, not silent and not clipping, and writes WAV files to listen to.
// Build: cmake -B build -DMM_BUILD_TESTS=ON && cmake --build build --target ScanSynthRenderTest
#include "PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>

namespace
{
struct Result { float peak = 0.0f; bool finite = true; };

Result render (ScanSynthProcessor& proc, const juce::File& out, bool acidEngine, bool seq)
{
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    const int total = (int) (sr * 4.0);
    proc.setRateAndBufferSizeDetails (sr, block);
    proc.prepareToPlay (sr, block);
    proc.apvts.getParameter (params::engine)->setValueNotifyingHost (acidEngine ? 1.0f : 0.0f);
    proc.apvts.getParameter (params::seqOn)->setValueNotifyingHost (seq ? 1.0f : 0.0f);

    juce::AudioBuffer<float> all (2, total), buf (2, block);
    Result res;
    for (int pos = 0; pos < total; pos += block)
    {
        const double t = pos / sr;
        juce::MidiBuffer midi;
        // hand A sweeps along the strip at height 0.7, strikes notes, glides, lifts
        const float handPos = (float) (0.2 + 0.6 * t / 4.0);
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 16, (int) (handPos * 127)), 0);
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 17, t < 3.0 ? 90 : 0), 0);
        // hand B appears halfway
        midi.addEvent (juce::MidiMessage::controllerEvent (2, 18, 100), 0);
        midi.addEvent (juce::MidiMessage::controllerEvent (2, 19, t > 2.0 && t < 3.0 ? 110 : 0), 0);
        auto at = [&] (double s) { return pos <= (int) (s * sr) && (int) (s * sr) < pos + block; };
        if (at (0.1)) midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.9f), 10);
        if (at (0.8)) midi.addEvent (juce::MidiMessage::noteOn (1, 64, 0.7f), 20);
        if (at (0.8)) midi.addEvent (juce::MidiMessage::noteOff (1, 60), 21);
        if (at (1.5)) midi.addEvent (juce::MidiMessage::noteOff (1, 64), 30);
        if (at (2.0)) midi.addEvent (juce::MidiMessage::noteOn (2, 67, 1.0f), 0);
        if (at (2.1)) midi.addEvent (juce::MidiMessage::noteOn (1, 55, 0.5f), 0);
        if (at (2.9)) { midi.addEvent (juce::MidiMessage::noteOff (2, 67), 0); midi.addEvent (juce::MidiMessage::noteOff (1, 55), 1); }
        midi.addEvent (juce::MidiMessage::pitchWheel (1, 8192 + (int) (2000 * std::sin (t * 6.0))), 5);

        buf.clear();
        proc.processBlock (buf, midi);
        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < block; ++i)
            {
                const float v = buf.getSample (c, i);
                if (! std::isfinite (v)) res.finite = false;
                res.peak = std::max (res.peak, std::abs (v));
            }
            all.copyFrom (c, pos, buf, c, 0, block);
        }
    }

    juce::WavAudioFormat wav;
    out.deleteFile();
    if (auto stream = std::unique_ptr<juce::OutputStream> (out.createOutputStream().release()))
        if (auto w = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (stream.get(), sr, 2, 16, {}, 0)))
        {
            stream.release();
            w->writeFromAudioSampleBuffer (all, 0, total);
        }
    return res;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File dir = argc > 1 ? juce::File (argv[1]) : juce::File::getCurrentWorkingDirectory().getChildFile ("renders");
    dir.createDirectory();

    ScanSynthProcessor proc;
    int failures = 0;
    auto check = [&] (const juce::String& name, Result r)
    {
        const bool ok = r.finite && r.peak > 0.01f && r.peak <= 1.0f;
        std::cout << (ok ? "ok    " : "FAIL  ") << name << "  peak " << r.peak << (r.finite ? "" : "  NaN!") << "\n";
        failures += ok ? 0 : 1;
    };

    for (int s = 0; s < params::soundPresetNames.size(); ++s)
        for (int m = 0; m < params::meshPresetNames.size(); ++m)
        {
            proc.loadSoundPreset (s, false);
            proc.loadMeshPreset (m, false);
            const auto name = params::soundPresetNames[s] + " + " + params::meshPresetNames[m];
            check (name, render (proc, dir.getChildFile (name.replace (" ", "_") + ".wav"), false, false));
        }
    proc.loadSoundPreset (0, false);
    check ("Acid live", render (proc, dir.getChildFile ("Acid_live.wav"), true, false));
    check ("Acid pattern", render (proc, dir.getChildFile ("Acid_pattern.wav"), true, true));
    std::cout << (failures == 0 ? "all passed" : "FAILURES: " + std::to_string (failures)) << "\n";
    return failures == 0 ? 0 : 1;
}

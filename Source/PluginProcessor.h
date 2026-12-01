#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include "Params.h"
#include "MidiMap.h"
#include "dsp/ScanMesh.h"
#include "dsp/ScanVoice.h"
#include "dsp/AcidVoice.h"
#include "dsp/FxChain.h"

class ScanSynthProcessor : public juce::AudioProcessor,
                           private juce::AsyncUpdater
{
public:
    ScanSynthProcessor();
    ~ScanSynthProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;

    // Message thread only. Sets the preset's parameter values and tells the STM32 (unless it came from there).
    void loadMeshPreset (int index, bool tellHardware = true);
    void loadSoundPreset (int index, bool tellHardware = true);
    int getMeshPreset() const;
    int getSoundPreset() const;

    // The editor plays the instrument through this (mouse = hand), using the same MIDI as the STM32.
    juce::MidiMessageCollector uiMidi;

    // Snapshot for the editor's 60 Hz timer. Written by the audio thread, read by the UI.
    struct Display
    {
        std::array<std::atomic<float>, mm::numBoards> shape {};
        std::atomic<float> handPos[2] { 0.0f, 0.0f }, handZ[2] { 0.0f, 0.0f };
        std::atomic<int> voices { 0 }, seqStep { -1 };
    } display;

private:
    void handleAsyncUpdate() override;
    void setParam (const char* id, float value);

    void handleMidi (const juce::MidiMessage&);
    void noteOn (int channel, int note, float velocity01);
    void noteOff (int channel, int note);
    void renderChunk (float* l, float* r, int n);
    int handForChannel (int channel) const;
    float handZ (int hand) const;

    float p (const char* id) const { return apvts.getRawParameterValue (id)->load(); }

    double sampleRate = 48000.0;
    mm::ScanMesh mesh;
    std::array<mm::ScanVoice, 8> voices;
    mm::AcidVoice acid;
    mm::AcidSequencer sequencer;
    mm::FxChain fx;
    mm::VoiceSettings vs;
    mm::AcidSettings as;

    // hands: raw targets from CC, smoothed values used by the sound
    mm::Hand handTarget[2], hand[2];
    int ccMsb[4] {}, ccLsb[4] {};
    float bend = 0.0f;
    uint64_t noteCounter = 0;

    // mono acid note stack (last-note priority)
    std::array<int, 16> acidStack {};
    int acidStackSize = 0;

    float lfoPhase = 0.0f;
    int lastEngine = -1;
    std::atomic<int> sendMesh { -1 }, sendSound { -1 };       // UI -> STM32
    std::atomic<int> receivedMesh { -1 }, receivedSound { -1 }; // STM32 -> UI

    juce::AudioBuffer<float> work;
    juce::MidiBuffer uiBuffer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScanSynthProcessor)
};

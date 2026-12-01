#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

// Live view of the mesh. The mouse acts as hand A: hover = hand over the strip (pushes the mesh),
// press = strike (note on), drag = move / glissando, release = lift. It sends the same MIDI the STM32 sends.
class StringView : public juce::Component
{
public:
    explicit StringView (ScanSynthProcessor& p) : proc (p) {}

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    int baseNote = 60; // board 1 plays this note, chromatic upwards

private:
    void sendHand (juce::Point<float> pt, bool pressed);
    void send (const juce::MidiMessage& m);
    int boardAt (float x) const;

    ScanSynthProcessor& proc;
    int heldNote = -1;
};

class ScanSynthEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ScanSynthEditor (ScanSynthProcessor&);
    ~ScanSynthEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void buildControls();

    ScanSynthProcessor& proc;
    StringView stringView;

    juce::OwnedArray<juce::TextButton> meshButtons, soundButtons;
    juce::Label meshLabel, soundLabel, hint;

    struct Control
    {
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<juce::Component> widget;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> cAtt;
    };
    struct Group { std::unique_ptr<juce::Label> title; std::vector<std::unique_ptr<Control>> controls; };
    std::vector<Group> groups;

    juce::Component controlsArea;
    juce::Viewport viewport;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScanSynthEditor)
};

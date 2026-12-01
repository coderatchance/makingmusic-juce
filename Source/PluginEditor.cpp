#include "PluginEditor.h"

namespace
{
const juce::Colour bg (0xff15171b), panel (0xff1d2026), grid (0xff2a2e35), text (0xffeef0f3), dim (0xff8d949e);
const juce::Colour handColour[2] = { juce::Colour (0xff47d1c4), juce::Colour (0xffff9f43) };
constexpr int waveWidth = 230;

juce::String noteName (int m)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[m % 12]) + juce::String (m / 12 - 1);
}
} // namespace

// ============================================================== StringView

int StringView::boardAt (float x) const
{
    const float w = (float) (getWidth() - waveWidth);
    return juce::jlimit (0, mm::numBoards - 1, (int) (x / w * mm::numBoards));
}

void StringView::send (const juce::MidiMessage& m)
{
    auto msg = m;
    msg.setTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001);
    proc.uiMidi.addMessageToQueue (msg);
}

void StringView::sendHand (juce::Point<float> pt, bool pressed)
{
    const float w = (float) (getWidth() - waveWidth), h = (float) getHeight();
    const float pos = juce::jlimit (0.0f, 1.0f, pt.x / w);
    // height: top of the view = close to the sensor. Hovering never goes past 0.5, pressing is a strike.
    const float zRaw = juce::jlimit (0.0f, 1.0f, 1.0f - pt.y / h);
    const float z = pressed ? juce::jmax (0.6f, zRaw) : zRaw * 0.5f;
    send (juce::MidiMessage::controllerEvent (1, midimap::handPosCC[0], juce::jlimit (0, 127, (int) std::round (pos * 127.0f))));
    send (juce::MidiMessage::controllerEvent (1, midimap::handZCC[0], juce::jlimit (0, 127, (int) std::round (z * 127.0f))));
}

void StringView::mouseMove (const juce::MouseEvent& e)
{
    if (e.x < getWidth() - waveWidth) sendHand (e.position, false);
}

void StringView::mouseExit (const juce::MouseEvent&)
{
    if (heldNote < 0) send (juce::MidiMessage::controllerEvent (1, midimap::handZCC[0], 0));
}

void StringView::mouseDown (const juce::MouseEvent& e)
{
    if (e.x >= getWidth() - waveWidth) return;
    sendHand (e.position, true);
    heldNote = baseNote + boardAt (e.position.x);
    // velocity from how high you click: lower = harder dip
    const float vel = juce::jlimit (0.3f, 1.0f, 0.4f + 0.6f * e.position.y / (float) getHeight());
    send (juce::MidiMessage::noteOn (1, heldNote, vel));
}

void StringView::mouseDrag (const juce::MouseEvent& e)
{
    if (heldNote < 0) return;
    sendHand (e.position, true);
    const int n = baseNote + boardAt (e.position.x);
    if (n != heldNote)
    {
        // new note first, then release the old one: in Glide mode the sounding voice glides over
        send (juce::MidiMessage::noteOn (1, n, 0.75f));
        send (juce::MidiMessage::noteOff (1, heldNote));
        heldNote = n;
    }
}

void StringView::mouseUp (const juce::MouseEvent& e)
{
    if (heldNote >= 0) send (juce::MidiMessage::noteOff (1, heldNote));
    heldNote = -1;
    sendHand (e.position, false);
}

void StringView::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const float w = area.getWidth() - (float) waveWidth, h = area.getHeight();
    const float boardsH = 34.0f, top = 6.0f, meshH = h - boardsH - top;
    const float mid = top + meshH * 0.5f, sy = meshH * 0.3f;
    const float bw = w / mm::numBoards;

    g.fillAll (panel);

    std::array<float, mm::numBoards> s {};
    for (size_t i = 0; i < s.size(); ++i) s[i] = proc.display.shape[i].load (std::memory_order_relaxed);
    mm::Hand hands[2];
    for (int k = 0; k < 2; ++k)
        hands[k] = { proc.display.handPos[k].load (std::memory_order_relaxed), proc.display.handZ[k].load (std::memory_order_relaxed) };

    // hand columns: how strongly each board sees each hand
    for (int k = 0; k < 2; ++k)
        for (int i = 0; i < mm::numBoards; ++i)
        {
            const float z = mm::boardZ (hands[k], i);
            if (z <= mm::handThreshold) continue;
            g.setColour (handColour[k].withAlpha (0.22f));
            g.fillRect (juce::Rectangle<float> ((float) i * bw + 2.0f, top, bw - 4.0f, meshH * z * 0.5f));
        }

    // strike line (prototype: aim above, dip below to strike)
    g.setColour (dim.withAlpha (0.5f));
    const float strikeY = top + meshH * (1.0f - 0.6f);
    const float dashes[] = { 4.0f, 4.0f };
    g.drawDashedLine ({ 0.0f, strikeY, w, strikeY }, dashes, 2, 1.0f);
    g.setFont (11.0f);
    g.drawText ("strike line", juce::Rectangle<float> (4.0f, strikeY - 15.0f, 90.0f, 14.0f), juce::Justification::left);

    // rest line + mesh
    g.setColour (grid);
    g.drawHorizontalLine ((int) mid, 0.0f, w);
    auto xs = [bw] (int i) { return bw * ((float) i + 0.5f); };
    auto ys = [&] (int i) { return mid + juce::jlimit (-1.5f, 1.5f, s[(size_t) i]) * sy; };
    juce::Path path;
    for (int i = 0; i < mm::numBoards; ++i)
        i == 0 ? path.startNewSubPath (xs (i), ys (i)) : path.lineTo (xs (i), ys (i));
    g.setColour (dim);
    g.strokePath (path, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));
    // closed loop: the last mass connects back to the first
    const float wrapY = (ys (mm::numBoards - 1) + ys (0)) * 0.5f;
    g.drawDashedLine ({ xs (mm::numBoards - 1), ys (mm::numBoards - 1), w, wrapY }, dashes, 2, 1.0f);
    g.drawDashedLine ({ 0.0f, wrapY, xs (0), ys (0) }, dashes, 2, 1.0f);
    for (int i = 0; i < mm::numBoards; ++i)
    {
        juce::Colour c = text;
        for (int k = 0; k < 2; ++k)
            if (mm::boardZ (hands[k], i) > mm::handThreshold) c = handColour[k];
        g.setColour (c);
        g.fillEllipse (xs (i) - 5.0f, ys (i) - 5.0f, 10.0f, 10.0f);
    }

    // boards
    for (int i = 0; i < mm::numBoards; ++i)
    {
        auto r = juce::Rectangle<float> ((float) i * bw + 2.0f, h - boardsH + 2.0f, bw - 4.0f, boardsH - 4.0f);
        g.setColour (bg);
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (dim);
        g.setFont (11.0f);
        g.drawText ("S" + juce::String (i + 1), r.removeFromTop (r.getHeight() * 0.5f), juce::Justification::centred);
        g.setColour (text);
        g.drawText (noteName (baseNote + i), r, juce::Justification::centred);
    }

    // scanned waveform: one period, as the scanner reads it
    auto wr = juce::Rectangle<float> (w + 10.0f, top, (float) waveWidth - 16.0f, h - top - 8.0f);
    g.setColour (bg);
    g.fillRoundedRectangle (wr, 4.0f);
    g.setColour (grid);
    g.drawHorizontalLine ((int) wr.getCentreY(), wr.getX(), wr.getRight());
    juce::Path wave;
    constexpr int pts = 128;
    for (int j = 0; j <= pts; ++j)
    {
        const float pp = (float) (j % pts) / pts * mm::numBoards;
        const int i0 = (int) pp;
        const float fr = pp - (float) i0;
        const float v = s[(size_t) i0] + (s[(size_t) ((i0 + 1) % mm::numBoards)] - s[(size_t) i0]) * fr;
        const float x = wr.getX() + wr.getWidth() * (float) j / pts;
        const float y = wr.getCentreY() - juce::jlimit (-1.2f, 1.2f, v) * wr.getHeight() * 0.4f;
        j == 0 ? wave.startNewSubPath (x, y) : wave.lineTo (x, y);
    }
    g.setColour (handColour[0]);
    g.strokePath (wave, juce::PathStrokeType (2.0f));
    g.setColour (dim);
    g.drawText ("scanned wave", wr.reduced (6.0f), juce::Justification::topLeft);
    g.drawText ("voices " + juce::String (proc.display.voices.load()), wr.reduced (6.0f), juce::Justification::bottomLeft);
}

// ============================================================== Editor

ScanSynthEditor::ScanSynthEditor (ScanSynthProcessor& p)
    : AudioProcessorEditor (&p), proc (p), stringView (p)
{
    addAndMakeVisible (stringView);

    meshLabel.setText ("Mesh", juce::dontSendNotification);
    soundLabel.setText ("Sound", juce::dontSendNotification);
    for (auto* l : { &meshLabel, &soundLabel }) { l->setColour (juce::Label::textColourId, dim); addAndMakeVisible (l); }

    for (int i = 0; i < params::meshPresetNames.size(); ++i)
    {
        auto* b = meshButtons.add (new juce::TextButton (params::meshPresetNames[i]));
        b->setClickingTogglesState (false);
        b->onClick = [this, i] { proc.loadMeshPreset (i); };
        addAndMakeVisible (b);
    }
    for (int i = 0; i < params::soundPresetNames.size(); ++i)
    {
        auto* b = soundButtons.add (new juce::TextButton (params::soundPresetNames[i]));
        b->onClick = [this, i] { proc.loadSoundPreset (i); };
        addAndMakeVisible (b);
    }

    hint.setText ("Mouse = hand A: hover pushes the mesh, click below to strike (lower = harder), drag for glissando. "
                  "MIDI: notes + CC16/17 (hand A X/Z), CC18/19 (hand B).", juce::dontSendNotification);
    hint.setColour (juce::Label::textColourId, dim);
    hint.setFont (juce::FontOptions (12.0f));
    addAndMakeVisible (hint);

    buildControls();
    viewport.setViewedComponent (&controlsArea, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    setSize (1120, 800);
    startTimerHz (60);
}

ScanSynthEditor::~ScanSynthEditor() { stopTimer(); }

void ScanSynthEditor::buildControls()
{
    using namespace params;
    const std::vector<std::pair<juce::String, std::vector<const char*>>> layout = {
        { "Play",    { engine, glide, bendRange, master } },
        { "Mesh",    { stiffness, mass, damping, centring, bow, handForce, drift } },
        { "Voice",   { layerType, layerMix, unison, detune, spread, cutoff, resonance, filterEnv, handMacro, lfoRate, lfoDepth, decay, release } },
        { "Effects", { params::drive, chorus, params::delay, params::reverb } },
        { "Acid",    { acidWave, acidCutoff, acidRes, acidEnv, acidAccent, acidDecay, acidHand, acidLevel, seqOn, seqBpm, seqSync } },
    };

    for (auto& [title, ids] : layout)
    {
        Group gr;
        gr.title = std::make_unique<juce::Label> (juce::String(), title);
        gr.title->setFont (juce::FontOptions (14.0f, juce::Font::bold));
        gr.title->setColour (juce::Label::textColourId, text);
        controlsArea.addAndMakeVisible (*gr.title);
        for (auto* id : ids)
        {
            auto* prm = proc.apvts.getParameter (id);
            if (prm == nullptr) { jassertfalse; continue; }
            auto c = std::make_unique<Control>();
            c->label = std::make_unique<juce::Label> (juce::String(), prm->getName (40));
            c->label->setJustificationType (juce::Justification::centredTop);
            c->label->setFont (juce::FontOptions (11.5f));
            c->label->setColour (juce::Label::textColourId, dim);
            c->label->setMinimumHorizontalScale (0.7f);

            if (dynamic_cast<juce::AudioParameterBool*> (prm) != nullptr)
            {
                auto t = std::make_unique<juce::ToggleButton> ("");
                c->bAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, id, *t);
                c->widget = std::move (t);
            }
            else if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (prm))
            {
                auto cb = std::make_unique<juce::ComboBox>();
                cb->addItemList (ch->choices, 1);
                c->cAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, id, *cb);
                c->widget = std::move (cb);
            }
            else
            {
                auto s = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
                s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 68, 16);
                s->setColour (juce::Slider::rotarySliderFillColourId, handColour[0]);
                c->sAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, *s);
                c->widget = std::move (s);
            }
            controlsArea.addAndMakeVisible (*c->label);
            controlsArea.addAndMakeVisible (*c->widget);
            gr.controls.push_back (std::move (c));
        }
        groups.push_back (std::move (gr));
    }
}

void ScanSynthEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    g.setColour (text);
    g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    g.drawText ("Makingmusic Scan Synth", 14, 8, 215, 28, juce::Justification::centredLeft);
}

void ScanSynthEditor::resized()
{
    auto r = getLocalBounds().reduced (12, 8);
    auto top = r.removeFromTop (30);
    top.removeFromLeft (215);
    meshLabel.setBounds (top.removeFromLeft (42));
    for (auto* b : meshButtons) { b->setBounds (top.removeFromLeft (82).reduced (2, 0)); }
    top.removeFromLeft (14);
    soundLabel.setBounds (top.removeFromLeft (48));
    for (auto* b : soundButtons) { b->setBounds (top.removeFromLeft (84).reduced (2, 0)); }

    r.removeFromTop (8);
    stringView.setBounds (r.removeFromTop (300));
    hint.setBounds (r.removeFromTop (24));
    r.removeFromTop (4);
    viewport.setBounds (r);

    // controls: one row per group, knobs flowing left to right
    const int cellW = 78, cellH = 96, titleW = 70;
    const int width = r.getWidth() - viewport.getScrollBarThickness();
    const int perRow = juce::jmax (1, (width - titleW) / cellW);
    int y = 0;
    for (auto& gr : groups)
    {
        int col = 0;
        gr.title->setBounds (0, y + 4, titleW, 24);
        for (auto& c : gr.controls)
        {
            if (col == perRow) { col = 0; y += cellH; }
            auto cell = juce::Rectangle<int> (titleW + col * cellW, y, cellW, cellH).reduced (3);
            c->label->setBounds (cell.removeFromTop (28));
            if (dynamic_cast<juce::Slider*> (c->widget.get()) != nullptr) c->widget->setBounds (cell);
            else c->widget->setBounds (cell.withSizeKeepingCentre (cell.getWidth(), 26));
            ++col;
        }
        y += cellH + 6;
    }
    controlsArea.setSize (width, y);
}

void ScanSynthEditor::timerCallback()
{
    stringView.repaint();

    // highlight the active preset (it can also change from the STM32 or a saved session)
    const int m = proc.getMeshPreset(), s = proc.getSoundPreset();
    for (int i = 0; i < meshButtons.size(); ++i)
        meshButtons[i]->setColour (juce::TextButton::buttonColourId, i == m ? handColour[0].darker (0.6f) : panel);
    for (int i = 0; i < soundButtons.size(); ++i)
        soundButtons[i]->setColour (juce::TextButton::buttonColourId, i == s ? handColour[0].darker (0.6f) : panel);
}

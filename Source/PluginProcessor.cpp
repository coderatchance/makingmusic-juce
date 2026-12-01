#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace params;

ScanSynthProcessor::ScanSynthProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "MakingMusicScanSynth", createLayout())
{
    apvts.state.setProperty ("meshPreset", 0, nullptr);
    apvts.state.setProperty ("soundPreset", 0, nullptr);
}

ScanSynthProcessor::~ScanSynthProcessor() { cancelPendingUpdate(); }

bool ScanSynthProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void ScanSynthProcessor::prepareToPlay (double sr, int samplesPerBlock)
{
    sampleRate = sr;
    mesh.prepare (sr);
    for (auto& v : voices) { v.prepare (sr); v.kill(); }
    acid.prepare (sr);
    sequencer.prepare (sr);
    fx.prepare (sr, samplesPerBlock);
    work.setSize (2, samplesPerBlock, false, true, true);
    uiBuffer.ensureSize (1024);
    uiMidi.reset (sr);
    acidStackSize = 0;
    for (int h = 0; h < 2; ++h) hand[h] = handTarget[h];
}

// ---------------------------------------------------------------- presets (message thread)

void ScanSynthProcessor::setParam (const char* id, float value)
{
    if (auto* prm = apvts.getParameter (id))
        prm->setValueNotifyingHost (prm->convertTo0to1 (value));
}

void ScanSynthProcessor::loadMeshPreset (int index, bool tellHardware)
{
    if (index < 0 || index >= (int) std::size (meshPresets)) return;
    const auto& m = meshPresets[index];
    setParam (stiffness, m.k); setParam (mass, m.m); setParam (damping, m.d);
    setParam (centring, m.c); setParam (bow, m.bow);
    apvts.state.setProperty ("meshPreset", index, nullptr);
    if (tellHardware) sendMesh = index;
}

void ScanSynthProcessor::loadSoundPreset (int index, bool tellHardware)
{
    if (index < 0 || index >= (int) std::size (soundPresets)) return;
    const auto& s = soundPresets[index];
    if (s.mesh >= 0) loadMeshPreset (s.mesh, tellHardware);
    setParam (layerType, (float) s.layer); setParam (layerMix, s.mix); setParam (unison, s.uni);
    setParam (detune, s.det); setParam (spread, s.spr); setParam (cutoff, s.cut); setParam (resonance, s.res);
    setParam (filterEnv, s.env); setParam (params::drive, s.drive); setParam (chorus, s.cho);
    setParam (params::delay, s.dly); setParam (params::reverb, s.rev); setParam (lfoRate, s.lfoR);
    setParam (lfoDepth, s.lfoD); setParam (drift, s.drift); setParam (handMacro, s.macro);
    apvts.state.setProperty ("soundPreset", index, nullptr);
    if (tellHardware) sendSound = index;
}

int ScanSynthProcessor::getMeshPreset() const  { return (int) apvts.state.getProperty ("meshPreset", 0); }
int ScanSynthProcessor::getSoundPreset() const { return (int) apvts.state.getProperty ("soundPreset", 0); }

void ScanSynthProcessor::handleAsyncUpdate()
{
    // preset changes requested by the STM32 over MIDI
    if (const int m = receivedMesh.exchange (-1); m >= 0) loadMeshPreset (m, false);
    if (const int s = receivedSound.exchange (-1); s >= 0) loadSoundPreset (s, false);
}

// ---------------------------------------------------------------- MIDI

int ScanSynthProcessor::handForChannel (int channel) const
{
    if (channel == 1) return 0;
    if (channel == 2) return 1;
    return handTarget[1].z > handTarget[0].z ? 1 : 0;
}

float ScanSynthProcessor::handZ (int h) const { return hand[h].z; }

void ScanSynthProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn())
        noteOn (m.getChannel(), m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff())
        noteOff (m.getChannel(), m.getNoteNumber());
    else if (m.isPitchWheel())
        bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f * p (bendRange);
    else if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        for (auto& v : voices) v.release();
        acidStackSize = 0;
        acid.noteOff (0.03f);
    }
    else if (m.isController())
    {
        const int cc = m.getControllerNumber(), val = m.getControllerValue();
        for (int h = 0; h < 2; ++h)
        {
            for (int axis = 0; axis < 2; ++axis)
            {
                const int msbCC = axis == 0 ? midimap::handPosCC[h] : midimap::handZCC[h];
                const int slot = h * 2 + axis;
                bool changed = false;
                if (cc == msbCC) { ccMsb[slot] = val; ccLsb[slot] = 0; changed = true; }
                else if (cc == msbCC + midimap::lsbOffset) { ccLsb[slot] = val; changed = true; }
                if (changed)
                {
                    const float v01 = (float) (ccMsb[slot] * 128 + ccLsb[slot]) / 16383.0f;
                    if (axis == 0) handTarget[h].pos = v01 * (float) mm::numBoards;
                    else           handTarget[h].z = v01;
                }
            }
        }
        if (m.getChannel() == midimap::syncChannel)
        {
            if (cc == midimap::meshPresetCC)  { receivedMesh = val;  triggerAsyncUpdate(); }
            if (cc == midimap::soundPresetCC) { receivedSound = val; triggerAsyncUpdate(); }
            if (cc == midimap::engineCC)
                if (auto* e = apvts.getParameter (params::engine))
                    e->setValueNotifyingHost (val > 0 ? 1.0f : 0.0f); // engine is a parameter; hosts accept this from the audio thread
        }
    }
}

void ScanSynthProcessor::noteOn (int channel, int note, float vel)
{
    if (vel <= 0.0f) { noteOff (channel, note); return; }
    const int h = handForChannel (channel);
    const bool useGlide = p (params::glide) > 0.5f;

    if (p (params::engine) < 0.5f)
    {
        // strike the mesh at the board under the hand (or a board derived from the note without a hand)
        const int board = handTarget[h].z > mm::handThreshold ? std::clamp ((int) handTarget[h].pos, 0, mm::numBoards - 1)
                                                               : note % mm::numBoards;
        mesh.kick (board, vel);

        // Glide mode: a new note on a channel that is still holding one glides there (glissando below the line).
        if (useGlide)
            for (auto& v : voices)
                if (v.held && v.channel == channel && v.isActive())
                {
                    v.start (note, channel, vel, (float) note, ++noteCounter, true);
                    return;
                }

        mm::ScanVoice* target = nullptr;
        for (auto& v : voices)
            if (! v.isActive()) { target = &v; break; }
        if (target == nullptr) // steal: oldest released voice first, then oldest held
            for (auto& v : voices)
                if (target == nullptr || (target->held && ! v.held) || (target->held == v.held && v.age < target->age))
                    target = &v;
        target->start (note, channel, vel, (float) note, ++noteCounter, false);
    }
    else
    {
        const bool legato = acidStackSize > 0;
        if (acidStackSize < (int) acidStack.size()) acidStack[(size_t) acidStackSize++] = note;
        acid.noteOn ((float) note, vel >= 0.78f, useGlide && legato, as);
    }
}

void ScanSynthProcessor::noteOff (int channel, int note)
{
    for (auto& v : voices)
        if (v.held && v.note == note && v.channel == channel)
            v.release();

    int w = 0;
    for (int i = 0; i < acidStackSize; ++i)
        if (acidStack[(size_t) i] != note) acidStack[(size_t) w++] = acidStack[(size_t) i];
    const bool removedTop = w != acidStackSize;
    acidStackSize = w;
    if (! removedTop) return;
    if (acidStackSize > 0) acid.noteOn ((float) acidStack[(size_t) acidStackSize - 1], false, true, as); // slide back
    else acid.noteOff (0.03f);
}

// ---------------------------------------------------------------- audio

void ScanSynthProcessor::renderChunk (float* l, float* r, int n)
{
    constexpr int sub = 16; // mesh and voices advance together in small steps
    const float handCoeff = mm::onePoleCoeff (0.015f, sampleRate);
    const bool scanEngine = p (params::engine) < 0.5f;
    const float macro = p (handMacro);
    const float lfoCents = p (lfoDepth) * 1800.0f * std::sin (mm::twoPi * lfoPhase);

    for (int start = 0; start < n; start += sub)
    {
        const int len = std::min (sub, n - start);
        for (int i = 0; i < len; ++i)
        {
            for (int h = 0; h < 2; ++h)
            {
                hand[h].pos += (handTarget[h].pos - hand[h].pos) * handCoeff;
                hand[h].z   += (handTarget[h].z - hand[h].z) * handCoeff;
            }
            mesh.tick (hand, 2);
        }

        const float maxZ = std::max (handZ (0), handZ (1));
        if (scanEngine)
        {
            for (auto& v : voices)
            {
                if (! v.isActive()) continue;
                const float z = handZ (handForChannel (v.channel));
                const float handCents = z > mm::handThreshold ? macro * (z - 0.5f) * 3600.0f : 0.0f;
                v.render (mesh, vs, handCents + lfoCents, bend, l + start, r + start, len);
            }
        }
        const float liveMul = p (acidHand) > 0.5f && maxZ > mm::handThreshold ? mm::centsToRatio ((maxZ - 0.5f) * 4800.0f) : 1.0f;
        acid.render (as, liveMul, l + start, r + start, len);
    }
}

void ScanSynthProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (work.getNumSamples() < n) work.setSize (2, n, false, false, true); // should not happen
    work.clear();

    // ---- parameters for this block
    mm::ScanMesh::Settings ms;
    ms.k = p (stiffness); ms.m = p (mass); ms.d = p (damping); ms.c = p (centring);
    ms.bow = p (bow); ms.handForce = p (handForce); ms.drift = p (drift);
    mesh.setSettings (ms);

    vs.layerType = (int) p (layerType); vs.layerMix = p (layerMix); vs.unison = (int) p (unison);
    vs.detuneCents = p (detune); vs.spread = p (spread); vs.cutoff = p (cutoff); vs.res = p (resonance);
    vs.filterEnv = p (filterEnv); vs.decay = p (decay); vs.release = p (release); vs.glide = p (params::glide) > 0.5f;

    as.square = p (acidWave) > 0.5f; as.cutoff = p (acidCutoff); as.res = p (acidRes); as.env = p (acidEnv);
    as.accent = p (acidAccent); as.decay = p (acidDecay); as.level = p (acidLevel);

    const int engineNow = p (params::engine) > 0.5f ? 1 : 0;
    if (engineNow != lastEngine && lastEngine >= 0)
    {
        for (auto& v : voices) v.release();
        acid.noteOff (0.03f);
        acidStackSize = 0;
    }

    lfoPhase += p (lfoRate) * (float) n / (float) sampleRate;
    lfoPhase -= std::floor (lfoPhase);

    // ---- MIDI from the editor (mouse hand) joins the host's MIDI
    uiBuffer.clear();
    uiMidi.removeNextBlockOfMessages (uiBuffer, n);
    if (! uiBuffer.isEmpty()) midi.addEvents (uiBuffer, 0, n, 0);

    // ---- render, sample-accurate between MIDI events
    float* l = work.getWritePointer (0);
    float* r = work.getWritePointer (1);
    int pos = 0;
    for (const auto meta : midi)
    {
        const int at = std::clamp (meta.samplePosition, 0, n);
        if (at > pos) { renderChunk (l + pos, r + pos, at - pos); pos = at; }
        handleMidi (meta.getMessage());
    }
    if (pos < n) renderChunk (l + pos, r + pos, n - pos);

    // ---- acid pattern
    float bpm = p (seqBpm);
    if (p (seqSync) > 0.5f)
        if (auto* ph = getPlayHead())
            if (auto pos2 = ph->getPosition())
                if (auto hostBpm = pos2->getBpm()) bpm = (float) *hostBpm;
    const float maxZ = std::max (handZ (0), handZ (1));
    const float seqMul = maxZ > mm::handThreshold ? 0.35f + 1.9f * maxZ : 1.0f;
    sequencer.render (p (seqOn) > 0.5f, bpm, 0, as, seqMul, l, r, n);

    // ---- effects, master, limiter
    mm::FxSettings fs { p (params::drive), p (chorus), p (params::delay), p (params::reverb), p (master) };
    fx.process (l, r, n, fs);

    if (buffer.getNumChannels() >= 2)
    {
        buffer.copyFrom (0, 0, work, 0, 0, n);
        buffer.copyFrom (1, 0, work, 1, 0, n);
        for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, n);
    }
    else if (buffer.getNumChannels() == 1)
    {
        buffer.copyFrom (0, 0, work, 0, 0, n);
        buffer.addFrom (0, 0, work, 1, 0, n);
        buffer.applyGain (0, 0, n, 0.5f);
    }

    // ---- MIDI out: only preset/engine sync for the STM32, never an echo of the input
    midi.clear();
    if (const int m = sendMesh.exchange (-1); m >= 0)
        midi.addEvent (juce::MidiMessage::controllerEvent (midimap::syncChannel, midimap::meshPresetCC, m), 0);
    if (const int s = sendSound.exchange (-1); s >= 0)
        midi.addEvent (juce::MidiMessage::controllerEvent (midimap::syncChannel, midimap::soundPresetCC, s), 0);
    if (engineNow != lastEngine)
        midi.addEvent (juce::MidiMessage::controllerEvent (midimap::syncChannel, midimap::engineCC, engineNow), 0);
    lastEngine = engineNow;

    // ---- snapshot for the editor
    const auto& sh = mesh.shape();
    for (size_t i = 0; i < sh.size(); ++i) display.shape[i].store (sh[i], std::memory_order_relaxed);
    for (int h = 0; h < 2; ++h)
    {
        display.handPos[h].store (hand[h].pos, std::memory_order_relaxed);
        display.handZ[h].store (hand[h].z, std::memory_order_relaxed);
    }
    int active = 0;
    for (auto& v : voices) active += v.isActive() ? 1 : 0;
    display.voices.store (active + (acid.isGateOn() ? 1 : 0), std::memory_order_relaxed);
    display.seqStep.store (sequencer.currentStep(), std::memory_order_relaxed);
}

// ---------------------------------------------------------------- state

void ScanSynthProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void ScanSynthProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* ScanSynthProcessor::createEditor() { return new ScanSynthEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ScanSynthProcessor(); }

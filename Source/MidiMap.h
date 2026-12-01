#pragma once

// MIDI contract between the STM32 master and this plugin. Keep in sync with the master firmware.
//
// STM32 -> plugin
//   Note On / Off          a strike (velocity = dip speed) and its release.
//                          Channel 1 = hand A, channel 2 = hand B (other channels: the nearest hand).
//   Pitch bend             bend / glide inside a note (range = "Bend range" parameter).
//   CC 16 / CC 17          hand A position along the strip (0 = left edge of board 1, 127 = right edge of board 16)
//                          and height Z (0 = no hand, 127 = closest).
//   CC 18 / CC 19          the same for hand B.
//   CC 48..51              optional 14-bit LSBs for CC 16..19 (standard MSB + 32 pairing).
//   CC 123                 all notes off.
//
// plugin -> STM32 (channel 16, sent when the value changes, so both screens show the same preset)
//   CC 20                  mesh preset index
//   CC 21                  sound preset index
//   CC 22                  engine (0 = scanned, 1 = acid)
namespace midimap
{
inline constexpr int handPosCC[2] = { 16, 18 };
inline constexpr int handZCC[2]   = { 17, 19 };
inline constexpr int lsbOffset    = 32;

inline constexpr int syncChannel     = 16;
inline constexpr int meshPresetCC    = 20;
inline constexpr int soundPresetCC   = 21;
inline constexpr int engineCC        = 22;
} // namespace midimap

# makingmusic-juce

Delam muško z IRV5.

JUCE plugin (VST3, AU na Macu, plus samostojna aplikacija) za brezdotični instrument:
16 senzorskih plošč IRV5 → STM32H750 master → USB-MIDI → ta plugin.
Zvok je prenesen iz brskalniškega prototipa (`gui/note-map.html`).

![Editor](docs/editor.png)

## Kaj je notri

- **Scanned synthesis**: 16 mas v zaprti zanki (ena na ploščo), povezanih z vzmetmi. Fizika teče s 1 kHz,
  gibanje strune je počasno (pod 15 Hz). Roka potiska mase pod sabo, "lok" (Bow) jih vzbuja, dokler je roka tam,
  udarec (note on) brcne struno. Skener jo bere z avdio frekvenco kot eno periodo valovne oblike.
  Preseti strune: Bowed string, Bell, Pad, Plucked.
- **Plasti**: unison saw/square (do 7 glasov, detune, stereo), dva resonančna nizkoprepustna filtra (24 dB)
  z ovojnico, LFO, višina roke → filter, mesh drift, drive, chorus, delay, reverb, kompresor + limiter.
  Zvočni preseti: Dry, Scan pad, Glass bell, Hollow lead, Dirty scan.
- **Acid glas** (303 slog): accent (močan udarec), slide (legato v Glide načinu), višina roke → cutoff,
  plus zanka 16 korakov (Acid pattern), ki sledi tempu gostitelja.
- **Brez prask**: vse spremembe parametrov in rok so zglajene, struna ima samodejno glasnost z gladenjem.
- **Editor**: živa struna in skenirana valovna oblika (60 Hz). Miška je roka A: premik nad struno jo potiska,
  klik je udarec (nižje = močneje), vlečenje je glissando. Tako lahko preizkusiš brez strojne opreme.

## MIDI dogovor s STM32

| Smer | Sporočilo | Pomen |
|---|---|---|
| STM32 → plugin | Note On/Off | udarec (velocity = hitrost potopa) in dvig. Kanal 1 = roka A, kanal 2 = roka B |
| | Pitch bend | bend znotraj note (obseg = parameter *Bend range*) |
| | CC 16 / 17 | roka A: položaj vzdolž traku (0 = levi rob S1, 127 = desni rob S16) / višina Z (0 = ni roke) |
| | CC 18 / 19 | roka B: enako |
| | CC 48–51 | neobvezni 14-bitni LSB za CC 16–19 |
| | CC 123 | vse note izklopi |
| plugin → STM32 | CC 20 / 21 / 22 na kanalu 16 | mesh preset / zvočni preset / engine (da oba zaslona kažeta isto). Enako sprejme tudi v obratni smeri. |

Definicije so v `Source/MidiMap.h`.

## Prevajanje

Potrebuješ CMake 3.22+ in Git. JUCE (9.0.6) se prenese sam ob prvem `cmake` klicu.

### Windows (Visual Studio 2022)

1. Namesti [Visual Studio 2022](https://visualstudio.microsoft.com/) z delovno obremenitvijo
   *Desktop development with C++* (vključuje CMake) in [Git](https://git-scm.com/).
2. V *Developer PowerShell for VS 2022*:
   ```powershell
   git clone https://github.com/coderatchance/makingmusic-juce.git
   cd makingmusic-juce
   cmake -B build -G "Visual Studio 17 2022" -DMM_BUILD_HOST=ON
   cmake --build build --config Release
   ```
3. Rezultati:
   - VST3: `build\MakingMusicScanSynth_artefacts\Release\VST3\Makingmusic Scan Synth.vst3`
     (kopiraj v `C:\Program Files\Common Files\VST3\`)
   - samostojna aplikacija: `build\MakingMusicScanSynth_artefacts\Release\Standalone\`
   - AudioPluginHost: `build\AudioPluginHost\AudioPluginHost_artefacts\Release\`

Lahko pa odpreš `build\MakingMusicScanSynth.sln` v Visual Studiu.

### macOS (Xcode)

1. Namesti Xcode (App Store) in CMake (`brew install cmake`).
2. V Terminalu:
   ```bash
   git clone https://github.com/coderatchance/makingmusic-juce.git
   cd makingmusic-juce
   cmake -B build -G Xcode -DMM_BUILD_HOST=ON
   cmake --build build --config Release
   ```
   Za hitrejši prevod samo za Apple Silicon dodaj `-DCMAKE_OSX_ARCHITECTURES=arm64`.
3. Rezultati v `build/MakingMusicScanSynth_artefacts/Release/`:
   - `VST3/Makingmusic Scan Synth.vst3` → kopiraj v `~/Library/Audio/Plug-Ins/VST3/`
   - `AU/Makingmusic Scan Synth.component` → kopiraj v `~/Library/Audio/Plug-Ins/Components/`
   - `Standalone/Makingmusic Scan Synth.app`

Ali pa odpri `build/MakingMusicScanSynth.xcodeproj` v Xcodu. Za AU v Logicu po kopiranju zaženi
`killall -9 AudioComponentRegistrar`, da ga sistem na novo zazna.

### Že prevedeno (GitHub Actions)

Vsak push zgradi plugin za Windows, macOS in Linux. Na zavihku **Actions** odpri zadnji zagon in
prenesi `MakingMusicScanSynth-Windows` ali `MakingMusicScanSynth-macOS`.
Na Macu nepodpisan plugin najprej odblokiraj:
`xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/"Makingmusic Scan Synth.vst3"`.

## Preizkus v AudioPluginHost

1. Zaženi AudioPluginHost (prevedi z `-DMM_BUILD_HOST=ON`, glej zgoraj).
2. *Options → Edit the list of available plug-ins → Scan for new or updated VST3 plug-ins*.
3. Desni klik na platno → *Makingmusic → Makingmusic Scan Synth*.
4. Poveži *MIDI Input* → plugin → *Audio Output*. Za MIDI vhod v *Options → Change audio device settings*
   izberi STM32 (ali katerokoli MIDI klaviaturo).
5. Dvoklik na plugin odpre editor. Brez strojne opreme igraj z miško po struni.

## Test brez zvočne kartice

```bash
cmake -B build -DMM_BUILD_TESTS=ON
cmake --build build --config Release --target ScanSynthRenderTest
```
Zaženi `ScanSynthRenderTest` (v `build/ScanSynthRenderTest_artefacts/...`). Odigra kratko gesto z obema rokama
skozi vse kombinacije presetov in acid glas, preveri, da izhod ni tih, ne vsebuje NaN in ne preseže 1.0,
in zapiše WAV datoteke v mapo `renders/`.

## Struktura

```
Source/
  Params.h            parametri, preseti (vrednosti iz prototipa)
  MidiMap.h           MIDI dogovor s STM32
  PluginProcessor.*   MIDI, roke, glasovi, render
  PluginEditor.*      struna, valovna oblika, gumbi
  dsp/ScanMesh.h      16-masna struna (fizika 1 kHz) + skener
  dsp/ScanVoice.h     glas: skener + unison plast + filter + ovojnica
  dsp/AcidVoice.h     303 glas in zanka 16 korakov
  dsp/FxChain.h       drive, chorus, delay, reverb, kompresor, limiter
tools/RenderTest.cpp  test brez zvočne kartice
```

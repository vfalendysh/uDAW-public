# Components and credits

[Documentation](../README.md#documentation) · [Application license](../LICENSE) · [Source for 0.7.50](https://github.com/vfalendysh/uDAW-public/tree/v0.7.50)

## Build inputs

The Windows build downloads these projects through CMake. The commit links identify the source revisions used for this beta. The portable package carries the corresponding notices in its `licenses` folder.

| Component | Release or revision | Source commit |
| --- | --- | --- |
| JUCE | 8.0.12 | [29396c22c933](https://github.com/juce-framework/JUCE/tree/29396c22c93392d6738e021b83196283d6e4d850) |
| Minihost | 5fd9e0746 | [5fd9e0746334](https://github.com/shakfu/minihost/tree/5fd9e07463343d38f16f8070281c390f28e628f1) |
| Ogg | v1.3.6 | [be05b13e98b0](https://github.com/xiph/ogg/tree/be05b13e98b048f0b5a0f5fa8ce514d56db5f822) |
| Opus | v1.6.1 | [22244de5a79b](https://github.com/xiph/opus/tree/22244de5a79bd1d6d623c32e72bf1954b56235be) |
| OpusFile | v0.12 | [a55c164e9891](https://github.com/xiph/opusfile/tree/a55c164e9891a9326188b7d4d216ec9a88373739) |
| Miniz | 3.1.2 | [77d0dce86277](https://github.com/richgel999/miniz/tree/77d0dce8627735138c51770d1799a1ef48f2117d) |
| SignalsmithStretch | 1.4.0 | [a670068d9aeb](https://github.com/Signalsmith-Audio/signalsmith-stretch/tree/a670068d9aeb64913331d5cc29337b19a457a7df) |
| SignalsmithLinear | 0.6.4 | [de55e6a50ffc](https://github.com/Signalsmith-Audio/linear/tree/de55e6a50ffcf6f8f43f649692d94691c7025151) |
| NamCore | v0.6.2 | [c52bc01c510f](https://github.com/sdatkinson/NeuralAmpModelerCore/tree/c52bc01c510fefeb466b674a6f4441719f690177) |
| NamAudioDSP | 95cd88d5f | [95cd88d5fbb3](https://github.com/sdatkinson/AudioDSPTools/tree/95cd88d5fbb31e5470298659b10e6948c46ff001) |
| NamEigen | 3.4.0 | [3147391d946b](https://gitlab.com/libeigen/eigen/-/tree/3147391d946bb4b6c68edd901f2add6ac1f31f8c) |
| NamJson | v3.12.0 | [55f93686c015](https://github.com/nlohmann/json/tree/55f93686c01528224f448c19128836e7df245f72) |

JUCE also supplies platform, plug-in format, graphics and codec components. See the JUCE source tree for the bundled versions and the package notices for ASIO, VST3, LV2, HarfBuzz, SheenBidi, JPEG, PNG, FLAC, Vorbis and zlib. Minihost supplies the CLAP adapter. The NAM Loader uses Neural Amp Modeler Core, AudioDSPTools, Eigen and nlohmann/json. Keep the resampling and WDL notices with these components.

The portable folder includes the original JUCE notice. Its module links are relative to the JUCE source. Use the [notice in the matching JUCE source tree](https://github.com/juce-framework/JUCE/blob/29396c22c93392d6738e021b83196283d6e4d850/LICENSE.md) to follow them online.

## Recorded environments

The app includes edited field recordings. The credits identify contributors, source files, edits and licensing information. Look under `licenses` in the Windows folder, or open the corresponding text file in the source tree.

| Instrument | Credit file |
| --- | --- |
| uDAW Day in Tokyo | [TokyoRailCredits.txt](https://github.com/vfalendysh/uDAW-public/blob/v0.7.50/Assets/TokyoRailCredits.txt) |
| uDAW Spirit of Kyoto | [KyotoRecordingCredits.txt](https://github.com/vfalendysh/uDAW-public/blob/v0.7.50/Assets/KyotoRecordingCredits.txt) |
| uDAW Reinisfjara | [ReynisfjaraRecordingCredits.txt](https://github.com/vfalendysh/uDAW-public/blob/v0.7.50/Assets/ReynisfjaraRecordingCredits.txt) |

The [Amp Studio illustration guide](https://github.com/vfalendysh/uDAW-public/blob/v0.7.50/docs/amp-artwork-references.md) identifies the visual references for the equipment drawings.

## Optional tools

The AAF exchange tests use [pyaaf2 1.7.1](https://pypi.org/project/pyaaf2/1.7.1/). The Windows archive includes the exchange script. Python, optional stem-separation packages, third-party plug-ins, external amp captures and user impulse responses are separate installations.

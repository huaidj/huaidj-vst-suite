# HuaiDJ VST3 Suite 0.4.6

[繁體中文](README.zh-TW.md)

Five HuaiDJ audio effects share a DSP core and native JUCE editor. This source edition preserves the verified 0.4.6 C++ implementation and plug-in identifiers.

| Effect | CMake target | VST3 code |
| --- | --- | --- |
| Sample Morph | `MasherSampleMorph` | `Msmp` |
| Deep Current | `MasherDeepCurrent` | `Mcur` |
| Fragment Reply | `MasherFragmentReply` | `Mfrg` |
| Dub Relay | `MasherDubRelay` | `Mdub` |
| Tape Loom | `MasherTapeLoom` | `Mtpl` |

All five retain the `Mshr` manufacturer code and their existing `local.masher.*` bundle IDs.

## Build VST3

Use CMake 3.22 or newer, a C++20 toolchain, and a source checkout of [JUCE 9.0.1](https://github.com/juce-framework/JUCE/tree/e18f7f506c0b96f2c738a0bcd7fe6467a5005ad8) at commit `e18f7f506c0b96f2c738a0bcd7fe6467a5005ad8`.

```sh
cmake -S . -B build -DHUAIDJ_BUILD_VST3=ON -DHUAIDJ_JUCE_PATH="/absolute/path/to/JUCE"
cmake --build build --config Release --parallel 2
```

Use the Windows x64 generator to reproduce the platform of the 0.4.6 compatibility reference. CMake writes the bundles under the selected build directory and leaves plug-in installation to the host user.

## Run offline DSP tests

The DSP targets require a C++20 compiler and CMake. They use generated input and run without an audio device, JUCE, or a DAW.

```sh
cmake -S . -B build-dsp -DHUAIDJ_BUILD_VST3=OFF
cmake --build build-dsp --config Release --parallel 2
ctest --test-dir build-dsp -C Release --output-on-failure
```

## Source verification

The [source parity record](SOURCE-PARITY.json) identifies the frozen DSP and editor sources and the five VST3 identities. The [verification notes](VERIFICATION.md) describe the build and test scope. Plug-in binaries, host captures and audio fixtures are outside this source edition.

## License

The HuaiDJ VST3 suite source is [AGPL-3.0-only](LICENSE). The embedded Martian Mono font retains the SIL Open Font License 1.1. See [NOTICE](NOTICE.md) for framework and asset provenance.

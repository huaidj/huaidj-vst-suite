# HuaiDJ VST3 Suite 0.4.6

English · [简体中文](README.zh-CN.md) · [繁體中文](README.zh-TW.md)

**Five VST3 audio effects for music producers and sound designers: shape source audio into evolving grains, long contours, four-bar replies, dub echoes and tape-like time and pitch motion.**

> [!NOTE]
> **Source edition — no binary download.** This repository and the [v0.4.6 release](https://github.com/huaidj/huaidj-vst-suite/releases/tag/v0.4.6) contain C++ source, tests and notices only. No compiled VST3 bundles, installers or other binary assets are provided; build the plug-ins from source.

**Quick start:** [build the five VST3 plug-ins](#build-the-five-vst3-plug-ins) · [run the offline DSP tests](#run-the-offline-dsp-tests) · [see verification](#verification).

```mermaid
flowchart TB
    subgraph VST3["VST3 path · HUAIDJ_BUILD_VST3=ON"]
        host["VST3 host"] -->|"loads one bundle"| bundle["VST3 bundle<br/>one per effect"]
        bundle -->|"audio + transport"| proc["MasherProcessor<br/>Source/PluginProcessor.cpp"]
        proc <-->|"APVTS parameters + status"| editor["MasherEditor<br/>Source/PluginEditor.cpp"]
        juce["JUCE 9.0.1 checkout<br/>audio_processors · audio_utils · gui_extra"] -.-> proc
        juce -.-> editor
        five["5 CMake VST3 targets<br/>MASHER_MODE 0–4"] -->|"compile + link"| bundle
        five -.->|"post-build copy"| notice["Resources/<br/>OFL-MartianMono.txt"]
    end
    subgraph tests["Offline DSP path · BUILD_TESTING=ON"]
        generated["Generated input<br/>tests/dsp_test_support.h"] --> ctest["7 CTest executables"]
    end
    dsp["huaidj_dsp static library<br/>Source/MasherDsp.cpp"]
    proc -->|"stereo buffer + Context"| dsp
    five -->|"links huaidj_dsp"| dsp
    ctest -->|"links huaidj_dsp only"| dsp
```

The diagram shows the source layout of the build. The five VST3 targets compile [Source/PluginProcessor.cpp](Source/PluginProcessor.cpp) and [Source/PluginEditor.cpp](Source/PluginEditor.cpp) on top of the shared [Source/MasherDsp.cpp](Source/MasherDsp.cpp) library, and the offline tests link only that library. It describes code structure, not a DAW test result.

## Quick start

Requirements:

- **Windows x64** — the platform of the recorded 0.4.6 build. Other platforms are untested.
- **CMake 3.22 or newer** (`cmake_minimum_required(VERSION 3.22)`) and a **C++20** compiler. The recorded build used MSVC 19.44 in Release.
- A source checkout of **[JUCE 9.0.1](https://github.com/juce-framework/JUCE/tree/e18f7f506c0b96f2c738a0bcd7fe6467a5005ad8)** at commit `e18f7f506c0b96f2c738a0bcd7fe6467a5005ad8`, passed as `HUAIDJ_JUCE_PATH`. JUCE is not included in this repository.
- A VST3 host to run the built effects. No host is needed to build the plug-ins or run the offline DSP tests.

### Build the five VST3 plug-ins

From the repository root, with your own JUCE checkout at the pinned commit (on Windows, an absolute path such as `C:/src/JUCE` is fine):

```sh
cmake -S . -B build -DHUAIDJ_BUILD_VST3=ON -DHUAIDJ_JUCE_PATH="/absolute/path/to/JUCE"
cmake --build build --config Release --parallel 2
```

`HUAIDJ_BUILD_VST3` defaults to `OFF`. When it is `ON`, CMake adds the JUCE checkout and defines one VST3 target per effect (`huaidj_effect` in [CMakeLists.txt](CMakeLists.txt)). Configure stops with an error if `HUAIDJ_JUCE_PATH` is empty or does not contain `CMakeLists.txt`. After the build, CMake copies `licenses/OFL-MartianMono.txt` into a `Resources` directory beside the VST3 output (`../Resources`).

**First observable success:** CMake builds all five VST3 targets — `MasherSampleMorph`, `MasherDeepCurrent`, `MasherFragmentReply`, `MasherDubRelay` and `MasherTapeLoom` — and writes their `.vst3` bundles under the selected build directory. The recorded 0.4.6 audit reports all five built on Windows x64 Release with MSVC 19.44 and JUCE 9.0.1.

CMake does not install the plug-ins (`COPY_PLUGIN_AFTER_BUILD FALSE`); point your host at the built bundle or copy it into your host's VST3 folder. Loading a built plug-in in a DAW is not part of the recorded verification; see Limits and unverified areas below.

### Run the offline DSP tests

The DSP tests need CMake and a C++20 compiler only. They use generated input and run without JUCE, an audio device or a DAW.

```sh
cmake -S . -B build-dsp -DHUAIDJ_BUILD_VST3=OFF
cmake --build build-dsp --config Release --parallel 2
ctest --test-dir build-dsp -C Release --output-on-failure
```

**First observable success:** `ctest` reports 7 of 7 tests passed. The seven targets are `huaidj_dsp_tests`, `huaidj_dsp_regressions`, `huaidj_home_dsp_tests`, `huaidj_motif_dsp_tests`, `huaidj_fragment_position_tests`, `huaidj_dub_dsp_tests` and `huaidj_tape_dsp_tests`. The recorded 0.4.6 audit covers generated input, regressions, Home, Motif, Fragment Reply placement, Dub Relay and Tape Loom. These are numerical checks, not listening or VST-host tests.

## The five effects

Each target builds one effect. The "What it does" column quotes the description shown in that effect's editor.

| Effect | What it does | CMake target | VST3 code |
| --- | --- | --- | --- |
| Sample Morph | Live capture into evolving grains | `MasherSampleMorph` | `Msmp` |
| Deep Current | Long contours for sustained audio | `MasherDeepCurrent` | `Mcur` |
| Fragment Reply | Four bars to capture. Four bars to reply. | `MasherFragmentReply` | `Mfrg` |
| Dub Relay | Two distances. Space between the hits. | `MasherDubRelay` | `Mdub` |
| Tape Loom | Elastic time and moving pitch | `MasherTapeLoom` | `Mtpl` |

All five use the `Mshr` manufacturer code and the `local.masher.*` bundle IDs listed in [SOURCE-PARITY.json](SOURCE-PARITY.json).

In the editor, **Help / ?** opens the built-in manual. Its language setting offers Auto (Windows UI), 中文, English, and 中英双语 / Both; the theme choice switches the plug-in UI between Night and Day. This is source-level behaviour from [Source/PluginEditor.cpp](Source/PluginEditor.cpp); the recorded audit did not exercise the editor inside a DAW.

## Verification

The [verification notes](VERIFICATION.md) record the 0.4.6 source-build audit; a [Simplified Chinese translation](VERIFICATION.zh-CN.md) is also available. The [source parity manifest](SOURCE-PARITY.json) lists the SHA-256 of the nine frozen files under `Source/` and the two VST3 class IDs for each effect.

| Check | Recorded 0.4.6 result |
| --- | --- |
| Windows x64 Release configure and build | All five VST3 targets built with CMake and MSVC 19.44 against JUCE 9.0.1 |
| VST3 identity | JUCE's manifest helper loaded each built module; all five product names, vendor, versions, component IDs and controller IDs match the 0.4.6 reference |
| Font notice | Every rebuilt bundle contains the exact Martian Mono OFL notice; embedded font bytes match the frozen record |
| Offline DSP tests | 7 of 7 CTest targets passed |
| DAW and platform checks | Windows x64 only; DAW audio, editor, automation and other platforms were outside the audit scope |

The audit note adds that rebuilt binaries have different SHA-256 hashes from the archived 0.4.6 binaries, and that compiled plug-ins and raw build or host logs stay in separate build directories. No such binaries or logs are part of this source tree.

## Limits and unverified areas

- **No DAW test.** The recorded audit built the plug-ins and checked their VST3 identity. Audio output, editor behaviour, automation and host compatibility in a DAW were not tested; a successful build and matching class IDs do not establish how a particular host loads or runs the effects.
- **Windows x64 only.** Other platforms, architectures and compilers have no recorded result. The CMake recipe may work elsewhere, but no such compatibility is claimed.
- **Numerical tests, not listening tests.** The offline tests compare generated signals; they do not judge sound quality, musical behaviour in a session, or how the effects sound on real material.
- **Stereo only, 8–192 kHz.** The processor supports stereo input and output only, and treats sample rates outside 8 kHz–192 kHz as unsupported; `processBlock` returns without processing (dry passthrough) in those cases. This is source-level behaviour, not a tested host matrix.
- **No binaries.** Plug-in binaries, host captures and audio fixtures are outside this source edition. The `v0.4.6` release is source-only; no compiled bundles or installers are attached.

## Help and contributing

Report build problems, documentation errors and reproducible bugs in [GitHub Issues](https://github.com/huaidj/huaidj-vst-suite/issues). Include the platform, compiler, CMake and JUCE versions, the command you ran and the full error text. Use synthetic test audio and remove personal paths from logs; do not attach private recordings, project files or credentials.

Pull requests for documentation, tests and source fixes are welcome. Keep them focused, state which commands you ran and what they printed, and mention whether you were able to try a VST3 host. This repository is source-only, so do not attach compiled plug-ins.

## License and notices

The HuaiDJ VST3 Suite source is licensed under [AGPL-3.0-only](LICENSE). The embedded Martian Mono font remains under the [SIL Open Font License 1.1](licenses/OFL-MartianMono.txt). JUCE 9.0.1 is an external dependency used under AGPLv3; the original build used Audio Plugin Coder 1.8.0, whose [MIT notice](licenses/APC-MIT.txt) is retained. See [NOTICE.md](NOTICE.md) and the [JUCE 9.0.1 licence notice](licenses/JUCE-9.0.1.md) for third-party provenance.

© 2026 坏DJ

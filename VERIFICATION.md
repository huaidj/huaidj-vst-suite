# Verification

The nine implementation files under `Source/` match the SHA-256 record of the frozen 0.4.6 candidate. The [parity manifest](SOURCE-PARITY.json) records the source hashes and the two VST3 class IDs for each effect.

| Check | Result |
| --- | --- |
| Windows x64 Release configure and build | All five VST3 targets built with CMake and MSVC 19.44 against JUCE 9.0.1 |
| VST3 identity | JUCE's manifest helper loaded each built module. All five product names, vendor, versions, component IDs and controller IDs match the 0.4.6 reference |
| Font notice | Every rebuilt bundle contains the exact Martian Mono OFL notice. The embedded font bytes match the frozen artwork record |
| Offline DSP tests | 7 of 7 CTest targets passed, covering generated input, regressions, Home, Motif, Fragment Reply placement, Dub Relay and Tape Loom |
| DAW and platform checks | The source-build audit exercised Windows x64. DAW audio, editor, automation, and other platform checks were outside the audit scope |

The portable recipe replaces the original machine-local build paths. It preserves the C++ implementation, plug-in codes, bundle identifiers, DSP modes, and class identifiers. The rebuilt binaries have different SHA-256 hashes from the archived 0.4.6 binaries. The publishable tree contains source and notices. Compiled plug-ins and raw build or host logs stay in separate build directories.

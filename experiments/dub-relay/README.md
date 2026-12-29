# Dub Relay only · opt-in VST3 step experiment

Linux x86-64, C++20, Python 3.10+, CMake 3.22+, Ninja. Follow the repository's
build prerequisites and JUCE licensing notes. Use clean source checkouts at
18bf16f1d87bbb9c932ff2be85015c1178f3bfc0 plus this experiment, and JUCE
e18f7f506c0b96f2c738a0bcd7fe6467a5005ad8. The ordinary build is unchanged.
Never install the staged plug-in alongside the original. They share identifiers.

## Reproduce

In Bash, from the repository root, set JUCE to the absolute path of that
checkout and WORK to an empty, existing directory outside both checkouts.
The helper creates WORK/stage and refuses to reuse it. Only load your own
trusted test binaries. The probe runs without an audio device.

~~~bash
set -eu
ulimit -c 0
: "${JUCE:?}" "${WORK:?}"
exp="$PWD/experiments/dub-relay"
python3 "$exp/prepare.py" "$JUCE" "$WORK/stage"
export SDK="$JUCE/modules/juce_audio_processors_headless/format_types/VST3_SDK"
(cd "$WORK" && bash "$exp/build-host.sh")
for variant in baseline candidate; do
  src=$PWD
  dep=$JUCE
  if [ "$variant" = candidate ]; then
    src=$WORK/stage/suite
    dep=$WORK/stage/JUCE
  fi
  b=$WORK/$variant
  cmake -S "$src" -B "$b" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_CXX_FLAGS_RELWITHDEBINFO='-O0 -g0 -DNDEBUG' \
    -DCMAKE_C_FLAGS_RELWITHDEBINFO='-O0 -g0 -DNDEBUG' \
    -DHUAIDJ_BUILD_VST3=ON -DHUAIDJ_JUCE_PATH="$dep" -DBUILD_TESTING=ON
  cmake --build "$b" --parallel 4 --target MasherDubRelay_VST3 huaidj_dub_dsp_tests
  ctest --test-dir "$b" -R '^huaidj_dub_dsp_tests$' -V
  so="$b/MasherDubRelay_artefacts/RelWithDebInfo/VST3/HuaiDJ Dub Relay.vst3/Contents/x86_64-linux/HuaiDJ Dub Relay.so"
  timeout 30 "$WORK/host-probe" "$so" "$variant" >"$b/probe.txt"
  grep '^param ' "$b/probe.txt" >"$b/catalogue.txt"
  grep -v '^param ' "$b/probe.txt"
done
diff "$WORK"/{baseline,candidate}/catalogue.txt
~~~

## Decision rule

The stock client consumes the last ordinary parameter point. The experiment
reads up to two ordered queues into a bounded stack plan before that existing
update. One terminal notification path still owns APVTS and wrapper state.
No intermediate parameter notifications. Temporary dB values use the original
ranged parameter conversion and enter the existing DSP before its Home guard.
The wrapper renders non-owning stereo views inside its existing callback lock,
uses JUCE bypass for dry spans, advances playing sample position and valid PPQ
from the original block start, then restores the block context. No new DSP
algorithm or interpolation. No MIDI, GUI or transport control.

Only float32 stereo Mdub with Output and/or wrapper Bypass, sample-zero anchors,
held values and adjacent jumps, at most 64 points per lane. Playing loops,
ambiguous playing PPQ, additional parameters, ramps, missing anchors, malformed
step shapes and oversized lanes retain legacy queue handling for the entire
block. This does not validate arbitrary malformed host inputs or solve general
VST3 automation. There is no change to the other four products.

The probe calls the compiled module via IAudioProcessor::process. Compare each
block plus its next 128 samples against separate calls at change boundaries,
with identical synthetic input. Check queue order and in-place equivalence.
Cases cover gain, dry pulse, shifted gain, late bypass, simultaneous and staggered
queues, first/last edges, two frames and a 64-point dense case. Candidate maximum
absolute error must be <= 1e-6. Baseline must reproduce misses on the first four.
Eight legacy controls cover a ramp, mixed steps/ramp, missing anchor, repeated
offset, 65 points, playing cycle, extra Mix and missing tempo. The separate
Dub DSP executable must retain all nine tests. Compare all 17 parameter entries.

The Linux host build also checks that JUCE's macOS Point macro cannot
rewrite the helper. This preprocessing check does not replace a macOS build.
On the candidate, excite the delay at 48 kHz / 120 BPM, feed silence, bypass
512 frames and resume with a 64-frame initial Output plateau. Compare the
release block and the next block against the same active input without the
bypass gap. Both must retain a measurable echo and match within 1e-6.
Use the original host block length for the existing seek tolerance, but
advance PPQ by the rendered slice. Real jumps of 1104 and 720 frames for
512- and 256-frame blocks must still clear the old echo. Long bypass gaps
remain subject to the processor and engine's existing discontinuity guards.

Rollback by using the original checkout and JUCE in a fresh build directory.
Keep this experimental until real-time deadline, concurrent Home/GUI interaction,
long-tail clock behavior and native DAW tests have been evaluated.

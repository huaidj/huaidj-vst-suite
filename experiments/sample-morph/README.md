# Sample Morph · isolated VST3 step experiment

Separate opt-in child of the Dub Relay experiment at
eaffc5af7cd0ce669f98f958e47ae38148e94c5a. Uses that exact staging helper,
queue reader and independent host tests. The disposable build substitutes
the canonical Msmp target, checks mode 0 and retains the original Sample
Morph IDs, parameter conversion, DSP and state format. No installed plug-ins
are needed. The default project and Dub Relay experiment remain untouched.

## Reproduce on Linux x86-64

Use the repository's build prerequisites, Python 3.10+, C++20, Ninja, and
a clean JUCE e18f7f506c0b96f2c738a0bcd7fe6467a5005ad8 checkout.
Set JUCE and WORK to absolute paths. Use a fresh WORK outside both checkouts.
Run from the repository root. Only load trusted, freshly built test modules.

~~~bash
set -eu
: "${JUCE:?}" "${WORK:?}"
exp="$PWD/experiments/sample-morph"
export SDK="$JUCE/modules/juce_audio_processors_headless/format_types/VST3_SDK"
python3 -B "$exp/prepare.py" "$JUCE" "$WORK/stage"
for v in stock candidate; do
  src=$PWD
  dep=$JUCE
  if [ "$v" = candidate ]; then
    src=$WORK/stage/suite
    dep=$WORK/stage/JUCE
  fi
  cmake -S "$src" -B "$WORK/$v" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_CXX_FLAGS_RELWITHDEBINFO='-O0 -g0 -DNDEBUG' \
    -DCMAKE_C_FLAGS_RELWITHDEBINFO='-O0 -g0 -DNDEBUG' \
    -DHUAIDJ_BUILD_VST3=ON -DHUAIDJ_JUCE_PATH="$dep" -DBUILD_TESTING=ON
  cmake --build "$WORK/$v" --parallel 4 --target MasherSampleMorph_VST3
done
so='MasherSampleMorph_artefacts/RelWithDebInfo/VST3/HuaiDJ Sample Morph.vst3/Contents/x86_64-linux/HuaiDJ Sample Morph.so'
python3 -B "$exp/verify.py" "$WORK/stock/$so" "$WORK/candidate/$so"
~~~

The ABI probe compares single calls against explicit sub-blocks, including
a 256-frame Output step and Bypass pulse with points at 0,63,64,191,192,255.
The first four controls must expose stock errors. All nine candidate cases
must agree within 1e-6, including the following block. Checks include reversed
queue order, in-place buffers and eight legacy fallback cases. It compares
17 catalogue entries, transfers non-default component state in both directions
with bypass on and off, checks reserialized bytes and rendered output and
prints state_roundtrips=4. Only synthetic data is used. State stays in memory.

The shared helper uses the host block size for seek tolerance and advances
time by each rendered slice. Scope is float32 stereo, sample-zero anchored
Output and/or Bypass, adjacent jumps and up to 64 points per lane.
Ramps, extra lanes, playing loops and ambiguous timing retain legacy handling.
Dub's delay-specific test belongs to its own module. See ../dub-relay/README.md
to run that control independently. Native DAWs, deadline safety and listening
remain unverified. Do not install these identically identified builds together.
Rollback uses the stock checkout and original JUCE in a fresh build directory.

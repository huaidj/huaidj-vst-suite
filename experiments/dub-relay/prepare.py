"""Build a disposable Dub-only source tree. Never patch the supplied checkout."""
from pathlib import Path
import hashlib
import json
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
CLIENT = Path('modules/juce_audio_plugin_client/juce_audio_plugin_client_VST3.cpp')
DIGEST = '3192ae811da3a5c9f6ba4e5d848441349cd03ab10cc8dff97a00e79d7743371f'


def once(src, marker, replacement):
    if src.count(marker) != 1:
        raise ValueError('unexpected source layout: ' + marker)
    return src.replace(marker, replacement)


def stage(juce, out):
    parity = json.loads((ROOT / 'SOURCE-PARITY.json').read_text())
    if out.exists() or juce in out.parents or ROOT in out.parents:
        raise ValueError('choose a new directory outside both source trees')
    def git(*args):
        return subprocess.check_output(['git', '-C', str(juce), *args], text=True).strip()
    if git('rev-parse', 'HEAD') != parity['original_toolchain']['juce_commit'] or git('status', '--porcelain'):
        raise ValueError('expected clean pinned JUCE')
    client = (juce / CLIENT).read_text()
    if hashlib.sha256(client.encode()).hexdigest() != DIGEST:
        raise ValueError('unexpected VST3 client')
    for path, digest in parity['approved_source_sha256'].items():
        if hashlib.sha256((ROOT / path).read_bytes()).hexdigest() != digest:
            raise ValueError('source mismatch: ' + path)

    out.mkdir()
    dst = out / 'suite'
    for d in ('Source', 'licenses', 'tests'):
        shutil.copytree(ROOT / d, dst / d)
    for f in ('LICENSE', 'NOTICE.md'):
        shutil.copyfile(ROOT / f, dst / f)
    cmake = (ROOT / 'CMakeLists.txt').read_text().splitlines()
    cmake = [s for s in cmake if not s.strip().startswith('huaidj_effect(')
             or s.strip().startswith('huaidj_effect(MasherDubRelay ')]
    (dst / 'CMakeLists.txt').write_text('\n'.join(cmake) + '\n')

    header = dst / 'Source/PluginProcessor.h'
    marker = '    MasherProcessor();'
    header.write_text(once(header.read_text(), marker, marker + '''
    void renderDub(juce::AudioBuffer<float>&, juce::MidiBuffer&, std::optional<float> outputDb, int hostFrames);'''))
    source = dst / 'Source/PluginProcessor.cpp'
    sig = 'void MasherProcessor::processBlock(juce::AudioBuffer<float>& b,juce::MidiBuffer& midi) {'
    processor = once(source.read_text(), sig, sig + '''
    renderDub(b, midi, std::nullopt, b.getNumSamples());
}

void renderDubSlice(juce::AudioProcessor& p, juce::AudioBuffer<float>& b,
                    juce::MidiBuffer& midi, std::optional<float> outputDb, int hostFrames) {
    static_assert(MASHER_MODE == 3);
    static_cast<MasherProcessor&>(p).renderDub(b, midi, outputDb, hostFrames);
}

void MasherProcessor::renderDub(juce::AudioBuffer<float>& b, juce::MidiBuffer& midi, std::optional<float> outputDb, int hostFrames) {''')
    # A shorter Output slice must not lower the seek threshold after bypass.
    # Keep expectedBeat advancement tied to the actual rendered slice.
    processor = once(processor, '2.0*b.getNumSamples()*ctx.bpm/(60*sr)',
                     '2.0*hostFrames*ctx.bpm/(60*sr)')
    source.write_text(once(processor, 'p.outputDb=value(Output);',
                           'p.outputDb=outputDb.has_value() ? *outputDb : value(Output);'))

    # Build only this edition. A different plug-in code fails closed.
    client = once(client, 'namespace juce\n{', '''
#if JucePlugin_PluginCode != 0x4d647562 || JucePlugin_WantsMidiInput || JucePlugin_ProducesMidiOutput
 #error This staging tree is for Dub Relay only
#endif
void renderDubSlice(juce::AudioProcessor&, juce::AudioBuffer<float>&, juce::MidiBuffer&, std::optional<float>, int);
namespace juce
{''')
    marker = '    void processParameterChanges (Vst::IParameterChanges& paramChanges)'
    client = once(client, marker, '#include "DubSteps.inc"\n\n' + marker)
    marker = '        if (data.inputParameterChanges != nullptr)\n            processParameterChanges'
    client = once(client, marker, '        const auto steps = readDubSteps (data);\n' + marker)
    client = once(client, 'processAudio<float>  (data);', 'processAudio<float> (data, &steps);')
    client = once(client, 'void processAudio (Vst::ProcessData& data)',
                  'void processAudio (Vst::ProcessData& data, const DubSteps* steps = nullptr)')
    marker = '                // processBlockBypassed should only ever be called if the AudioProcessor'
    client = once(client, marker, '''                if constexpr (std::is_same_v<FloatType, float>)
                    if (steps != nullptr && steps->active && buffer.getNumChannels() == 2
                        && buffer.getNumSamples() == data.numSamples)
                    {
                        renderDubSteps (buffer, *steps);
                        return;
                    }

''' + marker)
    shutil.copytree(juce, out / 'JUCE', ignore=shutil.ignore_patterns('.git'))
    staged = out / 'JUCE' / CLIENT
    staged.write_text(client)
    shutil.copyfile(HERE / 'DubSteps.inc', staged.with_name('DubSteps.inc'))


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit('prepare.py PINNED_JUCE NEW_STAGING_DIRECTORY')
    stage(*(Path(v).resolve() for v in sys.argv[1:]))

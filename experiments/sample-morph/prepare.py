"""Stage only Sample Morph using the isolated step experiment's queue reader."""
from pathlib import Path
import runpy
import sys

HERE = Path(__file__).resolve().parent
DUB = HERE.parent / 'dub-relay'
shared = runpy.run_path(str(DUB / 'prepare.py'))
once = shared['once']


def prepare(juce, dest):
    shared['stage'](juce, dest)
    # Take the unmodified target line so product, mode, and VST IDs stay canonical.
    root = shared['ROOT']
    cmake = dest / 'suite/CMakeLists.txt'
    def target(name):
        line, = [s for s in (root / 'CMakeLists.txt').read_text().splitlines()
                 if s.strip().startswith('huaidj_effect(' + name + ' ')]
        return line
    cmake.write_text(once(cmake.read_text(), target('MasherDubRelay'), target('MasherSampleMorph')))
    source = dest / 'suite/Source/PluginProcessor.cpp'
    source.write_text(once(source.read_text(), 'static_assert(MASHER_MODE == 3);',
                           'static_assert(MASHER_MODE == 0);'))
    client = dest / 'JUCE' / shared['CLIENT']
    code = once(client.read_text(), 'JucePlugin_PluginCode != 0x4d647562',
                'JucePlugin_PluginCode != 0x4d736d70')
    client.write_text(once(code, 'for Dub Relay only', 'for Sample Morph only'))


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit('prepare.py PINNED_JUCE NEW_STAGING_DIRECTORY')
    prepare(*(Path(v).resolve() for v in sys.argv[1:]))

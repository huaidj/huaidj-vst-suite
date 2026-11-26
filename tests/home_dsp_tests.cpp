#include "dsp_test_support.h"
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace masher_test;
namespace {
constexpr double sr = 8000.0;
constexpr double initialBpm = 120.0;
constexpr std::size_t warmSamples = 72000; // 18 beats: includes a complete fragment call.
const masher::Mode modes[] = {masher::Mode::SampleMorph, masher::Mode::SynthCurrent,
                              masher::Mode::FragmentDialogue};
void require(bool ok, const char* reason) { if (!ok) throw std::runtime_error(reason); }
Stereo input(std::size_t start, std::size_t count) {
    Stereo x(count);
    for (std::size_t i = 0; i < count; ++i) {
        const double t = double(start + i) / sr;
        x.l[i] = float(.17 + .06 * std::sin(2 * pi * 73 * t));
        x.r[i] = float(-.11 + .04 * std::sin(2 * pi * 97 * t + .3));
    }
    return x;
}
struct Runner {
    masher::Engine engine;
    masher::Parameters params;
    std::size_t position = 0, block;
    double ppq = 0.0;
    explicit Runner(masher::Mode mode, std::size_t size = 127) : engine(mode), block(size) {
        engine.prepare(sr, size);
        params = wetParams(); params.mix = .78f; params.outputDb = -6.0f;
        engine.setParameters(params);
    }
    Stereo process(std::size_t count, double bpm = initialBpm, bool playing = true,
                   bool seek = false) {
        auto x = input(position, count);
        for (std::size_t offset = 0; offset < count;) {
            const auto n = std::min(block, count - offset);
            masher::Context context; context.bpm = bpm; context.ppq = ppq;
            context.playing = playing; context.hasPosition = true;
            context.discontinuity = (position == 0 || seek) && offset == 0;
            engine.process(x.l.data() + offset, x.r.data() + offset, n, context);
            if (playing) ppq += double(n) * bpm / (60.0 * sr);
            offset += n; position += n;
        }
        require(finite(x), "Home emitted nonfinite output");
        return x;
    }
    void arm(double beats = 4.0) {
        params.mix = 0.0f; params.outputDb = 0.0f;
        engine.setParameters(params); engine.beginHome(beats);
    }
};
void requireDry(const Stereo& actual, std::size_t start) {
    const auto dry = input(start, actual.l.size());
    require(maxDiff(actual, dry) == 0.0, "Completed Home is not sample-exact dry");
}
void allModesTiming() {
    for (const auto mode : modes) {
        Runner home(mode), unchanged(mode);
        home.process(warmSamples); unchanged.process(warmSamples);
        home.arm();
        const auto first = home.process(1), reference = unchanged.process(1);
        require(maxDiff(first, reference) < 1.0e-5, "Home jumped at its first sample");
        require(maxDiff(first, input(warmSamples, 1)) > 1.0e-3,
                "Home bypassed immediately instead of returning gradually");
        home.process(7999);
        auto status = home.engine.getStatus();
        require(status.homeActive && std::abs(status.homeProgress - .5) < .0002,
                "Home did not reach its halfway beat position");
        home.process(7998);
        require(home.engine.getStatus().homeActive, "Home finished before one bar");
        home.process(4);
        status = home.engine.getStatus();
        require(!status.homeActive && status.homeProgress == 1.0,
                "Home did not complete at one bar");
        const auto start = home.position;
        requireDry(home.process(512), start);
        std::cout << "    mode=" << int(mode) << " first_sample_diff=" << maxDiff(first, reference)
                  << " complete_progress=" << status.homeProgress << '\n';
    }
}
Stereo blockRender(masher::Mode mode, std::size_t block) {
    Runner r(mode, block); r.process(warmSamples); r.arm(); return r.process(17024);
}
void blockInvariant() {
    for (const auto mode : modes) {
        const auto reference = blockRender(mode, 32);
        for (const auto block : {127u, 512u, 1024u}) {
            const auto candidate = blockRender(mode, block);
            const auto difference = maxDiff(reference, candidate);
            std::cout << "    mode=" << int(mode) << " block=" << block << " maxdiff=" << difference << '\n';
            require(difference < 1.0e-6, "Home changed with process block boundaries");
        }
    }
}
void tempoStopHoldSeek() {
    for (const auto mode : modes) {
        Runner r(mode); r.process(warmSamples);
        r.params.hold = true; r.arm();
        r.process(4000, 120, false); // One beat, even while stopped and held.
        require(std::abs(r.engine.getStatus().homeProgress - .25) < .0002,
                "Stop/Hold froze Home progress");
        r.ppq = 3.0;
        r.process(8000, 60, false, true); // A seek does not re-arm or cancel the return.
        require(r.engine.getStatus().homeActive &&
                    std::abs(r.engine.getStatus().homeProgress - .5) < .0002,
                "Tempo change or seek changed accumulated Home beats");
        r.process(4004, 240, false);
        require(!r.engine.getStatus().homeActive, "Home did not follow the changed tempo");
        require(r.engine.getParameters().hold, "Home changed Hold");
        const auto start = r.position;
        requireDry(r.process(512, 240, false), start);
    }
}
void repeatedAndReset() {
    for (const auto mode : modes) {
        Runner r(mode), continued(mode);
        r.process(warmSamples); continued.process(warmSamples);
        r.arm(); continued.arm();
        r.process(4000); continued.process(4000);
        r.engine.beginHome(); // Restart the default four-beat return from its current output.
        require(r.engine.getStatus().homeActive, "Repeated Home did not remain active");
        const auto first = r.process(1), reference = continued.process(1);
        require(maxDiff(first, reference) < .0002, "Repeated Home jumped instead of continuing smoothly");
        r.process(7999);
        require(std::abs(r.engine.getStatus().homeProgress - .5) < .0002,
                "Repeated Home did not restart its default four-beat duration");
        r.engine.reset();
        require(!r.engine.getStatus().homeActive, "Reset retained an active Home command");
        const auto start = r.position;
        requireDry(r.process(128), start);
    }
}
void manualControlCancels() {
    for (const auto mode : modes) for (const bool useOutput : {false, true}) {
        Runner r(mode); r.process(warmSamples); r.arm(); r.process(2000);
        if (useOutput) r.params.outputDb = -3.0f; else r.params.mix = .4f;
        r.engine.setParameters(r.params); r.process(1);
        require(!r.engine.getStatus().homeActive, "Manual Mix/Output change did not cancel Home");
        const auto settled = r.process(5000);
        const auto dry = input(r.position - settled.l.size(), settled.l.size());
        double settledDifference = 0;
        for (auto i = settled.l.size() - 256; i < settled.l.size(); ++i)
            settledDifference = std::max(settledDifference, std::max(std::abs(double(settled.l[i]) - dry.l[i]),
                                                                   std::abs(double(settled.r[i]) - dry.r[i])));
        require(settledDifference > 1.0e-4, "Cancelled Home ignored the new Mix/Output value");
    }
}
void alreadyDryDoesNotRewet() {
    for (const auto mode : modes) {
        Runner r(mode); r.process(warmSamples);
        r.params.mix = 0; r.params.outputDb = 0;
        r.engine.setParameters(r.params);
        const auto start = r.position;
        requireDry(r.process(1), start); // The hidden smoother still contains the old wet values.
        r.engine.beginHome();
        const auto status = r.engine.getStatus();
        require(!status.homeActive && status.homeProgress == 1.0,
                "Home reactivated a wet smoother after an exact dry output sample");
        const auto next = r.position;
        requireDry(r.process(17024), next);
    }
}
} // namespace
int main() {
    const std::vector<std::pair<const char*, std::function<void()>>> tests = {
        {"home-all-modes-timing-continuity-dry", allModesTiming},
        {"home-block-invariance", blockInvariant},
        {"home-tempo-stop-hold-seek", tempoStopHoldSeek},
        {"home-repeat-reset", repeatedAndReset},
        {"home-manual-control-cancel", manualControlCancels},
        {"home-already-dry-never-rewet", alreadyDryDoesNotRewet}};
    int failed = 0;
    for (const auto& test : tests) try {
        test.second(); std::cout << "PASS " << test.first << '\n';
    } catch (const std::exception& error) {
        ++failed; std::cerr << "FAIL " << test.first << ": " << error.what() << '\n';
    }
    std::cout << "HOME DSP " << tests.size() - failed << '/' << tests.size()
              << "; original mathematical input, no audio device or listening acceptance\n";
    return failed ? 1 : 0;
}

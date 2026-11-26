#pragma once
#include <cstddef>
#include <memory>

namespace masher {
enum class Mode { SampleMorph, SynthCurrent, FragmentDialogue, DubRelay, TapeLoom };
struct Parameters {
    float shape = 0.45f;
    float tone = 0.58f;
    float drive = 0.25f;
    float space = 0.22f;
    float answer = 0.55f;
    float movement = 0.45f;
    float mix = 0.38f;
    float outputDb = -3.0f;
    float slowDepth = 0.35f;
    float detailDepth = 0.15f;
    double slowBeats = 32.0;
    double detailBeats = 4.0;
    double fragmentStepBeats = 0.25;
    bool hold = false;
    unsigned int seed = 1101;
    // Independent sparse 16-slot motif. Four/eight/sixteen beats are 1/2/4 bars.
    float motifDepth = 0.20f;
    double motifBeats = 4.0;
    // Internal state-migration choice, never a public/automatable parameter.
    // Old projects retain segment-head reads; fresh instances locate within a call.
    bool legacyFragmentRead = false;
};
struct Context {
    double bpm = 140.0;
    double ppq = 0.0;
    bool playing = true;
    bool hasPosition = true;
    bool discontinuity = false;
    int numerator = 4;
    int denominator = 4;
};
struct Status {
    bool hasCapturedAudio = false;
    bool waitingForCall = false;
    double phraseBeat = 0.0;
    float wetPeak = 0.0f;
    bool homeActive = false;
    double homeProgress = 0.0;
    float motifValue = 0.0f; // Actual smoothed value applied to the wet layer.
    double motifPhase = 0.0; // Normalised cycle position, frozen by Stop/Hold.
};
class Engine {
public:
    explicit Engine(Mode mode);
    ~Engine();
    Engine(Engine&&) noexcept;
    Engine& operator=(Engine&&) noexcept;
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    void prepare(double sampleRate, std::size_t maxBlockSize);
    void reset() noexcept;
    void setParameters(const Parameters&) noexcept;
    // Audio-thread action: target mix=0/outputDb=0 before calling. The fade
    // follows BPM for durationBeats, even when transport or Hold is stopped.
    void beginHome(double durationBeats = 4.0) noexcept;
    Parameters getParameters() const noexcept;
    // Stereo in-place. Mono adapter supplies an independent copy in right.
    // At mix=0/outputDb=0 the output must exactly match finite input samples.
    // No allocation, locking, files or external calls in process().
    void process(float* left, float* right, std::size_t frames, const Context&) noexcept;
    Status getStatus() const noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace masher


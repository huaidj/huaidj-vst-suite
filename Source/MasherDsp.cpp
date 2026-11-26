#include "MasherDsp.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace masher {
namespace {
constexpr double pi = 3.14159265358979323846;
constexpr double tau = 2.0 * pi;
float unit(float x, float fallback) noexcept {
    return std::isfinite(x) ? std::clamp(x, 0.0f, 1.0f) : fallback;
}
double period(double x, double fallback) noexcept {
    return std::isfinite(x) ? std::clamp(x, 0.25, 128.0) : fallback;
}
float finiteInput(float x) noexcept { return std::isfinite(x) ? x : 0.0f; }
float finiteFloat(double x) noexcept {
    if (!std::isfinite(x)) return 0.0f;
    constexpr double limit = static_cast<double>(std::numeric_limits<float>::max());
    return static_cast<float>(std::clamp(x, -limit, limit));
}
double wrap(double value, double length) noexcept {
    double x = std::fmod(value, length);
    return x < 0.0 ? x + length : x;
}
double motifPeriod(double value) noexcept {
    if (!std::isfinite(value) || value <= 0.0 || value > 16.0) return 4.0;
    return value < 6.0 ? 4.0 : value < 12.0 ? 8.0 : 16.0;
}
float motifAt(double beat, double beats, float depth, float reply) noexcept {
    if (depth == 0.0f) return 0.0f;
    // A single sparse mother motif; the answer reorders these exact weights.
    // No RNG, source-bank change or Fragment Grid event selection occurs here.
    static constexpr float call[16] = {1.0f, 0.0f, 0.0f, .40f, 0.0f, 0.0f, .72f, 0.0f,
                               .90f, 0.0f, 0.0f, .48f, 0.0f, .62f, 0.0f, 0.0f};
    const double slots = wrap(beat, beats) * (16.0 / beats);
    const int slot = std::clamp(static_cast<int>(std::floor(slots)), 0, 15);
    const double within = slots - static_cast<double>(slot);
    // Smooth pulse with a silent final 28% of every slot, including accents.
    const double sine = within < .72 ? std::sin(pi * within / .72) : 0.0;
    const double pulse = sine * sine;
    const double phrase = wrap(beat, 32.0);
    const double window = phrase >= 16.0 ? std::sin(pi * (phrase - 16.0) / 16.0) : 0.0;
    const double answer = static_cast<double>(reply) * window;
    const double weight = (1.0 - answer) * call[slot] + answer * call[(slot + 8) % 16];
    // .8 reserves room for the answer's maximum 25% emphasis; target stays [0,1].
    return static_cast<float>(.8 * static_cast<double>(depth) * pulse * weight * (1.0 + .25 * answer));
}
std::uint32_t hash32(std::uint32_t x) noexcept {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15;
    x *= 0x846ca68bu; x ^= x >> 16; return x;
}
float signedNoise(std::uint32_t x) noexcept {
    return static_cast<float>(hash32(x) & 0xffffu) / 32767.5f - 1.0f;
}
float onePole(float input, float& state, float alpha) noexcept {
    state += alpha * (input - state);
    if (!std::isfinite(state)) state = 0.0f;
    return state;
}
float safeWet(double x) noexcept {
    // Smooth nonlinear safety applies only to the processed signal, never dry.
    if (!std::isfinite(x)) return 0.0f;
    return static_cast<float>(2.0 * std::tanh(x * 0.5));
}
// Per-instance memoization of the original formula at exactly the same input.
// No tolerance, control decimation, approximation or audio-history dependency.
template <typename Value> struct ExactValueCache {
    bool valid = false;
    double argument = 0.0, sampleRate = 0.0;
    Value value{};
    void invalidate() noexcept { valid = false; }
    template <typename Calculate>
    Value get(double actualArgument, double actualRate, Calculate calculate) noexcept {
        if (!valid || actualArgument != argument || actualRate != sampleRate) {
            value = calculate();
            argument = actualArgument; sampleRate = actualRate; valid = true;
        }
        return value;
    }
};
struct StereoSample { float l = 0.0f, r = 0.0f; };
} // namespace

struct Engine::Impl {
    explicit Impl(Mode m) : mode(m) {}
    Mode mode;
    Parameters p{};
    Status status{};
    double sr = 48000.0;
    bool prepared = false;
    bool clockReady = false;
    double phaseBeat = 0.0;
    double expectedPpq = 0.0;
    bool expectedValid = false;
    bool wasHold = false;
    bool hadValidMeter = true;

    // Every buffer is allocated by prepare only, never by process.
    std::vector<float> historyL, historyR;
    std::size_t historyWrite = 0, historyCount = 0, silenceCount = 0;
    bool heard = false;
    struct Grain { double phase = 0.0; double start = 0.0; double span = 1.0; } grains[2];
    bool grainsReady = false;
    std::uint32_t grainNumber = 0;

    std::vector<float> callL[2], callR[2];
    struct Segment { std::size_t start = 0, end = 0; };
    std::vector<Segment> callSegments[2];
    std::size_t segmentCount[2] = {0, 0};
    bool segmentActive = false, captureOverflow = false;
    std::size_t segmentStart = 0, signalStart = 0, segmentLastSignal = 0;
    int cachedSlot = -1;
    double cachedStep = -1.0;
    std::size_t cachedSegment = 0;
    std::size_t cachedReadStart = 0;
    bool cachedLegacyRead = false;
    // Live Grid changes and moving Size gate edges use this handover. Static
    // playback retains the original voice, envelopes and exact sample path.
    double fragmentLastGrid = -1.0;
    bool fragmentSourceValid = false, fragmentGateOpen = false;
    double fragmentGateEnvelope = 0.0;
    float fragmentLastShapeTarget = -1.0f;
    float fragmentLastSmoothedShape = -1.0f;
    float fragmentLastL = 0.0f, fragmentLastR = 0.0f;
    float fragmentBridgeL = 0.0f, fragmentBridgeR = 0.0f;
    std::size_t fragmentBridgeLength = 0, fragmentBridgeRemaining = 0;
    int writeBank = 0, readBank = 1;
    std::size_t callCount = 0, readCount = 0;
    bool captureStarted = false, captureAudible = false, bankValid = false;
    double previousPhrase = 0.0;
    bool phraseReady = false;
    std::uint32_t phraseNumber = 0;

    std::vector<float> delayL, delayR;
    std::size_t delayWrite = 0, delayValid = 0;
    float lowL = 0.0f, lowR = 0.0f, toneL = 0.0f, toneR = 0.0f;
    float smoothSlow = 0.0f, smoothDetail = 0.0f, smoothMotif = 0.0f;
    float smoothMix = 0.0f, smoothDrive = 0.0f, smoothSpace = 0.0f;
    float smoothShape = 0.0f, smoothTone = 0.0f, smoothAnswer = 0.0f, smoothMovement = 0.0f;
    double smoothOutputGain = 1.0;
    bool controlsInitialized = false;
    ExactValueCache<float> toneAlphaCache, currentHpCache;
    ExactValueCache<double> driveCompCache;
    void invalidateCoefficients() noexcept {
        toneAlphaCache.invalidate(); currentHpCache.invalidate(); driveCompCache.invalidate();
    }
    bool homeActive = false;
    bool exactDryLastSample = true;
    double homeBeats = 4.0, homeElapsed = 0.0;
    float homeFromMix = 0.0f;
    double homeFromGain = 1.0;

    // Dub Relay owns a separate maximum-4.5-second stereo history. Only prepare
    // allocates it; reset/seek invalidate counters instead of clearing megabytes.
    std::vector<float> dubL, dubR;
    std::size_t dubWrite = 0, dubValid = 0;
    double dubNearSamples = 1.0, dubEnvelope = 0.0, dubEnergy = 0.0;
    float dubLowL = 0.0f, dubLowR = 0.0f, dubToneL = 0.0f, dubToneR = 0.0f;
    float dubHpAlpha = 0.0f;
    double dubRetimeSmoothing = 0.0, dubAttackSmoothing = 0.0, dubReleaseSmoothing = 0.0;
    bool dubTimingReady = false;

    void invalidateDubMemory() noexcept {
        dubWrite = dubValid = 0; dubEnergy = dubEnvelope = 0.0;
        dubLowL = dubLowR = dubToneL = dubToneR = 0.0f;
        dubNearSamples = 1.0; dubTimingReady = false;
    }

    // A separate moving tape head per channel, rather than the musical fixed
    // taps used by Dub Relay. Read-head movement is the actual pitch mechanism.
    std::vector<float> tapeL, tapeR;
    std::size_t tapeWrite = 0, tapeValid = 0;
    double tapeSamplesL = 1.0, tapeSamplesR = 1.0, tapeEnergy = 0.0;
    double tapeTimeSmoothing = 0.0;
    float tapeLowL = 0.0f, tapeLowR = 0.0f, tapeToneL = 0.0f, tapeToneR = 0.0f;
    float tapeHpAlpha = 0.0f;
    bool tapeTimingReady = false;

    void invalidateTapeMemory() noexcept {
        tapeWrite = tapeValid = 0; tapeEnergy = 0.0;
        tapeSamplesL = tapeSamplesR = 1.0; tapeTimingReady = false;
        tapeLowL = tapeLowR = tapeToneL = tapeToneR = 0.0f;
    }

    void invalidateReadCache() noexcept {
        cachedSlot = -1; cachedStep = -1.0;
        cachedSegment = cachedReadStart = 0; cachedLegacyRead = false;
        fragmentLastGrid = -1.0;
        fragmentSourceValid = fragmentGateOpen = false;
        fragmentGateEnvelope = 0.0;fragmentLastShapeTarget = fragmentLastSmoothedShape = -1.0f;
        fragmentLastL = fragmentLastR = fragmentBridgeL = fragmentBridgeR = 0.0f;
        fragmentBridgeLength = fragmentBridgeRemaining = 0;
    }
    void clearState() noexcept {
        invalidateCoefficients();
        status = {};
        clockReady = false; expectedValid = false; wasHold = false; hadValidMeter = true;
        phaseBeat = 0.0;
        historyWrite = historyCount = silenceCount = 0; heard = false;
        grains[0] = {}; grains[1] = {}; grains[1].phase = 0.5;
        grainsReady = false; grainNumber = 0;
        writeBank = 0; readBank = 1; callCount = readCount = 0;
        captureStarted = captureAudible = bankValid = false;
        segmentCount[0] = segmentCount[1] = 0; segmentActive = captureOverflow = false;
        invalidateReadCache();
        previousPhrase = 0.0; phraseReady = false; phraseNumber = 0;
        delayWrite = delayValid = 0; lowL = lowR = toneL = toneR = 0.0f;
        smoothSlow = smoothDetail = smoothMotif = 0.0f; controlsInitialized = false;
        homeActive = false; homeElapsed = 0.0; exactDryLastSample = true;
        invalidateDubMemory();
        invalidateTapeMemory();
        // Existing samples remain allocated but are invalid until written.
        // Delay contents must be cleared on reset without allocating.
        std::fill(delayL.begin(), delayL.end(), 0.0f);
        std::fill(delayR.begin(), delayR.end(), 0.0f);
    }
    void invalidateTimeline(double beat) noexcept {
        invalidateCoefficients();
        phaseBeat = beat;
        expectedValid = false;
        captureStarted = captureAudible = bankValid = false;
        callCount = readCount = 0; phraseReady = false;
        segmentCount[0] = segmentCount[1] = 0; segmentActive = captureOverflow = false;
        invalidateReadCache();
        // History belongs to the prior timeline. Do not expose stale samples.
        historyWrite = historyCount = silenceCount = 0;
        delayWrite = delayValid = 0;
        toneL = toneR = lowL = lowR = 0.0f;
        heard = grainsReady = false;
        status.hasCapturedAudio = false;
        invalidateDubMemory();
        invalidateTapeMemory();
    }
    StereoSample historyStereoAt(double position) const noexcept {
        if (historyL.empty() || historyR.empty()) return {};
        const double n = static_cast<double>(historyL.size());
        double pos = wrap(position, n);
        // Adding a length to a tiny negative remainder can round up to n.
        // Normalise the position before computing both index and fraction.
        if (pos >= n) pos = 0.0;
        const auto i = static_cast<std::size_t>(pos);
        const auto j = (i + 1) % historyL.size();
        const double frac = pos - static_cast<double>(i);
        return {finiteFloat(static_cast<double>(historyL[i]) + (static_cast<double>(historyL[j]) - historyL[i]) * frac),
                finiteFloat(static_cast<double>(historyR[i]) + (static_cast<double>(historyR[j]) - historyR[i]) * frac)};
    }
    StereoSample dubStereoAt(double delaySamples) const noexcept {
        if (dubL.empty() || dubR.empty() || dubValid == 0) return {};
        const auto length = dubL.size();
        const double delay = std::clamp(delaySamples, 1.0, static_cast<double>(length - 2));
        const auto whole = static_cast<std::size_t>(std::floor(delay));
        const double fraction = delay - static_cast<double>(whole);
        // Integer indexing avoids wrap(length-epsilon) rounding up to length.
        const auto newerIndex = dubWrite >= whole ? dubWrite - whole : dubWrite + length - whole;
        const auto olderIndex = newerIndex == 0 ? length - 1 : newerIndex - 1;
        const float newerL = dubValid >= whole ? dubL[newerIndex] : 0.0f;
        const float olderL = dubValid > whole ? dubL[olderIndex] : 0.0f;
        const float newerR = dubValid >= whole ? dubR[newerIndex] : 0.0f;
        const float olderR = dubValid > whole ? dubR[olderIndex] : 0.0f;
        return {finiteFloat(static_cast<double>(newerL) + (static_cast<double>(olderL) - newerL) * fraction),
                finiteFloat(static_cast<double>(newerR) + (static_cast<double>(olderR) - newerR) * fraction)};
    }
    void dub(float l, float r, double beatStep, float slow, float detail, float motif,
             float& wetL, float& wetR) noexcept {
        wetL = wetR = 0.0f;
        if (dubL.empty() || dubR.empty()) return;
        const double targetNear = std::clamp(.75 / beatStep, 1.0, .5 * static_cast<double>(dubL.size() - 2));
        if (!dubTimingReady) {
            dubNearSamples = targetNear; dubTimingReady = true;
        } else {
            // The far head is always exactly twice the near delay. Limit its
            // motion to .25 samples/sample instead of switching read positions.
            dubNearSamples += std::clamp((targetNear - dubNearSamples) * dubRetimeSmoothing, -.125, .125);
        }
        const auto near = dubStereoAt(dubNearSamples), far = dubStereoAt(2.0 * dubNearSamples);
        const double nearL = near.l, nearR = near.r;
        const double farL = far.l, farR = far.r;
        const double farWeight = smoothShape, nearWeight = 1.0 - farWeight;
        const double cross = smoothMovement;
        // Both the two-distance mix and far-head stereo routing are convex.
        const float tapL = finiteFloat(nearWeight * nearL + farWeight * ((1.0 - cross) * farL + cross * farR));
        const float tapR = finiteFloat(nearWeight * nearR + farWeight * ((1.0 - cross) * farR + cross * farL));
        const double phrase = wrap(phaseBeat, 32.0);
        const double window = phrase >= 16.0 ? std::sin(pi * (phrase - 16.0) / 16.0) : 0.0;
        const double throwAmount = static_cast<double>(smoothAnswer) * window;
        const double tonePosition = smoothTone + .30 * slow * smoothMovement + .12 * detail + .25 * motif + .08 * throwAmount;
        const float lpAlpha = toneAlphaCache.get(tonePosition, sr, [&] {
            const double cutoff = std::clamp(250.0 * std::pow(40.0, tonePosition), 180.0, std::min(14000.0, .42 * sr));
            return static_cast<float>(1.0 - std::exp(-tau * cutoff / sr));
        });
        const float highL = finiteFloat(static_cast<double>(tapL) - onePole(tapL, dubLowL, dubHpAlpha));
        const float highR = finiteFloat(static_cast<double>(tapR) - onePole(tapR, dubLowR, dubHpAlpha));
        const float filteredL = onePole(highL, dubToneL, lpAlpha), filteredR = onePole(highR, dubToneR, lpAlpha);
        const double drive = 1.0 + 3.0 * smoothDrive;
        // Derivative is sech^2(drive*x), never larger than one. No drive gain
        // or the old global motif accent is put back into the feedback loop.
        const double coloredL = std::tanh(drive * static_cast<double>(filteredL)) / drive;
        const double coloredR = std::tanh(drive * static_cast<double>(filteredR)) / drive;
        const double feedbackMod = std::clamp(.86 + .12 * slow * smoothMovement + .06 * detail +
                                               .12 * motif + .14 * throwAmount, .50, 1.0);
        const double feedback = .82 * static_cast<double>(smoothSpace) * feedbackMod;
        const double sendMod = std::clamp(.72 + .25 * slow * smoothMovement + .10 * detail + .20 * motif, .35, 1.0);
        const double send = p.hold ? 0.0 : .70 * sendMod * (1.0 + .40 * throwAmount);
        const float writtenL = finiteFloat(static_cast<double>(l) * send + feedback * coloredL);
        const float writtenR = finiteFloat(static_cast<double>(r) * send + feedback * coloredR);
        // Accumulate only logically valid ring contents; stale data after a
        // clear is not read, subtracted, or presented as active echo memory.
        if (dubValid == dubL.size()) {
            dubEnergy -= static_cast<double>(dubL[dubWrite]) * dubL[dubWrite] +
                         static_cast<double>(dubR[dubWrite]) * dubR[dubWrite];
        }
        dubL[dubWrite] = writtenL; dubR[dubWrite] = writtenR;
        dubEnergy = std::max(0.0, dubEnergy + static_cast<double>(writtenL) * writtenL + static_cast<double>(writtenR) * writtenR);
        if (++dubWrite == dubL.size()) dubWrite = 0;
        dubValid = std::min(dubValid + 1, dubL.size());
        const double inputPeak = std::max(std::abs(static_cast<double>(l)), std::abs(static_cast<double>(r)));
        const double envSmoothing = inputPeak > dubEnvelope ? dubAttackSmoothing : dubReleaseSmoothing;
        dubEnvelope += envSmoothing * (inputPeak - dubEnvelope);
        const double duck = 1.0 / (1.0 + 6.0 * static_cast<double>(smoothAnswer) * dubEnvelope);
        // Duck only the audible echoes. Their bounded feedback can continue
        // underneath a new input; the separate full-band dry path is untouched.
        wetL = finiteFloat(coloredL * duck); wetR = finiteFloat(coloredR * duck);
    }
    float tapeAt(const std::vector<float>& buffer, double delaySamples) const noexcept {
        if (buffer.empty() || tapeValid == 0) return 0.0f;
        const auto length = buffer.size();
        const double delay = std::clamp(delaySamples, 1.0, static_cast<double>(length - 2));
        const auto whole = static_cast<std::size_t>(std::floor(delay));
        const double fraction = delay - static_cast<double>(whole);
        const auto newerIndex = tapeWrite >= whole ? tapeWrite - whole : tapeWrite + length - whole;
        const auto olderIndex = newerIndex == 0 ? length - 1 : newerIndex - 1;
        const float newer = tapeValid >= whole ? buffer[newerIndex] : 0.0f;
        const float older = tapeValid > whole ? buffer[olderIndex] : 0.0f;
        return finiteFloat(static_cast<double>(newer) + (static_cast<double>(older) - newer) * fraction);
    }
    void tape(float l, float r, float slow, float detail, float motif, float& wetL, float& wetR) noexcept {
        wetL = wetR = 0.0f;
        if (tapeL.empty() || tapeR.empty()) return;
        const double phrase = wrap(phaseBeat, 32.0);
        const double window = phrase >= 16.0 ? std::sin(pi * (phrase - 16.0) / 16.0) : 0.0;
        const double reply = static_cast<double>(smoothAnswer) * window;
        const double base = .070 + .200 * static_cast<double>(smoothShape);
        const double movement = smoothMovement;
        const double bend = movement * (.160 * slow + .004 * detail + .012 * motif - .018 * reply);
        // Total L/R target difference is at most 2 ms * Motion * |slow|.
        const double stereo = .001 * movement * slow;
        const double targetL = std::clamp(base + bend + stereo, .020, .500) * sr;
        const double targetR = std::clamp(base + bend - stereo, .020, .500) * sr;
        if (!tapeTimingReady) {
            // Starting at the current target avoids a fictitious initial sweep
            // from zero delay. With no musical modulation this is exactly base.
            tapeSamplesL = targetL; tapeSamplesR = targetR; tapeTimingReady = true;
        } else {
            // Reading n-D(n) at delta D in [-.25,.25] yields real source speed
            // in [.75,1.25]. No oscillator or pitch-labelled amplitude LFO.
            tapeSamplesL += std::clamp((targetL - tapeSamplesL) * tapeTimeSmoothing, -.25, .25);
            tapeSamplesR += std::clamp((targetR - tapeSamplesR) * tapeTimeSmoothing, -.25, .25);
        }
        const float delayedL = tapeAt(tapeL, tapeSamplesL), delayedR = tapeAt(tapeR, tapeSamplesR);
        const float lpAlpha = toneAlphaCache.get(smoothTone + .12 * reply, sr, [&] {
            const double cutoff = std::clamp(250.0 * std::pow(40.0, smoothTone + .12 * reply),
                                             180.0, std::min(14000.0, .42 * sr));
            return static_cast<float>(1.0 - std::exp(-tau * cutoff / sr));
        });
        const float highL = finiteFloat(static_cast<double>(delayedL) - onePole(delayedL, tapeLowL, tapeHpAlpha));
        const float highR = finiteFloat(static_cast<double>(delayedR) - onePole(delayedR, tapeLowR, tapeHpAlpha));
        const float filteredL = onePole(highL, tapeToneL, lpAlpha), filteredR = onePole(highR, tapeToneR, lpAlpha);
        const double drive = 1.0 + 3.0 * static_cast<double>(smoothDrive);
        const double coloredL = std::tanh(drive * static_cast<double>(filteredL)) / drive;
        const double coloredR = std::tanh(drive * static_cast<double>(filteredR)) / drive;
        // Normalised nonlinearity has small-signal slope <=1. Feedback routing
        // is channel-preserving (a convex weight of one), with no hidden gain.
        const double feedback = .74 * static_cast<double>(smoothSpace);
        const double send = p.hold ? 0.0 : .68 * (1.0 + .12 * reply);
        const float writtenL = finiteFloat(static_cast<double>(l) * send + feedback * coloredL);
        const float writtenR = finiteFloat(static_cast<double>(r) * send + feedback * coloredR);
        if (tapeValid == tapeL.size()) {
            tapeEnergy -= static_cast<double>(tapeL[tapeWrite]) * tapeL[tapeWrite] +
                          static_cast<double>(tapeR[tapeWrite]) * tapeR[tapeWrite];
        }
        tapeL[tapeWrite] = writtenL; tapeR[tapeWrite] = writtenR;
        tapeEnergy = std::max(0.0, tapeEnergy + static_cast<double>(writtenL) * writtenL + static_cast<double>(writtenR) * writtenR);
        if (++tapeWrite == tapeL.size()) tapeWrite = 0;
        tapeValid = std::min(tapeValid + 1, tapeL.size());
        wetL = finiteFloat(coloredL); wetR = finiteFloat(coloredR);
    }
    void startGrain(Grain& g, float shape, float motion) noexcept {
        const std::size_t available = historyCount;
        if (!available) { g.start = 0.0; g.span = 1.0; return; }
        const double requested = sr * (0.055 + 0.295 * static_cast<double>(shape));
        g.span = std::max(1.0, std::min(requested, static_cast<double>(available)));
        const double room = std::max(0.0, static_cast<double>(available) - g.span);
        const float random = signedNoise(p.seed ^ (grainNumber++ * 0x9e3779b9u));
        const double offset = room * std::clamp(0.18 + 0.25 * motion * (0.3 + 0.7 * smoothAnswer) + 0.10 * random, 0.0, 1.0);
        g.start = static_cast<double>(historyWrite) - g.span - offset;
    }
    void captureHistory(float l, float r, bool advance) noexcept {
        if (!advance || historyL.empty()) return;
        const float energy = std::max(std::abs(l), std::abs(r));
        if (energy > 1.0e-6f) { heard = true; silenceCount = 0; }
        else if (silenceCount < static_cast<std::size_t>(0.08 * sr)) ++silenceCount;
        else return; // retain last valid capture after silence
        if (!heard) return;
        historyL[historyWrite] = l; historyR[historyWrite] = r;
        historyWrite = (historyWrite + 1) % historyL.size();
        historyCount = std::min(historyCount + 1, historyL.size());
        if (!grainsReady && historyCount >= 32) {
            startGrain(grains[0], smoothShape, 0.0f);
            startGrain(grains[1], smoothShape, 0.0f);
            grainsReady = true;
        }
    }
    void morph(float l, float r, float slow, float detail, float motif, bool advance,
               float& wetL, float& wetR) noexcept {
        captureHistory(l, r, advance);
        wetL = wetR = 0.0f;
        if (!grainsReady || !historyCount) return;
        for (auto& g : grains) {
            const float window = static_cast<float>(0.5 - 0.5 * std::cos(tau * g.phase));
            const double pos = g.start + g.phase * g.span;
            const auto sample = historyStereoAt(pos);
            wetL += sample.l * window;
            wetR += sample.r * window;
            // Hold freezes capture and musical modulation, not grain tail playback.
            g.phase += 1.0 / std::max(1.0, g.span);
            if (g.phase >= 1.0) {
                g.phase -= std::floor(g.phase);
                startGrain(g, smoothShape, smoothMovement * (0.5f * slow + 0.15f * detail));
            }
        }
        // Movement remains perceptible when short captures leave no room to
        // move grain heads; zero depths still suppress this modulation.
        const double movement = smoothMovement * (0.30 * slow + 0.12 * detail);
        const double tone = motif == 0.0f ? smoothTone + movement : smoothTone + movement + .55 * motif;
        const float alpha = toneAlphaCache.get(tone, sr, [&] {
            const double cutoff = std::clamp(500.0 * std::pow(14.0, tone), 180.0, std::min(12000.0, 0.42 * sr));
            return static_cast<float>(1.0 - std::exp(-tau * cutoff / sr));
        });
        wetL = onePole(wetL, toneL, alpha); wetR = onePole(wetR, toneR, alpha);
        const double gain = 1.0 + 1.8 * static_cast<double>(smoothDrive);
        const double compensation = driveCompCache.get(gain, sr, [&] { return 1.0 / std::sqrt(gain); });
        wetL = safeWet(std::tanh(static_cast<double>(wetL) * gain) * compensation * 1.6);
        wetR = safeWet(std::tanh(static_cast<double>(wetR) * gain) * compensation * 1.6);
    }
    void current(float l, float r, float slow, float detail, float motif, float& wetL, float& wetR) noexcept {
        // Original full-band source stays in the separate dry path. The moving
        // high-passed layer cannot promise phase-transparent recombination.
        const float hpAlpha = currentHpCache.get(smoothShape, sr, [&] {
            return static_cast<float>(1.0 - std::exp(-tau * (70.0 + 100.0 * smoothShape) / sr));
        });
        const float highL = finiteFloat(static_cast<double>(l) - onePole(l, lowL, hpAlpha));
        const float highR = finiteFloat(static_cast<double>(r) - onePole(r, lowR, hpAlpha));
        const double phrase = wrap(phaseBeat, 32.0);
        const double replyWindow = phrase >= 16.0 ? std::sin(pi * (phrase - 16.0) / 16.0) : 0.0;
        double motion = 0.5 * slow * smoothMovement + 0.12 * detail + 0.10 * smoothAnswer * replyWindow;
        if (motif != 0.0f) motion += .55 * motif;
        const float alpha = toneAlphaCache.get(static_cast<double>(smoothTone) + motion, sr, [&] {
            const double cutoff = std::clamp(500.0 * std::pow(12.0, static_cast<double>(smoothTone) + motion), 180.0, std::min(12000.0, 0.42 * sr));
            return static_cast<float>(1.0 - std::exp(-tau * cutoff / sr));
        });
        const double drive = 1.0 + 2.2 * static_cast<double>(smoothDrive);
        const double comp = driveCompCache.get(drive, sr, [&] { return 1.0 / std::sqrt(drive); });
        const float shapedL = static_cast<float>(std::tanh(static_cast<double>(highL) * drive) * comp);
        const float shapedR = static_cast<float>(std::tanh(static_cast<double>(highR) * drive) * comp);
        const float filteredL = onePole(shapedL, toneL, alpha);
        const float filteredR = onePole(shapedR, toneR, alpha);
        float echoL = 0.0f, echoR = 0.0f;
        if (!delayL.empty()) {
            if (delayValid == delayL.size()) { echoL = delayL[delayWrite]; echoR = delayR[delayWrite]; }
            delayL[delayWrite] = filteredL; delayR[delayWrite] = filteredR;
            delayWrite = (delayWrite + 1) % delayL.size();
            delayValid = std::min(delayValid + 1, delayL.size());
        }
        const double a = 0.85 + 0.15 * static_cast<double>(slow);
        wetL = safeWet(filteredL * a + echoL * smoothSpace * 0.45);
        wetR = safeWet(filteredR * a + echoR * smoothSpace * 0.45);
    }
    void startCall() noexcept {
        captureStarted = true; captureAudible = false; callCount = 0;
        segmentCount[writeBank] = 0; segmentActive = captureOverflow = false;
        invalidateReadCache();
        ++phraseNumber;
    }
    void finishSegment(std::size_t capturedFrames) noexcept {
        if (!segmentActive) return;
        const auto minFrames = static_cast<std::size_t>(std::ceil(sr * 0.002));
        const auto fadeFrames = static_cast<std::size_t>(std::ceil(sr * 0.001));
        const auto soundingFrames = segmentLastSignal - signalStart + 1;
        if (soundingFrames >= minFrames) {
            const auto n = segmentCount[writeBank];
            if (n < callSegments[writeBank].size()) {
                callSegments[writeBank][n] = {segmentStart,
                    std::min(capturedFrames, segmentLastSignal + 1 + fadeFrames)};
                segmentCount[writeBank] = n + 1;
            } else {
                // An incomplete index must not be called a complete capture.
                captureOverflow = true;
            }
        }
        segmentActive = false;
    }
    void indexCapturedSample(float l, float r, std::size_t index) noexcept {
        const auto gapFrames = static_cast<std::size_t>(std::ceil(sr * 0.002));
        const auto fadeFrames = static_cast<std::size_t>(std::ceil(sr * 0.001));
        const bool audible = std::max(std::abs(l), std::abs(r)) > 1.0e-6f;
        if (audible) {
            captureAudible = true;
            if (!segmentActive) {
                signalStart = index;
                segmentStart = index > fadeFrames ? index - fadeFrames : 0;
                segmentActive = true;
            }
            segmentLastSignal = index;
        } else if (segmentActive && index - segmentLastSignal >= gapFrames) {
            finishSegment(index + 1);
        }
    }
    void closeCall() noexcept {
        finishSegment(callCount);
        if (captureStarted && captureAudible && !captureOverflow &&
            callCount > 64 && segmentCount[writeBank] > 0) {
            std::swap(writeBank, readBank);
            readCount = callCount; bankValid = true;
            // No state from the previous answer may leak into the new bank.
            toneL = toneR = 0.0f;
        } else { bankValid = false; readCount = 0; }
        invalidateReadCache();
        captureStarted = false; callCount = 0;
    }
    std::size_t nearestSegment(std::size_t target) const noexcept {
        const auto& segments = callSegments[readBank];
        const std::size_t count = segmentCount[readBank];
        std::size_t lo = 0, hi = count;
        while (lo < hi) {
            const auto mid = lo + (hi - lo) / 2;
            if (segments[mid].start < target) lo = mid + 1; else hi = mid;
        }
        if (lo == 0) return 0;
        if (lo >= count) return count - 1;
        return target - segments[lo - 1].start <= segments[lo].start - target ? lo - 1 : lo;
    }
    std::size_t positionedSegment(std::size_t target) const noexcept {
        const auto& segments = callSegments[readBank];
        const auto count = segmentCount[readBank];
        std::size_t lo = 0, hi = count;
        while (lo < hi) {
            const auto mid = lo + (hi - lo) / 2;
            if (segments[mid].start <= target) lo = mid + 1; else hi = mid;
        }
        // Containment takes priority over a future segment's closer start.
        if (lo > 0 && target < segments[lo - 1].end) return lo - 1;
        // In a silent gap retain the existing closest-start choice of real audio.
        return nearestSegment(target);
    }
    void dialogueVoice(float l, float r, double beat, double beatStep, bool advance,
                  float slow, float detail, float motif, float& wetL, float& wetR) noexcept {
        wetL = wetR = 0.0f;
        fragmentSourceValid = fragmentGateOpen = false;
        fragmentGateEnvelope = 0.0;
        const double phrase = wrap(beat, 32.0);
        if (!phraseReady) {
            previousPhrase = phrase; phraseReady = true;
            // Only a genuine first-sample phrase boundary begins a complete call.
            if (phrase <= beatStep * 1.5) startCall();
        } else if (advance) {
            if (phrase < previousPhrase) startCall();
            else if (previousPhrase < 16.0 && phrase >= 16.0) closeCall();
            previousPhrase = phrase;
        }
        if (phrase < 16.0) {
            if (advance && captureStarted) {
                if (callCount < callL[writeBank].size()) {
                    callL[writeBank][callCount] = l;
                    callR[writeBank][callCount] = r;
                    indexCapturedSample(l, r, callCount);
                    ++callCount;
                } else { captureStarted = false; captureAudible = false; }
            }
            return;
        }
        // During Hold/Stop no new fragment is triggered; delay tails continue.
        if (!bankValid || readCount == 0 || segmentCount[readBank] == 0 || !advance) return;
        fragmentSourceValid = true;
        const double answerBeat = phrase - 16.0;
        const double step = p.fragmentStepBeats;
        const int slotsPerBar = static_cast<int>(std::lround(4.0 / step));
        const int slot = static_cast<int>(std::floor(answerBeat / step));
        const int pattern = slot % slotsPerBar;
        const double within = wrap(answerBeat / step, 1.0);
        // Project the same 16th-note mother motif onto the selected grid,
        // preserving rests. Collisions merge rather than producing doubles.
        const auto project = [step, slotsPerBar](double beatOffset) noexcept {
            return std::clamp(static_cast<int>(std::lround(beatOffset / step)), 0, slotsPerBar - 1);
        };
        const auto h = hash32(p.seed ^ (phraseNumber * 0x9e3779b9u) ^ static_cast<unsigned int>(pattern));
        const bool selected = pattern == project(0.0) || pattern == project(1.5) ||
                              pattern == project(2.75) ||
                              (pattern == project(3.75) && smoothAnswer > 0.35f && (h & 1u));
        if (!selected) return;
        // Cache one start per trigger. Parameter smoothing may change the gate
        // later in this slot; playback/fades are always bounded by what remains.
        const double gateFrames = (0.45 + 0.55 * smoothShape) * step / beatStep;
        if (cachedSlot != slot || cachedStep != step || cachedLegacyRead != p.legacyFragmentRead) {
            // Choose a real nonempty source segment close to this answer's
            // corresponding call time. The immutable bank is never rewritten.
            const double targetBeat = std::floor(answerBeat / step) * step;
            const double drift = 0.014 * smoothMovement * static_cast<double>(slow) +
                                 0.004 * static_cast<double>(detail);
            const double randomOffset = 0.008 * smoothAnswer * signedNoise(h);
            const double readNorm = std::clamp(targetBeat / 16.0 + drift + randomOffset, 0.0, 0.999999);
            const auto target = std::min(readCount - 1, static_cast<std::size_t>(readNorm * readCount));
            cachedSegment = p.legacyFragmentRead ? nearestSegment(target) : positionedSegment(target);
            const auto& selectedSegment = callSegments[readBank][cachedSegment];
            if (selectedSegment.end <= selectedSegment.start || selectedSegment.end > readCount) {
                invalidateReadCache(); return;
            }
            cachedReadStart = selectedSegment.start;
            if (!p.legacyFragmentRead) {
                const auto length = selectedSegment.end - selectedSegment.start;
                const auto desiredGateFrames = std::max<std::size_t>(1, static_cast<std::size_t>(std::ceil(gateFrames)));
                // Tiny hits retain their leading edge. A long segment follows
                // the target without leaving too little source for this gate.
                if (length > desiredGateFrames) {
                    cachedReadStart = std::clamp(target, selectedSegment.start, selectedSegment.end - desiredGateFrames);
                }
            }
            cachedSlot = slot; cachedStep = step;
            cachedLegacyRead = p.legacyFragmentRead;
        }
        if (cachedSegment >= segmentCount[readBank]) { invalidateReadCache(); return; }
        const Segment& segment = callSegments[readBank][cachedSegment];
        const auto readStart = p.legacyFragmentRead ? segment.start : cachedReadStart;
        if (segment.end <= segment.start || readStart < segment.start || readStart >= segment.end || segment.end > readCount) { invalidateReadCache(); return; }
        const std::size_t segmentFrames = p.legacyFragmentRead ? segment.end - segment.start : segment.end - readStart;
        const std::size_t offset = static_cast<std::size_t>((within * step) / beatStep);
        // Shape controls a gate limit without stretching a short captured hit
        // under a long window or artificially normalising its volume.
        if (offset >= segmentFrames || static_cast<double>(offset) >= gateFrames) return;
        fragmentGateOpen = true;
        const std::size_t playable = std::min(segmentFrames, static_cast<std::size_t>(std::ceil(gateFrames)));
        const auto fadeFrames = std::max<std::size_t>(1, static_cast<std::size_t>(std::ceil(sr * 0.001)));
        const double fadeIn = std::min(1.0, static_cast<double>(offset + 1) / fadeFrames);
        const double fadeOut = std::min(1.0, static_cast<double>(playable - offset) / fadeFrames);
        const double level = fadeIn * fadeOut * (0.3 + 0.7 * smoothAnswer);
        fragmentGateEnvelope = fadeIn * fadeOut;
        const auto index = p.legacyFragmentRead ? segment.start + offset : readStart + offset;
        const double tone = motif == 0.0f ? static_cast<double>(smoothTone) : smoothTone + .55 * motif;
        const double cutoff = std::clamp(500.0 * std::pow(14.0, tone), 180.0, std::min(12000.0, 0.42 * sr));
        const float alpha = static_cast<float>(1.0 - std::exp(-tau * cutoff / sr));
        const float sampleL = onePole(callL[readBank][index], toneL, alpha);
        const float sampleR = onePole(callR[readBank][index], toneR, alpha);
        const double drive = 1.0 + 1.8 * smoothDrive;
        const double comp = 1.0 / std::sqrt(drive);
        wetL = safeWet(std::tanh(static_cast<double>(sampleL) * drive) * comp * level);
        wetR = safeWet(std::tanh(static_cast<double>(sampleR) * drive) * comp * level);
    }
    void dialogue(float l, float r, double beat, double beatStep, bool advance,
                  float slow, float detail, float motif, float& wetL, float& wetR) noexcept {
        const bool answerWasValid = advance && bankValid && wrap(beat,32.0)>=16.0;
        const bool gridChanged = answerWasValid && fragmentLastGrid>0.0
                              && p.fragmentStepBeats!=fragmentLastGrid;
        const float previousL=fragmentLastL, previousR=fragmentLastR;
        const bool previousGateOpen=fragmentGateOpen;
        const double previousEnvelope=fragmentGateEnvelope;
        // Float smoothing can stall short of its target. Only actual movement
        // may extend a gate handover; a residual must not alter static gates.
        const bool shapeMoving=fragmentLastSmoothedShape>=0.0f
                            && smoothShape!=fragmentLastSmoothedShape
                            && std::abs(static_cast<double>(smoothShape)-p.shape)>1.0e-6;
        const bool shapeTargetChanged=fragmentLastShapeTarget>=0.0f && p.shape!=fragmentLastShapeTarget;
        dialogueVoice(l,r,beat,beatStep,advance,slow,detail,motif,wetL,wetR);
        // Clear/seek/new call/invalid meter and Hold/Stop must never emit a
        // stale handover sample. Existing memory/transport policy stays intact.
        if (!advance || !bankValid || !fragmentSourceValid || readCount==0 || segmentCount[readBank]==0 || wrap(beat,32.0)<16.0) {
            fragmentLastGrid=-1.0;fragmentBridgeRemaining=0;
            fragmentGateOpen=false;
            fragmentGateEnvelope=0.0;fragmentLastShapeTarget=fragmentLastSmoothedShape=-1.0f;
            fragmentLastL=fragmentLastR=0.0f;return;
        }
        // The raw voice can invalidate its source cache. Do not resurrect a
        // saved handover sample after that defensive invalidation.
        const bool inFade=(previousGateOpen && previousEnvelope<1.0)
                       ||(fragmentGateOpen && fragmentGateEnvelope<1.0);
        const bool fadeBoundary=(previousEnvelope>=1.0)!=(fragmentGateEnvelope>=1.0);
        const bool movingGateEdge=shapeMoving && (previousGateOpen!=fragmentGateOpen
                               ||fadeBoundary ||(shapeTargetChanged && inFade));
        if ((gridChanged || movingGateEdge) && fragmentLastGrid>0.0) {
            fragmentBridgeL=previousL;fragmentBridgeR=previousR;
            fragmentBridgeLength=std::max<std::size_t>(2,static_cast<std::size_t>(std::ceil(sr*0.001)));
            fragmentBridgeRemaining=fragmentBridgeLength;
        }
        if (fragmentBridgeRemaining) {
            const double t=static_cast<double>(fragmentBridgeLength-fragmentBridgeRemaining)
                          /static_cast<double>(fragmentBridgeLength-1);
            const double blend=t*t*(3.0-2.0*t);
            // Convex weights: no interpolation overshoot or added feedback.
            wetL=static_cast<float>(fragmentBridgeL*(1.0-blend)+wetL*blend);
            wetR=static_cast<float>(fragmentBridgeR*(1.0-blend)+wetR*blend);
            --fragmentBridgeRemaining;
        }
        fragmentLastGrid=p.fragmentStepBeats;
        fragmentLastShapeTarget=p.shape;
        fragmentLastSmoothedShape=smoothShape;
        fragmentLastL=wetL;fragmentLastR=wetR;
    }
};

Engine::Engine(Mode mode) : impl(std::make_unique<Impl>(mode)) {}
Engine::~Engine() = default;
Engine::Engine(Engine&&) noexcept = default;
Engine& Engine::operator=(Engine&&) noexcept = default;

void Engine::prepare(double sampleRate, std::size_t /* maxBlockSize */) {
    auto& s = *impl;
    s.sr = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 48000.0;
    if (s.mode == Mode::DubRelay) {
        s.dubHpAlpha = static_cast<float>(1.0 - std::exp(-tau * 80.0 / s.sr));
        s.dubRetimeSmoothing = 1.0 - std::exp(-1.0 / (.050 * s.sr));
        s.dubAttackSmoothing = 1.0 - std::exp(-1.0 / (.005 * s.sr));
        s.dubReleaseSmoothing = 1.0 - std::exp(-1.0 / (.120 * s.sr));
        const auto dubSize = static_cast<std::size_t>(std::ceil(s.sr * 4.5)) + 2;
        s.dubL.assign(dubSize, 0.0f); s.dubR.assign(dubSize, 0.0f);
        s.delayL.clear(); s.delayR.clear();
    } else if (s.mode == Mode::TapeLoom) {
        s.tapeHpAlpha = static_cast<float>(1.0 - std::exp(-tau * 80.0 / s.sr));
        s.tapeTimeSmoothing = 1.0 - std::exp(-1.0 / (.030 * s.sr));
        const auto tapeSize = static_cast<std::size_t>(std::ceil(s.sr * .6)) + 2;
        s.tapeL.assign(tapeSize, 0.0f); s.tapeR.assign(tapeSize, 0.0f);
        s.delayL.clear(); s.delayR.clear();
    } else {
        const auto delaySize = static_cast<std::size_t>(std::ceil(s.sr * 0.173)) + 1;
        s.delayL.assign(delaySize, 0.0f); s.delayR.assign(delaySize, 0.0f);
    }
    if (s.mode == Mode::SampleMorph) {
        const auto n = static_cast<std::size_t>(std::ceil(s.sr * 2.0)) + 2;
        s.historyL.assign(n, 0.0f); s.historyR.assign(n, 0.0f);
    } else if (s.mode == Mode::FragmentDialogue) {
        // At 20 BPM one 16-beat call requires 48 seconds of stereo audio.
        const auto n = static_cast<std::size_t>(std::ceil(s.sr * 48.0)) + 2;
        for (int i = 0; i != 2; ++i) {
            s.callL[i].assign(n, 0.0f); s.callR[i].assign(n, 0.0f);
            s.callSegments[i].assign(8192, {});
        }
    }
    s.prepared = true;
    s.clearState();
}
void Engine::reset() noexcept { if (impl) impl->clearState(); }
void Engine::setParameters(const Parameters& in) noexcept {
    auto& p = impl->p;
    p.shape = unit(in.shape, 0.45f); p.tone = unit(in.tone, 0.58f);
    p.drive = unit(in.drive, 0.25f); p.space = unit(in.space, 0.22f);
    p.answer = unit(in.answer, 0.55f); p.movement = unit(in.movement, 0.45f);
    p.mix = unit(in.mix, 0.38f); p.slowDepth = unit(in.slowDepth, 0.35f);
    p.detailDepth = unit(in.detailDepth, 0.15f);
    p.motifDepth = unit(in.motifDepth, 0.20f); p.motifBeats = motifPeriod(in.motifBeats);
    p.outputDb = std::isfinite(in.outputDb) ? std::clamp(in.outputDb, -60.0f, 12.0f) : -3.0f;
    p.slowBeats = period(in.slowBeats, 32.0); p.detailBeats = period(in.detailBeats, 4.0);
    const double step = std::isfinite(in.fragmentStepBeats) ? in.fragmentStepBeats : 0.25;
    p.fragmentStepBeats = step < 0.375 ? 0.25 : step < 0.75 ? 0.5 : 1.0;
    p.hold = in.hold; p.seed = in.seed; p.legacyFragmentRead = in.legacyFragmentRead;
}
Parameters Engine::getParameters() const noexcept { return impl->p; }
Status Engine::getStatus() const noexcept { return impl->status; }
void Engine::beginHome(double durationBeats) noexcept {
    auto& s = *impl;
    s.homeBeats = std::isfinite(durationBeats) ? std::clamp(durationBeats, 0.25, 32.0) : 4.0;
    s.homeElapsed = 0.0;
    s.homeFromMix = s.controlsInitialized ? s.smoothMix : s.p.mix;
    s.homeFromGain = s.controlsInitialized ? s.smoothOutputGain : std::pow(10.0, double(s.p.outputDb) / 20.0);
    // An explicit dry bypass may precede the button by only one sample.
    // Its hidden 12 ms smoother must never make Home bring wet audio back.
    if (s.controlsInitialized && s.exactDryLastSample) {
        s.homeFromMix = 0.0f; s.homeFromGain = 1.0;
        s.smoothMix = 0.0f; s.smoothOutputGain = 1.0;
    }
    s.homeActive = s.homeFromMix != 0.0f || s.homeFromGain != 1.0;
    s.status.homeActive = s.homeActive; s.status.homeProgress = s.homeActive ? 0.0 : 1.0;
}

void Engine::process(float* left, float* right, std::size_t frames, const Context& ctx) noexcept {
    if (!impl || !left || !right || !frames) return;
    auto& s = *impl;
    const auto& p = s.p;
    const double bpm = std::isfinite(ctx.bpm) ? std::clamp(ctx.bpm, 20.0, 300.0) : 140.0;
    const double beatStep = bpm / (60.0 * s.sr);
    const bool hasPosition = ctx.hasPosition && std::isfinite(ctx.ppq);
    const bool meterOk = ctx.numerator == 4 && ctx.denominator == 4;
    if (!s.clockReady) {
        s.phaseBeat = hasPosition ? ctx.ppq : 0.0;
        s.clockReady = true;
    } else if (ctx.discontinuity || (hasPosition && s.expectedValid && !p.hold && !s.wasHold &&
               std::abs(ctx.ppq - s.expectedPpq) > 0.05) || (meterOk && !s.hadValidMeter)) {
        s.invalidateTimeline(hasPosition ? ctx.ppq : 0.0);
    }
    s.hadValidMeter = meterOk;
    if (!meterOk && s.mode == Mode::FragmentDialogue) {
        s.captureStarted = s.bankValid = false; s.readCount = s.callCount = 0;
        s.delayWrite = s.delayValid = 0; s.phraseReady = false;
    }
    const bool advance = ctx.playing && !p.hold;
    const float smoothing = static_cast<float>(1.0 - std::exp(-1.0 / (0.012 * s.sr)));
    if (!s.controlsInitialized) {
        s.smoothMix = p.mix; s.smoothDrive = p.drive; s.smoothSpace = p.space;
        s.smoothShape = p.shape; s.smoothTone = p.tone;
        s.smoothAnswer = p.answer; s.smoothMovement = p.movement;
        s.smoothOutputGain = std::pow(10.0, static_cast<double>(p.outputDb) / 20.0);
        s.controlsInitialized = true;
    }
    const double outputGain = std::pow(10.0, static_cast<double>(p.outputDb) / 20.0);
    // New user/host Mix or Output targets take control from a committed Home.
    if (s.homeActive && (p.mix != 0.0f || p.outputDb != 0.0f)) {
        s.homeActive = false; s.status.homeProgress = 0.0;
    }
    s.status.wetPeak = 0.0f;
    for (std::size_t i = 0; i < frames; ++i) {
        const float inL = finiteInput(left[i]), inR = finiteInput(right[i]);
        const double slowAngle = tau * wrap(s.phaseBeat, p.slowBeats) / p.slowBeats;
        const double detailAngle = tau * wrap(s.phaseBeat, p.detailBeats) / p.detailBeats;
        const float slow = static_cast<float>(std::sin(slowAngle)) * p.slowDepth;
        const float detail = static_cast<float>(std::sin(detailAngle)) * p.detailDepth;
        s.smoothSlow += smoothing * (slow - s.smoothSlow);
        s.smoothDetail += smoothing * (detail - s.smoothDetail);
        if (s.homeActive) {
            s.homeElapsed = std::min(s.homeBeats, s.homeElapsed + beatStep);
            const double t = std::clamp(s.homeElapsed / s.homeBeats, 0.0, 1.0);
            const double curve = t * t * (3.0 - 2.0 * t);
            s.smoothMix = static_cast<float>(s.homeFromMix * (1.0 - curve));
            s.smoothOutputGain = s.homeFromGain + (1.0 - s.homeFromGain) * curve;
            s.status.homeProgress = t;
            if (s.homeBeats - s.homeElapsed < 1.0e-9) {
                s.homeActive = false; s.status.homeProgress = 1.0;
                s.smoothMix = 0.0f; s.smoothOutputGain = 1.0;
            }
        } else {
            s.smoothMix += smoothing * (p.mix - s.smoothMix);
            s.smoothOutputGain += smoothing * (outputGain - s.smoothOutputGain);
        }
        s.smoothDrive += smoothing * (p.drive - s.smoothDrive);
        s.smoothSpace += smoothing * (p.space - s.smoothSpace);
        s.smoothShape += smoothing * (p.shape - s.smoothShape);
        s.smoothTone += smoothing * (p.tone - s.smoothTone);
        s.smoothAnswer += smoothing * (p.answer - s.smoothAnswer);
        s.smoothMovement += smoothing * (p.movement - s.smoothMovement);
        const float motif = motifAt(s.phaseBeat, p.motifBeats, p.motifDepth, s.smoothAnswer);
        s.smoothMotif += smoothing * (motif - s.smoothMotif);
        float wetL = 0.0f, wetR = 0.0f;
        if (s.prepared) {
            switch (s.mode) {
            case Mode::SampleMorph:
                s.morph(inL, inR, s.smoothSlow, s.smoothDetail, s.smoothMotif, !p.hold, wetL, wetR); break;
            case Mode::SynthCurrent:
                s.current(inL, inR, s.smoothSlow, s.smoothDetail, s.smoothMotif, wetL, wetR); break;
            case Mode::FragmentDialogue:
                if (meterOk) s.dialogue(inL, inR, s.phaseBeat, beatStep, advance, s.smoothSlow, s.smoothDetail, s.smoothMotif, wetL, wetR); break;
            case Mode::DubRelay:
                s.dub(inL, inR, beatStep, s.smoothSlow, s.smoothDetail, s.smoothMotif, wetL, wetR); break;
            case Mode::TapeLoom:
                s.tape(inL, inR, s.smoothSlow, s.smoothDetail, s.smoothMotif, wetL, wetR); break;
            }
        }
        if (s.mode != Mode::DubRelay && s.mode != Mode::TapeLoom && s.smoothMotif != 0.0f) {
            // A small accent makes the motif effective even for narrow-band
            // samples; only the processed layer changes, never the dry path.
            const double accent = 1.0 + .35 * static_cast<double>(s.smoothMotif);
            wetL = finiteFloat(static_cast<double>(wetL) * accent);
            wetR = finiteFloat(static_cast<double>(wetR) * accent);
        }
        if (s.prepared && s.mode != Mode::SynthCurrent && s.mode != Mode::DubRelay && s.mode != Mode::TapeLoom && !s.delayL.empty()) {
            if (s.mode == Mode::FragmentDialogue && !s.bankValid) {
                // Stale fragments may not leak after seek or an incomplete call.
                s.delayWrite = s.delayValid = 0;
            } else {
                const float tailL = s.delayValid == s.delayL.size() ? s.delayL[s.delayWrite] : 0.0f;
                const float tailR = s.delayValid == s.delayR.size() ? s.delayR[s.delayWrite] : 0.0f;
                s.delayL[s.delayWrite] = wetL; s.delayR[s.delayWrite] = wetR;
                s.delayWrite = (s.delayWrite + 1) % s.delayL.size();
                s.delayValid = std::min(s.delayValid + 1, s.delayL.size());
                wetL = safeWet(static_cast<double>(wetL) + tailL * s.smoothSpace * 0.45);
                wetR = safeWet(static_cast<double>(wetR) + tailR * s.smoothSpace * 0.45);
            }
        }
        s.status.wetPeak = std::max(s.status.wetPeak, std::max(std::abs(wetL), std::abs(wetR)));
        // Home owns its envelope; its endpoint restores the exact dry path.
        if (!s.homeActive && p.mix == 0.0f && p.outputDb == 0.0f) {
            left[i] = inL; right[i] = inR;
            s.exactDryLastSample = true;
        } else {
            s.exactDryLastSample = false;
            const double wet = s.smoothMix;
            left[i] = finiteFloat((static_cast<double>(inL) * (1.0 - wet) + static_cast<double>(wetL) * wet) * s.smoothOutputGain);
            right[i] = finiteFloat((static_cast<double>(inR) * (1.0 - wet) + static_cast<double>(wetR) * wet) * s.smoothOutputGain);
        }
        if (advance) s.phaseBeat += beatStep;
    }
    s.status.phraseBeat = wrap(s.phaseBeat, 32.0);
    s.status.motifValue = s.smoothMotif;
    s.status.motifPhase = wrap(s.phaseBeat, p.motifBeats) / p.motifBeats;
    s.status.homeActive = s.homeActive;
    s.status.hasCapturedAudio = s.mode == Mode::SampleMorph ? s.heard :
                                s.mode == Mode::FragmentDialogue ? s.bankValid :
                                s.mode == Mode::DubRelay ? s.dubEnergy > 1.0e-10 :
                                s.mode == Mode::TapeLoom ? s.tapeEnergy > 1.0e-10 : false;
    s.status.waitingForCall = s.mode == Mode::FragmentDialogue && (!s.bankValid || !meterOk);
    s.expectedPpq = hasPosition ? ctx.ppq + (ctx.playing ? beatStep * static_cast<double>(frames) : 0.0) : 0.0;
    s.expectedValid = hasPosition;
    s.wasHold = p.hold;
}
} // namespace masher

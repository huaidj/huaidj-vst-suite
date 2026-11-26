#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <array>
#include "MasherDsp.h"

class MasherProcessor : public juce::AudioProcessor {
public:
    MasherProcessor();
    const juce::String getName() const override;
    void prepareToPlay(double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    double getTailLengthSeconds() const override;
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    int getNumPrograms() override { return 3; }
    int getCurrentProgram() override { return program.load(); }
    void setCurrentProgram(int) override;
    const juce::String getProgramName(int) override;
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    void requestClear() { clearRequested.store(true); }
    // Message-thread action; host parameters store the final dry target.
    void requestHome();
    juce::String statusText() const;
    juce::AudioProcessorValueTreeState state;
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
private:
    masher::Engine engine;
    double sr = 48000.0, internalBeat = 0.0, expectedBeat = 0.0;
    bool hadBeat = false;
    std::atomic<bool> sampleRateSupported {true};
    std::atomic<bool> clearRequested { false }, captured { false }, waiting { false }, synced { false };
    std::atomic<int> program { 0 };
    // Odd = GUI is committing Mix/Output; even = complete transaction.
    std::atomic<unsigned int> homeRevision { 0 };
    unsigned int handledHomeRevision = 0;
    std::atomic<bool> returningHome { false };
    std::atomic<float> homeProgress { 0.0f };
    std::atomic<bool> legacyFragmentRead { false };
    enum RawParameter { Shape,Tone,Drive,Space,Answer,Movement,Mix,Output,
        SlowDepth,SlowRate,DetailDepth,DetailRate,Hold,Grid,MotifDepth,MotifRate,RawCount };
    std::array<std::atomic<float>*,RawCount> rawParameters {};
    float value(RawParameter) const noexcept;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MasherProcessor)
};


// Included inside JuceVST3Component, only in the disposable Mdub build.
// Read-only preview of the queues. JUCE still applies the terminal values
// through its own parameter/state machinery once per block.
struct DubSteps
{
    struct DubStepEvent { int offset; float value; };
    struct Lane
    {
        DubStepEvent points[64];
        int count = 0;
    };
    Lane output, bypass;
    bool active = false;
};

DubSteps readDubSteps (Vst::ProcessData& data)
{
    auto* changes = data.inputParameterChanges;
    if (changes == nullptr || data.numSamples < 2 || data.numSamples > processSetup.maxSamplesPerBlock
        || data.symbolicSampleSize != Vst::kSample32 || processSetup.symbolicSampleSize != Vst::kSample32
        || data.numInputs != 1 || data.numOutputs != 1 || data.inputs == nullptr || data.outputs == nullptr
        || data.inputs->numChannels != 2 || data.outputs->numChannels != 2
        || pluginInstance->getBypassParameter() != nullptr)
        return {};

    using Clock = Vst::ProcessContext;
    const auto& ctx = processContext;
    if ((ctx.state & Clock::kPlaying) != 0)
    {
        if ((ctx.state & Clock::kCycleActive) != 0
            || ctx.projectTimeSamples > std::numeric_limits<Steinberg::int64>::max() - data.numSamples)
            return {};
        if ((ctx.state & Clock::kProjectTimeMusicValid) != 0
            && ((ctx.state & Clock::kTempoValid) == 0 || ! std::isfinite (ctx.projectTimeMusic)
                || ! (ctx.tempo >= 20 && ctx.tempo <= 300)
                || ctx.sampleRate != processSetup.sampleRate || ! (ctx.sampleRate > 0)))
            return {};
    }

    const auto lanes = changes->getParameterCount();
    if (lanes < 1 || lanes > 2)
        return {};

    DubSteps result {};
    for (int i = 0; i < lanes; ++i)
    {
        auto* queue = changes->getParameterData (i);
        if (queue == nullptr)
            return {};

        const auto id = queue->getParameterId();
        const bool bypass = id == 1652125811u;
        if (! bypass && id != 1141971201u)
            return {};

        auto& lane = bypass ? result.bypass : result.output;
        const int n = queue->getPointCount();
        if (lane.count != 0 || n < 1 || n > (int) std::size (lane.points) || (lanes == 1 && n == 1))
            return {};

        auto* param = comPluginInstance->getParamForVSTParamID (id);
        auto* ranged = dynamic_cast<RangedAudioParameter*> (param);
        if (param == nullptr || (bypass ? param != comPluginInstance->getBypassParameter() : ranged == nullptr))
            return {};

        double previous = 0;
        int last = -1;
        for (int j = 0; j < n; ++j)
        {
            Steinberg::int32 offset = 0;
            double value = 0;
            if (queue->getPoint (j, offset, value) != kResultTrue || offset <= last
                || offset >= data.numSamples || ! (value >= 0 && value <= 1)
                || (bypass && value != 0 && value != 1))
                return {};

            // Explicit sample-zero anchor, held plateaus, adjacent jump pairs.
            // A change across a gap is a ramp, not a step.
            if (j == 0 || value != previous)
            {
                if (offset != last + 1)
                    return {};
                lane.points[lane.count++] = { offset, bypass ? (float) value
                                                            : ranged->convertFrom0to1 ((float) value) };
                result.active |= offset > 0;
            }
            last = offset;
            previous = value;
        }
    }
    return result;
}

void renderDubSteps (AudioBuffer<float>& audio, const DubSteps& steps)
{
    const auto start = processContext;
    const auto n = audio.getNumSamples();
    bool dry = comPluginInstance->getBypassParameter()->getValue() >= 0.5f;
    std::optional<float> output;
    int o = 0, b = 0;
    for (int pos = 0; pos < n;)
    {
        const auto& gain = steps.output;
        const auto& gate = steps.bypass;
        if (o < gain.count && gain.points[o].offset == pos)
            output = gain.points[o++].value;
        if (b < gate.count && gate.points[b].offset == pos)
            dry = gate.points[b++].value >= 0.5f;

        const int next = jmin (o < gain.count ? gain.points[o].offset : n,
                               b < gate.count ? gate.points[b].offset : n);
        using Clock = Vst::ProcessContext;
        if ((start.state & Clock::kPlaying) != 0)
        {
            processContext.projectTimeSamples = start.projectTimeSamples + pos;
            if ((start.state & Clock::kProjectTimeMusicValid) != 0)
                processContext.projectTimeMusic = start.projectTimeMusic + pos * start.tempo / (60 * start.sampleRate);
        }

        AudioBuffer<float> view (audio.getArrayOfWritePointers(), 2, pos, next - pos);
        if (dry)
            pluginInstance->processBlockBypassed (view, midiBuffer);
        else
            ::renderDubSlice (*pluginInstance, view, midiBuffer, output, n);
        pos = next;
    }
    processContext = start;
}

#include "Plugin/PluginProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include "DSP/Engine/ParamTable.h"
#include "Plugin/PluginEditor.h"

namespace zygote::distort
{
namespace
{
    std::uint32_t encodeOrderCode (const std::array<dsp::ModuleId, dsp::kNumModules>& order)
    {
        std::uint32_t code = 0;
        for (int k = 0; k < dsp::kNumModules; ++k)
            code |= ((std::uint32_t) order[(std::size_t) k] & 0xFu) << (4 * k);
        return code;
    }
    std::array<dsp::ModuleId, dsp::kNumModules> decodeOrderCode (std::uint32_t code)
    {
        std::array<dsp::ModuleId, dsp::kNumModules> order {};
        for (int k = 0; k < dsp::kNumModules; ++k)
            order[(std::size_t) k] = (dsp::ModuleId) ((code >> (4 * k)) & 0xFu);
        return order;
    }
    std::uint32_t encodeLaneCode (const std::array<int, dsp::kNumModules>& lanes)
    {
        std::uint32_t code = 0;
        for (int m = 0; m < dsp::kNumModules; ++m)
            code |= (lanes[(std::size_t) m] ? 1u : 0u) << m;
        return code;
    }
    std::array<int, dsp::kNumModules> decodeLaneCode (std::uint32_t code)
    {
        std::array<int, dsp::kNumModules> lanes {};
        for (int m = 0; m < dsp::kNumModules; ++m)
            lanes[(std::size_t) m] = (int) ((code >> m) & 1u);
        return lanes;
    }
    const std::array<dsp::ModuleId, dsp::kNumModules> kDefaultOrder { dsp::ModuleId::Driver, dsp::ModuleId::Distortion,
                                                                       dsp::ModuleId::Saturator, dsp::ModuleId::Exciter };
    const std::array<int, dsp::kNumModules> kDefaultLanes { 0, 0, 1, 1 };
} // namespace

ZygoteDistortProcessor::ZygoteDistortProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state (*this, &undoManager, "ZYGOTE_DISTORT_STATE", params::createParameterLayout()),
      reader (state),
      guiReader (state),
      engine (std::make_unique<dsp::ZhiaEngine>())
{
    bypassParameter = dynamic_cast<juce::AudioParameterBool*> (state.getParameter ("bypass"));
    jassert (bypassParameter != nullptr);
    orderCode.store (encodeOrderCode (kDefaultOrder));
    laneCode.store (encodeLaneCode (kDefaultLanes));
    state.state.setProperty ("order", juce::String (dsp::encodeOrder (kDefaultOrder)), nullptr);
    state.state.setProperty ("lanes", juce::String (dsp::encodeLanes (kDefaultLanes)), nullptr);
    engineParams.order = kDefaultOrder;
    engineParams.lane = kDefaultLanes;
    reader.read (engineParams);
    engine->setParameters (engineParams);
    // Routing lives in the state tree: undo/redo and state restores reach the audio thread
    // through this listener.
    state.state.addListener (this);
    startTimerHz (10);
}

ZygoteDistortProcessor::~ZygoteDistortProcessor()
{
    stopTimer();
    state.state.removeListener (this);
    assist.reset();   // stop the background threads before the processor goes away
    analyzer.reset();
}

bool ZygoteDistortProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    if (layouts.inputBuses.size() > 1)
    {
        // The side-chain is optional: disabled, mono or stereo.
        const auto& sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void ZygoteDistortProcessor::timerCallback()
{
    // The latency follows structural settings (modules, oversampling, routing); the audio thread
    // publishes the value the engine runs with and the host is told from the message thread.
    const int latency = meters.latency.load (std::memory_order_relaxed);
    if (latency != getLatencySamples())
        setLatencySamples (latency);
    auditioned.tidy();
    looped.tidy();
    // Clean Chords switched on while playing: its graph copies are allocated here.
    if (engine->chordGraphsMissing())
        engine->allocateChordGraphs();
    // ADAPT: measure once there is something to measure on, then set its two parameters.
    if (adaptState == AdaptState::Hearing && capture.seconds() >= 2.0)
        beginAdapt();
    if (adaptState == AdaptState::Measuring && assist != nullptr)
        if (const auto r = assist->takeAdapt())
        {
            setPlain ("adapt", r->ok ? (float) r->adaptDb : 0.0f);
            setPlain ("adaptTrim", r->ok ? (float) r->trimDb : 0.0f);
            adaptState = r->ok ? AdaptState::Done : AdaptState::NotPossible;
        }
}

void ZygoteDistortProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentRate.store (sampleRate, std::memory_order_relaxed);
    const int block = juce::jmax (32, maximumExpectedSamplesPerBlock);
    for (auto& t : tapBuf)
        t.assign ((std::size_t) block, 0.0f);
    capture.prepare (sampleRate);
    looped.set (nullptr); // an excerpt has the rate it was recorded at
    looped.tidyAll();
    auditioned.tidyAll();
    engineParams.order = decodeOrderCode (orderCode.load());
    engineParams.lane = decodeLaneCode (laneCode.load());
    reader.read (engineParams);
    engine->setParameters (engineParams);
    engine->setNonRealtime (isNonRealtime()); // Max Quality Offline applies from this prepare
    engine->prepare (sampleRate, block, juce::jmax (1, getMainBusNumInputChannels()));
    meters.latency.store (engine->getLatencySamples(), std::memory_order_relaxed);
    setLatencySamples (engine->getLatencySamples());
    submitCabinetIr(); // a loaded response, resampled to this rate
}

void ZygoteDistortProcessor::releaseResources() {}

void ZygoteDistortProcessor::setNonRealtime (bool isNonRealtime) noexcept
{
    AudioProcessor::setNonRealtime (isNonRealtime);
    engine->setNonRealtime (isNonRealtime); // takes effect at the next prepareToPlay()
}

void ZygoteDistortProcessor::runEngine (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, bool forceBypass) noexcept
{
    const int numIn = getMainBusNumInputChannels();
    const int numSamples = buffer.getNumSamples();
    for (int c = numIn; c < getMainBusNumOutputChannels(); ++c)
        buffer.clear (c, 0, numSamples);
    // Optional side-chain bus (its channels follow the main ones in the buffer).
    const float* scPtr[2] = { nullptr, nullptr };
    int scChannels = 0;
    if (getBusCount (true) > 1 && getBus (true, 1) != nullptr && getBus (true, 1)->isEnabled())
    {
        auto sc = getBusBuffer (buffer, true, 1);
        scChannels = juce::jmin (2, sc.getNumChannels());
        for (int c = 0; c < scChannels; ++c)
            scPtr[c] = sc.getReadPointer (c);
    }
    engineParams.order = decodeOrderCode (orderCode.load (std::memory_order_relaxed));
    engineParams.lane = decodeLaneCode (laneCode.load (std::memory_order_relaxed));
    reader.read (engineParams);
    const std::vector<float>* values = &reader.lastValues();
    if (const auto* o = auditioned.get()) // LISTEN plays a proposal
    {
        const bool bypassed = engineParams.bypass;
        engineParams = o->params;
        engineParams.bypass = bypassed;
        values = &o->values;
    }
    if (forceBypass)
        engineParams.bypass = true;
    // The values are the base of the modulation matrix and of the morph.
    engine->setParameterValues (values->data(), (int) values->size());
    engine->setParameters (engineParams);
    // Host transport (tempo-synchronised LFOs and sequencer).
    bool playing = false;
    double bpm = 120.0, ppq = 0.0;
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
        {
            playing = pos->getIsPlaying();
            if (const auto b = pos->getBpm())
                bpm = *b;
            if (const auto q = pos->getPpqPosition())
                ppq = *q;
        }
    const double rate = juce::jmax (1.0, currentRate.load (std::memory_order_relaxed));
    const int channels = juce::jlimit (1, 2, numIn);
    meters.numChannels.store (channels, std::memory_order_relaxed);
    float* const* io = buffer.getArrayOfWritePointers();
    if (const auto* loop = looped.get(); loop != nullptr && loop->size() > 0)
    {
        // The recorded take in place of the input.
        const auto size = (std::size_t) loop->size();
        for (int i = 0; i < numSamples; ++i)
        {
            loopPosition = loopPosition + 1 < size ? loopPosition + 1 : 0;
            for (int c = 0; c < channels; ++c)
                io[c][i] = loop->data[(std::size_t) juce::jmin (c, loop->channels - 1)][loopPosition];
        }
    }
    else
        capture.push (io, channels, numSamples);
    const int cap = (int) tapBuf[0].size();
    dsp::ZhiaEngine::Tap tap;
    tap.input = { tapBuf[0].data(), tapBuf[1].data() };
    tap.output = { tapBuf[2].data(), tapBuf[3].data() };
    tap.generated = { tapBuf[4].data(), tapBuf[5].data() };
    tap.analysis = { tapBuf[6].data(), tapBuf[7].data() };
    std::array<const float*, TapRing::kStreams> src {};
    for (int s = 0; s < TapRing::kStreams; ++s)
        src[(std::size_t) s] = tapBuf[(std::size_t) s].data();
    for (int off = 0; off < numSamples; off += cap)
    {
        const int n = juce::jmin (cap, numSamples - off);
        float* ptr[2] = { io[0] + off, channels > 1 ? io[1] + off : nullptr };
        const float* sc[2] = { scPtr[0] != nullptr ? scPtr[0] + off : nullptr, scPtr[1] != nullptr ? scPtr[1] + off : nullptr };
        engine->setTransport (playing, bpm, ppq + (double) off * bpm / 60.0 / rate);
        for (const auto meta : midi)
        {
            if (meta.samplePosition < off || meta.samplePosition >= off + n)
                continue;
            const auto m = meta.getMessage();
            if (m.isNoteOn())
                engine->addMidiNote (meta.samplePosition - off, true, m.getNoteNumber(), m.getVelocity());
            else if (m.isNoteOff())
                engine->addMidiNote (meta.samplePosition - off, false, m.getNoteNumber(), 0);
            else if (m.isAllNotesOff() || m.isAllSoundOff())
                for (int k = 0; k < 128; ++k)
                    engine->addMidiNote (meta.samplePosition - off, false, k, 0);
        }
        engine->process (ptr, channels, n, &tap, scChannels > 0 ? sc : nullptr, scChannels);
        taps.push (src, n);
        publishMeters (n);
    }
    auditioned.blockDone();
    looped.blockDone();
}

void ZygoteDistortProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    runEngine (buffer, midi, false);
    midi.clear(); // an effect: nothing goes out
}

void ZygoteDistortProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // Hosts use the bypass parameter; if one calls this anyway, the engine still runs in bypass so
    // that the reported latency stays valid (its bypass path is the input delayed by the latency).
    juce::ScopedNoDenormals noDenormals;
    runEngine (buffer, midi, true);
    midi.clear();
}

void ZygoteDistortProcessor::publishMeters (int numSamples) noexcept
{
    const auto& m = engine->getMeters();
    constexpr auto relaxed = std::memory_order_relaxed;
    for (int c = 0; c < 2; ++c)
    {
        MeterState::raise (meters.inputPeak[(std::size_t) c], m.inPeak[c]);
        MeterState::raise (meters.outputPeak[(std::size_t) c], m.outPeak[c]);
    }
    meters.inLufsS.store (m.inLufsS, relaxed);
    meters.outLufsS.store (m.outLufsS, relaxed);
    meters.inLufsM.store (m.inLufsM, relaxed);
    meters.outLufsM.store (m.outLufsM, relaxed);
    meters.crestIn.store (m.crestInDb, relaxed);
    meters.crestOut.store (m.crestOutDb, relaxed);
    meters.correlation.store (m.correlation, relaxed);
    meters.dcOut.store (m.dcOut, relaxed);
    meters.harmonicRatioDb.store (m.harmonicRatioDb, relaxed);
    meters.generatedDb.store (m.generatedDb, relaxed);
    meters.budgetReductionDb.store (m.budgetReductionDb, relaxed);
    meters.budgetTrimDb.store (m.budgetTrimDb, relaxed);
    meters.budgetRatioDb.store (m.budgetRatioDb, relaxed);
    for (int k = 0; k < 4; ++k)
    {
        meters.conflictGainDb[(std::size_t) k].store (m.conflictGainDb[k], relaxed);
        meters.conflictExcessDb[(std::size_t) k].store (m.conflictExcessDb[k], relaxed);
        meters.moduleActivityDb[(std::size_t) k].store (m.moduleActivityDb[k], relaxed);
    }
    MeterState::raise (meters.transient, m.transient);
    meters.autoGainDb.store (m.autoGainDb, relaxed);
    meters.exciterAdaptive.store (m.exciterAdaptive, relaxed);
    meters.centroidHz.store (m.centroidHz, relaxed);
    meters.flatness.store (m.flatness, relaxed);
    meters.flux.store (m.flux, relaxed);
    MeterState::raise (meters.outTruePeak, juce::Decibels::decibelsToGain (m.outTruePeakDb, -120.0f));
    meters.inLufsI.store (m.inLufsI, relaxed);
    meters.outLufsI.store (m.outLufsI, relaxed);
    meters.maskingOn.store (m.maskingOn, relaxed);
    meters.audibleDb.store (m.audibleDb, relaxed);
    meters.maskedShare.store (m.maskedShare, relaxed);
    for (int k = 0; k < dsp::BarkBands::kBands; ++k)
    {
        meters.maskThresholdDb[(std::size_t) k].store (m.maskThresholdDb[k], relaxed);
        meters.maskReferenceDb[(std::size_t) k].store (m.maskReferenceDb[k], relaxed);
        meters.maskGeneratedDb[(std::size_t) k].store (m.maskGeneratedDb[k], relaxed);
    }
    meters.source.store (m.source, relaxed);
    meters.sourceConfidence.store (m.sourceConfidence, relaxed);
    for (int k = 0; k < dsp::SourceClassifier::kClasses; ++k)
        meters.sourceProbability[(std::size_t) k].store (m.sourceProbability[k], relaxed);
    meters.modActive.store (m.modActive, relaxed);
    for (int k = 0; k < (int) dsp::ModSource::Count; ++k)
        meters.modValue[(std::size_t) k].store (m.modValue[k], relaxed);
    meters.morphPosition.store (m.morphPosition, relaxed);
    meters.seqStep.store (m.seqStep, relaxed);
    meters.latency.store (m.latency, relaxed);
    meters.fading.store (m.fading, relaxed);
    meters.chordsOn.store (m.chordsOn, relaxed);
    for (int k = 0; k < m.chordNotes; ++k)
    {
        meters.chordHz[(std::size_t) k].store (m.chordNote[k].hz, relaxed);
        meters.chordEnergy[(std::size_t) k].store (m.chordNote[k].energy, relaxed);
        meters.chordStream[(std::size_t) k].store (m.chordNote[k].stream, relaxed);
    }
    meters.chordNotes.store (m.chordNotes, relaxed);
    meters.chordTrust.store (m.chordTrust, relaxed);
    meters.adaptDb.store (m.adaptDb, relaxed);
    // Generated level over about six seconds of signal.
    if (restartLong.exchange (false, relaxed))
        longGenerated = longReference = 0.0;
    if (m.referenceEnergy > 1.0e-6 * numSamples)
    {
        const double keepShare = std::exp (-(double) numSamples / (6.0 * juce::jmax (1.0, currentRate.load (relaxed))));
        longGenerated = keepShare * longGenerated + m.generatedEnergy;
        longReference = keepShare * longReference + m.referenceEnergy;
        meters.generatedLongDb.store (10.0 * std::log10 (juce::jmax (longGenerated, 1.0e-12 * longReference) / longReference), relaxed);
    }
}

//==================================================================================================
void ZygoteDistortProcessor::setRouting (const std::array<dsp::ModuleId, dsp::kNumModules>& order,
                                         const std::array<int, dsp::kNumModules>& lanes, bool undoable)
{
    orderCode.store (encodeOrderCode (order), std::memory_order_relaxed);
    laneCode.store (encodeLaneCode (lanes), std::memory_order_relaxed);
    auto* um = undoable ? &undoManager : nullptr;
    state.state.setProperty ("order", juce::String (dsp::encodeOrder (order)), um);
    state.state.setProperty ("lanes", juce::String (dsp::encodeLanes (lanes)), um);
}

void ZygoteDistortProcessor::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    // Undo/redo of a routing change sets the properties directly: follow them.
    if (tree == state.state && (property == juce::Identifier ("order") || property == juce::Identifier ("lanes")))
        routingFromState();
}

void ZygoteDistortProcessor::valueTreeRedirected (juce::ValueTree&)
{
    routingFromState(); // replaceState() (session restore)
}

std::array<dsp::ModuleId, dsp::kNumModules> ZygoteDistortProcessor::getOrder() const noexcept
{
    return decodeOrderCode (orderCode.load (std::memory_order_relaxed));
}

std::array<int, dsp::kNumModules> ZygoteDistortProcessor::getLanes() const noexcept
{
    return decodeLaneCode (laneCode.load (std::memory_order_relaxed));
}

void ZygoteDistortProcessor::routingFromState()
{
    auto order = kDefaultOrder;
    auto lanes = kDefaultLanes;
    dsp::decodeOrder (state.state.getProperty ("order").toString().toStdString(), order);
    dsp::decodeLanes (state.state.getProperty ("lanes").toString().toStdString(), lanes);
    // Atomics only: the properties are already what the tree says.
    orderCode.store (encodeOrderCode (order), std::memory_order_relaxed);
    laneCode.store (encodeLaneCode (lanes), std::memory_order_relaxed);
}

dsp::EngineParams ZygoteDistortProcessor::snapshotParameters() const
{
    dsp::EngineParams p;
    p.order = getOrder();
    p.lane = getLanes();
    guiReader.read (p);
    return p;
}

//==================================================================================================
void ZygoteDistortProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto copy = state.copyState();
    copy.setProperty ("stateVersion", params::kStateVersion, nullptr);
    copy.setProperty ("order", juce::String (dsp::encodeOrder (getOrder())), nullptr);
    copy.setProperty ("lanes", juce::String (dsp::encodeLanes (getLanes())), nullptr);
    // The A/B/C slots (comparison and morph snapshots); the active one is the state itself.
    juce::ValueTree slots ("ABSLOTS");
    slots.setProperty ("active", abActive, nullptr);
    for (int k = 0; k < kNumSlots; ++k)
        if (k != abActive && abSlots[(std::size_t) k].isValid())
        {
            auto child = abSlots[(std::size_t) k].createCopy();
            child.setProperty ("slot", k, nullptr);
            slots.appendChild (child, nullptr);
        }
    copy.appendChild (slots, nullptr);
    if (auto xml = copy.createXml())
        copyXmlToBinary (*xml, destData);
}

namespace
{
    /** A session of an older version does not know the newer parameters: they are at their defaults,
        not at whatever this instance was set to before. */
    void addMissingParameters (juce::ValueTree& tree)
    {
        for (const auto& spec : dsp::paramTable())
            if (! tree.getChildWithProperty ("id", juce::String (spec.id)).isValid())
            {
                juce::ValueTree child ("PARAM");
                child.setProperty ("id", juce::String (spec.id), nullptr);
                child.setProperty ("value", spec.def, nullptr);
                tree.appendChild (child, nullptr);
            }
    }
}

void ZygoteDistortProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (state.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            const auto slots = tree.getChildWithName ("ABSLOTS");
            for (auto& s : abSlots)
                s = {};
            abActive = 0;
            if (slots.isValid())
            {
                abActive = juce::jlimit (0, kNumSlots - 1, (int) slots.getProperty ("active", 0));
                for (int c = 0; c < slots.getNumChildren(); ++c)
                {
                    auto child = slots.getChild (c).createCopy();
                    const int k = (int) child.getProperty ("slot", -1);
                    child.removeProperty ("slot", nullptr);
                    if (k >= 0 && k < kNumSlots && k != abActive)
                    {
                        addMissingParameters (child);
                        abSlots[(std::size_t) k] = child;
                    }
                }
                tree.removeChild (slots, nullptr);
            }
            addMissingParameters (tree);
            state.replaceState (tree);
            routingFromState();
            const auto path = state.state.getProperty ("cabIrPath").toString();
            if (path.isNotEmpty() && juce::File::isAbsolutePath (path))
                loadCabinetIr (juce::File (path));
            publishMorphSnapshots();
            adaptState = isAdaptEnabled() ? AdaptState::Done : AdaptState::Off; // its values came with the parameters
        }
}

bool ZygoteDistortProcessor::hasABSlot (int slot) const noexcept
{
    return slot >= 0 && slot < kNumSlots && (slot == abActive || abSlots[(std::size_t) slot].isValid());
}

void ZygoteDistortProcessor::publishMorphSnapshots()
{
    // Morph snapshots: the inactive slots' parameter values; the active slot follows the live
    // parameters (nullptr), as does an empty slot.
    const auto& table = dsp::paramTable();
    std::vector<float> values (table.size());
    for (int k = 0; k < kNumSlots; ++k)
    {
        const auto& tree = abSlots[(std::size_t) k];
        if (k == abActive || ! tree.isValid())
        {
            engine->setSnapshot (k, nullptr, 0);
            continue;
        }
        for (std::size_t p = 0; p < table.size(); ++p)
        {
            const auto child = tree.getChildWithProperty ("id", juce::String (table[p].id));
            values[p] = child.isValid() && child.hasProperty ("value") ? (float) child.getProperty ("value") : table[p].def;
        }
        engine->setSnapshot (k, values.data(), (int) values.size());
    }
}

//==================================================================================================
bool ZygoteDistortProcessor::loadCabinetIr (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (file));
    if (r == nullptr || r->lengthInSamples <= 0 || r->sampleRate <= 0.0)
        return false;
    // At most two seconds are read (cabinet responses are far shorter).
    const int len = (int) juce::jmin<juce::int64> (r->lengthInSamples, (juce::int64) (2.0 * r->sampleRate));
    juce::AudioBuffer<float> buf ((int) juce::jmax (1u, r->numChannels), len);
    r->read (&buf, 0, len, 0, true, true);
    irSource.assign ((std::size_t) len, 0.0f);
    for (int c = 0; c < buf.getNumChannels(); ++c)
        for (int i = 0; i < len; ++i)
            irSource[(std::size_t) i] += buf.getSample (c, i) / (float) buf.getNumChannels();
    irSourceRate = r->sampleRate;
    state.state.setProperty ("cabIrPath", file.getFullPathName(), nullptr);
    submitCabinetIr();
    return true;
}

juce::String ZygoteDistortProcessor::getCabinetIrName() const
{
    const auto path = state.state.getProperty ("cabIrPath").toString();
    return path.isEmpty() ? juce::String() : juce::File (path).getFileNameWithoutExtension();
}

void ZygoteDistortProcessor::submitCabinetIr()
{
    if (irSource.empty() || irSourceRate <= 0.0)
        return;
    const double rate = currentRate.load (std::memory_order_relaxed);
    const int maxTaps = dsp::Cabinet::maxTapsFor (rate);
    // Windowed-sinc resampling (Blackman, 32 zero crossings; the cut-off follows the lower rate).
    const double ratio = irSourceRate / rate;
    const int outLen = juce::jmin (maxTaps, (int) std::ceil ((double) irSource.size() / ratio));
    const double cutoff = juce::jmin (1.0, 1.0 / ratio);
    constexpr int kZeros = 32;
    std::vector<double> out ((std::size_t) outLen, 0.0);
    for (int n = 0; n < outLen; ++n)
    {
        const double t = (double) n * ratio;
        const int k0 = (int) std::floor (t) - (int) std::ceil (kZeros / cutoff);
        const int k1 = (int) std::floor (t) + (int) std::ceil (kZeros / cutoff);
        double acc = 0.0;
        for (int k = juce::jmax (0, k0); k <= juce::jmin ((int) irSource.size() - 1, k1); ++k)
        {
            const double d = (t - (double) k) * cutoff;
            const double w = std::abs (d) >= kZeros ? 0.0 : 0.42 + 0.5 * std::cos (juce::MathConstants<double>::pi * d / kZeros)
                                                               + 0.08 * std::cos (2.0 * juce::MathConstants<double>::pi * d / kZeros);
            const double sinc = d == 0.0 ? 1.0 : std::sin (juce::MathConstants<double>::pi * d) / (juce::MathConstants<double>::pi * d);
            acc += (double) irSource[(std::size_t) k] * sinc * w * cutoff;
        }
        out[(std::size_t) n] = acc;
    }
    // Normalised like the built-in responses: 0 dB at 800 Hz.
    double re = 0.0, im = 0.0;
    for (int n = 0; n < outLen; ++n)
    {
        re += out[(std::size_t) n] * std::cos (2.0 * juce::MathConstants<double>::pi * 800.0 * n / rate);
        im -= out[(std::size_t) n] * std::sin (2.0 * juce::MathConstants<double>::pi * 800.0 * n / rate);
    }
    const double g = std::sqrt (re * re + im * im);
    irAtRate.assign ((std::size_t) outLen, 0.0f);
    for (int n = 0; n < outLen; ++n)
        irAtRate[(std::size_t) n] = (float) (g > 1.0e-9 ? out[(std::size_t) n] / g : out[(std::size_t) n]);
    engine->submitUserCabinet (irAtRate.data(), outLen);
}

juce::AudioProcessorParameter* ZygoteDistortProcessor::getBypassParameter() const
{
    return bypassParameter;
}

//==================================================================================================
juce::ValueTree ZygoteDistortProcessor::captureSnapshot()
{
    auto copy = state.copyState();
    copy.setProperty ("order", juce::String (dsp::encodeOrder (getOrder())), nullptr);
    copy.setProperty ("lanes", juce::String (dsp::encodeLanes (getLanes())), nullptr);
    return copy;
}

void ZygoteDistortProcessor::applySnapshot (const juce::ValueTree& snapshot)
{
    // Parameter by parameter (not replaceState, which would clear the undo history): the switch
    // becomes one undo step. Bypass and monitor are part of the comparison too.
    for (auto* p : getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        if (ranged == nullptr)
            continue;
        // The morph spans the slots: its switch and position stay as they are.
        if (ranged->getParameterID() == "morphOn" || ranged->getParameterID() == "morph")
            continue;
        const auto child = snapshot.getChildWithProperty ("id", ranged->getParameterID());
        if (! child.isValid() || ! child.hasProperty ("value"))
            continue;
        const float normalised = ranged->convertTo0to1 ((float) child.getProperty ("value"));
        if (std::abs (normalised - ranged->getValue()) < 1.0e-7f)
            continue;
        ranged->beginChangeGesture();
        ranged->setValueNotifyingHost (normalised);
        ranged->endChangeGesture();
    }
    auto order = getOrder();
    auto lanes = getLanes();
    dsp::decodeOrder (snapshot.getProperty ("order").toString().toStdString(), order);
    dsp::decodeLanes (snapshot.getProperty ("lanes").toString().toStdString(), lanes);
    setRouting (order, lanes, true);
}

void ZygoteDistortProcessor::selectAB (int slot)
{
    slot = juce::jlimit (0, kNumSlots - 1, slot);
    if (slot == abActive)
        return;
    abSlots[(std::size_t) abActive] = captureSnapshot();
    abActive = slot;
    undoManager.beginNewTransaction ("Compare slot " + juce::String::charToString ((juce::juce_wchar) ('A' + slot)));
    if (abSlots[(std::size_t) slot].isValid())
        applySnapshot (abSlots[(std::size_t) slot]);
    else
        abSlots[(std::size_t) slot] = captureSnapshot(); // an empty slot starts from the current settings
    publishMorphSnapshots();
}

void ZygoteDistortProcessor::copyABTo (int slot)
{
    slot = juce::jlimit (0, kNumSlots - 1, slot);
    if (slot != abActive)
        abSlots[(std::size_t) slot] = captureSnapshot();
    publishMorphSnapshots();
}

presets::PresetManager& ZygoteDistortProcessor::getPresetManager()
{
    if (presetManager == nullptr)
        presetManager = std::make_unique<presets::PresetManager> (state, [this] (const juce::String& order, const juce::String& lanes) {
            auto o = kDefaultOrder;
            auto l = kDefaultLanes;
            dsp::decodeOrder (order.toStdString(), o);
            dsp::decodeLanes (lanes.toStdString(), l);
            setRouting (o, l);
        }, [this] { return std::make_pair (juce::String (dsp::encodeOrder (getOrder())), juce::String (dsp::encodeLanes (getLanes()))); });
    if (! presetManager->onApplied)
    {
        presetManager->onApplied = [this] (const presets::PresetInfo& info) { presetApplied (info); };
        presetManager->measuredGeneratedDb = [this] { return meters.generatedLongDb.load (std::memory_order_relaxed); };
    }
    return *presetManager;
}

//==================================================================================================
AssistService& ZygoteDistortProcessor::getAssist()
{
    if (assist == nullptr)
        assist = std::make_unique<AssistService>();
    return *assist;
}

void ZygoteDistortProcessor::setPlain (const char* id, float value)
{
    if (auto* p = state.getParameter (id); p != nullptr && std::abs (p->convertFrom0to1 (p->getValue()) - value) > 1.0e-4f)
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

void ZygoteDistortProcessor::presetApplied (const presets::PresetInfo& info)
{
    restartLong.store (true, std::memory_order_relaxed);
    state.state.setProperty ("adaptTarget", info.generatedDb, nullptr);
    if (isAdaptEnabled())
        readapt();
}

void ZygoteDistortProcessor::setAdaptEnabled (bool on)
{
    state.state.setProperty ("adaptOn", on, nullptr);
    if (on)
    {
        readapt();
        return;
    }
    if (assist != nullptr && adaptState == AdaptState::Measuring)
        assist->cancel();
    adaptState = AdaptState::Off;
    setPlain ("adapt", 0.0f);
    setPlain ("adaptTrim", 0.0f);
}

void ZygoteDistortProcessor::readapt()
{
    const double target = state.state.getProperty ("adaptTarget", std::numeric_limits<double>::quiet_NaN());
    if (! std::isfinite (target))
    {
        setPlain ("adapt", 0.0f);
        setPlain ("adaptTrim", 0.0f);
        adaptState = AdaptState::NoTarget;
        return;
    }
    adaptState = AdaptState::Hearing;
    if (capture.seconds() >= 2.0)
        beginAdapt();
}

void ZygoteDistortProcessor::beginAdapt()
{
    // At once: the loudness the presets are made at. A moment later: what the engine measures.
    auto excerpt = capture.copy (5.0);
    auto setting = currentSetting();
    const float* x[2] = { excerpt.data[0].data(), excerpt.channels > 1 ? excerpt.data[1].data() : nullptr };
    const double lufs = dsp::assist::integratedLufs (x, excerpt.channels, excerpt.size(), excerpt.sampleRate);
    setPlain ("adapt", (float) dsp::assist::guessAdaptDb (lufs + setting.get ("inputGain")));
    getAssist().adapt (std::move (setting), std::move (excerpt), state.state.getProperty ("adaptTarget"));
    adaptState = AdaptState::Measuring;
}

dsp::assist::Setting ZygoteDistortProcessor::currentSetting() const
{
    dsp::assist::Setting s;
    dsp::EngineParams unused;
    guiReader.read (unused);
    s.values = guiReader.lastValues();
    s.order = getOrder();
    s.lanes = getLanes();
    return s;
}

void ZygoteDistortProcessor::audition (const dsp::assist::Setting* setting)
{
    if (setting == nullptr)
    {
        auditioned.set (nullptr);
        return;
    }
    // The switches of the session (threads, Zero Latency, monitor ...) stay as they are.
    auto s = *setting;
    const auto now = currentSetting();
    const auto& table = dsp::paramTable();
    for (std::size_t k = 0; k < table.size(); ++k)
        if (params::isExcludedFromPresets (juce::String (table[k].id)) && table[k].id != "adapt" && table[k].id != "adaptTrim")
            s.values[k] = now.values[k];
    auto o = std::make_shared<Override>();
    o->params = dsp::paramsFromValues (s.values);
    o->params.order = s.order;
    o->params.lane = s.lanes;
    o->values = std::move (s.values);
    auditioned.set (std::move (o));
}

void ZygoteDistortProcessor::keep (const dsp::assist::Proposal& proposal)
{
    undoManager.beginNewTransaction ("LISTEN: " + juce::String (proposal.name));
    const auto& table = dsp::paramTable();
    for (std::size_t k = 0; k < table.size() && k < proposal.setting.values.size(); ++k)
        if (const juce::String id (table[k].id); ! params::isExcludedFromPresets (id) || id == "adapt" || id == "adaptTrim")
            setPlain (table[k].id.c_str(), proposal.setting.values[k]);
    setRouting (proposal.setting.order, proposal.setting.lanes);
    state.state.setProperty ("presetName", juce::String (proposal.name) + " (LISTEN)", nullptr);
    // Its amount is already right for this signal; ADAPT can bring it to another one.
    state.state.setProperty ("adaptTarget", proposal.measure.generatedDb, nullptr);
    if (isAdaptEnabled())
        adaptState = AdaptState::Done;
    undoManager.beginNewTransaction();
    audition (nullptr);
}

void ZygoteDistortProcessor::setLoop (std::shared_ptr<const dsp::assist::Excerpt> excerpt)
{
    if (excerpt == nullptr || excerpt->size() < 2048)
    {
        looped.set (nullptr);
        return;
    }
    // Seam: the end fades into the beginning.
    auto loop = std::make_shared<dsp::assist::Excerpt> (*excerpt);
    const int fade = juce::jmin (loop->size() / 4, (int) (0.03 * loop->sampleRate)), body = loop->size() - fade;
    for (int c = 0; c < loop->channels; ++c)
    {
        auto& d = loop->data[(std::size_t) c];
        for (int i = 0; i < fade; ++i)
        {
            const float t = (float) i / (float) fade;
            d[(std::size_t) i] = std::sqrt (t) * d[(std::size_t) i] + std::sqrt (1.0f - t) * d[(std::size_t) (body + i)];
        }
        d.resize ((std::size_t) body);
    }
    looped.set (std::move (loop));
}

namespace
{
    juce::File tasteFile() { return presets::PresetManager::getRootDirectory().getChildFile ("taste.json"); }
}

dsp::assist::TasteModel& ZygoteDistortProcessor::getTaste()
{
    if (! taste.has_value())
        taste.emplace();
    // Other instances write the file too: read it every time LISTEN needs it.
    std::vector<dsp::assist::TasteModel::Answer> answers;
    juce::var root;
    if (const auto f = tasteFile(); f.existsAsFile() && juce::JSON::parse (f.loadFileAsString(), root).wasOk())
        if (const auto* list = root["answers"].getArray())
            for (const auto& item : *list)
            {
                dsp::assist::TasteModel::Answer a;
                const auto *b = item["better"].getArray(), *w = item["worse"].getArray();
                if (b == nullptr || w == nullptr || b->size() != dsp::assist::TasteModel::kDims || w->size() != dsp::assist::TasteModel::kDims)
                    continue;
                bool finite = true;
                for (int k = 0; k < dsp::assist::TasteModel::kDims; ++k)
                {
                    a.better[(std::size_t) k] = (double) b->getReference (k);
                    a.worse[(std::size_t) k] = (double) w->getReference (k);
                    finite = finite && std::isfinite (a.better[(std::size_t) k]) && std::isfinite (a.worse[(std::size_t) k]);
                }
                a.strength = juce::jlimit (0.25, 4.0, (double) item.getProperty ("strength", 1.0));
                if (finite)
                    answers.push_back (a);
            }
    taste->setAnswers (std::move (answers));
    return *taste;
}

void ZygoteDistortProcessor::saveTaste()
{
    if (! taste.has_value())
        return;
    juce::Array<juce::var> list;
    for (const auto& a : taste->answers())
    {
        auto point = [] (const dsp::assist::TasteModel::Point& p) {
            juce::Array<juce::var> v;
            for (double x : p)
                v.add (std::round (x * 1000.0) / 1000.0);
            return juce::var (v);
        };
        auto* o = new juce::DynamicObject();
        o->setProperty ("better", point (a.better));
        o->setProperty ("worse", point (a.worse));
        o->setProperty ("strength", a.strength);
        list.add (juce::var (o));
    }
    auto* root = new juce::DynamicObject();
    root->setProperty ("schema", "zygote-distort-taste");
    root->setProperty ("version", 1);
    root->setProperty ("coordinates", "amount, top, bottom, roughness, density (relative to the goal)");
    root->setProperty ("answers", list);
    const auto f = tasteFile();
    if (f.getParentDirectory().createDirectory().wasOk())
        f.replaceWithText (juce::JSON::toString (juce::var (root), false));
}

HarmonicAnalyzer& ZygoteDistortProcessor::getAnalyzer()
{
    if (analyzer == nullptr)
        analyzer = std::make_unique<HarmonicAnalyzer>();
    return *analyzer;
}

juce::AudioProcessorEditor* ZygoteDistortProcessor::createEditor()
{
    return new ZygoteDistortEditor (*this);
}

} // namespace zygote::distort

// Plugin entry point.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new zygote::distort::ZygoteDistortProcessor();
}

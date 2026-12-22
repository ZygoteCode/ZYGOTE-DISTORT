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
    analyzer.reset(); // stops its thread before the processor goes away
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
}

void ZygoteDistortProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentRate.store (sampleRate, std::memory_order_relaxed);
    const int block = juce::jmax (32, maximumExpectedSamplesPerBlock);
    for (auto& t : tapBuf)
        t.assign ((std::size_t) block, 0.0f);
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
    if (forceBypass)
        engineParams.bypass = true;
    // The values are the base of the modulation matrix and of the morph.
    engine->setParameterValues (reader.lastValues().data(), (int) reader.lastValues().size());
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
        publishMeters();
    }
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

void ZygoteDistortProcessor::publishMeters() noexcept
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
                        abSlots[(std::size_t) k] = child;
                }
                tree.removeChild (slots, nullptr);
            }
            state.replaceState (tree);
            routingFromState();
            const auto path = state.state.getProperty ("cabIrPath").toString();
            if (path.isNotEmpty() && juce::File::isAbsolutePath (path))
                loadCabinetIr (juce::File (path));
            publishMorphSnapshots();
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
    return *presetManager;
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

#include "PluginProcessor.h"
#include "PluginEditor.h"

static const char* kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

juce::AudioProcessorValueTreeState::ParameterLayout RoboProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    for (int i = 0; i < 12; ++i)
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { "note" + String (i), 1 },
                                                          String ("Note ") + kNoteNames[i], true));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "speed", 1 }, "Speed",
        NormalisableRange<float> (0.0f, 400.0f, 0.1f, 0.4f), 40.0f,
        AudioParameterFloatAttributes().withLabel ("ms")));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "tolerance", 1 }, "Tolerance",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("cents")));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "amount", 1 }, "Amount",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
        AudioParameterFloatAttributes().withLabel ("%")));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "mix", 1 }, "Mix",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
        AudioParameterFloatAttributes().withLabel ("%")));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "ref", 1 }, "Reference A4",
        NormalisableRange<float> (430.0f, 450.0f, 0.1f), 440.0f,
        AudioParameterFloatAttributes().withLabel ("Hz")));

    return layout;
}

RoboProcessor::RoboProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "ROBO", createLayout())
{
    for (int i = 0; i < 12; ++i) noteParams[(size_t) i] = apvts.getRawParameterValue ("note" + juce::String (i));
    speedParam     = apvts.getRawParameterValue ("speed");
    toleranceParam = apvts.getRawParameterValue ("tolerance");
    amountParam    = apvts.getRawParameterValue ("amount");
    mixParam       = apvts.getRawParameterValue ("mix");
    refParam       = apvts.getRawParameterValue ("ref");
}

unsigned RoboProcessor::getMask() const
{
    unsigned m = 0;
    for (int i = 0; i < 12; ++i)
        if (noteParams[(size_t) i]->load() > 0.5f) m |= 1u << i;
    return m;
}

void RoboProcessor::setMask (unsigned mask)
{
    for (int i = 0; i < 12; ++i)
        if (auto* p = apvts.getParameter ("note" + juce::String (i)))
        {
            const float v = ((mask >> i) & 1u) ? 1.0f : 0.0f;
            if (p->getValue() != v)
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (v);
                p->endChangeGesture();
            }
        }
}

void RoboProcessor::prepareToPlay (double sampleRate, int)
{
    engineChannels = juce::jlimit (1, 2, getTotalNumInputChannels());
    engine.prepare (sampleRate, engineChannels);
    setLatencySamples (engine.latencySamples());
}

bool RoboProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

void RoboProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    robo::Engine::Params p;
    p.mask           = getMask();
    p.speedMs        = speedParam->load();
    p.toleranceCents = toleranceParam->load();
    p.amount         = amountParam->load() * 0.01f;
    p.mix            = mixParam->load() * 0.01f;
    p.refHz          = refParam->load();
    engine.setParams (p);

    const int numCh = juce::jmin (buffer.getNumChannels(), engineChannels);
    if (numCh < 1) return;

    float* ptr[2] = { buffer.getWritePointer (0), numCh > 1 ? buffer.getWritePointer (1) : nullptr };
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        float in[2] = { ptr[0][i], numCh > 1 ? ptr[1][i] : 0.0f };
        float out[2] = { 0.0f, 0.0f };
        engine.process (in, out);
        ptr[0][i] = out[0];
        if (numCh > 1) ptr[1][i] = out[1];
    }
}

juce::AudioProcessorEditor* RoboProcessor::createEditor() { return new RoboEditor (*this); }

void RoboProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void RoboProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new RoboProcessor(); }

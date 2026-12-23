#pragma once
#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "RoboDSP.h"

class RoboProcessor : public juce::AudioProcessor
{
public:
    RoboProcessor();
    ~RoboProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "ROBO"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // allowed notes (bit 0 = C ... bit 11 = B)
    unsigned getMask() const;
    void setMask (unsigned mask);

    // for the UI
    bool isVoiced() const { return engine.isVoiced(); }
    float getDetectedMidi() const { return engine.getDetectedMidi(); }
    float getTargetMidi() const { return engine.getTargetMidi(); }
    float getRefHz() const { return refParam->load(); }

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    robo::Engine engine;
    int engineChannels = 2;
    std::array<std::atomic<float>*, 12> noteParams {};
    std::atomic<float>* speedParam = nullptr;
    std::atomic<float>* toleranceParam = nullptr;
    std::atomic<float>* amountParam = nullptr;
    std::atomic<float>* mixParam = nullptr;
    std::atomic<float>* refParam = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoboProcessor)
};

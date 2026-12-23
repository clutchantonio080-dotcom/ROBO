// Renders the plugin editor to a PNG (needs a virtual display, e.g. xvfb-run).
#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;

    RoboProcessor proc;
    proc.prepareToPlay (48000.0, 512);

    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    double phase = 0.0;
    auto feed = [&]
    {
        for (int i = 0; i < 512; ++i)
        {
            phase += 233.0 / 48000.0; phase -= std::floor (phase);
            float s = 0.0f;
            for (int h = 1; h <= 6; ++h) s += std::sin (2.0 * juce::MathConstants<double>::pi * phase * h) / (float) h;
            buf.setSample (0, i, 0.3f * s); buf.setSample (1, i, 0.3f * s);
        }
        proc.processBlock (buf, midi);
    };

    proc.setMask (robo::Scales::absoluteMask (9, 2)); // A minor

    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    for (int i = 0; i < 90; ++i)
    {
        feed();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (15);
    }

    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.5f);
    juce::File out (argc > 1 ? argv[1] : "robo_ui.png");
    out.deleteFile();
    juce::FileOutputStream fos (out);
    juce::PNGImageFormat png;
    png.writeImageToStream (img, fos);
    return 0;
}

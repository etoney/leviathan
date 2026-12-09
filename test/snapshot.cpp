// Headless checks run in CI:
//  1) feeds a simulated boomy, squeaky bass through the real plugin and renders the editor to gui.png
//     (THE DEPTHS and THE ORACLE showing what they found)
//  2) AUTO-SET sets the chain from the playing
//  3) KICK SPACE with a kick on the sidechain bus, and HEAR REMOVED on screen
//  4) user-preset round trip: save -> list -> change -> reload -> delete
//  5) state save / restore
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "bass_sim.h"

static bool writePng (const juce::Image& img, const juce::File& f)
{
    f.deleteFile();
    if (auto os = f.createOutputStream()) return juce::PNGImageFormat().writeImageToStream (img, *os);
    return false;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File dir (argc > 1 ? juce::File (juce::String (argv[1])).getParentDirectory() : juce::File::getCurrentWorkingDirectory());
    int failures = 0;
    auto check = [&] (bool ok, const char* what) { std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what); if (! ok) ++failures; };
    {
        LeviathanProcessor proc;
        const double sr = 48000;
        proc.setPlayConfigDetails (2, 2, sr, 512);
        proc.prepareToPlay (sr, 512);
        check (proc.getLatencySamples() == 2048, "reports 2048 samples of latency at 48 kHz");
        check (proc.getProgramName (proc.getCurrentProgram()) == "Default", "opens on Default");
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        auto* ke = dynamic_cast<LeviathanEditor*> (ed.get());

        auto feed = [&] (const sim::Bass& a, float seconds, const std::vector<float>* kick = nullptr)
        {
            std::vector<float> R; auto L = sim::render (a, (float) sr, seconds, &R);
            const int chans = kick != nullptr ? 4 : 2;
            juce::AudioBuffer<float> buf (chans, 512); juce::MidiBuffer midi;
            for (size_t i = 0; i + 512 <= L.size(); i += 512)
            {
                buf.copyFrom (0, 0, L.data() + i, 512); buf.copyFrom (1, 0, R.data() + i, 512);
                if (kick != nullptr && i + 512 <= kick->size()) { buf.copyFrom (2, 0, kick->data() + i, 512); buf.copyFrom (3, 0, kick->data() + i, 512); }
                proc.processBlock (buf, midi);
            }
        };
        // 1) a boomy bass with string squeaks
        sim::Bass a; a.boomDb = 12; a.squeakDb = -14;
        feed (a, 10.0f);
        ke->refreshForSnapshot();
        check (writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), dir.getChildFile ("gui.png")), "main snapshot");
        {
            const auto r = leviathan::readOracle (proc.engine.oracle);
            bool even = false, strings = false;
            for (auto& c : r.checks)
            {
                if (juce::String (c.name) == "EVEN") even = c.lamp != leviathan::Lamp::Ok;
                if (juce::String (c.name) == "STRINGS") strings = c.lamp != leviathan::Lamp::Ok;
            }
            check (even, "the Oracle hears the booming notes");
            check (strings, "the Oracle hears the string squeaks");
        }
        // 2) AUTO-SET on a bass with too much sub
        {
            const float sc0 = proc.apvts.getRawParameterValue ("subCut")->load();
            proc.startLearn();
            sim::Bass b; b.subDb = 12; b.rumble = 0.5f;
            feed (b, 0.1f);                       // the reset happens on the audio thread
            check (proc.isLearning(), "AUTO-SET is listening");
            feed (b, 12.0f);
            check (proc.pollLearn(), "AUTO-SET finishes after a few seconds of playing");
            check (proc.apvts.getRawParameterValue ("subCut")->load() > sc0 + 4, "AUTO-SET raised SUB CUT for a bass with too much sub");
            check (proc.getCurrentPresetName() == "Auto-set", "preset name shows Auto-set");
            ke->refreshForSnapshot();
            check (writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), dir.getChildFile ("gui_learned.png")), "auto-set snapshot");
        }
        // 3) the Fuzz preset, a kick on the sidechain, and HEAR REMOVED on screen
        {
            proc.setCurrentProgram (4);
            check (proc.apvts.getRawParameterValue ("grit")->load() > 0.3f, "the Fuzz preset turns GRIT up");
            check (proc.apvts.getRawParameterValue ("monoLows")->load() > 0.5f, "the Fuzz preset folds the lows to mono");
            auto layout = proc.getBusesLayout();
            layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
            check (proc.setBusesLayout (layout), "the Kick sidechain input can be switched on");
            check (proc.getTotalNumInputChannels() == 4, "four inputs with the kick bus on");
            proc.prepareToPlay (sr, 512);
            sim::Bass f; f.fuzz = 0.6f;
            const auto kick = sim::kick ((float) sr, 6.0f);
            feed (f, 6.0f, &kick);
            check (proc.engine.kickHeard.load(), "KICK SPACE hears the kick on the sidechain");
            ke->refreshForSnapshot();
            check (writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), dir.getChildFile ("gui_kick.png")), "kick snapshot");
            proc.apvts.getParameter ("delta")->setValueNotifyingHost (1.0f);
            feed (f, 2.0f, &kick);
            ke->refreshForSnapshot();
            check (writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), dir.getChildFile ("gui_delta.png")), "delta snapshot");
            proc.apvts.getParameter ("delta")->setValueNotifyingHost (0.0f);
        }
        // 3) user presets
        {
            const juce::String name = "Leviathan CI Test Preset";
            proc.apvts.getParameter ("squeeze")->setValueNotifyingHost (0.9f);
            check (proc.saveUserPreset (name), "save user preset");
            check (LeviathanProcessor::fileForPresetName (name).existsAsFile(), "preset file exists");
            proc.setCurrentProgram (0);
            check (proc.apvts.getRawParameterValue ("squeeze")->load() < 0.5f, "factory preset resets squeeze");
            check (proc.loadUserPreset (LeviathanProcessor::fileForPresetName (name)), "load user preset");
            check (proc.apvts.getRawParameterValue ("squeeze")->load() > 0.85f, "user preset restored squeeze");
            LeviathanProcessor::fileForPresetName (name).deleteFile();
        }
        // 4) every factory preset loads; state round trip
        for (int i = 0; i < proc.getNumPrograms(); ++i) proc.setCurrentProgram (i);
        proc.setCurrentProgram (1);
        juce::MemoryBlock mb; proc.getStateInformation (mb);
        LeviathanProcessor other; other.setStateInformation (mb.getData(), (int) mb.getSize());
        check (other.apvts.getRawParameterValue ("clank")->load() == proc.apvts.getRawParameterValue ("clank")->load()
               && other.getCurrentPresetName() == "Pick", "state round trip");
        ed.reset();
    }
    std::printf ("%s\n", failures == 0 ? "ALL PASSED" : "FAILED");
    return failures == 0 ? 0 : 1;
}

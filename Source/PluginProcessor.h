#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "LeviathanEngine.h"
#include "Oracle.h"
#include "Presets.h"
#include <map>

class LeviathanProcessor : public juce::AudioProcessor
                         , private juce::AsyncUpdater   // tells the host the current preset (see setCurrentProgram)
{
public:
    LeviathanProcessor();
    ~LeviathanProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Leviathan"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.2; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int index) override;   // the HOST's program change (guarded, see .cpp)
    void loadProgram (int index);                   // our own preset menu: always loads the preset
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;
    leviathan::Engine engine;

    // ---- THE ORACLE + LEARN (message thread)
    void resetOracle() { oracleResetRequest = true; }
    void startLearn();                 // listens for kLearnSeconds of playing, then sets the chain
    void cancelLearn() { learning = false; }
    bool isLearning() const { return learning; }
    float learnProgress() const;       // 0..1
    bool pollLearn();                  // call from the UI timer: applies the settings when done; true when it just did
    static constexpr float kLearnSeconds = 8.0f;

    // ---- user presets (files shared by every project and DAW)
    static juce::File getUserPresetFolder();
    static juce::Array<juce::File> getUserPresets();
    static juce::File fileForPresetName (const juce::String& name);
    bool saveUserPreset (const juce::String& name);
    bool loadUserPreset (const juce::File& file);
    juce::String getCurrentPresetName() const { return currentPresetName; }
    std::atomic<int> presetVersion { 0 };

private:
    void applyPresetValues (const std::map<juce::String, float>& values);
    static void setParamFromPreset (juce::RangedAudioParameter&, float plainValue);
    void setParam (const char* id, float plainValue);
    leviathan::Params readParams() const;

    std::vector<std::pair<juce::String, std::atomic<float>*>> ptrs;
    std::atomic<float>* p (const char* id) const { return apvts.getRawParameterValue (id); }
    std::atomic<bool> oracleResetRequest { false };
    bool learning = false;
    int learnGeneration = -1;
    int currentProgram = 0;
    juce::uint32 stateRestoredAtMs = 0;         // when the host last restored a saved session (0 = never)
    void handleAsyncUpdate() override;          // tells the host which preset is current
    juce::String currentPresetName { "Default" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LeviathanProcessor)
};

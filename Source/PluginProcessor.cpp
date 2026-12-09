#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

APVTS::ParameterLayout LeviathanProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> ps;
    auto add = [&] (const char* id, const char* name, float lo, float hi, float def, float skewCentre, const char* suffix)
    {
        NormalisableRange<float> r (lo, hi);
        if (skewCentre > 0) r.setSkewForCentre (skewCentre);
        const String sfx (suffix);
        auto toText = [sfx] (float v, int)
        {
            if (sfx == "Hz") return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : String (roundToInt (v)) + " Hz";
            if (sfx == "dB") return (v > 0.04f ? "+" : "") + String (v, 1) + " dB";
            if (sfx == "ms") return String (roundToInt (v)) + " ms";
            return String (roundToInt (v * 100.0f)) + "%";
        };
        auto fromText = [sfx] (const String& t)
        {
            auto s = t.trim().toLowerCase();
            float v = s.retainCharacters ("0123456789.-").getFloatValue();
            if (sfx == "Hz") return s.contains ("k") ? v * 1000.0f : v;
            if (sfx == "%") return v / 100.0f;
            return v;
        };
        ps.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
                        AudioParameterFloatAttributes().withStringFromValueFunction (toText).withValueFromStringFunction (fromText)));
    };
    auto sw = [&] (const char* id, const char* name, bool def) { ps.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };

    add ("inputDb", "Input", -24, 24, 0, 0, "dB");
    sw ("subOn", "Sub Cut On", true);      add ("subCut", "Sub Cut", 20, 80, 32, 35, "Hz");
    sw ("noiseOn", "Noise On", true);      add ("noise", "String Noise", 0, 1, 0.35f, 0, "%");
    sw ("splitOn", "Split On", true);      add ("splitHz", "Split Freq", 60, 400, 140, 140, "Hz");
    add ("grit", "Grit", 0, 1, 0, 0, "%");
    add ("squash", "Squash", 0, 1, 0.25f, 0, "%");
    sw ("monoLows", "Mono Lows", false);
    sw ("resOn", "Resonance On", true);    add ("depth", "Resonance Depth", 0, 1, 0.35f, 0, "%");
    add ("boom", "Boom", 0, 1, 0.4f, 0, "%");
    add ("sharp", "Resonance Sharpness", 0, 1, 0.5f, 0, "%");
    sw ("levelOn", "Leveler On", true);    add ("squeeze", "Squeeze", 0, 1, 0.4f, 0, "%");
    add ("punch", "Punch", 0, 1, 0.4f, 0, "%");
    sw ("sculptOn", "Sculpt On", true);
    add ("sub", "Sub", -6, 6, 0, 0, "dB");
    add ("thump", "Thump", -6, 6, 0, 0, "dB");
    add ("growl", "Growl", -6, 6, 0, 0, "dB");
    add ("clank", "Clank", -6, 6, 0, 0, "dB");
    sw ("kickOn", "Kick Space On", true);  add ("duck", "Duck", 0, 1, 0.5f, 0, "%");
    add ("duckLen", "Duck Length", 30, 400, 120, 120, "ms");
    sw ("polishOn", "Polish On", true);    add ("harmonics", "Harmonics", 0, 1, 0.2f, 0, "%");
    add ("heat", "Heat", 0, 1, 0.15f, 0, "%");
    add ("mix", "Mix", 0, 1, 1, 0, "%");
    add ("outputDb", "Output", -24, 24, 0, 0, "dB");
    sw ("delta", "Hear Removed", false);
    return { ps.begin(), ps.end() };
}

LeviathanProcessor::LeviathanProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                       .withInput ("Kick", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "LEVIATHAN", createLayout())
{
}

bool LeviathanProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (in != out) return false;
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    if (l.inputBuses.size() > 1)
    {
        const auto sc = l.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false;
    }
    return true;
}

void LeviathanProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    engine.setParams (readParams());
    setLatencySamples (engine.latency());
}

leviathan::Params LeviathanProcessor::readParams() const
{
    leviathan::Params k;
    auto f = [this] (const char* id) { return p (id)->load(); };
    auto b = [this] (const char* id) { return p (id)->load() > 0.5f; };
    k.inputDb = f ("inputDb");
    k.subOn = b ("subOn"); k.subCut = f ("subCut");
    k.noiseOn = b ("noiseOn"); k.noise = f ("noise");
    k.splitOn = b ("splitOn"); k.splitHz = f ("splitHz"); k.grit = f ("grit"); k.squash = f ("squash"); k.monoLows = b ("monoLows");
    k.resOn = b ("resOn"); k.depth = f ("depth"); k.boom = f ("boom"); k.sharp = f ("sharp");
    k.levelOn = b ("levelOn"); k.squeeze = f ("squeeze"); k.punch = f ("punch");
    k.sculptOn = b ("sculptOn"); k.sub = f ("sub"); k.thump = f ("thump"); k.growl = f ("growl"); k.clank = f ("clank");
    k.kickOn = b ("kickOn"); k.duck = f ("duck"); k.duckLen = f ("duckLen");
    k.polishOn = b ("polishOn"); k.harmonics = f ("harmonics"); k.heat = f ("heat");
    k.mix = f ("mix"); k.outputDb = f ("outputDb"); k.delta = b ("delta");
    return k;
}

void LeviathanProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    auto main = getBusBuffer (buffer, true, 0);
    const int numCh = juce::jmin (2, main.getNumChannels());
    if (numCh == 0 || n == 0) return;
    if (oracleResetRequest.exchange (false)) engine.resetOracle();
    engine.setParams (readParams());
    float* chans[2] = { main.getWritePointer (0), main.getWritePointer (numCh > 1 ? 1 : 0) };

    // the kick on the sidechain (KICK SPACE), when the host routes one in
    const float* sc[2] = { nullptr, nullptr };
    int scCh = 0;
    if (getBusCount (true) > 1 && getBus (true, 1) != nullptr && getBus (true, 1)->isEnabled())
    {
        auto side = getBusBuffer (buffer, true, 1);
        scCh = juce::jmin (2, side.getNumChannels());
        if (scCh > 0) { sc[0] = side.getReadPointer (0); sc[1] = side.getReadPointer (scCh > 1 ? 1 : 0); }
    }
    engine.process (chans, numCh, n, scCh > 0 ? sc : nullptr, scCh);
}

//==============================================================================
void LeviathanProcessor::startLearn()
{
    learnGeneration = engine.oracle.generation.load();
    learning = true;
    resetOracle();
}

float LeviathanProcessor::learnProgress() const
{
    if (! learning || engine.oracle.generation.load() == learnGeneration) return 0.0f;
    return juce::jlimit (0.0f, 1.0f, engine.oracle.activeSeconds.load() / kLearnSeconds);
}

bool LeviathanProcessor::pollLearn()
{
    if (! learning || engine.oracle.generation.load() == learnGeneration) return false;
    if (engine.oracle.activeSeconds.load() < kLearnSeconds) return false;
    learning = false;
    const auto k = leviathan::learnSettings (engine.oracle, readParams());
    setParam ("subCut", k.subCut);       setParam ("noise", k.noise);
    setParam ("depth", k.depth);         setParam ("boom", k.boom);
    setParam ("squeeze", k.squeeze);     setParam ("monoLows", k.monoLows ? 1.0f : 0.0f);
    setParam ("sub", k.sub); setParam ("thump", k.thump); setParam ("growl", k.growl); setParam ("clank", k.clank);
    for (auto id : { "subOn", "noiseOn", "resOn", "levelOn", "sculptOn" }) setParam (id, 1.0f);
    setParam ("delta", 0.0f);
    currentPresetName = "Auto-set";
    ++presetVersion;
    return true;
}

void LeviathanProcessor::setParam (const char* id, float plainValue)
{
    if (auto* rp = apvts.getParameter (id)) setParamFromPreset (*rp, plainValue);
}

//==============================================================================
int LeviathanProcessor::getNumPrograms() { return (int) leviathan::factoryPresets().size(); }

const juce::String LeviathanProcessor::getProgramName (int index)
{
    return juce::isPositiveAndBelow (index, getNumPrograms()) ? leviathan::factoryPresets()[(size_t) index].name : "";
}

// The HOST's program change. Some hosts (seen in Fender Studio Pro, also reported for Cubase, Live and Bitwig) send a
// program change right after they restore a saved session, with whatever "Program" value they remembered, which
// wiped the restored settings and put the plugin back on an old preset. So a host program change that comes within a
// few seconds of a session restore, or that asks for the preset that's already current, is ignored: the saved session
// always wins. The host is told the real current preset instead. (Same fix as Torment 1.15.1.)
void LeviathanProcessor::setCurrentProgram (int index)
{
    if (index == currentProgram) return;
    if (stateRestoredAtMs != 0 && juce::Time::getMillisecondCounter() - stateRestoredAtMs < 3000)
    {
        triggerAsyncUpdate();
        return;
    }
    loadProgram (index);
}

void LeviathanProcessor::handleAsyncUpdate()
{
    updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true));
}

void LeviathanProcessor::loadProgram (int index)
{
    triggerAsyncUpdate();   // keep the host's "Program" in step, so it never remembers a stale one
    if (! juce::isPositiveAndBelow (index, getNumPrograms())) return;
    currentProgram = index;
    currentPresetName = leviathan::factoryPresets()[(size_t) index].name;
    std::map<juce::String, float> values;
    for (auto& [id, v] : leviathan::factoryPresets()[(size_t) index].values) values[id] = v;
    applyPresetValues (values);
    ++presetVersion;
}

void LeviathanProcessor::setParamFromPreset (juce::RangedAudioParameter& rp, float plainValue)
{
    const auto& range = rp.getNormalisableRange();
    const float norm = rp.convertTo0to1 (juce::jlimit (range.start, range.end, plainValue));
    if (std::abs (rp.getValue() - norm) < 1.0e-7f) return;
    rp.beginChangeGesture();
    rp.setValueNotifyingHost (norm);
    rp.endChangeGesture();
}

void LeviathanProcessor::applyPresetValues (const std::map<juce::String, float>& values)
{
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            const auto id = rp->getParameterID();
            if (id == "inputDb" || id == "outputDb") continue;   // keep the user's gain staging
            const auto it = values.find (id);
            setParamFromPreset (*rp, it != values.end() ? it->second : rp->convertFrom0to1 (rp->getDefaultValue()));
        }
}

juce::File LeviathanProcessor::getUserPresetFolder()
{
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);   // ~/Library on macOS, %APPDATA% on Windows
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile ("Castle Danger").getChildFile ("Leviathan").getChildFile ("Presets");
}

juce::Array<juce::File> LeviathanProcessor::getUserPresets()
{
    auto files = getUserPresetFolder().findChildFiles (juce::File::findFiles, false, "*.leviathan");
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0; });
    return files;
}

juce::File LeviathanProcessor::fileForPresetName (const juce::String& name)
{
    return getUserPresetFolder().getChildFile (juce::File::createLegalFileName (name.trim()) + ".leviathan");
}

bool LeviathanProcessor::saveUserPreset (const juce::String& rawName)
{
    const auto name = rawName.trim();
    if (name.isEmpty()) return false;
    const auto file = fileForPresetName (name);
    if (! file.getParentDirectory().createDirectory()) return false;
    juce::XmlElement xml ("LeviathanPreset");
    xml.setAttribute ("name", name);
    xml.setAttribute ("pluginVersion", JucePlugin_VersionString);
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            auto* e = xml.createNewChildElement ("PARAM");
            e->setAttribute ("id", rp->getParameterID());
            e->setAttribute ("value", (double) rp->convertFrom0to1 (rp->getValue()));
        }
    if (! xml.writeTo (file)) return false;
    currentPresetName = name;
    ++presetVersion;
    return true;
}

bool LeviathanProcessor::loadUserPreset (const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! (xml->hasTagName ("LeviathanPreset") || xml->hasTagName (apvts.state.getType()))) return false;
    std::map<juce::String, float> values;
    for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
    {
        const auto id = e->getStringAttribute ("id").trim();
        const auto valueText = e->getStringAttribute ("value").trim();
        if (apvts.getParameter (id) == nullptr || valueText.isEmpty()) continue;
        if (valueText.equalsIgnoreCase ("true") || valueText.equalsIgnoreCase ("false")) values[id] = valueText.equalsIgnoreCase ("true") ? 1.0f : 0.0f;
        else if (valueText.containsAnyOf ("0123456789")) values[id] = (float) valueText.getDoubleValue();
    }
    applyPresetValues (values);
    currentPresetName = xml->getStringAttribute ("name", file.getFileNameWithoutExtension());
    if (currentPresetName.isEmpty()) currentPresetName = file.getFileNameWithoutExtension();
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
    ++presetVersion;
    return true;
}

void LeviathanProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("program", currentProgram, nullptr);
    state.setProperty ("presetName", currentPresetName, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}

void LeviathanProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    stateRestoredAtMs = juce::jmax ((juce::uint32) 1, juce::Time::getMillisecondCounter());   // see setCurrentProgram
    triggerAsyncUpdate();
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto vt = juce::ValueTree::fromXml (*xml);
            currentProgram = vt.getProperty ("program", 0);
            currentPresetName = vt.getProperty ("presetName", getProgramName (currentProgram)).toString();
            apvts.replaceState (vt);
            ++presetVersion;
        }
}

juce::AudioProcessorEditor* LeviathanProcessor::createEditor() { return new LeviathanEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LeviathanProcessor(); }

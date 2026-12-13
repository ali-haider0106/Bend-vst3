#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

struct BendNote
{
    static constexpr int kBendSamples = 49;

    int id = 0;
    float start = 0.0f;
    float len = 1.0f;
    float pitch = 60.0f;
    std::array<float, kBendSamples> off{};
};

struct SampleData
{
    juce::AudioBuffer<float> buffer;
    double sampleRate = 44100.0;
    juce::String name = "Built-in tone";
};

class BendPianoRollAudioProcessor final : public juce::AudioProcessor
{
public:
    static constexpr int kSteps = 64;
    static constexpr int kLowNote = 48;
    static constexpr int kHighNote = 83;
    static constexpr int kBendSamples = BendNote::kBendSamples;
    static constexpr float kSigma = 0.07f;
    static constexpr float kMaxOff = 24.0f;

    BendPianoRollAudioProcessor();
    ~BendPianoRollAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.2; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // --- Thread-safe Note & Settings API for Editor ---
    std::vector<BendNote> getNotesCopy() const;
    void setNotes (const std::vector<BendNote>& newNotes);
    void clearNotes();
    int allocateNoteId();

    void rebuildMidiEvents();
    bool exportMidiFile (const juce::File& destination) const;
    bool loadSampleFromFile (const juce::File& file, juce::String& errorOut);
    void clearSample();
    juce::String getLoadedSampleName() const;

    // Transport / Settings
    void startManualPlay();
    void stopManualPlay();

    std::atomic<float> bpm { 120.0f };
    std::atomic<int> rootNote { 60 };
    std::atomic<int> midiChannel { 1 };   // 1..16
    std::atomic<int> bendRange { 12 };    // 1..96 semitones
    std::atomic<bool> gridSnap { true };
    std::atomic<bool> polyBend { false };
    std::atomic<bool> internalSound { true };
    std::atomic<bool> syncToHost { true };
    std::atomic<bool> manualPlaying { false };
    std::atomic<bool> isCurrentlyPlaying { false };
    std::atomic<float> playheadStep { -1.0f };
    std::atomic<uint64_t> stateRevision { 1 };

private:
    struct StepMidiEvent
    {
        double stepPos = 0.0;
        int order = 0; // 0 = note-off, 1 = pitch-bend, 2 = note-on
        juce::MidiMessage msg;
    };

    struct SynthVoice
    {
        bool active = false;
        bool releasing = false;
        int channel = 1;
        int midiNote = 60;
        double phase = 0.0;
        double samplePos = 0.0;
        double timeSec = 0.0;
        double env = 0.0;
    };

    std::vector<StepMidiEvent> buildMidiEventsFromNotes (const std::vector<BendNote>& srcNotes) const;
    void emitRpnMessages (juce::MidiBuffer& midi, int sampleOffset) const;
    void emitPanicMessages (juce::MidiBuffer& midi, int sampleOffset) const;
    void handleSynthMidiMessage (const juce::MidiMessage& m);
    void renderInternalSynth (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi);

    mutable juce::CriticalSection dataLock;
    std::vector<BendNote> notes;
    std::vector<StepMidiEvent> scheduledEvents;
    int nextNoteId = 1;

    mutable juce::SpinLock sampleLock;
    std::shared_ptr<const SampleData> loadedSample;
    juce::AudioFormatManager formatManager;

    double currentSampleRate = 44100.0;
    bool wasPlaying = false;
    bool hasLastStep = false;
    double lastEndStep = 0.0;
    double manualStep = 0.0;

    static constexpr int kMaxVoices = 24;
    std::array<SynthVoice, kMaxVoices> voices{};
    std::array<float, 16> channelBendSemitones{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BendPianoRollAudioProcessor)
};

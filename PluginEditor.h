#pragma once

#include "PluginProcessor.h"
#include <functional>

class DarkToolbarLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    DarkToolbarLookAndFeel();

    void drawButtonBackground (juce::Graphics& g,
                               juce::Button& button,
                               const juce::Colour& backgroundColour,
                               bool shouldDrawButtonAsHighlighted,
                               bool shouldDrawButtonAsDown) override;
};

class PianoRollCanvas final : public juce::Component
{
public:
    explicit PianoRollCanvas (BendPianoRollAudioProcessor& processor);

    void applyZoom (float newZoom);
    float getZoom() const { return zoom; }
    void syncFromProcessor();

    std::function<void (float)> onZoomChanged;

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    static constexpr int kKeyWidth = 56;
    static constexpr float kZoomMin = 0.5f;
    static constexpr float kZoomMax = 3.0f;

    enum class DragType { None, Resize, Move, Bend };

    float xOfStep (float s) const { return static_cast<float> (kKeyWidth) + s * cellW; }
    float yOfPitchTop (float p) const { return (static_cast<float> (BendPianoRollAudioProcessor::kHighNote) - p) * rowH; }
    float yOfPitchCenter (float p) const { return yOfPitchTop (p) + rowH * 0.5f; }
    float stepAt (float x) const { return std::floor ((x - static_cast<float> (kKeyWidth)) / cellW); }
    float pitchAt (float y) const { return static_cast<float> (BendPianoRollAudioProcessor::kHighNote) - std::floor (y / rowH); }

    static float clampPitch (float p);
    static float clampOff (float v);
    static juce::String noteName (int midiPitch);

    int hitNoteIndex (juce::Point<float> pt) const;
    void pushNotesToProcessor();

    BendPianoRollAudioProcessor& proc;
    std::vector<BendNote> notes;
    int selectedId = -1;

    float zoom = 1.0f;
    float cellW = 22.0f;
    float rowH = 18.0f;

    DragType dragType = DragType::None;
    int dragNoteId = -1;
    float dragDeltaStep = 0.0f;
    float dragDeltaPitch = 0.0f;
    float dragLastY = 0.0f;
    float dragAcc = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoRollCanvas)
};

class BendPianoRollAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                                private juce::Timer
{
public:
    explicit BendPianoRollAudioProcessorEditor (BendPianoRollAudioProcessor&);
    ~BendPianoRollAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void refreshControlStates();
    void updateToggleVisual (juce::TextButton& btn, bool on, const juce::String& onText, const juce::String& offText);

    BendPianoRollAudioProcessor& proc;
    DarkToolbarLookAndFeel darkLnf;

    // Row 1 controls
    juce::TextButton playBtn { "Play" };
    juce::TextButton stopBtn { "Stop" };
    juce::TextButton syncBtn { "Host Sync ON" };
    juce::Label bpmLabel { {}, "BPM" };
    juce::Slider bpmSlider;
    juce::Label rootLabel { {}, "Root" };
    juce::Slider rootSlider;
    juce::TextButton snapBtn { "Grid Snap ON" };
    juce::Label chLabel { {}, "Ch" };
    juce::Slider chSlider;
    juce::Label bendLabel { {}, "Bend +/-" };
    juce::Slider bendSlider;
    juce::TextButton polyBtn { "Poly Bend OFF" };

    // Row 2 controls
    juce::TextButton soundBtn { "Internal Sound ON" };
    juce::TextButton exportMidBtn { "Export .mid" };
    juce::TextButton zoomOutBtn { "-" };
    juce::Label zoomLabel { {}, "100%" };
    juce::TextButton zoomInBtn { "+" };
    juce::TextButton loadSampleBtn { "Sample Load" };
    juce::Label sampleNameLabel { {}, "Built-in tone" };
    juce::TextButton clearBtn { "Clear" };

    juce::Label hintLabel;

    juce::Viewport viewport;
    PianoRollCanvas canvas;

    std::unique_ptr<juce::FileChooser> fileChooser;
    uint64_t lastSeenRevision = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BendPianoRollAudioProcessorEditor)
};

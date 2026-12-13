#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
const juce::Colour kBg      { 0xff0f1115 };
const juce::Colour kPanel   { 0xff171a21 };
const juce::Colour kLine    { 0xff262b36 };
const juce::Colour kText    { 0xffe6e8ee };
const juce::Colour kMuted   { 0xff8a91a3 };
const juce::Colour kAccent  { 0xff7c9cff };
const juce::Colour kOkBg    { 0x263fb57a };
const juce::Colour kOkLine  { 0xff3fb57a };
const juce::Colour kOkText  { 0xff9ff0c4 };
const juce::Colour kBtnBg   { 0xff1f2430 };
const juce::Colour kBtnHov  { 0xff283041 };
}

DarkToolbarLookAndFeel::DarkToolbarLookAndFeel()
{
    setColour (juce::TextButton::buttonColourId, kBtnBg);
    setColour (juce::TextButton::buttonOnColourId, kOkBg);
    setColour (juce::TextButton::textColourOffId, kText);
    setColour (juce::TextButton::textColourOnId, kOkText);
    setColour (juce::Label::textColourId, kMuted);
    setColour (juce::Slider::textBoxTextColourId, kText);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff0c0e12));
    setColour (juce::Slider::textBoxOutlineColourId, kLine);
}

void DarkToolbarLookAndFeel::drawButtonBackground (juce::Graphics& g,
                                                   juce::Button& button,
                                                   const juce::Colour& backgroundColour,
                                                   bool shouldDrawButtonAsHighlighted,
                                                   bool shouldDrawButtonAsDown)
{
    auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
    auto col = backgroundColour;
    if (shouldDrawButtonAsDown)
        col = col.brighter (0.15f);
    else if (shouldDrawButtonAsHighlighted)
        col = col.brighter (0.08f);

    g.setColour (col);
    g.fillRoundedRectangle (bounds, 6.0f);

    auto borderCol = button.getToggleState() ? kOkLine : kLine;
    if (backgroundColour == kAccent)
        borderCol = kAccent;

    g.setColour (borderCol);
    g.drawRoundedRectangle (bounds, 6.0f, 1.0f);
}

// ============================================================================
// PianoRollCanvas
// ============================================================================

PianoRollCanvas::PianoRollCanvas (BendPianoRollAudioProcessor& processor)
    : proc (processor)
{
    setWantsKeyboardFocus (true);
    notes = proc.getNotesCopy();
    applyZoom (1.0f);
}

void PianoRollCanvas::syncFromProcessor()
{
    notes = proc.getNotesCopy();
    repaint();
}

void PianoRollCanvas::applyZoom (float newZoom)
{
    zoom = juce::jlimit (kZoomMin, kZoomMax, newZoom);
    cellW = std::round (22.0f * zoom * 10.0f) / 10.0f;
    rowH  = std::round (18.0f * zoom * 10.0f) / 10.0f;

    const int w = kKeyWidth + static_cast<int> (std::ceil (BendPianoRollAudioProcessor::kSteps * cellW));
    const int numRows = BendPianoRollAudioProcessor::kHighNote - BendPianoRollAudioProcessor::kLowNote + 1;
    const int h = static_cast<int> (std::ceil (numRows * rowH));
    setSize (w, h);
    repaint();

    if (onZoomChanged)
        onZoomChanged (zoom);
}

float PianoRollCanvas::clampPitch (float p)
{
    return juce::jlimit (static_cast<float> (BendPianoRollAudioProcessor::kLowNote),
                         static_cast<float> (BendPianoRollAudioProcessor::kHighNote), p);
}

float PianoRollCanvas::clampOff (float v)
{
    return juce::jlimit (-BendPianoRollAudioProcessor::kMaxOff,
                         BendPianoRollAudioProcessor::kMaxOff, v);
}

juce::String PianoRollCanvas::noteName (int midiPitch)
{
    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int idx = ((midiPitch % 12) + 12) % 12;
    const int oct = (midiPitch / 12) - 1;
    return juce::String (names[idx]) + juce::String (oct);
}

int PianoRollCanvas::hitNoteIndex (juce::Point<float> pt) const
{
    for (int i = static_cast<int> (notes.size()) - 1; i >= 0; --i)
    {
        const auto& n = notes[static_cast<size_t> (i)];
        const float x0 = xOfStep (n.start);
        const float x1 = xOfStep (n.start + n.len);
        const float y0 = yOfPitchTop (n.pitch) - 4.0f;
        const float y1 = yOfPitchTop (n.pitch) + rowH + 4.0f;
        if (pt.x >= x0 && pt.x < x1 && pt.y >= y0 && pt.y < y1)
            return i;
    }
    return -1;
}

void PianoRollCanvas::pushNotesToProcessor()
{
    proc.setNotes (notes);
}

void PianoRollCanvas::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff15171c));

    const float totalW = static_cast<float> (getWidth());
    const float totalH = static_cast<float> (getHeight());

    // Piano keys & horizontal note lanes
    for (int p = BendPianoRollAudioProcessor::kLowNote; p <= BendPianoRollAudioProcessor::kHighNote; ++p)
    {
        const int pc = p % 12;
        const bool isBlack = (pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10);
        const float y = yOfPitchTop (static_cast<float> (p));

        g.setColour (isBlack ? juce::Colour (0xff20242e) : juce::Colour (0xff2a2f3b));
        g.fillRect (static_cast<float> (kKeyWidth), y, totalW - static_cast<float> (kKeyWidth), rowH);

        g.setColour (isBlack ? juce::Colour (0xff333333) : juce::Colour (0xffe6e9f0));
        g.fillRect (0.0f, y, static_cast<float> (kKeyWidth - 2), std::max (1.0f, rowH - 1.0f));

        g.setColour (isBlack ? juce::Colour (0xffcccccc) : juce::Colour (0xff222222));
        g.setFont (juce::FontOptions (std::min (11.0f, rowH * 0.65f)));
        g.drawText (noteName (p), 4, static_cast<int> (y), kKeyWidth - 8, static_cast<int> (rowH),
                    juce::Justification::centredLeft, false);
    }

    // Vertical step & beat lines
    for (int s = 0; s <= BendPianoRollAudioProcessor::kSteps; ++s)
    {
        g.setColour (s % 4 == 0 ? juce::Colour (0xff555555) : juce::Colour (0xff2c303b));
        g.fillRect (xOfStep (static_cast<float> (s)), 0.0f, 1.0f, totalH);
    }

    // Notes with pitch bend ribbons
    constexpr int N = BendPianoRollAudioProcessor::kBendSamples;
    for (const auto& n : notes)
    {
        const float x0 = xOfStep (n.start);
        const float w  = n.len * cellW;
        const float hue = std::fmod (n.pitch * 23.0f, 360.0f) / 360.0f;
        const bool isSel = (n.id == selectedId);

        juce::Path ribbon;
        for (int i = 0; i < N; ++i)
        {
            const float f = static_cast<float> (i) / static_cast<float> (N - 1);
            const float px = x0 + f * w;
            const float py = yOfPitchCenter (n.pitch + n.off[static_cast<size_t> (i)]) - rowH * 0.5f + 2.0f;
            if (i == 0)
                ribbon.startNewSubPath (px, py);
            else
                ribbon.lineTo (px, py);
        }
        for (int i = N - 1; i >= 0; --i)
        {
            const float f = static_cast<float> (i) / static_cast<float> (N - 1);
            const float px = x0 + f * w;
            const float py = yOfPitchCenter (n.pitch + n.off[static_cast<size_t> (i)]) + rowH * 0.5f - 2.0f;
            ribbon.lineTo (px, py);
        }
        ribbon.closeSubPath();

        g.setColour (juce::Colour::fromHSV (hue, 0.58f, 0.72f, 0.95f));
        g.fillPath (ribbon);

        if (isSel)
        {
            g.setColour (juce::Colours::white);
            g.strokePath (ribbon, juce::PathStrokeType (2.0f));
        }

        // Yellow bend center curve
        juce::Path centerLine;
        for (int i = 0; i < N; ++i)
        {
            const float f = static_cast<float> (i) / static_cast<float> (N - 1);
            const float px = x0 + f * w;
            const float py = yOfPitchCenter (n.pitch + n.off[static_cast<size_t> (i)]);
            if (i == 0)
                centerLine.startNewSubPath (px, py);
            else
                centerLine.lineTo (px, py);
        }
        g.setColour (juce::Colour (0xffffd24a));
        g.strokePath (centerLine, juce::PathStrokeType (2.0f));

        // Right-end resize handle
        const float ey = yOfPitchCenter (n.pitch + n.off[static_cast<size_t> (N - 1)]);
        g.setColour (isSel ? juce::Colours::white : juce::Colours::white.withAlpha (0.7f));
        g.fillRect (x0 + w - 4.0f, ey - 7.0f, 3.0f, 14.0f);
        g.fillEllipse (x0 + w - 9.0f, ey - 4.0f, 8.0f, 8.0f);
    }

    // Playhead
    const float phStep = proc.playheadStep.load();
    if (proc.isCurrentlyPlaying.load() && phStep >= 0.0f)
    {
        g.setColour (juce::Colours::white.withAlpha (0.75f));
        g.fillRect (xOfStep (phStep), 0.0f, 2.0f, totalH);
    }
}

void PianoRollCanvas::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const auto pt = e.position;
    if (pt.x < static_cast<float> (kKeyWidth))
        return;

    const int idx = hitNoteIndex (pt);

    // Right click: select note without dragging
    if (e.mods.isRightButtonDown())
    {
        selectedId = (idx >= 0) ? notes[static_cast<size_t> (idx)].id : -1;
        repaint();
        return;
    }

    if (! e.mods.isLeftButtonDown())
        return;

    if (idx >= 0)
    {
        auto& n = notes[static_cast<size_t> (idx)];
        selectedId = n.id;
        dragNoteId = n.id;

        if (pt.x > xOfStep (n.start + n.len) - 14.0f)
        {
            dragType = DragType::Resize;
        }
        else if (e.mods.isShiftDown())
        {
            dragType = DragType::Move;
            dragDeltaStep = stepAt (pt.x) - n.start;
            dragDeltaPitch = pitchAt (pt.y) - n.pitch;
        }
        else
        {
            dragType = DragType::Bend;
            dragLastY = pt.y;
            dragAcc = 0.0f;
        }
    }
    else
    {
        const float s = stepAt (pt.x);
        const float p = pitchAt (pt.y);
        if (s < 0.0f || s >= static_cast<float> (BendPianoRollAudioProcessor::kSteps)
            || p < static_cast<float> (BendPianoRollAudioProcessor::kLowNote)
            || p > static_cast<float> (BendPianoRollAudioProcessor::kHighNote))
            return;

        BendNote nn;
        nn.id = proc.allocateNoteId();
        nn.start = s;
        nn.len = 1.0f;
        nn.pitch = p;
        nn.off.fill (0.0f);

        notes.push_back (nn);
        selectedId = nn.id;
        dragNoteId = nn.id;
        dragType = DragType::Resize;
        pushNotesToProcessor();
    }

    repaint();
}

void PianoRollCanvas::mouseDrag (const juce::MouseEvent& e)
{
    if (dragType == DragType::None || dragNoteId < 0)
        return;

    auto it = std::find_if (notes.begin(), notes.end(), [this] (const BendNote& n) { return n.id == dragNoteId; });
    if (it == notes.end())
        return;

    auto& n = *it;
    const auto pt = e.position;
    const bool snap = proc.gridSnap.load();
    constexpr float kMaxSteps = static_cast<float> (BendPianoRollAudioProcessor::kSteps);

    if (dragType == DragType::Move)
    {
        if (snap)
        {
            n.start = juce::jlimit (0.0f, kMaxSteps - n.len, stepAt (pt.x) - dragDeltaStep);
            n.pitch = clampPitch (pitchAt (pt.y) - dragDeltaPitch);
        }
        else
        {
            const float freeStep = (pt.x - static_cast<float> (kKeyWidth)) / cellW - dragDeltaStep;
            const float freePitch = static_cast<float> (BendPianoRollAudioProcessor::kHighNote) - pt.y / rowH - dragDeltaPitch;
            n.start = juce::jlimit (0.0f, kMaxSteps - n.len, freeStep);
            n.pitch = clampPitch (freePitch);
        }
    }
    else if (dragType == DragType::Resize)
    {
        const float raw = (pt.x - static_cast<float> (kKeyWidth)) / cellW - n.start;
        const float len = snap ? std::round (raw) : raw;
        n.len = juce::jlimit (1.0f, kMaxSteps - n.start, len);
    }
    else if (dragType == DragType::Bend)
    {
        constexpr int N = BendPianoRollAudioProcessor::kBendSamples;
        constexpr float sigma = BendPianoRollAudioProcessor::kSigma;
        const float dSemi = -(pt.y - dragLastY) / rowH;
        dragLastY = pt.y;
        const float f0 = juce::jlimit (0.0f, 1.0f, (pt.x - xOfStep (n.start)) / std::max (1.0f, n.len * cellW));

        if (snap)
        {
            dragAcc += dSemi;
            const int steps = static_cast<int> (std::trunc (dragAcc));
            if (steps == 0)
            {
                repaint();
                return;
            }
            dragAcc -= static_cast<float> (steps);

            for (int i = 0; i < N; ++i)
            {
                const float f = static_cast<float> (i) / static_cast<float> (N - 1);
                const float w = std::exp (-((f - f0) * (f - f0)) / (2.0f * sigma * sigma));
                n.off[static_cast<size_t> (i)] = clampOff (std::round ((n.off[static_cast<size_t> (i)] + static_cast<float> (steps) * w) * 1000.0f) / 1000.0f);
            }

            const int ci = juce::jlimit (0, N - 1, static_cast<int> (std::lround (f0 * static_cast<float> (N - 1))));
            const float target = std::round (n.off[static_cast<size_t> (ci)]);
            const float diff = target - n.off[static_cast<size_t> (ci)];

            for (int i = 0; i < N; ++i)
            {
                const float f = static_cast<float> (i) / static_cast<float> (N - 1);
                const float w = std::exp (-((f - f0) * (f - f0)) / (2.0f * sigma * sigma));
                n.off[static_cast<size_t> (i)] = clampOff (n.off[static_cast<size_t> (i)] + diff * w);
            }
        }
        else
        {
            for (int i = 0; i < N; ++i)
            {
                const float f = static_cast<float> (i) / static_cast<float> (N - 1);
                const float w = std::exp (-((f - f0) * (f - f0)) / (2.0f * sigma * sigma));
                n.off[static_cast<size_t> (i)] = clampOff (n.off[static_cast<size_t> (i)] + dSemi * w);
            }
        }
    }

    pushNotesToProcessor();
    repaint();
}

void PianoRollCanvas::mouseUp (const juce::MouseEvent&)
{
    dragType = DragType::None;
    dragNoteId = -1;
    repaint();
}

void PianoRollCanvas::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int idx = hitNoteIndex (e.position);
    if (idx >= 0)
    {
        notes[static_cast<size_t> (idx)].off.fill (0.0f);
        pushNotesToProcessor();
        repaint();
    }
}

void PianoRollCanvas::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCtrlDown() || e.mods.isCommandDown())
    {
        applyZoom (wheel.deltaY > 0.0f ? zoom * 1.1f : zoom / 1.1f);
        return;
    }
    Component::mouseWheelMove (e, wheel);
}

bool PianoRollCanvas::keyPressed (const juce::KeyPress& key)
{
    if ((key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) && selectedId >= 0)
    {
        notes.erase (std::remove_if (notes.begin(), notes.end(),
                                     [this] (const BendNote& n) { return n.id == selectedId; }),
                     notes.end());
        selectedId = -1;
        pushNotesToProcessor();
        repaint();
        return true;
    }
    return false;
}

// ============================================================================
// BendPianoRollAudioProcessorEditor
// ============================================================================

BendPianoRollAudioProcessorEditor::BendPianoRollAudioProcessorEditor (BendPianoRollAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p), canvas (p)
{
    setLookAndFeel (&darkLnf);

    auto setupIntSlider = [this] (juce::Slider& s, double minV, double maxV, double initV)
    {
        s.setSliderStyle (juce::Slider::IncDecButtons);
        s.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 44, 24);
        s.setRange (minV, maxV, 1.0);
        s.setValue (initV, juce::dontSendNotification);
        addAndMakeVisible (s);
    };

    // Row 1
    playBtn.setColour (juce::TextButton::buttonColourId, kAccent);
    playBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff0b1020));
    playBtn.onClick = [this] { proc.startManualPlay(); refreshControlStates(); };
    addAndMakeVisible (playBtn);

    stopBtn.onClick = [this] { proc.stopManualPlay(); refreshControlStates(); };
    addAndMakeVisible (stopBtn);

    syncBtn.onClick = [this]
    {
        proc.syncToHost.store (! proc.syncToHost.load());
        if (proc.syncToHost.load())
            proc.manualPlaying.store (false);
        refreshControlStates();
    };
    addAndMakeVisible (syncBtn);

    addAndMakeVisible (bpmLabel);
    setupIntSlider (bpmSlider, 40.0, 240.0, proc.bpm.load());
    bpmSlider.onValueChange = [this] { proc.bpm.store (static_cast<float> (bpmSlider.getValue())); };

    addAndMakeVisible (rootLabel);
    setupIntSlider (rootSlider, 0.0, 127.0, proc.rootNote.load());
    rootSlider.onValueChange = [this] { proc.rootNote.store (static_cast<int> (rootSlider.getValue())); };

    snapBtn.onClick = [this]
    {
        proc.gridSnap.store (! proc.gridSnap.load());
        refreshControlStates();
    };
    addAndMakeVisible (snapBtn);

    addAndMakeVisible (chLabel);
    setupIntSlider (chSlider, 1.0, 16.0, proc.midiChannel.load());
    chSlider.onValueChange = [this]
    {
        proc.midiChannel.store (static_cast<int> (chSlider.getValue()));
        proc.rebuildMidiEvents();
    };

    addAndMakeVisible (bendLabel);
    setupIntSlider (bendSlider, 1.0, 96.0, proc.bendRange.load());
    bendSlider.onValueChange = [this]
    {
        proc.bendRange.store (static_cast<int> (bendSlider.getValue()));
        proc.rebuildMidiEvents();
    };

    polyBtn.onClick = [this]
    {
        proc.polyBend.store (! proc.polyBend.load());
        proc.rebuildMidiEvents();
        refreshControlStates();
    };
    addAndMakeVisible (polyBtn);

    // Row 2
    soundBtn.onClick = [this]
    {
        proc.internalSound.store (! proc.internalSound.load());
        refreshControlStates();
    };
    addAndMakeVisible (soundBtn);

    exportMidBtn.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser> (
            "Export MIDI File",
            juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("bend-roll.mid"),
            "*.mid");

        const auto flags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting;
        fileChooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            if (file != juce::File{})
                proc.exportMidiFile (file);
        });
    };
    addAndMakeVisible (exportMidBtn);

    zoomOutBtn.onClick = [this] { canvas.applyZoom (canvas.getZoom() / 1.25f); };
    zoomInBtn.onClick  = [this] { canvas.applyZoom (canvas.getZoom() * 1.25f); };
    addAndMakeVisible (zoomOutBtn);
    zoomLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (zoomLabel);
    addAndMakeVisible (zoomInBtn);

    loadSampleBtn.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser> (
            "Load Audio Sample",
            juce::File::getSpecialLocation (juce::File::userMusicDirectory),
            "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.ogg");

        const auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
        fileChooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            if (file != juce::File{})
            {
                juce::String err;
                if (proc.loadSampleFromFile (file, err))
                    sampleNameLabel.setText (proc.getLoadedSampleName(), juce::dontSendNotification);
                else
                    sampleNameLabel.setText ("Load failed", juce::dontSendNotification);
            }
        });
    };
    addAndMakeVisible (loadSampleBtn);
    sampleNameLabel.setText (proc.getLoadedSampleName(), juce::dontSendNotification);
    addAndMakeVisible (sampleNameLabel);

    clearBtn.onClick = [this]
    {
        proc.clearNotes();
        canvas.syncFromProcessor();
    };
    addAndMakeVisible (clearBtn);

    hintLabel.setText ("Draw: drag empty  |  Bend: drag note up/down  |  Move: Shift+drag  |  Length: right edge  |  Select: right click  |  Reset bend: double-click  |  Zoom: Ctrl+wheel  |  Delete: Del/Backspace",
                       juce::dontSendNotification);
    hintLabel.setFont (juce::FontOptions (11.5f));
    hintLabel.setColour (juce::Label::textColourId, kMuted);
    addAndMakeVisible (hintLabel);

    canvas.onZoomChanged = [this] (float z)
    {
        zoomLabel.setText (juce::String (static_cast<int> (std::lround (z * 100.0f))) + "%",
                           juce::dontSendNotification);
    };

    viewport.setViewedComponent (&canvas, false);
    viewport.setScrollBarsShown (true, true);
    addAndMakeVisible (viewport);

    refreshControlStates();
    lastSeenRevision = proc.stateRevision.load();

    setResizable (true, true);
    setResizeLimits (760, 440, 2200, 1400);
    setSize (1040, 620);

    // Center vertically around C4
    viewport.setViewPosition (0, 160);
    startTimerHz (30);
}

BendPianoRollAudioProcessorEditor::~BendPianoRollAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void BendPianoRollAudioProcessorEditor::updateToggleVisual (juce::TextButton& btn, bool on,
                                                            const juce::String& onText,
                                                            const juce::String& offText)
{
    btn.setToggleState (on, juce::dontSendNotification);
    btn.setButtonText (on ? onText : offText);
    btn.setColour (juce::TextButton::buttonColourId, on ? kOkBg : kBtnBg);
    btn.setColour (juce::TextButton::textColourOffId, on ? kOkText : kText);
}

void BendPianoRollAudioProcessorEditor::refreshControlStates()
{
    updateToggleVisual (syncBtn, proc.syncToHost.load(), "Host Sync ON", "Host Sync OFF");
    updateToggleVisual (snapBtn, proc.gridSnap.load(), "Grid Snap ON", "Grid Snap OFF");
    updateToggleVisual (polyBtn, proc.polyBend.load(), "Poly Bend ON", "Poly Bend OFF");
    updateToggleVisual (soundBtn, proc.internalSound.load(), "Internal Sound ON", "Internal Sound OFF");

    bpmSlider.setValue (proc.bpm.load(), juce::dontSendNotification);
    rootSlider.setValue (proc.rootNote.load(), juce::dontSendNotification);
    chSlider.setValue (proc.midiChannel.load(), juce::dontSendNotification);
    bendSlider.setValue (proc.bendRange.load(), juce::dontSendNotification);
}

void BendPianoRollAudioProcessorEditor::timerCallback()
{
    const auto rev = proc.stateRevision.load();
    if (rev != lastSeenRevision)
    {
        lastSeenRevision = rev;
        canvas.syncFromProcessor();
        refreshControlStates();
    }

    if (proc.isCurrentlyPlaying.load())
        canvas.repaint();
}

void BendPianoRollAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBg);

    // Top toolbar panel background (2 rows = 76px)
    g.setColour (kPanel);
    g.fillRect (0, 0, getWidth(), 76);

    g.setColour (kLine);
    g.fillRect (0, 76, getWidth(), 1);
    g.fillRect (0, 102, getWidth(), 1);
}

void BendPianoRollAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();

    auto row1 = area.removeFromTop (38).reduced (10, 6);
    auto row2 = area.removeFromTop (38).reduced (10, 6);
    auto hintArea = area.removeFromTop (27).reduced (10, 3);

    auto take = [] (juce::Rectangle<int>& r, int w)
    {
        auto b = r.removeFromLeft (w);
        r.removeFromLeft (6);
        return b;
    };

    // Row 1 layout
    playBtn.setBounds   (take (row1, 56));
    stopBtn.setBounds   (take (row1, 54));
    syncBtn.setBounds   (take (row1, 106));
    bpmLabel.setBounds  (take (row1, 32));
    bpmSlider.setBounds (take (row1, 78));
    rootLabel.setBounds (take (row1, 34));
    rootSlider.setBounds(take (row1, 78));
    snapBtn.setBounds   (take (row1, 102));
    chLabel.setBounds   (take (row1, 22));
    chSlider.setBounds  (take (row1, 72));
    bendLabel.setBounds (take (row1, 54));
    bendSlider.setBounds(take (row1, 74));
    polyBtn.setBounds   (take (row1, 108));

    // Row 2 layout
    soundBtn.setBounds      (take (row2, 134));
    exportMidBtn.setBounds  (take (row2, 90));
    zoomOutBtn.setBounds    (take (row2, 28));
    zoomLabel.setBounds     (take (row2, 46));
    zoomInBtn.setBounds     (take (row2, 28));
    loadSampleBtn.setBounds (take (row2, 96));
    clearBtn.setBounds      (row2.removeFromRight (66));
    row2.removeFromRight (8);
    sampleNameLabel.setBounds (row2);

    hintLabel.setBounds (hintArea);
    viewport.setBounds (area);
}

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

BendPianoRollAudioProcessor::BendPianoRollAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    formatManager.registerBasicFormats();
    channelBendSemitones.fill (0.0f);
}

BendPianoRollAudioProcessor::~BendPianoRollAudioProcessor() = default;

bool BendPianoRollAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& outSet = layouts.getMainOutputChannelSet();
    return outSet == juce::AudioChannelSet::mono()
        || outSet == juce::AudioChannelSet::stereo();
}

void BendPianoRollAudioProcessor::prepareToPlay (double sampleRate, int /*samplesPerBlock*/)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    wasPlaying = false;
    hasLastStep = false;
    lastEndStep = 0.0;
    manualStep = 0.0;
    channelBendSemitones.fill (0.0f);
    for (auto& v : voices)
        v = SynthVoice{};
}

void BendPianoRollAudioProcessor::releaseResources()
{
    for (auto& v : voices)
        v = SynthVoice{};
}

std::vector<BendNote> BendPianoRollAudioProcessor::getNotesCopy() const
{
    const juce::ScopedLock sl (dataLock);
    return notes;
}

void BendPianoRollAudioProcessor::setNotes (const std::vector<BendNote>& newNotes)
{
    const juce::ScopedLock sl (dataLock);
    notes = newNotes;
    scheduledEvents = buildMidiEventsFromNotes (notes);
}

void BendPianoRollAudioProcessor::clearNotes()
{
    {
        const juce::ScopedLock sl (dataLock);
        notes.clear();
        scheduledEvents.clear();
    }
    stopManualPlay();
    stateRevision.fetch_add (1);
}

int BendPianoRollAudioProcessor::allocateNoteId()
{
    const juce::ScopedLock sl (dataLock);
    return nextNoteId++;
}

void BendPianoRollAudioProcessor::rebuildMidiEvents()
{
    const juce::ScopedLock sl (dataLock);
    scheduledEvents = buildMidiEventsFromNotes (notes);
}

void BendPianoRollAudioProcessor::startManualPlay()
{
    syncToHost.store (false);
    manualPlaying.store (true);
}

void BendPianoRollAudioProcessor::stopManualPlay()
{
    manualPlaying.store (false);
}

std::vector<BendPianoRollAudioProcessor::StepMidiEvent>
BendPianoRollAudioProcessor::buildMidiEventsFromNotes (const std::vector<BendNote>& srcNotes) const
{
    std::vector<StepMidiEvent> ev;
    std::vector<BendNote> sorted = srcNotes;
    std::sort (sorted.begin(), sorted.end(), [] (const BendNote& a, const BendNote& b)
    {
        return a.start < b.start;
    });

    const int baseCh = juce::jlimit (1, 16, midiChannel.load());
    const bool usePoly = polyBend.load();
    const int bRange = juce::jlimit (1, 96, bendRange.load());

    std::array<float, 16> busy{};
    busy.fill (-1.0f);

    auto bendVal = [bRange] (double offSemitones) -> int
    {
        const double norm = 8192.0 + (offSemitones / static_cast<double> (bRange)) * 8192.0;
        return juce::jlimit (0, 16383, static_cast<int> (std::lround (norm)));
    };

    for (const auto& n : sorted)
    {
        int ch = baseCh;
        if (usePoly)
        {
            int found = -1;
            for (int c = 0; c < 16; ++c)
            {
                if (busy[static_cast<size_t> (c)] <= n.start)
                {
                    found = c;
                    break;
                }
            }
            ch = (found >= 0) ? (found + 1) : baseCh;
            busy[static_cast<size_t> (ch - 1)] = n.start + n.len;
        }

        const int mp = juce::jlimit (0, 127, static_cast<int> (std::lround (n.pitch)));
        const double frac = static_cast<double> (n.pitch) - static_cast<double> (mp);

        int lastVal = -1;
        for (int i = 0; i < kBendSamples; ++i)
        {
            const int v = bendVal (static_cast<double> (n.off[static_cast<size_t> (i)]) + frac);
            if (v != lastVal)
            {
                const double s = static_cast<double> (n.start)
                               + (static_cast<double> (i) / static_cast<double> (kBendSamples - 1))
                               * static_cast<double> (n.len);
                const double clampedS = juce::jlimit (0.0, static_cast<double> (kSteps) - 0.0002, s);
                ev.push_back ({ clampedS, 1, juce::MidiMessage::pitchWheel (ch, v) });
                lastVal = v;
            }
        }

        const double noteOnS = juce::jlimit (0.0, static_cast<double> (kSteps) - 0.001, static_cast<double> (n.start));
        const double noteOffS = juce::jlimit (noteOnS + 0.0005, static_cast<double> (kSteps) - 0.0001,
                                              static_cast<double> (n.start + n.len));

        ev.push_back ({ noteOnS, 2, juce::MidiMessage::noteOn (ch, mp, static_cast<juce::uint8> (100)) });
        ev.push_back ({ noteOffS, 0, juce::MidiMessage::noteOff (ch, mp, static_cast<juce::uint8> (0)) });
    }

    std::sort (ev.begin(), ev.end(), [] (const StepMidiEvent& a, const StepMidiEvent& b)
    {
        if (std::abs (a.stepPos - b.stepPos) > 1e-9)
            return a.stepPos < b.stepPos;
        return a.order < b.order;
    });

    return ev;
}

void BendPianoRollAudioProcessor::emitRpnMessages (juce::MidiBuffer& midi, int sampleOffset) const
{
    const int baseCh = juce::jlimit (1, 16, midiChannel.load());
    const bool usePoly = polyBend.load();
    const int bRange = juce::jlimit (1, 96, bendRange.load());

    const int startCh = usePoly ? 1 : baseCh;
    const int endCh = usePoly ? 16 : baseCh;

    for (int ch = startCh; ch <= endCh; ++ch)
    {
        midi.addEvent (juce::MidiMessage::controllerEvent (ch, 101, 0), sampleOffset);
        midi.addEvent (juce::MidiMessage::controllerEvent (ch, 100, 0), sampleOffset);
        midi.addEvent (juce::MidiMessage::controllerEvent (ch, 6, bRange), sampleOffset);
        midi.addEvent (juce::MidiMessage::controllerEvent (ch, 38, 0), sampleOffset);
        midi.addEvent (juce::MidiMessage::controllerEvent (ch, 101, 127), sampleOffset);
        midi.addEvent (juce::MidiMessage::controllerEvent (ch, 100, 127), sampleOffset);
    }
}

void BendPianoRollAudioProcessor::emitPanicMessages (juce::MidiBuffer& midi, int sampleOffset) const
{
    for (int ch = 1; ch <= 16; ++ch)
    {
        midi.addEvent (juce::MidiMessage::allNotesOff (ch), sampleOffset);
        midi.addEvent (juce::MidiMessage::allSoundOff (ch), sampleOffset);
        midi.addEvent (juce::MidiMessage::pitchWheel (ch, 8192), sampleOffset);
    }
}

void BendPianoRollAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    bool hostPlaying = false;
    double hostBpmVal = static_cast<double> (bpm.load());
    bool hasHostPpq = false;
    double hostPpqVal = 0.0;

    if (auto* ph = getPlayHead())
    {
        if (auto posInfo = ph->getPosition())
        {
            hostPlaying = posInfo->getIsPlaying();
            if (auto b = posInfo->getBpm())
            {
                if (*b > 1.0)
                    hostBpmVal = *b;
            }
            if (auto ppq = posInfo->getPpqPosition())
            {
                hasHostPpq = true;
                hostPpqVal = *ppq;
            }
        }
    }

    const bool useHost = syncToHost.load();
    const bool playingNow = useHost ? hostPlaying : manualPlaying.load();
    const double activeBpm = juce::jlimit (20.0, 300.0, useHost ? hostBpmVal : static_cast<double> (bpm.load()));

    isCurrentlyPlaying.store (playingNow);

    if (wasPlaying && ! playingNow)
    {
        emitPanicMessages (midiMessages, 0);
        for (auto& v : voices)
            v.releasing = true;
        channelBendSemitones.fill (0.0f);
        wasPlaying = false;
        hasLastStep = false;
        manualStep = 0.0;
        playheadStep.store (-1.0f);
    }
    else if (playingNow)
    {
        if (! wasPlaying)
        {
            emitRpnMessages (midiMessages, 0);
            wasPlaying = true;
            hasLastStep = false;
            manualStep = 0.0;
        }

        const double stepsPerSec = (activeBpm / 60.0) * 4.0;
        const double stepsPerSample = stepsPerSec / currentSampleRate;
        const double blockSteps = static_cast<double> (numSamples) * stepsPerSample;

        double startStep = manualStep;
        if (useHost && hasHostPpq)
        {
            double rawStep = hostPpqVal * 4.0;
            startStep = std::fmod (rawStep, static_cast<double> (kSteps));
            if (startStep < 0.0)
                startStep += static_cast<double> (kSteps);

            if (hasLastStep)
            {
                const double diffDirect = std::abs (startStep - lastEndStep);
                const double diffWrap = std::abs ((startStep + static_cast<double> (kSteps)) - lastEndStep);
                if (diffDirect > 0.5 && diffWrap > 0.5)
                {
                    emitPanicMessages (midiMessages, 0);
                }
            }
        }

        const double endStep = startStep + blockSteps;
        playheadStep.store (static_cast<float> (startStep));

        // Emit scheduled MIDI events in [startStep, endStep)
        {
            const juce::ScopedTryLock stl (dataLock);
            if (stl.isLocked())
            {
                auto emitRange = [&] (double lo, double hi, double stepOriginOffset)
                {
                    for (const auto& e : scheduledEvents)
                    {
                        if (e.stepPos >= lo && e.stepPos < hi)
                        {
                            const double relSteps = (e.stepPos - lo) + stepOriginOffset;
                            const int samplePos = juce::jlimit (0, numSamples - 1,
                                                                static_cast<int> (std::floor (relSteps / stepsPerSample)));
                            midiMessages.addEvent (e.msg, samplePos);
                        }
                    }
                };

                if (endStep < static_cast<double> (kSteps))
                {
                    emitRange (startStep, endStep, 0.0);
                }
                else
                {
                    const double firstPart = static_cast<double> (kSteps) - startStep;
                    emitRange (startStep, static_cast<double> (kSteps), 0.0);
                    const double wrappedEnd = std::fmod (endStep, static_cast<double> (kSteps));
                    emitRange (0.0, wrappedEnd, firstPart);
                }
            }
        }

        double nextEnd = std::fmod (endStep, static_cast<double> (kSteps));
        if (nextEnd < 0.0)
            nextEnd += static_cast<double> (kSteps);

        lastEndStep = nextEnd;
        hasLastStep = true;
        if (! (useHost && hasHostPpq))
            manualStep = nextEnd;
    }

    if (internalSound.load())
    {
        renderInternalSynth (buffer, midiMessages);
    }
    else
    {
        for (auto& v : voices)
            v.active = false;
    }
}

void BendPianoRollAudioProcessor::handleSynthMidiMessage (const juce::MidiMessage& m)
{
    if (m.isPitchWheel())
    {
        const int ch = juce::jlimit (1, 16, m.getChannel()) - 1;
        const float norm = (static_cast<float> (m.getPitchWheelValue()) - 8192.0f) / 8192.0f;
        channelBendSemitones[static_cast<size_t> (ch)] = norm * static_cast<float> (bendRange.load());
    }
    else if (m.isNoteOn())
    {
        const int ch = m.getChannel();
        const int noteNum = m.getNoteNumber();

        SynthVoice* slot = nullptr;
        for (auto& v : voices)
        {
            if (! v.active)
            {
                slot = &v;
                break;
            }
        }
        if (slot == nullptr)
            slot = &voices[0];

        slot->active = true;
        slot->releasing = false;
        slot->channel = ch;
        slot->midiNote = noteNum;
        slot->phase = 0.0;
        slot->samplePos = 0.0;
        slot->timeSec = 0.0;
        slot->env = 0.0;
    }
    else if (m.isNoteOff())
    {
        const int ch = m.getChannel();
        const int noteNum = m.getNoteNumber();
        for (auto& v : voices)
        {
            if (v.active && ! v.releasing && v.channel == ch && v.midiNote == noteNum)
                v.releasing = true;
        }
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        for (auto& v : voices)
            v.releasing = true;
    }
}

void BendPianoRollAudioProcessor::renderInternalSynth (juce::AudioBuffer<float>& buffer,
                                                       const juce::MidiBuffer& midi)
{
    std::shared_ptr<const SampleData> samplePtr;
    {
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        samplePtr = loadedSample;
    }

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    const int root = juce::jlimit (0, 127, rootNote.load());
    const double dt = 1.0 / currentSampleRate;
    const double attackInc = dt / 0.005;
    const double releaseDec = dt / 0.08;

    auto midiIt = midi.cbegin();
    const auto midiEnd = midi.cend();

    for (int i = 0; i < numSamples; ++i)
    {
        while (midiIt != midiEnd && (*midiIt).samplePosition <= i)
        {
            handleSynthMidiMessage ((*midiIt).getMessage());
            ++midiIt;
        }

        float sumL = 0.0f;
        float sumR = 0.0f;

        for (auto& v : voices)
        {
            if (! v.active)
                continue;

            if (! v.releasing)
                v.env = std::min (1.0, v.env + attackInc);
            else
            {
                v.env -= releaseDec;
                if (v.env <= 0.0)
                {
                    v.active = false;
                    continue;
                }
            }

            const int chIdx = juce::jlimit (0, 15, v.channel - 1);
            const double bendSemi = static_cast<double> (channelBendSemitones[static_cast<size_t> (chIdx)]);
            const double effectivePitch = static_cast<double> (v.midiNote) + bendSemi;

            if (samplePtr != nullptr && samplePtr->buffer.getNumSamples() > 1)
            {
                const double rate = std::pow (2.0, (effectivePitch - static_cast<double> (root)) / 12.0)
                                  * (samplePtr->sampleRate / currentSampleRate);
                const int idx0 = static_cast<int> (v.samplePos);
                if (idx0 >= samplePtr->buffer.getNumSamples() - 1)
                {
                    v.active = false;
                    continue;
                }
                const float frac = static_cast<float> (v.samplePos - static_cast<double> (idx0));
                const float* ch0 = samplePtr->buffer.getReadPointer (0);
                const float* ch1 = samplePtr->buffer.getNumChannels() > 1
                                 ? samplePtr->buffer.getReadPointer (1)
                                 : ch0;

                const float sL = ch0[idx0] + frac * (ch0[idx0 + 1] - ch0[idx0]);
                const float sR = ch1[idx0] + frac * (ch1[idx0 + 1] - ch1[idx0]);

                sumL += sL * static_cast<float> (v.env) * 0.7f;
                sumR += sR * static_cast<float> (v.env) * 0.7f;

                v.samplePos += rate;
            }
            else
            {
                // Built-in harmonic tone matching HTML makeToneBuffer()
                const double freq = 440.0 * std::pow (2.0, (effectivePitch - 69.0) / 12.0);
                double val = 0.0;
                for (int h = 1; h <= 6; ++h)
                {
                    const double weight = (h % 2 != 0 ? 1.0 : 0.5) / static_cast<double> (h * h);
                    val += std::sin (juce::MathConstants<double>::twoPi * v.phase * static_cast<double> (h)) * weight;
                }
                const double decay = std::exp (-v.timeSec * 2.5);
                const float outS = static_cast<float> (val * decay * v.env * 0.35);
                sumL += outS;
                sumR += outS;

                v.phase += freq * dt;
                if (v.phase >= 1.0)
                    v.phase -= std::floor (v.phase);
                v.timeSec += dt;
            }
        }

        if (numChannels > 0)
            buffer.addSample (0, i, juce::jlimit (-0.95f, 0.95f, sumL));
        if (numChannels > 1)
            buffer.addSample (1, i, juce::jlimit (-0.95f, 0.95f, sumR));
    }
}

bool BendPianoRollAudioProcessor::exportMidiFile (const juce::File& destination) const
{
    std::vector<BendNote> notesCopy;
    {
        const juce::ScopedLock sl (dataLock);
        notesCopy = notes;
    }

    const auto events = buildMidiEventsFromNotes (notesCopy);

    juce::MidiMessageSequence seq;
    const double activeBpm = juce::jlimit (20.0, 300.0, static_cast<double> (bpm.load()));
    const int usPerQuarter = static_cast<int> (std::lround (60000000.0 / activeBpm));
    seq.addEvent (juce::MidiMessage::tempoMetaEvent (usPerQuarter), 0.0);

    const int baseCh = juce::jlimit (1, 16, midiChannel.load());
    const bool usePoly = polyBend.load();
    const int bRange = juce::jlimit (1, 96, bendRange.load());
    const int startCh = usePoly ? 1 : baseCh;
    const int endCh = usePoly ? 16 : baseCh;

    for (int ch = startCh; ch <= endCh; ++ch)
    {
        seq.addEvent (juce::MidiMessage::controllerEvent (ch, 101, 0), 0.0);
        seq.addEvent (juce::MidiMessage::controllerEvent (ch, 100, 0), 0.0);
        seq.addEvent (juce::MidiMessage::controllerEvent (ch, 6, bRange), 0.0);
        seq.addEvent (juce::MidiMessage::controllerEvent (ch, 38, 0), 0.0);
        seq.addEvent (juce::MidiMessage::controllerEvent (ch, 101, 127), 0.0);
        seq.addEvent (juce::MidiMessage::controllerEvent (ch, 100, 127), 0.0);
    }

    constexpr double ticksPerStep = 120.0; // 480 PPQ / 4
    for (const auto& e : events)
        seq.addEvent (e.msg, std::round (e.stepPos * ticksPerStep));

    seq.addEvent (juce::MidiMessage::endOfTrack(), static_cast<double> (kSteps) * ticksPerStep);
    seq.sort();

    juce::MidiFile midiFile;
    midiFile.setTicksPerQuarterNote (480);
    midiFile.addTrack (seq);

    juce::FileOutputStream stream (destination);
    if (! stream.openedOk())
        return false;

    stream.setPosition (0);
    stream.truncate();
    return midiFile.writeTo (stream);
}

bool BendPianoRollAudioProcessor::loadSampleFromFile (const juce::File& file, juce::String& errorOut)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr)
    {
        errorOut = "Unsupported audio file format.";
        return false;
    }

    const int maxSamples = static_cast<int> (std::min<juce::int64> (reader->lengthInSamples, 44100 * 30));
    if (maxSamples <= 0)
    {
        errorOut = "Audio file is empty.";
        return false;
    }

    auto data = std::make_shared<SampleData>();
    data->sampleRate = reader->sampleRate;
    data->name = file.getFileName();
    data->buffer.setSize (static_cast<int> (std::min<unsigned int> (reader->numChannels, 2u)), maxSamples);
    reader->read (&data->buffer, 0, maxSamples, 0, true, true);

    {
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        loadedSample = std::move (data);
    }
    return true;
}

void BendPianoRollAudioProcessor::clearSample()
{
    const juce::SpinLock::ScopedLockType sl (sampleLock);
    loadedSample.reset();
}

juce::String BendPianoRollAudioProcessor::getLoadedSampleName() const
{
    const juce::SpinLock::ScopedLockType sl (sampleLock);
    return loadedSample != nullptr ? loadedSample->name : juce::String ("Built-in tone");
}

void BendPianoRollAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement root ("BendPianoRollState");
    root.setAttribute ("bpm", static_cast<double> (bpm.load()));
    root.setAttribute ("rootNote", rootNote.load());
    root.setAttribute ("midiChannel", midiChannel.load());
    root.setAttribute ("bendRange", bendRange.load());
    root.setAttribute ("gridSnap", gridSnap.load());
    root.setAttribute ("polyBend", polyBend.load());
    root.setAttribute ("internalSound", internalSound.load());
    root.setAttribute ("syncToHost", syncToHost.load());

    const juce::ScopedLock sl (dataLock);
    for (const auto& n : notes)
    {
        auto* noteEl = root.createNewChildElement ("Note");
        noteEl->setAttribute ("id", n.id);
        noteEl->setAttribute ("start", static_cast<double> (n.start));
        noteEl->setAttribute ("len", static_cast<double> (n.len));
        noteEl->setAttribute ("pitch", static_cast<double> (n.pitch));

        juce::StringArray arr;
        for (int i = 0; i < kBendSamples; ++i)
            arr.add (juce::String (n.off[static_cast<size_t> (i)], 4));
        noteEl->setAttribute ("off", arr.joinIntoString (","));
    }

    copyXmlToBinary (root, destData);
}

void BendPianoRollAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName ("BendPianoRollState"))
        return;

    bpm.store (static_cast<float> (xml->getDoubleAttribute ("bpm", 120.0)));
    rootNote.store (xml->getIntAttribute ("rootNote", 60));
    midiChannel.store (xml->getIntAttribute ("midiChannel", 1));
    bendRange.store (xml->getIntAttribute ("bendRange", 12));
    gridSnap.store (xml->getBoolAttribute ("gridSnap", true));
    polyBend.store (xml->getBoolAttribute ("polyBend", false));
    internalSound.store (xml->getBoolAttribute ("internalSound", true));
    syncToHost.store (xml->getBoolAttribute ("syncToHost", true));

    std::vector<BendNote> loaded;
    int maxId = 0;
    for (auto* noteEl : xml->getChildWithTagNameIterator ("Note"))
    {
        BendNote n;
        n.id = noteEl->getIntAttribute ("id", ++maxId);
        maxId = std::max (maxId, n.id);
        n.start = static_cast<float> (noteEl->getDoubleAttribute ("start", 0.0));
        n.len = static_cast<float> (noteEl->getDoubleAttribute ("len", 1.0));
        n.pitch = static_cast<float> (noteEl->getDoubleAttribute ("pitch", 60.0));

        juce::StringArray tokens;
        tokens.addTokens (noteEl->getStringAttribute ("off"), ",", "");
        for (int i = 0; i < kBendSamples && i < tokens.size(); ++i)
            n.off[static_cast<size_t> (i)] = tokens[i].getFloatValue();

        loaded.push_back (n);
    }

    {
        const juce::ScopedLock sl (dataLock);
        notes = std::move (loaded);
        nextNoteId = maxId + 1;
        scheduledEvents = buildMidiEventsFromNotes (notes);
    }

    stateRevision.fetch_add (1);
}

juce::AudioProcessorEditor* BendPianoRollAudioProcessor::createEditor()
{
    return new BendPianoRollAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BendPianoRollAudioProcessor();
}

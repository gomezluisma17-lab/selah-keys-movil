#include "Engine.h"

namespace tev
{
Layer::Layer()
{
    for (auto& n : noteMap) n = -1;
    // EQ del canal: b0 corte de graves (apagado), b1 graves, b2 medios, b3 corte de agudos (apagado), b4 agudos
    eq.bands[0].type = 0; eq.bands[0].freq = 80.0f;    eq.bands[0].q = 0.71f; eq.bands[0].on = false;
    eq.bands[1].type = 1; eq.bands[1].freq = 120.0f;   eq.bands[1].q = 0.7f;  eq.bands[1].on = true;
    eq.bands[2].type = 2; eq.bands[2].freq = 1000.0f;  eq.bands[2].q = 0.8f;  eq.bands[2].on = true;
    eq.bands[3].type = 4; eq.bands[3].freq = 16000.0f; eq.bands[3].q = 0.71f; eq.bands[3].on = false;
    eq.bands[4].type = 3; eq.bands[4].freq = 8000.0f;  eq.bands[4].q = 0.7f;  eq.bands[4].on = true;
}

Engine::Engine()
{
    for (int i = 0; i < numLayers; ++i)
    {
        auto* L = layers.add (new Layer());
        L->index = i; L->id = "l" + String (i);
    }
    setupDefaults();
}

Engine::~Engine()
{
    stopDevice();
    const SpinLock::ScopedLockType sl (lock);
    for (auto* L : layers) { fonts.release (L->synth); L->synth = nullptr; }
}

void Engine::setupDefaults()
{
    masterP.vol = 0.8f; fxAP.vol = 0.8f; fxBP.vol = 0.8f; padsP.vol = 0.7f;
    limiter.ceil = -0.3f;
    for (auto* L : layers) { L->p.vol = 0.8f; L->p.sendA = 0.35f; L->p.sendB = 0.0f; }
}

//==============================================================================
// Dispositivo
String Engine::startDevice (const String& savedXml)
{
    std::unique_ptr<XmlElement> xml (savedXml.isNotEmpty() ? parseXML (savedXml).release() : nullptr);
    const String err = deviceManager.initialise (0, 4, xml.get(), true);
    deviceManager.addAudioCallback (this);
    enableAllMidiInputs();
    midiDevConn = std::make_unique<MidiDeviceListConnection> (MidiDeviceListConnection::make ([this] { enableAllMidiInputs(); }));
    return err;
}

void Engine::stopDevice()
{
    midiDevConn = nullptr;
    deviceManager.removeAudioCallback (this);
    for (auto& d : MidiInput::getAvailableDevices()) deviceManager.removeMidiInputDeviceCallback (d.identifier, this);
    deviceManager.closeAudioDevice();
}

String Engine::deviceStateXml()
{
    if (auto x = deviceManager.createStateXml()) return x->toString();
    return {};
}

void Engine::enableAllMidiInputs()
{
    for (auto& d : MidiInput::getAvailableDevices())
    {
        if (! deviceManager.isMidiInputDeviceEnabled (d.identifier)) deviceManager.setMidiInputDeviceEnabled (d.identifier, true);
        deviceManager.removeMidiInputDeviceCallback (d.identifier, this);
        deviceManager.addMidiInputDeviceCallback (d.identifier, this);
    }
}

var Engine::getDeviceInfo()
{
    auto* o = new DynamicObject();
    Array<var> midi; for (auto& d : MidiInput::getAvailableDevices()) midi.add (d.name);
    o->setProperty ("midiInputs", midi);
    if (auto* d = deviceManager.getCurrentAudioDevice())
    {
        o->setProperty ("type", d->getTypeName()); o->setProperty ("name", d->getName());
        o->setProperty ("rate", d->getCurrentSampleRate()); o->setProperty ("buffer", d->getCurrentBufferSizeSamples());
        o->setProperty ("outputs", d->getActiveOutputChannels().countNumberOfSetBits());
        const double sr = jmax (8000.0, d->getCurrentSampleRate());
        o->setProperty ("latencyMs", (d->getOutputLatencyInSamples() + d->getCurrentBufferSizeSamples()) * 1000.0 / sr);
        Array<var> bs; for (auto b : d->getAvailableBufferSizes()) if (b >= 32 && b <= 2048) bs.add (b);
        Array<var> rs; for (auto r : d->getAvailableSampleRates()) rs.add (r);
        o->setProperty ("buffers", bs); o->setProperty ("rates", rs);
    }
    else o->setProperty ("name", String());
    o->setProperty ("cpu", deviceManager.getCpuUsage());
    o->setProperty ("overloads", overloads.load());
    o->setProperty ("sf2MB", fonts.loadedMegabytes());
    return var (o);
}

String Engine::setDevice (int bufferSize, double rate)
{
    AudioDeviceManager::AudioDeviceSetup s;
    deviceManager.getAudioDeviceSetup (s);
    if (bufferSize > 0) s.bufferSize = bufferSize;
    if (rate > 0) s.sampleRate = rate;
    return deviceManager.setAudioDeviceSetup (s, true);
}

void Engine::audioDeviceAboutToStart (AudioIODevice* d) { prepare (d->getCurrentSampleRate(), d->getCurrentBufferSizeSamples()); }
void Engine::audioDeviceStopped() {}

void Engine::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n, const AudioIODeviceCallbackContext&)
{
    process (out, numOut, n);
}

void Engine::handleIncomingMidiMessage (MidiInput*, const MidiMessage& m)
{
    if (m.isActiveSense() || m.isMidiClock() || m.isSysEx()) return;
    addMidi (m);
}

void Engine::addMidi (const MidiMessage& m)
{
    if (prepared) collector.addMessageToQueue (m);
    const auto* d = m.getRawData();
    const uint32 packed = (uint32) d[0] | ((uint32) (m.getRawDataSize() > 1 ? d[1] : 0) << 8) | ((uint32) (m.getRawDataSize() > 2 ? d[2] : 0) << 16);
    const SpinLock::ScopedLockType sl (uiFifoLock);
    if (uiFifo.getFreeSpace() > 0) { const auto w = uiFifo.write (1); if (w.blockSize1 > 0) uiBuf[(size_t) w.startIndex1] = packed; }
}

void Engine::popMidiForUi (Array<var>& out)
{
    const auto r = uiFifo.read (uiFifo.getNumReady());
    auto add = [&] (int start, int size) { for (int i = 0; i < size; ++i) { const uint32 v = uiBuf[(size_t) (start + i)]; out.add (Array<var> { (int) (v & 0xff), (int) ((v >> 8) & 0xff), (int) ((v >> 16) & 0xff) }); } };
    add (r.startIndex1, r.blockSize1); add (r.startIndex2, r.blockSize2);
}

//==============================================================================
// Núcleo de audio
void Engine::prepare (double sr, int maxBlock)
{
    const SpinLock::ScopedLockType sl (lock);
    sampleRate = sr > 0 ? sr : 48000.0;
    blockSize = jlimit (32, 4096, maxBlock > 0 ? maxBlock : 512);
    collector.reset (sampleRate);
    incoming.ensureSize (8192); chunkMidi.ensureSize (8192);
    for (auto* b : { &masterBuf, &sendABuf, &sendBBuf, &padsBuf, &clickBuf }) b->setSize (2, blockSize, false, true, false);
    for (auto* L : layers)
    {
        L->work.setSize (2, blockSize, false, true, false);
        L->scratch.assign ((size_t) blockSize * 2, 0.0f);
        L->dsp.prepare (sampleRate, blockSize); L->eq.prepare (sampleRate, blockSize); L->comp.prepare (sampleRate, blockSize);
        if (L->synth != nullptr) SoundFontCache::prepare (L->synth, sampleRate);
    }
    for (auto* s : { &masterDsp, &fxADsp, &fxBDsp, &padsDsp }) s->prepare (sampleRate, blockSize);
    limiter.prepare (sampleRate, blockSize);
    reverb.prepare ({ sampleRate, (uint32) blockSize, 2 }); reverb.reset();
    delay.prepare (sampleRate);
    pads.prepare (sampleRate, blockSize);
    prepared = true;
}

int Engine::shapeVelocity (int v, int curve) const
{
    v = jlimit (1, 127, v);
    if (curve == 1) return v;
    const double g = curve == 0 ? 0.6 : 1.6;   // 0 suave (más volumen tocando suave), 2 fuerte
    return jlimit (1, 127, roundToInt (127.0 * std::pow (v / 127.0, g)));
}

void Engine::renderLayer (Layer& L, const MidiBuffer& src, int n)
{
    auto* l = L.work.getWritePointer (0); auto* r = L.work.getWritePointer (1);
    tsf* f = L.synth;
    if (f == nullptr)
    {
        FloatVectorOperations::clear (l, n); FloatVectorOperations::clear (r, n);
        for (auto& m : L.noteMap) m = -1;
        return;
    }
    const int off = transpose.load() + L.oct.load() * 12 + L.semi.load();
    const bool on = L.on.load(); const int lo = L.lo.load(), hi = L.hi.load(), ch = L.midiCh.load(), curve = L.velCurve.load();
    int pos = 0;
    auto renderTo = [&] (int end)
    {
        if (end > pos) { SoundFontCache::render (f, l + pos, r + pos, L.scratch.data(), end - pos); pos = end; }
    };
    for (const auto meta : src)
    {
        const auto m = meta.getMessage();
        renderTo (jlimit (0, n, meta.samplePosition));
        if (ch > 0 && m.getChannel() != ch && ! m.isNoteOff()) continue;
        if (m.isNoteOn())
        {
            const int nIn = m.getNoteNumber();
            if (! on || nIn < lo || nIn > hi) continue;
            const int nOut = nIn + off; if (nOut < 0 || nOut > 127) continue;
            if (L.noteMap[nIn] >= 0) SoundFontCache::noteOff (f, L.noteMap[nIn]);
            L.noteMap[nIn] = nOut;
            SoundFontCache::noteOn (f, nOut, shapeVelocity (m.getVelocity(), curve));
        }
        else if (m.isNoteOff())
        {
            const int nIn = m.getNoteNumber();
            if (L.noteMap[nIn] >= 0) { SoundFontCache::noteOff (f, L.noteMap[nIn]); L.noteMap[nIn] = -1; }
        }
        else if (m.isSustainPedalOn() || m.isSustainPedalOff())
        {
            if (L.noSus.load()) continue;
            const bool down = m.isSustainPedalOn();
            if (down != L.sustainDown) { L.sustainDown = down; SoundFontCache::sustain (f, down); }
        }
        else if (m.isPitchWheel()) SoundFontCache::pitchWheel (f, m.getPitchWheelValue());
        else if (m.isAllNotesOff() || m.isAllSoundOff())
        {
            SoundFontCache::allNotesOff (f, m.isAllSoundOff()); L.sustainDown = false;
            for (auto& x : L.noteMap) x = -1;
        }
    }
    renderTo (n);
}

void Engine::process (float* const* out, int numOut, int numSamples)
{
    ScopedNoDenormals nd;
    const auto t0 = Time::getHighResolutionTicks();
    for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) FloatVectorOperations::clear (out[c], numSamples);
    {
        const SpinLock::ScopedTryLockType tl (lock);
        if (! tl.isLocked() || ! prepared) return;
        incoming.clear();
        collector.removeNextBlockOfMessages (incoming, numSamples);
        for (int done = 0; done < numSamples; )
        {
            const int n = jmin (blockSize, numSamples - done);
            renderChunk (out, numOut, done, n);
            done += n;
        }
    }
    const double used = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0);
    const float load = (float) (used / (numSamples / jmax (8000.0, sampleRate)));
    if (load > loadPeak.load()) loadPeak = load;
    if (load > 0.98f) ++overloads;
}

static void addPeak (std::atomic<float>& a, float v) { if (v > a.load()) a = v; }

void Engine::renderChunk (float* const* out, int numOut, int offset, int n)
{
    // MIDI de este tramo, sin los controles que la interfaz usa para sí
    chunkMidi.clear();
    {
        const SpinLock::ScopedTryLockType ml (mapLock);
        for (const auto meta : incoming)
        {
            if (meta.samplePosition < offset || meta.samplePosition >= offset + n) continue;
            const auto m = meta.getMessage();
            if (ml.isLocked() && ! mapped.empty())
            {
                const int ch = m.getChannel();
                if ((m.isNoteOnOrOff() && mapped.count (key (1, ch, m.getNoteNumber())))
                    || (m.isController() && mapped.count (key (2, ch, m.getControllerNumber())))) continue;
            }
            chunkMidi.addEvent (m, meta.samplePosition - offset);
        }
    }

    if (panicFlag.exchange (false))
    {
        panicQuiet = (int) (sampleRate * 0.03);   // las voces tardan ~10 ms en callar: sin colas de reverb ni delay
        for (auto* L : layers)
        {
            if (L->synth != nullptr) SoundFontCache::allNotesOff (L->synth, true);
            L->sustainDown = false; for (auto& x : L->noteMap) x = -1;
        }
    }

    // Metrónomo
    clickBuf.clear (0, 0, n);
    if (startRequested.exchange (false)) { transportPos = 0; nextBeatPos = 0; beatIndex = 0; }
    if (running.load())
    {
        const double beatLen = sampleRate * 60.0 / jmax (30.0f, bpm.load());
        auto* cl = clickBuf.getWritePointer (0);
        for (int i = 0; i < n; ++i)
        {
            if (transportPos >= nextBeatPos)
            {
                const int b = (int) (beatIndex % jmax (1, beatsPerBar.load()));
                clickDown = (b == 0); clickLeft = (int) (sampleRate * 0.045); clickPhase = 0; lastBeat = b;
                nextBeatPos += beatLen; ++beatIndex;
            }
            if (clickLeft > 0)
            {
                const double fq = clickDown ? 1600.0 : 1050.0;
                const float env = (float) clickLeft / (float) (sampleRate * 0.045);
                cl[i] = (float) std::sin (clickPhase) * env * env * (clickDown ? 0.9f : 0.55f);
                clickPhase += MathConstants<double>::twoPi * fq / sampleRate; --clickLeft;
            }
            transportPos += 1.0;
        }
    }

    for (auto* b : { &masterBuf, &sendABuf, &sendBBuf, &padsBuf }) b->clear (0, n);

    bool anySolo = false; for (auto* L : layers) anySolo = anySolo || L->p.solo.load();

    for (auto* L : layers)
    {
        renderLayer (*L, chunkMidi, n);
        if (L->synth == nullptr) { L->voices = 0; continue; }
        L->voices = SoundFontCache::activeVoices (L->synth);
        if (L->eqOn.load()) L->eq.process (L->work, n);
        if (L->compOn.load()) L->comp.process (L->work, n);
        const bool silenced = L->p.mute.load() || (anySolo && ! L->p.solo.load());
        L->dsp.post (L->work, n, L->p, silenced);
        addPeak (L->peak, jmax (L->work.getMagnitude (0, 0, n), L->work.getMagnitude (1, 0, n)));
        for (int c = 0; c < 2; ++c) masterBuf.addFrom (c, 0, L->work, c, 0, n);
        if (! silenced)
        {
            const float a = faderGain (L->p.sendA.load()), b = faderGain (L->p.sendB.load());
            if (a > 0.0001f) for (int c = 0; c < 2; ++c) sendABuf.addFrom (c, 0, L->work, c, 0, n, a);
            if (b > 0.0001f) for (int c = 0; c < 2; ++c) sendBBuf.addFrom (c, 0, L->work, c, 0, n, b);
        }
    }

    if (panicQuiet > 0)
    {
        sendABuf.clear (0, n); sendBBuf.clear (0, n); reverb.reset(); delay.clear();
        panicQuiet -= n;
    }

    // Reverb (FX A) y delay (FX B)
    {
        dsp::Reverb::Parameters rp; rp.roomSize = jlimit (0.0f, 1.0f, roomSize.load()); rp.damping = jlimit (0.0f, 1.0f, damping.load());
        rp.wetLevel = 1.0f; rp.dryLevel = 0.0f; rp.width = 1.0f;
        reverb.setParameters (rp);
        dsp::AudioBlock<float> blk (sendABuf.getArrayOfWritePointers(), 2, (size_t) n);
        reverb.process (dsp::ProcessContextReplacing<float> (blk));
        fxADsp.post (sendABuf, n, fxAP, fxAP.mute.load());
        delay.process (sendBBuf, n, bpm.load());
        fxBDsp.post (sendBBuf, n, fxBP, fxBP.mute.load());
        for (int c = 0; c < 2; ++c) { masterBuf.addFrom (c, 0, sendABuf, c, 0, n); masterBuf.addFrom (c, 0, sendBBuf, c, 0, n); }
    }

    // Pads atmosféricos
    pads.render (padsBuf, n);
    padsDsp.post (padsBuf, n, padsP, padsP.mute.load());
    addPeak (padsPeak, jmax (padsBuf.getMagnitude (0, 0, n), padsBuf.getMagnitude (1, 0, n)));
    for (int c = 0; c < 2; ++c) masterBuf.addFrom (c, 0, padsBuf, c, 0, n);

    // Master con limitador
    masterDsp.post (masterBuf, n, masterP, masterP.mute.load());
    const bool clickSeparate = clickOut.load() == 1 && numOut >= 4;
    const float cv = clickOn.load() ? clickVol.load() : 0.0f;
    if (! clickSeparate && cv > 0.0f && running.load())
        for (int c = 0; c < 2; ++c) masterBuf.addFrom (c, 0, clickBuf, 0, 0, n, cv);
    limiter.process (masterBuf, n);
    addPeak (masterPeakL, masterBuf.getMagnitude (0, 0, n)); addPeak (masterPeakR, masterBuf.getMagnitude (1, 0, n));

    for (int c = 0; c < jmin (2, numOut); ++c) if (out[c] != nullptr) FloatVectorOperations::copy (out[c] + offset, masterBuf.getReadPointer (c), n);
    if (numOut == 1 && out[0] != nullptr) FloatVectorOperations::add (out[0] + offset, masterBuf.getReadPointer (1), n);
    if (clickSeparate && cv > 0.0f)
        for (int c = 2; c < 4; ++c) if (out[c] != nullptr) FloatVectorOperations::copyWithMultiply (out[c] + offset, clickBuf.getReadPointer (0), cv, n);
}

//==============================================================================
// API para la interfaz
Layer* Engine::layerFromPath (const String& path, String& rest)
{
    if (! path.startsWithChar ('l') || ! CharacterFunctions::isDigit (path[1])) return nullptr;
    const int i = path.substring (1).getIntValue();
    if (! isPositiveAndBelow (i, layers.size())) return nullptr;
    rest = path.fromFirstOccurrenceOf (".", false, false);
    return layers[i];
}

static StripParams* stripFor (const String& id, StripParams& m, StripParams& a, StripParams& b, StripParams& p)
{
    if (id == "master") return &m; if (id == "fxA") return &a; if (id == "fxB") return &b; if (id == "pads") return &p;
    return nullptr;
}

bool Engine::setParam (const String& path, const var& v)
{
    const float x = (float) (double) v;
    if (path == "tr")       { transpose = jlimit (-24, 24, (int) v); return true; }
    if (path == "bpm")      { bpm = jlimit (30.0f, 300.0f, x); return true; }
    if (path == "beats")    { beatsPerBar = jlimit (1, 16, (int) v); return true; }
    if (path == "metro")    { const bool on = (bool) v; if (on && ! running.load()) startRequested = true; running = on; if (! on) lastBeat = -1; return true; }
    if (path == "clickVol") { clickVol = jlimit (0.0f, 1.5f, x); return true; }
    if (path == "clickOn")  { clickOn = (bool) v; return true; }
    if (path == "clickOut") { clickOut = jlimit (0, 1, (int) v); return true; }
    if (path == "padFade")  { pads.fadeSec = jlimit (0.2f, 12.0f, x); return true; }
    if (path == "room")     { roomSize = jlimit (0.0f, 1.0f, x); return true; }
    if (path == "damp")     { damping = jlimit (0.0f, 1.0f, x); return true; }
    if (path == "dlyDiv")   { delay.division = jlimit (0.125f, 2.0f, x); return true; }
    if (path == "dlyFb")    { delay.feedback = jlimit (0.0f, 0.9f, x); return true; }
    if (path == "resetLoad"){ overloads = 0; loadPeak = 0; return true; }

    const String id = path.upToFirstOccurrenceOf (".", false, false), k = path.fromFirstOccurrenceOf (".", false, false);
    if (auto* sp = stripFor (id, masterP, fxAP, fxBP, padsP))
    {
        if (auto* fp = sp->f (k)) { fp->store (x); return true; }
        if (auto* bp = sp->b (k)) { bp->store ((bool) v); return true; }
        return false;
    }

    String f; auto* L = layerFromPath (path, f);
    if (L == nullptr) return false;
    if (auto* fp = L->p.f (f)) { fp->store (x); return true; }
    if (auto* bp = L->p.b (f)) { bp->store ((bool) v); return true; }
    if (f == "on")     { L->on = (bool) v; return true; }
    if (f == "lo")     { L->lo = jlimit (0, 127, (int) v); return true; }
    if (f == "hi")     { L->hi = jlimit (0, 127, (int) v); return true; }
    if (f == "oct")    { L->oct = jlimit (-3, 3, (int) v); return true; }
    if (f == "semi")   { L->semi = jlimit (-12, 12, (int) v); return true; }
    if (f == "vel")    { L->velCurve = jlimit (0, 2, (int) v); return true; }
    if (f == "noSus")  { L->noSus = (bool) v; return true; }
    if (f == "midiCh") { L->midiCh = jlimit (0, 16, (int) v); return true; }
    if (f == "eqOn")   { L->eqOn = (bool) v; return true; }
    if (f == "compOn") { L->compOn = (bool) v; return true; }
    if (f.startsWith ("eq."))   return L->eq.setParam (f.substring (3), v);
    if (f.startsWith ("comp.")) return L->comp.setParam (f.substring (5), v);
    return false;
}

static var layerVar (Layer& L)
{
    auto* o = new DynamicObject();
    o->setProperty ("id", L.id);
    o->setProperty ("sf", L.sfFile); o->setProperty ("preset", L.preset); o->setProperty ("presetName", L.presetName);
    o->setProperty ("loaded", L.synth != nullptr); o->setProperty ("error", L.error);
    o->setProperty ("on", L.on.load()); o->setProperty ("lo", L.lo.load()); o->setProperty ("hi", L.hi.load());
    o->setProperty ("oct", L.oct.load()); o->setProperty ("semi", L.semi.load()); o->setProperty ("vel", L.velCurve.load());
    o->setProperty ("noSus", L.noSus.load()); o->setProperty ("midiCh", L.midiCh.load());
    o->setProperty ("strip", L.p.toVar());
    o->setProperty ("eqOn", L.eqOn.load()); o->setProperty ("eq", L.eq.toVar());
    o->setProperty ("compOn", L.compOn.load()); o->setProperty ("comp", L.comp.toVar());
    return var (o);
}

var Engine::getState()
{
    auto* o = new DynamicObject();
    o->setProperty ("tr", transpose.load()); o->setProperty ("bpm", bpm.load()); o->setProperty ("beats", beatsPerBar.load());
    o->setProperty ("metro", running.load()); o->setProperty ("clickVol", clickVol.load()); o->setProperty ("clickOn", clickOn.load());
    o->setProperty ("clickOut", clickOut.load()); o->setProperty ("room", roomSize.load()); o->setProperty ("damp", damping.load());
    o->setProperty ("dlyDiv", delay.division.load()); o->setProperty ("dlyFb", delay.feedback.load());
    o->setProperty ("master", masterP.toVar()); o->setProperty ("fxA", fxAP.toVar()); o->setProperty ("fxB", fxBP.toVar());
    o->setProperty ("padsStrip", padsP.toVar());
    Array<var> arr; for (auto* L : layers) arr.add (layerVar (*L));
    o->setProperty ("layers", arr);
    o->setProperty ("pads", pads.toVar (false));
    return var (o);
}

var Engine::toVar()
{
    var st = getState();
    if (auto* o = st.getDynamicObject())
    {
        o->removeProperty ("metro");
        auto* p = new DynamicObject();
        auto* s = pads.findSet (pads.activeSet);
        p->setProperty ("active", s != nullptr ? s->name : String()); p->setProperty ("fade", pads.fadeSec.load());
        o->setProperty ("pads", var (p));
    }
    return st;
}

void Engine::fromVar (const var& st)
{
    auto* o = st.getDynamicObject();
    if (o == nullptr) return;
    for (auto k : { "tr", "bpm", "beats", "clickVol", "clickOn", "clickOut", "room", "damp", "dlyDiv", "dlyFb" })
        if (o->hasProperty (k)) setParam (k, o->getProperty (k));
    masterP.fromVar (o->getProperty ("master")); fxAP.fromVar (o->getProperty ("fxA")); fxBP.fromVar (o->getProperty ("fxB"));
    padsP.fromVar (o->getProperty ("padsStrip"));
    if (auto* arr = o->getProperty ("layers").getArray())
        for (int i = 0; i < jmin (numLayers, arr->size()); ++i)
        {
            auto& lv = arr->getReference (i); auto& L = *layers[i];
            L.p.fromVar (lv["strip"]); L.eq.fromVar (lv["eq"]); L.comp.fromVar (lv["comp"]);
            for (auto k : { "on", "lo", "hi", "oct", "semi", "vel", "noSus", "midiCh", "eqOn", "compOn" })
                if (lv.hasProperty (k)) setParam (L.id + "." + k, lv[k]);
            const String sf = lv["sf"].toString();
            if (sf.isNotEmpty())
            {
                const String err = loadSoundFont (i, sf, (int) lv["preset"]);
                if (err.isNotEmpty()) { L.sfFile = sf; L.preset = (int) lv["preset"]; L.presetName = lv["presetName"].toString(); L.error = err; }
            }
        }
    const var pv = o->getProperty ("pads");
    padActiveName = pv["active"].toString();
    if (pv.hasProperty ("fade")) pads.fadeSec = (float) (double) pv["fade"];
}

String Engine::loadSoundFont (int index, const String& relFile, int preset)
{
    if (! isPositiveAndBelow (index, layers.size())) return String::fromUTF8 ("Capa no válida");
    const File file = soundFontDir.getChildFile (relFile);
    String err;
    tsf* fresh = fonts.acquire (file, preset, sampleRate, err);
    if (fresh == nullptr) return err;
    StringArray names = fonts.presetNames (file, err);
    auto& L = *layers[index];
    tsf* old = nullptr;
    {
        const SpinLock::ScopedLockType sl (lock);
        old = L.synth; L.synth = fresh; L.sustainDown = false;
        for (auto& x : L.noteMap) x = -1;
    }
    fonts.release (old);
    L.sfFile = relFile; L.preset = jlimit (0, jmax (0, names.size() - 1), preset);
    L.presetName = names[L.preset]; L.error = {};
    return {};
}

void Engine::clearLayer (int index)
{
    if (! isPositiveAndBelow (index, layers.size())) return;
    auto& L = *layers[index];
    tsf* old = nullptr;
    { const SpinLock::ScopedLockType sl (lock); old = L.synth; L.synth = nullptr; }
    fonts.release (old);
    L.sfFile = {}; L.preset = 0; L.presetName = {}; L.error = {};
}

var Engine::listSoundFonts()
{
    Array<var> arr;
    auto files = soundFontDir.findChildFiles (File::findFiles, false, "*.sf2;*.SF2;*.Sf2");
    files.sort();
    for (auto& f : files)
    {
        auto* o = new DynamicObject();
        o->setProperty ("file", f.getFileName()); o->setProperty ("mb", (double) f.getSize() / (1024.0 * 1024.0));
        arr.add (var (o));
    }
    return arr;
}

var Engine::soundFontPresets (const String& relFile)
{
    String err;
    const StringArray names = fonts.presetNames (soundFontDir.getChildFile (relFile), err);
    auto* o = new DynamicObject();
    o->setProperty ("presets", names); o->setProperty ("error", err);
    return var (o);
}

var Engine::getMeters()
{
    auto* o = new DynamicObject();
    Array<var> lv; for (auto* L : layers) lv.add (L->peak.exchange (0.0f));
    o->setProperty ("layers", lv);
    Array<var> vv; for (auto* L : layers) vv.add (L->voices.load());
    o->setProperty ("voices", vv);
    o->setProperty ("masterL", masterPeakL.exchange (0.0f)); o->setProperty ("masterR", masterPeakR.exchange (0.0f));
    o->setProperty ("pads", padsPeak.exchange (0.0f));
    o->setProperty ("load", loadPeak.exchange (0.0f));
    o->setProperty ("beat", lastBeat.load());
    o->setProperty ("padKey", pads.curKey);
    return var (o);
}

void Engine::uiNote (int note, int velocity)
{
    note = jlimit (0, 127, note);
    if (velocity > 0) { uiHeld.insert (note); addMidi (MidiMessage::noteOn (1, note, (uint8) jlimit (1, 127, velocity))); }
    else { uiHeld.erase (note); addMidi (MidiMessage::noteOff (1, note)); }
}

void Engine::panic()
{
    for (int n : uiHeld) addMidi (MidiMessage::noteOff (1, n));
    uiHeld.clear();
    panicFlag = true;
    pads.stop (0.08f);
}

void Engine::setMappedControls (const var& list)
{
    std::set<int> s;
    if (auto* arr = list.getArray())
        for (auto& e : *arr) s.insert (key ((int) e["type"], (int) e["ch"], (int) e["num"]));
    const SpinLock::ScopedLockType sl (mapLock);
    mapped.swap (s);
}

void Engine::tick() { pads.tick(); }

var Engine::rescanPads()
{
    String activeName = padActiveName;
    if (auto* s = pads.findSet (pads.activeSet)) activeName = s->name;
    pads.sets.clear(); pads.activeSet = -1;
    Array<var> problems;
    auto dirs = padsDir.findChildFiles (File::findDirectories, false);
    dirs.sort();
    for (auto& d : dirs)
    {
        const var r = pads.addFolder (d);
        if (r.hasProperty ("error")) continue;
        if (r["unknown"].size() > 0 || r["duplicates"].size() > 0) problems.add (r);
    }
    for (auto& s : pads.sets) if (s.name == activeName) pads.activeSet = s.id;
    if (pads.findSet (pads.activeSet) == nullptr) pads.activeSet = pads.sets.isEmpty() ? -1 : pads.sets.getReference (0).id;
    padActiveName = {};
    return problems;
}
} // namespace tev

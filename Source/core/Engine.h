// Selah Keys móvil — motor de audio: 8 capas SF2, canal por capa, reverb y delay, pads, metrónomo y MIDI.
// El núcleo no depende de la pantalla: se puede probar sin dispositivo de audio (ver tests/EngineTest.cpp).
#pragma once
#include "Strip.h"
#include "PadPlayer.h"
#include "SoundFont.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <set>

namespace tev
{
using namespace juce;

struct Layer
{
    String id; int index = 0;

    // Fuente: SoundFont (fase 1). La copia de TinySoundFont solo se cambia con el bloqueo del motor tomado.
    tsf* synth = nullptr;
    String sfFile;            // ruta relativa a la carpeta de SoundFonts
    int preset = 0; String presetName, error;

    std::atomic<bool> on { true }, noSus { false };
    std::atomic<int> lo { 0 }, hi { 127 }, oct { 0 }, semi { 0 }, velCurve { 1 }, midiCh { 0 };
    StripParams p; StripDSP dsp;
    ParamEQ eq; std::atomic<bool> eqOn { true };
    CompNode comp; std::atomic<bool> compOn { false };

    AudioBuffer<float> work; std::vector<float> scratch;
    int noteMap[128];
    bool sustainDown = false;
    std::atomic<float> peak { 0.0f };
    std::atomic<int> voices { 0 };

    Layer();
};

class Engine : public AudioIODeviceCallback,
               public MidiInputCallback
{
public:
    static constexpr int numLayers = 8;

    Engine();
    ~Engine() override;

    /** Carpetas de la biblioteca (dentro de Documentos en iPad: visibles en la app Archivos). */
    File soundFontDir, padsDir;

    // ---- Dispositivo (hilo de mensajes)
    String startDevice (const String& savedXml);
    void stopDevice();
    String deviceStateXml();
    var getDeviceInfo();
    String setDevice (int bufferSize, double sampleRate);
    void enableAllMidiInputs();
    AudioDeviceManager deviceManager;

    // ---- Núcleo (también se usa en las pruebas sin dispositivo)
    void prepare (double sampleRate, int maxBlockSize);
    void process (float* const* out, int numOut, int numSamples);
    void addMidi (const MidiMessage& m);   // cualquier hilo

    // ---- API para la interfaz (hilo de mensajes)
    bool setParam (const String& path, const var& value);
    var getState();
    var toVar();                  // para guardar
    void fromVar (const var& v);  // al abrir la app
    String loadSoundFont (int layer, const String& relFile, int preset);
    void clearLayer (int layer);
    var listSoundFonts();
    var soundFontPresets (const String& relFile);
    var getMeters();
    void popMidiForUi (Array<var>& out);
    void uiNote (int note, int velocity);
    void panic();
    void setMappedControls (const var& list);
    void tick();                  // 30 veces por segundo
    var rescanPads();

    PadPlayer pads { lock };
    int getBeat() const { return lastBeat.load(); }

private:
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int n, const AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (AudioIODevice*) override;
    void audioDeviceStopped() override;
    void handleIncomingMidiMessage (MidiInput*, const MidiMessage&) override;

    void renderChunk (float* const* out, int numOut, int offset, int n);
    void layerMidi (Layer& L, const MidiBuffer& src, int n);
    void renderLayer (Layer& L, const MidiBuffer& src, int n);
    int shapeVelocity (int v, int curve) const;
    Layer* layerFromPath (const String& path, String& rest);
    void setupDefaults();

    SpinLock lock;
    SoundFontCache fonts;
    OwnedArray<Layer> layers;
    StripParams masterP, fxAP, fxBP, padsP; StripDSP masterDsp, fxADsp, fxBDsp, padsDsp;
    LimNode limiter;
    dsp::Reverb reverb; std::atomic<float> roomSize { 0.7f }, damping { 0.4f };
    TempoDelay delay;
    AudioBuffer<float> masterBuf, sendABuf, sendBBuf, padsBuf, clickBuf;

    double sampleRate = 48000.0; int blockSize = 512; std::atomic<bool> prepared { false };
    MidiMessageCollector collector; MidiBuffer incoming, chunkMidi;

    std::atomic<int> transpose { 0 };
    std::atomic<float> bpm { 72.0f }, clickVol { 0.7f };
    std::atomic<int> beatsPerBar { 4 }, clickOut { 0 }, lastBeat { -1 };
    std::atomic<bool> running { false }, startRequested { false }, clickOn { true }, panicFlag { false };
    double transportPos = 0.0, nextBeatPos = 0.0, clickPhase = 0.0; int64 beatIndex = 0; int clickLeft = 0; bool clickDown = false; int panicQuiet = 0;
    std::atomic<float> masterPeakL { 0 }, masterPeakR { 0 }, padsPeak { 0 }, loadPeak { 0 };
    std::atomic<int> overloads { 0 };

    // Controles asignados por la interfaz (no llegan a las capas): clave = tipo<<16 | canal<<8 | número
    SpinLock mapLock; std::set<int> mapped;
    static int key (int type, int ch, int num) { return (type << 16) | (ch << 8) | num; }

    // MIDI hacia la interfaz
    SpinLock uiFifoLock; AbstractFifo uiFifo { 2048 }; std::vector<uint32> uiBuf = std::vector<uint32> (2048);
    std::set<int> uiHeld;
    std::unique_ptr<MidiDeviceListConnection> midiDevConn;
    String padActiveName;
};
} // namespace tev

// Selah Keys móvil — SoundFont SF2 con TinySoundFont.
// Cada archivo se carga una sola vez en memoria; cada capa usa una copia ligera que comparte las muestras.
#pragma once
#include <juce_core/juce_core.h>

struct tsf;

namespace tev
{
using namespace juce;

class SoundFontCache
{
public:
    ~SoundFontCache();

    /** Hilo de mensajes. Devuelve una copia lista para tocar (preset elegido, voces reservadas) o nullptr. */
    tsf* acquire (const File& file, int presetIndex, double sampleRate, String& error);
    /** Hilo de mensajes, cuando el audio ya no usa la copia. */
    void release (tsf* copy);

    /** Nombres de los presets del archivo (lo carga si hace falta). */
    StringArray presetNames (const File& file, String& error);
    /** Memoria aproximada (MB) de los archivos cargados. */
    double loadedMegabytes() const;
    /** Cierra los archivos que ninguna capa usa. */
    void purgeUnused();

    // Hilo de audio (o con el bloqueo del motor tomado)
    static void prepare (tsf* f, double sampleRate);
    static void noteOn (tsf* f, int key, int velocity);
    static void noteOff (tsf* f, int key);
    static void sustain (tsf* f, bool down);
    static void pitchWheel (tsf* f, int value14bit);
    static void allNotesOff (tsf* f, bool immediately);
    static void render (tsf* f, float* left, float* right, float* scratch, int numSamples);
    static int activeVoices (tsf* f);

    static constexpr int maxVoices = 64;

private:
    struct Entry { String path; tsf* master = nullptr; int users = 0; int64 bytes = 0; };
    Entry* load (const File& file, String& error);
    std::vector<Entry> entries;
    std::map<tsf*, String> owner;
};
} // namespace tev

#include "SoundFont.h"

#define TSF_IMPLEMENTATION
#define TSF_STATIC
#if defined(__clang__) || defined(__GNUC__)
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wshadow"
 #pragma GCC diagnostic ignored "-Wunused-parameter"
 #pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
 #pragma GCC diagnostic ignored "-Wcast-align"
 #pragma GCC diagnostic ignored "-Wdouble-promotion"
 #pragma GCC diagnostic ignored "-Wfloat-conversion"
 #pragma GCC diagnostic ignored "-Wold-style-cast"
 #pragma GCC diagnostic ignored "-Wzero-as-null-pointer-constant"
 #pragma GCC diagnostic ignored "-Wcast-qual"
 #pragma GCC diagnostic ignored "-Wmissing-field-initializers"
 #pragma GCC diagnostic ignored "-Wswitch-enum"
 #pragma GCC diagnostic ignored "-Wunused-function"
 #ifdef __clang__
  #pragma GCC diagnostic ignored "-Wshorten-64-to-32"
  #pragma GCC diagnostic ignored "-Wcomma"
  #pragma GCC diagnostic ignored "-Wunused-variable"
 #endif
#endif
#include "../../ThirdParty/tsf/tsf.h"
#if defined(__clang__) || defined(__GNUC__)
 #pragma GCC diagnostic pop
#endif

namespace tev
{
SoundFontCache::~SoundFontCache()
{
    for (auto& [copy, path] : owner) tsf_close (copy);
    owner.clear();
    for (auto& e : entries) if (e.master != nullptr) tsf_close (e.master);
    entries.clear();
}

SoundFontCache::Entry* SoundFontCache::load (const File& file, String& error)
{
    const String path = file.getFullPathName();
    for (auto& e : entries) if (e.path == path) return &e;
    if (! file.existsAsFile()) { error = "No encuentro el archivo " + file.getFileName(); return nullptr; }
    tsf* m = tsf_load_filename (path.toRawUTF8());
    if (m == nullptr) { error = "No pude leer " + file.getFileName() + String::fromUTF8 (" (¿es un SoundFont SF2 válido?)"); return nullptr; }
    if (tsf_get_presetcount (m) <= 0) { tsf_close (m); error = file.getFileName() + " no tiene sonidos (presets)."; return nullptr; }
    entries.push_back ({ path, m, 0, file.getSize() });
    return &entries.back();
}

tsf* SoundFontCache::acquire (const File& file, int presetIndex, double sampleRate, String& error)
{
    auto* e = load (file, error);
    if (e == nullptr) return nullptr;
    tsf* c = tsf_copy (e->master);
    if (c == nullptr) { error = "Sin memoria para " + file.getFileName(); return nullptr; }
    const int preset = jlimit (0, tsf_get_presetcount (c) - 1, presetIndex);
    if (! tsf_set_max_voices (c, maxVoices) || ! tsf_channel_set_presetindex (c, 0, preset))
    {
        tsf_close (c); error = "Sin memoria para " + file.getFileName(); return nullptr;
    }
    tsf_channel_set_pitchrange (c, 0, 2.0f);
    prepare (c, sampleRate);
    ++e->users;
    owner[c] = e->path;
    return c;
}

void SoundFontCache::release (tsf* copy)
{
    if (copy == nullptr) return;
    auto it = owner.find (copy);
    if (it != owner.end())
    {
        for (auto& e : entries) if (e.path == it->second) e.users = jmax (0, e.users - 1);
        owner.erase (it);
    }
    tsf_close (copy);
    purgeUnused();
}

void SoundFontCache::purgeUnused()
{
    for (auto it = entries.begin(); it != entries.end();)
    {
        if (it->users <= 0) { tsf_close (it->master); it = entries.erase (it); }
        else ++it;
    }
}

StringArray SoundFontCache::presetNames (const File& file, String& error)
{
    StringArray names;
    auto* e = load (file, error);
    if (e == nullptr) return names;
    const int n = tsf_get_presetcount (e->master);
    for (int i = 0; i < n; ++i)
    {
        const char* nm = tsf_get_presetname (e->master, i);
        names.add (nm != nullptr ? String::fromUTF8 (nm).trim() : String ("Preset " + String (i)));
    }
    if (e->users <= 0) purgeUnused();   // solo se cargó para listar
    return names;
}

double SoundFontCache::loadedMegabytes() const
{
    int64 b = 0; for (auto& e : entries) b += e.bytes;
    return (double) b / (1024.0 * 1024.0);
}

//==============================================================================
void SoundFontCache::prepare (tsf* f, double sampleRate)
{
    if (f != nullptr) tsf_set_output (f, TSF_STEREO_UNWEAVED, (int) sampleRate, 0.0f);
}
void SoundFontCache::noteOn (tsf* f, int key, int velocity) { tsf_channel_note_on (f, 0, key, (float) velocity / 127.0f); }
void SoundFontCache::noteOff (tsf* f, int key)              { tsf_channel_note_off (f, 0, key); }
void SoundFontCache::sustain (tsf* f, bool down)            { tsf_channel_set_sustain (f, 0, down ? 1 : 0); }
void SoundFontCache::pitchWheel (tsf* f, int v)             { tsf_channel_set_pitchwheel (f, 0, jlimit (0, 16383, v)); }
void SoundFontCache::allNotesOff (tsf* f, bool immediately)
{
    tsf_channel_set_sustain (f, 0, 0);
    if (immediately) tsf_channel_sounds_off_all (f, 0); else tsf_channel_note_off_all (f, 0);
}
int SoundFontCache::activeVoices (tsf* f) { return tsf_active_voice_count (f); }

void SoundFontCache::render (tsf* f, float* left, float* right, float* scratch, int n)
{
    // TSF_STEREO_UNWEAVED escribe primero todo el canal izquierdo y luego el derecho
    tsf_render_float (f, scratch, n, 0);
    std::memcpy (left, scratch, sizeof (float) * (size_t) n);
    std::memcpy (right, scratch + n, sizeof (float) * (size_t) n);
}
} // namespace tev

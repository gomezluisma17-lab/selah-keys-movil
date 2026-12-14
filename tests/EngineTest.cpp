// Prueba del motor sin pantalla ni dispositivo de audio: carga un SF2, toca notas y revisa lo que sale.
// Uso: EngineTest <carpeta con florestan-subset.sf2>
#include "../Source/core/Engine.h"

using namespace juce;
using namespace tev;

static int failures = 0;
static void check (bool ok, const String& what)
{
    std::cout << (ok ? "  ok   " : "  FALLA ") << what.toRawUTF8() << std::endl;
    if (! ok) ++failures;
}

struct Rig
{
    Engine e; double sr = 48000.0; int block = 256;
    AudioBuffer<float> out { 4, 256 };
    float lastRms = 0, peak = 0;

    // Renderiza `seconds` y devuelve el RMS de los ultimos `tail` segundos (por defecto todo)
    float render (double seconds, double tail = -1.0)
    {
        const int total = (int) (seconds * sr), from = tail < 0 ? 0 : total - (int) (tail * sr);
        double sum = 0; int count = 0; peak = 0;
        for (int done = 0; done < total; done += block)
        {
            out.clear();
            e.process (out.getArrayOfWritePointers(), 2, block);
            e.tick();
            if (done >= from)
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < block; ++i) { const float v = out.getSample (c, i); sum += v * v; ++count; peak = jmax (peak, std::abs (v)); }
        }
        return lastRms = (float) std::sqrt (sum / jmax (1, count));
    }
    void note (int n, int v) { e.addMidi (v > 0 ? MidiMessage::noteOn (1, n, (uint8) v) : MidiMessage::noteOff (1, n)); }
    void cc (int num, int v) { e.addMidi (MidiMessage::controllerEvent (1, num, v)); }
};

static void writeSineWav (const File& f, double freq, double seconds)
{
    f.getParentDirectory().createDirectory(); f.deleteFile();
    WavAudioFormat wav;
    std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), 44100.0, 2, 16, {}, 0));
    AudioBuffer<float> b (2, (int) (44100 * seconds));
    for (int i = 0; i < b.getNumSamples(); ++i) { const float s = 0.3f * (float) std::sin (MathConstants<double>::twoPi * freq * i / 44100.0); b.setSample (0, i, s); b.setSample (1, i, s); }
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

int main (int argc, char* argv[])
{
    ScopedJuceInitialiser_GUI juceInit;   // hilos de mensajes y de lectura de archivos
    const File dir (argc > 1 ? File::getCurrentWorkingDirectory().getChildFile (argv[1]) : File::getCurrentWorkingDirectory());
    const String sf = "florestan-subset.sf2";
    if (! dir.getChildFile (sf).existsAsFile()) { std::cout << "Falta " << dir.getChildFile (sf).getFullPathName() << std::endl; return 2; }

    auto tmp = File::getSpecialLocation (File::tempDirectory).getChildFile ("selah-test-" + String (Random::getSystemRandom().nextInt (999999)));
    tmp.createDirectory();

    auto rig = std::make_unique<Rig>();
    auto& R = *rig; auto& e = R.e;
    e.soundFontDir = dir; e.padsDir = tmp.getChildFile ("Pads");
    e.prepare (R.sr, R.block);

    std::cout << "Selah Keys movil — prueba del motor" << std::endl;
    check (R.render (0.3) == 0.0f, "silencio sin capas");

    const var pr = e.soundFontPresets (sf);
    check (pr["presets"].size() > 0, "lee los presets del SF2 (" + String (pr["presets"].size()) + ": " + pr["presets"][0].toString() + ")");
    check (e.loadSoundFont (0, sf, 0).isEmpty(), "carga el SF2 en la capa 1");

    R.note (60, 100); R.render (0.6);
    check (R.lastRms > 0.005f, "suena una nota (rms " + String (R.lastRms, 4) + ")");
    R.note (60, 0); R.render (4.0, 0.4);
    check (R.lastRms < 0.001f, "se apaga al soltar (rms " + String (R.lastRms, 5) + ")");

    e.setParam ("l0.lo", 72);
    R.note (60, 100); R.render (0.5);
    check (R.lastRms < 0.0005f, "la zona de la capa filtra notas fuera de rango");
    R.note (60, 0); e.setParam ("l0.lo", 0); R.render (0.2);

    e.setParam ("l0.mute", true); R.render (0.1); R.note (64, 100); R.render (0.5);
    check (R.lastRms < 0.0005f, "mute silencia la capa (rms " + String (R.lastRms, 5) + ")");
    R.note (64, 0); e.setParam ("l0.mute", false); R.render (3.0);

    R.cc (64, 127); R.note (67, 100); R.render (0.3); R.note (67, 0); R.render (1.5, 0.3);
    const float held = R.lastRms;
    R.cc (64, 0); R.render (4.0, 0.4);
    check (held > 0.002f && R.lastRms < 0.001f, "pedal de sustain sostiene y suelta (" + String (held, 4) + " -> " + String (R.lastRms, 5) + ")");

    e.setParam ("l0.noSus", true); R.cc (64, 127); R.note (67, 100); R.render (0.3); R.note (67, 0); R.render (4.0, 0.4);
    check (R.lastRms < 0.001f, "la capa puede ignorar el pedal");
    R.cc (64, 0); e.setParam ("l0.noSus", false);

    // Misma fuente en otra capa: comparte la memoria
    const double mb1 = (double) e.getDeviceInfo()["sf2MB"];
    check (e.loadSoundFont (1, sf, 0).isEmpty(), "carga el mismo SF2 en la capa 2");
    check (std::abs ((double) e.getDeviceInfo()["sf2MB"] - mb1) < 0.01, "las dos capas comparten las muestras (" + String (mb1, 2) + " MB)");

    e.setParam ("l0.vol", 0.4); e.setParam ("l1.vol", 0.4);
    R.note (60, 100); R.render (0.3); const float two = R.lastRms;
    e.setParam ("l1.on", false); R.render (0.01); R.note (60, 0); R.render (3.0);
    R.note (60, 100); R.render (0.3); const float one = R.lastRms;
    check (two > one * 1.7f, "dos capas suman (" + String (two, 4) + " vs " + String (one, 4) + ")");
    R.note (60, 0); R.render (3.0); e.setParam ("l1.on", true); e.setParam ("l0.vol", 0.8); e.setParam ("l1.vol", 0.8);

    // Panico
    R.note (48, 120); R.note (52, 120); R.render (0.2); e.panic(); R.render (0.3, 0.1);
    check (R.lastRms < 0.0005f, "panico apaga todo al instante (rms " + String (R.lastRms, 5) + ")");

    // Limitador con muchas capas y notas fuertes
    for (int i = 2; i < Engine::numLayers; ++i) e.loadSoundFont (i, sf, 0);
    for (int i = 0; i < Engine::numLayers; ++i) { e.setParam ("l" + String (i) + ".vol", 1.0); e.setParam ("l" + String (i) + ".sendA", 0.8); }
    const int chord[] = { 36, 48, 52, 55, 60, 64, 67, 72, 76, 79 };
    for (int n : chord) R.note (n, 127);
    const auto t0 = Time::getMillisecondCounterHiRes();
    R.render (5.0);
    const double ms = Time::getMillisecondCounterHiRes() - t0;
    check (R.peak <= 1.0f, "el limitador evita saturar (pico " + String (R.peak, 3) + ")");
    std::cout << "  info  8 capas x 10 notas: 5 s de audio en " << String (ms, 0) << " ms (" << String (5000.0 / ms, 1) << "x tiempo real)" << std::endl;
    for (int n : chord) R.note (n, 0);
    e.panic(); R.render (0.5);

    // Transposicion: una octava arriba suena distinto que sin transponer
    for (int i = 1; i < Engine::numLayers; ++i) e.clearLayer (i);
    e.setParam ("l0.vol", 0.8); e.setParam ("l0.sendA", 0.0);
    // Frecuencia fundamental por autocorrelación
    auto pitchOf = [&] (int note)
    {
        R.note (note, 100); R.render (0.15);
        std::vector<float> x;
        for (int b = 0; b < 24; ++b)
        {
            R.out.clear(); e.process (R.out.getArrayOfWritePointers(), 2, R.block);
            for (int i = 0; i < R.block; ++i) x.push_back (R.out.getSample (0, i));
        }
        R.note (note, 0); e.panic(); R.render (0.3);
        int best = 0; double bestC = -1;
        for (int lag = 40; lag < 1200; ++lag)
        {
            double c = 0, n1 = 0, n2 = 0;
            for (size_t i = 0; i + (size_t) lag < x.size(); ++i) { c += x[i] * x[i + (size_t) lag]; n1 += x[i] * x[i]; n2 += x[i + (size_t) lag] * x[i + (size_t) lag]; }
            c /= std::sqrt (n1 * n2) + 1e-12;
            if (c > bestC * 1.02) { bestC = c; best = lag; }   // el primer pico claro, no un múltiplo
        }
        return R.sr / jmax (1, best);
    };
    const double f0 = pitchOf (57);
    e.setParam ("tr", 12); const double f12 = pitchOf (57); e.setParam ("tr", 0);
    e.setParam ("l0.semi", 7); const double f7 = pitchOf (57); e.setParam ("l0.semi", 0);
    check (std::abs (f12 / f0 - 2.0) < 0.06, "transponer +12 sube una octava (" + String (f0, 1) + " Hz -> " + String (f12, 1) + " Hz)");
    check (std::abs (f7 / f0 - 1.4983) < 0.05, "+7 semitonos en la capa sube una quinta (" + String (f7, 1) + " Hz)");

    // Metronomo
    e.setParam ("metro", true); R.render (1.0);
    check (R.lastRms > 0.001f && e.getBeat() >= 0, "suena el metronomo");
    e.setParam ("metro", false); R.render (0.2);

    // Pads atmosfericos desde una carpeta (un audio por tonalidad)
    writeSineWav (e.padsDir.getChildFile ("Prueba").getChildFile ("Pad prueba C.wav"), 261.63, 3.0);
    writeSineWav (e.padsDir.getChildFile ("Prueba").getChildFile ("Pad prueba G.wav"), 392.0, 3.0);
    e.rescanPads();
    check (e.pads.sets.size() == 1 && e.pads.sets[0].files[0].isNotEmpty() && e.pads.sets[0].files[7].isNotEmpty(), "encuentra el set de pads y sus tonalidades");
    check (e.pads.play (0).isEmpty(), "toca el pad de Do");
    R.render (1.5, 0.5);
    check (R.lastRms > 0.01f, "suena el pad (rms " + String (R.lastRms, 4) + ")");
    e.pads.stop (0.2f); R.render (1.0, 0.3);
    check (R.lastRms < 0.0005f, "el pad se detiene con fundido");

    // Guardar y abrir el estado
    e.setParam ("l0.oct", 1); e.setParam ("l0.eq.b1.g", 3.0); e.setParam ("bpm", 84); e.setParam ("l0.compOn", true);
    const String json = JSON::toString (e.toVar());
    {
        Engine e2; e2.soundFontDir = dir; e2.padsDir = e.padsDir;
        e2.fromVar (JSON::parse (json));
        const var st = e2.getState();
        check (st["layers"][0]["sf"].toString() == sf && (bool) st["layers"][0]["loaded"], "al abrir recupera el SF2 de la capa");
        check ((int) st["layers"][0]["oct"] == 1 && std::abs ((double) st["layers"][0]["eq"][1]["g"] - 3.0) < 0.01 && (bool) st["layers"][0]["compOn"], "recupera zona, EQ y compresor");
        check (std::abs ((double) st["bpm"] - 84.0) < 0.01, "recupera el tempo");
    }
    {
        Engine e3; e3.soundFontDir = tmp; // el archivo ya no esta
        e3.fromVar (JSON::parse (json));
        const var st = e3.getState();
        check (st["layers"][0]["error"].toString().isNotEmpty() && st["layers"][0]["sf"].toString() == sf, "si falta el SF2 lo avisa sin perder la capa");
    }

    tmp.deleteRecursively();
    rig = nullptr;
    std::cout << (failures == 0 ? "OK: todas las pruebas pasaron" : "FALLARON " + String (failures) + " pruebas") << std::endl;
    return failures == 0 ? 0 : 1;
}

// Selah Keys móvil — app: ventana a pantalla completa con la interfaz web y el puente con el motor
#include <juce_gui_extra/juce_gui_extra.h>
#include "core/Brand.h"
#include "core/Engine.h"
#include "platform/Platform.h"
#include "BinaryData.h"

namespace tev
{
using namespace juce;
using Fn = WebBrowserComponent::NativeFunctionCompletion;
using Args = Array<var>;

/** Carpeta visible para el usuario: en iPad es "Archivos › En mi iPad › Selah Keys". */
static File libraryRoot()
{
   #if JUCE_IOS || JUCE_ANDROID
    return File::getSpecialLocation (File::userDocumentsDirectory);
   #else
    return File::getSpecialLocation (File::userDocumentsDirectory).getChildFile (TEV_APP_NAME);
   #endif
}

static const char* readmeText =
    "Selah Keys - biblioteca\n\n"
    "SoundFonts: copia aqui tus archivos .sf2. Cada uno aparece en la app al elegir el sonido de una capa.\n"
    "Pads: crea una carpeta por set (por ejemplo \"Calido\") con un audio por tonalidad.\n"
    "      El nombre del archivo debe decir la nota: \"Calido C.mp3\", \"Pad Sol#.mp3\", \"Warm Db.wav\"...\n";

class MainComponent : public Component, private Timer
{
public:
    MainComponent (Engine& e, ApplicationProperties& p) : engine (e), props (p)
    {
        browser = std::make_unique<WebBrowserComponent> (makeOptions());
        addAndMakeVisible (*browser);
        browser->goToURL (WebBrowserComponent::getResourceProviderRoot());
        setSize (1024, 768);
        startTimerHz (30);
    }
    ~MainComponent() override { stopTimer(); }

    void paint (Graphics& g) override { g.fillAll (Colour ((uint32) TEV_WINDOW_BG)); }
    void resized() override
    {
        auto r = getLocalBounds();
        if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay())
            r = d->safeAreaInsets.subtractedFrom (r);
        if (browser != nullptr) browser->setBounds (r);
    }

private:
    void timerCallback() override
    {
        engine.tick();
        auto* o = new DynamicObject();
        o->setProperty ("meters", engine.getMeters());
        Array<var> midi; engine.popMidiForUi (midi);
        if (! midi.isEmpty()) o->setProperty ("midi", midi);
        browser->emitEventIfBrowserIsVisible ("tick", var (o));
    }

    std::optional<WebBrowserComponent::Resource> getResource (const String& url)
    {
        const String path = url.fromFirstOccurrenceOf ("/", false, false).upToFirstOccurrenceOf ("?", false, false);
        const char* data = nullptr; int size = 0; String mime = "text/html";
        if (path.isEmpty() || path == "index.html") { data = BinaryData::index_html; size = BinaryData::index_htmlSize; }
        else if (path == "icon.svg")                 { data = BinaryData::icon_svg;   size = BinaryData::icon_svgSize; mime = "image/svg+xml"; }
        if (data == nullptr) return std::nullopt;
        std::vector<std::byte> bytes ((size_t) size);
        std::memcpy (bytes.data(), data, (size_t) size);
        return WebBrowserComponent::Resource { std::move (bytes), mime };
    }

    /** Copia a `dest` los archivos elegidos (en iPad vienen de la app Archivos, iCloud, Drive…). */
    static var copyChosen (const FileChooser& fc, const File& dest, const StringArray& exts)
    {
        Array<var> ok, bad;
        dest.createDirectory();
        for (auto& u : fc.getURLResults())
        {
            const String name = File::createLegalFileName (URL::removeEscapeChars (u.getFileName()));
            if (name.isEmpty()) continue;
            if (! exts.contains (File (name).getFileExtension().toLowerCase())) { bad.add (name); continue; }
            // En iPad, URL::createInputStream abre el archivo con el permiso temporal que da el selector
            auto in = u.createInputStream (URL::InputStreamOptions (URL::ParameterHandling::inAddress));
            const File target = dest.getChildFile (name);
            if (in == nullptr) { bad.add (name); continue; }
            target.deleteFile();
            FileOutputStream os (target);
            if (! os.openedOk() || os.writeFromInputStream (*in, -1) <= 0) { os.flush(); target.deleteFile(); bad.add (name); continue; }
            ok.add (name);
        }
        auto* o = new DynamicObject(); o->setProperty ("ok", ok); o->setProperty ("bad", bad);
        return var (o);
    }

    void choose (const String& title, std::function<void (const FileChooser&)> then)
    {
       #if JUCE_IOS
        const String filter;   // en iPad se filtra después (los .sf2 no tienen un tipo registrado)
       #else
        const String filter = "*";
       #endif
        chooser = std::make_unique<FileChooser> (title, File(), filter);
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectMultipleItems,
                              [then] (const FileChooser& fc) { then (fc); });
    }

    WebBrowserComponent::Options makeOptions()
    {
        auto opts = WebBrowserComponent::Options {}
            .withNativeIntegrationEnabled()
            .withKeepPageLoadedWhenBrowserIsHidden()
            .withResourceProvider ([this] (const String& url) { return getResource (url); })
            .withInitialisationData ("native", true)
           #if JUCE_IOS
            .withInitialisationData ("platform", "ipad")
           #elif JUCE_ANDROID
            .withInitialisationData ("platform", "android")
           #else
            .withInitialisationData ("platform", "desktop")
           #endif
            .withInitialisationData ("brand", TEV_APP_NAME)
            .withInitialisationData ("version", JUCE_APPLICATION_VERSION_STRING);

        auto fn = [&opts] (const char* name, WebBrowserComponent::NativeFunction f) { opts = opts.withNativeFunction (name, std::move (f)); };

        fn ("getState",      [this] (const Args&, Fn done) { done (engine.getState()); });
        fn ("getDeviceInfo", [this] (const Args&, Fn done)
        {
            var d = engine.getDeviceInfo();
            if (auto* o = d.getDynamicObject()) o->setProperty ("networkMidi", String (platform::networkMidiName()));
            done (d);
        });
        fn ("setDevice",     [this] (const Args& a, Fn done) { done (engine.setDevice (a.size() > 0 ? (int) a[0] : 0, a.size() > 1 ? (double) a[1] : 0.0)); });
        fn ("setParam",      [this] (const Args& a, Fn done) { done (a.size() >= 2 && engine.setParam (a[0].toString(), a[1])); });
        fn ("setParams",     [this] (const Args& a, Fn done)
        {
            int count = 0;
            if (a.size() >= 1) if (auto* o = a[0].getDynamicObject())
                for (auto& pr : o->getProperties()) count += engine.setParam (pr.name.toString(), pr.value) ? 1 : 0;
            done (count);
        });
        fn ("loadSf2",       [this] (const Args& a, Fn done) { done (a.size() >= 3 ? engine.loadSoundFont ((int) a[0], a[1].toString(), (int) a[2]) : String ("Faltan datos")); saveSoon(); });
        fn ("clearLayer",    [this] (const Args& a, Fn done) { if (a.size() >= 1) engine.clearLayer ((int) a[0]); done (true); saveSoon(); });
        fn ("listSf2",       [this] (const Args&, Fn done) { done (engine.listSoundFonts()); });
        fn ("sf2Presets",    [this] (const Args& a, Fn done) { done (engine.soundFontPresets (a.size() >= 1 ? a[0].toString() : String())); });
        fn ("deleteSf2",     [this] (const Args& a, Fn done)
        {
            const String name = a.size() >= 1 ? File::createLegalFileName (a[0].toString()) : String();
            const var st = engine.getState();
            if (auto* arr = st["layers"].getArray()) for (auto& l : *arr) if (l["sf"].toString() == name) { done (String::fromUTF8 ("Ese archivo está en uso en una capa.")); return; }
            done (name.isNotEmpty() && engine.soundFontDir.getChildFile (name).deleteFile() ? String() : String ("No pude borrarlo."));
        });
        fn ("importSf2",     [this] (const Args&, Fn done)
        {
            choose ("Importar SoundFont (.sf2)", [this, done] (const FileChooser& fc) { done (copyChosen (fc, engine.soundFontDir, { ".sf2" })); });
        });
        fn ("importPads",    [this] (const Args& a, Fn done)
        {
            const String set = File::createLegalFileName (a.size() >= 1 ? a[0].toString().trim() : String()).substring (0, 60);
            if (set.isEmpty()) { done (var()); return; }
            choose ("Audios del set " + set + " (uno por tonalidad)", [this, set, done] (const FileChooser& fc)
            {
                var r = copyChosen (fc, engine.padsDir.getChildFile (set), { ".mp3", ".wav", ".aif", ".aiff", ".m4a", ".flac", ".ogg" });
                if (auto* o = r.getDynamicObject()) o->setProperty ("problems", engine.rescanPads());
                done (r);
            });
        });
        fn ("padRescan",     [this] (const Args&, Fn done) { done (engine.rescanPads()); });
        fn ("padSelect",     [this] (const Args& a, Fn done) { done (a.size() >= 1 ? engine.pads.selectSet ((int) a[0]) : String()); saveSoon(); });
        fn ("padPlay",       [this] (const Args& a, Fn done) { done (a.size() >= 1 ? engine.pads.play ((int) a[0]) : String()); });
        fn ("padStop",       [this] (const Args& a, Fn done) { engine.pads.stop (a.size() >= 1 ? (float) (double) a[0] : engine.pads.fadeSec.load()); done (true); });
        fn ("note",          [this] (const Args& a, Fn done) { if (a.size() >= 2) engine.uiNote ((int) a[0], (int) a[1]); done (true); });
        fn ("panic",         [this] (const Args&, Fn done) { engine.panic(); done (true); });
        fn ("setMapped",     [this] (const Args& a, Fn done) { if (a.size() >= 1) engine.setMappedControls (a[0]); done (true); });
        fn ("saveUi",        [this] (const Args& a, Fn done)
        {
            if (a.size() >= 1) { props.getUserSettings()->setValue ("ui", a[0].toString()); props.saveIfNeeded(); }
            done (true);
        });
        fn ("loadUi",        [this] (const Args&, Fn done) { done (props.getUserSettings()->getValue ("ui")); });
        fn ("saveEngine",    [this] (const Args&, Fn done) { saveState(); done (true); });
        return opts;
    }

    void saveSoon() { Timer::callAfterDelay (400, [this] { saveState(); }); }

public:
    void saveState()
    {
        auto* s = props.getUserSettings();
        s->setValue ("engine", JSON::toString (engine.toVar(), true));
        s->setValue ("audioDevice", engine.deviceStateXml());
        props.saveIfNeeded();
    }

private:
    Engine& engine;
    ApplicationProperties& props;
    std::unique_ptr<WebBrowserComponent> browser;
    std::unique_ptr<FileChooser> chooser;
};

//==============================================================================
class MainWindow : public DocumentWindow
{
public:
    MainWindow (Engine& e, ApplicationProperties& p)
        : DocumentWindow (TEV_APP_NAME, Colour ((uint32) TEV_WINDOW_BG), DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new MainComponent (e, p), true);
       #if JUCE_IOS || JUCE_ANDROID
        setFullScreen (true);
       #else
        setResizable (true, true);
        centreWithSize (1024, 768);
       #endif
        setVisible (true);
    }
    void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
    MainComponent* main() { return dynamic_cast<MainComponent*> (getContentComponent()); }
};

class SelahKeysApp : public JUCEApplication
{
public:
    const String getApplicationName() override    { return TEV_APP_NAME; }
    const String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override    { return false; }

    void initialise (const String&) override
    {
        PropertiesFile::Options o;
        o.applicationName = TEV_DATA_FOLDER; o.folderName = TEV_DATA_FOLDER;
        o.filenameSuffix = ".settings"; o.osxLibrarySubFolder = "Application Support";
        props.setStorageParameters (o);

        engine = std::make_unique<Engine>();
        const File root = libraryRoot();
        engine->soundFontDir = root.getChildFile ("SoundFonts");
        engine->padsDir = root.getChildFile ("Pads");
        engine->soundFontDir.createDirectory(); engine->padsDir.createDirectory();
        if (! root.getChildFile ("Leeme.txt").existsAsFile()) root.getChildFile ("Leeme.txt").replaceWithText (readmeText);

        platform::enableNetworkMidi();
        auto* s = props.getUserSettings();
        engine->startDevice (s->getValue ("audioDevice"));
        engine->fromVar (JSON::parse (s->getValue ("engine")));
        engine->rescanPads();
        Desktop::getInstance().setScreenSaverEnabled (false);   // la pantalla no se apaga mientras tocas
        window = std::make_unique<MainWindow> (*engine, props);
    }

    void shutdown() override
    {
        save();
        window = nullptr;
        engine = nullptr;
    }

    void suspended() override { save(); }
    void resumed() override { if (engine != nullptr) engine->enableAllMidiInputs(); }
    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const String&) override {}

private:
    void save() { if (window != nullptr) if (auto* m = window->main()) m->saveState(); }
    ApplicationProperties props;
    std::unique_ptr<Engine> engine;
    std::unique_ptr<MainWindow> window;
};
} // namespace tev

START_JUCE_APPLICATION (tev::SelahKeysApp)

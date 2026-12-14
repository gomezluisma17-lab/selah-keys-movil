# Selah Keys móvil

Rack de directo para teclistas de alabanza en iPad (luego Android). Es la versión táctil de Selah Keys para Windows (repo `teclado-en-vivo`), con el mismo aspecto adaptado a pantalla horizontal.

## Fase 1 (esta versión)

- **8 capas** con sonidos **SoundFont SF2** (TinySoundFont). Si dos capas usan el mismo archivo, comparten la memoria.
- Por capa: zona del teclado (se puede tocar la nota en el V49), octava, semitonos, curva de velocidad, pedal de sustain, canal MIDI, **EQ** (graves, medios, agudos y corte de graves), **compresor**, envíos a **reverb** y **delay**, volumen, paneo, mute y solo.
- **Partes** por canción: cada parte guarda la mezcla y se cambia con un toque. Mantén pulsada una parte para guardar, renombrar, mover o borrar.
- **Pads atmosféricos** en MP3/WAV, un audio por tonalidad, con fundido.
- **Metrónomo** con Tap y salida propia (3-4) si la interfaz de audio tiene 4 salidas.
- **MIDI**: el Alesis V49 por USB y la **sesión de red MIDI** del iPad para TouchOSC por Wi-Fi.
- Limitador en el master, botón de **Pánico** y la pantalla no se apaga mientras tocas. Sigue sonando con la pantalla bloqueada.

Lo siguiente: setlist completo, Asignar MIDI y el mapa del canal 16 (fase 2); Sintetizador Selah y AUv3 (fase 3); Android (fase 4); Sonuskey (fase 5).

## Tus archivos en el iPad

Están en **Archivos › En mi iPad › Selah Keys**:

- `SoundFonts/`: tus `.sf2`. También se importan desde la app (Editor de capa › Importar desde Archivos).
- `Pads/<nombre del set>/`: un audio por tonalidad, con la nota en el nombre (`Calido C.mp3`, `Pad Sol#.mp3`, `Warm Db.wav`).

## Compilar

GitHub Actions compila en una Mac (`.github/workflows/ios.yml`) cada vez que subes cambios a `main`:

1. **Prueba del motor**: compila el motor sin pantalla, carga un SF2 y revisa que suene, que respete zonas, mute, pedal, transposición, pánico, limitador, pads y que guarde el estado.
2. **App para iPad**: genera un `.ipa` **sin firmar** en *Actions › (la ejecución) › Artifacts*.

Para instalarla en tu iPad:

- **Con cuenta gratis de Apple**: firma e instala el `.ipa` desde Windows con Sideloadly o AltStore. Dura 7 días y luego hay que repetirlo.
- **Con Apple Developer Program**: se agrega la firma y la subida a TestFlight en el workflow (se configura una vez con tus certificados como secretos del repo).

Localmente en una Mac con Xcode:

```
cmake -S . -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0
open build-ios/SelahKeysMovil.xcodeproj
```

Para probar la interfaz sin el iPad, abre `ui/index.html` en un navegador: usa un motor simulado.

## Licencias

- JUCE 8 bajo la licencia **JUCE Starter** (gratis hasta 20 000 USD de ingresos al año). Hay que aceptar el EULA de JUCE con tu cuenta en juce.com.
- TinySoundFont: MIT (`ThirdParty/tsf/LICENSE`).

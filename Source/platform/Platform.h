// Selah Keys móvil — detalles de cada sistema (iPad / Android / escritorio)
#pragma once

namespace tev::platform
{
/** iPad: activa la sesión de red MIDI (CoreMIDI) para que TouchOSC se conecte por Wi-Fi. */
void enableNetworkMidi();
/** Nombre de la sesión de red MIDI tal como la ven otros equipos (vacío si no aplica). */
const char* networkMidiName();
} // namespace tev::platform

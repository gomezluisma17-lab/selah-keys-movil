// Android y escritorio: sin sesión de red MIDI nativa (en Android, TouchOSC entrará por OSC en la fase 4).
#include "Platform.h"

namespace tev::platform
{
void enableNetworkMidi() {}
const char* networkMidiName() { return ""; }
} // namespace tev::platform

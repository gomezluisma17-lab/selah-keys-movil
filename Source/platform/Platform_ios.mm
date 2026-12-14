// iPad: sesión de red MIDI de CoreMIDI (la misma que usa TouchOSC Mk1 en "CoreMIDI → Network Session").
#import <CoreMIDI/CoreMIDI.h>
#include "Platform.h"

namespace tev::platform
{
void enableNetworkMidi()
{
    MIDINetworkSession* s = [MIDINetworkSession defaultSession];
    s.enabled = YES;
    s.connectionPolicy = MIDINetworkConnectionPolicy_Anyone;
}

const char* networkMidiName()
{
    MIDINetworkSession* s = [MIDINetworkSession defaultSession];
    return s.networkName != nil ? [s.networkName UTF8String] : "";
}
} // namespace tev::platform

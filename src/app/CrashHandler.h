#pragma once

namespace gsnative {

// Installs a minimal Win32 unhandled exception filter writing crash details
// to %LOCALAPPDATA%\GeoSearch\crash.log with zero steady-state overhead.
void install_crash_handler();

} // namespace gsnative

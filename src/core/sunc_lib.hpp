#pragma once

namespace cae::sunc {

// The sUNC surface implemented in Lua on top of the sandbox C functions.
// It adds: hookfunction / restorefunction / clonefunction / hookmetamethod /
// isexecutorclosure / getfunctionhash, the debug.* library (constants, protos,
// upvalues, stack), getgc / filtergc / getreg, firesignal / getconnections /
// replicatesignal, getloadedmodules / getrunningscripts / getscriptfromthread /
// getscriptclosure, gethiddenproperty / sethiddenproperty / isscriptable /
// setscriptable, fireclickdetector / fireproximityprompt / getcallbackvalue,
// getnamecallmethod, Drawing.new and its objects, WebSocket.connect,
// base64encode / base64decode, lz4compress / lz4decompress, request/getcustomasset,
// plus the UNC aliases (getrawmetatable, setrawmetatable, ...).
const char* bootstrap();
int length();

} // namespace cae::sunc

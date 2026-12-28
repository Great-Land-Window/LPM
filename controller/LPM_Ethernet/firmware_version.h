#pragma once
// Keep both Arduino sketches self-contained. Release builds override both
// strings via build.extra_flags. A development timestamp is not a commit ID.
#ifndef LPM_FIRMWARE_VERSION
#define LPM_FIRMWARE_VERSION "0.0.0-dev"
#endif
#ifndef LPM_FIRMWARE_BUILD
#define LPM_FIRMWARE_BUILD "local-" __DATE__ "-" __TIME__
#endif

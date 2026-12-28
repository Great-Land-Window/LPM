#pragma once
// Keep both Arduino sketches self-contained. Release builds override both
// strings via build.extra_flags. A development timestamp is not a commit ID.
#ifndef LPM_FIRMWARE_VERSION
#define LPM_FIRMWARE_VERSION "0.0.0-dev"
#endif
#ifndef LPM_FIRMWARE_BUILD
#ifdef LPM_PNEUMATIC_TEST
#define LPM_FIRMWARE_BUILD "pneumatic-test-" __DATE__ "-" __TIME__
#elif defined(LPM_ETHERNET_COMMISSIONING)
#define LPM_FIRMWARE_BUILD "mast-only-" __DATE__ "-" __TIME__
#else
#define LPM_FIRMWARE_BUILD "local-" __DATE__ "-" __TIME__
#endif
#endif

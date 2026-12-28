#pragma once
#include <stdint.h>

// Shared by the controller and HMI. Job limits are inclusive and tip to tip.
enum class LinealProfile : uint8_t { Unknown, Frame, Mullion, Sash, DoorSash };

inline int32_t minimumLinealUm(LinealProfile profile, int32_t configuredUm = 0) {
    if (configuredUm < 0) return 0;
    switch (profile) {
    case LinealProfile::Frame: return configuredUm > 400000 ? configuredUm : 400000;
    case LinealProfile::Sash: return configuredUm > 450000 ? configuredUm : 450000;
    case LinealProfile::DoorSash: return configuredUm > 500000 ? configuredUm : 500000;
    case LinealProfile::Mullion: return configuredUm;
    default: return 0;
    }
}

#pragma once
#include "../controller/LPM/lineal_length.h"
#include <math.h>

// UI-independent validation for manual entry, barcode and measured lengths.
// Request measurement explicitly. Never interpret an entered zero as unknown.
enum class LengthCheck { Accepted, MeasureFirst, Invalid, MissingMinimum, TooShort };

inline LengthCheck checkJobLengthMm(LinealProfile profile, double lengthMm,
                                    bool measureFirst, double configuredMinimumMm = 0) {
    if (!isfinite(configuredMinimumMm) || configuredMinimumMm < 0 ||
        configuredMinimumMm * 1000 > INT32_MAX || !isfinite(lengthMm) ||
        lengthMm < 0 || lengthMm * 1000 > INT32_MAX) return LengthCheck::Invalid;
    const int32_t minimumUm = minimumLinealUm(profile,
        static_cast<int32_t>(ceil(configuredMinimumMm * 1000)));
    if (!minimumUm) return LengthCheck::MissingMinimum;
    if (measureFirst) return lengthMm == 0 ? LengthCheck::MeasureFirst : LengthCheck::Invalid;
    if (lengthMm == 0) return LengthCheck::Invalid;
    return lengthMm < minimumUm / 1000.0 ? LengthCheck::TooShort : LengthCheck::Accepted;
}

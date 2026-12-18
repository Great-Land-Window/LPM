# HMI job validation

The Qt application is pending. [job_validation.h](job_validation.h) provides
a standalone C++ check for manual entry, barcode input and measurement results.
Call `checkJobLengthMm(profile, lengthMm, false)` before submitting a known
length. Only `Accepted` passes this check. For unknown stock explicitly use
`checkJobLengthMm(profile, 0, true)`. A `MeasureFirst` result requests a
measurement. Validate the returned length again in mm before machining.

The [shared policy](../controller/LPM/lineal_length.h) sets inclusive minima
of 400 mm for frame and 330 mm for sash. The optional fourth argument sets a
stricter minimum in mm and is required for mullion and door sash. Present
`TooShort`, `MissingMinimum` and `Invalid` to the operator and block submission.
The controller also checks job limits, geometry and support independently.

#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/spindle_feedback.h"
int main() {
    LowPulseCapture capture;
    uint32_t duration = 0, rpm = 0;
    capture.onEdge(true, 2);
    CHECK(!capture.takeDurationUs(duration));
    capture.onEdge(false, 0xfffffff0u);
    capture.onEdge(true, 1234);
    CHECK(capture.takeDurationUs(duration) && duration == 1250);
    CHECK(spindlePulseDurationToRpm(duration, rpm) && rpm == 12000);
    CHECK(!capture.takeDurationUs(duration));
    capture.onEdge(false, 2000);
    capture.reset();
    capture.onEdge(true, 3250);
    CHECK(!capture.takeDurationUs(duration));
    CHECK(spindle2FeedbackMvToRpm(10, rpm) && rpm == 24 && spindle2DisplayRpm(rpm) == 0);
    CHECK(spindle2DisplayRpm(99) == 0 && spindle2DisplayRpm(100) == 100);
    CHECK(spindle2FeedbackMvToRpm(5000, rpm) && rpm == 12000);
    CHECK(spindle2FeedbackMvToRpm(10000, rpm) && rpm == 24000);
    CHECK(!spindle2FeedbackMvToRpm(-1, rpm));
    CHECK(!spindle2FeedbackMvToRpm(10001, rpm));
}

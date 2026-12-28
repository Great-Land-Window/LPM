#pragma once
#include "ClearCore.h"

//~~~~~~~~~ pin definitions ~~~~~~~~~
// ClearCore local pins:
#define spindleSpeedPin CLEARCORE_PIN_IO0  // 0-20 mA out is translated to 0-10V by shunt resistor at spindle drive
#define airBurstPin CLEARCORE_PIN_IO1			 // air blast to clear dust
#define power4hubPin CLEARCORE_PIN_IO2     // switches aux power to hub through relay, to allow forcing axes to home on startup
#define EstopPin CLEARCORE_PIN_IO3         // connected to normally closed, active low circuit
#define spindleDirPin CLEARCORE_PIN_IO4    // shared among all three spindles



// spindles 1&3 are 48V BLDC ER11 spindles, and spindle 2 is a 120V ER16 spindle
// Tool 1: 3.5 mm drill bit
// Tool 2: 3/8" burr
// Tool 3: 82° countersink
#define spindle1AlarmPin CLEARCORE_PIN_DI6    // logical alarm level configured per drive
#define spindle2AlarmPin CLEARCORE_PIN_DI7    // logical alarm level configured per drive
#define spindle3AlarmPin CLEARCORE_PIN_DI8    // logical alarm level configured per drive
#define spindle1RPMPin CLEARCORE_PIN_A9        // provides feedback on actual speed, RPM=60/(N*P) where N=# poles (4), P=pulse length (s)
#define spindle2RPMPin CLEARCORE_PIN_A10       // analog 0-10V signal corresponding to 0-24000 RPM
#define spindle3RPMPin CLEARCORE_PIN_A11       // provides feedback on actual speed, RPM=60/(N*P) where N=# poles (4), P=pulse length (s)
#define manifoldPressurePin CLEARCORE_PIN_A12  // 4-20 mA across 499 ohms, nominal 2-10 V
constexpr int32_t pressureShuntOhms = 499;
uint8_t ccioBoardCount;                        // Store the number of connected CCIO-8 boards here.
uint8_t ccioPinCount;                          // Store the number of connected CCIO-8 pins here.
// first CCIO (control cabinet):
// #define eStoppedPin CLEARCORE_PIN_CCIOA0 // future momentary button (lighted?) on eStop box
#define spindle1EnPin CLEARCORE_PIN_CCIOA1
#define spindle2EnPin CLEARCORE_PIN_CCIOA2
#define spindle3EnPin CLEARCORE_PIN_CCIOA3
#define greenMastPin CLEARCORE_PIN_CCIOA4
#define yellowMastPin CLEARCORE_PIN_CCIOA5
#define redMastPin CLEARCORE_PIN_CCIOA6
#define buzzMastPin CLEARCORE_PIN_CCIOA7
// second CCIO (pneumatics):
int32_t clampPins[] = { CLEARCORE_PIN_CCIOB0, CLEARCORE_PIN_CCIOB1, CLEARCORE_PIN_CCIOB2, CLEARCORE_PIN_CCIOB3, CLEARCORE_PIN_CCIOB4, CLEARCORE_PIN_CCIOB5, CLEARCORE_PIN_CCIOB6, CLEARCORE_PIN_CCIOB7 };
// #define clamp1Pin CLEARCORE_PIN_CCIOB0
// #define clamp2Pin CLEARCORE_PIN_CCIOB1
// #define clamp3Pin CLEARCORE_PIN_CCIOB2
// #define clamp4Pin CLEARCORE_PIN_CCIOB3
// #define clamp5Pin CLEARCORE_PIN_CCIOB4
// #define clamp6Pin CLEARCORE_PIN_CCIOB5
// #define clamp7Pin CLEARCORE_PIN_CCIOB6
// #define clamp8Pin CLEARCORE_PIN_CCIOB7
// third CCIO (external laser junction box):
#define laser1Pin CLEARCORE_PIN_CCIOC0  // laser emitters
#define laser2Pin CLEARCORE_PIN_CCIOC1
#define laser3Pin CLEARCORE_PIN_CCIOC2
#define laser4Pin CLEARCORE_PIN_CCIOC3
#define beam4Pin CLEARCORE_PIN_CCIOC4  // laser detectors
#define beam3Pin CLEARCORE_PIN_CCIOC5
#define beam2Pin CLEARCORE_PIN_CCIOC6
#define beam1Pin CLEARCORE_PIN_CCIOC7
// function wrappers for readability
constexpr size_t CLAMP_COUNT = sizeof(clampPins) / sizeof(clampPins[0]);
void laser1(bool s) {
	digitalWrite(laser1Pin, s);
}
void laser2(bool s) {
	digitalWrite(laser2Pin, s);
}
void laser3(bool s) {
	digitalWrite(laser3Pin, s);
}
void laser4(bool s) {
	digitalWrite(laser4Pin, s);
}
bool beam1() {
	return digitalRead(beam1Pin);
}  // true when beam is broken (LED on)
bool beam2() {
	return digitalRead(beam2Pin);
}
bool beam3() {
	return digitalRead(beam3Pin);
}
bool beam4() {
	return digitalRead(beam4Pin);
}



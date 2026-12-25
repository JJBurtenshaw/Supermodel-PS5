/*
 * Supermodel PS5 port (Vulkan): Logitech G29 force feedback over USB
 * (PS5WheelUsb.c, after thenayr's VIVR). Called from PS5Wheel's thread only.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Finds the G29 among the console's USB devices and readies its output
// endpoint: 0, or -1 (the reason logged)
int PS5WheelUsb_Open(void);
void PS5WheelUsb_Close(void);

// Each: 0 when the wheel took the command, else a USB error or -errno.
// A constant force, -127 to 127 (0 stops it)
int PS5WheelUsb_Force(int level);
// The centring spring, 0 (off) to 100 %
int PS5WheelUsb_Spring(unsigned pct);
// The RPM lights: 0 to 5 lit
int PS5WheelUsb_Leds(unsigned count);

#ifdef __cplusplus
}
#endif

/*
 * gps_compat.h - minimal Arduino-replacement for building TinyGPSPlus
 * outside the Arduino framework (e.g. plain ESP-IDF).
 *
 * When ARDUINO is defined (Arduino core builds), the real Arduino.h
 * is used instead (see TinyGPS++.h).
 */
#ifndef GPS_COMPAT_H
#define GPS_COMPAT_H

#include <stdint.h>
#include <math.h>

#ifndef byte
typedef uint8_t byte;
#endif

#ifndef TWO_PI
#define TWO_PI 6.28318530717958647692528676655900576
#endif

static inline double radians(double x) {
  return x * 3.14159265358979323846263237823 / 180.0;
}
static inline double sq(double x) {
  return x * x;
}
static inline double degrees(double x) {
  return x * 57.2957795130823195866247385713934326;
}

/* millis() is defined by TinyGPS++.cpp itself when ARDUINO is
 * undefined (see the #if !defined(ARDUINO) block there). */
extern unsigned long millis(void);

#endif /* GPS_COMPAT_H */

// Minimal host-side stand-in for Arduino.h so ai.h can be tested on a PC.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <chrono>
typedef void *SemaphoreHandle_t;
typedef void *QueueHandle_t;
struct HostSerial { template <typename... A> void printf(const char *f, A... a) { std::printf(f, a...); } };
static HostSerial Serial;
inline uint32_t micros() { return (uint32_t)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

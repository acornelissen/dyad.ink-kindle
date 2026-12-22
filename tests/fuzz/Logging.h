#pragma once
// Stand-in for the firmware's Logging.h in the fuzz harnesses (tests/fuzz/):
// the arguments are still evaluated and checked against the format, but
// nothing is printed, so a refused request costs no I/O.
__attribute__((format(printf, 1, 2))) static inline void fuzzLog(const char*, ...) {}
#define LOG_ERR(origin, format, ...) fuzzLog(format, ##__VA_ARGS__)
#define LOG_INF(origin, format, ...) fuzzLog(format, ##__VA_ARGS__)
#define LOG_DBG(origin, format, ...) fuzzLog(format, ##__VA_ARGS__)

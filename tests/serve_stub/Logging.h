#pragma once
// Stand-in for the firmware's Logging.h in host tests of the port's servers
// (tests/kindle_serve_server_test.cpp): log lines go to stderr.
#include <cstdio>
#define LOG_ERR(origin, format, ...) std::fprintf(stderr, "[ERR] [%s] " format "\n", origin, ##__VA_ARGS__)
#define LOG_INF(origin, format, ...) std::fprintf(stderr, "[INF] [%s] " format "\n", origin, ##__VA_ARGS__)
#define LOG_DBG(origin, format, ...) ((void)0)

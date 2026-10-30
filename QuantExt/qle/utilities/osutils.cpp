/*
 Copyright (C) 2026 Quaternion Risk Management Ltd
 All rights reserved.

 This file is part of ORE, a free-software/open-source library
 for transparent pricing and risk analysis - http://opensourcerisk.org

 ORE is free software: you can redistribute it and/or modify it
 under the terms of the Modified BSD License. You should have received a
 copy of the license along with this program.
*/

#include <qle/utilities/osutils.hpp>

#if defined(_WIN32) || defined(_WIN64)
#include <windows.h>
#else
#include <ctime>
#endif

namespace QuantExt {
namespace os {

unsigned long long nanosecondsClock() {
#if defined(_WIN32) || defined(_WIN64)
    // QueryPerformanceFrequency is constant after boot; cache it once.
    static LARGE_INTEGER freq = []() {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER count;
    QueryPerformanceCounter(&count);
    // Split division to avoid 64-bit overflow before the *1e9 multiply.
    return (count.QuadPart / freq.QuadPart) * 1000000000ULL +
           (count.QuadPart % freq.QuadPart) * 1000000000ULL / freq.QuadPart;
#elif defined(__unix__) || defined(__unix) || defined(__linux__) || defined(__APPLE__)
    thread_local timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return static_cast<unsigned long long>(t.tv_nsec) +
           1000000000ULL * static_cast<unsigned long long>(t.tv_sec);
#else
    return 0;
#endif
}

} // namespace os
} // namespace QuantExt

/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
 All rights reserved.

 This file is part of ORE, a free-software/open-source library
 for transparent pricing and risk analysis - http://opensourcerisk.org

 ORE is free software: you can redistribute it and/or modify it
 under the terms of the Modified BSD License.  You should have received a
 copy of the license along with this program.
 The license is also available online at <http://opensourcerisk.org>

 This program is distributed on the basis that it will form a useful
 contribution to risk analytics and model standardisation, but WITHOUT
 ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 FITNESS FOR A PARTICULAR PURPOSE. See the license for more details.
*/

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <vector>

// Boost
#include <qle/utilities/osutils.hpp>

// Boost.Test
#define BOOST_TEST_MODULE "OREDataTestSuite"
#ifdef ORE_ENABLE_PARALLEL_UNIT_TEST_RUNNER
#include <test-suite/paralleltestrunner.hpp>
#else
#include <boost/test/included/unit_test.hpp>
#endif

using boost::unit_test::test_suite;
using boost::unit_test::framework::master_test_suite;
using namespace std;

#include <oret/util/basedatapath.hpp>
#include <oret/util/datapaths.hpp>
#include <oret/logging/log.hpp>
#include <ored/utilities/timer.hpp>
using ore::test::getBaseDataPath;
using ore::test::setupTestLogging;

#if !defined(BOOST_ALL_NO_LIB) && defined(BOOST_MSVC)
#include <ored/auto_link.hpp>
#include <ql/auto_link.hpp>
#include <qle/auto_link.hpp>
#define BOOST_LIB_NAME boost_date_time
#include <boost/config/auto_link.hpp>
#define BOOST_LIB_NAME boost_serialization
#include <boost/config/auto_link.hpp>
#endif

// Global base path variable
string basePath = "";

class OredGlobalFixture {
public:
    OredGlobalFixture() {
        int argc = master_test_suite().argc;
        char** argv = master_test_suite().argv;

        // Set up test logging
        setupTestLogging(argc, argv);

        // Set the base data path for the unit tests
        basePath = getBaseDataPath(argc, argv);
    }

    ~OredGlobalFixture() { stopTimer(); }

    // Method called in destructor to log time taken
    void stopTimer() {
        unsigned long long elapsed = QuantExt::os::nanosecondsClock() - t;
        std::ios::fmtflags f(std::cout.flags());
        std::streamsize p = std::cout.precision();
        double seconds = elapsed * 1e-9;
        int hours = int(seconds / 3600);
        seconds -= hours * 3600;
        int minutes = int(seconds / 60);
        seconds -= minutes * 60;
        cout << endl << "OREData tests completed in ";
        if (hours > 0)
            cout << hours << " h ";
        if (hours > 0 || minutes > 0)
            cout << minutes << " m ";
        cout << fixed << setprecision(0) << seconds << " s" << endl;
        std::cout.flags(f);
        std::cout.precision(p);
    }

private:
    // Timing the test run
    unsigned long long t = QuantExt::os::nanosecondsClock();
};

// Breaking change in 1.65.0
// https://www.boost.org/doc/libs/1_65_0/libs/test/doc/html/boost_test/change_log.html
// Deprecating BOOST_GLOBAL_FIXTURE in favor of BOOST_TEST_GLOBAL_FIXTURE
#if BOOST_VERSION < 106500
BOOST_GLOBAL_FIXTURE(OredGlobalFixture);
#else
BOOST_TEST_GLOBAL_FIXTURE(OredGlobalFixture);
#endif

BOOST_AUTO_TEST_CASE(testTimerNanosecondDurations) {
    ore::data::Timer timer;
    std::vector<unsigned long long> elapsedTimes;

    for (unsigned int i = 0; i < 3; ++i) {
        const unsigned long long before = QuantExt::os::nanosecondsClock();
        timer.start("repeated");
        auto elapsed = timer.stop("repeated", true);
        const unsigned long long after = QuantExt::os::nanosecondsClock();

        BOOST_REQUIRE(elapsed);
        BOOST_REQUIRE_LE(before, after);
        BOOST_CHECK_LE(*elapsed, after - before);
        elapsedTimes.push_back(*elapsed);
    }

    const unsigned long long before = QuantExt::os::nanosecondsClock();
    timer.start("without-return");
    auto noReturnedTime = timer.stop("without-return");
    const unsigned long long after = QuantExt::os::nanosecondsClock();
    BOOST_REQUIRE_LE(before, after);
    BOOST_CHECK(!noReturnedTime);

    const auto& repeatedStats = timer.stats().at("repeated");
    const unsigned long long expectedTotal =
        elapsedTimes[0] + elapsedTimes[1] + elapsedTimes[2];
    const unsigned long long expectedMin = *std::min_element(elapsedTimes.begin(), elapsedTimes.end());
    const unsigned long long expectedMax = *std::max_element(elapsedTimes.begin(), elapsedTimes.end());
    BOOST_CHECK_EQUAL(repeatedStats.count, elapsedTimes.size());
    BOOST_CHECK_EQUAL(repeatedStats.totalTime, expectedTotal);
    BOOST_CHECK_EQUAL(repeatedStats.minTime, expectedMin);
    BOOST_CHECK_EQUAL(repeatedStats.maxTime, expectedMax);

    const auto& noReturnStats = timer.stats().at("without-return");
    BOOST_CHECK_EQUAL(noReturnStats.count, 1);
    BOOST_CHECK_LE(noReturnStats.totalTime, after - before);
    BOOST_CHECK_EQUAL(noReturnStats.minTime, noReturnStats.totalTime);
    BOOST_CHECK_EQUAL(noReturnStats.maxTime, noReturnStats.totalTime);
}

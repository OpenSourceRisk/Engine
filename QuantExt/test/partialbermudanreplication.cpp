/*
 Copyright (C) 2026 AcadiaSoft, Inc.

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

#include <boost/test/unit_test.hpp>

#include <qle/cashflows/scaledcoupon.hpp>
#include <qle/instruments/partialbermudanreplication.hpp>

#include <ql/cashflows/fixedratecoupon.hpp>
#include <ql/currencies/america.hpp>
#include <ql/exercise.hpp>
#include <ql/time/calendars/nullcalendar.hpp>

using namespace QuantLib;
using namespace QuantExt;

namespace {

std::vector<Leg> testLegs() {
    std::vector<Leg> legs(2);
    const std::vector<Date> accrualDates = {
        Date(1, January, 2023), Date(1, January, 2024), Date(1, January, 2025), Date(1, January, 2026)};
    for (auto& leg : legs) {
        for (Size i = 0; i + 1 < accrualDates.size(); ++i) {
            leg.push_back(ext::make_shared<FixedRateCoupon>(
                accrualDates[i + 1], 1000.0, 0.01, Actual365Fixed(), accrualDates[i], accrualDates[i + 1]));
        }
    }
    return legs;
}

} // namespace

BOOST_AUTO_TEST_SUITE(QuantExtTestSuite)
BOOST_AUTO_TEST_SUITE(PartialBermudanReplicationTest)

BOOST_AUTO_TEST_CASE(testReplicationNotionalsAndExerciseDates) {
    const auto legs = testLegs();
    const std::vector<bool> payer = {true, false};
    const std::vector<Currency> currencies = {USDCurrency(), USDCurrency()};
    const std::vector<Real> lowerBounds = {700.0, 400.0, 0.0};
    const std::vector<Date> lowerBoundStartDates = {
        Date(1, January, 2023), Date(1, June, 2024), Date(1, January, 2025)};
    const std::vector<Date> exerciseDates = {
        Date(1, January, 2023), Date(1, January, 2024), Date(1, January, 2025)};

    const auto basket = generatePartialBermudanReplication(
        legs, payer, currencies, lowerBounds, lowerBoundStartDates, exerciseDates);

    BOOST_REQUIRE_EQUAL(basket.size(), 3);
    const std::vector<Real> expectedNotionals = {300.0, 300.0, 400.0};
    const std::vector<std::vector<Date>> expectedExerciseDates = {
        {Date(1, January, 2023), Date(1, January, 2024), Date(1, January, 2025)},
        {Date(1, January, 2024), Date(1, January, 2025)}, {Date(1, January, 2025)}};

    for (Size i = 0; i < basket.size(); ++i) {
        BOOST_REQUIRE_EQUAL(basket[i]->payer().size(), payer.size());
        BOOST_REQUIRE_EQUAL(basket[i]->currency().size(), currencies.size());
        for (Size j = 0; j < payer.size(); ++j) {
            BOOST_CHECK_EQUAL(basket[i]->payer()[j], payer[j]);
            BOOST_CHECK(basket[i]->currency()[j] == currencies[j]);
        }
        auto exercise = ext::dynamic_pointer_cast<BermudanExercise>(basket[i]->exercise());
        BOOST_REQUIRE(exercise);
        BOOST_REQUIRE_EQUAL(exercise->dates().size(), expectedExerciseDates[i].size());
        for (Size j = 0; j < exercise->dates().size(); ++j)
            BOOST_CHECK_EQUAL(exercise->dates()[j], expectedExerciseDates[i][j]);
        BOOST_REQUIRE_EQUAL(basket[i]->legs().size(), legs.size());
        for (const auto& leg : basket[i]->legs()) {
            BOOST_REQUIRE_EQUAL(leg.size(), legs.front().size());
            for (const auto& cashflow : leg) {
                auto coupon = ext::dynamic_pointer_cast<Coupon>(cashflow);
                BOOST_REQUIRE(coupon);
                BOOST_CHECK_CLOSE(coupon->nominal(), expectedNotionals[i], 1E-12);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(testReplicationUsesExplicitInitialNotional) {
    const auto legs = testLegs();
    const std::vector<bool> payer = {true, false};
    const std::vector<Currency> currencies = {USDCurrency(), USDCurrency()};
    const std::vector<Real> lowerBounds = {42665450.0, 38266950.0, 34308300.0, 30789500.0, 27270700.0, 0.0};
    const std::vector<Date> lowerBoundStartDates = {
        Date(1, July, 2024), Date(2, January, 2025), Date(1, July, 2025),
        Date(2, January, 2026), Date(1, July, 2026), Date(4, January, 2027)};
    const std::vector<Date> exerciseDates = {
        Date(27, June, 2024), Date(30, December, 2024), Date(27, June, 2025),
        Date(30, December, 2025), Date(29, June, 2026), Date(30, December, 2026),
        Date(29, June, 2027)};

    const auto basket = generatePartialBermudanReplication(
        legs, payer, currencies, lowerBounds, lowerBoundStartDates, exerciseDates, 43985000.0);

    BOOST_REQUIRE_EQUAL(basket.size(), 6);
    const std::vector<Real> expectedCouponNotionals = {30.0, 100.0, 90.0, 80.0, 80.0, 620.0};
    const std::vector<Date> expectedExerciseStarts = {
        Date(27, June, 2024), Date(30, December, 2024), Date(27, June, 2025),
        Date(30, December, 2025), Date(29, June, 2026), Date(30, December, 2026)};
    for (Size i = 0; i < basket.size(); ++i) {
        auto exercise = ext::dynamic_pointer_cast<BermudanExercise>(basket[i]->exercise());
        BOOST_REQUIRE(exercise);
        BOOST_REQUIRE_EQUAL(exercise->dates().front(), expectedExerciseStarts[i]);
        for (const auto& leg : basket[i]->legs()) {
            auto coupon = ext::dynamic_pointer_cast<Coupon>(leg.front());
            BOOST_REQUIRE(coupon);
            BOOST_CHECK_CLOSE(coupon->nominal(), expectedCouponNotionals[i], 1E-12);
        }
    }
}

BOOST_AUTO_TEST_CASE(testReplicationRejectsInvalidSchedules) {
    const auto legs = testLegs();
    const std::vector<bool> payer = {true, false};
    const std::vector<Currency> currencies = {USDCurrency(), USDCurrency()};
    const std::vector<Date> exerciseDates = {
        Date(1, January, 2023), Date(1, January, 2024), Date(1, January, 2025)};

    BOOST_CHECK_THROW(
        generatePartialBermudanReplication(
            legs, payer, currencies, {700.0, 800.0}, {Date(1, January, 2023), Date(1, January, 2024)}, exerciseDates),
        Error);
    BOOST_CHECK_THROW(
        generatePartialBermudanReplication(
            legs, payer, currencies, {700.0}, {Date(1, January, 2023), Date(1, January, 2024)}, exerciseDates),
        Error);
    BOOST_CHECK_THROW(
        generatePartialBermudanReplication(
            legs, payer, currencies, {700.0, 400.0, 0.0},
            {Date(1, January, 2023), Date(1, June, 2024), Date(1, January, 2025)}, exerciseDates, 0.0),
        Error);
}

BOOST_AUTO_TEST_SUITE_END()
BOOST_AUTO_TEST_SUITE_END()

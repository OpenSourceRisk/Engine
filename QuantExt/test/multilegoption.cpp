/*
 Copyright (C) 2017 Quaternion Risk Management Ltd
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

#include <boost/test/unit_test.hpp>
#include <test/toplevelfixture.hpp>

#include <qle/pricingengines/mcmultilegoptionengine.hpp>
#include <qle/pricingengines/mccamcallablebondengine.hpp>

#include <qle/models/crossassetmodel.hpp>
#include <qle/models/fxbsconstantparametrization.hpp>
#include <qle/pricingengines/analyticcclgmfxoptionengine.hpp>
#include <qle/pricingengines/numericlgmmultilegoptionengine.hpp>
#include <qle/instruments/rebatedexercise.hpp>

#include <ql/cashflows/fixedratecoupon.hpp>
#include <ql/cashflows/iborcoupon.hpp>
#include <ql/cashflows/simplecashflow.hpp>
#include <ql/currencies/america.hpp>
#include <ql/currencies/europe.hpp>
#include <ql/indexes/ibor/euribor.hpp>
#include <ql/instruments/swaption.hpp>
#include <ql/pricingengines/swap/discountingswapengine.hpp>
#include <ql/quotes/simplequote.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/termstructures/credit/flathazardrate.hpp>
#include <ql/time/calendars/target.hpp>
#include <ql/time/daycounters/actual360.hpp>
#include <ql/time/daycounters/thirty360.hpp>

#include <qle/utilities/osutils.hpp>
#include <sstream>

using namespace QuantLib;
using namespace QuantExt;
using namespace boost::unit_test_framework;

namespace {
struct BermudanTestData : public qle::test::TopLevelFixture {
    BermudanTestData()
        : evalDate(12, January, 2015), yts(QuantLib::ext::make_shared<FlatForward>(evalDate, 0.02, Actual365Fixed())),
          euribor6m(QuantLib::ext::make_shared<Euribor>(6 * Months, yts)), effectiveDate(TARGET().advance(evalDate, 2 * Days)),
          startDate(TARGET().advance(effectiveDate, 1 * Years)), maturityDate(TARGET().advance(startDate, 9 * Years)),
          fixedSchedule(startDate, maturityDate, 1 * Years, TARGET(), ModifiedFollowing, ModifiedFollowing,
                        DateGeneration::Forward, false),
          floatingSchedule(startDate, maturityDate, 6 * Months, TARGET(), ModifiedFollowing, ModifiedFollowing,
                           DateGeneration::Forward, false),
          underlying(
              QuantLib::ext::make_shared<VanillaSwap>(VanillaSwap(VanillaSwap::Payer, 1.0, fixedSchedule, 0.02, Thirty360(Thirty360::BondBasis),
                                                          floatingSchedule, euribor6m, 0.0, Actual360()))),
          reversion(0.03) {
        Settings::instance().evaluationDate() = evalDate;
        for (Size i = 0; i < 9; ++i) {
            exerciseDates.push_back(TARGET().advance(fixedSchedule[i], -2 * Days));
        }
        exercise = QuantLib::ext::make_shared<BermudanExercise>(exerciseDates, false);

        swaption = QuantLib::ext::make_shared<Swaption>(underlying, exercise);
        stepDates = std::vector<Date>(exerciseDates.begin(), exerciseDates.end() - 1);
        sigmas = std::vector<Real>(stepDates.size() + 1);
        for (Size i = 0; i < sigmas.size(); ++i) {
            sigmas[i] = 0.0050 + (0.0080 - 0.0050) * std::exp(-0.2 * static_cast<double>(i));
        }
        stepTimes_a = Array(stepDates.size());
        for (Size i = 0; i < stepDates.size(); ++i) {
            stepTimes_a[i] = yts->timeFromReference(stepDates[i]);
        }
        sigmas_a = Array(sigmas.begin(), sigmas.end());
        kappas_a = Array(sigmas_a.size(), reversion);
    }
    Date evalDate;
    Handle<YieldTermStructure> yts;
    QuantLib::ext::shared_ptr<IborIndex> euribor6m;
    Date effectiveDate, startDate, maturityDate;
    Schedule fixedSchedule, floatingSchedule;
    QuantLib::ext::shared_ptr<VanillaSwap> underlying;
    std::vector<Date> exerciseDates, stepDates;
    std::vector<Real> sigmas;
    QuantLib::ext::shared_ptr<Exercise> exercise;
    QuantLib::ext::shared_ptr<Swaption> swaption;
    Array stepTimes_a, sigmas_a, kappas_a;
    Real reversion;
}; // BermudanTestData

struct CashflowTestData : public qle::test::TopLevelFixture {
    CashflowTestData()
        : today(12, January, 2015), curve(QuantLib::ext::make_shared<FlatForward>(today, 0.02, Actual365Fixed())),
          model(QuantLib::ext::make_shared<CrossAssetModel>(std::vector<QuantLib::ext::shared_ptr<Parametrization>>{
              QuantLib::ext::make_shared<IrLgm1fConstantParametrization>(EURCurrency(), curve, 1E-6, 0.03)})) {
        Settings::instance().evaluationDate() = today;
        dates = {today + 180, today + 365, today + 731};
        for (const auto& d : dates)
            times.push_back(curve->timeFromReference(d));
        paths.assign(times.size(), {RandomVariable(samples, 999.0), RandomVariable(samples, 0.0)});
    }

    QuantLib::ext::shared_ptr<McMultiLegBaseEngine> engine() const {
        return QuantLib::ext::make_shared<McMultiLegBaseEngine>(model, SobolBrownianBridge, SobolBrownianBridge, 1024,
            0, 42, 42, 1, LsmBasisSystem::Monomial, SobolBrownianGenerator::Steps, SobolRsg::JoeKuoD7,
            std::vector<Handle<YieldTermStructure>>{}, dates, std::vector<Date>{}, std::vector<Size>{1});
    }

    QuantLib::ext::shared_ptr<AmcCalculator> run(const QuantLib::ext::shared_ptr<McMultiLegBaseEngine>& e) const {
        e->calculate();
        auto calculator = e->amcCalculator();
        calculator->simulatePath(times, paths, indices, indices, true);
        return calculator;
    }

    QuantLib::ext::shared_ptr<McMultiLegBaseEngine> rpaEngine(bool feePayer) const {
        auto e = engine();
        e->leg_ = {{QuantLib::ext::make_shared<SimpleCashFlow>(20.0, today + 730)}};
        e->currency_ = {EURCurrency()};
        e->payer_ = {false};
        e->rpaProtectionFee_ = {{QuantLib::ext::make_shared<SimpleCashFlow>(2.0, today + 365)}};
        e->rpaProtectionFeeCurrency_ = {EURCurrency()};
        e->rpaCreditCurve_ = Handle<DefaultProbabilityTermStructure>(
            QuantLib::ext::make_shared<FlatHazardRate>(today, 0.1, Actual365Fixed()));
        e->rpaRecoveryRate_ = Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(0.4));
        e->rpaParticipationRate_ = 0.25;
        e->rpaProtectionFeePayer_ = feePayer;
        e->rpaDiscretizationDates_ = {today, today + 365};
        return e;
    }

    QuantLib::ext::shared_ptr<McCamCallableBondBaseEngine> bondEngine(const Leg& leg) const {
        auto e = QuantLib::ext::make_shared<McCamCallableBondBaseEngine>(model, SobolBrownianBridge,
            SobolBrownianBridge, 1024, 0, 42, 42, 1, LsmBasisSystem::Monomial, SobolBrownianGenerator::Steps,
            SobolRsg::JoeKuoD7, curve, Handle<Quote>(), Handle<DefaultProbabilityTermStructure>(),
            Handle<YieldTermStructure>(), Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(0.4)), true, 0, false,
            dates, std::vector<Date>{}, std::vector<Size>{1});
        e->leg_ = leg;
        e->currency_ = EURCurrency();
        e->settlementDate_ = today;
        e->notionalAccrualCalculator_ = QuantLib::ext::make_shared<CallableBondNotionalAndAccrualCalculator>(today,
            100.0, leg, curve.currentLink());
        return e;
    }

    Date today;
    Handle<YieldTermStructure> curve;
    Handle<CrossAssetModel> model;
    std::vector<Date> dates;
    std::vector<Real> times;
    std::vector<std::vector<RandomVariable>> paths;
    const std::vector<size_t> indices{0, 1, 2};
    static constexpr Size samples = 3;
};

struct CashflowExerciseTestCalculator : public McMultiLegBaseEngine::MultiLegBaseAmcCalculator {
    explicit CashflowExerciseTestCalculator(const MultiLegBaseAmcCalculator& source)
        : MultiLegBaseAmcCalculator(source) {
        exercised_.at(1).set(0, true);
        exercised_.at(1).set(1, false);
        exercised_.at(1).set(2, true);
    }
};

struct BondCashflowExerciseTestCalculator : public McCamCallableBondBaseEngine::CallableBondAmcCalculator {
    explicit BondCashflowExerciseTestCalculator(const CallableBondAmcCalculator& source, Size callIndex = 1,
        Size putIndex = 2)
        : CallableBondAmcCalculator(source) {
        for (auto& f : exercisedCall_)
            f = Filter(3, false);
        for (auto& f : exercisedPut_)
            f = Filter(3, false);
        if (callIndex > 0)
            exercisedCall_.at(callIndex).set(0, true);
        if (putIndex > 0)
            exercisedPut_.at(putIndex).set(1, true);
    }
};

struct BondCashflowTestData : public CashflowTestData {
    BondCashflowTestData() {
        dates.back() = today + 730;
        times.back() = curve->timeFromReference(dates.back());
    }
};
} // namespace

BOOST_FIXTURE_TEST_SUITE(OreAmcTestSuite, qle::test::TopLevelFixture)

BOOST_AUTO_TEST_SUITE(AmcMultiLegOptionTest)

BOOST_FIXTURE_TEST_CASE(testRetainCashflowsFlag, BondCashflowTestData) {
    auto multileg = engine();
    multileg->leg_ = {{QuantLib::ext::make_shared<SimpleCashFlow>(100.0, today + 730)}};
    multileg->currency_ = {EURCurrency()};
    multileg->payer_ = {false};
    multileg->exercise_ = QuantLib::ext::make_shared<EuropeanExercise>(today + 365);
    multileg->calculate();

    auto bond = bondEngine({QuantLib::ext::make_shared<SimpleCashFlow>(100.0, today + 730)});
    using Data = CallableBond::CallabilityData;
    bond->callData_ = {{today + 365, Data::ExerciseType::OnThisDate, 0.8, Data::PriceType::Dirty, true}};
    bond->calculate();

    for (const auto& calculator : {multileg->amcCalculator(), bond->amcCalculator()}) {
        const auto withoutFlows = calculator->simulatePath(times, paths, indices, indices);
        BOOST_CHECK_THROW(calculator->simulateFlows(times, paths, indices), QuantLib::Error);
        const auto withFlows = calculator->simulatePath(times, paths, indices, indices, true);
        BOOST_CHECK(!calculator->simulateFlows(times, paths, indices).empty());
        BOOST_REQUIRE_EQUAL(withFlows.size(), withoutFlows.size());
        for (Size i = 0; i < withFlows.size(); ++i)
            BOOST_CHECK(close_enough_all(withFlows[i], withoutFlows[i]));
        calculator->simulatePath(times, paths, indices, indices, false);
        BOOST_CHECK_THROW(calculator->simulateFlows(times, paths, indices), QuantLib::Error);
        calculator->simulatePath(times, paths, indices, indices, true);
        BOOST_CHECK(!calculator->simulateFlows(times, paths, indices).empty());
        // Omitting the flag must also invalidate previously retained flow state.
        calculator->simulatePath(times, paths, indices, indices);
        BOOST_CHECK_THROW(calculator->simulateFlows(times, paths, indices), QuantLib::Error);
    }
}

BOOST_FIXTURE_TEST_CASE(testCallableBondCashflowAmountsAndSerialization, BondCashflowTestData) {
    for (auto& path : paths)
        path[1] = RandomVariable(std::vector<double>{-0.01, 0.0, 0.01});
    paths[1][1] = RandomVariable(std::vector<double>{-0.02, 0.005, 0.02});
    auto index = QuantLib::ext::make_shared<Euribor6M>(curve);
    auto coupon = QuantLib::ext::make_shared<IborCoupon>(today + 730, 100.0, today + 365, today + 730, 2, index);
    // The notional/accrual calculator supports fixed coupons, so use a separate fixed leg for its data.
    auto e = bondEngine({QuantLib::ext::make_shared<SimpleCashFlow>(12.0, today + 365)});
    e->leg_.push_back(coupon);
    e->creditCurve_ = Handle<DefaultProbabilityTermStructure>(
        QuantLib::ext::make_shared<FlatHazardRate>(today, 0.1, Actual365Fixed()));
    e->calculate();
    auto calculator = e->amcCalculator();
    BOOST_CHECK_THROW(calculator->simulateFlows(times, paths, indices), QuantLib::Error);
    calculator->simulatePath(times, paths, indices, indices, true);
    e.reset();
    const auto flows = calculator->simulateFlows(times, paths, indices);
    BOOST_REQUIRE_EQUAL(flows.size(), 2);
    BOOST_CHECK_EQUAL(flows[0].payDate, today + 365);
    BOOST_CHECK_EQUAL(flows[1].currency, "EUR");
    const LgmVectorised lgm(model->irlgm1f(0));
    const Real fixingTime = curve->timeFromReference(coupon->fixingDate());
    const Real alpha = (fixingTime - times[0]) / (times[1] - times[0]);
    const auto fixingState = (1.0 - alpha) * paths[0][1] + alpha * paths[1][1];
    const auto expected = lgm.fixing(index, coupon->fixingDate(), fixingTime, fixingState) *
        (coupon->nominal() * coupon->accrualPeriod());
    for (Size i = 0; i < samples; ++i) {
        BOOST_CHECK_EQUAL(flows[0].amounts[i], 12.0);
        BOOST_CHECK_CLOSE(flows[1].amounts[i], expected[i], 1E-8);
    }
    BOOST_CHECK_THROW(calculator->simulateFlows(times, paths, {0, 2}), QuantLib::Error);
    auto badPaths = paths;
    badPaths[1][1] = RandomVariable(2, 0.0);
    BOOST_CHECK_THROW(calculator->simulateFlows(times, badPaths, indices), QuantLib::Error);
    BOOST_CHECK_THROW(calculator->simulateFlows({0.1, 0.2, 0.3}, paths, indices), QuantLib::Error);
    BOOST_CHECK_THROW(calculator->simulatePath(times, paths, indices, {0}, true), QuantLib::Error);
    BOOST_CHECK_THROW(calculator->simulateFlows(times, paths, indices), QuantLib::Error);
    calculator->simulatePath(times, paths, indices, {0, 0, 1}, true);
    BOOST_CHECK_THROW(calculator->simulateFlows(times, paths, indices), QuantLib::Error);
    calculator->simulatePath(times, paths, indices, indices, true);

    std::stringstream buffer;
    auto concrete = QuantLib::ext::dynamic_pointer_cast<McCamCallableBondBaseEngine::CallableBondAmcCalculator>(
        calculator);
    {
        boost::archive::binary_oarchive archive(buffer);
        archive << concrete;
    }
    QuantLib::ext::shared_ptr<McCamCallableBondBaseEngine::CallableBondAmcCalculator> loaded;
    {
        boost::archive::binary_iarchive archive(buffer);
        archive >> loaded;
    }
    const auto npvs = loaded->simulatePath(times, paths, indices, indices);
    const auto originalNpvs = calculator->simulatePath(times, paths, indices, indices);
    BOOST_REQUIRE_EQUAL(npvs.size(), originalNpvs.size());
    for (Size i = 0; i < npvs.size(); ++i)
        for (Size j = 0; j < samples; ++j)
            BOOST_CHECK_EQUAL(npvs[i][j], originalNpvs[i][j]);
    BOOST_CHECK_THROW(loaded->simulateFlows(times, paths, indices), QuantLib::Error);
}

BOOST_FIXTURE_TEST_CASE(testCallableBondCallAndPutCashflows, BondCashflowTestData) {
    using Data = CallableBond::CallabilityData;
    for (const bool isCall : {true, false}) {
        auto e = bondEngine({QuantLib::ext::make_shared<SimpleCashFlow>(100.0, today + 730)});
        (isCall ? e->callData_ : e->putData_) = {
            {today + 365, Data::ExerciseType::OnThisDate, isCall ? 0.8 : 1.2, Data::PriceType::Dirty, true}};
        e->calculate();
        auto calculator = e->amcCalculator();
        calculator->simulatePath(times, paths, indices, indices, true);
        const auto flows = calculator->simulateFlows(times, paths, indices);
        BOOST_REQUIRE_EQUAL(flows.size(), 2);
        BOOST_CHECK_EQUAL(flows[1].payDate, today + 365);
        BOOST_CHECK_EQUAL(flows[1].currency, "EUR");
        for (Size i = 0; i < samples; ++i) {
            BOOST_CHECK_SMALL(flows[0].amounts[i], 1E-10);
            BOOST_CHECK_EQUAL(flows[1].amounts[i], isCall ? 80.0 : 120.0);
        }
    }
}

BOOST_FIXTURE_TEST_CASE(testCallableBondCashflowExerciseFiltering, BondCashflowTestData) {
    using Data = CallableBond::CallabilityData;
    for (const bool includeSameDay : {true, false}) {
        Settings::instance().includeTodaysCashFlows() = includeSameDay;
        auto coupon = QuantLib::ext::make_shared<FixedRateCoupon>(today + 730, 100.0, 0.05, Actual365Fixed(),
            today + 180, today + 730);
        auto e = bondEngine({QuantLib::ext::make_shared<SimpleCashFlow>(5.0, today + 365), coupon,
            QuantLib::ext::make_shared<SimpleCashFlow>(100.0, today + 730)});
        e->callData_ = {{today + 365, Data::ExerciseType::OnThisDate, 0.8, Data::PriceType::Clean, true}};
        e->putData_ = {{today + 500, Data::ExerciseType::OnThisDate, 1.2, Data::PriceType::Dirty, false}};
        e->calculate();
        auto calculator = e->amcCalculator();
        calculator->simulatePath(times, paths, indices, indices, true);
        BondCashflowExerciseTestCalculator mixed(
            *QuantLib::ext::dynamic_pointer_cast<McCamCallableBondBaseEngine::CallableBondAmcCalculator>(calculator));
        const auto flows = mixed.simulateFlows(times, paths, indices);
        BOOST_REQUIRE_EQUAL(flows.size(), 5);
        BOOST_CHECK_EQUAL(flows[3].payDate, today + 365);
        BOOST_CHECK_EQUAL(flows[4].payDate, today + 500);
        BOOST_CHECK_EQUAL(flows[0].amounts[0], includeSameDay ? 0.0 : 5.0);
        BOOST_CHECK_EQUAL(flows[0].amounts[1], 5.0);
        BOOST_CHECK_EQUAL(flows[1].amounts[2], coupon->amount());
        BOOST_CHECK_EQUAL(flows[2].amounts[2], 100.0);
        BOOST_CHECK_SMALL(flows[1].amounts[0], 1E-10);
        BOOST_CHECK_SMALL(flows[2].amounts[1], 1E-10);
        BOOST_CHECK_CLOSE(flows[3].amounts[0], 80.0 + 100.0 * 0.05 * 185.0 / 365.0, 1E-8);
        BOOST_CHECK_CLOSE(flows[4].amounts[1], 120.0 - 100.0 * 0.05 * 320.0 / 365.0, 1E-8);
        BOOST_CHECK_SMALL(flows[3].amounts[1], 1E-10);
        BOOST_CHECK_SMALL(flows[4].amounts[0], 1E-10);
    }
}

BOOST_FIXTURE_TEST_CASE(testCallableBondSingleRedemptionAndPutPriority, BondCashflowTestData) {
    using Data = CallableBond::CallabilityData;
    for (const bool simultaneous : {true, false}) {
        auto e = bondEngine({QuantLib::ext::make_shared<SimpleCashFlow>(100.0, today + 730)});
        e->callData_ = {{today + 365, Data::ExerciseType::OnThisDate, 0.8, Data::PriceType::Dirty, true}};
        e->putData_ = {
            {today + (simultaneous ? 365 : 500), Data::ExerciseType::OnThisDate, 1.2, Data::PriceType::Dirty, true}};
        e->calculate();
        auto calculator = e->amcCalculator();
        calculator->simulatePath(times, paths, indices, indices, true);
        const auto flows = calculator->simulateFlows(times, paths, indices);
        BOOST_REQUIRE_EQUAL(flows.size(), simultaneous ? 2 : 3);
        for (Size i = 0; i < samples; ++i) {
            BOOST_CHECK_SMALL(flows[0].amounts[i], 1E-10);
            BOOST_CHECK_EQUAL(flows[1].amounts[i], simultaneous ? 120.0 : 80.0);
            if (!simultaneous)
                BOOST_CHECK_SMALL(flows[2].amounts[i], 1E-10);
        }
    }
}

BOOST_FIXTURE_TEST_CASE(testCallableBondAmericanExerciseCashflowDates, BondCashflowTestData) {
    using Data = CallableBond::CallabilityData;
    auto e = bondEngine({QuantLib::ext::make_shared<SimpleCashFlow>(100.0, today + 730)});
    e->americanExerciseTimeStepsPerYear_ = 4;
    e->callData_ = {{today + 200, Data::ExerciseType::FromThisDateOn, 0.8, Data::PriceType::Dirty, true},
        {today + 600, Data::ExerciseType::OnThisDate, 0.8, Data::PriceType::Dirty, true}};
    e->calculate();
    auto calculator = e->amcCalculator();
    calculator->simulatePath(times, paths, indices, indices, true);
    BondCashflowExerciseTestCalculator
        secondExercise(*QuantLib::ext::dynamic_pointer_cast<McCamCallableBondBaseEngine::CallableBondAmcCalculator>(
                           calculator),
            2, 0);
    const auto flows = secondExercise.simulateFlows(times, paths, indices);
    std::map<Real, QuantLib::ext::shared_ptr<Data>> calls, puts;
    std::set<Real> exerciseTimes;
    e->generateExerciseDates(calls, puts, exerciseTimes);
    BOOST_REQUIRE_GT(exerciseTimes.size(), 2);
    BOOST_REQUIRE_EQUAL(flows.size(), 1 + exerciseTimes.size());
    const Real exerciseTime = *std::next(exerciseTimes.begin());
    BOOST_CHECK_GT(flows[2].payDate, today + 200);
    BOOST_CHECK_LT(flows[2].payDate, today + 600);
    BOOST_CHECK_SMALL(curve->timeFromReference(flows[2].payDate) - exerciseTime, 0.5 / 365.0 + 1E-10);
    BOOST_CHECK_EQUAL(flows[0].amounts[0], 0.0);
    BOOST_CHECK_EQUAL(flows[0].amounts[1], 100.0);
    BOOST_CHECK_EQUAL(flows[2].amounts[0], 80.0);
    for (Size i = 1; i < flows.size(); ++i)
        if (i != 2)
            BOOST_CHECK_SMALL(flows[i].amounts[0], 1E-10);
}

BOOST_FIXTURE_TEST_CASE(testCashflowAmountsAndSerialization, CashflowTestData) {
    for (auto& path : paths)
        path[1] = RandomVariable(std::vector<double>{-0.01, 0.0, 0.01});
    auto e = engine();
    auto index = QuantLib::ext::make_shared<Euribor6M>(curve);
    auto coupon = QuantLib::ext::make_shared<IborCoupon>(today + 730, 100.0, today + 365, today + 730, 2, index);
    e->leg_ = {{QuantLib::ext::make_shared<SimpleCashFlow>(12.0, today + 365)}, {coupon}};
    e->currency_ = {EURCurrency(), EURCurrency()};
    e->payer_ = {true, false};
    auto calculator = run(e);
    e.reset();
    const auto flows = calculator->simulateFlows(times, paths, indices);
    BOOST_REQUIRE_EQUAL(flows.size(), 2);
    BOOST_CHECK_EQUAL(flows[0].payDate, today + 365);
    BOOST_CHECK_EQUAL(flows[0].currency, "EUR");
    const LgmVectorised lgm(model->irlgm1f(0));
    const Real fixingTime = curve->timeFromReference(coupon->fixingDate());
    const auto expected = lgm.fixing(index, coupon->fixingDate(), fixingTime, paths[0][1]) *
        (coupon->nominal() * coupon->accrualPeriod());
    for (Size i = 0; i < samples; ++i) {
        BOOST_CHECK_EQUAL(flows[0].amounts[i], -12.0);
        BOOST_CHECK_CLOSE(flows[1].amounts[i], expected[i], 1E-8);
    }
    BOOST_CHECK_THROW(calculator->simulateFlows(times, paths, {0, 2}), QuantLib::Error);
    calculator->simulatePath(times, paths, indices, {0, 0, 1}, true);
    BOOST_CHECK_THROW(calculator->simulateFlows(times, paths, indices), QuantLib::Error);
    calculator->simulatePath(times, paths, indices, indices, true);

    std::stringstream buffer;
    auto concrete = QuantLib::ext::dynamic_pointer_cast<McMultiLegBaseEngine::MultiLegBaseAmcCalculator>(calculator);
    {
        boost::archive::binary_oarchive archive(buffer);
        archive << concrete;
    }
    QuantLib::ext::shared_ptr<McMultiLegBaseEngine::MultiLegBaseAmcCalculator> loaded;
    {
        boost::archive::binary_iarchive archive(buffer);
        archive >> loaded;
    }
    const auto npvs = loaded->simulatePath(times, paths, indices, indices);
    BOOST_REQUIRE_EQUAL(npvs.size(), indices.size() + 1);
    const auto originalNpvs = calculator->simulatePath(times, paths, indices, indices);
    for (Size i = 0; i < npvs.size(); ++i)
        for (Size j = 0; j < samples; ++j)
            BOOST_CHECK_EQUAL(npvs[i][j], originalNpvs[i][j]);
    BOOST_CHECK_THROW(loaded->simulateFlows(times, paths, indices), QuantLib::Error);
}

BOOST_FIXTURE_TEST_CASE(testPhysicalAndCallableCashflows, CashflowTestData) {
    for (const bool naked : {true, false}) {
        for (const bool isLong : {true, false}) {
            auto e = engine();
            // The first coupon has started accruing before exercise and must not be exercised into.
            e->leg_ = {{QuantLib::ext::make_shared<FixedRateCoupon>(today + 400, 100.0, 0.05, Actual365Fixed(),
                            today + 180, today + 400),
                QuantLib::ext::make_shared<SimpleCashFlow>(naked || !isLong ? 20.0 : -20.0, today + 730)}};
            e->currency_ = {EURCurrency()};
            e->payer_ = {false};
            e->nakedOption_ = naked;
            e->exerciseLong_ = isLong;
            e->exercise_ = QuantLib::ext::make_shared<EuropeanExercise>(today + 365);
            auto calculator = run(e);
            const auto flows = calculator->simulateFlows(times, paths, indices);
            BOOST_REQUIRE_EQUAL(flows.size(), 2);
            for (Size i = 0; i < samples; ++i) {
                BOOST_CHECK_CLOSE(flows[0].amounts[i], naked ? 0.0 : e->leg_[0][0]->amount(), 1E-8);
                const Real expected = naked ? (isLong ? 20.0 : -20.0) : (isLong ? -20.0 : 0.0);
                BOOST_CHECK_SMALL(flows[1].amounts[i] - expected, 1E-8);
            }
        }
    }
}

BOOST_FIXTURE_TEST_CASE(testCashSettlementAndRebateFlows, CashflowTestData) {
    auto e = engine();
    e->leg_ = {{QuantLib::ext::make_shared<SimpleCashFlow>(20.0, today + 730)}};
    e->currency_ = {EURCurrency()};
    e->payer_ = {false};
    e->exercise_ = QuantLib::ext::make_shared<RebatedExercise>(EuropeanExercise(today + 365), 3.0);
    e->optionSettlement_ = Settlement::Cash;
    e->cashSettlementDates_ = {today + 400};
    auto calculator = run(e);
    const auto flows = calculator->simulateFlows(times, paths, indices);
    BOOST_REQUIRE_EQUAL(flows.size(), 2);
    BOOST_CHECK_EQUAL(flows[0].payDate, today + 400);
    BOOST_CHECK_EQUAL(flows[1].payDate, today + 365);
    for (Size i = 0; i < samples; ++i) {
        BOOST_CHECK_CLOSE(flows[0].amounts[i], 20.0 * curve->discount(today + 730) / curve->discount(today + 400),
            0.01);
        BOOST_CHECK_EQUAL(flows[1].amounts[i], 3.0);
    }
}

BOOST_FIXTURE_TEST_CASE(testRpaCashflows, CashflowTestData) {
    for (const bool feePayer : {true, false}) {
        auto e = rpaEngine(feePayer);
        auto calculator = run(e);
        const auto flows = calculator->simulateFlows(times, paths, indices);
        BOOST_REQUIRE_EQUAL(flows.size(), 2);
        const Real sign = feePayer ? 1.0 : -1.0;
        for (Size i = 0; i < samples; ++i) {
            BOOST_CHECK_CLOSE(flows[0].amounts[i], -sign * 2.0 * std::exp(-0.1), 1E-8);
            BOOST_CHECK_CLOSE(flows[1].amounts[i],
                sign * 20.0 * curve->discount(today + 730) / curve->discount(today + 365) * 0.25 * 0.6 *
                    (1.0 - std::exp(-0.1)),
                0.01);
        }
    }
}

BOOST_FIXTURE_TEST_CASE(testExpiredExerciseCashSettlementDates, CashflowTestData) {
    auto e = engine();
    e->leg_ = {{QuantLib::ext::make_shared<SimpleCashFlow>(20.0, today + 730)}};
    e->currency_ = {EURCurrency()};
    e->payer_ = {false};
    e->exercise_ = QuantLib::ext::make_shared<BermudanExercise>(std::vector<Date>{today - 30, today + 365});
    e->optionSettlement_ = Settlement::Cash;
    e->cashSettlementDates_ = {today - 10, today + 400};
    const auto calculator = run(e);
    const auto flows = calculator->simulateFlows(times, paths, indices);
    BOOST_REQUIRE_EQUAL(flows.size(), 1);
    BOOST_CHECK_EQUAL(flows[0].payDate, today + 400);
    for (Size i = 0; i < samples; ++i)
        BOOST_CHECK_CLOSE(flows[0].amounts[i], 20.0 * curve->discount(today + 730) / curve->discount(today + 400),
            0.01);
}

BOOST_FIXTURE_TEST_CASE(testRpaExerciseCashflows, CashflowTestData) {
    for (const bool naked : {true, false}) {
        auto e = rpaEngine(true);
        e->nakedOption_ = naked;
        e->exercise_ = QuantLib::ext::make_shared<EuropeanExercise>(today + 180);
        auto original = QuantLib::ext::dynamic_pointer_cast<McMultiLegBaseEngine::MultiLegBaseAmcCalculator>(run(e));
        CashflowExerciseTestCalculator calculator(*original);
        const auto flows = calculator.simulateFlows(times, paths, indices);
        BOOST_REQUIRE_EQUAL(flows.size(), 2);
        const Real protection = 20.0 * curve->discount(today + 730) / curve->discount(today + 365) * 0.25 * 0.6 *
            (1.0 - std::exp(-0.1));
        for (Size i = 0; i < samples; ++i) {
            const bool exercised = i != 1;
            BOOST_CHECK_CLOSE(flows[0].amounts[i], !naked && exercised ? 0.0 : -2.0 * std::exp(-0.1), 1E-8);
            BOOST_CHECK_CLOSE(flows[1].amounts[i], exercised == naked ? protection : 0.0, 0.01);
        }
    }
}

BOOST_FIXTURE_TEST_CASE(testPaymentCurrencies, CashflowTestData) {
    Handle<Quote> fxSpot(QuantLib::ext::make_shared<SimpleQuote>(0.9));
    Handle<CrossAssetModel> twoCurrencyModel(QuantLib::ext::make_shared<CrossAssetModel>(
        std::vector<QuantLib::ext::shared_ptr<Parametrization>>{QuantLib::ext::make_shared<
                                                                    IrLgm1fConstantParametrization>(EURCurrency(),
                                                                    curve, 0.01, 0.03),
            QuantLib::ext::make_shared<IrLgm1fConstantParametrization>(USDCurrency(), curve, 0.01, 0.03),
            QuantLib::ext::make_shared<FxBsConstantParametrization>(USDCurrency(), fxSpot, 0.15)}));
    auto e = QuantLib::ext::make_shared<McMultiLegBaseEngine>(twoCurrencyModel, SobolBrownianBridge,
        SobolBrownianBridge, 1024, 0, 42, 42, 1, LsmBasisSystem::Monomial, SobolBrownianGenerator::Steps,
        SobolRsg::JoeKuoD7, std::vector<Handle<YieldTermStructure>>{}, dates, std::vector<Date>{},
        std::vector<Size>{2, 0, 1});
    e->leg_ = {{QuantLib::ext::make_shared<SimpleCashFlow>(12.0, today + 365)},
        {QuantLib::ext::make_shared<SimpleCashFlow>(15.0, today + 730)}};
    e->currency_ = {EURCurrency(), USDCurrency()};
    e->payer_ = {true, false};
    paths.assign(times.size(),
        {RandomVariable(samples, 0.0), RandomVariable(samples, std::log(0.9)), RandomVariable(samples, 0.0)});
    const auto calculator = run(e);
    const auto flows = calculator->simulateFlows(times, paths, indices);
    BOOST_REQUIRE_EQUAL(flows.size(), 2);
    BOOST_CHECK_EQUAL(flows[0].currency, "EUR");
    BOOST_CHECK_EQUAL(flows[1].currency, "USD");
    for (Size i = 0; i < samples; ++i) {
        BOOST_CHECK_EQUAL(flows[0].amounts[i], -12.0);
        BOOST_CHECK_EQUAL(flows[1].amounts[i], 15.0);
    }
}

BOOST_FIXTURE_TEST_CASE(testBermudanSwaption, BermudanTestData) {

    BOOST_TEST_MESSAGE("Testing pricing of bermudan swaption as multi leg option vs numeric swaption engine");

    auto multiLegOption = QuantLib::ext::make_shared<MultiLegOption>(std::vector<Leg>{underlying->leg(0),
                                                                         underlying->leg(1)},
        std::vector<bool>{true, false}, std::vector<Currency>{EURCurrency(), EURCurrency()}, exercise);

    auto lgm_p = QuantLib::ext::make_shared<IrLgm1fPiecewiseConstantHullWhiteAdaptor>(EURCurrency(), yts, stepTimes_a,
        sigmas_a, stepTimes_a, kappas_a);

    auto xasset = Handle<CrossAssetModel>(
        QuantLib::ext::make_shared<CrossAssetModel>(std::vector<QuantLib::ext::shared_ptr<Parametrization>>{lgm_p}));
    auto lgm = QuantLib::Handle<LinearGaussMarkovModel>(QuantLib::ext::make_shared<LinearGaussMarkovModel>(lgm_p));

    auto swaptionEngineLgm = QuantLib::ext::make_shared<NumericLgmSwaptionEngine>(lgm, 7.0, 16, 7.0, 32);
    auto swapEngine = QuantLib::ext::make_shared<DiscountingSwapEngine>(yts);

    auto mcMultiLegOptionEngine = QuantLib::ext::make_shared<McMultiLegOptionEngine>(xasset, SobolBrownianBridge,
        SobolBrownianBridge, 25000, 0, 42, 42, 4, LsmBasisSystem::Monomial);

    underlying->setPricingEngine(swapEngine);
    swaption->setPricingEngine(swaptionEngineLgm);
    Real npvUnd0 = underlying->NPV();
    Real npv0 = swaption->NPV();
    BOOST_TEST_MESSAGE("npv (numeric lgm swaption engine): underlying = " << npvUnd0 << ", option = " << npv0);

    unsigned long long timer = QuantExt::os::nanosecondsClock();
    multiLegOption->setPricingEngine(mcMultiLegOptionEngine);
    Real npvUnd1 = multiLegOption->result<Real>("underlyingNpv");
    Real npv1 = multiLegOption->NPV();
    timer = QuantExt::os::nanosecondsClock() - timer;
    BOOST_TEST_MESSAGE("npv (multi leg option engine)    : underlying = "
        << npvUnd1 << ", option = " << npv1 << ", timing " << timer * 1e-6 << " ms");

    BOOST_CHECK_SMALL(std::abs(npvUnd0 - npvUnd1), 1.0E-4);
    BOOST_CHECK_SMALL(std::abs(npv0 - npv1), 1.0E-4);

} // testBermudanSwaption

BOOST_AUTO_TEST_CASE(testFxOption) {

    BOOST_TEST_MESSAGE("Testing pricing of fx option as multi leg option vs analytic engine");

    SavedSettings backup;
    Date refDate(12, January, 2015);
    Settings::instance().evaluationDate() = refDate;

    auto yts_eur = Handle<YieldTermStructure>(QuantLib::ext::make_shared<FlatForward>(refDate, 0.02, Actual365Fixed()));
    auto yts_usd = Handle<YieldTermStructure>(QuantLib::ext::make_shared<FlatForward>(refDate, 0.03, Actual365Fixed()));

    auto lgm_eur_p = QuantLib::ext::make_shared<IrLgm1fConstantParametrization>(EURCurrency(), yts_eur, 0.01, 0.01);
    auto lgm_usd_p = QuantLib::ext::make_shared<IrLgm1fConstantParametrization>(USDCurrency(), yts_usd, 0.01, 0.01);

    Handle<Quote> fxspot(QuantLib::ext::make_shared<SimpleQuote>(0.9));

    auto fx_p = QuantLib::ext::make_shared<FxBsConstantParametrization>(USDCurrency(), fxspot, 0.15);

    Matrix corr(3, 3);
    // clang-format off
    corr[0][0] = 1.0; corr[0][1] = 0.2; corr[0][2] = 0.5;
    corr[1][0] = 0.2; corr[1][1] = 1.0; corr[1][2] = 0.4;
    corr[2][0] = 0.5; corr[2][1] = 0.4; corr[2][2] = 1.0;
    // clang-format on

    auto xasset = Handle<CrossAssetModel>(QuantLib::ext::make_shared<CrossAssetModel>(
        std::vector<QuantLib::ext::shared_ptr<Parametrization>>{lgm_eur_p, lgm_usd_p, fx_p}, corr));

    Date exDate(12, January, 2020);
    auto exercise = QuantLib::ext::make_shared<EuropeanExercise>(exDate);
    auto fxOption =
        QuantLib::ext::make_shared<VanillaOption>(QuantLib::ext::make_shared<PlainVanillaPayoff>(Option::Call, 0.8), exercise);

    Leg usdFlow, eurFlow;
    usdFlow.push_back(QuantLib::ext::make_shared<SimpleCashFlow>(1.0, exDate + 1));
    eurFlow.push_back(QuantLib::ext::make_shared<SimpleCashFlow>(-0.8, exDate + 1));

    auto multiLegOption =
        QuantLib::ext::make_shared<MultiLegOption>(std::vector<Leg>{eurFlow, usdFlow}, std::vector<bool>{false, false},
                                           std::vector<Currency>{EURCurrency(), USDCurrency()}, exercise);

    auto analyticFxOptionEngine = QuantLib::ext::make_shared<AnalyticCcLgmFxOptionEngine>(xasset, 0);
    fxOption->setPricingEngine(analyticFxOptionEngine);
    Real npv0 = fxOption->NPV();
    BOOST_TEST_MESSAGE("npv (analytic cclgm fx option engine): " << npv0);

    // for european options there is no traning phase actually
    auto mcMultiLegOptionEngine = QuantLib::ext::make_shared<McMultiLegOptionEngine>(
        xasset, SobolBrownianBridge, SobolBrownianBridge, 25000, 0, 42, 42, 4, LsmBasisSystem::Monomial);

    multiLegOption->setPricingEngine(mcMultiLegOptionEngine);
    unsigned long long timer = QuantExt::os::nanosecondsClock();
    Real npv1 = multiLegOption->NPV();
    timer = QuantExt::os::nanosecondsClock() - timer;
    BOOST_TEST_MESSAGE("npv (multi leg option engine)        : " << npv1 << ", timing " << timer * 1e-6
                                                                 << " ms");

    BOOST_CHECK_SMALL(std::abs(npv1 - npv0), 1.0E-4);

} // testFxOption

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()

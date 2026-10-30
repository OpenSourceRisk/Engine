/*
 Copyright (C) 2019 Quaternion Risk Management Ltd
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

/*
  References:
  - Iain Clark, Commodity Option Pricing, section 2.7
  - Pal Nicolai Henriksen: LOGNORMAL MOMENT MATCHING AND PRICING OF BASKET OPTIONS
    https://pdfs.semanticscholar.org/16ed/c0e804379e22ff36dcbab7e9bb06519faa43.pdf
    This paper shows that the moment matching works well when forward correlation
    is high and forward vols have similar levels, but even then distributions
    deviate in the tails causing discrepancies in options that are deep in or
    out of the money.
*/

#include <ored/utilities/toplevelfixture.hpp>
#include <boost/test/unit_test.hpp>
#include <qle/utilities/osutils.hpp>
#include <ql/currencies/america.hpp>
#include <ql/exercise.hpp>
#include <ql/math/interpolations/linearinterpolation.hpp>
#include <ql/termstructures/volatility/equityfx/blackconstantvol.hpp>
#include <ql/termstructures/volatility/equityfx/blackvoltermstructure.hpp>
#include <set>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/time/calendars/unitedstates.hpp>
#include <qle/instruments/commodityapo.hpp>
#include <qle/pricingengines/commodityapoengine.hpp>
#include <qle/termstructures/pricecurve.hpp>

using namespace QuantLib;
using namespace QuantExt;

using boost::unit_test_framework::test_suite;

typedef struct {
    Real strikePrice;
    QuantLib::Option::Type optionType;
} ApoTestCase;

BOOST_FIXTURE_TEST_SUITE(OREPlusCommodityTestSuite, ore::data::TopLevelFixture)

namespace {
class RecordingSkewedVol : public QuantLib::BlackVolatilityTermStructure {
public:
    RecordingSkewedVol(const Date& ref, const Calendar& cal, const DayCounter& dc)
        : BlackVolatilityTermStructure(ref, cal, Following, dc) {}
    Date maxDate() const override { return Date::maxDate(); }
    Real minStrike() const override { return 0.0; }
    Real maxStrike() const override { return QL_MAX_REAL; }
    mutable std::set<Real> strikes;

protected:
    Volatility blackVolImpl(Time, Real strike) const override {
        strikes.insert(strike);
        return 0.2 + 0.005 * std::abs(strike - 95.0);
    }
};
} // namespace

BOOST_AUTO_TEST_SUITE(CommodityApoTest)

BOOST_AUTO_TEST_CASE(testCommodityAPO) {

    BOOST_TEST_MESSAGE("Testing Commodity APO Analytical Approximation vs MC Pricing");

    SavedSettings backup;

    Date today(5, Feb, 2019);
    Settings::instance().evaluationDate() = today;
    Calendar cal = UnitedStates(UnitedStates::Settlement);

    // Market - flat price curve
    std::vector<Date> dates = {today + 1 * Years, today + 5 * Years, today + 10 * Years};
    std::vector<Real> prices = {100.0, 100.0, 100.0};
    DayCounter dc = Actual365Fixed();
    Handle<QuantExt::PriceTermStructure> priceCurve(
        QuantLib::ext::make_shared<InterpolatedPriceCurve<Linear>>(today, dates, prices, dc, USDCurrency()));
    priceCurve->enableExtrapolation();

    // Market - flat discount curve
    Handle<Quote> rateQuote(QuantLib::ext::make_shared<SimpleQuote>(0.01));
    Handle<YieldTermStructure> discountCurve(QuantLib::ext::make_shared<FlatForward>(today, rateQuote, dc, Compounded, Annual));

    // Market - flat volatility structure
    Handle<QuantLib::BlackVolTermStructure> vol(QuantLib::ext::make_shared<QuantLib::BlackConstantVol>(today, cal, 0.3, dc));

    // Analytical engine
    Real beta = 0.0;
    QuantLib::ext::shared_ptr<PricingEngine> analyticalEngine =
        QuantLib::ext::make_shared<CommodityAveragePriceOptionAnalyticalEngine>(discountCurve, vol, beta);

    // Monte Carlo engine
    Size samples = 10000;
    QuantLib::ext::shared_ptr<PricingEngine> mcEngine =
        QuantLib::ext::make_shared<CommodityAveragePriceOptionMonteCarloEngine>(discountCurve, vol, samples, beta);

    // Instrument
    Real quantity = 1.0;
    std::string name = "CL";
    Period term = 1 * Months;

    // std::vector<ApoTestCase> cases = {{100.0, Option::Call}, {100.0, Option::Put}};
    std::vector<ApoTestCase> cases = {{100.0, Option::Call}, {120.0, Option::Call}, {80.0, Option::Call},
                                      {100.0, Option::Put},  {120.0, Option::Put},  {80.0, Option::Put}};

    for (Size k = 0; k < cases.size(); ++k) {

        Real strikePrice = cases[k].strikePrice;
        QuantLib::Option::Type optionType = cases[k].optionType;
        std::string optionTypeString = (optionType == Option::Call ? "Call" : "Put");

        // Vary APO start dates
        for (Size i = 1; i <= 10; ++i) {

            // Instrument
            Period startTerm = i * Years;
            Date startDate = today + startTerm;
            Date endDate = startDate + term;
            Date payDate = endDate;
            QuantLib::ext::shared_ptr<CommoditySpotIndex> index = QuantLib::ext::make_shared<CommoditySpotIndex>(name, cal, priceCurve);
            QuantLib::ext::shared_ptr<CommodityIndexedAverageCashFlow> flow =
                QuantLib::ext::make_shared<CommodityIndexedAverageCashFlow>(quantity, startDate, endDate, payDate, index);
            QuantLib::ext::shared_ptr<Exercise> exercise = QuantLib::ext::make_shared<EuropeanExercise>(endDate);

            QuantLib::ext::shared_ptr<CommodityAveragePriceOption> apo =
                QuantLib::ext::make_shared<CommodityAveragePriceOption>(flow, exercise, quantity, strikePrice, optionType);

            unsigned long long tan = QuantExt::os::nanosecondsClock();
            apo->setPricingEngine(analyticalEngine);
            Real anPrice = apo->NPV();
            tan = QuantExt::os::nanosecondsClock() - tan;
            Real anTime = tan * 1e-6;
            unsigned long long tmc = QuantExt::os::nanosecondsClock();
            apo->setPricingEngine(mcEngine);
            Real mcPrice = apo->NPV();
            Real mcTime = (QuantExt::os::nanosecondsClock() - tmc) * 1e-6;

            Real error1 = 100.0 * fabs(mcPrice - anPrice) / mcPrice;
            Real error2 = 100.0 * fabs(mcPrice - anPrice) / anPrice;

            BOOST_TEST_MESSAGE(optionTypeString << " " << std::fixed << std::setprecision(2) << strikePrice << " "
                                                << startTerm << " Analytical vs MC price: " << std::fixed
                                                << std::setprecision(2) << anPrice << " vs " << mcPrice << " diff "
                                                << anPrice - mcPrice << " error " << std::max(error1, error2) << "% ("
                                                << anTime << " ms, " << mcTime << " ms)");
            BOOST_CHECK_CLOSE(anPrice, mcPrice, 1.0); // accept 1% relative error
        }
    }
}

BOOST_AUTO_TEST_CASE(testCommodityAPOVolLookupStrikeUsesUnderlyingScale) {

    BOOST_TEST_MESSAGE("Testing Commodity APO vol surface is queried at the underlying price scale strike");

    SavedSettings backup;

    Date today(5, Feb, 2019);
    Settings::instance().evaluationDate() = today;
    Calendar cal = UnitedStates(UnitedStates::Settlement);
    DayCounter dc = Actual365Fixed();

    std::vector<Date> dates = {today + 1 * Years, today + 5 * Years};
    std::vector<Real> prices = {95.0, 95.0};
    Handle<QuantExt::PriceTermStructure> priceCurve(
        QuantLib::ext::make_shared<InterpolatedPriceCurve<Linear>>(today, dates, prices, dc, USDCurrency()));
    priceCurve->enableExtrapolation();
    Handle<YieldTermStructure> discountCurve(QuantLib::ext::make_shared<FlatForward>(today, 0.01, dc));

    // Skewed surface that records the strikes it is queried at
    auto skewedVol = QuantLib::ext::make_shared<RecordingSkewedVol>(today, cal, dc);
    Handle<QuantLib::BlackVolTermStructure> vol(skewedVol);

    Date startDate(1, Feb, 2019);
    Date endDate(28, Feb, 2019);
    auto index = QuantLib::ext::make_shared<CommoditySpotIndex>("CL", cal, priceCurve);
    auto flow = QuantLib::ext::make_shared<CommodityIndexedAverageCashFlow>(1.0, startDate, endDate, endDate, index);
    for (const auto& kv : flow->indices()) {
        if (kv.first <= today)
            kv.second->addFixing(kv.first, 90.0);
    }
    auto exercise = QuantLib::ext::make_shared<EuropeanExercise>(endDate);
    Real strikePrice = 97.0;
    auto apo = QuantLib::ext::make_shared<CommodityAveragePriceOption>(flow, exercise, 1.0, strikePrice, Option::Call);

    Size n = flow->indices().size();
    Size remaining = 0;
    for (const auto& kv : flow->indices())
        if (kv.first > today)
            ++remaining;
    BOOST_REQUIRE(remaining > 0 && remaining < n);

    Real w = Real(remaining) / n;
    Real accrued = apo->accrued(today);
    Real expected = (strikePrice - accrued) / w;
    BOOST_CHECK_CLOSE(apo->remainingWeight(today), w, 1e-10);
    BOOST_CHECK_CLOSE(apo->seasonedStrike(today), expected, 1e-10);
    // Underlying scale: close to the forward level of 95, nowhere near the remaining-average strike
    BOOST_CHECK(expected > 90.0 && expected < 110.0);

    auto analytical = QuantLib::ext::make_shared<CommodityAveragePriceOptionAnalyticalEngine>(discountCurve, vol, 0.0);
    apo->setPricingEngine(analytical);
    apo->NPV();
    BOOST_CHECK_CLOSE(QuantLib::ext::any_cast<Real>(apo->additionalResults().at("seasoned_strike")), expected, 1e-10);
    BOOST_CHECK_CLOSE(QuantLib::ext::any_cast<Real>(apo->additionalResults().at("effective_strike")),
                      strikePrice - accrued,
                      1e-10);
    BOOST_REQUIRE(!skewedVol->strikes.empty());
    for (Real k : skewedVol->strikes)
        BOOST_CHECK_CLOSE(k, expected, 1e-8);

    skewedVol->strikes.clear();
    auto mc = QuantLib::ext::make_shared<CommodityAveragePriceOptionMonteCarloEngine>(discountCurve, vol, 1000, 0.0);
    apo->setPricingEngine(mc);
    apo->NPV();
    BOOST_REQUIRE(!skewedVol->strikes.empty());
    for (Real k : skewedVol->strikes)
        BOOST_CHECK_CLOSE(k, expected, 1e-8);
}

BOOST_AUTO_TEST_SUITE_END()
BOOST_AUTO_TEST_SUITE_END()

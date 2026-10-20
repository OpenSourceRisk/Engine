/*
 Copyright (C) 2026 AcadiaSoft, Inc.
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

#include <ored/marketdata/marketimpl.hpp>
#include <ored/portfolio/cashflowutils.hpp>
#include <ored/portfolio/compositetrade.hpp>
#include <ored/portfolio/compositeinstrumentwrapper.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/portfolio/premiumdata.hpp>
#include <ored/portfolio/instrumentwrapper.hpp>
#include <ored/portfolio/optionwrapper.hpp>
#include <ored/portfolio/trade.hpp>
#include <ored/utilities/toplevelfixture.hpp>

#include <qle/instruments/cashflowresults.hpp>

#include <ql/cashflows/simplecashflow.hpp>
#include <ql/instrument.hpp>
#include <ql/quotes/simplequote.hpp>
#include <ql/currencies/europe.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/time/daycounters/actual365fixed.hpp>

#include <boost/test/unit_test.hpp>

using namespace QuantLib;
using namespace QuantExt;
using namespace ore::data;

namespace {

class TestInstrument : public Instrument {
public:
    explicit TestInstrument(const std::vector<CashFlowResults>& cashflows = {}, Real npv = 0.0)
        : cashflows_(cashflows), npvValue_(npv) {}

    bool isExpired() const override { return false; }

protected:
    void performCalculations() const override {
        NPV_ = npvValue_;
        if (!cashflows_.empty())
            additionalResults_["cashFlowResults"] = cashflows_;
    }

private:
    std::vector<CashFlowResults> cashflows_;
    Real npvValue_;
};

class CountingCashFlow : public CashFlow {
public:
    CountingCashFlow(Real amount, const Date& date) : amount_(amount), date_(date) {}

    Date date() const override { return date_; }
    Real amount() const override {
        ++amountCalls_;
        return amount_;
    }
    Size amountCalls() const { return amountCalls_; }

private:
    Real amount_;
    Date date_;
    mutable Size amountCalls_ = 0;
};

class TestTrade : public Trade {
public:
    TestTrade(const std::string& npvCurrency, const QuantLib::ext::shared_ptr<InstrumentWrapper>& instrument,
              std::vector<LegInfo> legInfo = {})
        : Trade("TestTrade") {
        npvCurrency_ = npvCurrency;
        instrument_ = instrument;
        instrument_->setLegInfo(std::move(legInfo));
    }

    void build(const QuantLib::ext::shared_ptr<EngineFactory>&) override {}
};

class TestMarket : public MarketImpl {
public:
    TestMarket() : MarketImpl(false) {
        asof_ = Date(1, Jan, 2026);
        fx_ = QuantLib::ext::make_shared<FXTriangulation>(
            std::map<std::string, Handle<Quote>>{{"EURUSD", Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(1.2))}});
        for (const std::string ccy : {"EUR", "USD"})
            yieldCurves_[{Market::defaultConfiguration, YieldCurveType::Discount, ccy}] =
                Handle<YieldTermStructure>(QuantLib::ext::make_shared<FlatForward>(asof_, 0.0, Actual365Fixed()));
    }
};

CashFlowResults cashflowResult(Real amount, const Date& payDate, const std::string& currency = std::string()) {
    CashFlowResults result;
    result.amount = amount;
    result.payDate = payDate;
    result.currency = currency;
    return result;
}

std::vector<TradeCashflowReportData> coreCashflows(const Trade& trade, const CashflowWindow& window) {
    return trade.instrument()->cashflows("", nullptr, "", true, &window, CashflowDataMode::Core,
                                          trade.npvCurrency(), trade.envelope().additionalField("discount_curve", false));
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(OREDataTestSuite, ore::data::TopLevelFixture)

BOOST_AUTO_TEST_SUITE(TradeCashflowValuesTest)

BOOST_AUTO_TEST_CASE(testCashflowWindowBoundaries) {
    const Date start(1, Jan, 2026);
    const Date end(3, Jan, 2026);
    const CashflowWindow window(start, end);

    BOOST_CHECK(!window.contains(start));
    BOOST_CHECK(window.contains(end));
    BOOST_CHECK(!window.contains(end + 1));
    BOOST_CHECK(!CashflowWindow(start, start).contains(start));
    BOOST_CHECK_THROW(CashflowWindow(end, start), std::exception);
}

BOOST_AUTO_TEST_CASE(testLegValuesAreFilteredSignedAndMultiplied) {
    const Date start(1, Jan, 2026);
    const Date end(3, Jan, 2026);
    auto startFlow = QuantLib::ext::make_shared<CountingCashFlow>(5.0, start);
    auto endFlow = QuantLib::ext::make_shared<CountingCashFlow>(7.0, end);
    auto laterFlow = QuantLib::ext::make_shared<CountingCashFlow>(11.0, end + 1);
    auto unresolvedLaterFlow = QuantLib::ext::make_shared<CountingCashFlow>(13.0, end + 1);
    auto wrapper = QuantLib::ext::make_shared<VanillaInstrument>(QuantLib::ext::make_shared<TestInstrument>(), 3.0);
    TestTrade trade("EUR", wrapper,
                    {{{startFlow, endFlow, laterFlow}, "EUR", true}, {{unresolvedLaterFlow}, "", false}});

    const auto values = coreCashflows(trade, CashflowWindow(start, end));

    BOOST_REQUIRE_EQUAL(values.size(), 1);
    BOOST_CHECK_EQUAL(values.front().payDate, end);
    BOOST_CHECK_EQUAL(values.front().amount, -21.0);
    BOOST_CHECK_EQUAL(values.front().currency, "EUR");
    BOOST_CHECK_EQUAL(startFlow->amountCalls(), 0);
    BOOST_CHECK_EQUAL(endFlow->amountCalls(), 1);
    BOOST_CHECK_EQUAL(laterFlow->amountCalls(), 0);
    BOOST_CHECK_EQUAL(unresolvedLaterFlow->amountCalls(), 0);
}

BOOST_AUTO_TEST_CASE(testEnginePresenceControlsLegInclusionBeforeFiltering) {
    const Date start(1, Jan, 2026);
    const Date end(3, Jan, 2026);
    auto instrument = QuantLib::ext::make_shared<TestInstrument>(
        std::vector<CashFlowResults>{cashflowResult(5.0, end + 1, "EUR")});
    auto wrapper = QuantLib::ext::make_shared<VanillaInstrument>(instrument, 2.0);
    auto neverIncludedFlow = QuantLib::ext::make_shared<CountingCashFlow>(30.0, start);
    TestTrade trade("EUR", wrapper,
                    {{{QuantLib::ext::make_shared<SimpleCashFlow>(10.0, end)}, "EUR", false},
                     {{QuantLib::ext::make_shared<SimpleCashFlow>(20.0, end)}, "EUR", false,
                      LegCashflowInclusion::Always},
                     {{neverIncludedFlow}, "EUR", false, LegCashflowInclusion::Never}});

    const auto values = coreCashflows(trade, CashflowWindow(start, end));

    BOOST_REQUIRE_EQUAL(values.size(), 1);
    BOOST_CHECK_EQUAL(values.front().amount, 40.0);
    BOOST_CHECK_EQUAL(neverIncludedFlow->amountCalls(), 0);
}

BOOST_AUTO_TEST_CASE(testEngineValuesPreserveMultipliersCurrenciesAndNulls) {
    const Date start(1, Jan, 2026);
    const Date end(3, Jan, 2026);
    auto mainInstrument = QuantLib::ext::make_shared<TestInstrument>(
        std::vector<CashFlowResults>{cashflowResult(5.0, end), cashflowResult(Null<Real>(), end, "GBP")});
    auto additionalInstrument = QuantLib::ext::make_shared<TestInstrument>(
        std::vector<CashFlowResults>{cashflowResult(7.0, end, "USD")});
    auto wrapper = QuantLib::ext::make_shared<VanillaInstrument>(
        mainInstrument, 2.0, std::vector<QuantLib::ext::shared_ptr<Instrument>>{additionalInstrument},
        std::vector<Real>{3.0});
    TestTrade trade("EUR", wrapper);

    const auto values = coreCashflows(trade, CashflowWindow(start, end));

    BOOST_REQUIRE_EQUAL(values.size(), 3);
    BOOST_CHECK_EQUAL(values[0].amount, 10.0);
    BOOST_CHECK_EQUAL(values[0].currency, "EUR");
    BOOST_CHECK_EQUAL(values[1].amount, Null<Real>());
    BOOST_CHECK_EQUAL(values[1].currency, "GBP");
    BOOST_CHECK_EQUAL(values[2].amount, 21.0);
    BOOST_CHECK_EQUAL(values[2].currency, "USD");
}

BOOST_AUTO_TEST_CASE(testEngineValueRequiresCurrency) {
    const Date start(1, Jan, 2026);
    const Date end(3, Jan, 2026);
    auto wrapper = QuantLib::ext::make_shared<VanillaInstrument>(
        QuantLib::ext::make_shared<TestInstrument>(std::vector<CashFlowResults>{cashflowResult(5.0, end)}));
    TestTrade trade("", wrapper);

    BOOST_CHECK_THROW(coreCashflows(trade, CashflowWindow(start, end)), std::exception);
}

BOOST_AUTO_TEST_CASE(testCompositeTradePropagatesWindow) {
    const Date start(1, Jan, 2026);
    const Date end(3, Jan, 2026);
    auto wrapper = QuantLib::ext::make_shared<VanillaInstrument>(QuantLib::ext::make_shared<TestInstrument>());
    auto first = QuantLib::ext::make_shared<TestTrade>(
        "EUR", wrapper,
        std::vector<LegInfo>{{{QuantLib::ext::make_shared<SimpleCashFlow>(10.0, end)}, "EUR", false}});
    auto second = QuantLib::ext::make_shared<TestTrade>(
        "USD", QuantLib::ext::make_shared<VanillaInstrument>(QuantLib::ext::make_shared<TestInstrument>()),
        std::vector<LegInfo>{{{QuantLib::ext::make_shared<SimpleCashFlow>(20.0, end + 1)}, "USD", false}});
    CompositeInstrumentWrapper composite({first->instrument(), second->instrument()}, {}, Date(), {"EUR", "USD"});

    const CashflowWindow window(start, end);
    const auto values = composite.cashflows("", nullptr, "", true, &window, CashflowDataMode::Core);

    BOOST_REQUIRE_EQUAL(values.size(), 1);
    BOOST_CHECK_EQUAL(values.front().amount, 10.0);
    BOOST_CHECK_EQUAL(values.front().currency, "EUR");
}

BOOST_AUTO_TEST_CASE(testCashSettledExerciseValueIsIncluded) {
    SavedSettings backup;
    const Date start(1, Jan, 2026);
    const Date exerciseDate(2, Jan, 2026);
    const Date settlementDate(3, Jan, 2026);
    Settings::instance().evaluationDate() = start;
    auto option = QuantLib::ext::make_shared<TestInstrument>(std::vector<CashFlowResults>{}, 1.0);
    auto underlying = QuantLib::ext::make_shared<TestInstrument>(std::vector<CashFlowResults>{}, 10.0);
    auto wrapper = QuantLib::ext::make_shared<EuropeanOptionWrapper>(
        option, true, exerciseDate, settlementDate, false, underlying, 2.0, 3.0);
    wrapper->initialise({exerciseDate});
    Settings::instance().evaluationDate() = exerciseDate;
    TestTrade trade("EUR", wrapper);

    const auto values = coreCashflows(trade, CashflowWindow(start, settlementDate));

    BOOST_REQUIRE_EQUAL(values.size(), 1);
    BOOST_CHECK_EQUAL(values.front().payDate, settlementDate);
    BOOST_CHECK_EQUAL(values.front().amount, 20.0);
    BOOST_CHECK_EQUAL(values.front().currency, "EUR");
}

BOOST_AUTO_TEST_CASE(testAggregateTradeFlowsMatchesFullReportConversion) {
    auto market = QuantLib::ext::make_shared<TestMarket>();
    const Date start(1, Jan, 2026);
    const Date end(3, Jan, 2026);
    std::vector<TradeCashflowReportData> reportValues(2);
    reportValues[0].payDate = end;
    reportValues[0].amount = 10.0;
    reportValues[0].currency = "EUR";
    reportValues[1].payDate = end;
    reportValues[1].amount = -5.0;
    reportValues[1].currency = "USD";

    BOOST_CHECK_EQUAL(getAggregateTradeFlows(reportValues, market, Market::defaultConfiguration, "USD"),
                      getAggregateTradeFlows(start, end, reportValues, market, Market::defaultConfiguration, "USD"));
}

BOOST_AUTO_TEST_CASE(testWrapperPremiumsPreservePricingAndCashflowSigns) {
    SavedSettings backup;
    const Date today(1, Jan, 2026);
    const Date payDate(3, Jan, 2026);
    Settings::instance().evaluationDate() = today;
    auto market = QuantLib::ext::make_shared<TestMarket>();
    auto factory = QuantLib::ext::make_shared<EngineFactory>(QuantLib::ext::make_shared<EngineData>(), market);

    for (Real direction : {1.0, -1.0}) {
        auto underlying = QuantLib::ext::make_shared<TestInstrument>();
        EuropeanOptionWrapper wrapper(QuantLib::ext::make_shared<TestInstrument>(), direction > 0.0,
                                      payDate + 1, payDate + 1, false, underlying, 2.0);
        Date latest = wrapper.addPremiums(2.0 * direction, PremiumData(7.0, "EUR", payDate), -direction,
                                         EURCurrency(), "", factory, Market::defaultConfiguration);
        BOOST_CHECK_EQUAL(latest, payDate);
        BOOST_REQUIRE_EQUAL(wrapper.legInfo().size(), 1);
        BOOST_CHECK(wrapper.legInfo().front().legCashflowInclusion == LegCashflowInclusion::Always);
        BOOST_CHECK_EQUAL(wrapper.additionalInstrumentsNPV(), -7.0 * direction);

        CashflowWindow window(today, payDate);
        auto values = wrapper.cashflows("", nullptr, "", true, &window, CashflowDataMode::Core, "EUR");
        BOOST_REQUIRE_EQUAL(values.size(), 1);
        BOOST_CHECK_EQUAL(values.front().amount, -7.0 * direction);
        BOOST_CHECK_EQUAL(values.front().currency, "EUR");
        auto report = wrapper.cashflows("USD", market, Market::defaultConfiguration, true, &window,
                                       CashflowDataMode::Report, "EUR");
        BOOST_REQUIRE_EQUAL(report.size(), 1);
        BOOST_CHECK_CLOSE(report.front().presentValueBase, -8.4 * direction, 1e-10);
    }
}

BOOST_AUTO_TEST_CASE(testCompositeIncludesOwnAndComponentPremiumsOnce) {
    SavedSettings backup;
    const Date today(1, Jan, 2026);
    const Date payDate(3, Jan, 2026);
    Settings::instance().evaluationDate() = today;
    auto market = QuantLib::ext::make_shared<TestMarket>();
    auto factory = QuantLib::ext::make_shared<EngineFactory>(QuantLib::ext::make_shared<EngineData>(), market);
    auto component = QuantLib::ext::make_shared<VanillaInstrument>(QuantLib::ext::make_shared<TestInstrument>());
    component->addPremiums(1.0, PremiumData(3.0, "EUR", payDate), -1.0, EURCurrency(), "", factory,
                           Market::defaultConfiguration);
    CompositeInstrumentWrapper composite({component});
    composite.addPremiums(1.0, PremiumData(7.0, "EUR", payDate), -1.0, EURCurrency(), "", factory,
                           Market::defaultConfiguration);
    BOOST_CHECK_EQUAL(composite.NPV(), -10.0);
    BOOST_REQUIRE_EQUAL(composite.legInfo().size(), 2);
    const CashflowWindow window(today, payDate);
    const auto values = composite.cashflows("", nullptr, "", true, &window, CashflowDataMode::Core, "EUR");
    BOOST_REQUIRE_EQUAL(values.size(), 2);
    BOOST_CHECK_EQUAL(values[0].amount, -3.0);
    BOOST_CHECK_EQUAL(values[1].amount, -7.0);
    const auto report = composite.cashflows("EUR", market, Market::defaultConfiguration, true, &window,
                                            CashflowDataMode::Report, "EUR");
    BOOST_REQUIRE_EQUAL(report.size(), 2);
    BOOST_CHECK_NE(report[0].legNo, report[1].legNo);
}

BOOST_AUTO_TEST_CASE(testCompositePreservesSeparateCashflowSources) {
    const Date start(1, Jan, 2026);
    const Date end(3, Jan, 2026);
    std::vector<LegInfo> legInfo{{{QuantLib::ext::make_shared<SimpleCashFlow>(3.0, end)}, "EUR", false}};
    auto instrument = QuantLib::ext::make_shared<TestInstrument>(std::vector<CashFlowResults>{}, 1.0);
    auto source = QuantLib::ext::make_shared<VanillaInstrument>(
        instrument, 2.0, std::vector<QuantLib::ext::shared_ptr<Instrument>>{}, std::vector<Real>{}, legInfo);
    auto pricing = QuantLib::ext::make_shared<VanillaInstrument>(instrument, 10.0);
    CompositeInstrumentWrapper composite({pricing}, {}, Date(), {"EUR"}, {}, {source});
    BOOST_CHECK_EQUAL(composite.NPV(), 10.0);
    BOOST_REQUIRE_EQUAL(composite.legInfo().size(), 1);
    const CashflowWindow window(start, end);
    const auto values = composite.cashflows("", nullptr, "", true, &window, CashflowDataMode::Core);
    BOOST_REQUIRE_EQUAL(values.size(), 1);
    BOOST_CHECK_EQUAL(values.front().amount, 6.0);
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()

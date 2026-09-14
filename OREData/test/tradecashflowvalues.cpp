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
#include <ored/portfolio/instrumentwrapper.hpp>
#include <ored/portfolio/optionwrapper.hpp>
#include <ored/portfolio/trade.hpp>
#include <ored/utilities/toplevelfixture.hpp>

#include <qle/instruments/cashflowresults.hpp>

#include <ql/cashflows/simplecashflow.hpp>
#include <ql/instrument.hpp>
#include <ql/quotes/simplequote.hpp>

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
              const std::vector<Leg>& legs = {}, const std::vector<bool>& payers = {},
              const std::vector<std::string>& currencies = {},
              const std::map<Size, LegCashflowInclusion>& inclusion = {})
        : Trade("TestTrade") {
        npvCurrency_ = npvCurrency;
        instrument_ = instrument;
        legs_ = legs;
        legPayers_ = payers;
        legCurrencies_ = currencies;
        legCashflowInclusion_ = inclusion;
    }

    void build(const QuantLib::ext::shared_ptr<EngineFactory>&) override {}
};

class TestMarket : public MarketImpl {
public:
    TestMarket() : MarketImpl(false) {
        asof_ = Date(1, Jan, 2026);
        fx_ = QuantLib::ext::make_shared<FXTriangulation>(
            std::map<std::string, Handle<Quote>>{{"EURUSD", Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(1.2))}});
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
    return trade.cashflows("", nullptr, "", true, &window, CashflowDataMode::Core);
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
    TestTrade trade("EUR", wrapper, {{startFlow, endFlow, laterFlow}, {unresolvedLaterFlow}}, {true, false},
                    {"EUR", ""});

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
    std::vector<Leg> legs = {{QuantLib::ext::make_shared<SimpleCashFlow>(10.0, end)},
                             {QuantLib::ext::make_shared<SimpleCashFlow>(20.0, end)},
                             {neverIncludedFlow}};
    TestTrade trade("EUR", wrapper, legs, {false, false, false}, {"EUR", "EUR", "EUR"},
                    {{1, Trade::LegCashflowInclusion::Always}, {2, Trade::LegCashflowInclusion::Never}});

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
        "EUR", wrapper, std::vector<Leg>{{QuantLib::ext::make_shared<SimpleCashFlow>(10.0, end)}},
        std::vector<bool>{false}, std::vector<std::string>{"EUR"});
    auto second = QuantLib::ext::make_shared<TestTrade>(
        "USD", wrapper, std::vector<Leg>{{QuantLib::ext::make_shared<SimpleCashFlow>(20.0, end + 1)}},
        std::vector<bool>{false}, std::vector<std::string>{"USD"});
    CompositeTrade composite("EUR", {first, second});

    const auto values = coreCashflows(composite, CashflowWindow(start, end));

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

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()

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

#include <orea/cube/inmemorycube.hpp>
#include <orea/engine/valuationcalculator.hpp>

#include <ored/portfolio/instrumentwrapper.hpp>
#include <ored/portfolio/trade.hpp>
#include <ored/utilities/toplevelfixture.hpp>

#include <ql/cashflows/simplecashflow.hpp>
#include <ql/instrument.hpp>

#include <boost/test/unit_test.hpp>

using namespace QuantLib;
using namespace ore::analytics;
using namespace ore::data;

namespace {

class TestInstrument : public Instrument {
public:
    bool isExpired() const override { return false; }

protected:
    void performCalculations() const override { NPV_ = 0.0; }
};

class InitialisingCashFlow : public CashFlow {
public:
    InitialisingCashFlow(const Date& date, const QuantLib::ext::shared_ptr<bool>& initialised)
        : date_(date), initialised_(initialised) {}

    Date date() const override { return date_; }
    Real amount() const override {
        *initialised_ = true;
        return 0.0;
    }

private:
    Date date_;
    QuantLib::ext::shared_ptr<bool> initialised_;
};

class InitialisedStateInstrument : public Instrument {
public:
    explicit InitialisedStateInstrument(const QuantLib::ext::shared_ptr<bool>& initialised) : initialised_(initialised) {}
    bool isExpired() const override { return false; }

protected:
    void performCalculations() const override { NPV_ = *initialised_ ? 10.0 : 100.0; }

private:
    QuantLib::ext::shared_ptr<bool> initialised_;
};

class TestTrade : public Trade {
public:
    TestTrade(const Date& payDate, Real amount) : Trade("TestTrade") {
        id() = "TestTrade";
        npvCurrency_ = "USD";
        instrument_ = QuantLib::ext::make_shared<VanillaInstrument>(QuantLib::ext::make_shared<TestInstrument>());
        legs_ = {{QuantLib::ext::make_shared<SimpleCashFlow>(amount, payDate)}};
        legPayers_ = {false};
        legCurrencies_ = {"USD"};
    }

    void build(const QuantLib::ext::shared_ptr<EngineFactory>&) override {}
};

class InitialisingTestTrade : public Trade {
public:
    InitialisingTestTrade(const Date& payDate, const QuantLib::ext::shared_ptr<bool>& initialised)
        : Trade("InitialisingTestTrade") {
        id() = "InitialisingTestTrade";
        npvCurrency_ = "USD";
        instrument_ = QuantLib::ext::make_shared<VanillaInstrument>(
            QuantLib::ext::make_shared<InitialisedStateInstrument>(initialised));
        legs_ = {{QuantLib::ext::make_shared<InitialisingCashFlow>(payDate, initialised)}};
        legPayers_ = {false};
        legCurrencies_ = {"USD"};
    }

    void build(const QuantLib::ext::shared_ptr<EngineFactory>&) override {}
};

class TestSimMarket : public SimMarket {
public:
    TestSimMarket(const Date& asof, Real numeraire) : SimMarket(false) {
        asof_ = asof;
        numeraire_ = numeraire;
    }

    void preUpdate() override {}
    void updateDate(const Date&) override {}
    Date loadNextScenario(const Date& = Date()) override { return asof_; }
    void applyLoadedScenario() override {}
    void postUpdate() override {}
    void updateAsd() override {}
    void reset() override {}
};

void checkAggregateFlowCalculator(ValuationCalculator& calculator, Real expected) {
    const Date asof(1, Jan, 2026);
    const Date valuationDate(3, Jan, 2026);
    auto trade = QuantLib::ext::make_shared<TestTrade>(valuationDate, 10.0);
    auto portfolio = QuantLib::ext::make_shared<Portfolio>();
    portfolio->add(trade);
    auto simMarket = QuantLib::ext::make_shared<TestSimMarket>(asof, 2.0);
    QuantLib::ext::shared_ptr<NPVCube> cube = QuantLib::ext::make_shared<DoublePrecisionInMemoryCube>(
        asof, std::set<std::string>{trade->id()}, std::vector<Date>{valuationDate}, 1);
    QuantLib::ext::shared_ptr<NPVCube> nettingSetCube;

    calculator.init(portfolio, simMarket);
    calculator.initScenario();
    calculator.calculate(trade, 0, simMarket, cube, nettingSetCube, valuationDate, 0, 0);

    BOOST_CHECK_EQUAL(cube->get(0, 0, 0, 0), expected);
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(OREAnalyticsTestSuite, ore::data::TopLevelFixture)

BOOST_AUTO_TEST_SUITE(ValuationCalculatorTest)

BOOST_AUTO_TEST_CASE(testNpvCalculatorIncludesWindowedAggregateFlows) {
    NPVCalculator calculator("USD", 0, false, true);
    checkAggregateFlowCalculator(calculator, 5.0);
}

BOOST_AUTO_TEST_CASE(testNpvCalculatorFxT0PreservesNumeraireArithmetic) {
    const Date asof(1, Jan, 2026);
    auto t0Market = QuantLib::ext::make_shared<TestSimMarket>(asof, 1.0);
    NPVCalculatorFXT0 calculator("USD", t0Market, 0, false, true);
    checkAggregateFlowCalculator(calculator, 2.5);
}

BOOST_AUTO_TEST_CASE(testNpvCalculatorInitialisesHistoricalCashflowState) {
    const Date asof(1, Jan, 2026);
    const Date valuationDate(3, Jan, 2026);
    auto initialised = QuantLib::ext::make_shared<bool>(false);
    auto trade = QuantLib::ext::make_shared<InitialisingTestTrade>(asof, initialised);
    auto portfolio = QuantLib::ext::make_shared<Portfolio>();
    portfolio->add(trade);
    auto simMarket = QuantLib::ext::make_shared<TestSimMarket>(asof, 2.0);
    QuantLib::ext::shared_ptr<NPVCube> cube = QuantLib::ext::make_shared<DoublePrecisionInMemoryCube>(
        asof, std::set<std::string>{trade->id()}, std::vector<Date>{valuationDate}, 1);
    QuantLib::ext::shared_ptr<NPVCube> nettingSetCube;
    NPVCalculator calculator("USD", 0, false, true);

    calculator.init(portfolio, simMarket);
    calculator.initScenario();
    calculator.calculate(trade, 0, simMarket, cube, nettingSetCube, valuationDate, 0, 0);

    BOOST_CHECK(*initialised);
    BOOST_CHECK_EQUAL(cube->get(0, 0, 0, 0), 5.0);
}

BOOST_AUTO_TEST_CASE(testNpvCalculatorDoesNotInitialiseHistoricalStateAtT0) {
    const Date asof(1, Jan, 2026);
    auto initialised = QuantLib::ext::make_shared<bool>(false);
    auto trade = QuantLib::ext::make_shared<InitialisingTestTrade>(asof, initialised);
    auto portfolio = QuantLib::ext::make_shared<Portfolio>();
    portfolio->add(trade);
    auto simMarket = QuantLib::ext::make_shared<TestSimMarket>(asof, 2.0);
    QuantLib::ext::shared_ptr<NPVCube> cube = QuantLib::ext::make_shared<DoublePrecisionInMemoryCube>(
        asof, std::set<std::string>{trade->id()}, std::vector<Date>{asof}, 1);
    QuantLib::ext::shared_ptr<NPVCube> nettingSetCube;
    NPVCalculator calculator("USD", 0, false, true);

    calculator.init(portfolio, simMarket);
    calculator.initScenario();
    calculator.calculate(trade, 0, simMarket, cube, nettingSetCube, asof, 0, 0);

    BOOST_CHECK(!*initialised);
    BOOST_CHECK_EQUAL(cube->get(0, 0, 0, 0), 50.0);
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()

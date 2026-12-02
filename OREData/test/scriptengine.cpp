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

// clang-format off
#include <boost/test/unit_test.hpp>
#include <boost/test/data/test_case.hpp>
// clang-format on
#include <qle/utilities/osutils.hpp>

#include <ored/scripting/astprinter.hpp>
#include <ored/scripting/engines/scriptedinstrumentamccalculator.hpp>
#include <ored/scripting/models/blackscholes.hpp>
#include <ored/scripting/models/dummymodel.hpp>
#include <ored/scripting/models/heston.hpp>
#include <ored/scripting/scriptengine.hpp>
#include <ored/scripting/scriptparser.hpp>
#include <ored/scripting/staticanalyser.hpp>

#include <ored/utilities/toplevelfixture.hpp>

#include <ored/model/blackscholesmodelbuilder.hpp>
#include <ored/model/hestonmodelbuilder.hpp>

#include <qle/cashflows/overnightindexedcoupon.hpp>
#include <qle/methods/multipathgeneratorbase.hpp>
#include <qle/termstructures/flatcorrelation.hpp>

#include <ql/indexes/ibor/eonia.hpp>
#include <ql/instruments/vanillaoption.hpp>
#include <ql/pricingengines/blackformula.hpp>
#include <ql/pricingengines/vanilla/fdblackscholesvanillaengine.hpp>
#include <ql/pricingengines/vanilla/fdhestonvanillaengine.hpp>
#include <ql/pricingengines/vanilla/mceuropeanhestonengine.hpp>
#include <ql/processes/stochasticprocessarray.hpp>
#include <ql/quotes/simplequote.hpp>
#include <ql/termstructures/volatility/equityfx/blackconstantvol.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/time/calendars/nullcalendar.hpp>
#include <ql/time/daycounters/actualactual.hpp>
#include <ql/methods/finitedifferences/operators/fdmlinearoplayout.hpp>
#include <ql/methods/finitedifferences/meshers/fdmmeshercomposite.hpp>

#include <iomanip>
#include <iostream>

using namespace ore::data;
using namespace QuantExt;

BOOST_FIXTURE_TEST_SUITE(OREDataTestSuite, ore::data::TopLevelFixture)

BOOST_AUTO_TEST_SUITE(ScriptEngineTest)

BOOST_AUTO_TEST_CASE(testSimpleScript) {
    BOOST_TEST_MESSAGE("Testing simple script...");
    std::string script = "NUMBER x,i; FOR i IN (1,100,1) DO x = x + i; END;";
    ScriptParser parser(script);
    BOOST_REQUIRE(parser.success());
    BOOST_TEST_MESSAGE("Parsing successful, AST:\n" << to_string(parser.ast()));

    auto context = QuantLib::ext::make_shared<Context>();
    ScriptEngine engine(parser.ast(), context);
    BOOST_REQUIRE_NO_THROW(engine.run());
    BOOST_TEST_MESSAGE("Script Engine successfully run, context is:\n" << *context);

    BOOST_CHECK(deterministic(context->scalars["i"]));
    BOOST_CHECK(deterministic(context->scalars["x"]));

    BOOST_CHECK(equal(context->scalars["i"], ValueType(RandomVariable(1, 100.0))).at(0));
    BOOST_CHECK(equal(context->scalars["x"], ValueType(RandomVariable(1, 100.0 / 2.0 * 101.0l))).at(0));
}

namespace {
// helper for testFunctions
RandomVariable executeScript(const std::string& script, const QuantLib::ext::shared_ptr<Context> initialContext) {
    ScriptParser parser(script);
    BOOST_REQUIRE(parser.success());
    auto context = QuantLib::ext::make_shared<Context>(*initialContext);
    ScriptEngine engine(parser.ast(), context, QuantLib::ext::make_shared<DummyModel>(1));
    BOOST_REQUIRE_NO_THROW(engine.run());
    BOOST_REQUIRE(context->scalars.find("result") != context->scalars.end());
    BOOST_REQUIRE(context->scalars.at("result").index() == ValueTypeWhich::Number);
    return std::get<RandomVariable>(context->scalars.at("result"));
}

class PayLogAmcTestModel : public DummyModel, public AmcModel {
public:
    PayLogAmcTestModel() : DummyModel(1) {}
    void injectPaths(const std::vector<Real>* pathTimes, const std::vector<std::vector<RandomVariable>>* paths,
        const std::vector<size_t>* pathIndexes, const std::vector<size_t>* timeIndexes) override {
        paths_ = paths;
        if (paths)
            samples_ = paths->front().front().size();
    }
    Size size() const override { return paths_ ? samples_ : 1; }
    const Date& referenceDate() const override { return today_; }
    RandomVariable pay(const RandomVariable& amount, const Date&, const Date&,
        const std::string& currency) const override {
        QL_REQUIRE(!failPay, "test payment failure");
        ++payCalls;
        // Nontrivial discounting / FX conversion must affect NPVs, not the AMC cashflow amounts.
        return amount * (currency == "USD" ? 0.4 : 0.8);
    }
    RandomVariable eval(const std::string&, const Date&, const Date&, bool, bool) const override {
        QL_REQUIRE(paths_, "test model: no injected paths");
        return paths_->front().front();
    }
    bool injected() const { return paths_ != nullptr; }
    mutable Size payCalls = 0;
    bool failPay = false;

private:
    Date today_{12, January, 2015};
    Size samples_ = 1;
    const std::vector<std::vector<RandomVariable>>* paths_ = nullptr;
};

struct ScriptedAmcFlowTestData {
    ScriptedAmcFlowTestData()
        : model(QuantLib::ext::make_shared<PayLogAmcTestModel>()), context(QuantLib::ext::make_shared<Context>()) {
        context->scalars["Obs"] = EventVec{1, model->referenceDate() + 180};
        context->scalars["Pay"] = EventVec{1, model->referenceDate() + 365};
        context->scalars["Later"] = EventVec{1, model->referenceDate() + 730};
        context->scalars["Past"] = EventVec{1, model->referenceDate() - 1};
        context->scalars["EUR"] = CurrencyVec{1, "EUR"};
        context->scalars["USD"] = CurrencyVec{1, "USD"};
        context->scalars["Underlying"] = IndexVec{1, "EQ-TEST"};
        context->arrays["_AMC_NPV"] = {RandomVariable(1, 0.0), RandomVariable(1, 0.0)};
    }
    QuantLib::ext::shared_ptr<ScriptedInstrumentAmcCalculator> calculator(const std::string& script) const {
        ScriptParser parser(script);
        QL_REQUIRE(parser.success(), "test script parse failure");
        return QuantLib::ext::make_shared<ScriptedInstrumentAmcCalculator>("result", model, parser.ast(), context,
            script);
    }
    QuantLib::ext::shared_ptr<PayLogAmcTestModel> model;
    QuantLib::ext::shared_ptr<Context> context;
    const std::vector<Real> times{0.5, 1.0};
    std::vector<std::vector<RandomVariable>> paths{{RandomVariable(std::vector<double>{-2.0, 3.0, 5.0})},
        {RandomVariable(3, 0.0)}};
    const std::vector<size_t> indices{0, 1};
};
} // namespace

BOOST_AUTO_TEST_CASE(testUndiscountedPayLogPreservesScriptResults) {
    ScriptedAmcFlowTestData data;
    const std::string script = "NUMBER result; result = LOGPAY(-10, Obs, Pay, USD) + LOGPAY(4, Obs, Later, EUR);";
    ScriptParser parser(script);
    BOOST_REQUIRE(parser.success());
    std::vector<RandomVariable> results;
    for (const bool undiscounted : {false, true}) {
        auto context = QuantLib::ext::make_shared<Context>(*data.context);
        auto paylog = QuantLib::ext::make_shared<PayLog>();
        ScriptEngine engine(parser.ast(), context, data.model);
        engine.run(script, false, paylog, false, undiscounted);
        BOOST_REQUIRE_EQUAL(paylog->size(), 2);
        BOOST_CHECK_EQUAL(paylog->amounts()[0][0], undiscounted ? -10.0 : -4.0);
        BOOST_CHECK_CLOSE(paylog->amounts()[1][0], undiscounted ? 4.0 : 3.2, 1E-10);
        results.push_back(std::get<RandomVariable>(context->scalars.at("result")));
    }
    BOOST_CHECK(close_enough_all(results[0], results[1]));
}

BOOST_AUTO_TEST_CASE(testScriptedAmcPayLogFlows) {
    ScriptedAmcFlowTestData data;
    auto calculator = data.calculator(
        "NUMBER result, x; x = Underlying(Obs);"
        "result = LOGPAY(x, Obs, Pay, USD, 1, Coupon, 1);"
        "IF x > 0 THEN result = result + LOGPAY(-7, Obs, Later, EUR, 2, Redemption, 1); END;"
        "result = result + LOGPAY(2, Obs, Pay, EUR) + LOGPAY(3, Obs, Pay, EUR);"
        "result = result + PAY(999, Obs, Pay, EUR);"
        "result = result + LOGPAY(999, Past, Past, EUR);"
        "_AMC_NPV[1] = result; _AMC_NPV[2] = 2 * result;");
    BOOST_CHECK_THROW(calculator->simulateFlows(data.times, data.paths, data.indices), QuantLib::Error);
    const auto npvs = calculator->simulatePath(data.times, data.paths, data.indices, data.indices, true);
    BOOST_CHECK(!data.model->injected());
    const Size payCalls = data.model->payCalls;
    const auto flows = calculator->simulateFlows(data.times, data.paths, data.indices);
    BOOST_CHECK_EQUAL(data.model->payCalls, payCalls);
    BOOST_REQUIRE_EQUAL(flows.size(), 3);
    BOOST_CHECK_EQUAL(flows[0].payDate, data.model->referenceDate() + 365);
    BOOST_CHECK_EQUAL(flows[0].currency, "USD");
    BOOST_CHECK_EQUAL(flows[1].payDate, data.model->referenceDate() + 730);
    BOOST_CHECK_EQUAL(flows[1].currency, "EUR");
    BOOST_CHECK_EQUAL(flows[2].currency, "EUR");
    BOOST_REQUIRE_EQUAL(npvs.size(), 3);
    for (Size i = 0; i < 3; ++i) {
        BOOST_CHECK_EQUAL(flows[0].amounts[i], i == 0 ? -2.0 : 0.0);
        BOOST_CHECK_EQUAL(flows[1].amounts[i], i == 0 ? 0.0 : -7.0);
        BOOST_CHECK_EQUAL(flows[2].amounts[i], 5.0);
        const Real expectedNpv = data.paths[0][0][i] * 0.4 + (i == 0 ? 0.0 : -7.0 * 0.8) + (5.0 + 999.0) * 0.8;
        BOOST_CHECK_CLOSE(npvs[1][i], expectedNpv, 1E-10);
        BOOST_CHECK_CLOSE(npvs[2][i], 2.0 * expectedNpv, 1E-10);
    }
    const auto repeated = calculator->simulateFlows(data.times, data.paths, data.indices);
    BOOST_REQUIRE_EQUAL(repeated.size(), flows.size());
    BOOST_CHECK(close_enough_all(repeated[0].amounts, flows[0].amounts));
    data.paths[0][0] = RandomVariable(3, -4.0);
    calculator->simulatePath(data.times, data.paths, data.indices, data.indices, true);
    const auto updated = calculator->simulateFlows(data.times, data.paths, data.indices);
    BOOST_CHECK(close_enough_all(updated[0].amounts, RandomVariable(3, -4.0)));
}

BOOST_AUTO_TEST_CASE(testScriptedAmcFlowStateAndFailures) {
    ScriptedAmcFlowTestData data;
    auto calculator = data.calculator("NUMBER result; result = LOGPAY(10, Obs, Pay, EUR);"
                                      "_AMC_NPV[1] = result; _AMC_NPV[2] = result;");
    calculator->simulatePath(data.times, data.paths, data.indices, data.indices, true);
    BOOST_CHECK_THROW(calculator->simulateFlows(data.times, data.paths, {0}), QuantLib::Error);
    BOOST_CHECK_THROW(calculator->simulateFlows({0.4, 1.0}, data.paths, data.indices), QuantLib::Error);
    BOOST_CHECK_THROW(calculator->simulateFlows(data.times, {{RandomVariable(2, 0.0)}, {RandomVariable(2, 0.0)}},
                          data.indices),
        QuantLib::Error);
    calculator->simulatePath(data.times, data.paths, data.indices, {0, 0}, true);
    BOOST_CHECK_THROW(calculator->simulateFlows(data.times, data.paths, data.indices), QuantLib::Error);
    calculator->simulatePath(data.times, data.paths, data.indices, data.indices, true);
    data.model->failPay = true;
    BOOST_CHECK_THROW(calculator->simulatePath(data.times, data.paths, data.indices, data.indices, true), QuantLib::Error);
    BOOST_CHECK(!data.model->injected());
    BOOST_CHECK_THROW(calculator->simulateFlows(data.times, data.paths, data.indices), QuantLib::Error);
    data.model->failPay = false;
    // Fail during context setup, before script execution.
    data.context->scalars["TODAY"] = EventVec{1, data.model->referenceDate()};
    BOOST_CHECK_THROW(calculator->simulatePath(data.times, data.paths, data.indices, data.indices, true), QuantLib::Error);
    BOOST_CHECK(!data.model->injected());
    BOOST_CHECK_THROW(calculator->simulateFlows(data.times, data.paths, data.indices), QuantLib::Error);
    data.context->scalars.erase("TODAY");
    data.context->arrays.erase("_AMC_NPV");
    BOOST_CHECK_THROW(calculator->simulatePath(data.times, data.paths, data.indices, data.indices, true), QuantLib::Error);
    BOOST_CHECK(!data.model->injected());
    BOOST_CHECK_THROW(calculator->simulateFlows(data.times, data.paths, data.indices), QuantLib::Error);
}

BOOST_AUTO_TEST_CASE(testScriptedAmcEmptyPayLog) {
    ScriptedAmcFlowTestData data;
    auto calculator = data.calculator("NUMBER result; result = PAY(10, Obs, Pay, EUR);"
                                      "_AMC_NPV[1] = result; _AMC_NPV[2] = result;");
    calculator->simulatePath(data.times, data.paths, data.indices, data.indices, true);
    BOOST_CHECK(calculator->simulateFlows(data.times, data.paths, data.indices).empty());
}

BOOST_AUTO_TEST_CASE(testScriptedAmcRetainCashflowsFlag) {
    ScriptedAmcFlowTestData data;
    auto calculator = data.calculator("NUMBER result; result = LOGPAY(10, Obs, Pay, EUR);"
                                      "_AMC_NPV[1] = result; _AMC_NPV[2] = result;");
    const auto withoutFlows = calculator->simulatePath(data.times, data.paths, data.indices, data.indices);
    BOOST_CHECK_THROW(calculator->simulateFlows(data.times, data.paths, data.indices), QuantLib::Error);
    const auto withFlows = calculator->simulatePath(data.times, data.paths, data.indices, data.indices, true);
    BOOST_REQUIRE_EQUAL(calculator->simulateFlows(data.times, data.paths, data.indices).size(), 1);
    BOOST_REQUIRE_EQUAL(withFlows.size(), withoutFlows.size());
    for (Size i = 0; i < withFlows.size(); ++i)
        BOOST_CHECK(close_enough_all(withFlows[i], withoutFlows[i]));
    calculator->simulatePath(data.times, data.paths, data.indices, data.indices, false);
    BOOST_CHECK_THROW(calculator->simulateFlows(data.times, data.paths, data.indices), QuantLib::Error);
    calculator->simulatePath(data.times, data.paths, data.indices, data.indices, true);
    BOOST_REQUIRE_EQUAL(calculator->simulateFlows(data.times, data.paths, data.indices).size(), 1);
    calculator->simulatePath(data.times, data.paths, data.indices, data.indices);
    BOOST_CHECK_THROW(calculator->simulateFlows(data.times, data.paths, data.indices), QuantLib::Error);

    // Logging-only arguments must not even be evaluated in NPV-only runs.
    auto loggingArguments = data.calculator(
        "NUMBER result; result = LOGPAY(10, Obs, Pay, EUR, 0, Coupon, Underlying(Obs));"
        "_AMC_NPV[1] = result; _AMC_NPV[2] = result;");
    BOOST_CHECK_NO_THROW(loggingArguments->simulatePath(data.times, data.paths, data.indices, data.indices, false));
    BOOST_CHECK_THROW(loggingArguments->simulatePath(data.times, data.paths, data.indices, data.indices, true),
        QuantLib::Error);
    BOOST_CHECK(!data.model->injected());
}

BOOST_AUTO_TEST_CASE(testFunctions) {
    BOOST_TEST_MESSAGE("Testing functions...");

    auto c = QuantLib::ext::make_shared<Context>();
    RandomVariable x(1, 2.0);
    RandomVariable y(1, -2.0);
    RandomVariable result(1, 0.0);
    c->scalars["x"] = x;
    c->scalars["y"] = y;
    c->scalars["omega"] = RandomVariable(1, -1.0);
    c->scalars["ref"] = EventVec{1, Date(6, Jun, 2019)};
    c->scalars["expiry"] = EventVec{1, Date(6, Jun, 2022)};
    c->scalars["strike"] = RandomVariable(1, 98.0);
    c->scalars["forward"] = RandomVariable(1, 100.0);
    c->scalars["vol"] = RandomVariable(1, 0.2);
    c->scalars["result"] = result;

    BOOST_CHECK(close_enough_all(executeScript("result=x+y;", c), x + y));
    BOOST_CHECK(close_enough_all(executeScript("result=x-y;", c), x - y));
    BOOST_CHECK(close_enough_all(executeScript("result=x*y;", c), x * y));
    BOOST_CHECK(close_enough_all(executeScript("result=x/y;", c), x / y));

    BOOST_CHECK(close_enough_all(executeScript("result=-x;", c), -x));
    BOOST_CHECK(close_enough_all(executeScript("result=abs(y);", c), abs(y)));
    BOOST_CHECK(close_enough_all(executeScript("result=exp(x);", c), exp(x)));
    BOOST_CHECK(close_enough_all(executeScript("result=ln(x);", c), log(x)));
    BOOST_CHECK(close_enough_all(executeScript("result=sqrt(x);", c), sqrt(x)));
    BOOST_CHECK(close_enough_all(executeScript("result=normalCdf(x);", c), normalCdf(x)));
    BOOST_CHECK(close_enough_all(executeScript("result=normalPdf(x);", c), normalPdf(x)));

    BOOST_CHECK(close_enough_all(executeScript("result=max(x,y);", c), max(x, y)));
    BOOST_CHECK(close_enough_all(executeScript("result=min(x,y);", c), min(x, y)));
    BOOST_CHECK(close_enough_all(executeScript("result=pow(x,y);", c), pow(x, y)));

    BOOST_CHECK(close_enough_all(executeScript("result=x+y-y+x/y*y-x;", c), x + y - y + x / y * y - x));

    BOOST_CHECK_CLOSE(
        executeScript("result=black(omega,ref,expiry,strike,forward,vol);", c).at(0),
        blackFormula(
            Option::Put, 98.0, 100.0,
            0.2 * std::sqrt(ActualActual(ActualActual::ISDA).yearFraction(Date(6, June, 2019), Date(6, June, 2022)))),
        1E-10);
}

BOOST_AUTO_TEST_CASE(testDaycounterFunctions) {
    BOOST_TEST_MESSAGE("Testing daycounter functions...");

    Date d1(15, Sep, 2019), d2(8, Jan, 2033);
    Actual365Fixed dc;

    auto c = QuantLib::ext::make_shared<Context>();
    EventVec date1{1, d1};
    EventVec date2{1, d2};
    DaycounterVec daycounter{1, "A365F"};
    RandomVariable result(1, 0.0);
    c->scalars["date1"] = date1;
    c->scalars["date2"] = date2;
    c->scalars["daycounter"] = daycounter;
    c->scalars["result"] = result;

    BOOST_CHECK_CLOSE(executeScript("result=dcf(daycounter, date1, date2);", c).at(0), dc.yearFraction(d1, d2), 1E-10);
    BOOST_CHECK_CLOSE(executeScript("result=days(daycounter, date1, date2);", c).at(0), dc.dayCount(d1, d2), 1E-12);
}

BOOST_AUTO_TEST_CASE(testSortFunction) {
    BOOST_TEST_MESSAGE("Testing sort function...");

    constexpr Real tol = 1E-14;

    RandomVariable x1(2), x2(2), x3(2), x4(2);
    x1.set(0, 3.0);
    x1.set(1, 1.0);
    x2.set(0, 4.0);
    x2.set(1, 2.0);
    x3.set(0, 2.0);
    x3.set(1, 4.0);
    x4.set(0, 1.0);
    x4.set(1, 3.0);

    std::vector<RandomVariable> x{x1, x2, x3, x4};
    std::vector<ValueType> xv;
    for (auto const& c : x)
        xv.push_back(c);

    std::vector<ValueType> y(4, RandomVariable(2)), i(4, RandomVariable(2));

    auto c0 = QuantLib::ext::make_shared<Context>();
    c0->arrays["x"] = xv;
    c0->arrays["y"] = y;
    c0->arrays["i"] = i;

    // sort x, write result back to x
    auto c = QuantLib::ext::make_shared<Context>(*c0);
    ScriptEngine engine(ScriptParser("SORT (x);").ast(), c, QuantLib::ext::make_shared<DummyModel>(2));
    BOOST_REQUIRE_NO_THROW(engine.run());
    std::vector<ValueType> result = c->arrays.at("x");
    BOOST_REQUIRE(result.size() == x.size());                                         // check array size
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(0)).size() == x.at(0).size()); // check number of paths
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(1)).size() == x.at(1).size());
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(0), 1.0, tol); // check path #0
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(0), 2.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(0), 3.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(0), 4.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(1), 1.0, tol); // check path #1
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(1), 2.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(1), 3.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(1), 4.0, tol);

    // sort x, but store result in y
    c = QuantLib::ext::make_shared<Context>(*c0);
    ScriptEngine engine2(ScriptParser("SORT ( x, y );").ast(), c, QuantLib::ext::make_shared<DummyModel>(2));
    BOOST_REQUIRE_NO_THROW(engine2.run());
    result = c->arrays.at("x");
    BOOST_REQUIRE(result.size() == x.size());                                         // check array size
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(0)).size() == x.at(0).size()); // check number of paths
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(1)).size() == x.at(1).size());
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(0), x.at(0).at(0), tol); // check path #0
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(0), x.at(1).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(0), x.at(2).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(0), x.at(3).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(1), x.at(0).at(1), tol); // check path #1
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(1), x.at(1).at(1), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(1), x.at(2).at(1), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(1), x.at(3).at(1), tol);
    result = c->arrays.at("y");
    BOOST_REQUIRE(result.size() == x.size());                                         // check array size
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(0)).size() == x.at(0).size()); // check number of paths
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(1)).size() == x.at(1).size());
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(0), 1.0, tol); // check path #0
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(0), 2.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(0), 3.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(0), 4.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(1), 1.0, tol); // check path #1
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(1), 2.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(1), 3.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(1), 4.0, tol);

    // sort x, store result in y and index permutation in i
    c = QuantLib::ext::make_shared<Context>(*c0);
    ScriptEngine engine3(ScriptParser("SORT ( x, y, i );").ast(), c, QuantLib::ext::make_shared<DummyModel>(2));
    BOOST_REQUIRE_NO_THROW(engine3.run());
    result = c->arrays.at("x");
    BOOST_REQUIRE(result.size() == x.size());                                         // check array size
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(0)).size() == x.at(0).size()); // check number of paths
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(1)).size() == x.at(1).size());
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(0), x.at(0).at(0), tol); // check path #0
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(0), x.at(1).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(0), x.at(2).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(0), x.at(3).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(1), x.at(0).at(1), tol); // check path #1
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(1), x.at(1).at(1), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(1), x.at(2).at(1), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(1), x.at(3).at(1), tol);
    result = c->arrays.at("y");
    BOOST_REQUIRE(result.size() == x.size());                                         // check array size
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(0)).size() == x.at(0).size()); // check number of paths
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(1)).size() == x.at(1).size());
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(0), 1.0, tol); // check path #0
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(0), 2.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(0), 3.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(0), 4.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(1), 1.0, tol); // check path #1
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(1), 2.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(1), 3.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(1), 4.0, tol);
    result = c->arrays.at("i");
    BOOST_REQUIRE(result.size() == x.size());                                         // check array size
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(0)).size() == x.at(0).size()); // check number of paths
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(1)).size() == x.at(1).size());
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(0), 4.0, tol); // check path #0
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(0), 3.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(0), 1.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(0), 2.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(1), 1.0, tol); // check path #1
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(1), 2.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(1), 4.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(1), 3.0, tol);

    // check illegal call with y having a different size from x
    c = QuantLib::ext::make_shared<Context>(*c0);
    c->arrays["y"] = std::vector<ValueType>(3);
    ScriptEngine engine4(ScriptParser("SORT(x,y);").ast(), c, QuantLib::ext::make_shared<DummyModel>(2));
    BOOST_REQUIRE_THROW(engine4.run(), std::exception);

    // check illegal call with i having a different size from x (but y has the correct size)
    c = QuantLib::ext::make_shared<Context>(*c0);
    c->arrays["i"] = std::vector<ValueType>(3);
    ScriptEngine engine5(ScriptParser("SORT(x,y,i);").ast(), c, QuantLib::ext::make_shared<DummyModel>(2));
    BOOST_REQUIRE_THROW(engine5.run(), std::exception);
}

BOOST_AUTO_TEST_CASE(testPermuteFunction) {
    BOOST_TEST_MESSAGE("Testing permute function...");

    constexpr Real tol = 1E-14;

    RandomVariable x1(2), x2(2), x3(2), x4(2);
    x1.set(0, 3.0);
    x1.set(1, 1.0);
    x2.set(0, 4.0);
    x2.set(1, 2.0);
    x3.set(0, 2.0);
    x3.set(1, 4.0);
    x4.set(0, 1.0);
    x4.set(1, 3.0);

    RandomVariable p1(2), p2(2), p3(2), p4(2);
    p1.set(0, 4.0);
    p1.set(1, 1.0);
    p2.set(0, 3.0);
    p2.set(1, 2.0);
    p3.set(0, 1.0);
    p3.set(1, 4.0);
    p4.set(0, 2.0);
    p4.set(1, 3.0);

    std::vector<RandomVariable> x{x1, x2, x3, x4};
    std::vector<RandomVariable> p{p1, p2, p3, p4};
    std::vector<ValueType> xv, pv;
    for (auto const& c : x)
        xv.push_back(c);
    for (auto const& c : p)
        pv.push_back(c);

    std::vector<ValueType> yv(4, RandomVariable(2));

    auto c0 = QuantLib::ext::make_shared<Context>();
    c0->arrays["x"] = xv;
    c0->arrays["y"] = yv;
    c0->arrays["p"] = pv;

    // permute x, write result back to x
    auto c = QuantLib::ext::make_shared<Context>(*c0);
    ScriptEngine engine(ScriptParser("PERMUTE (x,p);").ast(), c, QuantLib::ext::make_shared<DummyModel>(2));
    BOOST_REQUIRE_NO_THROW(engine.run());
    std::vector<ValueType> result = c->arrays.at("x");
    BOOST_REQUIRE(result.size() == x.size());                                         // check array size
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(0)).size() == x.at(0).size()); // check number of paths
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(1)).size() == x.at(1).size());
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(0), 1.0, tol); // check path #0
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(0), 2.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(0), 3.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(0), 4.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(1), 1.0, tol); // check path #1
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(1), 2.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(1), 3.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(1), 4.0, tol);

    // permute x, but store result in y
    c = QuantLib::ext::make_shared<Context>(*c0);
    ScriptEngine engine2(ScriptParser("PERMUTE ( x, y, p);").ast(), c, QuantLib::ext::make_shared<DummyModel>(2));
    BOOST_REQUIRE_NO_THROW(engine2.run());
    result = c->arrays.at("x");
    BOOST_REQUIRE(result.size() == x.size());                                         // check array size
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(0)).size() == x.at(0).size()); // check number of paths
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(1)).size() == x.at(1).size());
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(0), x.at(0).at(0), tol); // check path #0
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(0), x.at(1).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(0), x.at(2).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(0), x.at(3).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(1), x.at(0).at(1), tol); // check path #1
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(1), x.at(1).at(1), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(1), x.at(2).at(1), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(1), x.at(3).at(1), tol);
    result = c->arrays.at("y");
    BOOST_REQUIRE(result.size() == x.size());                                         // check array size
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(0)).size() == x.at(0).size()); // check number of paths
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(1)).size() == x.at(1).size());
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(0), 1.0, tol); // check path #0
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(0), 2.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(0), 3.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(0), 4.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(1), 1.0, tol); // check path #1
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(1), 2.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(1), 3.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(1), 4.0, tol);

    // check illegal call with p having a different size from x
    c = QuantLib::ext::make_shared<Context>(*c0);
    c->arrays["p"] = std::vector<ValueType>(5);
    ScriptEngine engine3(ScriptParser("PERMUTE(x,p);").ast(), c, QuantLib::ext::make_shared<DummyModel>(2));
    BOOST_REQUIRE_THROW(engine3.run(), std::exception);

    // check illegal call with y having a different size from x, but p having the correct size
    c = QuantLib::ext::make_shared<Context>(*c0);
    c->arrays["y"] = std::vector<ValueType>(5);
    ScriptEngine engine4(ScriptParser("PERMUTE(x,y,p);").ast(), c, QuantLib::ext::make_shared<DummyModel>(2));
    BOOST_REQUIRE_THROW(engine4.run(), std::exception);

    // check illegal call with p having the correct size, but containing an illegal permutation index
    c = QuantLib::ext::make_shared<Context>(*c0);
    std::vector<ValueType> pv2 = pv;
    std::get<RandomVariable>(pv2[2]).set(1, 5.0);
    c->arrays["p"] = pv2;
    ScriptEngine engine5(ScriptParser("PERMUTE(x,p);").ast(), c, QuantLib::ext::make_shared<DummyModel>(2));
    BOOST_REQUIRE_THROW(engine5.run(), std::exception);
}

BOOST_AUTO_TEST_CASE(testSortPermuteFunctionsWithFilter) {
    BOOST_TEST_MESSAGE("Testing sort and permute functions with filter...");

    constexpr Real tol = 1E-14;

    RandomVariable x1(2), x2(2), x3(2), x4(2);
    x1.set(0, 3.0);
    x1.set(1, 1.0);
    x2.set(0, 4.0);
    x2.set(1, 2.0);
    x3.set(0, 2.0);
    x3.set(1, 4.0);
    x4.set(0, 1.0);
    x4.set(1, 3.0);

    RandomVariable p1(2), p2(2), p3(2), p4(2);
    p1.set(0, 4.0);
    p1.set(1, 1.0);
    p2.set(0, 3.0);
    p2.set(1, 2.0);
    p3.set(0, 1.0);
    p3.set(1, 4.0);
    p4.set(0, 2.0);
    p4.set(1, 3.0);

    std::vector<RandomVariable> x{x1, x2, x3, x4};
    std::vector<RandomVariable> p{p1, p2, p3, p4};
    std::vector<ValueType> xv, pv;
    for (auto const& c : x)
        xv.push_back(c);
    for (auto const& c : p)
        pv.push_back(c);

    RandomVariable indicator(2);
    indicator.set(0, 0.0);
    indicator.set(1, 1.0);

    auto c0 = QuantLib::ext::make_shared<Context>();
    c0->arrays["x"] = xv;
    c0->arrays["p"] = xv;
    c0->scalars["indicator"] = indicator;

    // sort x if y is positive, i.e. on path #1, but not on path #0
    auto c = QuantLib::ext::make_shared<Context>(*c0);
    ScriptEngine engine(ScriptParser("IF indicator > 0 THEN SORT (x); END;").ast(), c,
                        QuantLib::ext::make_shared<DummyModel>(2));
    BOOST_REQUIRE_NO_THROW(engine.run());
    std::vector<ValueType> result = c->arrays.at("x");
    BOOST_REQUIRE(result.size() == x.size());                                         // check array size
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(0)).size() == x.at(0).size()); // check number of paths
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(1)).size() == x.at(1).size());
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(0), x.at(0).at(0), tol); // check path #0
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(0), x.at(1).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(0), x.at(2).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(0), x.at(3).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(1), 1.0, tol); // check path #1
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(1), 2.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(1), 3.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(1), 4.0, tol);

    // permute x if y is positive, i.e. again on path #1, but not on path#0
    c = QuantLib::ext::make_shared<Context>(*c0);
    ScriptEngine engine2(ScriptParser("IF indicator > 0 THEN PERMUTE (x,p); END;").ast(), c,
                         QuantLib::ext::make_shared<DummyModel>(2));
    BOOST_REQUIRE_NO_THROW(engine2.run());
    result = c->arrays.at("x");
    BOOST_REQUIRE(result.size() == x.size());                                         // check array size
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(0)).size() == x.at(0).size()); // check number of paths
    BOOST_REQUIRE(std::get<RandomVariable>(result.at(1)).size() == x.at(1).size());
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(0), x.at(0).at(0), tol); // check path #0
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(0), x.at(1).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(0), x.at(2).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(0), x.at(3).at(0), tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(0)).at(1), 1.0, tol); // check path #1
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(1)).at(1), 2.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(2)).at(1), 3.0, tol);
    BOOST_CHECK_CLOSE(std::get<RandomVariable>(result.at(3)).at(1), 4.0, tol);
}

BOOST_AUTO_TEST_CASE(testHistoricFixingsFunction) {
    BOOST_TEST_MESSAGE("Testing HISTFIXING() function...");

    std::string script = "NUMBER hasFixing1, hasFixing2, hasFixing3;\n"
                         "hasFixing1 = HISTFIXING(Underlying, date1);\n"
                         "hasFixing2 = HISTFIXING(Underlying, date2);\n"
                         "hasFixing3 = HISTFIXING(Underlying, date3);\n";
    ScriptParser parser(script);
    BOOST_REQUIRE(parser.success());
    BOOST_TEST_MESSAGE("Parsing successful, AST:\n" << to_string(parser.ast()));

    constexpr Size nPaths = 50000;

    auto context = QuantLib::ext::make_shared<Context>();
    context->scalars["Underlying"] = IndexVec{nPaths, "EQ-SP5"};
    context->scalars["date1"] = EventVec{nPaths, Date(7, May, 2019)};
    context->scalars["date2"] = EventVec{nPaths, Date(8, May, 2019)};
    context->scalars["date3"] = EventVec{nPaths, Date(9, May, 2019)};

    class MyModel : public DummyModel {
        using DummyModel::DummyModel;
        const Date& referenceDate() const override {
            static Date date(8, May, 2019);
            return date;
        }
    };

    auto model = QuantLib::ext::make_shared<MyModel>(nPaths);

    EquityIndex2 ind("SP5", NullCalendar(), Currency());
    ind.addFixing(Date(8, May, 2019), 100.0);
    ind.addFixing(Date(9, May, 2019), 100.0);

    ScriptEngine engine(parser.ast(), context, model);
    BOOST_REQUIRE_NO_THROW(engine.run());
    BOOST_REQUIRE(context->scalars["hasFixing1"].index() == ValueTypeWhich::Number);
    BOOST_REQUIRE(context->scalars["hasFixing2"].index() == ValueTypeWhich::Number);
    BOOST_REQUIRE(context->scalars["hasFixing3"].index() == ValueTypeWhich::Number);

    RandomVariable rv1 = std::get<RandomVariable>(context->scalars["hasFixing1"]);
    RandomVariable rv2 = std::get<RandomVariable>(context->scalars["hasFixing2"]);
    RandomVariable rv3 = std::get<RandomVariable>(context->scalars["hasFixing3"]);

    BOOST_CHECK(rv1.deterministic());
    BOOST_CHECK(rv2.deterministic());
    BOOST_CHECK(rv3.deterministic());

    constexpr Real tol = 1E-10;
    BOOST_CHECK_CLOSE(rv1.at(0), 0.0, tol); // no historic fixing set
    BOOST_CHECK_CLOSE(rv2.at(0), 1.0, tol); // have historic fixing on today
    BOOST_CHECK_CLOSE(rv3.at(0), 0.0, tol); // have historic fixing, but date is > today
}

BOOST_AUTO_TEST_CASE(testDateIndexFunctionEq) {
    BOOST_TEST_MESSAGE("Testing DATEINDEX(...,...,EQ) function");

    std::string script = "NUMBER i;\n"
                         "i = DATEINDEX(d, a, EQ);";
    ScriptParser parser(script);
    BOOST_REQUIRE(parser.success());
    BOOST_TEST_MESSAGE("Parsing successful, AST:\n" << to_string(parser.ast()));

    constexpr Size nPaths = 10;
    constexpr Real tol = 1E-10;

    auto model = QuantLib::ext::make_shared<DummyModel>(nPaths);

    std::vector<ValueType> dates;
    dates.push_back(EventVec{nPaths, Date(7, May, 2019)});
    dates.push_back(EventVec{nPaths, Date(10, June, 2020)});

    // find date at index 1
    auto context1 = QuantLib::ext::make_shared<Context>();
    context1->arrays["a"] = dates;
    context1->scalars["d"] = EventVec{nPaths, Date(7, May, 2019)};
    ScriptEngine engine1(parser.ast(), context1, model);
    BOOST_REQUIRE_NO_THROW(engine1.run());
    BOOST_REQUIRE(context1->scalars["i"].index() == ValueTypeWhich::Number);
    RandomVariable rv1 = std::get<RandomVariable>(context1->scalars["i"]);
    BOOST_CHECK(rv1.deterministic());
    BOOST_CHECK_CLOSE(rv1.at(0), 1.0, tol);

    // find date at index 2
    auto context2 = QuantLib::ext::make_shared<Context>();
    context2->arrays["a"] = dates;
    context2->scalars["d"] = EventVec{nPaths, Date(10, June, 2020)};
    ScriptEngine engine2(parser.ast(), context2, model);
    BOOST_REQUIRE_NO_THROW(engine2.run());
    BOOST_REQUIRE(context2->scalars["i"].index() == ValueTypeWhich::Number);
    RandomVariable rv2 = std::get<RandomVariable>(context2->scalars["i"]);
    BOOST_CHECK(rv2.deterministic());
    BOOST_CHECK_CLOSE(rv2.at(0), 2.0, tol);

    // do not find date
    auto context3 = QuantLib::ext::make_shared<Context>();
    context3->arrays["a"] = dates;
    context3->scalars["d"] = EventVec{nPaths, Date(15, June, 2020)};
    ScriptEngine engine3(parser.ast(), context3, model);
    BOOST_REQUIRE_NO_THROW(engine3.run());
    BOOST_REQUIRE(context3->scalars["i"].index() == ValueTypeWhich::Number);
    RandomVariable rv3 = std::get<RandomVariable>(context3->scalars["i"]);
    BOOST_CHECK(rv3.deterministic());
    BOOST_CHECK_CLOSE(rv3.at(0), 0.0, tol);

    // search in a number array => expect to not find date (but no error)
    auto context4 = QuantLib::ext::make_shared<Context>();
    std::vector<ValueType> numbers(5, RandomVariable(nPaths));
    context4->arrays["a"] = numbers;
    context4->scalars["d"] = EventVec{nPaths, Date(15, June, 2020)};
    ScriptEngine engine4(parser.ast(), context4, model);
    BOOST_REQUIRE_NO_THROW(engine4.run());
    BOOST_REQUIRE(context4->scalars["i"].index() == ValueTypeWhich::Number);
    RandomVariable rv4 = std::get<RandomVariable>(context4->scalars["i"]);
    BOOST_CHECK(rv4.deterministic());
    BOOST_CHECK_CLOSE(rv4.at(0), 0.0, tol);

    // value to find is not a date => error
    auto context5 = QuantLib::ext::make_shared<Context>();
    context5->arrays["a"] = dates;
    context5->scalars["d"] = RandomVariable(nPaths);
    ScriptEngine engine5(parser.ast(), context5, model);
    BOOST_CHECK_THROW(engine5.run(), QuantLib::Error);

    // search array is actually a scalar => error
    auto context6 = QuantLib::ext::make_shared<Context>();
    context6->scalars["a"] = EventVec{nPaths, Date(15, June, 2020)};
    context6->scalars["d"] = EventVec{nPaths, Date(15, June, 2020)};
    ScriptEngine engine6(parser.ast(), context6, model);
    BOOST_CHECK_THROW(engine6.run(), QuantLib::Error);
}

BOOST_AUTO_TEST_CASE(testDateIndexFunctionGeq) {
    BOOST_TEST_MESSAGE("Testing DATEINDEX(...,...,GEQ) function");

    std::string script = "NUMBER i;\n"
                         "i = DATEINDEX(d, a, GEQ);";
    ScriptParser parser(script);
    BOOST_REQUIRE(parser.success());
    BOOST_TEST_MESSAGE("Parsing successful, AST:\n" << to_string(parser.ast()));

    constexpr Size nPaths = 10;
    constexpr Real tol = 1E-10;

    auto model = QuantLib::ext::make_shared<DummyModel>(nPaths);

    std::vector<ValueType> dates;
    dates.push_back(EventVec{nPaths, Date(7, May, 2019)});
    dates.push_back(EventVec{nPaths, Date(10, June, 2020)});

    // find date at index 1 (exact match)
    auto context1 = QuantLib::ext::make_shared<Context>();
    context1->arrays["a"] = dates;
    context1->scalars["d"] = EventVec{nPaths, Date(7, May, 2019)};
    ScriptEngine engine1(parser.ast(), context1, model);
    BOOST_REQUIRE_NO_THROW(engine1.run());
    BOOST_REQUIRE(context1->scalars["i"].index() == ValueTypeWhich::Number);
    RandomVariable rv1 = std::get<RandomVariable>(context1->scalars["i"]);
    BOOST_CHECK(rv1.deterministic());
    BOOST_CHECK_CLOSE(rv1.at(0), 1.0, tol);

    // find date at index 2 (exact match)
    auto context2 = QuantLib::ext::make_shared<Context>();
    context2->arrays["a"] = dates;
    context2->scalars["d"] = EventVec{nPaths, Date(10, June, 2020)};
    ScriptEngine engine2(parser.ast(), context2, model);
    BOOST_REQUIRE_NO_THROW(engine2.run());
    BOOST_REQUIRE(context2->scalars["i"].index() == ValueTypeWhich::Number);
    RandomVariable rv2 = std::get<RandomVariable>(context2->scalars["i"]);
    BOOST_CHECK(rv2.deterministic());
    BOOST_CHECK_CLOSE(rv2.at(0), 2.0, tol);

    // do not find date
    auto context3 = QuantLib::ext::make_shared<Context>();
    context3->arrays["a"] = dates;
    context3->scalars["d"] = EventVec{nPaths, Date(15, June, 2020)};
    ScriptEngine engine3(parser.ast(), context3, model);
    BOOST_REQUIRE_NO_THROW(engine3.run());
    BOOST_REQUIRE(context3->scalars["i"].index() == ValueTypeWhich::Number);
    RandomVariable rv3 = std::get<RandomVariable>(context3->scalars["i"]);
    BOOST_CHECK(rv3.deterministic());
    BOOST_CHECK_CLOSE(rv3.at(0), 3.0, tol);

    // find date at index1 (from earlier date)
    auto context4 = QuantLib::ext::make_shared<Context>();
    context4->arrays["a"] = dates;
    context4->scalars["d"] = EventVec{nPaths, Date(2, May, 2019)};
    ScriptEngine engine4(parser.ast(), context4, model);
    BOOST_REQUIRE_NO_THROW(engine4.run());
    BOOST_REQUIRE(context4->scalars["i"].index() == ValueTypeWhich::Number);
    RandomVariable rv4 = std::get<RandomVariable>(context4->scalars["i"]);
    BOOST_CHECK(rv4.deterministic());
    BOOST_CHECK_CLOSE(rv4.at(0), 1.0, tol);

    // find date at index2 (from earlier date)
    auto context5 = QuantLib::ext::make_shared<Context>();
    context5->arrays["a"] = dates;
    context5->scalars["d"] = EventVec{nPaths, Date(2, June, 2020)};
    ScriptEngine engine5(parser.ast(), context5, model);
    BOOST_REQUIRE_NO_THROW(engine5.run());
    BOOST_REQUIRE(context5->scalars["i"].index() == ValueTypeWhich::Number);
    RandomVariable rv5 = std::get<RandomVariable>(context5->scalars["i"]);
    BOOST_CHECK(rv5.deterministic());
    BOOST_CHECK_CLOSE(rv5.at(0), 2.0, tol);
}

BOOST_AUTO_TEST_CASE(testFwdCompFunction) {
    BOOST_TEST_MESSAGE("Testing FWDCOMP() function");

    Date ref(7, May, 2019);
    Settings::instance().evaluationDate() = ref;

    std::string script = "NUMBER rate;\n"
                         "rate = FWDCOMP(underlying, obs, start, end, spread, gearing);\n";
    ScriptParser parser(script);
    BOOST_REQUIRE(parser.success());
    BOOST_TEST_MESSAGE("Parsing successful, AST:\n" << to_string(parser.ast()));

    constexpr Size nPaths = 10; // does not matter, we use a model with deterministic rates below

    Handle<YieldTermStructure> yts(
        QuantLib::ext::make_shared<FlatForward>(ref, 0.02, ActualActual(ActualActual::ISDA)));
    auto on = QuantLib::ext::make_shared<Eonia>(yts);

    Date start = Date(10, October, 2018);
    Date end = Date(10, October, 2019);
    std::string indexName = "EUR-EONIA";
    Real spread = 0.0;
    Real gearing = 1.0;

    std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<InterestRateIndex>>> irIndices;
    irIndices.push_back(std::make_pair(indexName, on));
    Model::Params params;
    params.regressionOrder = 1;
    auto model = QuantLib::ext::make_shared<BlackScholes>(
        Model::Type::MC, nPaths, std::vector<std::string>{"EUR"}, std::vector<Handle<YieldTermStructure>>{yts},
        std::vector<Handle<Quote>>(), irIndices,
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<ZeroInflationIndex>>>(),
        std::vector<std::string>(), std::vector<std::string>(), std::set<std::string>{"EUR"},
        std::map<std::pair<std::string, std::string>, Handle<QuantExt::CorrelationTermStructure>>(), std::set<Date>{},
        0, std::set<Date>{}, QuantLib::ext::make_shared<IborFallbackConfig>(IborFallbackConfig::defaultConfig()), "ATM",
        std::map<std::string, std::vector<Real>>(), params);
    model->setModel(Handle<AssetModelWrapper>(ext::make_shared<AssetModelWrapper>()));

    auto context = QuantLib::ext::make_shared<Context>();
    context->scalars["underlying"] = IndexVec{nPaths, indexName};
    context->scalars["obs"] = EventVec{nPaths, start};
    context->scalars["start"] = EventVec{nPaths, start};
    context->scalars["end"] = EventVec{nPaths, end};
    context->scalars["spread"] = RandomVariable(nPaths, spread);
    context->scalars["gearing"] = RandomVariable(nPaths, gearing);

    QuantExt::OvernightIndexedCoupon coupon(end, 1.0, start, end, on, gearing, spread);

    auto indexInfo = QuantLib::ext::make_shared<StaticAnalyser>(parser.ast(), context);
    BOOST_REQUIRE_NO_THROW(indexInfo->run(););
    BOOST_REQUIRE_EQUAL(indexInfo->fwdCompAvgFixingDates().size(), 1);
    BOOST_REQUIRE(indexInfo->fwdCompAvgFixingDates().at(indexName).size() == coupon.fixingDates().size());
    Size i = 0;
    for (auto const& f : indexInfo->fwdCompAvgFixingDates().at(indexName)) {
        BOOST_CHECK_EQUAL(f, coupon.fixingDates()[i++]);
    }
    BOOST_REQUIRE_EQUAL(indexInfo->fwdCompAvgEvalDates().size(), 1);
    BOOST_REQUIRE_EQUAL(indexInfo->fwdCompAvgStartEndDates().size(), 1);
    BOOST_REQUIRE_EQUAL(indexInfo->fwdCompAvgEvalDates().at(indexName).size(), 1);
    BOOST_CHECK_EQUAL(*indexInfo->fwdCompAvgEvalDates().at(indexName).begin(), start);
    BOOST_REQUIRE_EQUAL(indexInfo->fwdCompAvgStartEndDates().size(), 1);
    BOOST_REQUIRE_EQUAL(indexInfo->fwdCompAvgStartEndDates().at(indexName).size(), 2);
    auto it = indexInfo->fwdCompAvgStartEndDates().at(indexName).begin();
    BOOST_CHECK_EQUAL(*it++, start);
    BOOST_CHECK_EQUAL(*it, end);

    for (auto const& d : indexInfo->fwdCompAvgFixingDates().at(indexName)) {
        on->addFixing(d, 0.01);
    }

    ScriptEngine engine(parser.ast(), context, model);
    BOOST_REQUIRE_NO_THROW(engine.run());
    BOOST_REQUIRE(context->scalars["rate"].index() == ValueTypeWhich::Number);
    RandomVariable rv = std::get<RandomVariable>(context->scalars["rate"]);
    BOOST_TEST_MESSAGE("rate from engine = " << rv.at(0) << " rate from coupon = " << coupon.rate());
    BOOST_CHECK_CLOSE(rv.at(0), coupon.rate(), 1E-10);
}

BOOST_AUTO_TEST_CASE(testProbFunctions) {
    BOOST_TEST_MESSAGE("Testing ABOVEPROB(), BELOWPROB() functions");

    Date ref(7, May, 2019);
    Settings::instance().evaluationDate() = ref;

    std::string script = "AboveProb = ABOVEPROB(Underlying, Date1, Date2, BarrierUp);\n"
                         "BelowProb = BELOWPROB(Underlying, Date1, Date2, BarrierDown);\n";
    ScriptParser parser(script);
    BOOST_REQUIRE(parser.success());
    BOOST_TEST_MESSAGE("Parsing successful, AST:\n" << to_string(parser.ast()));

    Size nPaths = 10000;

    Real s0 = 100.0;
    Real vol = 0.10;
    Date date1(7, May, 2020);
    Date date2(7, December, 2020);
    Real barrierUp = 110.0;
    Real barrierDown = 80.0;

    auto context = QuantLib::ext::make_shared<Context>();
    context->scalars["Underlying"] = IndexVec{nPaths, "EQ-Dummy"};
    context->scalars["Date1"] = EventVec{nPaths, date1};
    context->scalars["Date2"] = EventVec{nPaths, date2};
    context->scalars["BarrierUp"] = RandomVariable(nPaths, barrierUp);
    context->scalars["BarrierDown"] = RandomVariable(nPaths, barrierDown);
    context->scalars["AboveProb"] = RandomVariable(nPaths, barrierUp);
    context->scalars["BelowProb"] = RandomVariable(nPaths, barrierDown);

    Handle<YieldTermStructure> yts0(
        QuantLib::ext::make_shared<FlatForward>(ref, 0.0, ActualActual(ActualActual::ISDA)));
    Handle<BlackVolTermStructure> volts(
        QuantLib::ext::make_shared<BlackConstantVol>(ref, NullCalendar(), vol, ActualActual(ActualActual::ISDA)));
    auto process = QuantLib::ext::make_shared<GeneralizedBlackScholesProcess>(
        Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(s0)), yts0, yts0, volts);
    std::set<Date> simulationDates = {date1, date2};
    Model::Params params;
    params.regressionOrder = 1;
    auto model = QuantLib::ext::make_shared<BlackScholes>(
        Model::Type::MC, nPaths, "USD", yts0, "EQ-Dummy", "USD", simulationDates, 1, std::set<Date>{},
        QuantLib::ext::make_shared<IborFallbackConfig>(IborFallbackConfig::defaultConfig()), "ATM", std::vector<Real>(),
        params);
    model->setModel(BlackScholesModelBuilder(yts0, process, simulationDates, std::set<Date>(), 1).model());

    ScriptEngine engine(parser.ast(), context, model);
    BOOST_REQUIRE_NO_THROW(engine.run());
    BOOST_REQUIRE(context->scalars["AboveProb"].index() == ValueTypeWhich::Number);
    BOOST_REQUIRE(context->scalars["BelowProb"].index() == ValueTypeWhich::Number);
    RandomVariable rvAbove = std::get<RandomVariable>(context->scalars["AboveProb"]);
    RandomVariable rvBelow = std::get<RandomVariable>(context->scalars["BelowProb"]);
    BOOST_REQUIRE(rvAbove.size() == nPaths);
    BOOST_REQUIRE(rvBelow.size() == nPaths);

    Real avgAbove = expectation(rvAbove).at(0);
    Real avgBelow = expectation(rvBelow).at(0);
    BOOST_TEST_MESSAGE("prob estimation using ABOVEPROB(), BELOWPROB(): " << avgAbove << " (above), " << avgBelow
                                                                          << " (below)");

    // compute the probs using MC + a brute force check on a "fine" time grid
    Size timeSteps = 500;
    std::vector<Real> times;
    Real t0 = process->riskFreeRate()->timeFromReference(date1);
    Real t1 = process->riskFreeRate()->timeFromReference(date2);
    times.push_back(t0);
    for (Size i = 0; i < timeSteps; ++i) {
        times.push_back(t0 + (t1 - t0) * static_cast<Real>(i + 1) / static_cast<Real>(timeSteps));
    }
    TimeGrid timeGrid(times.begin(), times.end());
    auto pg = makeMultiPathGenerator(SobolBrownianBridge, process, timeGrid, SobolBrownianGenerator::Steps);
    double avgAbove2 = 0.0, avgBelow2 = 0.0;
    for (Size path = 0; path < nPaths; ++path) {
        MultiPath p = pg->next().value;
        // brute force check for barrier hit on time grid
        bool hitAbove = false, hitBelow = false;
        for (Size i = 1; i < timeGrid.size(); ++i) {
            if (p[0][i] > barrierUp)
                hitAbove = true;
            else if (p[0][i] < barrierDown)
                hitBelow = true;
        }
        if (hitAbove)
            avgAbove2 += 1.0 / static_cast<Real>(nPaths);
        if (hitBelow)
            avgBelow2 += 1.0 / static_cast<Real>(nPaths);
    }
    BOOST_TEST_MESSAGE("prob estimation using MC (timeSteps=" << timeSteps << "): " << avgAbove2 << " (above), "
                                                              << avgBelow2 << " (below)");
    BOOST_CHECK_CLOSE(avgAbove, avgAbove2, 5.0);
    BOOST_CHECK_CLOSE(avgBelow, avgBelow2, 5.0);

    // compute the probs using an analytical formula on the start and end point
    std::vector<Real> times2 = {t0, t1};
    TimeGrid timeGrid2(times2.begin(), times2.end());
    auto pg2 = makeMultiPathGenerator(SobolBrownianBridge, process, timeGrid2, SobolBrownianGenerator::Steps);
    double checkAvgAbove = 0.0, checkAvgBelow = 0.0;
    for (Size path = 0; path < nPaths; ++path) {
        MultiPath p = pg2->next().value;
        Real v1 = p[0][1], v2 = p[0][2];
        Real pAbove, pBelow;
        if (v1 > barrierUp || v2 > barrierUp)
            pAbove = 1.0;
        else
            pAbove = std::exp(-2.0 / (vol * vol * (t1 - t0)) * std::log(v1 / barrierUp) * std::log(v2 / barrierUp));
        if (v1 < barrierDown || v2 < barrierDown)
            pBelow = 1.0;
        else
            pBelow = std::exp(-2.0 / (vol * vol * (t1 - t0)) * std::log(v1 / barrierDown) * std::log(v2 / barrierDown));
        checkAvgAbove += pAbove / static_cast<Real>(nPaths);
        checkAvgBelow += pBelow / static_cast<Real>(nPaths);
    }
    BOOST_TEST_MESSAGE("prob estimation using MC + analytical formula for endpoints: " << checkAvgAbove << " (above), "
                                                                                       << checkAvgBelow << " (below)");
    BOOST_CHECK_CLOSE(avgAbove, checkAvgAbove, 1.0E-4);
    BOOST_CHECK_CLOSE(avgBelow, checkAvgBelow, 1.0E-4);
}

BOOST_AUTO_TEST_CASE(testEuropeanOption) {
    BOOST_TEST_MESSAGE("Testing european option...");

    Date ref(7, May, 2019);
    Settings::instance().evaluationDate() = ref;

    std::string script = "Option = Quantity * PAY(max( PutCall * (Underlying(Expiry) - Strike), 0 ),\n"
                         "                        Expiry, Settlement, PayCcy);";
    ScriptParser parser(script);
    BOOST_REQUIRE(parser.success());
    BOOST_TEST_MESSAGE("Parsing successful, AST:\n" << to_string(parser.ast()));

    Real s0 = 100.0;
    Real vol = 0.18;
    Real rate = 0.02;
    Real quantity = 10.0;
    Real putcall = 1.0;
    Real strike = 100.0;
    Date expiry(7, May, 2020);
    Date settlement(9, May, 2020);

    constexpr Size nPaths = 50000;

    auto context = QuantLib::ext::make_shared<Context>();
    context->scalars["Quantity"] = RandomVariable(nPaths, quantity);
    context->scalars["PutCall"] = RandomVariable(nPaths, putcall);
    context->scalars["Strike"] = RandomVariable(nPaths, strike);
    context->scalars["Underlying"] = IndexVec{nPaths, "EQ-SP5"};
    context->scalars["Expiry"] = EventVec{nPaths, expiry};
    context->scalars["Settlement"] = EventVec{nPaths, settlement};
    context->scalars["PayCcy"] = CurrencyVec{nPaths, "USD"};
    context->scalars["Option"] = RandomVariable(nPaths, 0.0);

    auto indexInfo = QuantLib::ext::make_shared<StaticAnalyser>(parser.ast(), context);
    BOOST_REQUIRE_NO_THROW(indexInfo->run());
    BOOST_REQUIRE_EQUAL(indexInfo->indexEvalDates().size(), 1);
    BOOST_CHECK_EQUAL(indexInfo->indexEvalDates().begin()->first, "EQ-SP5");
    BOOST_CHECK_EQUAL(indexInfo->indexEvalDates().begin()->second.size(), 1);
    BOOST_CHECK_EQUAL(*indexInfo->indexEvalDates().begin()->second.begin(), expiry);
    BOOST_REQUIRE_EQUAL(indexInfo->payObsDates().size(), 1);
    BOOST_CHECK_EQUAL(indexInfo->payObsDates().begin()->first, "USD");
    BOOST_CHECK_EQUAL(indexInfo->payObsDates().begin()->second.size(), 1);
    BOOST_CHECK_EQUAL(*indexInfo->payObsDates().begin()->second.begin(), expiry);
    BOOST_REQUIRE_EQUAL(indexInfo->payPayDates().size(), 1);
    BOOST_CHECK_EQUAL(indexInfo->payPayDates().begin()->first, "USD");
    BOOST_CHECK_EQUAL(indexInfo->payPayDates().begin()->second.size(), 1);
    BOOST_CHECK_EQUAL(*indexInfo->payPayDates().begin()->second.begin(), settlement);
    BOOST_CHECK(indexInfo->regressionDates().empty());

    Handle<YieldTermStructure> yts(
        QuantLib::ext::make_shared<FlatForward>(ref, rate, ActualActual(ActualActual::ISDA)));
    Handle<YieldTermStructure> yts0(
        QuantLib::ext::make_shared<FlatForward>(ref, 0.0, ActualActual(ActualActual::ISDA)));
    Handle<BlackVolTermStructure> volts(
        QuantLib::ext::make_shared<BlackConstantVol>(ref, NullCalendar(), vol, ActualActual(ActualActual::ISDA)));
    auto process = QuantLib::ext::make_shared<GeneralizedBlackScholesProcess>(
        Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(s0)), yts0, yts, volts);

    // compile the sim and pay dates required by the BS model ctor below
    std::set<Date> simulationDates, payDates;
    for (auto const& s : indexInfo->indexEvalDates())
        simulationDates.insert(s.second.begin(), s.second.end());
    for (auto const& s : indexInfo->payObsDates())
        simulationDates.insert(s.second.begin(), s.second.end());
    simulationDates.insert(indexInfo->regressionDates().begin(), indexInfo->regressionDates().end());
    for (auto const& s : indexInfo->payPayDates())
        payDates.insert(s.second.begin(), s.second.end());

    unsigned long long timer = QuantExt::os::nanosecondsClock();
    Model::Params params;
    params.regressionOrder = 6;
    auto model = QuantLib::ext::make_shared<BlackScholes>(
        Model::Type::MC, nPaths, "USD", yts, "EQ-SP5", "USD", simulationDates, 1, std::set<Date>{},
        QuantLib::ext::make_shared<IborFallbackConfig>(IborFallbackConfig::defaultConfig()), "ATM", std::vector<Real>(),
        params);
    model->setModel(BlackScholesModelBuilder(yts, process, simulationDates, payDates, 1).model());
    ScriptEngine engine(parser.ast(), context, model);
    BOOST_REQUIRE_NO_THROW(engine.run());
    BOOST_REQUIRE(context->scalars["Option"].index() == ValueTypeWhich::Number);
    RandomVariable rv = std::get<RandomVariable>(context->scalars["Option"]);
    BOOST_REQUIRE(rv.size() == nPaths);
    Real avg = expectation(rv).at(0);
    timer = QuantExt::os::nanosecondsClock() - timer;
    BOOST_TEST_MESSAGE("option value estimation " << avg << " (timing " << timer * 1e-9 << "s)");

    // hardcoded version of the script
    timer = QuantExt::os::nanosecondsClock();
    std::vector<Real> times;
    times.push_back(process->riskFreeRate()->timeFromReference(expiry));
    auto pg = makeMultiPathGenerator(SobolBrownianBridge, process, TimeGrid(times.begin(), times.end()),
                                     SobolBrownianGenerator::Steps);
    double avg2 = 0.0;
    for (Size path = 0; path < nPaths; ++path) {
        MultiPath p = pg->next().value;
        Real v = quantity * std::max(putcall * (p[0][1] - strike), 0.0);
        avg2 += v;
    }
    avg2 *= process->riskFreeRate()->discount(settlement) / static_cast<double>(nPaths);
    timer = QuantExt::os::nanosecondsClock() - timer;
    BOOST_TEST_MESSAGE("result with hardcoded script " << avg2 << " (timing " << timer * 1e-9
                                                       << "s)");
    BOOST_CHECK_CLOSE(avg, avg2, 1E-10);

    // analytical computation
    double expected =
        quantity * blackFormula(Option::Call, s0, s0 / yts->discount(expiry),
                                vol * std::sqrt(yts->timeFromReference(expiry)), yts->discount(settlement));
    BOOST_TEST_MESSAGE("option value expected " << expected);
    BOOST_CHECK_CLOSE(avg, expected, 0.1);
}

BOOST_AUTO_TEST_CASE(testAmericanOption) {
    BOOST_TEST_MESSAGE("Testing american option...");

    Date ref(7, May, 2019);
    Settings::instance().evaluationDate() = ref;

    std::string script = "NUMBER Exercise;\n"
                         "NUMBER i;\n"
                         "FOR i IN (SIZE(Expiry), 1, -1) DO\n"
                         "    Exercise = PAY( PutCall * (Underlying(Expiry[i]) - Strike),\n"
                         "                    Expiry[i], Settlement[i], PayCcy );\n"
                         "    IF Exercise > NPV( Option, Expiry[i], Exercise > 0 ) AND Exercise > 0 THEN\n"
                         "        Option = Exercise;\n"
                         "    END;\n"
                         "END;\n"
                         "Option = Quantity * Option;\n";

    ScriptParser parser(script);
    BOOST_REQUIRE(parser.success());
    BOOST_TEST_MESSAGE("Parsing successful, AST:\n" << to_string(parser.ast()));

    Real s0 = 100.0;
    Real vol = 0.18;
    Real rate = 0.01;
    Real quantity = 10.0;
    Real putcall = -1.0;
    Real strike = 100.0;

    constexpr Size nPaths = 100000;

    Schedule expirySchedule(Date(8, May, 2019), Date(9, May, 2020), 1 * Weeks, NullCalendar(), Unadjusted, Unadjusted,
                            DateGeneration::Forward, false);
    std::vector<ValueType> expiryDates, settlDates;
    for (auto const& d : expirySchedule.dates()) {
        expiryDates.push_back(EventVec{nPaths, d});
        settlDates.push_back(EventVec{nPaths, d /* + 2*/}); // for comparison with fd engine set settlment = expiry
    }

    auto context = QuantLib::ext::make_shared<Context>();
    context->scalars["Quantity"] = RandomVariable(nPaths, quantity);
    context->scalars["PutCall"] = RandomVariable(nPaths, putcall);
    context->scalars["Strike"] = RandomVariable(nPaths, strike);
    context->scalars["Underlying"] = IndexVec{nPaths, "EQ-SP5"};
    context->arrays["Expiry"] = expiryDates;
    context->arrays["Settlement"] = settlDates;
    context->scalars["PayCcy"] = CurrencyVec{nPaths, "USD"};
    context->scalars["Option"] = RandomVariable(nPaths, 0.0);

    auto indexInfo = QuantLib::ext::make_shared<StaticAnalyser>(parser.ast(), context);
    BOOST_REQUIRE_NO_THROW(indexInfo->run());

    // compile the sim and pay dates required by the BS model ctor below
    std::set<Date> simulationDates, payDates;
    for (auto const& s : indexInfo->indexEvalDates())
        simulationDates.insert(s.second.begin(), s.second.end());
    for (auto const& s : indexInfo->payObsDates())
        simulationDates.insert(s.second.begin(), s.second.end());
    simulationDates.insert(indexInfo->regressionDates().begin(), indexInfo->regressionDates().end());
    for (auto const& s : indexInfo->payPayDates())
        payDates.insert(s.second.begin(), s.second.end());

    BOOST_REQUIRE_EQUAL(simulationDates.size(), expiryDates.size());

    Handle<YieldTermStructure> yts(
        QuantLib::ext::make_shared<FlatForward>(ref, rate, ActualActual(ActualActual::ISDA)));
    Handle<YieldTermStructure> yts0(
        QuantLib::ext::make_shared<FlatForward>(ref, 0.0, ActualActual(ActualActual::ISDA)));
    Handle<BlackVolTermStructure> volts(
        QuantLib::ext::make_shared<BlackConstantVol>(ref, NullCalendar(), vol, ActualActual(ActualActual::ISDA)));
    auto process = QuantLib::ext::make_shared<GeneralizedBlackScholesProcess>(
        Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(s0)), yts0, yts, volts);

    unsigned long long timer = QuantExt::os::nanosecondsClock();
    Model::Params params;
    params.regressionOrder = 6;
    auto model = QuantLib::ext::make_shared<BlackScholes>(
        Model::Type::MC, nPaths, "USD", yts, "EQ-SP5", "USD", simulationDates,1, std::set<Date>{},
        QuantLib::ext::make_shared<IborFallbackConfig>(IborFallbackConfig::defaultConfig()), "ATM", std::vector<Real>(),
        params);
    model->setModel(BlackScholesModelBuilder(yts, process, simulationDates, payDates, 1).model());
    ScriptEngine engine(parser.ast(), context, model);
    BOOST_REQUIRE_NO_THROW(engine.run());
    BOOST_TEST_MESSAGE(*context);
    BOOST_REQUIRE(context->scalars["Option"].index() == ValueTypeWhich::Number);
    RandomVariable rv = std::get<RandomVariable>(context->scalars["Option"]);
    BOOST_REQUIRE(rv.size() == nPaths);
    Real avg = expectation(rv).at(0);
    timer = QuantExt::os::nanosecondsClock() - timer;
    BOOST_TEST_MESSAGE("option value estimation " << avg << " (timing " << timer * 1e-9 << "s)");

    // compare with result from fd engine
    auto fdEngine = QuantLib::ext::make_shared<FdBlackScholesVanillaEngine>(process, 100, 100);
    VanillaOption option(
        QuantLib::ext::make_shared<PlainVanillaPayoff>(putcall > 0.0 ? Option::Call : Option::Put, strike),
        QuantLib::ext::make_shared<AmericanExercise>(ref, expirySchedule.dates().back()));
    option.setPricingEngine(fdEngine);
    timer = QuantExt::os::nanosecondsClock();
    Real fdNpv = option.NPV() * quantity;
    timer = QuantExt::os::nanosecondsClock() - timer;
    BOOST_TEST_MESSAGE("fd engine result " << fdNpv << " (timing " << timer * 1e-9 << "s)");
    BOOST_CHECK_CLOSE(avg, fdNpv, 5.0);
}

void testAmericanOptionHeston(Model::Type modelType, std::string script) {
    Date ref(7, May, 2019);
    Settings::instance().evaluationDate() = ref;

    ScriptParser parser(script);
    BOOST_REQUIRE(parser.success());
    BOOST_TEST_MESSAGE("Parsing successful, AST:\n" << to_string(parser.ast()));

    Real blackVol = 0.15;
    Real s0 = 4338;
    Real theta = 0.03;
    Real kappa = 19;
    Real sigma = 2.4;
    Real rho = -0.6;
    Real v0 = 0.03;
    BOOST_TEST_MESSAGE("Feller: " << 2.0 * theta * kappa / (sigma*sigma));

    std::vector<Real> initialValues = {theta, kappa, sigma, rho, v0};
    std::vector<bool> fixedValues(5, true);

    Real rate = 0.01;
    Real quantity = 10.0;
    Real putcall = -1.0;
    Real strike = 4350;

    std::vector<Real> calibrationStrikes = { 4350 };

    Size nSteps = 50;
    constexpr Size nPaths = 100000;
    // FD specification for the benchmark QuantLib engine
    Size xGrid = 100;
    Size vGrid = 100;
    Size dampingSteps = 0;
    FdmSchemeDesc scheme = FdmSchemeDesc::Hundsdorfer();

    Size modelSize = modelType == Model::Type::MC ? nPaths : xGrid * vGrid;
    Model::Params params;
    params.regressionOrder = 6;
    params.stateGridPoints = xGrid;
    params.varianceStateGridPoints = vGrid;

    Schedule expirySchedule(Date(8, May, 2019), Date(9, May, 2020), 1 * Weeks, NullCalendar(), Unadjusted, Unadjusted,
                            DateGeneration::Forward, false);
    std::vector<ValueType> expiryDates, settlDates;
    for (auto const& d : expirySchedule.dates()) {
        expiryDates.push_back(EventVec{modelSize, d});
        settlDates.push_back(EventVec{modelSize, d /* + 2*/}); // for comparison with fd engine set settlment = expiry
    }
    BOOST_TEST_MESSAGE("expiry schedule size: " <<  expirySchedule.dates().size());
    
    auto context = QuantLib::ext::make_shared<Context>();
    context->scalars["Quantity"] = RandomVariable(modelSize, quantity);
    context->scalars["PutCall"] = RandomVariable(modelSize, putcall);
    context->scalars["Strike"] = RandomVariable(modelSize, strike);
    context->scalars["Underlying"] = IndexVec{modelSize, "EQ-STOXX"};
    context->arrays["Expiry"] = expiryDates;
    context->arrays["Settlement"] = settlDates;
    context->scalars["PayCcy"] = CurrencyVec{modelSize, "EUR"};
    context->scalars["Option"] = RandomVariable(modelSize, 0.0);

    auto indexInfo = QuantLib::ext::make_shared<StaticAnalyser>(parser.ast(), context);
    BOOST_REQUIRE_NO_THROW(indexInfo->run());

    // compile the sim and pay dates required by the model ctor below
    std::set<Date> simulationDates, payDates;
    for (auto const& s : indexInfo->indexEvalDates())
        simulationDates.insert(s.second.begin(), s.second.end());
    for (auto const& s : indexInfo->payObsDates())
        simulationDates.insert(s.second.begin(), s.second.end());
    simulationDates.insert(indexInfo->regressionDates().begin(), indexInfo->regressionDates().end());
    for (auto const& s : indexInfo->payPayDates())
        payDates.insert(s.second.begin(), s.second.end());

    BOOST_REQUIRE_EQUAL(simulationDates.size(), expiryDates.size());

    Handle<YieldTermStructure> yts(
        QuantLib::ext::make_shared<FlatForward>(ref, rate, ActualActual(ActualActual::ISDA)));
    Handle<YieldTermStructure> yts0(
        QuantLib::ext::make_shared<FlatForward>(ref, 0.0, ActualActual(ActualActual::ISDA)));
    Handle<BlackVolTermStructure> volts(
        QuantLib::ext::make_shared<BlackConstantVol>(ref, NullCalendar(), blackVol, ActualActual(ActualActual::ISDA)));
    auto bsProcess = QuantLib::ext::make_shared<GeneralizedBlackScholesProcess>(
        Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(s0)), yts0, yts, volts);

    unsigned long long timer = QuantExt::os::nanosecondsClock();
    auto modelBuilder = QuantLib::ext::make_shared<HestonModelBuilder>(
        "EQ-STOXX", yts, bsProcess, simulationDates, std::set<Date>{}, nSteps, std::vector<Period>(),
        std::vector<Real>(), std::vector<Period>(), initialValues, fixedValues, "None");
    auto model = QuantLib::ext::make_shared<Heston>(
        modelType, modelSize, "EUR", yts, "EQ-STOXX", "EUR", simulationDates, nSteps, std::set<Date>{},
        QuantLib::ext::make_shared<IborFallbackConfig>(IborFallbackConfig::defaultConfig()), "Smile",
        calibrationStrikes, params);
    model->setModel(modelBuilder->model());

    ScriptEngine engine(parser.ast(), context, model);
    BOOST_REQUIRE_NO_THROW(engine.run());
    BOOST_TEST_MESSAGE(*context);
    BOOST_REQUIRE(context->scalars["Option"].index() == ValueTypeWhich::Number);
    RandomVariable rv = std::get<RandomVariable>(context->scalars["Option"]);
    BOOST_REQUIRE(rv.size() == modelSize);
    Real avg = model->extractT0Result(rv);    
    timer = QuantExt::os::nanosecondsClock() - timer;
    BOOST_TEST_MESSAGE("option value estimation " << avg << " (timing " << timer * 1e-9 << "s)");
    
    // compare with result from fd engine
    auto hestonProcess = modelBuilder->model()->hestonProcesses().front();
    auto hestonModel = QuantLib::ext::make_shared<HestonModel>(hestonProcess);
    auto fdEngine = QuantLib::ext::make_shared<FdHestonVanillaEngine>(hestonModel, nSteps, xGrid, vGrid, dampingSteps, scheme);
    
    VanillaOption option(
        QuantLib::ext::make_shared<PlainVanillaPayoff>(putcall > 0.0 ? Option::Call : Option::Put, strike),
        QuantLib::ext::make_shared<AmericanExercise>(ref, expirySchedule.dates().back()));
    option.setPricingEngine(fdEngine);
    timer = QuantExt::os::nanosecondsClock();
    Real fdNpv = option.NPV() * quantity;
    timer = QuantExt::os::nanosecondsClock() - timer;
    BOOST_TEST_MESSAGE("fd engine result " << fdNpv << " (timing " << timer * 1e-9 << "s)");
    BOOST_CHECK_CLOSE(avg, fdNpv, 1.0);
}

BOOST_AUTO_TEST_CASE(testAmericanOptionHestonMC) {
    BOOST_TEST_MESSAGE("Testing American option with Heston model using MC vs QuantLib FD engine...");

    std::string scriptMC = "NUMBER Payoff;\n"
                           "NUMBER i;\n"
                           "FOR i IN (SIZE(Expiry), 1, -1) DO\n"
                           "    Payoff = PAY( PutCall * (Underlying(Expiry[i]) - Strike),\n"
                           "                    Expiry[i], Settlement[i], PayCcy );\n"
                           "    IF Payoff > NPV( Option, Expiry[i], Payoff > 0 ) AND Payoff > 0 THEN\n"
                           "        Option = Payoff;\n"
                           "    END;\n"
                           "END;\n"
                           "Option = Quantity * Option;\n";

    testAmericanOptionHeston(Model::Type::MC, scriptMC);
}

BOOST_AUTO_TEST_CASE(testAmericanOptionHestonFD) {
    BOOST_TEST_MESSAGE("Testing American option with Heston model using FD vs QuantLib FD engine...");

    std::string scriptFD = "NUMBER Payoff;\n"
                           "NUMBER i;\n"
                           "NUMBER ContinuationValue;\n"
                           "Option = 0 * Underlying(Expiry[SIZE(Expiry)]);"
                           "FOR i IN (SIZE(Expiry), 1, -1) DO\n"
                           "    Payoff = PAY( PutCall * (Underlying(Expiry[i]) - Strike),\n"
                           "                    Expiry[i], Settlement[i], PayCcy );\n"
                           "    ContinuationValue = NPV( Option, Expiry[i] );\n"
                           "    IF Payoff > ContinuationValue AND Payoff > 0 THEN\n"
                           "        Option = Payoff;\n"
                           "    ELSE \n"
                           "        Option = ContinuationValue; \n"
                           "    END;\n"
                           "END;\n"
                           "Option = Quantity * Option;\n";

    testAmericanOptionHeston(Model::Type::FD, scriptFD);
}

void logMesh(const QuantLib::ext::shared_ptr<FdmMesher>& mesher, const std::string& label) {
  BOOST_TEST_MESSAGE(label);
  std::vector<Real> x, y;
    x.reserve(mesher->layout()->dim()[0]);
    y.reserve(mesher->layout()->dim()[1]);
    for (const auto& iter : *mesher->layout()) {
        if (iter.coordinates()[1] == 0U)
            x.push_back(mesher->location(iter, 0));
        if (iter.coordinates()[0] == 0U)
            y.push_back(mesher->location(iter, 1));
    }
    for (Size i = 0; i < x.size(); ++i) {
        BOOST_TEST_MESSAGE(label << " x " << i << " " << x[i]);
    }
    for (Size i = 0; i < y.size(); ++i) {
        BOOST_TEST_MESSAGE(label << " y " << i << " " << y[i]);
    }
}

void testEuropeanOptionHeston(Model::Type modelType) {
  
    BOOST_REQUIRE(modelType == Model::Type::MC || modelType == Model::Type::FD);

    Date ref(7, May, 2019);
    Settings::instance().evaluationDate() = ref;

    std::string script = "Option = Quantity * PAY(max( PutCall * (Underlying(Expiry) - Strike), 0 ),\n"
                         "                        Expiry, Settlement, PayCcy);";

    std::vector<Real> calibrationStrikes = { 4350 };
    
    ScriptParser parser(script);
	
    BOOST_REQUIRE(parser.success());
    BOOST_TEST_MESSAGE("Parsing successful, AST:\n" << to_string(parser.ast()));

    Real blackVol = 0.15;
    Real s0 = 4338;
    Real theta = 0.03;
    Real kappa = 19;
    Real sigma = 2.4;
    Real rho = -0.6;
    Real v0 = 0.03;
    BOOST_TEST_MESSAGE("Feller: " << 2.0 * theta * kappa / (sigma*sigma));

    std::vector<Real> initialValues = {theta, kappa, sigma, rho, v0};
    std::vector<bool> fixedValues(5, true);

    Real rate = 0.01; // 0.01
    Real quantity = 10.0;
    Real putcall = -1.0;
    Real strike = 4350;
    Date expiry(7, May, 2020);
    Date settlement(9, May, 2020);

    Size nSteps = 50;
    constexpr Size nPaths = 100000;
    
    // FD specification for the benchmark QuantLib engine
    Size xGrid = 100; 
    Size vGrid = 100; 
    Size dampingSteps = 0;
    FdmSchemeDesc scheme = FdmSchemeDesc::Hundsdorfer();

    Size modelSize = modelType == Model::Type::MC ? nPaths : xGrid * vGrid;
    Model::Params params;
    params.regressionOrder = 6;
    params.stateGridPoints = xGrid;
    params.varianceStateGridPoints = vGrid;

    auto context = QuantLib::ext::make_shared<Context>();
    context->scalars["Quantity"] = RandomVariable(modelSize, quantity);
    context->scalars["PutCall"] = RandomVariable(modelSize, putcall);
    context->scalars["Strike"] = RandomVariable(modelSize, strike);
    context->scalars["Underlying"] = IndexVec{modelSize, "EQ-STOXX"};
    context->scalars["Expiry"] = EventVec{modelSize, expiry};
    context->scalars["Settlement"] = EventVec{modelSize, settlement};
    context->scalars["PayCcy"] = CurrencyVec{modelSize, "EUR"};
    context->scalars["Option"] = RandomVariable(modelSize, 0.0);

    auto indexInfo = QuantLib::ext::make_shared<StaticAnalyser>(parser.ast(), context);
    BOOST_REQUIRE_NO_THROW(indexInfo->run());
    BOOST_REQUIRE_EQUAL(indexInfo->indexEvalDates().size(), 1);
    BOOST_CHECK_EQUAL(indexInfo->indexEvalDates().begin()->first, "EQ-STOXX");
    BOOST_CHECK_EQUAL(indexInfo->indexEvalDates().begin()->second.size(), 1);
    BOOST_CHECK_EQUAL(*indexInfo->indexEvalDates().begin()->second.begin(), expiry);
    BOOST_REQUIRE_EQUAL(indexInfo->payObsDates().size(), 1);
    BOOST_CHECK_EQUAL(indexInfo->payObsDates().begin()->first, "EUR");
    BOOST_CHECK_EQUAL(indexInfo->payObsDates().begin()->second.size(), 1);
    BOOST_CHECK_EQUAL(*indexInfo->payObsDates().begin()->second.begin(), expiry);
    BOOST_REQUIRE_EQUAL(indexInfo->payPayDates().size(), 1);
    BOOST_CHECK_EQUAL(indexInfo->payPayDates().begin()->first, "EUR");
    BOOST_CHECK_EQUAL(indexInfo->payPayDates().begin()->second.size(), 1);
    BOOST_CHECK_EQUAL(*indexInfo->payPayDates().begin()->second.begin(), settlement);
    BOOST_CHECK(indexInfo->regressionDates().empty());

    Handle<YieldTermStructure> yts(
        QuantLib::ext::make_shared<FlatForward>(ref, rate, ActualActual(ActualActual::ISDA)));
    Handle<YieldTermStructure> yts0(
        QuantLib::ext::make_shared<FlatForward>(ref, 0.0, ActualActual(ActualActual::ISDA)));
    Handle<BlackVolTermStructure> volts(
        QuantLib::ext::make_shared<BlackConstantVol>(ref, NullCalendar(), blackVol, ActualActual(ActualActual::ISDA)));
    auto bsProcess = QuantLib::ext::make_shared<GeneralizedBlackScholesProcess>(
        Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(s0)), yts0, yts, volts);

    // compile the sim and pay dates required by the BS model ctor below
    std::set<Date> simulationDates, payDates;
    for (auto const& s : indexInfo->indexEvalDates())
        simulationDates.insert(s.second.begin(), s.second.end());
    for (auto const& s : indexInfo->payObsDates())
        simulationDates.insert(s.second.begin(), s.second.end());
    simulationDates.insert(indexInfo->regressionDates().begin(), indexInfo->regressionDates().end());
    for (auto const& s : indexInfo->payPayDates())
        payDates.insert(s.second.begin(), s.second.end());

    unsigned long long timer = QuantExt::os::nanosecondsClock();

    auto iborFallbackConfig = QuantLib::ext::make_shared<IborFallbackConfig>(IborFallbackConfig::defaultConfig());
    auto modelBuilder = QuantLib::ext::make_shared<HestonModelBuilder>(
        "EQ-STOXX", yts, bsProcess, simulationDates, std::set<Date>(), nSteps, std::vector<Period>(),
        std::vector<Real>(), std::vector<Period>(), initialValues, fixedValues, "None");
    auto model =
        QuantLib::ext::make_shared<Heston>(modelType, modelSize, "EUR", yts, "EQ-STOXX", "EUR", simulationDates, nSteps,
                                           std::set<Date>{}, iborFallbackConfig, "Smile", calibrationStrikes, params);
    model->setModel(modelBuilder->model());

    ScriptEngine engine(parser.ast(), context, model);
    BOOST_REQUIRE_NO_THROW(engine.run());
    BOOST_TEST_MESSAGE(*context);
    BOOST_REQUIRE(context->scalars["Option"].index() == ValueTypeWhich::Number);
    RandomVariable rv = std::get<RandomVariable>(context->scalars["Option"]);
    BOOST_REQUIRE(rv.size() == modelSize);
    //Real avg = expectation(rv).at(0);
    Real avg = model->extractT0Result(rv);    
    timer = QuantExt::os::nanosecondsClock() - timer;
    BOOST_TEST_MESSAGE("option value estimation " << avg << " (timing " << timer * 1e-9 << "s)");
    
    // compare with result from fd engine
    auto hestonProcess = modelBuilder->model()->hestonProcesses().front();
    auto hestonModel = QuantLib::ext::make_shared<HestonModel>(hestonProcess);
    auto fdEngine = QuantLib::ext::make_shared<FdHestonVanillaEngine>(hestonModel, nSteps, xGrid, vGrid, dampingSteps, scheme);
    auto mcEngine = MakeMCEuropeanHestonEngine<PseudoRandom>(hestonProcess)
      .withStepsPerYear(nSteps)
      .withAntitheticVariate()
      .withSamples(nPaths)
      .withSeed(1234);
    
    VanillaOption option(
        QuantLib::ext::make_shared<PlainVanillaPayoff>(putcall > 0.0 ? Option::Call : Option::Put, strike),
        QuantLib::ext::make_shared<EuropeanExercise>(expiry));
    option.setPricingEngine(fdEngine);
    timer = QuantExt::os::nanosecondsClock();
    Real fdNpv = option.NPV() * quantity;
    timer = QuantExt::os::nanosecondsClock() - timer;
    
    Real tolerance = 1.0;

    BOOST_TEST_MESSAGE("fd engine result " << fdNpv << " (timing " << timer * 1e-9 << "s)");
    BOOST_CHECK_CLOSE(avg, fdNpv, tolerance);

    option.setPricingEngine(mcEngine);
    timer = QuantExt::os::nanosecondsClock();
    Real mcNpv = option.NPV() * quantity;
    timer = QuantExt::os::nanosecondsClock() - timer;
    BOOST_TEST_MESSAGE("ql mc engine result " << mcNpv << " (timing " << timer * 1e-9 << "s)");
    BOOST_CHECK_CLOSE(avg, mcNpv, tolerance);

    // logMesh(model->mesher(), "ST");
    // logMesh(fdEngine->mesher(), "QL");
}

BOOST_AUTO_TEST_CASE(testEuropeanOptionHestonMC) {
    BOOST_TEST_MESSAGE("Testing European option with Heston model using MC vs QuantLib FD pricer");
    testEuropeanOptionHeston(Model::Type::MC);
}

BOOST_AUTO_TEST_CASE(testEuropeanOptionHestonFD) {
    BOOST_TEST_MESSAGE("Testing European option with Heston model using MC vs QuantLib FD pricer");
    testEuropeanOptionHeston(Model::Type::FD);
}

BOOST_AUTO_TEST_CASE(testAsianOption) {
    BOOST_TEST_MESSAGE("Testing asian option...");

    Date ref(7, May, 2019);
    Settings::instance().evaluationDate() = ref;

    std::string script = "NUMBER avg; NUMBER i;"
                         "FOR i IN (1,SIZE(ObservationDates),1) DO"
                         "  avg = avg + Underlying(ObservationDates[i]);"
                         "END;"
                         "Option = Quantity * PAY( max( PutCall * (avg / SIZE(ObservationDates) - Strike), 0),"
                         "                         Settlement, Settlement, PayCcy);";

    ScriptParser parser(script);
    BOOST_REQUIRE(parser.success());
    BOOST_TEST_MESSAGE("Parsing successful, AST:\n" << to_string(parser.ast()));

    Real s0 = 100.0;
    Real vol = 0.18;
    Real rate = 0.02;
    Real quantity = 10.0;
    Real putcall = 1.0;
    Real strike = 100.0;

    constexpr Size nPaths = 10000;

    Schedule observationSchedule(Date(9, May, 2019), Date(9, May, 2020), 1 * Weeks, NullCalendar(), Unadjusted,
                                 Unadjusted, DateGeneration::Forward, false);
    std::vector<ValueType> observationDates;
    for (auto const& d : observationSchedule.dates())
        observationDates.push_back(EventVec{nPaths, d});

    auto context = QuantLib::ext::make_shared<Context>();
    context->scalars["Quantity"] = RandomVariable(nPaths, quantity);
    context->scalars["PutCall"] = RandomVariable(nPaths, putcall);
    context->scalars["Strike"] = RandomVariable(nPaths, strike);
    context->scalars["Underlying"] = IndexVec{nPaths, "EQ-SP5"};
    context->arrays["ObservationDates"] = observationDates;
    context->scalars["Settlement"] = observationDates.back();
    context->scalars["PayCcy"] = CurrencyVec{nPaths, "USD"};
    context->scalars["Option"] = RandomVariable(nPaths, 0.0);

    auto indexInfo = QuantLib::ext::make_shared<StaticAnalyser>(parser.ast(), context);
    BOOST_REQUIRE_NO_THROW(indexInfo->run());

    // compile the sim and pay dates required by the BS model ctor below
    std::set<Date> simulationDates, payDates;
    for (auto const& s : indexInfo->indexEvalDates())
        simulationDates.insert(s.second.begin(), s.second.end());
    for (auto const& s : indexInfo->payObsDates())
        simulationDates.insert(s.second.begin(), s.second.end());
    simulationDates.insert(indexInfo->regressionDates().begin(), indexInfo->regressionDates().end());
    for (auto const& s : indexInfo->payPayDates())
        payDates.insert(s.second.begin(), s.second.end());

    BOOST_REQUIRE_EQUAL(indexInfo->indexEvalDates().size(), 1);
    BOOST_CHECK_EQUAL(indexInfo->indexEvalDates().begin()->first, "EQ-SP5");
    BOOST_REQUIRE_EQUAL(simulationDates.size(), observationDates.size());
    Size i = 0;
    for (auto const& d : simulationDates)
        BOOST_CHECK_EQUAL(d, std::get<EventVec>(observationDates[i++]).value);

    Handle<YieldTermStructure> yts(
        QuantLib::ext::make_shared<FlatForward>(ref, rate, ActualActual(ActualActual::ISDA)));
    Handle<YieldTermStructure> yts0(
        QuantLib::ext::make_shared<FlatForward>(ref, 0.0, ActualActual(ActualActual::ISDA)));
    Handle<BlackVolTermStructure> volts(
        QuantLib::ext::make_shared<BlackConstantVol>(ref, NullCalendar(), vol, ActualActual(ActualActual::ISDA)));
    auto process = QuantLib::ext::make_shared<GeneralizedBlackScholesProcess>(
        Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(s0)), yts0, yts, volts);

    unsigned long long timer = QuantExt::os::nanosecondsClock();
    Model::Params params;
    params.regressionOrder = 6;
    auto model = QuantLib::ext::make_shared<BlackScholes>(
        Model::Type::MC, nPaths, "USD", yts, "EQ-SP5", "USD", simulationDates, 1, std::set<Date>{},
        QuantLib::ext::make_shared<IborFallbackConfig>(IborFallbackConfig::defaultConfig()), "ATM", std::vector<Real>(),
        params);
    model->setModel(BlackScholesModelBuilder(yts, process, simulationDates, payDates, 1).model());
    ScriptEngine engine(parser.ast(), context, model);
    BOOST_REQUIRE_NO_THROW(engine.run());
    BOOST_REQUIRE(context->scalars["Option"].index() == ValueTypeWhich::Number);
    RandomVariable rv = std::get<RandomVariable>(context->scalars["Option"]);
    BOOST_REQUIRE(rv.size() == nPaths);
    Real avg = expectation(rv).at(0);
    timer = QuantExt::os::nanosecondsClock() - timer;
    BOOST_TEST_MESSAGE("option value estimation " << avg << " (timing " << timer * 1e-9 << "s)");

    // hardcoded version of the script
    std::vector<Real> times;
    for (auto const& d : observationDates)
        times.push_back(process->riskFreeRate()->timeFromReference(std::get<EventVec>(d).value));
    auto pg = makeMultiPathGenerator(SobolBrownianBridge, process, TimeGrid(times.begin(), times.end()),
                                     SobolBrownianGenerator::Steps);
    double avg2 = 0.0;
    timer = QuantExt::os::nanosecondsClock();
    for (Size path = 0; path < nPaths; ++path) {
        MultiPath p = pg->next().value;
        Real payoff = 0.0;
        for (Size i = 1; i < p[0].length(); ++i)
            payoff += p[0][i];
        Real v = std::max(payoff / static_cast<double>(observationDates.size()) - strike, 0.0);
        avg2 += v;
    }
    avg2 *= quantity * process->riskFreeRate()->discount(std::get<EventVec>(observationDates.back()).value) /
            static_cast<double>(nPaths);
    timer = QuantExt::os::nanosecondsClock() - timer;
    BOOST_TEST_MESSAGE("result with hardcoded script " << avg2 << "(timing " << timer * 1e-9
                                                       << "s)");
    BOOST_CHECK_CLOSE(avg, avg2, 1E-10);
}

BOOST_AUTO_TEST_CASE(testAutocallable) {
    BOOST_TEST_MESSAGE("Testing autocallable...");

    Date ref(7, May, 2019);
    Settings::instance().evaluationDate() = ref;

    std::string script =
        "NUMBER StrikePrice, KnockInPrice, Value;\n"
        "NUMBER terminated, knockedIn, u, v;\n"
        "FOR u IN (1, SIZE(Underlying), 1) DO\n"
        "    StrikePrice = StrikePrice + Underlying[u](StrikeDate);\n"
        "END;\n"
        "StrikePrice = StrikePrice / SIZE(Underlying);\n"
        "KnockInPrice = KnockInRatio * StrikePrice;\n"
        "FOR v IN (1, SIZE(Valuation), 1) DO\n"
        "    Value = 0;\n"
        "    FOR u IN (1, SIZE(Underlying), 1) DO\n"
        "        Value = Value + Underlying[u](Valuation[v]);\n"
        "    END;\n"
        "    Value = Value / SIZE(Underlying);\n"
        "    IF Value < KnockInPrice THEN\n"
        "        knockedIn = 1;\n"
        "    END;\n"
        "    IF v == SIZE(Valuation) THEN\n"
        "        IF knockedIn == 1 AND terminated == 0 THEN\n"
        "            Option = PAY(Notional * ( 1 - Value / StrikePrice), Valuation[v], Settlement[v], PayCcy);\n"
        "        END;\n"
        "    ELSE\n"
        "        IF v > 1 AND terminated == 0 THEN\n"
        "            IF Value > StrikePrice THEN\n"
        "                Option = PAY(Notional * v * 0.06, Valuation[v], Settlement[v], PayCcy);\n"
        "                terminated = 1;\n"
        "            END;\n"
        "        END;\n"
        "    END;\n"
        "END;\n";

    ScriptParser parser(script);
    BOOST_REQUIRE(parser.success());
    BOOST_TEST_MESSAGE("Parsing successful, AST:\n" << to_string(parser.ast()));

    Real s0 = 100.0;
    Real vol = 0.18;
    Real rate = 0.02;
    Real notional = 1000.0;
    Real strike = 100.0;
    Real knockInRatio = 0.7;

    constexpr Size nPaths = 10000;

    Schedule observationSchedule(Date(9, May, 2019), Date(9, May, 2020), 1 * Months, NullCalendar(), Unadjusted,
                                 Unadjusted, DateGeneration::Forward, false);
    std::vector<ValueType> observationDates, settlementDates;
    for (Size i = 1; i < observationSchedule.dates().size(); ++i) {
        Date d = observationSchedule.date(i);
        observationDates.push_back(EventVec{nPaths, d});
        settlementDates.push_back(EventVec{nPaths, d + 5});
    }
    std::vector<Date> expectedSimDates = observationSchedule.dates(); // inclusive the strike date
    std::vector<std::string> indicesStr = {"EQ-1", "EQ-2", "EQ-3"};
    std::vector<ValueType> indices;
    for (auto const& i : indicesStr)
        indices.push_back(IndexVec{nPaths, i});

    auto context = QuantLib::ext::make_shared<Context>();
    context->scalars["Notional"] = RandomVariable(nPaths, notional);
    context->scalars["Strike"] = RandomVariable(nPaths, strike);
    context->scalars["StrikeDate"] = EventVec{nPaths, observationSchedule.dates().front()};
    context->scalars["KnockInRatio"] = RandomVariable(nPaths, knockInRatio);
    context->arrays["Underlying"] = indices;
    context->arrays["Valuation"] = observationDates;
    context->arrays["Settlement"] = settlementDates;
    context->scalars["PayCcy"] = CurrencyVec{nPaths, "USD"};
    context->scalars["Option"] = RandomVariable(nPaths, 0.0);

    auto indexInfo = QuantLib::ext::make_shared<StaticAnalyser>(parser.ast(), context);
    BOOST_REQUIRE_NO_THROW(indexInfo->run());
    BOOST_REQUIRE_EQUAL(indexInfo->indexEvalDates().size(), 3);
    Size i = 0;
    for (auto const& k : indexInfo->indexEvalDates())
        BOOST_CHECK_EQUAL(k.first, indicesStr[i++]);
    for (auto const& ind : indicesStr) {
        Size i = 0;
        BOOST_CHECK_EQUAL(indexInfo->indexEvalDates().at(ind).size(), expectedSimDates.size());
        for (auto const& d : indexInfo->indexEvalDates().at(ind))
            BOOST_CHECK_EQUAL(d, expectedSimDates[i++]);
    }
    BOOST_REQUIRE_EQUAL(indexInfo->payObsDates().size(), 1);
    BOOST_CHECK_EQUAL(indexInfo->payObsDates().begin()->first, "USD");
    i = 0;
    BOOST_REQUIRE_EQUAL(indexInfo->payObsDates().begin()->second.size(), observationDates.size());
    for (auto const& d : indexInfo->payObsDates().begin()->second) {
        BOOST_CHECK_EQUAL(d, std::get<EventVec>(observationDates[i++]).value);
    }
    BOOST_REQUIRE_EQUAL(indexInfo->payPayDates().size(), 1);
    BOOST_CHECK_EQUAL(indexInfo->payPayDates().begin()->first, "USD");
    i = 0;
    BOOST_REQUIRE_EQUAL(indexInfo->payPayDates().begin()->second.size(), settlementDates.size());
    for (auto const& d : indexInfo->payPayDates().begin()->second) {
        BOOST_CHECK_EQUAL(d, std::get<EventVec>(settlementDates[i++]).value);
    }

    // compile the sim and pay dates required by the BS model ctor below
    std::set<Date> simulationDates, payDates;
    for (auto const& s : indexInfo->indexEvalDates())
        simulationDates.insert(s.second.begin(), s.second.end());
    for (auto const& s : indexInfo->payObsDates())
        simulationDates.insert(s.second.begin(), s.second.end());
    simulationDates.insert(indexInfo->regressionDates().begin(), indexInfo->regressionDates().end());
    for (auto const& s : indexInfo->payPayDates())
        payDates.insert(s.second.begin(), s.second.end());

    Handle<YieldTermStructure> yts(
        QuantLib::ext::make_shared<FlatForward>(ref, rate, ActualActual(ActualActual::ISDA)));
    Handle<YieldTermStructure> yts0(
        QuantLib::ext::make_shared<FlatForward>(ref, 0.0, ActualActual(ActualActual::ISDA)));
    Handle<BlackVolTermStructure> volts(
        QuantLib::ext::make_shared<BlackConstantVol>(ref, NullCalendar(), vol, ActualActual(ActualActual::ISDA)));
    auto process1 = QuantLib::ext::make_shared<GeneralizedBlackScholesProcess>(
        Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(s0)), yts0, yts, volts);
    auto process2 = QuantLib::ext::make_shared<GeneralizedBlackScholesProcess>(
        Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(s0)), yts0, yts, volts);
    auto process3 = QuantLib::ext::make_shared<GeneralizedBlackScholesProcess>(
        Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(s0)), yts0, yts, volts);
    std::vector<QuantLib::ext::shared_ptr<QuantLib::StochasticProcess1D>> processes = {process1, process2, process3};
    std::vector<QuantLib::ext::shared_ptr<GeneralizedBlackScholesProcess>> processesBs = {process1, process2, process3};
    std::map<std::pair<std::string, std::string>, Handle<QuantExt::CorrelationTermStructure>> correlations;
    correlations[std::make_pair("EQ-1", "EQ-2")] =
        Handle<QuantExt::CorrelationTermStructure>(QuantLib::ext::make_shared<QuantExt::FlatCorrelation>(
            0, NullCalendar(), 0.5, ActualActual(ActualActual::ISDA)));
    correlations[std::make_pair("EQ-1", "EQ-3")] =
        Handle<QuantExt::CorrelationTermStructure>(QuantLib::ext::make_shared<QuantExt::FlatCorrelation>(
            0, NullCalendar(), 0.4, ActualActual(ActualActual::ISDA)));
    correlations[std::make_pair("EQ-2", "EQ-3")] =
        Handle<QuantExt::CorrelationTermStructure>(QuantLib::ext::make_shared<QuantExt::FlatCorrelation>(
            0, NullCalendar(), 0.6, ActualActual(ActualActual::ISDA)));
    unsigned long long timer = QuantExt::os::nanosecondsClock();
    Model::Params params;
    params.regressionOrder = 6;
    auto model = QuantLib::ext::make_shared<BlackScholes>(
        Model::Type::MC, nPaths, std::vector<std::string>(1, "USD"), std::vector<Handle<YieldTermStructure>>(1, yts),
        std::vector<Handle<Quote>>(),
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<InterestRateIndex>>>(),
        std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<ZeroInflationIndex>>>(), indicesStr,
        std::vector<std::string>(3, "USD"), std::set<std::string>{"USD"},
         correlations,
        simulationDates, 24,std::set<Date>{},
        QuantLib::ext::make_shared<IborFallbackConfig>(IborFallbackConfig::defaultConfig()), "ATM",
        std::map<string, std::vector<Real>>(), params);
    model->setModel(BlackScholesModelBuilder({yts}, processesBs, simulationDates, payDates, 24).model());
    ScriptEngine engine(parser.ast(), context, model);
    BOOST_REQUIRE_NO_THROW(engine.run());
    BOOST_REQUIRE(context->scalars["Option"].index() == ValueTypeWhich::Number);
    RandomVariable rv = std::get<RandomVariable>(context->scalars["Option"]);
    BOOST_REQUIRE(rv.size() == nPaths);
    Real avg = expectation(rv).at(0);
    timer = QuantExt::os::nanosecondsClock() - timer;
    BOOST_TEST_MESSAGE("option value estimation " << avg << " (timing " << timer * 1e-9 << "s)");
    BOOST_TEST_MESSAGE(*context);

    // hardcoded version of the script
    std::vector<Real> times;
    for (auto const& d : expectedSimDates)
        times.push_back(yts->timeFromReference(d));
    TimeGrid grid(times.begin(), times.end(), 1);
    std::vector<Size> positionInTimeGrid(times.size());
    for (Size i = 0; i < times.size(); ++i)
        positionInTimeGrid[i] = grid.index(times[i]);

    for (Size i = 0; i < times.size(); ++i)
        BOOST_TEST_MESSAGE("time point #" << i << ": " << times[i] << ", position in grid " << positionInTimeGrid[i]);
    for (Size i = 0; i < grid.size(); ++i)
        BOOST_TEST_MESSAGE("grid point #" << i << ": " << grid[i]);

    Matrix correlation{{1.0, 0.5, 0.4}, {0.5, 1.0, 0.6}, {0.4, 0.6, 1.0}};
    auto process = QuantLib::ext::make_shared<StochasticProcessArray>(processes, correlation);
    auto pg = makeMultiPathGenerator(SobolBrownianBridge, process, grid, SobolBrownianGenerator::Steps);
    double avg2 = 0.0;
    timer = QuantExt::os::nanosecondsClock();
    constexpr Size nUnd = 3;
    const Size nObs = observationDates.size();
    for (Size path = 0; path < nPaths; ++path) {
        MultiPath p = pg->next().value;
        // script translated to c++
        Real Option = 0.0;
        Real StrikePrice = 0.0, KnockInPrice = 0.0, Value = 0.0;
        Size terminated = 0, knockedIn = 0;
        for (Size u = 0; u < nUnd; ++u)
            StrikePrice += p[u][positionInTimeGrid[1 - 1]];
        StrikePrice /= nUnd;
        KnockInPrice = knockInRatio * StrikePrice;
        for (Size v = 0; v < nObs; ++v) {
            Value = 0;
            for (Size u = 0; u < nUnd; ++u) {
                Value += p[u][positionInTimeGrid[v + 2 - 1]];
            }
            Value /= nUnd;
            if (Value < KnockInPrice && !close_enough(Value, KnockInPrice))
                knockedIn = 1;
            if (v == nObs - 1) {
                if (knockedIn == 1 && terminated == 0) {
                    Option = notional * (1 - Value / StrikePrice) *
                             yts->discount(std::get<EventVec>(settlementDates[v]).value);
                }
            } else {
                if (v > 0 && terminated == 0) {
                    if (Value > StrikePrice && !close_enough(Value, StrikePrice)) {
                        Option =
                            notional * (v + 1) * 0.06 * yts->discount(std::get<EventVec>(settlementDates[v]).value);
                        terminated = 1;
                    }
                }
            }
        }
        // script translation end
        avg2 += Option;
    }
    avg2 /= nPaths;
    timer = QuantExt::os::nanosecondsClock() - timer;
    BOOST_TEST_MESSAGE("result with hardcoded script " << avg2 << "(timing " << timer * 1e-9
                                                       << "s)");
    // 1% tolerance, since hardcoded impl uses pseudoSqrt() while BlackScholes uses CholeskyDecomposition
    BOOST_CHECK_CLOSE(avg, avg2, 1.0);
}

BOOST_AUTO_TEST_CASE(testNestedIfThenElse) {
    BOOST_TEST_MESSAGE("Testing nested if-then-else statements...");

    std::string script = "IF x < 8 THEN\n"
                         "  IF x < 4 THEN\n"
                         "    IF x < 2 THEN\n"
                         "      IF x < 1 THEN\n"
                         "        y = 0;\n"
                         "      ELSE\n"
                         "        y = 1;\n"
                         "      END;\n"
                         "    ELSE\n"
                         "      IF x < 3 THEN\n"
                         "        y = 2;\n"
                         "      ELSE\n"
                         "        y = 3;\n"
                         "      END;\n"
                         "    END;\n"
                         "  ELSE\n"
                         "    IF x < 6 THEN\n"
                         "      IF x < 5 THEN\n"
                         "        y = 4;\n"
                         "      ELSE\n"
                         "        y = 5;\n"
                         "      END;\n"
                         "    ELSE\n"
                         "      IF x < 7 THEN\n"
                         "        y = 6;\n"
                         "      ELSE\n"
                         "        y = 7;\n"
                         "      END;\n"
                         "    END;\n"
                         "  END;\n"
                         "ELSE\n"
                         "  IF x < 12 THEN\n"
                         "    IF x < 10 THEN\n"
                         "      IF x < 9 THEN\n"
                         "        y = 8;\n"
                         "      ELSE\n"
                         "        y = 9;\n"
                         "      END;\n"
                         "    ELSE\n"
                         "      IF x < 11 THEN\n"
                         "        y = 10;\n"
                         "      ELSE\n"
                         "        y = 11;\n"
                         "      END;\n"
                         "    END;\n"
                         "  ELSE\n"
                         "    IF x < 14 THEN\n"
                         "      IF x < 13 THEN\n"
                         "        y = 12;\n"
                         "      ELSE\n"
                         "        y = 13;\n"
                         "      END;\n"
                         "    ELSE\n"
                         "      IF x < 15 THEN\n"
                         "        y = 14;\n"
                         "      ELSE\n"
                         "        y = 15;\n"
                         "      END;\n"
                         "    END;\n"
                         "  END;\n"
                         "END;\n";

    ScriptParser parser(script);
    BOOST_REQUIRE(parser.success());
    BOOST_TEST_MESSAGE("Parsing successful, AST:\n" << to_string(parser.ast()));

    auto context = QuantLib::ext::make_shared<Context>();

    RandomVariable x(16), y(16);
    for (Size i = 0; i < 16; ++i)
        x.set(i, static_cast<Real>(i));

    context->scalars["x"] = x;
    context->scalars["y"] = y;

    ScriptEngine engine(parser.ast(), context, QuantLib::ext::make_shared<DummyModel>(16));
    BOOST_REQUIRE_NO_THROW(engine.run());
    BOOST_TEST_MESSAGE("Script Engine successfully run, context is:\n" << *context);

    BOOST_REQUIRE(y.size() == 16);
    for (Size i = 0; i < 16; ++i) {
        BOOST_CHECK_EQUAL(x.at(i), i);
    }
}

BOOST_AUTO_TEST_CASE(testInteractive, *boost::unit_test::disabled()) {

    // not a test, just for convenience, to be removed at some stage...

    BOOST_TEST_MESSAGE("Running Script Engine on INPUT env variable...");

    std::string script = "NUMBER i,x;"
                         "FOR i IN (1,10,1) DO x=x+i; END;";
    if (auto c = getenv("INPUT"))
        script = std::string(c);

    ScriptParser parser(script);
    if (parser.success()) {
        std::cerr << "Parsing succeeded\n" << to_string(parser.ast()) << std::endl;
    } else {
        std::cerr << "Parsing failed\n" << parser.error();
    }

    auto context = QuantLib::ext::make_shared<Context>();
    ScriptEngine engine(parser.ast(), context, nullptr);
    try {
        engine.run();
        std::cerr << "Script successfully executed, context is:\n" << *context << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "ERROR during script execution: " << e.what() << std::endl;
        std::cerr << *context << std::endl;
    }
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()

/*
 All rights reserved.

 This file is part of ORE, a free-software/open-source library
 for transparent pricing and risk analysis - http://opensourcerisk.org

 ORE is free software: you can redistribute it and/or modify it
 under the terms of the Modified BSD License. You should have received a
 copy of the license along with this program.
 The license is also available online at <http://opensourcerisk.org>

 This program is distributed on the basis that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the license for more details.
*/

#include <boost/test/unit_test.hpp>
#include <orea/app/initbuilders.hpp>
#include <orea/app/oreapp.hpp>
#include <orea/app/parameters.hpp>
#include <oret/util/datapaths.hpp>
#include <test/oreatoplevelfixture.hpp>

#include <ql/utilities/null.hpp>

using namespace ore::analytics;
using QuantLib::Null;
using QuantLib::Real;

namespace {

// Prices a EUR swap whose floating leg needs the EUR-EURIBOR-6M fixing of 2015-11-27 (as of 2016-02-05),
// in a run driven by ore.xml with the given fixings file, and returns its NPV (Null<Real>() if it failed).
Real swapNpv(const std::string& fixingsFile) {
    // register the analytics once, as App/ore.cpp does
    static const bool buildersInitialised = (initBuilders(), true);
    (void)buildersInitialised;

    const std::string xml = R"(<ORE>
  <Setup>
    <Parameter name="asofDate">2016-02-05</Parameter>
    <Parameter name="inputPath">)" + TEST_INPUT + R"(</Parameter>
    <Parameter name="outputPath">)" + TEST_OUTPUT_PATH.string() + R"(</Parameter>
    <Parameter name="logFile">log.txt</Parameter>
    <Parameter name="logMask">0</Parameter>
    <Parameter name="marketDataFile">market.txt</Parameter>
    <Parameter name="fixingDataFile">)" + fixingsFile + R"(</Parameter>
    <Parameter name="implyTodaysFixings">N</Parameter>
    <Parameter name="curveConfigFile">curveconfig.xml</Parameter>
    <Parameter name="conventionsFile">conventions.xml</Parameter>
    <Parameter name="marketConfigFile">todaysmarket.xml</Parameter>
    <Parameter name="pricingEnginesFile">pricingengine.xml</Parameter>
    <Parameter name="portfolioFile">portfolio.xml</Parameter>
    <Parameter name="observationModel">Disable</Parameter>
    <Parameter name="enrichIndexFixings">true</Parameter>
    <Parameter name="ignoreFixingLag">7</Parameter>
    <Parameter name="ignoreFixingLead">7</Parameter>
  </Setup>
  <Markets>
    <Parameter name="pricing">libor</Parameter>
  </Markets>
  <Analytics>
    <Analytic type="npv">
      <Parameter name="active">Y</Parameter>
      <Parameter name="baseCurrency">EUR</Parameter>
      <Parameter name="outputFileName">npv.csv</Parameter>
    </Analytic>
  </Analytics>
</ORE>)";
    auto params = QuantLib::ext::make_shared<Parameters>();
    params->fromXMLString(xml);
    OREApp app(params);
    app.run();
    auto npv = app.getReport("npv");
    BOOST_REQUIRE(npv);
    BOOST_REQUIRE_EQUAL(npv->rows(), 1);
    for (QuantLib::Size i = 0; i < npv->columns(); ++i)
        if (npv->header(i) == "NPV")
            return npv->dataAsReal(i).front();
    BOOST_FAIL("npv report has no NPV column");
    return Null<Real>();
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(OREAnalyticsTestSuite, ore::test::OreaTopLevelFixture)

BOOST_AUTO_TEST_SUITE(EnrichIndexFixingsTest)

BOOST_AUTO_TEST_CASE(testFallbackWithinLagIsUsed) {
    BOOST_TEST_MESSAGE("Testing that enrichIndexFixings fills a missing fixing from one within ignoreFixingLag");
    // 2015-11-27 is missing, 2015-11-25 is two days earlier: the swap must price as if 2015-11-27 had that value
    Real filled = swapNpv("fixings_within_lag.txt");
    Real exact = swapNpv("fixings_exact.txt");
    BOOST_REQUIRE(exact != Null<Real>());
    BOOST_REQUIRE_MESSAGE(filled != Null<Real>(), "swap failed although a fallback fixing is within the lag");
    BOOST_CHECK_CLOSE(filled, exact, 1e-10);
}

BOOST_AUTO_TEST_CASE(testFallbackOutsideLagIsNotUsed) {
    BOOST_TEST_MESSAGE("Testing that enrichIndexFixings does not use a fixing outside ignoreFixingLag");
    // 2015-11-10 is seventeen days before 2015-11-27, beyond the lag of seven: the swap must still fail
    BOOST_CHECK(swapNpv("fixings_outside_lag.txt") == Null<Real>());
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()

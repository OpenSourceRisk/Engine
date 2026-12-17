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

using namespace ore::analytics;

namespace {

// Runs npv and a sensitivity analysis on two scripted equity options (BlackScholes MC, UseCG and
// UseExternalComputeDevice) priced with the given pricing engine file.
QuantLib::ext::shared_ptr<OREApp> runSensitivity(const std::string& pricingEngineFile) {
    // register the analytics once, as App/ore.cpp does
    static const bool buildersInitialised = (initBuilders(), true);
    (void)buildersInitialised;

    const std::string xml = R"(<ORE>
  <Setup>
    <Parameter name="asofDate">2023-08-07</Parameter>
    <Parameter name="inputPath">)" + TEST_INPUT + R"(</Parameter>
    <Parameter name="outputPath">)" + TEST_OUTPUT_PATH.string() + R"(</Parameter>
    <Parameter name="logFile">log.txt</Parameter>
    <Parameter name="logMask">0</Parameter>
    <Parameter name="marketDataFile">market.txt</Parameter>
    <Parameter name="fixingDataFile"></Parameter>
    <Parameter name="implyTodaysFixings">N</Parameter>
    <Parameter name="curveConfigFile">curveconfig.xml</Parameter>
    <Parameter name="conventionsFile">conventions.xml</Parameter>
    <Parameter name="marketConfigFile">todaysmarket.xml</Parameter>
    <Parameter name="pricingEnginesFile">)" + pricingEngineFile + R"(</Parameter>
    <Parameter name="scriptLibrary">scriptlibrary.xml</Parameter>
    <Parameter name="portfolioFile">portfolio.xml</Parameter>
    <Parameter name="observationModel">Disable</Parameter>
  </Setup>
  <Markets/>
  <Analytics>
    <Analytic type="npv">
      <Parameter name="active">Y</Parameter>
      <Parameter name="baseCurrency">EUR</Parameter>
      <Parameter name="outputFileName">npv.csv</Parameter>
    </Analytic>
    <Analytic type="sensitivity">
      <Parameter name="active">Y</Parameter>
      <Parameter name="marketConfigFile">simulation.xml</Parameter>
      <Parameter name="sensitivityConfigFile">sensitivity.xml</Parameter>
      <Parameter name="pricingEnginesFile">)" + pricingEngineFile + R"(</Parameter>
      <Parameter name="sensitivityOutputFile">sensitivity.csv</Parameter>
      <Parameter name="outputSensitivityThreshold">0.000001</Parameter>
      <Parameter name="baseCurrency">EUR</Parameter>
    </Analytic>
  </Analytics>
</ORE>)";
    auto params = QuantLib::ext::make_shared<Parameters>();
    params->fromXMLString(xml);
    auto app = QuantLib::ext::make_shared<OREApp>(params);
    app->run();
    return app;
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(OREAnalyticsTestSuite, ore::test::OreaTopLevelFixture)

BOOST_AUTO_TEST_SUITE(MissingComputeDeviceTest)

BOOST_AUTO_TEST_CASE(testAvailableDeviceGivesSensitivities) {
    BOOST_TEST_MESSAGE("Testing that the scripted trades price and give sensitivities on the BasicCpu device");
    // shows that the inputs are sound, so that the missing device below is the only thing that changes
    auto sensi = runSensitivity("pricingengine_basiccpu.xml")->getReport("sensitivity");
    BOOST_REQUIRE(sensi);
    BOOST_CHECK_GT(sensi->rows(), 0);
}

BOOST_AUTO_TEST_CASE(testMissingDeviceFailsTradesWithoutCrashing) {
    BOOST_TEST_MESSAGE("Testing that a missing external compute device fails the trades and the run completes");
    // Each trade fails to build because its device is not found. The engine builder used to leave the trade's
    // model builder registered, pointing to a freed model, and the sensitivity analysis then crashed when it
    // recalibrated the model builders.
    auto app = runSensitivity("pricingengine_missing_device.xml");
    auto sensi = app->getReport("sensitivity");
    BOOST_REQUIRE(sensi);
    BOOST_CHECK_EQUAL(sensi->rows(), 0);
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()

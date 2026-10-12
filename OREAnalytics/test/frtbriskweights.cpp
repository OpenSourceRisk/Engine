/*
 Copyright (C) 2026 AcadiaSoft, Inc.
 All rights reserved.
*/

#include <orea/frtb/frtbriskweights.hpp>
#include <boost/test/unit_test.hpp>
#include <cmath>
#include <test/oreatoplevelfixture.hpp>

using namespace ore::analytics;

namespace {

using CapitalRequirement = FrtbParameters::CapitalRequirement;
using RiskClass = FrtbParameters::RiskClass;
using RegulationParameters = FrtbParameters::RegulationParameters;

double deltaRiskWeight(const FrtbRiskWeights& weights, RiskClass riskClass, const std::string& qualifier,
                       const std::string& label1 = "") {
    CrifRecord record;
    record.qualifier = qualifier;
    record.label1 = label1;
    return weights.riskWeight(CapitalRequirement::Delta, riskClass, record);
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(OREAnalyticsTestSuite, ore::data::TopLevelFixture)

BOOST_AUTO_TEST_SUITE(FrtbRiskWeightsTest)

BOOST_AUTO_TEST_CASE(testGirrDeltaAdjustment) {
    FrtbRiskWeights enabled("USD", RegulationParameters::BCBS, true, true);
    FrtbRiskWeights disabled("USD", RegulationParameters::BCBS, false, true);

    BOOST_CHECK_CLOSE(deltaRiskWeight(enabled, RiskClass::GIRR, "EUR", "5"), 0.011 / std::sqrt(2.0), 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(disabled, RiskClass::GIRR, "EUR", "5"), 0.011, 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(enabled, RiskClass::GIRR, "EUR", "INFL"), 0.016 / std::sqrt(2.0), 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(disabled, RiskClass::GIRR, "EUR", "INFL"), 0.016, 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(enabled, RiskClass::GIRR, "CHF", "5"), 0.011, 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(disabled, RiskClass::GIRR, "CHF", "5"), 0.011, 1e-10);
}

BOOST_AUTO_TEST_CASE(testGirrDeltaAdjustmentDomesticCurrency) {
    FrtbRiskWeights enabled("AED", RegulationParameters::BCBS, true, true);
    FrtbRiskWeights disabled("AED", RegulationParameters::BCBS, false, true);

    BOOST_CHECK_CLOSE(deltaRiskWeight(enabled, RiskClass::GIRR, "AED", "5"), 0.011 / std::sqrt(2.0), 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(disabled, RiskClass::GIRR, "AED", "5"), 0.011, 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(enabled, RiskClass::GIRR, "CHF", "5"), 0.011, 1e-10);
}

BOOST_AUTO_TEST_CASE(testFxDeltaAdjustment) {
    FrtbRiskWeights enabled("USD", RegulationParameters::BCBS, true, true);
    FrtbRiskWeights disabled("USD", RegulationParameters::BCBS, true, false);

    BOOST_CHECK_CLOSE(deltaRiskWeight(enabled, RiskClass::FX, "EUR"), 0.15 / std::sqrt(2.0), 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(disabled, RiskClass::FX, "EUR"), 0.15, 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(enabled, RiskClass::FX, "AED"), 0.15, 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(disabled, RiskClass::FX, "AED"), 0.15, 1e-10);
}

BOOST_AUTO_TEST_CASE(testAdjustmentFlagsAreIndependent) {
    FrtbRiskWeights girrDisabled("USD", RegulationParameters::BCBS, false, true);
    FrtbRiskWeights fxDisabled("USD", RegulationParameters::BCBS, true, false);

    BOOST_CHECK_CLOSE(deltaRiskWeight(girrDisabled, RiskClass::GIRR, "EUR", "5"), 0.011, 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(girrDisabled, RiskClass::FX, "EUR"), 0.15 / std::sqrt(2.0), 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(fxDisabled, RiskClass::GIRR, "EUR", "5"), 0.011 / std::sqrt(2.0), 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(fxDisabled, RiskClass::FX, "EUR"), 0.15, 1e-10);
}

BOOST_AUTO_TEST_CASE(testCrr2ErmIICurrenciesIgnoreFxAdjustmentFlag) {
    FrtbRiskWeights weights("USD", RegulationParameters::CRR2, true, true);

    BOOST_CHECK_CLOSE(deltaRiskWeight(weights, RiskClass::FX, "DKK"), 0.0225, 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(weights, RiskClass::FX, "BGN"), 0.05, 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(weights, RiskClass::FX, "NRL"), 0.075, 1e-10);
}

BOOST_AUTO_TEST_CASE(testAdjustmentDefaultsAreEnabled) {
    FrtbRiskWeights weights("USD");

    BOOST_CHECK_CLOSE(deltaRiskWeight(weights, RiskClass::GIRR, "EUR", "5"), 0.011 / std::sqrt(2.0), 1e-10);
    BOOST_CHECK_CLOSE(deltaRiskWeight(weights, RiskClass::FX, "EUR"), 0.15 / std::sqrt(2.0), 1e-10);
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()

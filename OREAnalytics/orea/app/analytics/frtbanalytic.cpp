/*
 Copyright (C) 2023 Quaternion Risk Management Ltd
 All rights reserved.
*/

#include <orea/app/structuredanalyticswarning.hpp>
#include <orea/app/analytics/frtbanalytic.hpp>
#include <orea/app/inputparameters.hpp>
#include <orea/app/reportwriters/simmreportwriter.hpp>
#include <ored/marketdata/todaysmarketparameters.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <orea/frtb/frtbcalculator.hpp>
#include <orea/frtb/frtbriskweights.hpp>

#include <orea/app/analytics/analyticfactory.hpp>
#include <orea/simm/simmbasicnamemapper.hpp>

using namespace ore::data;
using namespace std::filesystem;

namespace ore {
namespace analytics {

void FrtbVariables::loadVariablesImpl(const QuantLib::ext::shared_ptr<ore::analytics::InputParameters>& inputs) {

    std::string tmp;
    inputs->loadParameter<std::string>(tmp, "frtb", "version");
    if (!tmp.empty())
        inputs->setSimmVersion(tmp);
    QL_REQUIRE(!inputs->simmVersion().empty(), "SIMM version must not be empty for FRTB");

    // Load name and bucket mapping files — required by FrtbCrifGenerator and FrtbConfiguration
    auto inputPath = inputs->setupVariables().inputPath_;

    tmp = {};
    inputs->loadParameter<std::string>(tmp, "frtb", "nameMappingInputFile");
    if (!tmp.empty()) {
        std::string fileName = (inputPath / tmp).generic_string();
        LOG("FRTB nameMappingInputFile: " << fileName);
        inputs->setSimmNameMapperFromFile(fileName);
    } else if (!inputs->simmNameMapper()) {
        auto nameMapper = QuantLib::ext::make_shared<SimmBasicNameMapper>();
        inputs->setSimmNameMapper(nameMapper);
    }

    tmp = {};
    inputs->loadParameter<std::string>(tmp, "frtb", "bucketMappingInputFile");
    if (!tmp.empty()) {
        std::string fileName = (inputPath / tmp).generic_string();
        LOG("FRTB bucketMappingInputFile: " << fileName);
        inputs->setSimmBucketMapperFromFile(fileName);
    }

    // Load FRTB CRIF file and copy to frtbCrif_
    tmp = {};
    inputs->loadParameter<std::string>(tmp, "frtb", "crif");
    if (!tmp.empty()) {
        std::string file = (inputs->setupVariables().inputPath_ / tmp).generic_string();
        inputs->setCrifFromFile(file, inputs->csvEolChar(), inputs->csvSeparator(), '"', inputs->csvEscapeChar());
        if (inputs->crif() && inputs->crif()->hasCrifRecords())
            inputs->setFrtbCrif(inputs->crif());
    }

    tmp = {};
    inputs->loadParameter<std::string>(tmp, "frtb", "applyMAR21_44");
    if (!tmp.empty())
        inputs->setFrtbApplyMAR21_44(parseBool(tmp));

    tmp = {};
    inputs->loadParameter<std::string>(tmp, "frtb", "applyMAR21_88");
    if (!tmp.empty())
        inputs->setFrtbApplyMAR21_88(parseBool(tmp));

    tmp = {};
    inputs->loadParameter<std::string>(tmp, "frtb", "drcNsVariant");
    if (!tmp.empty())
        inputs->setFrtbDrcNsVariant(static_cast<QuantLib::Size>(parseInteger(tmp)));

    tmp = {};
    inputs->loadParameter<std::string>(tmp, "frtb", "drcScDecomposition");
    if (!tmp.empty())
        inputs->setFrtbDrcScDecomposition(parseBool(tmp));

    tmp = {};
    inputs->loadParameter<std::string>(tmp, "frtb", "regulationParameters");
    if (!tmp.empty())
        inputs->setRegulationParameters(tmp);
}

// FrtbAnalytic
FrtbAnalytic::FrtbAnalytic(
    const QuantLib::ext::shared_ptr<ore::analytics::InputParameters>& inputs,
    const QuantLib::ext::weak_ptr<ore::analytics::AnalyticsManager>& analyticsManager)
    : Analytic(std::make_unique<FrtbAnalyticImpl>(inputs), {"FRTB"}, inputs,
                   analyticsManager) {
    buildConfigurations();
}

// void FrtbAnalyticImpl::buildDependencies() {
//     // build a Crif analytic if we need it
//     const auto& frtbCrif = inputs_->frtbCrif();
//     if (!frtbCrif || frtbCrif->empty()) {
//         auto crifAnalytic =
//             AnalyticFactory::instance().build(crifLookupKey, inputs_, analytic()->analyticsManager(), false).second;
//         addDependentAnalytic(crifLookupKey, crifAnalytic);
//     }
// }

void FrtbAnalyticImpl::runAnalytic(const QuantLib::ext::shared_ptr<ore::data::InMemoryLoader>& loader,
                                   const std::set<std::string>& runTypes) {

    LOG("FrtbAnalytic::runAnalytic called");

    auto frtbAnalytic = static_cast<FrtbAnalytic*>(analytic());
    QL_REQUIRE(frtbAnalytic, "Analytic must be of type FrtbAnalytic");

    // retrieve the FRTB CRIF from the input parameters and check whether it is available
    auto frtbCrif = inputs_->frtbCrif();

    if (!frtbCrif || frtbCrif->empty() || !frtbCrif->hasCrifRecords()) {
        StructuredAnalyticsWarningMessage(
            "FRTB", "Skipped Computation",
            "Couldn't load external crif, please check inputs")
            .log();
        LOG("FrtbAnalytic::runAnalytic skipped due to missing or empty FRTB CRIF");
        return;
    }

    // Convert regulation parameters string to enum (single conversion point)
    auto regParamStr = inputs_->regulationParameters();
    FrtbParameters::RegulationParameters regParam;
    if (regParamStr == "CRR2") {
        regParam = FrtbParameters::RegulationParameters::CRR2;
    } else if (regParamStr == "BCBS") {
        regParam = FrtbParameters::RegulationParameters::BCBS;
    } else {
        QL_FAIL("Unknown regulation_parameters value: " << regParamStr << ". Expected 'BCBS' or 'CRR2'");
    }

    // Pass the enum to BOTH objects
    auto riskWeights = QuantLib::ext::make_shared<FrtbRiskWeights>(inputs_->baseCurrency(), regParam, inputs_->frtbApplyMAR21_44(),
                                                                    inputs_->frtbApplyMAR21_88());
    auto correlationParameter = QuantLib::ext::make_shared<FrtbCorrelationParameters>(regParam);
 
    // Convert SIMM Crif to FRTB CRIF format
    frtbCrif = frtbCrif->aggregate();
    LOG("Starting FRTB-SA calculation...");
    QuantLib::ext::shared_ptr<InMemoryReport> report = QuantLib::ext::make_shared<InMemoryReport>();
    QuantLib::ext::shared_ptr<InMemoryReport> rraoReport = QuantLib::ext::make_shared<InMemoryReport>();
    ext::shared_ptr<InMemoryReport> drcReport = ext::make_shared<InMemoryReport>();
    auto frtb = FrtbCalculator(riskWeights, correlationParameter, regParam, inputs_->frtbDrcNsVariant(),
                               inputs_->frtbDrcScDecomposition());
    auto buckets = frtb.splitCrifIntoRiskBuckets(*frtbCrif);
    auto capitalReport = frtb.sensiBasedCapital(buckets, inputs_->baseCurrency());
    auto rraoCapitalReport = frtb.rraoBasedCapital(buckets, inputs_->baseCurrency());
    auto drcCapitalReport = frtb.drcBasedCapital(buckets, inputs_->baseCurrency(), inputs_->asof());
    capitalReport.writeReport(report);
    rraoCapitalReport.writeReport(rraoReport);
    drcCapitalReport.writeReport(drcReport);
    analytic()->addReport(label(), "frtb", report);
    analytic()->addReport(label(), "frtb_rrao", rraoReport);
    analytic()->addReport(label(), "frtb_drc", drcReport);
    report->toFile(path(inputs_->resultsPath() / "frtb.csv").string(), ',', false, inputs_->csvQuoteChar(),
                   inputs_->reportNaString());
    rraoReport->toFile(path(inputs_->resultsPath() / "frtb_rrao.csv").string(), ',', false, inputs_->csvQuoteChar(),
                       inputs_->reportNaString());
    drcReport->toFile(path(inputs_->resultsPath() / "frtb_drc.csv").string(), ',', false, inputs_->csvQuoteChar(),
                      inputs_->reportNaString());
    LOG("Finished FRTB-SA calculation...");
}

void FrtbAnalyticImpl::setUpConfigurations() {

    /*
    auto tmp = inputs->todaysMarketParamsCrif();
    // When an external FRTB crif is provided, no market config or portfolio is needed.
    // Provide empty TodaysMarketParameters so buildConfigurationBuilder does not fail.
    if (!tmp && inputs->frtbCrif() && !inputs->frtbCrif()->empty()) {
        tmp = QuantLib::ext::make_shared<ore::analytics::TodaysMarketParameters>();
    }
    analytic()->configurations().todaysMarketParams = tmp;
    */
    analytic()->configurations().todaysMarketParams =
        QuantLib::ext::make_shared<ore::analytics::TodaysMarketParameters>();
}

} // namespace analytics
} // namespace ore

/*
 Copyright (C) 2023 Quaternion Risk Management Ltd
 All rights reserved.
*/

#include <orea/app/structuredanalyticswarning.hpp>
#include <orea/app/analytics/frtbanalytic.hpp>
#include <orea/app/inputparameters.hpp>
#include <orea/app/reportwriters/simmreportwriter.hpp>
#include <ored/marketdata/todaysmarketparameters.hpp>
#include <ored/utilities/parsers.hpp>
#include <orea/frtb/frtbcalculator.hpp>
//#include <orepfrtb/orea/frtbcurvature.hpp>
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

void FrtbAnalyticImpl::buildDependencies() {
    auto plusInputs = QuantLib::ext::dynamic_pointer_cast<InputParameters>(inputs_);
    // build a Crif analytic if we need it
    const auto& frtbCrif = plusInputs->frtbCrif();
    if (!frtbCrif || frtbCrif->empty()) {
        auto crifAnalytic =
            AnalyticFactory::instance().build(crifLookupKey, inputs_, analytic()->analyticsManager(), false).second;
        addDependentAnalytic(crifLookupKey, crifAnalytic);
    }

}

void FrtbAnalyticImpl::runAnalytic(const QuantLib::ext::shared_ptr<ore::data::InMemoryLoader>& loader,
                                   const std::set<std::string>& runTypes) {

    auto plusInputs = QuantLib::ext::dynamic_pointer_cast<InputParameters>(inputs_);

    auto frtbCrif = plusInputs->frtbCrif();

    LOG("FrtbAnalytic::runAnalytic called");

    auto frtbAnalytic = static_cast<FrtbAnalytic*>(analytic());
    QL_REQUIRE(frtbAnalytic, "Analytic must be of type FrtbAnalytic");

    // Convert regulation parameters string to enum (single conversion point)
    auto regParamStr = plusInputs->regulationParameters();
    FrtbParameters::RegulationParameters regParam;
    if (regParamStr == "CRR2") {
        regParam = FrtbParameters::RegulationParameters::CRR2;
    } else if (regParamStr == "BCBS") {
        regParam = FrtbParameters::RegulationParameters::BCBS;
    } else {
        QL_FAIL("Unknown regulation_parameters value: " << regParamStr << ". Expected 'BCBS' or 'CRR2'");
    }

    // Pass the enum to BOTH objects
    auto riskWeights = QuantLib::ext::make_shared<FrtbRiskWeights>(plusInputs->baseCurrency(), regParam);
    auto correlationParameter = QuantLib::ext::make_shared<FrtbCorrelationParameters>(regParam);
    // if we dont have an frtb input crif we need to compute crif and convert it
/*    
    if (!frtbCrif || frtbCrif->empty()) {
        DLOG("No external frtb crif provided, calculate crif");
        // Compute CRIF / take SIMM Crif and convert into FRTB Crif
        auto crifAnalytic = dependentAnalytic<FrtbCrifAnalytic>(crifLookupKey);

        // Create and run a CRIF if none provided
        crifAnalytic->runAnalytic(loader);
        DLOG("crifAnalytic->runAnalytic finished");
        // save the crif as an intermediate file
        auto crifReport = crifAnalytic->getReport("FRTBCRIF", "frtbcrif");
        analytic()->addReport(label(), "crif", crifReport);
        DLOG("stored crif report");
        frtbCrif = crifAnalytic->crif();
        DLOG("Generate FRTB CRIF without curvature risk factors");
        QuantLib::ext::shared_ptr<InMemoryReport> frtbCrifNoCurvatureReport =
            QuantLib::ext::make_shared<InMemoryReport>();

        SimmReportWriter(plusInputs->reportNaString()).writeCrifReport(frtbCrifNoCurvatureReport, frtbCrif);

        analytic()->addReport(label(), "frtbcrif_without_curvature", frtbCrifNoCurvatureReport);
        DLOG("Compute curvature risk factors");
        // Add Curvature Risk records to FRTB CRIF
        FrtbStressTestArgs frtbStressTestArgs = {
            crifAnalytic->portfolio(),    // const QuantLib::ext::shared_ptr<ore::data::Portfolio>& portfolio;
            crifAnalytic->market(),       // QuantLib::ext::shared_ptr<ore::data::Market>& market;
            Market::defaultConfiguration, // const string& marketConfiguration;
            inputs_->pricingEngine(),     // const QuantLib::ext::shared_ptr<ore::data::EngineData>& engineData;
            crifAnalytic->configurations()
                .simMarketParams // QuantLib::ext::shared_ptr<ScenarioSimMarketParameters>& simMarketData;
        };

        analytic()->startTimer("Curvature calculation");
        FrtbCurvatureCalculator curvatureCalc(*frtbCrif, inputs_->baseCurrency(), frtbStressTestArgs, riskWeights,
                                              inputs_->refDataManager(), inputs_->simmNameMapper(),
                                              inputs_->useAtParCouponsTrades());
        analytic()->stopTimer("Curvature calculation");
        for (const auto& curvatureRecord : curvatureCalc.curvatureRisk()) {
            frtbCrif->addRecord(curvatureRecord);
        }
        DLOG("Curvature calculation finished");
        DLOG("Write curvature risk (stress test) report");
        auto curvatureRiskReport = curvatureCalc.getStressTestReport();
        if (curvatureRiskReport) {
            analytic()->addReport(label(), "frtb_curvature_stress",  curvatureRiskReport);
            curvatureRiskReport->toFile((inputs_->resultsPath() / "frtb_curvature_stresstest.xml").string());
        }
        DLOG("Write complete frtb crif report");
        QuantLib::ext::shared_ptr<InMemoryReport> frtbCrifReport = QuantLib::ext::make_shared<InMemoryReport>();

        SimmReportWriter("#NA").writeCrifReport(frtbCrifReport, frtbCrif);

        analytic()->addReport(label(), "frtbcrif", frtbCrifReport);
    }
*/
    // Convert SIMM Crif to FRTB CRIF format
    if (frtbCrif)
        frtbCrif = frtbCrif->aggregate();
    LOG("Starting FRTB-SA calculation...");
    if (frtbCrif && frtbCrif->hasCrifRecords()) {
        QuantLib::ext::shared_ptr<InMemoryReport> report = QuantLib::ext::make_shared<InMemoryReport>();
        QuantLib::ext::shared_ptr<InMemoryReport> rraoReport = QuantLib::ext::make_shared<InMemoryReport>();
        ext::shared_ptr<InMemoryReport> drcReport = ext::make_shared<InMemoryReport>();
        auto frtb = FrtbCalculator(riskWeights, correlationParameter, regParam,
                                   plusInputs->frtbDrcNsVariant(), plusInputs->frtbDrcScDecomposition());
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
    } else {
        StructuredAnalyticsWarningMessage(
            "FRTB", "Skipped Computation",
            "Couldn't load external crif or compute SIMM crif form porfolio file, please check inputs")
            .log();
    }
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
} // namespace oreplus

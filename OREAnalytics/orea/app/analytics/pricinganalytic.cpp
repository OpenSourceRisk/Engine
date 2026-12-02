/*
 Copyright (C) 2022 Quaternion Risk Management Ltd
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

#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <orea/app/analytics/pricinganalytic.hpp>
#include <orea/app/inputparameters.hpp>
#include <orea/app/reportwriters/pricingreportwriter.hpp>
#include <orea/engine/decomposedsensitivitystream.hpp>
#include <orea/engine/observationmode.hpp>
#include <orea/engine/parsensitivitycubestream.hpp>
#include <orea/engine/sensitivitycubestream.hpp>
#include <ored/marketdata/todaysmarket.hpp>
#include <ored/report/inmemoryreport.hpp>
#include <orea/app/analytics/addbermudanclones.hpp>

using namespace ore::data;
using namespace std::filesystem;

namespace ore {
namespace analytics {

/****************************************************************************
 * PRICING Analytic: NPV, CURVES, CASHFLOW, CASHFLOWNPV, SENSITIVITY, STRESS
 ***************************************************************************/

 void PricingVariables::loadVariablesImpl(const QuantLib::ext::shared_ptr<InputParameters>& inputs){
    inputs->loadParameter<bool>(outputCurves_, "curves", "active", false,
                                std::function<bool(const string&)>(parseBool));
    if (!outputCurves_)
        inputs->loadParameter<bool>(outputCurves_, "npv", "outputCurves", false,
                                    std::function<bool(const string&)>(parseBool));
    inputs->loadParameter<string>(curvesGrid_, "curves", "grid", false);
    inputs->loadParameter<string>(curvesMarketConfig_, "curves", "configuration", false);
    inputs->loadParameter<string>(curvesCalendar_, "curves", "calendar", false);
    inputs->loadParameter<bool>(computeTheta_, "sensitivity", "computeTheta", false, parseBool);
    inputs->loadParameter<Period>(thetaPeriod_, "sensitivity", "thetaPeriod", false, parsePeriod);
}

void PricingAnalyticImpl::overwriteResultCurrency(const std::string& ccy) { overwriteResultCurrency_ = ccy; }

void PricingAnalyticImpl::releaseMemory() {
    sensiAnalysis_.reset();
    parAnalysis_.reset();
}

void PricingAnalyticImpl::setUpConfigurations() {    
    if (find(begin(analytic()->analyticTypes()), end(analytic()->analyticTypes()), "SENSITIVITY") !=
        end(analytic()->analyticTypes())) {
        analytic()->configurations().simulationConfigRequired = true;
        analytic()->configurations().sensitivityConfigRequired = true;
    }

    analytic()->configurations().todaysMarketParams = inputs_->todaysMarketParams();
    analytic()->configurations().simMarketParams = inputs_->sensiSimMarketParams();
    analytic()->configurations().sensiScenarioData = inputs_->sensiScenarioData();

    setGenerateAdditionalResults(true);
}

void PricingAnalyticImpl::runAnalytic(
    const QuantLib::ext::shared_ptr<ore::data::InMemoryLoader>& loader,
    const std::set<std::string>& runTypes) {

    bool addBermudanClones = false;
    inputs_->loadParameter<bool>(addBermudanClones, "npv", "bermudanExerciseValue", false, parseBool);

    if (addBermudanClones && !bermudanClonesWereAdded_) {
        AddBermudanClones().augmentPortfolio(analytic()->portfolio());
        bermudanClonesWereAdded_ = true;
    }

    Settings::instance().evaluationDate() = inputs_->asof();
    ObservationMode::instance().setMode(inputs_->observationModel());

    // CURVES only needs the market (see writeCurves below); the other pricing sub-analytics
    // Only enforce the portfolio requirement if a portfolio-dependent sub-analytic is requested.
    static const std::set<std::string> portfolioIndependentTypes{"CURVES"};
    bool requiresPortfolio = false;
    for (const auto& rt : runTypes) {
        if (analytic()->analyticTypes().count(rt) > 0 && portfolioIndependentTypes.count(rt) == 0) {
            requiresPortfolio = true;
            break;
        }
    }
    QL_REQUIRE(!requiresPortfolio || inputs_->portfolio(), "PricingAnalytic::run: No portfolio loaded.");

    CONSOLEW("Pricing: Build Market");
    analytic()->buildMarket(loader);
    CONSOLE("OK");

    CONSOLEW("Pricing: Build Portfolio");
    if(requiresPortfolio)
        analytic()->buildPortfolio();
    CONSOLE("OK");

    // Check coverage
    for (const auto& rt : runTypes) {
        if (std::find(analytic()->analyticTypes().begin(), analytic()->analyticTypes().end(), rt) ==
            analytic()->analyticTypes().end()) {
            DLOG("requested analytic " << rt << " not covered by the PricingAnalytic");
        }
    }

    // This hook allows modifying the portfolio in derived classes before running the analytics below,
    // e.g. to apply SIMM exemptions.
    analytic()->modifyPortfolio();

    for (const auto& type : analytic()->analyticTypes()) {
        QuantLib::ext::shared_ptr<InMemoryReport> report = QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());
        InMemoryReport tmpReport;
        // skip analytics not requested
        if (runTypes.find(type) == runTypes.end())
            continue;

        std::string effectiveResultCurrency = inputs_->baseCurrency();
        if (!inputs_->resultCurrency().empty())
            effectiveResultCurrency = inputs_->resultCurrency();
        if (overwriteResultCurrency_) {
            effectiveResultCurrency = *overwriteResultCurrency_;
        }
        auto marketConfig = inputs_->marketConfig("pricing");
        if (type == "NPV") {
            CONSOLEW("Pricing: NPV Report");
            PricingReportWriter(inputs_->reportNaString())
                .writeNpv(*report, effectiveResultCurrency, analytic()->market(), marketConfig,
                          analytic()->portfolio());
            analytic()->addReport(type, "npv", report);
            CONSOLE("OK");
            if (inputs_->outputAdditionalResults()) {
                CONSOLEW("Pricing: Additional Results Report");
                QuantLib::ext::shared_ptr<InMemoryReport> addReport = QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());;
                ReportWriter(inputs_->reportNaString())
                    .writeAdditionalResultsReport(*addReport, analytic()->portfolio(), analytic()->market(),
                                                  marketConfig, effectiveResultCurrency, inputs_->additionalResultsReportPrecision());
                analytic()->addReport(type, "additional_results", addReport);
                CONSOLE("OK");

                CONSOLEW("Pricing: Additional Results Report Path Level");
                QuantLib::ext::shared_ptr<InMemoryReport> addReportPaths =
                    QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());
                ReportWriter(inputs_->reportNaString())
                    .writeAdditionalResultsPathLevelReport(*addReportPaths, analytic()->portfolio(),
                                                           inputs_->additionalResultsReportPrecision());
                analytic()->addReport(type, "additional_results_path_level", addReportPaths);
                CONSOLE("OK");

                CONSOLEW("Pricing: Model Calibration Reports");
                auto calReport = QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());
                ReportWriter(inputs_->reportNaString())
                    .writeModelCalibrationReport(*calReport, analytic()->portfolio());
                analytic()->addReport(type, "assetmodel_calibration", calReport);

                auto calDetailReport = QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());
                ReportWriter(inputs_->reportNaString())
                    .writeModelCalibrationDetailReport(*calDetailReport, analytic()->portfolio());
                analytic()->addReport(type, "assetmodel_calibration_detail", calDetailReport);
                CONSOLE("OK");
            }
            auto pVars = QuantLib::ext::dynamic_pointer_cast<PricingVariables>(inputVariables_);
            // If the standalone CURVES analytic is also requested, let it emit the (single) curves
            // report to avoid a duplicate "curves" report and the resulting disambiguated file names.
            bool curvesHandledSeparately =
                analytic()->analyticTypes().count("CURVES") > 0 && runTypes.count("CURVES") > 0;
            if (pVars && pVars->outputCurves_ && !curvesHandledSeparately) {
                CONSOLEW("Pricing: Curves Report");
                LOG("Write curves report");
                QuantLib::ext::shared_ptr<InMemoryReport> curvesReport = QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());
                DateGrid grid(pVars->curvesGrid_, parseCalendar(pVars->curvesCalendar_));
                std::string config = pVars->curvesMarketConfig_;
                PricingReportWriter(inputs_->reportNaString())
                    .writeCurves(*curvesReport, config, grid, *analytic()->configurations().todaysMarketParams,
                                 analytic()->market(), inputs_->continueOnError());
                analytic()->addReport(type, "curves", curvesReport);
                CONSOLE("OK");
            }
        } else if (type == "CURVES") {
            auto pVars = QuantLib::ext::dynamic_pointer_cast<PricingVariables>(inputVariables_);
            if (pVars && pVars->outputCurves_) {
                CONSOLEW("Pricing: Curves Report");
                LOG("Write curves report");
                QuantLib::ext::shared_ptr<InMemoryReport> curvesReport = QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());
                DateGrid grid(pVars->curvesGrid_, parseCalendar(pVars->curvesCalendar_));
                std::string config = pVars->curvesMarketConfig_;
                PricingReportWriter(inputs_->reportNaString())
                    .writeCurves(*curvesReport, config, grid, *analytic()->configurations().todaysMarketParams,
                                 analytic()->market(), inputs_->continueOnError());
                analytic()->addReport(type, "curves", curvesReport);
                CONSOLE("OK");
            }
        } else if (type == "CASHFLOW") {
            CONSOLEW("Pricing: Cashflow Report");
            PricingReportWriter(inputs_->reportNaString())
                .writeCashflow(*report, effectiveResultCurrency, analytic()->portfolio(), analytic()->market(),
                               marketConfig, inputs_->includePastCashflows());
            analytic()->addReport(type, "cashflow", report);
            CONSOLE("OK");
        } else if (type == "CASHFLOWNPV") {
            CONSOLEW("Pricing: Cashflow NPV report");
            PricingReportWriter(inputs_->reportNaString())
                .writeCashflow(tmpReport, effectiveResultCurrency, analytic()->portfolio(),
                               analytic()->market(),
                               marketConfig, inputs_->includePastCashflows());
            PricingReportWriter(inputs_->reportNaString())
                .writeCashflowNpv(*report, tmpReport, analytic()->market(), marketConfig,
                                  effectiveResultCurrency, inputs_->cashflowHorizon());
            analytic()->addReport(type, "cashflownpv", report);
            CONSOLE("OK");
        } else if (type == "SENSITIVITY") {
            CONSOLEW("Risk: Sensitivity Report");
            LOG("Sensi Analysis - Initialise");
            bool ccyConv = false;
            std::string configuration = inputs_->marketConfig("pricing");
            auto pVars = QuantLib::ext::dynamic_pointer_cast<PricingVariables>(inputVariables_);
            if (inputs_->nThreads() == 1) {
                LOG("Single-threaded sensi analysis");
                sensiAnalysis_ = QuantLib::ext::make_shared<SensitivityAnalysis>(
                    analytic()->portfolio(), analytic()->market(), marketConfig, inputs_->pricingEngine(),
                    analytic()->configurations().simMarketParams, analytic()->configurations().sensiScenarioData,
                    inputs_->sensiRecalibrateModels(), inputs_->sensiLaxFxConversion(),
                    analytic()->configurations().curveConfig, analytic()->configurations().todaysMarketParams, ccyConv,
                    inputs_->refDataManager(), inputs_->iborFallbackConfig(), true, inputs_->dryRun(),
                    inputs_->useAtParCouponsTrades(), inputs_->sensiParCurveConfigurations());
                LOG("Single-threaded sensi analysis created");
            } else {
                LOG("Multi-threaded sensi analysis");
                sensiAnalysis_ = QuantLib::ext::make_shared<SensitivityAnalysis>(
                    inputs_->nThreads(), inputs_->asof(), analytic()->loader(), analytic()->portfolio(), marketConfig,
                    inputs_->pricingEngine(), analytic()->configurations().simMarketParams,
                    analytic()->configurations().sensiScenarioData, inputs_->sensiRecalibrateModels(),
                    inputs_->sensiLaxFxConversion(), analytic()->configurations().curveConfig,
                    analytic()->configurations().todaysMarketParams, ccyConv, inputs_->refDataManager(),
                    inputs_->iborFallbackConfig(), true, inputs_->dryRun(), "sensi analysis",
                    inputs_->useAtParCouponsCurves(), inputs_->useAtParCouponsTrades(),
                    inputs_->sensiParCurveConfigurations());
                LOG("Multi-threaded sensi analysis created");
            }

            if (analytic()->offsetScenario() != nullptr) {
                sensiAnalysis_->setOffsetScenario(analytic()->offsetScenario());
                sensiAnalysis_->setOffsetSimMarketParams(analytic()->offsetSimMarketParams());
            }

            const set<RiskFactorKey::KeyType>& typesDisabled = analytic()->configurations().sensiScenarioData->parConversionExcludes();
            if (inputs_->parSensi() || inputs_->alignPillars()) {
                parAnalysis_= QuantLib::ext::make_shared<ParSensitivityAnalysis>(
                    inputs_->asof(), analytic()->configurations().simMarketParams,
                    *analytic()->configurations().sensiScenarioData, "",
                    true, typesDisabled);
                if (inputs_->alignPillars()) {
                    LOG("Sensi analysis - align pillars (for the par conversion or because alignPillars is enabled)");
                    parAnalysis_->alignPillars();
                    sensiAnalysis_->overrideTenors(true);
                } else {
                    LOG("Sensi analysis - skip aligning pillars");
                }
            }

            LOG("Sensi analysis - generate");
            sensiAnalysis_->registerProgressIndicator(
                QuantLib::ext::make_shared<ProgressLog>("sensitivities", 100, oreSeverity::notice));
            sensiAnalysis_->generateSensitivities();

            LOG("Sensi analysis - write sensitivity report in memory");
            auto baseCurrency = sensiAnalysis_->simMarketData()->baseCcy();

            QuantLib::ext::shared_ptr<SensitivityStream> ss =
                QuantLib::ext::make_shared<SensitivityCubeStream>(sensiAnalysis_->sensiCubes(), baseCurrency, analytic()->portfolio());

            if (inputs_->sensiDecomposition()) {
                ss = QuantLib::ext::make_shared<DecomposedSensitivityStream>(
                    ss, baseCurrency, analytic()->portfolio(), inputs_->refDataManager(),
                    analytic()->configurations().curveConfig, analytic()->configurations().sensiScenarioData,
                    analytic()->market());
            }

            PricingReportWriter(inputs_->reportNaString())
                .writeSensitivityReport(*report, ss, inputs_->sensiThreshold(), analytic()->market(), marketConfig,
                                        inputs_->sensiOutputPrecision());

            analytic()->addReport(type, "sensitivity", report);

            LOG("Sensi analysis - write sensitivity scenario report in memory");
            QuantLib::ext::shared_ptr<InMemoryReport> scenarioReport = QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());
            ReportWriter(inputs_->reportNaString())
                .writeScenarioReport(*scenarioReport, sensiAnalysis_->sensiCubes(), baseCurrency,
                                     inputs_->sensiThreshold());
            analytic()->addReport(type, "sensitivity_scenario", scenarioReport);

            auto simmSensitivityConfigReport = QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());
            PricingReportWriter(inputs_->reportNaString())
                .writeSensitivityConfigReport(*simmSensitivityConfigReport,
                                              sensiAnalysis_->scenarioGenerator()->shiftSizes(),
                                              sensiAnalysis_->scenarioGenerator()->baseValues(),
                                              sensiAnalysis_->scenarioGenerator()->keyToFactor());
            analytic()->addReport(type, "sensitivity_config", simmSensitivityConfigReport);

            if (inputs_->parSensi()) {
                LOG("Sensi analysis - par conversion");

                if (inputs_->optimiseRiskFactors()) {
                    std::set<RiskFactorKey> collectRiskFactors;
                    // collect risk factors of all cubes ...
                    for (auto const& c : sensiAnalysis_->sensiCubes()) {
                        auto currentRF = c->relevantRiskFactors();
                        // ... and combine for the par analysis
                        collectRiskFactors.insert(currentRF.begin(), currentRF.end());
                    }
                    parAnalysis_->relevantRiskFactors() = collectRiskFactors;
                    LOG("optimiseRiskFactors active : parSensi risk factors set to zeroSensi risk factors");
                }
                parAnalysis_->computeParInstrumentSensitivities(sensiAnalysis_->simMarket());
                QuantLib::ext::shared_ptr<InMemoryReport> parScenarioRatesReport =
                    QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());
                parAnalysis_->writeParRatesReport(*parScenarioRatesReport);
                analytic()->addReport(type, "scenario_par_rates", parScenarioRatesReport);

                QuantLib::ext::shared_ptr<ParSensitivityConverter> parConverter =
                    QuantLib::ext::make_shared<ParSensitivityConverter>(parAnalysis_->parSensitivities(),
                                                                        parAnalysis_->shiftSizes());
                auto parCube = QuantLib::ext::make_shared<ZeroToParCube>(sensiAnalysis_->sensiCubes(), parConverter,
                                                                         typesDisabled, true);
                LOG("Sensi analysis - write par sensitivity report in memory");
                QuantLib::ext::shared_ptr<SensitivityStream> pss = QuantLib::ext::make_shared<ParSensitivityCubeStream>(
                    parCube, baseCurrency, analytic()->portfolio());
                if (inputs_->sensiDecomposition()) {
                    pss = QuantLib::ext::make_shared<DecomposedSensitivityStream>(
                        pss, baseCurrency, analytic()->portfolio(), inputs_->refDataManager(),
                        analytic()->configurations().curveConfig, analytic()->configurations().sensiScenarioData,
                        analytic()->market());
                }
                // If the stream is going to be reused - wrap it into a buffered stream to gain some
                // performance. The cost for this is the memory footpring of the buffer.
                QuantLib::ext::shared_ptr<InMemoryReport> parSensiReport = QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());
                PricingReportWriter(inputs_->reportNaString())
                    .writeSensitivityReport(*parSensiReport, pss, inputs_->sensiThreshold(), analytic()->market(),
                                            marketConfig, inputs_->sensiOutputPrecision());
                analytic()->addReport(type, "par_sensitivity", parSensiReport);

                if (inputs_->outputJacobi()) {
                    QuantLib::ext::shared_ptr<InMemoryReport> jacobiReport = QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());
                    writeParConversionMatrix(parAnalysis_->parSensitivities(), *jacobiReport);
                    analytic()->addReport(type, "jacobi", jacobiReport);

                    QuantLib::ext::shared_ptr<InMemoryReport> jacobiInverseReport = QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());
                    parConverter->writeConversionMatrix(*jacobiInverseReport);
                    analytic()->addReport(type, "jacobi_inverse", jacobiInverseReport);
                }
            }
            else {
                LOG("Sensi Analysis - skip par conversion");
            }

            LOG("Sensi Analysis - Completed");
            CONSOLE("OK");
        } else {
            QL_FAIL("PricingAnalytic type " << type << " invalid");
        }
    }
}

} // namespace analytics
} // namespace ore

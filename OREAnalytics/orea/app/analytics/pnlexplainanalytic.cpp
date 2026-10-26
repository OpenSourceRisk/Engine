/*
 Copyright (C) 2024 Quaternion Risk Management Ltd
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
#include <orea/app/analytics/pnlexplainanalytic.hpp>
#include <orea/app/analytics/pricinganalytic.hpp>
#include <orea/app/analytics/utilities.hpp>
#include <orea/app/inputparameters.hpp>
#include <orea/engine/pnlexplainreport.hpp>
#include <orea/engine/sensitivityreportstream.hpp>
#include <orea/engine/filteredsensitivitystream.hpp>
#include <orea/scenario/scenarioshiftcalculator.hpp>
#include <orea/scenario/scenariowriter.hpp>
#include <orea/scenario/simplescenario.hpp>
#include <orea/scenario/simplescenariofactory.hpp>
#include <orea/scenario/zerotoparscenariogenerator.hpp>
#include <ored/marketdata/adjustedinmemoryloader.hpp>
#include <ored/report/inmemoryreport.hpp>

using namespace ore::data;

namespace ore {
namespace analytics {

void PnlExplainVariables::loadVariablesImpl(const QuantLib::ext::shared_ptr<InputParameters>& inputs) {    
    inputs->loadScenarioReader("pnlExplain", "historicalScenarioFile"),
    inputs->loadParameterXML<SensitivityScenarioData>(sensiScenarioData_, "pnlExplain", "sensitivityConfigFile");
    if (!sensiScenarioData_)
        sensiScenarioData_ = inputs->sensiScenarioData();
    inputs->loadParameter<bool>(parSensitivity_, "pnlExplain", "parSensitivity", false, parseBool);
    if (parSensitivity_)
        inputs->setParSensi(parSensitivity_);
    inputs->loadParameter<bool>(riskFactorLevel_, "pnlExplain", "riskFactorLevelReporting", false, parseBool);
    inputs->loadParameter<string>(portfolioFilter_, "pnlExplain", "portfolioFilter", false);
    inputs->loadParameterXML<ReturnConfiguration>(returnConfiguration_, "pnlExplain", "returnConfigFile");
}

void PnlExplainAnalyticImpl::setUpConfigurations() {
    auto pnlExVars = ext::dynamic_pointer_cast<PnlExplainVariables>(inputVariables_);
    analytic()->configurations().simulationConfigRequired = true;
    analytic()->configurations().sensitivityConfigRequired = true;
    analytic()->configurations().todaysMarketParams = inputs_->todaysMarketParams();
    analytic()->configurations().simMarketParams = pnlVariables_->simMarketParams_;
    analytic()->configurations().sensiScenarioData = pnlExVars->sensiScenarioData_;
}

void PnlExplainAnalyticImpl::buildDependencies() {
    auto pnlExVars = ext::dynamic_pointer_cast<PnlExplainVariables>(inputVariables_);
    auto sensiAnalytic =
        AnalyticFactory::instance().build("SENSITIVITY", inputs_, analytic()->analyticsManager(), false);
    if (sensiAnalytic.second)
        addDependentAnalytic(sensiLookupKey, sensiAnalytic.second);

    auto pnlAnalytic = AnalyticFactory::instance().build("PNL", inputs_, analytic()->analyticsManager(), false);
    if (pnlAnalytic.second)
        addDependentAnalytic(pnlLookupKey, pnlAnalytic.second, true);
    pnlVariables_ = pnlAnalytic.second->impl()->inputVariablesAs<PnlVariables>();
    
    sensiAnalytic.second->configurations().simMarketParams = pnlVariables_->simMarketParams_;
    sensiAnalytic.second->configurations().sensiScenarioData = pnlExVars->sensiScenarioData_;
}

void PnlExplainAnalyticImpl::runAnalytic(const QuantLib::ext::shared_ptr<ore::data::InMemoryLoader>& loader,
        const std::set<std::string>& runTypes) {

    auto pnlExVars = ext::dynamic_pointer_cast<PnlExplainVariables>(inputVariables_);
    CONSOLEW("PNL Explain: Build Market");
    analytic()->buildMarket(loader);
    CONSOLE("OK");

    CONSOLEW("PNL Explain: Build Portfolio");
    analytic()->buildPortfolio();
    CONSOLE("OK");

    auto pnlexplainAnalytic = static_cast<PnlExplainAnalytic*>(analytic());
    QL_REQUIRE(pnlexplainAnalytic, "Analytic must be of type PnlExplainAnalytic");

    auto pnlAnalytic = dependentAnalytic(pnlLookupKey);
    pnlAnalytic->configurations().todaysMarketParams = analytic()->configurations().todaysMarketParams;
    pnlAnalytic->configurations().simMarketParams = analytic()->configurations().simMarketParams;
    pnlAnalytic->runAnalytic(loader);
    auto pnlReport = pnlAnalytic->getReport("PNL", "pnl");

    auto sensiAnalytic = dependentAnalytic(sensiLookupKey);

    // Explicitily set the sensi threshold to 0.0 for sensi analysis, this ensures we get a delta entry for each gamma
    // TODO: Pass the threshold into the sensi analytic
    inputs_->setSensiThreshold(QuantLib::Null<QuantLib::Real>());
    sensiAnalytic->runAnalytic(loader, {"SENSITIVITY"});

    QuantLib::ext::shared_ptr<InMemoryReport> sensireport;
    QuantLib::ext::shared_ptr<ParSensitivityAnalysis> parSensiAnalysis;
    if (inputs_->parSensi()) {
        sensireport = sensiAnalytic->getReport("SENSITIVITY", "par_sensitivity");
        auto sensiImpl = static_cast<PricingAnalyticImpl*>(sensiAnalytic->impl().get());
        parSensiAnalysis = sensiImpl->parAnalysis();
    } else {
        sensireport = sensiAnalytic->getReport("SENSITIVITY", "sensitivity");
    }

    analytic()->addReport(label_, "sensitivity", sensireport);
    QuantLib::ext::shared_ptr<SensitivityStream> ss = ext::make_shared<SensitivityReportStream>(sensireport);
    ss = QuantLib::ext::make_shared<FilteredSensitivityStream>(ss, 1e-6);

    auto sensiReports = sensiAnalytic->reports();

    QuantLib::ext::shared_ptr<ore::data::AdjustmentFactors> adjFactors;
    if (auto adjLoader = QuantLib::ext::dynamic_pointer_cast<AdjustedInMemoryLoader>(loader))
        adjFactors = QuantLib::ext::make_shared<ore::data::AdjustmentFactors>(adjLoader->adjustmentFactors());

    // dates needed for scenarios
    set<Date> pnlDates;
    pnlDates.insert(inputs_->asof());
    pnlDates.insert(pnlVariables_->pnlDate_);
    TimePeriod period({inputs_->asof(), pnlVariables_->pnlDate_});

    auto pnlImpl = static_cast<PnlAnalyticImpl*>(pnlAnalytic->impl().get());
    QL_REQUIRE(pnlImpl, "Impl must of type PNLAnalyticImpl");
    auto t0Scenario = pnlImpl->t0Scenario();
    auto t1Scenario = pnlImpl->t1Scenario();

    QuantLib::ext::shared_ptr<HistoricalScenarioGenerator> scenarios;
    if (!pnlExVars->scenarioReader_) {
        vector<QuantLib::ext::shared_ptr<ore::analytics::Scenario>> histScens = {t0Scenario, t1Scenario};

        QuantLib::ext::shared_ptr<HistoricalScenarioLoader> scenarioLoader =
            QuantLib::ext::make_shared<HistoricalScenarioLoader>(histScens, pnlDates);

        auto zeroScenarios = QuantLib::ext::make_shared<HistoricalScenarioGenerator>(
            scenarioLoader, QuantLib::ext::make_shared<SimpleScenarioFactory>(),
            pnlExVars->returnConfiguration_ ? pnlExVars->returnConfiguration_ : QuantLib::ext::make_shared<ReturnConfiguration>(),
            adjFactors, "hs_");

        zeroScenarios->baseScenario() = t0Scenario;

        if (pnlExVars->parSensitivity_) {

            // we must take the simMarket from the sensiAnalysis, since this is the market our parInstruments are registered with
            auto sensiImpl = static_cast<PricingAnalyticImpl*>(sensiAnalytic->impl().get());
            QuantLib::ext::shared_ptr<ScenarioSimMarket> t0SimMarket = sensiImpl->sensiAnalysis()->simMarket();
                        
            auto sgen = QuantLib::ext::make_shared<StaticScenarioGenerator>();      
            // ensure we reset the scenario to t0 scenario
            sgen->setScenario(pnlImpl->t0Scenario());
            t0SimMarket->scenarioGenerator() = sgen;

            // use difference scenarios for par sensi pnl explain
            zeroScenarios->setGenerateDifferenceScenarios(true);
            
            QL_REQUIRE(parSensiAnalysis, "Par Sensi Analysis required");
            auto parScenarios = QuantLib::ext::make_shared<ZeroToParScenarioGenerator>(zeroScenarios, t0SimMarket,
                                                                               parSensiAnalysis->parInstruments());
            
            QuantLib::ext::shared_ptr<InMemoryReport> parScenarioReport =
                QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());                        
            auto sw = ScenarioWriter(nullptr, parScenarioReport);
            sw.writeScenario(parScenarios->baseScenario(), true);
            for (auto d : parScenarios->endDates())
                sw.writeScenario(parScenarios->next(d), false);
            
            analytic()->addReport(label(), "par_scenarios", parScenarioReport);
            scenarios = parScenarios;
        } else
            scenarios = zeroScenarios;
    } else {
        auto returnConfig = pnlExVars->returnConfiguration_
                                ? pnlExVars->returnConfiguration_
                                : QuantLib::ext::make_shared<ReturnConfiguration>();
        auto scenarios = buildHistoricalScenarioGenerator(
            pnlExVars->scenarioReader_, adjFactors, pnlDates, analytic()->configurations().simMarketParams,
            analytic()->configurations().todaysMarketParams, returnConfig);
        scenarios->baseScenario() = t0Scenario;
    }

    ext::shared_ptr<ScenarioShiftCalculator> shiftCalculator = ext::make_shared<ScenarioShiftCalculator>(
        analytic()->configurations().sensiScenarioData, analytic()->configurations().simMarketParams);

    std::unique_ptr<MarketRiskReport::SensiRunArgs> sensiArgs =
        std::make_unique<MarketRiskReport::SensiRunArgs>(ss, shiftCalculator);

    auto pnlExplainReport = ext::make_shared<PnlExplainReport>(
        inputs_->baseCurrency(), analytic()->portfolio(), pnlExVars->portfolioFilter_, period, pnlReport, scenarios,
        std::move(sensiArgs), nullptr, nullptr, true, pnlExVars->riskFactorLevel_);

    LOG("Call PNL Explain calculation");
    CONSOLEW("Risk: PNL Explain Calculation");
    ext::shared_ptr<MarketRiskReport::Reports> reports = ext::make_shared<MarketRiskReport::Reports>();
    QuantLib::ext::shared_ptr<InMemoryReport> pnlExplainOutput = QuantLib::ext::make_shared<InMemoryReport>(inputs_->reportBufferSize());
    reports->add(pnlReport);
    reports->add(sensireport);
    reports->add(pnlExplainOutput);

    pnlExplainReport->calculate(reports);
    analytic()->addReport(label_, "pnl_explain", pnlExplainOutput);
}

} // namespace analytics
} // namespace ore

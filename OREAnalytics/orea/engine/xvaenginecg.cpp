/*
 Copyright (C) 2023 Quaternion Risk Management Ltd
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

#include <qle/utilities/osutils.hpp>
#include <orea/app/reportwriters/xvareportwriter.hpp>
#include <qle/termstructures/creditcurve.hpp>
#include <orea/cube/npvcube.hpp>
#include <orea/cube/npvsensicube.hpp>
#include <orea/cube/sensitivitycube.hpp>
#include <orea/engine/sensitivitycubestream.hpp>
#include <orea/engine/simpledynamicsimm.hpp>
#include <orea/engine/xvaenginecg.hpp>
#include <orea/scenario/deltascenariofactory.hpp>
#include <orea/simm/simmbucketmapperbase.hpp>
#include <orea/simm/simmconfigurationisdav2_6_5.hpp>

#include <ored/portfolio/structuredtradeerror.hpp>
#include <ored/portfolio/swap.hpp>
#include <ored/portfolio/tradeutils.hpp>
#include <ored/report/inmemoryreport.hpp>
#include <ored/scripting/engines/scriptedinstrumentpricingenginecg.hpp>
#include <ored/utilities/to_string.hpp>

#include <qle/ad/backwardderivatives.hpp>
#include <qle/ad/forwardderivatives.hpp>
#include <qle/ad/forwardevaluation.hpp>
#include <qle/ad/ssaform.hpp>
#include <qle/instruments/payment.hpp>
#include <qle/math/randomvariable_ops.hpp>
#include <qle/methods/multipathvariategenerator.hpp>
#include <ored/portfolio/enginefactory.hpp>

#include <boost/accumulators/accumulators.hpp>
#include <boost/accumulators/statistics/stats.hpp>
#include <boost/accumulators/statistics/weighted_sum.hpp>
#include <boost/bimap.hpp>

namespace ore {
namespace analytics {

// helper type for std:visit
template <class... Ts> struct overloads : Ts... {
    using Ts::operator()...;
};

XvaEngineCG::Mode parseXvaEngineCgMode(const std::string& s) {
    if (s == "Disabled") {
        return XvaEngineCG::Mode::Disabled;
    } else if (s == "CubeGeneration") {
        return XvaEngineCG::Mode::CubeGeneration;
    } else if (s == "Full") {
        return XvaEngineCG::Mode::Full;
    } else {
        QL_FAIL("parseXvaEngineCgMode(" << s << "): not recognized, expected 'CubeGeneration' or 'Full'.");
    }
}

std::ostream& operator<<(std::ostream& os, XvaEngineCG::Mode m) {
    if (m == XvaEngineCG::Mode::Disabled)
        return os << "Disabled";
    else if (m == XvaEngineCG::Mode::CubeGeneration)
        return os << "CubeGeneration";
    else if (m == XvaEngineCG::Mode::Full)
        return os << "Full";
    else
        QL_FAIL(
            "operator<<(" << static_cast<int>(m)
                          << "): enum with this integer representation is not handled. Internal error, contact dev.");
}

namespace {
std::size_t numberOfStochasticRvs(const std::vector<RandomVariable>& v) {
    return std::count_if(v.begin(), v.end(),
                         [](const RandomVariable& r) { return r.initialised() && !r.deterministic(); });
}
} // namespace

XvaEngineCG::~XvaEngineCG() {
    if (externalCalculationId_)
        ComputeEnvironment::instance().context().disposeCalculation(externalCalculationId_);
}

XvaEngineCG::XvaEngineCG(const Mode mode, const Size nThreads, const Date& asof,
                         const QuantLib::ext::shared_ptr<ore::data::Loader>& loader,
                         const QuantLib::ext::shared_ptr<ore::data::CurveConfigurations>& curveConfigs,
                         const QuantLib::ext::shared_ptr<ore::data::TodaysMarketParameters>& todaysMarketParams,
                         const QuantLib::ext::shared_ptr<ore::analytics::ScenarioSimMarketParameters>& simMarketData,
                         const QuantLib::ext::shared_ptr<ore::data::EngineData>& engineData,
                         const QuantLib::ext::shared_ptr<ore::analytics::CrossAssetModelData>& crossAssetModelData,
                         const QuantLib::ext::shared_ptr<ore::analytics::ScenarioGeneratorData>& scenarioGeneratorData,
                         const QuantLib::ext::shared_ptr<ore::data::Portfolio>& portfolio,
                         const string& marketConfiguration, const string& marketConfigurationInCcy,
                         const QuantLib::ext::shared_ptr<ore::analytics::SensitivityScenarioData>& sensitivityData,
                         const QuantLib::ext::shared_ptr<ReferenceDataManager>& referenceData,
                         const QuantLib::ext::shared_ptr<IborFallbackConfig>& iborFallbackConfig,
                         const bool bumpCvaSensis, const bool enableDynamicIM, const Size dynamicIMStepSize,
                         const Size regressionOrder, const Real regressionVarianceCutoff,
                         const Size regressionOrderDynamicIm, const double regressionVarianceCutoffDynamicIm,
                         const bool tradeLevelBreakDown, const std::vector<Size>& regressionReportTimeStepsDynamicIM,
                         const bool useRedBlocks, const bool useExternalComputeDevice,
                         const bool externalDeviceCompatibilityMode,
                         const bool useDoublePrecisionForExternalCalculation, const std::string& externalComputeDevice,
                         const bool usePythonIntegration, const bool usePythonIntegrationDynamicIm,
                         const Size regressionCacheSize, const bool enableCgOptimization,
                         const bool continueOnCalibrationError, const bool allowModelFallbacks,
                         const bool continueOnError, const bool useAtParCouponsCurves, const bool useAtParCouponsTrades,
                         const std::string& context)
    : mode_(mode), asof_(asof), loader_(loader), curveConfigs_(curveConfigs), todaysMarketParams_(todaysMarketParams),
      simMarketData_(simMarketData), engineData_(engineData), crossAssetModelData_(crossAssetModelData),
      scenarioGeneratorData_(scenarioGeneratorData), portfolio_(portfolio), marketConfiguration_(marketConfiguration),
      marketConfigurationInCcy_(marketConfigurationInCcy), sensitivityData_(sensitivityData),
      referenceData_(referenceData), iborFallbackConfig_(iborFallbackConfig), bumpCvaSensis_(bumpCvaSensis),
      enableDynamicIM_(enableDynamicIM), dynamicIMStepSize_(dynamicIMStepSize), regressionOrder_(regressionOrder),
      regressionVarianceCutoff_(regressionVarianceCutoff), regressionOrderDynamicIm_(regressionOrderDynamicIm),
      regressionVarianceCutoffDynamicIm_(regressionVarianceCutoffDynamicIm), tradeLevelBreakDown_(tradeLevelBreakDown),
      regressionReportTimeStepsDynamicIM_(regressionReportTimeStepsDynamicIM), useRedBlocks_(useRedBlocks),
      useExternalComputeDevice_(useExternalComputeDevice),
      externalDeviceCompatibilityMode_(externalDeviceCompatibilityMode),
      useDoublePrecisionForExternalCalculation_(useDoublePrecisionForExternalCalculation),
      externalComputeDevice_(externalComputeDevice), usePythonIntegration_(usePythonIntegration),
      usePythonIntegrationDynamicIm_(usePythonIntegrationDynamicIm), regressionCacheSize_(regressionCacheSize),
      enableCgOptimization_(enableCgOptimization), continueOnCalibrationError_(continueOnCalibrationError),
      allowModelFallbacks_(allowModelFallbacks), continueOnError_(continueOnError),
      useAtParCouponsCurves_(useAtParCouponsCurves), useAtParCouponsTrades_(useAtParCouponsTrades), context_(context),
      randomVariableRegressionCache_(regressionCacheSize * (1 << 20)) {}

void XvaEngineCG::buildT0Market() {
    DLOG("XvaEngineCG: build init market");
    auto timer = QuantExt::os::nanosecondsClock();
    initMarket_ = QuantLib::ext::make_shared<ore::data::TodaysMarket>(
        asof_, todaysMarketParams_, loader_, curveConfigs_, continueOnError_, true, true, referenceData_, false,
        iborFallbackConfig_, false, true, useAtParCouponsCurves_);
    timing_t0_ = (QuantExt::os::nanosecondsClock() - timer);
    DLOG("XvaEngineCG: build init market done");
}

void XvaEngineCG::buildSsm() {
    DLOG("XvaEngineCG: build sim market");

    auto timer = QuantExt::os::nanosecondsClock();

    // note: set useSpreadedTermStructures == true here even if sensi config does not have that
    simMarket_ = QuantLib::ext::make_shared<ore::analytics::ScenarioSimMarket>(
        initMarket_, simMarketData_, marketConfiguration_, *curveConfigs_, *todaysMarketParams_, continueOnError_, true,
        false, false, iborFallbackConfig_, true);

    simMarketObs_ = static_pointer_cast<ore::data::Market>(simMarket_);

    timing_ssm_ = (QuantExt::os::nanosecondsClock() - timer);
    DLOG("XvaEngineCG: build sim market done");
}

void XvaEngineCG::buildCam() {
    DLOG("XvaEngineCG: build cam model builder");

    auto timer = QuantExt::os::nanosecondsClock();

    // note: sim market has one config only, no in-ccy config to calibrate IR components
    // TODO: hardcoded "allowChangingFallbacks" to false here, we might want to revisit this when calculating e.g.
    // stress
    camBuilder_ = QuantLib::ext::make_shared<CrossAssetModelBuilder>(
        simMarketObs_, crossAssetModelData_, marketConfigurationInCcy_, marketConfiguration_, marketConfiguration_,
        marketConfiguration_, marketConfiguration_, marketConfiguration_, false, continueOnCalibrationError_,
        std::string(), "xva engine cg - cam builder", false, allowModelFallbacks_);

    // Set up gaussian cam cg model

    DLOG("XvaEngineCG: build cam cg model");

    QL_REQUIRE(
        crossAssetModelData_->discretization() == CrossAssetModel::Discretization::Euler,
        "XvaEngineCG: cam is required to use discretization 'Euler', please update simulation parameters accordingly.");

    std::vector<std::string> currencies(1, crossAssetModelData_->domesticCurrency());
    std::vector<Handle<YieldTermStructure>> curves;
    std::vector<Handle<Quote>> fxSpots;
    std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<InterestRateIndex>>> irIndices;
    std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<ZeroInflationIndex>>> infIndices;
    std::vector<std::string> indices;
    std::vector<std::string> indexCurrencies;

    for (auto const& ccy : crossAssetModelData_->currencies()) {
        if (ccy != crossAssetModelData_->domesticCurrency())
            currencies.push_back(ccy);
    }

    QL_REQUIRE(!currencies.empty(),
               "XvaEngineCG::buildCam(): check simulation setup, there has to be one currency at least.");

    for (auto const& ccy : currencies) {
        curves.push_back(simMarket_->discountCurve(ccy));
    }

    for (Size i = 1; i < currencies.size(); ++i) {
        fxSpots.push_back(simMarket_->fxSpot(currencies[i] + currencies[0]));
        indices.push_back("FX-GENERIC-" + currencies[i] + "-" + currencies[0]);
        indexCurrencies.push_back(currencies[i]);
    }

    for (auto const& ind : simMarketData_->indices()) {
        irIndices.push_back(std::make_pair(ind, *simMarket_->iborIndex(ind)));
    }

    for (auto const& [ind, dsc] : simMarketData_->swapIndices()) {
        irIndices.push_back(std::make_pair(ind, *simMarket_->swapIndex(ind)));
        if (std::find_if(irIndices.begin(), irIndices.end(),
                         [&dsc](const std::pair<std::string, QuantLib::ext::shared_ptr<InterestRateIndex>>& p) {
                             return p.first == dsc;
                         }) == irIndices.end())
            irIndices.push_back(std::make_pair(dsc, *simMarket_->iborIndex(dsc)));
    }

    // note: - these must be fine enough for Euler, e.g. weekly over the whole simulation period

    valuationDates_ = scenarioGeneratorData_->getGrid()->valuationDates();
    closeOutDates_ = scenarioGeneratorData_->getGrid()->closeOutDates();
    if (scenarioGeneratorData_->withCloseOutLag() && scenarioGeneratorData_->withMporStickyDate()) {
        std::vector<Date> tmp = scenarioGeneratorData_->getGrid()->valuationDates();
        simulationDates_ = std::set<Date>(valuationDates_.begin(), valuationDates_.end());
        stickyCloseOutDates_ = scenarioGeneratorData_->getGrid()->closeOutDates();
    } else {
        std::vector<Date> tmp = scenarioGeneratorData_->getGrid()->dates();
        simulationDates_ = std::set<Date>(tmp.begin(), tmp.end());
        stickyCloseOutDates_.clear();
    }

    QL_REQUIRE(stickyCloseOutDates_.empty() || stickyCloseOutDates_.size() == simulationDates_.size(),
               "XvaEngineCG::buildCam(): sticky close out dates size ("
                   << stickyCloseOutDates_.size() << ") do not match simulation dates size (" << simulationDates_.size()
                   << ") - internal error!");

    Size timeStepsPerYear =
        scenarioGeneratorData_->timeStepsPerYear() == Null<Size>() ? 0 : scenarioGeneratorData_->timeStepsPerYear();

    // note: projectedStateProcessIndices can be removed from GaussianCamCG constructor most probably?
    model_ = QuantLib::ext::make_shared<GaussianCamCG>(
        camBuilder_->model(), scenarioGeneratorData_->samples(), currencies, curves, fxSpots, irIndices, infIndices,
        indices, indexCurrencies, simulationDates_, iborFallbackConfig_, std::vector<std::string>(),
        stickyCloseOutDates_, timeStepsPerYear, enableCgOptimization_);

    model_->calculate();

    timing_parta_ = (QuantExt::os::nanosecondsClock() - timer);
    DLOG("XvaEngineCG: build cam cg model done - graph size is " << model_->computationGraph()->size());
}

void XvaEngineCG::buildPortfolio() {
    DLOG("XvaEngineCG: build trades (" << portfolio_->size() << ").");

    auto timer = QuantExt::os::nanosecondsClock();

    QL_REQUIRE(engineData_, "XvaEngineCG: no engine data given.");
    auto edCopy = QuantLib::ext::make_shared<EngineData>(*engineData_);
    edCopy->globalParameters()["GenerateAdditionalResults"] = "false";
    edCopy->globalParameters()["RunType"] = "NPV";
    map<MarketContext, string> configurations;
    configurations[MarketContext::irCalibration] = marketConfigurationInCcy_;
    configurations[MarketContext::fxCalibration] = marketConfiguration_;
    configurations[MarketContext::pricing] = marketConfiguration_;

    engineFactory_ = QuantLib::ext::make_shared<EngineFactory>(
        edCopy, simMarket_, configurations, referenceData_, iborFallbackConfig_,
        EngineBuilderFactory::instance().generateAmcCgEngineBuilders(
            model_, std::vector<Date>(simulationDates_.begin(), simulationDates_.end())));

    portfolio_->build(engineFactory_, "xva engine cg", true, useAtParCouponsTrades_);

    timing_pf_ = (QuantExt::os::nanosecondsClock() - timer);
    DLOG("XvaEngineCG: build trades (" << portfolio_->size() << ") done.");
}

namespace {
std::map<std::set<std::string>, std::string>
buildBaseCcySuggestions(const ext::shared_ptr<GaussianCamCG>& model,
                        const std::set<std::set<std::string>>& currencySets, const bool v1LocalBaseCcyHandling) {

    std::map<std::set<std::string>, std::string> result;

    std::vector<std::set<std::string>> ccySets(currencySets.begin(), currencySets.end());
    std::vector<bool> processed(ccySets.size(), false);
    std::map<std::string, Size> freq;

    for (Size i = 0; i < ccySets.size(); ++i) {
        if (ccySets[i].size() == 1) {
            // one-ccy sets map to that currency, trivially
            result[ccySets[i]] = *ccySets[i].begin();
            processed[i] = true;
        } else {
            // for the others, build a frequency map
            for (auto const& ccy : ccySets[i]) {
                freq[ccy]++;
            }
        }
    }

    // process the frequency map

    std::vector<std::pair<Size, std::string>> frequencies;
    for (auto const& [k, v] : freq)
        frequencies.push_back(std::make_pair(v, k));

    std::sort(frequencies.begin(), frequencies.end());

    for (int f = frequencies.size() - 1; f >= 0; --f) {
        for (Size i = 0; i < ccySets.size(); ++i) {
            if (!processed[i] && ccySets[i].find(frequencies[f].second) != ccySets[i].end()) {
                // in v1 local base currency handling we map to the global base ccy whenever there is more than one
                // currency involved, in v2 we can take any ccy from the set
                result[ccySets[i]] = v1LocalBaseCcyHandling ? model->baseCurrency() : frequencies[f].second;
                processed[i] = true;
            }
        }
    }

    // check and return result

    QL_REQUIRE(std::all_of(processed.begin(), processed.end(), std::identity()),
               "XvaEngineCG::buildBaseCcySuggestions(): internal error, not all ccy sets were processed.");

    return result;
}
} // namespace

void XvaEngineCG::buildCgPartB() {
    DLOG("XvaEngineCG: build computation graph for all trades (part B)");

    // Build computation graph for all trades ("part B") and
    // - store npv, amc npv nodes

    auto timer = QuantExt::os::nanosecondsClock();
    auto g = model_->computationGraph();

    tradeExposureValuation_.resize(portfolio_->trades().size(),
                                   std::vector<std::vector<TradeExposure>>(valuationDates_.size() + 1));
    if (!closeOutDates_.empty())
        tradeExposureCloseOut_.resize(portfolio_->trades().size(),
                                      std::vector<std::vector<TradeExposure>>(valuationDates_.size() + 1));

    tradeExposureMetaInfo_.resize(portfolio_->trades().size());

    // prepare trade data for processing

    struct TradeData {
        Size tradeIndex;
        std::string tradeId;
        std::string tradeType;
        std::string tradeComponent;
        QuantLib::ext::shared_ptr<AmcCgPricingEngine> engine;
        double multiplier;
    };

    std::vector<TradeData> tradeData;

    Size tradeIndex = 0;
    for (auto it = portfolio_->trades().begin(); it != portfolio_->trades().end(); ++it, ++tradeIndex) {

        auto const& id = it->first;
        auto const& trade = it->second;

        // handle failed trades

        if (trade->tradeType() == "Failed")
            continue;

        try {

            // unpack CompositeInstrumentWrapper

            auto wrappers = unpackCompositeInstrumentWrappers({trade->instrument()});

            // process the wrappers

            for (auto const& wrapper : wrappers) {

                // store main ql instrument and its multipliers in provisional qlInstruments container

                std::set<std::pair<QuantLib::ext::shared_ptr<QuantLib::Instrument>, Real>> qlInstruments{
                    std::make_pair(wrapper->qlInstrument(), wrapper->multiplier())};

                // extract fees resp. store non-fees as al instruments to be processed in qlInstruments container

                std::map<std::string, std::pair<std::vector<Real>, std::vector<std::string>>> tradeFees;

                for (Size i = 0; i < wrapper->additionalInstruments().size(); ++i) {
                    if (auto p = QuantLib::ext::dynamic_pointer_cast<QuantExt::Payment>(
                            wrapper->additionalInstruments()[i])) {
                        tradeFees[p->currency().code()].first.push_back(
                            p->cashFlow()->amount() * trade->instrument()->additionalMultipliers()[i]);
                        tradeFees[p->currency().code()].second.push_back(ore::data::to_string(p->cashFlow()->date()));
                    } else {
                        qlInstruments.insert(
                            std::make_pair(wrapper->additionalInstruments()[i], wrapper->additionalMultipliers()[i]));
                    }
                }

                // unpack composite ql / qle instruments

                qlInstruments = unpackCompositeInstruments(qlInstruments);

                // add trade fees to ql instrument container

                for (auto const& [ccy, flows] : tradeFees) {
                    additionalTrades_.push_back(QuantLib::ext::make_shared<ore::data::Swap>(
                        Envelope(),
                        std::vector<LegData>{
                            LegData(QuantLib::ext::make_shared<CashflowData>(flows.first, flows.second), false, ccy)}));
                    additionalTrades_.back()->build(engineFactory_);
                    qlInstruments.insert(std::make_pair(additionalTrades_.back()->instrument()->qlInstrument(), 1.0));
                }

                // process ql instruments

                Size counter = 0;
                for (auto const& [qlInstr, mult] : qlInstruments) {
                    // trigger setupArguments()
                    if (!qlInstr->isCalculated())
                        qlInstr->recalculate();
                    auto engine = QuantLib::ext::dynamic_pointer_cast<AmcCgPricingEngine>(qlInstr->pricingEngine());
                    QL_REQUIRE(engine, "engine is null for component " << counter << ". This is unexpected.");
                    tradeData.push_back(
                        {tradeIndex, id, trade->tradeType(), "comp_" + std::to_string(counter), engine, mult});
                    ++counter;
                }
            }

        } catch (const std::exception& e) {
            StructuredTradeErrorMessage(
                trade, "XvaEngineCG::buildCgPartB(): Failed to set up trade data, trade will be ignored in exposure.",
                e.what())
                .log();
        }
    }

    DLOG("TradeData set up with " << tradeData.size() << " entries.");

    // build base ccy suggestions

    std::set<std::set<std::string>> currencySets;
    for (auto const& d : tradeData) {
        auto s = d.engine->relevantCurrencySets();
        currencySets.insert(s.begin(), s.end());
    }

    // v1 local base ccy handling, this is all our model implementation can handle at the moment
    auto baseCcySuggestions = buildBaseCcySuggestions(model_, currencySets, true);
    auto baseCcySuggestionsFct = [baseCcySuggestions](const std::set<std::string>& ccySet) {
        if (auto r = baseCcySuggestions.find(ccySet); r != baseCcySuggestions.end())
            return r->second;
        else
            return std::string();
    };

    DLOG("Built local base currency suggestions:");
    for (auto const& [k, v] : baseCcySuggestions) {
        DLOG(boost::join(k, ",") << " -> " << v);
    }

    // build the cg of the trades

    auto populateTradeExposure = [&](const Size tradeIndex, std::vector<std::vector<std::vector<TradeExposure>>>& data,
                                     const std::vector<TradeExposure>& tradeExposure) {
        auto& tmpValuation = data[tradeIndex];
        tmpValuation[0].push_back(tradeExposure[0]);
        for (std::size_t i = 0; i < valuationDates_.size(); ++i) {
            if (closeOutDates_.empty() || !stickyCloseOutDates_.empty()) {
                tmpValuation[i + 1].push_back(tradeExposure[i + 1]);
            } else {
                std::size_t index =
                    std::distance(simulationDates_.begin(),
                                  std::find(simulationDates_.begin(), simulationDates_.end(), valuationDates_[i]));
                tmpValuation[i + 1].push_back(tradeExposure[index + 1]);
            }
        }
    };

    auto processTrade = [&](const Size tradeIndex, const std::string& tradeId, const std::string& tradeType,
                            const std::string& tradeComponent,
                            const QuantLib::ext::shared_ptr<AmcCgPricingEngine>& engine, double multiplier) {
        std::vector<TradeExposure> tradeExposure, tradeExposureCloseOut;
        TradeExposureMetaInfo metaInfo;
        try {
            TLOG("build cg for trade " << tradeId << ", " << tradeType << "," << tradeComponent);
            engine->buildComputationGraph(false, &tradeExposure, &metaInfo, baseCcySuggestionsFct);
            for (auto& t : tradeExposure) {
                std::visit(overloads{[&](SimpleTradeExposure& e) { e.multiplier = multiplier; },
                                     [&](ComplexTradeExposure& e) { e.multiplier = multiplier; },
                                     [&](std::monostate& e) {}},
                           t);
            }
            if (!closeOutDates_.empty()) {
                if (!stickyCloseOutDates_.empty()) {
                    model_->useStickyCloseOutDates(true);
                    try {
                        engine->buildComputationGraph(true, &tradeExposureCloseOut, &metaInfo, baseCcySuggestionsFct);
                        for (auto& t : tradeExposureCloseOut) {
                            std::visit(overloads{[&](SimpleTradeExposure& e) { e.multiplier = multiplier; },
                                                 [&](ComplexTradeExposure& e) { e.multiplier = multiplier; },
                                                 [&](std::monostate& e) {}},
                                       t);
                        }
                    } catch (const std::exception& e) {
                        StructuredTradeErrorMessage(
                            tradeId, tradeType,
                            "XvaEngineCG::buildCgPartB(): failed to build cg for trade (component: " + tradeComponent +
                                "). Component is ignored in exposure (close-out date).",
                            e.what());
                    }
                    model_->useStickyCloseOutDates(false);
                } else {
                    tradeExposureCloseOut = tradeExposure;
                }
            }
            tradeExposureMetaInfo_[tradeIndex].push_back(metaInfo);
            populateTradeExposure(tradeIndex, tradeExposureValuation_, tradeExposure);
            if (!closeOutDates_.empty())
                populateTradeExposure(tradeIndex, tradeExposureCloseOut_, tradeExposureCloseOut);
        } catch (const std::exception& e) {
            StructuredTradeErrorMessage(tradeId, tradeType,
                                        "XvaEngineCG::buildCgPartB(): failed to build cg for trade (component: " +
                                            tradeComponent + "). Component is ignored in exposure.",
                                        e.what());
        }
    };

    // process trade data

    for (auto const& d : tradeData) {
        if (useRedBlocks_)
            g->startRedBlock();
        processTrade(d.tradeIndex, d.tradeId, d.tradeType, d.tradeComponent, d.engine, d.multiplier);
        if (useRedBlocks_)
            g->endRedBlock();
    }

    timing_partb_ = (QuantExt::os::nanosecondsClock() - timer);
    DLOG("XvaEngineCG: build computation graph for all trades done - graph size is "
         << model_->computationGraph()->size());
}

std::size_t XvaEngineCG::createExposureNode(const std::vector<const TradeExposure*>& exposures,
                                            const std::size_t dateIndex, const bool isValuationDate,
                                            std::map<std::string, size_t>* pfExposureLocalBaseCcy) {
    auto g = model_->computationGraph();

    // determine valuation date and - if applicable - closeout date

    Date valuationDate = dateIndex == 0 ? model_->referenceDate() : *std::next(valuationDates_.begin(), dateIndex - 1);
    Date closeOutDate;
    if (!isValuationDate) {
        closeOutDate = dateIndex == 0 ? model_->referenceDate() : closeOutDates_[dateIndex - 1];
    }

    // determine the obs date for conditional expectations below

    Date obsDate = valuationDate;
    if (stickyCloseOutDates_.empty() && !isValuationDate)
        obsDate = closeOutDate;

    // enable stickyness for the following calculations, if applicable

    model_->useStickyCloseOutDates(!stickyCloseOutDates_.empty() && !isValuationDate);

    // sum the exposures

    std::vector<std::size_t> values;
    std::map<std::string, std::vector<std::size_t>> valuesLocalBaseCcy;

    // local base ccy, regressors local base ccy, regressors model base ccy
    std::map<std::tuple<std::string, std::set<std::size_t>, std::set<std::size_t>>, std::vector<std::size_t>>
        simplePathValues;

    for (auto const exposure : exposures) {
        if (std::holds_alternative<SimpleTradeExposure>(*exposure)) {
            auto const& simple = std::get<SimpleTradeExposure>(*exposure);
            for (auto const& s : simple.groups) {
                simplePathValues[std::make_tuple(s.localBaseCurrency, s.regressorsLocalBaseCcy, s.regressorsBaseCcy)]
                    .push_back(cg_mult(*g, cg_const(*g, simple.multiplier), s.pathValue));
            }
        } else {
            auto const& complex = std::get<ComplexTradeExposure>(*exposure);
            values.push_back(cg_mult(*g, complex.targetConditionalExpectation, cg_const(*g, complex.multiplier)));
            if (pfExposureLocalBaseCcy) {
                valuesLocalBaseCcy[complex.localBaseCurrency].push_back(values.back());
            }
        }
    }

    for (auto const& [ccys, nodes] : simplePathValues) {
        values.push_back(cg_mult(*g, model_->convertToBaseCcy(obsDate, std::get<0>(ccys)),
                                 model_->npv(cg_add(*g, nodes), obsDate, cg_const(*g, 1.0), std::nullopt, {},
                                             std::get<1>(ccys), std::get<2>(ccys))));
        if (pfExposureLocalBaseCcy) {
            valuesLocalBaseCcy[std::get<0>(ccys)].push_back(values.back());
        }
    }

    // diable stickyness again

    model_->useStickyCloseOutDates(false);

    // set exposure by local base ccy result, if desired

    for (auto const& [k, v] : valuesLocalBaseCcy) {
        pfExposureLocalBaseCcy->operator[](k) = cg_add(*g, v);
    }

    // return result

    return cg_add(*g, values);
}

std::size_t XvaEngineCG::createPortfolioExposureNode(const std::size_t dateIndex, const bool isValuationDate) {
    std::vector<const TradeExposure*> exposures;
    for (Size j = 0; j < portfolio_->trades().size(); ++j) {
        for (Size k = 0; k < tradeExposureValuation_[j][dateIndex].size(); ++k) {
            exposures.push_back(isValuationDate ? &tradeExposureValuation_[j][dateIndex][k]
                                                : &tradeExposureCloseOut_[j][dateIndex][k]);
        }
    }

    // if dynamic im is enabled we populate the local base ccy exposure map here, too
    if (enableDynamicIM_)
        pfExposureLocalBaseCcy_.resize(valuationDates_.size() + 1);

    return createExposureNode(exposures, dateIndex, isValuationDate,
                              enableDynamicIM_ && isValuationDate ? &pfExposureLocalBaseCcy_[dateIndex] : nullptr);
}

std::size_t XvaEngineCG::createTradeExposureNode(const std::size_t dateIndex, const std::size_t tradeIndex,
                                                 const bool isValuationDate) {
    std::vector<const TradeExposure*> exposures;
    for (auto const& exposure : isValuationDate ? tradeExposureValuation_[tradeIndex][dateIndex]
                                                : tradeExposureCloseOut_[tradeIndex][dateIndex]) {
        exposures.push_back(&exposure);
    }
    return createExposureNode(exposures, dateIndex, isValuationDate);
}

void XvaEngineCG::buildCgPartC() {
    DLOG("XvaEngineCG: add exposure nodes to graph (part C)");

    // This constitutes part C of the computation graph spanning "trade m range end ... lastExposureNode"

    auto timer = QuantExt::os::nanosecondsClock();
    auto g = model_->computationGraph();

    if (mode_ == Mode::Full || !tradeLevelBreakDown_ || enableDynamicIM_) {
        for (Size i = 0; i < valuationDates_.size() + 1; ++i) {
            pfExposureValuation_.push_back(createPortfolioExposureNode(i, true));
            if (!closeOutDates_.empty()) {
                pfExposureCloseOut_.push_back(createPortfolioExposureNode(i, false));
            }
        }
    }

    if (tradeLevelBreakDown_) {
        for (Size i = 0; i < valuationDates_.size() + 1; ++i) {
            tradeExposureNodes_.push_back(std::vector<std::size_t>(portfolio_->trades().size()));
            if (!closeOutDates_.empty())
                tradeExposureCloseOutNodes_.push_back(std::vector<std::size_t>(portfolio_->trades().size()));
            for (Size j = 0; j < portfolio_->trades().size(); ++j) {
                tradeExposureNodes_.back()[j] = createTradeExposureNode(i, j, true);
                if (!closeOutDates_.empty())
                    tradeExposureCloseOutNodes_.back()[j] = createTradeExposureNode(i, j, false);
            }
        }
    }

    timing_partc_ = (QuantExt::os::nanosecondsClock() - timer);
    DLOG("XvaEngineCG: add exposure nodes to graph done - graph size is "
         << g->size() << ", generateTradeLevelExposure = " << std::boolalpha << tradeLevelBreakDown_);
}

void XvaEngineCG::buildCgDynamicIM() {
    DLOG("XvaEngineCG: add dynamic im nodes to graph (part C2)");

    auto timer = QuantExt::os::nanosecondsClock();
    auto g = model_->computationGraph();

    QL_REQUIRE(pfExposureLocalBaseCcy_.size() == valuationDates_.size() + 1,
               "XvaEnginecg::buildCgDynamicIM(): internal error, pfExposureLocalBaseCcy has size ("
                   << pfExposureLocalBaseCcy_.size() << "), should have size #aluationDates + 1 ("
                   << valuationDates_.size() + 1 << ")");

    for (Size i = 0; i < valuationDates_.size() + 1; ++i) {
        dynamicImInfo_.push_back({});

        std::map<DynamicImInfo::SimpleKey, std::vector<std::size_t>> pathValues;

        for (Size j = 0; j < portfolio_->trades().size(); ++j) {
            for (Size k = 0; k < tradeExposureValuation_[j][i].size(); ++k) {
                if (std::holds_alternative<SimpleTradeExposure>(tradeExposureValuation_[j][i][k])) {
                    const auto& simple = std::get<SimpleTradeExposure>(tradeExposureValuation_[j][i][k]);
                    for (auto const& s : simple.groups) {
                        DynamicImInfo::SimpleKey key;
                        key.modelParameters = tradeExposureMetaInfo_[j][k].relevantModelParameters;
                        key.regressorsLocalBaseCurrency = s.regressorsLocalBaseCcy;
                        key.regressorsBaseCurrency = s.regressorsBaseCcy;
                        key.localBaseCurrency = s.localBaseCurrency;
                        key.conversionToBaseCcy = model_->convertToBaseCcy(
                            i == 0 ? model_->referenceDate() : valuationDates_[i - 1], s.localBaseCurrency);
                        pathValues[key].push_back(cg_mult(*g, cg_const(*g, simple.multiplier), s.pathValue));
                    }
                } else {
                    dynamicImInfo_.back().complexTradeData.insert({std::make_pair(j, k)});
                }
            }
        }

        for (auto const& [key, values] : pathValues) {
            dynamicImInfo_.back().simplePathValues[key] = cg_add(*g, values);
        }

        /* pf conditional expectations (converted to model base ccy), grouped by their local base currency,
           these create additional fx delta exposure */

        dynamicImInfo_.back().pfExposureLocalBaseCcy = pfExposureLocalBaseCcy_[i];
    }

    timing_partc2_ = (QuantExt::os::nanosecondsClock() - timer);
    DLOG("XvaEngineCG: add dynamic im nodes to graph done - graph size is " << g->size());
}

void XvaEngineCG::buildCgPP() {
    DLOG("XvaEngineCG: add cg post processor (part D)");

    auto timer = QuantExt::os::nanosecondsClock();
    auto g = model_->computationGraph();

    // Add post processor
    // This constitues part D of the computation graph from lastExposureNode ... g->size()
    // The cvaNode is the ultimate result w.r.t. which we want to compute sensitivities

    // note: very simplified calculation, for testing, just multiply the EPE on each date by fixed default prob
    auto defaultCurve = simMarket_->defaultCurve("BANK")->curve();
    model_->registerWith(defaultCurve);
    cvaNode_ = cg_const(*g, 0.0);
    for (Size i = 0; i < valuationDates_.size(); ++i) {
        Date d = i == 0 ? model_->referenceDate() : *std::next(valuationDates_.begin(), i - 1);
        Date e = *std::next(valuationDates_.begin(), i);
        std::size_t defaultProb =
            addModelParameter(*g, model_->modelParameters(),
                              ModelCG::ModelParameter(ModelCG::ModelParameter::Type ::defaultProb, {}, {}, d),
                              [defaultCurve, d, e]() { return defaultCurve->defaultProbability(d, e); });
        cvaNode_ =
            cg_add(*g, cvaNode_, cg_mult(*g, defaultProb, cg_max(*g, pfExposureValuation_[i], cg_const(*g, 0.0))));
    }

    timing_partd_ = (QuantExt::os::nanosecondsClock() - timer);
    DLOG("XvaEngineCG: add cg post processor done - graph size is " << g->size());
}

void XvaEngineCG::getExternalContext() {
    DLOG("XvaEngineCG: get external context");
    if (useExternalComputeDevice_) {
        ComputeEnvironment::instance().selectContext(externalComputeDevice_);
        externalComputeDeviceSettings_.debug = false;
        externalComputeDeviceSettings_.useDoublePrecision = useDoublePrecisionForExternalCalculation_;
        externalComputeDeviceSettings_.rngSequenceType = scenarioGeneratorData_->sequenceType();
        externalComputeDeviceSettings_.rngSeed = scenarioGeneratorData_->seed();
        externalComputeDeviceSettings_.regressionOrder = 4;
        bool newCalc;
        std::tie(externalCalculationId_, newCalc) = ComputeEnvironment::instance().context().initiateCalculation(
            model_->size(), externalCalculationId_, 0, externalComputeDeviceSettings_);
        DLOG("XvaEngineCG: initiated external calculation id " << externalCalculationId_ << ", newCalc = " << newCalc
                                                               << ", firstRun = " << firstRun_);
        QL_REQUIRE(newCalc == firstRun_, "XVaEngineCG::getExternalContext(): firstRun_ ("
                                             << std::boolalpha << firstRun_ << ") and newCalc (" << newCalc
                                             << ") are not consistent. Internal error.");
    }
}

void XvaEngineCG::setupValueContainers() {
    DLOG("XvaEngineCG: setup value containers");
    auto g = model_->computationGraph();

    values_ = std::vector<RandomVariable>(g->size(), RandomVariable(model_->size(), 0.0));
    xvaDerivatives_ = std::vector<RandomVariable>(g->size(), RandomVariable(model_->size(), 0.0));
    dynamicIMDerivatives_ = std::vector<RandomVariable>(g->size(), RandomVariable(model_->size(), 0.0));

    if (useExternalComputeDevice_)
        valuesExternal_ = std::vector<ExternalRandomVariable>(g->size());
}

void XvaEngineCG::finalizeExternalCalculation() {
    std::vector<std::vector<double>> externalOutput(externalOutputNodes_.size(), std::vector<double>(model_->size()));
    std::vector<double*> externalOutputPtr(externalOutputNodes_.size());
    std::transform(externalOutput.begin(), externalOutput.end(), externalOutputPtr.begin(),
                   [](std::vector<double>& v) { return &v[0]; });
    ComputeEnvironment::instance().context().finalizeCalculation(externalOutputPtr);
    std::size_t i = 0;
    for (auto const& n : externalOutputNodes_) {
        values_[n] = RandomVariable(model_->size(), externalOutputPtr[i++]);
    }
}

void XvaEngineCG::doForwardEvaluation() {

    DLOG("XvaEngineCG: do forward evaluation");

    auto timer = QuantExt::os::nanosecondsClock();
    auto g = model_->computationGraph();

    // Populate constants and model parameters

    baseModelParams_.clear();
    for (auto const& p : model_->modelParameters()) {
        baseModelParams_.push_back(std::make_pair(p.node(), p.eval()));
    }
    populateConstants(values_, valuesExternal_);
    populateModelParameters(baseModelParams_, values_, valuesExternal_);
    timing_popparam_ = (QuantExt::os::nanosecondsClock() - timer);

    // Populate random variates

    populateRandomVariates(values_, valuesExternal_);
    timing_poprv_ = (QuantExt::os::nanosecondsClock() - timer) - timing_popparam_;

    rvMemMax_ = numberOfStochasticRvs(values_) + numberOfStochasticRvs(xvaDerivatives_) +
                numberOfStochasticRvs(dynamicIMDerivatives_);

    // Do a forward evaluation, keep the following values nodes
    // - constants
    // - model parameters
    // - values needed for derivatives (except in red blocks, by their definition)
    // - red block dependencies
    // - the random variates for bump sensis
    // - the pfExposureNodes to dump out the epe profile

    opNodeRequirements_ = getRandomVariableOpNodeRequirements();
    Real eps = 0.0; // smoothing parameter for indicator functions
    if (useExternalComputeDevice_) {
        opsExternal_ = getExternalRandomVariableOps();
        gradsExternal_ = getExternalRandomVariableGradients();
    } else {
        ops_ = getRandomVariableOps(model_->size(), regressionOrder_, QuantLib::LsmBasisSystem::Monomial,
                                    (sensitivityData_ && bumpCvaSensis_) ? eps : 0.0, regressionVarianceCutoff_,
                                    pfRegressorPosGroups_, usePythonIntegration_, &randomVariableRegressionCache_);
        grads_ =
            getRandomVariableGradients(model_->size(), regressionOrder_, QuantLib::LsmBasisSystem::Monomial, eps, 1E-8);
    }

    bool keepValuesForDerivatives = (!bumpCvaSensis_ && sensitivityData_) || enableDynamicIM_;

    keepNodes_ = std::vector<bool>(g->size(), false);

    for (auto const& c : g->constants()) {
        keepNodes_[c.second] = true;
    }

    for (auto const& [n, v] : baseModelParams_) {
        keepNodes_[n] = true;
    }

    for (auto const& n : pfExposureValuation_) {
        keepNodes_[n] = true;
    }

    for (auto const& n : pfExposureCloseOut_) {
        keepNodes_[n] = true;
    }

    if (enableDynamicIM_) {
        for (std::size_t i = 0; i < valuationDates_.size() + 1; ++i) {
            for (auto const& [key, val] : dynamicImInfo_[i].simplePathValues) {
                keepNodes_[key.conversionToBaseCcy] = true;
                keepNodes_[val] = true;
                for (auto const& n : key.regressorsLocalBaseCurrency) {
                    keepNodes_[n] = true;
                }
                for (auto const& n : key.regressorsBaseCurrency) {
                    keepNodes_[n] = true;
                }
            }
            for (auto const& [key, val] : dynamicImInfo_[i].pfExposureLocalBaseCcy) {
                keepNodes_[val] = true;
            }
            for (std::size_t j = 0; j < tradeExposureMetaInfo_.size(); ++j) {
                for (std::size_t k = 0; k < tradeExposureValuation_[j][i].size(); ++k) {
                    if (std::holds_alternative<ComplexTradeExposure>(tradeExposureValuation_[j][i][k])) {
                        auto complex = std::get<ComplexTradeExposure>(tradeExposureValuation_[j][i][k]);
                        for (auto const n : dependentNodes(*g, complex.componentPathValues.back() + 1,
                                                           complex.targetConditionalExpectationDerivative + 1)) {
                            keepNodes_[n] = true;
                        }
                    }
                }
            }
        }
    }

    if (tradeLevelBreakDown_) {
        for (auto const& n : tradeExposureNodes_) {
            for (auto const& m : n) {
                keepNodes_[m] = true;
            }
        }
    }

    if (cvaNode_ != ComputationGraph::nan)
        keepNodes_[cvaNode_] = true;

    for (auto const& n : asdNumeraire_)
        keepNodes_[n] = true;

    for (auto const& v : asdFx_)
        for (auto const& n : v)
            keepNodes_[n] = true;

    for (auto const& v : asdIndex_)
        for (auto const& n : v)
            keepNodes_[n] = true;

    if (keepValuesForDerivatives) {
        for (auto const n : g->redBlockDependencies()) {
            keepNodes_[n] = true;
        }
    }

    if (bumpCvaSensis_) {
        for (auto const& rv : model_->randomVariates())
            for (auto const& v : rv)
                keepNodes_[v] = true;
    }

    std::vector<bool> rvOpAllowsPredeletion = QuantExt::getRandomVariableOpAllowsPredeletion();

    if (useExternalComputeDevice_) {
        if (firstRun_) {
            forwardEvaluation(*g, valuesExternal_, opsExternal_, ExternalRandomVariable::deleter,
                              keepValuesForDerivatives, opNodeRequirements_, keepNodes_, 0, ComputationGraph::nan,
                              false, ExternalRandomVariable::preDeleter, rvOpAllowsPredeletion);
            externalOutputNodes_.insert(externalOutputNodes_.end(), pfExposureValuation_.begin(),
                                        pfExposureValuation_.end());
            externalOutputNodes_.insert(externalOutputNodes_.end(), pfExposureCloseOut_.begin(),
                                        pfExposureCloseOut_.end());
            externalOutputNodes_.insert(externalOutputNodes_.end(), asdNumeraire_.begin(), asdNumeraire_.end());
            for (auto const& v : asdFx_)
                externalOutputNodes_.insert(externalOutputNodes_.end(), v.begin(), v.end());
            for (auto const& v : asdIndex_)
                externalOutputNodes_.insert(externalOutputNodes_.end(), v.begin(), v.end());
            if (tradeLevelBreakDown_) {
                for (auto const& n : tradeExposureNodes_) {
                    externalOutputNodes_.insert(externalOutputNodes_.end(), n.begin(), n.end());
                }
            }
            if (cvaNode_ != ComputationGraph::nan) {
                externalOutputNodes_.push_back(cvaNode_);
            }

            for (auto const& n : externalOutputNodes_)
                valuesExternal_[n].declareAsOutput();
        }
        finalizeExternalCalculation();
    } else {
        forwardEvaluation(*g, values_, ops_, RandomVariable::deleter, keepValuesForDerivatives, opNodeRequirements_,
                          keepNodes_);
    }

    rvMemMax_ = std::max(rvMemMax_, numberOfStochasticRvs(values_) + numberOfStochasticRvs(xvaDerivatives_)) +
                numberOfStochasticRvs(dynamicIMDerivatives_);
    timing_fwd_ = (QuantExt::os::nanosecondsClock() - timer) - timing_poprv_;

    DLOG("XvaEngineCG: do forward evaluation done");
}

void XvaEngineCG::buildAsdNodes() {
    DLOG("XvaEngineCG: build asd nodes.");

    // we need the numeraire to populate the npv output cube
    if (asd_ == nullptr && npvOutputCube_ == nullptr)
        return;

    asdNumeraire_.resize(valuationDates_.size());
    asdFx_.resize(simMarketData_->additionalScenarioDataCcys().size(),
                  std::vector<std::size_t>(valuationDates_.size()));
    asdIndex_.resize(simMarketData_->additionalScenarioDataIndices().size(),
                     std::vector<std::size_t>(valuationDates_.size()));

    std::size_t dateIndex = 0;
    for (auto const& date : valuationDates_) {

        // numeraire
        asdNumeraire_[dateIndex] = model_->numeraire(date);

        // see above, we have set the numeraire node now, the rest is needed for asd only
        if (asd_ == nullptr)
            continue;

        // fx spots
        std::size_t ccyIndex = 0;
        for (auto const& ccy : simMarketData_->additionalScenarioDataCcys()) {
            if (ccy != simMarketData_->baseCcy()) {
                asdFx_[ccyIndex++][dateIndex] =
                    model_->eval("FX-GENERIC-" + ccy + "-" + simMarketData_->baseCcy(), date, Null<Date>());
            }
        }

        // index fixings
        std::size_t indIndex = 0;
        for (auto const& ind : simMarketData_->additionalScenarioDataIndices()) {
            asdIndex_[indIndex++][dateIndex] = model_->eval(ind, date, Null<Date>());
        }

        // set credit states: TODO not yet provided in model_
        QL_REQUIRE(simMarketData_->additionalScenarioDataNumberOfCreditStates() == 0,
                   "XvaEngineCG::buildAsdNodes(): credit states currently not provided by GaussianCamCG, we have "
                   "implement this!");

        ++dateIndex;
    }

    DLOG("XvaEngineCG: building asd nodes done ("
         << scenarioGeneratorData_->getGrid()->timeGrid().size() - 1 << " timesteps, "
         << simMarketData_->additionalScenarioDataCcys().size() << " asd ccys, "
         << simMarketData_->additionalScenarioDataIndices().size() << " asd indices)");
}

void XvaEngineCG::populateAsd() {
    if (asd_ == nullptr)
        return;

    DLOG("XvaEngineCG: populate asd.");

    auto timer = QuantExt::os::nanosecondsClock();

    for (Size k = 0; k < valuationDates_.size(); ++k) {
        // set numeraire
        for (std::size_t i = 0; i < model_->size(); ++i) {
            asd_->set(k, i, values_[asdNumeraire_[k]][i], AggregationScenarioDataType::Numeraire);
        }

        // set fx spots
        std::size_t ccyIndex = 0;
        for (auto const& ccy : simMarketData_->additionalScenarioDataCcys()) {
            if (ccy != simMarketData_->baseCcy()) {
                for (std::size_t i = 0; i < model_->size(); ++i) {
                    asd_->set(k, i, values_[asdFx_[ccyIndex][k]][i], AggregationScenarioDataType::FXSpot, ccy);
                }
                ++ccyIndex;
            }
        }

        // set index fixings
        std::size_t indIndex = 0;
        for (auto const& ind : simMarketData_->additionalScenarioDataIndices()) {
            for (std::size_t i = 0; i < model_->size(); ++i) {
                asd_->set(k, i, values_[asdIndex_[indIndex][k]][i], AggregationScenarioDataType::IndexFixing, ind);
            }
            ++indIndex;
        }
    }

    timing_asd_ = (QuantExt::os::nanosecondsClock() - timer);

    DLOG("XvaEngineCG: populate asd done.");
}

void XvaEngineCG::populateNpvOutputCube() {
    if (npvOutputCube_ == nullptr)
        return;

    DLOG("XvaEngineCG: populate npv output cube.");

    auto timer = QuantExt::os::nanosecondsClock();

    QL_REQUIRE(npvOutputCube_->samples() == model_->size(),
               "populateNpvOutputCube(): cube sample size ("
                   << npvOutputCube_->samples() << ") does not match model size (" << model_->size() << ")");

    // if we don't generate the exposure on trade level, but are forced to populate the npv cube on trade
    // level, we assign the same fraction of the portfolio amount to each trade

    Real multiplier = tradeLevelBreakDown_ ? 1.0 : 1.0 / static_cast<Real>(portfolio_->trades().size());

    std::size_t tradePos = 0;
    for (const auto& [id, index] : portfolio_->trades()) {

        auto getNode = [this, tradePos](std::size_t dateIndex, bool isCloseOut) {
            return tradeLevelBreakDown_
                       ? (isCloseOut ? tradeExposureCloseOutNodes_[dateIndex][tradePos]
                                     : tradeExposureNodes_[dateIndex][tradePos])
                       : (isCloseOut ? pfExposureCloseOut_[dateIndex] : pfExposureValuation_[dateIndex]);
        };

        auto cubeTradeIdx = npvOutputCube_->idsAndIndexes().find(id);
        QL_REQUIRE(cubeTradeIdx != npvOutputCube_->idsAndIndexes().end(),
                   "XvaEngineCG::populateNpvOutputCube(): trade id '"
                       << id << "' from portfolio is not present in output cube - internal error.");

        npvOutputCube_->setT0(values_[getNode(0, false)][0] * multiplier, cubeTradeIdx->second);
        for (Size i = 0; i < valuationDates_.size(); ++i) {
            for (Size j = 0; j < npvOutputCube_->samples(); ++j) {
                npvOutputCube_->set(values_[getNode(i + 1, false)][j] * multiplier, cubeTradeIdx->second, i, j);
            }
        }
        for (Size i = 0; i < closeOutDates_.size(); ++i) {
            for (Size j = 0; j < npvOutputCube_->samples(); ++j) {
                /* ore convention: the close-out value in the output cube should be multiplied by the numeraire value at
                 * the associated valuation date */
                npvOutputCube_->set(values_[getNode(i + 1, true)][j] * values_[asdNumeraire_[i]][j] * multiplier,
                                    cubeTradeIdx->second, i, j, 1);
            }
        }
        ++tradePos;
    }

    timing_outcube_ = (QuantExt::os::nanosecondsClock() - timer);

    DLOG("XvaEngineCG: populate npv output cube done.");
}

void XvaEngineCG::populateDynamicIMOutputCube() {
    if (dynamicIMOutputCube_ == nullptr || !enableDynamicIM_)
        return;

    DLOG("XvaEngineCG: populate dynamic IM output cube.");

    auto timer = QuantExt::os::nanosecondsClock();

    for (auto const& [ns, im] : dynamicIM_) {

        auto nidx = dynamicIMOutputCube_->idsAndIndexes().find(ns);
        QL_REQUIRE(nidx != dynamicIMOutputCube_->idsAndIndexes().end(),
                   "XvaEngineCG::populateDynamicIMOutputCube(): netting set "
                       << ns << " not found in output cube, this is an internal error.");

        dynamicIMOutputCube_->setT0(im[0].at(0), nidx->second, 0);

        for (Size i = 0; i < valuationDates_.size(); ++i) {
            for (Size k = 0; k < im[i + 1].size(); ++k) {
                dynamicIMOutputCube_->set(im[i + 1][k], nidx->second, i, k, 0);
            }
        }
    }

    timing_imcube_ = (QuantExt::os::nanosecondsClock() - timer);

    DLOG("XvaEngineCG: populate dynamic im output cube done.");
}

void XvaEngineCG::generateXvaReports() {
    DLOG("XvaEngineCG: Write epe report.");
    epeReport_ = QuantLib::ext::make_shared<InMemoryReport>();
    epeReport_->addColumn("Date", Date()).addColumn("EPE", double(), 4).addColumn("ENE", double(), 4);
    constexpr double tol = 4E-5;
    for (Size i = 0; i < valuationDates_.size() + 1; ++i) {
        double epe = expectation(max(values_[pfExposureValuation_[i]], RandomVariable(model_->size(), 0.0))).at(0);
        double ene = expectation(max(-values_[pfExposureValuation_[i]], RandomVariable(model_->size(), 0.0))).at(0);
        if (std::abs(epe) > tol || std::abs(ene) > tol) {
            epeReport_->next();
            epeReport_->add(i == 0 ? model_->referenceDate() : *std::next(valuationDates_.begin(), i - 1))
                .add(epe)
                .add(ene);
        }
    }
    epeReport_->end();
}

void XvaEngineCG::dynamicImAddToPathSensis(
    const std::set<ModelCG::ModelParameter>& modelParameters, const Date& valDate, const double t,
    const std::map<std::string, std::size_t>& currencyLookup, const std::vector<IrDeltaParConverter>& irDeltaConverter,
    const std::vector<LgmSwaptionVegaParConverter>& irVegaConverter,
    const std::vector<CcLgmFxOptionVegaParConverter>& fxVegaConverter,
    std::vector<std::vector<RandomVariable>>& pathIrDelta, std::vector<RandomVariable>& pathFxDelta,
    std::vector<std::vector<RandomVariable>>& pathIrVega, std::vector<std::vector<RandomVariable>>& pathFxVega) {

    for (auto const& p : model_->modelParameters()) {

        // if the model parameter is not wanted for the current parameter group, we ignore its contribution
        if (modelParameters.find(ModelCG::ModelParameter(p.type(), p.qualifier())) == modelParameters.end()) {
            continue;
        }

        // zero rate sensi for T - t as seen from val date t is - ( T - t ) *  P(0,T) * d NPV / d P(0,T)

        if (p.type() == ModelCG::ModelParameter::Type::dsc && p.time() > t &&
            (p.date2() > valDate || p.date2() == Date())) {
            std::size_t ccyIndex = currencyLookup.at(p.qualifier());
            std::size_t bucket = std::min<std::size_t>(
                irDeltaConverter[ccyIndex].times().size() - 1,
                std::distance(irDeltaConverter[ccyIndex].times().begin(),
                              std::lower_bound(irDeltaConverter[ccyIndex].times().begin(),
                                               irDeltaConverter[ccyIndex].times().end(), p.time() - t)));
            Real w1 = 0.0, w2 = 1.0;
            if (bucket > 0) {
                w1 = (irDeltaConverter[ccyIndex].times()[bucket] - (p.time() - t)) /
                     (irDeltaConverter[ccyIndex].times()[bucket] -
                      (bucket == 0 ? 0.0 : irDeltaConverter[ccyIndex].times()[bucket - 1]));
                w2 = 1.0 - w1;
                pathIrDelta[ccyIndex][bucket - 1] += RandomVariable(model_->size(), -(p.time() - t) * 1E-4 * w1) *
                                                     values_[p.node()] * dynamicIMDerivatives_[p.node()];
            }
            pathIrDelta[ccyIndex][bucket] += RandomVariable(model_->size(), -(p.time() - t) * 1E-4 * w2) *
                                             values_[p.node()] * dynamicIMDerivatives_[p.node()];
        }

        /* fx spot sensi as seen from val date t for a relative shift r is r * d NPV / d ln fxSpot,
           we use r = 0.01 */

        if (p.type() == ModelCG::ModelParameter::Type::logFxSpot) {
            std::size_t ccyIndex = currencyLookup.at(p.qualifier());
            QL_REQUIRE(ccyIndex > 0,
                       "XvaEngineCG::calculateDynamicIM(): internal error, logFxSpot qualifier is equal to base ccy");
            pathFxDelta[ccyIndex - 1] += RandomVariable(model_->size(), 0.01) * dynamicIMDerivatives_[p.node()];
        }

        // ir vega, we collect the sensi w.r.t. zeta, unit shift per unit time

        if (p.type() == ModelCG::ModelParameter::Type::lgm_zeta && p.time() > t) {
            std::size_t ccyIndex = currencyLookup.at(p.qualifier());
            Real tte = p.time() - model_->actualTimeFromReference(valDate);
            std::size_t bucket = std::min<std::size_t>(
                irVegaConverter[ccyIndex].optionTimes().size() - 1,
                std::distance(irVegaConverter[ccyIndex].optionTimes().begin(),
                              std::lower_bound(irVegaConverter[ccyIndex].optionTimes().begin(),
                                               irVegaConverter[ccyIndex].optionTimes().end(), tte)));
            Real w1 = 0.0, w2 = 1.0;
            if (bucket > 0) {
                w1 = (irVegaConverter[ccyIndex].optionTimes()[bucket] - tte) /
                     (irVegaConverter[ccyIndex].optionTimes()[bucket] -
                      (bucket == 0 ? 0.0 : irVegaConverter[ccyIndex].optionTimes()[bucket - 1]));
                w2 = 1.0 - w1;
                pathIrVega[ccyIndex][bucket - 1] += RandomVariable(model_->size(), w1) *
                                                    dynamicIMDerivatives_[p.node()] *
                                                    RandomVariable(model_->size(), tte);
            }
            pathIrVega[ccyIndex][bucket] += RandomVariable(model_->size(), w2) * dynamicIMDerivatives_[p.node()] *
                                            RandomVariable(model_->size(), tte);
        }

        // fx vega, we want the sensi w.r.t. an absolute shift of 0.01

        if (p.type() == ModelCG::ModelParameter::Type::fxbs_sigma && p.time() >= t) {
            std::size_t ccyIndex = currencyLookup.at(p.qualifier());
            QL_REQUIRE(ccyIndex > 0,
                       "XvaEngineCG::calculateDynamicIM(): internal error, fxbs_sigma qualifier is equal to base ccy");
            Real tte = p.time() - model_->actualTimeFromReference(valDate);
            std::size_t bucket = std::min<std::size_t>(
                fxVegaConverter[ccyIndex - 1].optionTimes().size() - 1,
                std::distance(fxVegaConverter[ccyIndex - 1].optionTimes().begin(),
                              std::upper_bound(fxVegaConverter[ccyIndex - 1].optionTimes().begin(),
                                               fxVegaConverter[ccyIndex - 1].optionTimes().end(), tte)));
            pathFxVega[ccyIndex - 1][bucket] += dynamicIMDerivatives_[p.node()];
        }
    }
}

void XvaEngineCG::dynamicImAddToConvertedSensis(
    const std::size_t ccyIndex, const std::vector<RandomVariable>& tmpIrDelta,
    const std::vector<RandomVariable>& tmpIrVega, const std::vector<RandomVariable>& tmpFxVega,
    const RandomVariable& tmpFxDelta, const std::vector<IrDeltaParConverter>& irDeltaConverter,
    const std::vector<LgmSwaptionVegaParConverter>& irVegaConverter,
    const std::vector<CcLgmFxOptionVegaParConverter>& fxVegaConverter,
    std::vector<std::vector<RandomVariable>>& conditionalIrDelta, std::vector<RandomVariable>& conditionalFxDelta,
    std::vector<std::vector<RandomVariable>>& conditionalIrVega,
    std::vector<std::vector<RandomVariable>>& conditionalFxVega) {

    for (std::size_t b = 0; b < irDeltaConverter[ccyIndex].times().size(); ++b) {
        // conditionalIrDelta[ccyIndex][b] = tmpIrDelta[b]; // no conversion
        for (std::size_t z = 0; z < irDeltaConverter[ccyIndex].times().size(); ++z) {
            conditionalIrDelta[ccyIndex][b] +=
                RandomVariable(model_->size(), irDeltaConverter[ccyIndex].dzerodpar()(z, b)) * tmpIrDelta[z];
        }
    }

    for (std::size_t b = 0; b < irVegaConverter[ccyIndex].optionTimes().size(); ++b) {
        // conditionalIrVega[ccyIndex][b] = tmpIrVega[b]; // no conversion
        for (std::size_t z = 0; z < irVegaConverter[ccyIndex].optionTimes().size(); ++z) {
            conditionalIrVega[ccyIndex][b] +=
                RandomVariable(model_->size(), irVegaConverter[ccyIndex].dzerodpar()(z, b) * 1E-4) * tmpIrVega[z];
        }
    }

    if (ccyIndex > 0) {

        // fx delta

        conditionalFxDelta[ccyIndex - 1] += tmpFxDelta;

        // fx vega (including par conversion)

        for (std::size_t b = 0; b < fxVegaConverter[ccyIndex - 1].optionTimes().size(); ++b) {
            // conditionalFxVega[ccyIndex - 1][b] = tmpFxVega[b]; // no conversion
            for (std::size_t z = 0; z < fxVegaConverter[ccyIndex - 1].optionTimes().size(); ++z) {
                conditionalFxVega[ccyIndex - 1][b] +=
                    RandomVariable(model_->size(), fxVegaConverter[ccyIndex - 1].dzerodpar()(z, b) * 1E-2) *
                    tmpFxVega[z];
            }
        }
    }
}

RandomVariable XvaEngineCG::dynamicImCombineComponents(const std::vector<const RandomVariable*>& componentDerivatives,
                                                       const Size tradeId, const Size k, const Size timeStep,
                                                       const std::string& label, const double multiplier) {

    auto data = std::get<ComplexTradeExposure>(tradeExposureValuation_[tradeId][timeStep][k]);

    std::size_t nComponents = data.componentPathValues.size();

    auto g = model_->computationGraph();

    std::vector<RandomVariable> tmp(g->size());

    std::size_t startNode = data.componentPathValues.back() + 1;
    std::size_t endNode = data.targetConditionalExpectationDerivative;

    // set the values we need for evaluation

    for (auto const n : dependentNodes(*g, startNode, endNode)) {
        tmp[n] = values_[n];
    }

    // set the component derivatives

    for (std::size_t c = 0; c < nComponents; ++c) {
        tmp[data.componentPathValues[c]] = *componentDerivatives[c];
    }

    // init keep nodes

    std::vector<bool> keepNodes(g->size(), false);
    keepNodes[endNode] = true;

    // identify regression report nodes (if requested) and set the nodes to be kept for reporting

    std::vector<Size> regressionReportNpvNodes;
    std::vector<std::vector<Size>> regressionReportArguments;

    if (std::find(regressionReportTimeStepsDynamicIM_.begin(), regressionReportTimeStepsDynamicIM_.end(), timeStep) !=
        regressionReportTimeStepsDynamicIM_.end()) {
        regressionReportNpvNodes = data.targetConditionalExpDerivativeNpvNodes;
        for (auto const n : regressionReportNpvNodes) {
            keepNodes[n] = true;
            regressionReportArguments.push_back(g->predecessors(n));
            for (auto const m : regressionReportArguments.back())
                keepNodes[m] = true;
        }
    }

    // combine the components

    auto localOps = getRandomVariableOps(model_->size(), regressionOrderDynamicIm_, QuantLib::LsmBasisSystem::Monomial,
                                         0.0, regressionVarianceCutoffDynamicIm_, pfRegressorPosGroups_,
                                         usePythonIntegrationDynamicIm_, &randomVariableRegressionCache_);
    forwardEvaluation(*g, tmp, localOps, RandomVariable::deleter, false, {}, keepNodes, startNode, endNode + 1);

    // populate regression report data (if requested)

    for (Size i = 0; i < regressionReportNpvNodes.size(); ++i) {
        if (close_enough_all(tmp[regressionReportArguments[i][0]],
                             RandomVariable(tmp[regressionReportArguments[i][0]].size(), 0.0)))
            continue;
        std::vector<RandomVariable> rv;
        rv.push_back(tmp[endNode] * RandomVariable(tmp[endNode].size(), multiplier));
        rv.push_back(tmp[regressionReportArguments[i][0]] *
                     RandomVariable(tmp[regressionReportArguments[i][0]].size(), multiplier));
        for (Size j = 2; j < regressionReportArguments[i].size(); ++j)
            rv.push_back(tmp[regressionReportArguments[i][j]]);
        dynamicImRegressionReportData_.push_back(
            {timeStep, *std::next(portfolio_->ids().begin(), tradeId) + "_" + std::to_string(i), label, rv});
    }

    // return the conditional expectation

    return tmp[endNode] * RandomVariable(tmp[endNode].size(), multiplier);
}

void XvaEngineCG::calculateDynamicIM() {

    DLOG("XvaEngineCG: calculate dynamic im.");

    auto timer = QuantExt::os::nanosecondsClock();
    auto g = model_->computationGraph();

    // init result container

    std::set<std::string> nettingSetIds;
    for (auto const& [id, t] : portfolio_->trades())
        nettingSetIds.insert(t->envelope().nettingSetId());

    for (auto const& n : nettingSetIds) {
        dynamicIM_[n] = std::vector<RandomVariable>(valuationDates_.size() + 1, RandomVariable(model_->size()));
    }

    // sensi bucketing configuration

    const std::vector<QuantLib::Period> irDeltaTerms{2 * Weeks,  1 * Months, 3 * Months, 6 * Months,
                                                     1 * Years,  2 * Years,  3 * Years,  5 * Years,
                                                     10 * Years, 15 * Years, 20 * Years, 30 * Years};
    const std::vector<IrDeltaParConverter::InstrumentType> irDeltaInstruments{
        IrDeltaParConverter::InstrumentType::Deposit, IrDeltaParConverter::InstrumentType::Deposit,
        IrDeltaParConverter::InstrumentType::Deposit, IrDeltaParConverter::InstrumentType::Deposit,
        IrDeltaParConverter::InstrumentType::Swap,    IrDeltaParConverter::InstrumentType::Swap,
        IrDeltaParConverter::InstrumentType::Swap,    IrDeltaParConverter::InstrumentType::Swap,
        IrDeltaParConverter::InstrumentType::Swap,    IrDeltaParConverter::InstrumentType::Swap,
        IrDeltaParConverter::InstrumentType::Swap,    IrDeltaParConverter::InstrumentType::Swap};

    const std::vector<QuantLib::Period> irVegaTerms{2 * Weeks,  1 * Months, 3 * Months, 6 * Months,
                                                    1 * Years,  2 * Years,  3 * Years,  5 * Years,
                                                    10 * Years, 15 * Years, 20 * Years, 30 * Years};

    const std::vector<QuantLib::Period> irVegaUnderlyingTerms{30 * Years, 30 * Years, 30 * Years, 30 * Years,
                                                              29 * Years, 28 * Years, 27 * Years, 25 * Years,
                                                              20 * Years, 15 * Years, 10 * Years, 1 * Years};

    const std::vector<QuantLib::Period> fxVegaTerms{2 * Weeks,  1 * Months, 3 * Months, 6 * Months,
                                                    1 * Years,  2 * Years,  3 * Years,  5 * Years,
                                                    10 * Years, 15 * Years, 20 * Years, 30 * Years};

    // set up ir delta, vega and fx vega conversion matrices

    std::vector<IrDeltaParConverter> irDeltaConverter(model_->currencies().size());
    std::vector<LgmSwaptionVegaParConverter> irVegaConverter(model_->currencies().size());
    std::vector<CcLgmFxOptionVegaParConverter> fxVegaConverter(model_->currencies().size() - 1);

    for (std::size_t ccyIndex = 0; ccyIndex < model_->currencies().size(); ++ccyIndex) {

        irDeltaConverter[ccyIndex] =
            IrDeltaParConverter(irDeltaTerms, irDeltaInstruments,
                                *initMarket_->swapIndex(initMarket_->swapIndexBase(model_->currencies()[ccyIndex])),
                                [this](const Date& d) { return model_->actualTimeFromReference(d); });

        irVegaConverter[ccyIndex] = LgmSwaptionVegaParConverter(
            Handle<LGM>(model_->cam()->lgm(ccyIndex)), irVegaTerms, irVegaUnderlyingTerms,
            *initMarket_->swapIndex(initMarket_->swapIndexBase(model_->currencies()[ccyIndex])));

        if (ccyIndex > 0) {
            fxVegaConverter[ccyIndex - 1] = CcLgmFxOptionVegaParConverter(model_->cam(), ccyIndex - 1, fxVegaTerms);
        }
    }

    // set up im calculator

    SimpleDynamicSimm imCalculator(model_->size(), model_->currencies(), irDeltaTerms, irVegaTerms, fxVegaTerms,
                                   QuantLib::ext::make_shared<SimmConfiguration_ISDA_V2_6_5>(
                                       QuantLib::ext::make_shared<SimmBucketMapperBase>(), 10));

    // calculate derivatives and derive dynamic im from them

    std::vector<bool> keepNodesDerivatives(g->size(), false);
    for (auto const& [n, v] : baseModelParams_) {
        keepNodesDerivatives[n] = true;
    }

    std::map<std::string, std::size_t> currencyLookup;
    std::size_t index = 0;
    for (auto const& c : model_->currencies())
        currencyLookup[c] = index++;

    timing_dynamicIM_bwd_ = 0;
    timing_dynamicIM_addToPath_ = 0;
    timing_dynamicIM_condExp_ = 0;
    timing_dynamicIM_addToConv_ = 0;
    timing_dynamicIM_complexBwd_ = 0;
    timing_dynamicIM_complexAddToPath_ = 0;
    timing_dynamicIM_complexCombine_ = 0;
    timing_dynamicIM_complexAddToConv_ = 0;

    for (std::size_t i = 0; i < valuationDates_.size() + 1; i += dynamicIMStepSize_) {

        DLOG("XvaEngineCg::calculateDynamicIm(): calculate valuation date #"
             << (i + 1) << " out of " << valuationDates_.size() + 1 << ", step size " << dynamicIMStepSize_);

        Date valDate = i == 0 ? model_->referenceDate() : valuationDates_[i - 1];
        Real t = model_->actualTimeFromReference(valDate);

        /* calculate path derivatives for simple trades, grouped by model parameter groups to be able
           to filter out unwanted sensitivities that are artifacts of the simulation */

        std::map<std::tuple<std::size_t, std::set<std::size_t>, std::set<std::size_t>>,
                 std::vector<std::vector<RandomVariable>>>
            pathIrDelta;
        std::map<std::tuple<std::size_t, std::set<std::size_t>, std::set<std::size_t>>, std::vector<RandomVariable>>
            pathFxDelta;
        std::map<std::tuple<std::size_t, std::set<std::size_t>, std::set<std::size_t>>,
                 std::vector<std::vector<RandomVariable>>>
            pathIrVega;
        std::map<std::tuple<std::size_t, std::set<std::size_t>, std::set<std::size_t>>,
                 std::vector<std::vector<RandomVariable>>>
            pathFxVega;

        for (auto const& [simpleKey, exposureNode] : dynamicImInfo_[i].simplePathValues) {

            auto key = std::make_tuple(simpleKey.conversionToBaseCcy, simpleKey.regressorsLocalBaseCurrency,
                                       simpleKey.regressorsBaseCurrency);

            // init derivatives container

            for (auto& r : dynamicIMDerivatives_)
                r = RandomVariable(model_->size());

            dynamicIMDerivatives_[exposureNode].setAll(1.0);

            // run backward derivatives from n

            auto timer = QuantExt::os::nanosecondsClock();

            backwardDerivatives(*g, values_, dynamicIMDerivatives_, grads_, RandomVariable::deleter,
                                keepNodesDerivatives, ops_, opNodeRequirements_, keepNodes_,
                                RandomVariableOpCode::ConditionalExpectation,
                                ops_[RandomVariableOpCode::ConditionalExpectation]);

            timing_dynamicIM_bwd_ += (QuantExt::os::nanosecondsClock() - timer);
            auto timer2 = QuantExt::os::nanosecondsClock();

            if (pathIrDelta[key].empty())
                pathIrDelta[key] = std::vector<std::vector<RandomVariable>>(
                    model_->currencies().size(),
                    std::vector<RandomVariable>(irDeltaTerms.size(), RandomVariable(model_->size())));
            if (pathFxDelta[key].empty())
                pathFxDelta[key] =
                    std::vector<RandomVariable>(model_->currencies().size() - 1, RandomVariable(model_->size()));
            if (pathIrVega[key].empty())
                pathIrVega[key] = std::vector<std::vector<RandomVariable>>(
                    model_->currencies().size(),
                    std::vector<RandomVariable>(irVegaTerms.size(), RandomVariable(model_->size())));
            if (pathFxVega[key].empty())
                pathFxVega[key] = std::vector<std::vector<RandomVariable>>(
                    model_->currencies().size() - 1,
                    std::vector<RandomVariable>(fxVegaTerms.size(), RandomVariable(model_->size())));

            dynamicImAddToPathSensis(simpleKey.modelParameters, valDate, t, currencyLookup, irDeltaConverter,
                                     irVegaConverter, fxVegaConverter, pathIrDelta[key], pathFxDelta[key],
                                     pathIrVega[key], pathFxVega[key]);

            timing_dynamicIM_addToPath_ += (QuantExt::os::nanosecondsClock() - timer2);

        } // loop over parameter / regressor groups

        // calculate conditional expectations on the aggregated sensis and convert to par if applicable

        std::vector<std::vector<RandomVariable>> tmpIrDelta(
            model_->currencies().size(),
            std::vector<RandomVariable>(irDeltaTerms.size(), RandomVariable(model_->size())));
        // intentionaly use all currencies + leave first component 0 below
        std::vector<RandomVariable> tmpFxDelta(model_->currencies().size(), RandomVariable(model_->size()));
        std::vector<std::vector<RandomVariable>> tmpIrVega(
            model_->currencies().size(),
            std::vector<RandomVariable>(irVegaTerms.size(), RandomVariable(model_->size())));
        // intentionaly use all currencies + leave first component 0 below
        std::vector<std::vector<RandomVariable>> tmpFxVega(
            model_->currencies().size(),
            std::vector<RandomVariable>(fxVegaTerms.size(), RandomVariable(model_->size())));

        std::vector<std::vector<RandomVariable>> conditionalIrDelta(
            model_->currencies().size(),
            std::vector<RandomVariable>(irDeltaTerms.size(), RandomVariable(model_->size())));
        std::vector<RandomVariable> conditionalFxDelta(model_->currencies().size() - 1, RandomVariable(model_->size()));
        std::vector<std::vector<RandomVariable>> conditionalIrVega(
            model_->currencies().size(),
            std::vector<RandomVariable>(irVegaTerms.size(), RandomVariable(model_->size())));
        std::vector<std::vector<RandomVariable>> conditionalFxVega(
            model_->currencies().size() - 1,
            std::vector<RandomVariable>(fxVegaTerms.size(), RandomVariable(model_->size())));

        auto timer = QuantExt::os::nanosecondsClock();

        auto condExp = [this, i](const RandomVariable* regressand, const std::size_t baseCurrencyConversion,
                                 const std::set<std::size_t>& regressors, const std::set<std::size_t>& evalRegressors,
                                 const std::string& label) {
            QL_REQUIRE(regressors.size() == evalRegressors.size(),
                       "XvaEngineCg::calculateDynamicIm(): internal error, regressors size ("
                           << regressors.size() << ") must match evalRegressors size (" << evalRegressors.size()
                           << ")");
            std::vector<const RandomVariable*> args(1, regressand);
            RandomVariable trivialFilter(model_->size(), 1.0);
            args.push_back(&trivialFilter);
            for (const auto& r : regressors) {
                args.push_back(&values_[r]);
            }
            for (const auto& r : evalRegressors) {
                args.push_back(&values_[r]);
            }
            auto result = values_[baseCurrencyConversion] *
                          randomVariableOpConditionalExpectation(
                              model_->size(), regressionOrderDynamicIm_, QuantLib::LsmBasisSystem::Monomial,
                              regressionVarianceCutoffDynamicIm_, {}, usePythonIntegrationDynamicIm_, args,
                              &randomVariableRegressionCache_);
            // just to populate debug report on im regression
            if (std::find(regressionReportTimeStepsDynamicIM_.begin(), regressionReportTimeStepsDynamicIM_.end(), i) !=
                    regressionReportTimeStepsDynamicIM_.end() &&
                !close_enough_all(*args[0], RandomVariable(args[0]->size(), 0.0))) {
                std::vector<RandomVariable> rv;
                rv.push_back(result);
                rv.push_back(*args[0]);
                for (Size i = 2; i < args.size(); ++i)
                    rv.push_back(*args[i]);
                dynamicImRegressionReportData_.push_back({i, "SimpleTrades", label, rv});
            }
            // return result
            return result;
        };

        // ir delta

        for (auto const& [key, val] : pathIrDelta) {
            for (std::size_t ccy = 0; ccy < model_->currencies().size(); ++ccy) {
                for (std::size_t b = 0; b < irDeltaTerms.size(); ++b) {
                    tmpIrDelta[ccy][b] +=
                        condExp(&val[ccy][b], std::get<0>(key), std::get<1>(key), std::get<2>(key),
                                "irDelta_" + model_->currencies()[ccy] + "_" + ore::data::to_string(irDeltaTerms[b]));
                }
            }
        }

        // ir vega

        for (auto const& [key, val] : pathIrVega) {
            for (std::size_t ccy = 0; ccy < model_->currencies().size(); ++ccy) {
                for (std::size_t b = 0; b < irVegaTerms.size(); ++b) {
                    tmpIrVega[ccy][b] +=
                        condExp(&val[ccy][b], std::get<0>(key), std::get<1>(key), std::get<2>(key),
                                "irVega_" + model_->currencies()[ccy] + "_" + ore::data::to_string(irVegaTerms[b]));
                }
            }
        }

        // fx delta

        for (auto const& [key, val] : pathFxDelta) {
            for (std::size_t ccy = 1; ccy < model_->currencies().size(); ++ccy) {
                tmpFxDelta[ccy] += condExp(&val[ccy - 1], std::get<0>(key), std::get<1>(key), std::get<2>(key),
                                           "fxDelta_" + model_->currencies()[ccy]);
            }
        }

        // fx vega

        for (auto const& [key, val] : pathFxVega) {
            for (std::size_t ccy = 1; ccy < model_->currencies().size(); ++ccy) {
                for (std::size_t b = 0; b < fxVegaTerms.size(); ++b) {
                    tmpFxVega[ccy][b] +=
                        condExp(&val[ccy - 1][b], std::get<0>(key), std::get<1>(key), std::get<2>(key),
                                "irVega_" + model_->currencies()[ccy] + "_" + ore::data::to_string(fxVegaTerms[b]));
                }
            }
        }

        timing_dynamicIM_condExp_ += (QuantExt::os::nanosecondsClock() - timer);
        auto timer2 = QuantExt::os::nanosecondsClock();

        // add them to the converted sensis

        for (std::size_t ccy = 0; ccy < model_->currencies().size(); ++ccy) {
            dynamicImAddToConvertedSensis(ccy, tmpIrDelta[ccy], tmpIrVega[ccy], tmpFxVega[ccy], tmpFxDelta[ccy],
                                          irDeltaConverter, irVegaConverter, fxVegaConverter, conditionalIrDelta,
                                          conditionalFxDelta, conditionalIrVega, conditionalFxVega);
        }

        timing_dynamicIM_addToConv_ += (QuantExt::os::nanosecondsClock() - timer2);

        // handle complex trades

        for (const auto& complexKey : dynamicImInfo_[i].complexTradeData) {

            auto tradeId = complexKey.complexTradeId.first;
            auto k = complexKey.complexTradeId.second;

            auto parameterGroup = tradeExposureMetaInfo_[tradeId][k].relevantModelParameters;

            // complex trade: loop over all components of the trade

            auto data = std::get<ComplexTradeExposure>(tradeExposureValuation_[tradeId][i][k]);

            std::size_t nComponents = data.componentPathValues.size();

            std::vector<std::vector<std::vector<RandomVariable>>> pathIrDeltaC(
                nComponents, std::vector<std::vector<RandomVariable>>(
                                 model_->currencies().size(),
                                 std::vector<RandomVariable>(irDeltaTerms.size(), RandomVariable(model_->size()))));
            std::vector<std::vector<RandomVariable>> pathFxDeltaC(
                nComponents,
                std::vector<RandomVariable>(model_->currencies().size() - 1, RandomVariable(model_->size())));
            std::vector<std::vector<std::vector<RandomVariable>>> pathIrVegaC(
                nComponents, std::vector<std::vector<RandomVariable>>(
                                 model_->currencies().size(),
                                 std::vector<RandomVariable>(irVegaTerms.size(), RandomVariable(model_->size()))));
            std::vector<std::vector<std::vector<RandomVariable>>> pathFxVegaC(
                nComponents, std::vector<std::vector<RandomVariable>>(
                                 model_->currencies().size() - 1,
                                 std::vector<RandomVariable>(fxVegaTerms.size(), RandomVariable(model_->size()))));

            for (std::size_t comp = 0; comp < data.componentPathValues.size(); ++comp) {

                auto n = data.componentPathValues[comp];

                // complex trade: run backward derivatives over component

                for (auto& r : dynamicIMDerivatives_)
                    r = RandomVariable(model_->size());

                dynamicIMDerivatives_[n].setAll(1.0);

                auto timer = QuantExt::os::nanosecondsClock();

                backwardDerivatives(*g, values_, dynamicIMDerivatives_, grads_, RandomVariable::deleter,
                                    keepNodesDerivatives, ops_, opNodeRequirements_, keepNodes_,
                                    RandomVariableOpCode::ConditionalExpectation,
                                    ops_[RandomVariableOpCode::ConditionalExpectation]);

                timing_dynamicIM_complexBwd_ += (QuantExt::os::nanosecondsClock() - timer);
                auto timer2 = QuantExt::os::nanosecondsClock();

                dynamicImAddToPathSensis(parameterGroup, valDate, t, currencyLookup, irDeltaConverter, irVegaConverter,
                                         fxVegaConverter, pathIrDeltaC[comp], pathFxDeltaC[comp], pathIrVegaC[comp],
                                         pathFxVegaC[comp]);

                timing_dynamicIM_complexAddToPath_ = (QuantExt::os::nanosecondsClock() - timer2);
            }

            // complex trade: run part of the cg that combines the components

            auto timer = QuantExt::os::nanosecondsClock();

            std::vector<const RandomVariable*> compDer(nComponents);

            for (std::size_t ccy = 0; ccy < model_->currencies().size(); ++ccy) {

                for (std::size_t b = 0; b < irDeltaTerms.size(); ++b) {
                    for (std::size_t comp = 0; comp < nComponents; ++comp)
                        compDer[comp] = &pathIrDeltaC[comp][ccy][b];
                    tmpIrDelta[ccy][b] = dynamicImCombineComponents(compDer, tradeId, k, i,
                                                                    "irDelta_" + model_->currencies()[ccy] + "_" +
                                                                        ore::data::to_string(irDeltaTerms[b]),
                                                                    data.multiplier);
                }
                for (std::size_t b = 0; b < irVegaTerms.size(); ++b) {
                    for (std::size_t comp = 0; comp < nComponents; ++comp)
                        compDer[comp] = &pathIrVegaC[comp][ccy][b];
                    tmpIrVega[ccy][b] = dynamicImCombineComponents(compDer, tradeId, k, i,
                                                                   "irVega_" + model_->currencies()[ccy] + "_" +
                                                                       ore::data::to_string(irVegaTerms[b]),
                                                                   data.multiplier);
                }
                if (ccy > 0) {
                    for (std::size_t comp = 0; comp < nComponents; ++comp)
                        compDer[comp] = &pathFxDeltaC[comp][ccy - 1];
                    tmpFxDelta[ccy] = dynamicImCombineComponents(
                        compDer, tradeId, k, i, "fxDelta_" + model_->currencies()[ccy], data.multiplier);
                    for (std::size_t b = 0; b < fxVegaTerms.size(); ++b) {
                        for (std::size_t comp = 0; comp < nComponents; ++comp)
                            compDer[comp] = &pathFxVegaC[comp][ccy - 1][b];
                        tmpFxVega[ccy][b] = dynamicImCombineComponents(compDer, tradeId, k, i,
                                                                       "fxVega_" + model_->currencies()[ccy] + "_" +
                                                                           ore::data::to_string(fxVegaTerms[b]),
                                                                       data.multiplier);
                    }
                }
            }

            timing_dynamicIM_complexCombine_ += (QuantExt::os::nanosecondsClock() - timer);
            auto timer2 = QuantExt::os::nanosecondsClock();

            // add them to the converted sensis

            for (std::size_t ccy = 0; ccy < model_->currencies().size(); ++ccy) {
                dynamicImAddToConvertedSensis(ccy, tmpIrDelta[ccy], tmpIrVega[ccy], tmpFxVega[ccy], tmpFxDelta[ccy],
                                              irDeltaConverter, irVegaConverter, fxVegaConverter, conditionalIrDelta,
                                              conditionalFxDelta, conditionalIrVega, conditionalFxVega);
            }

            timing_dynamicIM_complexAddToConv_ += (QuantExt::os::nanosecondsClock() - timer2);

        } // loop over complex trades

        // additional fx spot exposure from local base ccy -> model base ccy conversion

        for (std::size_t ccy = 1; ccy < model_->currencies().size(); ++ccy) {
            std::string currency = model_->currencies()[ccy];
            if (auto d = dynamicImInfo_[i].pfExposureLocalBaseCcy.find(currency);
                d != dynamicImInfo_[i].pfExposureLocalBaseCcy.end()) {
                conditionalFxDelta[ccy - 1] += 0.01 * values_[d->second];
            }
        }

        // scale ir vega for im calculation

        for (std::size_t ccy = 0; ccy < model_->currencies().size(); ++ccy) {
            for (std::size_t b = 0; b < irVegaConverter[ccy].optionTimes().size(); ++b) {
                conditionalIrVega[ccy][b] *=
                    RandomVariable(model_->size(), 1E4 * irVegaConverter[ccy].baseImpliedVols()[b]);
            }
        }

        // set results for this valuation date

        RandomVariable deltaMarginIr, vegaMarginIr, curvatureMarginIr, deltaMarginFx, vegaMarginFx, curvatureMarginFx;

        for (auto const& n : nettingSetIds) {
            dynamicIM_[n][i] =
                imCalculator.value(conditionalIrDelta, conditionalIrVega, conditionalFxDelta, conditionalFxVega);
            for (Size j = i + 1; j < std::min(i + dynamicIMStepSize_, valuationDates_.size() + 1); ++j) {
                dynamicIM_[n][j] = dynamicIM_[n][i];
            }
        }

    } // loop over valuation dates

    timing_dynamicIM_ = (QuantExt::os::nanosecondsClock() - timer);
}

void XvaEngineCG::calculateSensitivities() {
    DLOG("XvaEngineCG: calculate sensitivities.");

    QL_REQUIRE(cvaNode_ != ComputationGraph::nan,
               "XvaEngineCG::calculateSensitivities(): no cva node set, internal error.");

    Real cva = expectation(values_[cvaNode_]).at(0);
    DLOG("XvaEngineCG: Calcuated CVA (node " << cvaNode_ << ") = " << cva);

    auto timer = QuantExt::os::nanosecondsClock();
    auto g = model_->computationGraph();

    if (sensitivityData_) {

        DLOG("XvaEngineCG: Calculate sensitivities (bump = " << std::boolalpha << bumpCvaSensis_ << ")");

        // Do backward derivatives run

        std::vector<double> modelParamDerivatives(baseModelParams_.size());

        if (!bumpCvaSensis_) {

            DLOG("XvaEngineCG: run backward derivatives");

            xvaDerivatives_[cvaNode_] = RandomVariable(model_->size(), 1.0);

            std::vector<bool> keepNodesDerivatives(g->size(), false);

            for (auto const& [n, v] : baseModelParams_)
                keepNodesDerivatives[n] = true;

            // backward derivatives run

            backwardDerivatives(*g, values_, xvaDerivatives_, grads_, RandomVariable::deleter, keepNodesDerivatives,
                                ops_, opNodeRequirements_, keepNodes_, RandomVariableOpCode::ConditionalExpectation,
                                ops_[RandomVariableOpCode::ConditionalExpectation]);

            // read model param derivatives

            Size i = 0;
            for (auto const& [n, v] : baseModelParams_) {
                modelParamDerivatives[i++] = expectation(xvaDerivatives_[n]).at(0);
            }

            // get mem consumption

            rvMemMax_ = std::max(rvMemMax_, numberOfStochasticRvs(values_) + numberOfStochasticRvs(xvaDerivatives_)) +
                        numberOfStochasticRvs(dynamicIMDerivatives_);

            DLOG("XvaEngineCG: got " << modelParamDerivatives.size()
                                     << " model parameter derivatives from run backward derivatives");

            timing_bwd_ = (QuantExt::os::nanosecondsClock() - timer);

            // Delete values and derivatives vectors, they are not needed from this point on
            // except we are doing a full revaluation!

            values_.clear();
            xvaDerivatives_.clear();
        }

        // generate sensitivity scenarios

        DLOG("XvaEngineCG: running sensi scenarios");

        sensiScenarioGenerator_ = QuantLib::ext::make_shared<SensitivityScenarioGenerator>(
            sensitivityData_, simMarket_->baseScenario(), simMarketData_, simMarket_,
            QuantLib::ext::make_shared<DeltaScenarioFactory>(simMarket_->baseScenario()), false, std::string(),
            continueOnError_, simMarket_->baseScenarioAbsolute());

        simMarket_->scenarioGenerator() = sensiScenarioGenerator_;

        sensiResultCube_ = QuantLib::ext::make_shared<DoublePrecisionSensiCube>(std::set<std::string>{"CVA"}, asof_,
                                                                                sensiScenarioGenerator_->samples());
        sensiResultCube_->setT0(cva, 0, 0);

        model_->alwaysForwardNotifications();

        Size activeScenarios = 0;
        for (Size sample = 0; sample < sensiResultCube_->samples(); ++sample) {

            // update sim market to next scenario

            simMarket_->preUpdate();
            simMarket_->updateScenario();
            simMarket_->postUpdate();

            // recalibrate the model

            camBuilder_->recalibrate();

            Real sensi = 0.0;

            // calculate sensi if model was notified of a change

            if (!model_->isCalculated()) {

                model_->calculate();
                ++activeScenarios;

                if (!bumpCvaSensis_) {

                    // calcuate CVA sensi using ad derivatives

                    std::vector<std::pair<std::size_t, double>> modelParameters;
                    for (auto const& p : model_->modelParameters()) {
                        modelParameters.push_back(std::make_pair(p.node(), p.eval()));
                    }

                    Size i = 0;
                    boost::accumulators::accumulator_set<
                        double, boost::accumulators::stats<boost::accumulators::tag::weighted_sum>, double>
                        acc;
                    for (auto const& [n, v0] : baseModelParams_) {
                        Real v1 = modelParameters[i].second;
                        acc(modelParamDerivatives[i], boost::accumulators::weight = (v1 - v0));
                        ++i;
                    }
                    sensi = boost::accumulators::weighted_sum(acc);

                } else {

                    // calcuate CVA sensi doing full recalc of CVA

                    std::vector<std::pair<std::size_t, double>> modelParameters;
                    for (auto const& p : model_->modelParameters()) {
                        modelParameters.push_back(std::make_pair(p.node(), p.eval()));
                    }

                    if (useExternalComputeDevice_) {
                        ComputeEnvironment::instance().context().initiateCalculation(
                            model_->size(), externalCalculationId_, 0, externalComputeDeviceSettings_);
                        populateConstants(values_, valuesExternal_);
                        populateModelParameters(modelParameters, values_, valuesExternal_);
                        finalizeExternalCalculation();
                    } else {
                        populateModelParameters(modelParameters, values_, valuesExternal_);
                        forwardEvaluation(*g, values_, ops_, RandomVariable::deleter, true, opNodeRequirements_,
                                          keepNodes_);
                    }
                    sensi = expectation(values_[cvaNode_]).at(0) - cva;
                }
            }

            // set result in cube

            sensiResultCube_->set(cva + sensi, 0, 0, sample, 0);
        }

        simMarket_->reset();

        timing_sensi_ = (QuantExt::os::nanosecondsClock() - timer) - timing_bwd_;

        DLOG("XvaEngineCG: finished running " << sensiResultCube_->samples() << " sensi scenarios, thereof "
                                              << activeScenarios << " active.");
    } // if sensi data is given
}

void XvaEngineCG::generateSensiReports() {
    DLOG("XvaEngineCG: write sensi report.");
    if (!sensitivityData_)
        return;
    sensiReport_ = QuantLib::ext::make_shared<InMemoryReport>();
    auto sensiCube = QuantLib::ext::make_shared<SensitivityCube>(
        sensiResultCube_, sensiScenarioGenerator_->scenarioDescriptions(), sensiScenarioGenerator_->shiftSizes(),
        sensiScenarioGenerator_->shiftSizes(), sensiScenarioGenerator_->shiftSchemes());
    auto baseCurrency = simMarketData_->baseCcy();
    auto sensiStream = QuantLib::ext::make_shared<SensitivityCubeStream>(sensiCube, baseCurrency);
    ReportWriter().writeScenarioReport(*sensiReport_, {sensiCube}, baseCurrency, 1E-6);
}

void XvaEngineCG::generateDynamicImRegressionReport() {
    if (regressionReportTimeStepsDynamicIM_.empty())
        return;

    DLOG("XvaEngineCG: write dynamic im regression report.");

    Size maxNumRegressors = 0;
    for (auto const& [timeStep, trade, sensi, v] : dynamicImRegressionReportData_) {
        maxNumRegressors = std::max(maxNumRegressors, std::max<Size>(2, v.size()) - 2);
    }

    dynamicImRegressionReport_ = QuantLib::ext::make_shared<InMemoryReport>();
    dynamicImRegressionReport_->addColumn("TimeStep", Size())
        .addColumn("Trade", string())
        .addColumn("Sensitivity", string())
        .addColumn("Path", Size());
    for (Size i = 0; i < maxNumRegressors; ++i) {
        dynamicImRegressionReport_->addColumn("regressor_" + std::to_string(i), double(), 10, true);
    }
    dynamicImRegressionReport_->addColumn("regressand", double(), 10, true);
    dynamicImRegressionReport_->addColumn("model", double(), 10, true);

    for (auto const& [timeStep, trade, sensi, v] : dynamicImRegressionReportData_) {
        if (v.size() >= 2) {
            for (Size path = 0; path < v.front().size(); ++path) {
                dynamicImRegressionReport_->next().add(timeStep).add(trade).add(sensi).add(path);
                for (Size r = 2; r < v.size(); ++r) {
                    dynamicImRegressionReport_->add(v[r][path]);
                }
                for (Size r = v.size() - 2; r < maxNumRegressors; ++r) {
                    dynamicImRegressionReport_->add(Null<Real>());
                }
                dynamicImRegressionReport_->add(v[1][path]);
                dynamicImRegressionReport_->add(v[0][path]);
            }
        }
    }
    dynamicImRegressionReport_->end();

    DLOG("XvaEngineCG: dynamic im regression report written.");
}

void XvaEngineCG::cleanUpAfterCalcs() {
    values_.clear();
    dynamicIMDerivatives_.clear();
    xvaDerivatives_.clear();
    valuesExternal_.clear();
}

void XvaEngineCG::outputGraphStats() {
    auto g = model_->computationGraph();
    LOG("XvaEngineCG: graph building complete, size is " << g->size());
    LOG("XvaEngineCG: got " << g->redBlockDependencies().size() << " red block dependencies.");
    numberOfRedNodes_ = 0;
    for (auto const& r : g->redBlockRanges()) {
        DLOG("XvaEngineCG: red block range " << r.first << " ... " << r.second);
        numberOfRedNodes_ += r.second - r.first;
    }
}

void XvaEngineCG::outputTimings() {
    LOG("XvaEngineCG: graph size               : " << model_->computationGraph()->size());
    LOG("XvaEngineCG: =========================");
    for (Size i = 0; i < getRandomVariableOpLabels().size(); ++i) {
        LOG("XvaEngineCG: #" << std::setw(24) << std::left << getRandomVariableOpLabels()[i].substr(0, 24) << ": "
                             << model_->computationGraph()->nodesByOpId()[i].size());
    }
    LOG("XvaEngineCG: =========================");
    LOG("XvaEngineCG: red nodes ranges         : " << model_->computationGraph()->redBlockRanges().size());
    LOG("XvaEngineCG: red nodes                : " << numberOfRedNodes_);
    LOG("XvaEngineCG: red node dependendices   : " << model_->computationGraph()->redBlockDependencies().size());
    LOG("XvaEngineCG: =========================");
    LOG("XvaEngineCG: Peak mem usage           : " << ore::data::os::getPeakMemoryUsageBytes() / 1024 / 1024 << " MB");
    LOG("XvaEngineCG: Peak theoretical rv mem  : " << static_cast<double>(rvMemMax_) / 1024 / 1024 * 8 * model_->size()
                                                   << " MB");
    LOG("XvaEngineCG: =========================");
    LOG("XvaEngineCG: RV Regression Cache Size : " << randomVariableRegressionCache_.size());
    LOG("XvaEngineCG: RV Regression Cache Hit  : " << randomVariableRegressionCache_.hit());
    LOG("XvaEngineCG: RV Regression Cache Miss : " << randomVariableRegressionCache_.miss());
    LOG("XvaEngineCG: RV Regression Cache Del  : " << randomVariableRegressionCache_.del());
    LOG("XvaEngineCG: RV Regression Cache Mem  : "
        << static_cast<double>(randomVariableRegressionCache_.dataSize()) / 1024 / 1024 << " MB");
    LOG("XvaEngineCG: =========================");
    LOG("XvaEngineCG: T0 market build          : " << std::fixed << std::setprecision(1) << timing_t0_ / 1E6 << " ms");
    LOG("XvaEngineCG: Sim market build         : " << std::fixed << std::setprecision(1) << timing_ssm_ / 1E6 << " ms");
    LOG("XvaEngineCG: Part A CG build          : " << std::fixed << std::setprecision(1) << timing_parta_ / 1E6
                                                   << " ms");
    LOG("XvaEngineCG: Portfolio build          : " << std::fixed << std::setprecision(1) << timing_pf_ / 1E6 << " ms");
    LOG("XvaEngineCG: Part B CG build          : " << std::fixed << std::setprecision(1) << timing_partb_ / 1E6
                                                   << " ms");
    LOG("XvaEngineCG: Part C CG build          : " << std::fixed << std::setprecision(1) << timing_partc_ / 1E6
                                                   << " ms");
    LOG("XvaEngineCG: Part C2 CG build         : " << std::fixed << std::setprecision(1) << timing_partc2_ / 1E6
                                                   << " ms");
    LOG("XvaEngineCG: Part D CG build          : " << std::fixed << std::setprecision(1) << timing_partd_ / 1E6
                                                   << " ms");
    LOG("XvaEngineCG: Const and Model params   : " << std::fixed << std::setprecision(1) << timing_popparam_ / 1E6
                                                   << " ms");
    LOG("XvaEngineCG: RV gen                   : " << std::fixed << std::setprecision(1) << timing_poprv_ / 1E6
                                                   << " ms");
    LOG("XvaEngineCG: Forward eval             : " << std::fixed << std::setprecision(1) << timing_fwd_ / 1E6 << " ms");
    LOG("XvaEngineCG: =========================");
    LOG("XvaEngineCG: DynamicIM                : " << std::fixed << std::setprecision(1) << timing_dynamicIM_ / 1E6
                                                   << " ms");
    LOG("XvaEngineCG: DynamicIM bwdderiv       : " << std::fixed << std::setprecision(1) << timing_dynamicIM_bwd_ / 1E6
                                                   << " ms");
    LOG("XvaEngineCG: DynamicIM addToPath      : " << std::fixed << std::setprecision(1)
                                                   << timing_dynamicIM_addToPath_ / 1E6 << " ms");
    LOG("XvaEngineCG: DynamicIM condExp        : " << std::fixed << std::setprecision(1)
                                                   << timing_dynamicIM_condExp_ / 1E6 << " ms");
    LOG("XvaEngineCG: DynamicIM addToConv      : " << std::fixed << std::setprecision(1)
                                                   << timing_dynamicIM_addToConv_ / 1E6 << " ms");
    LOG("XvaEngineCG: DynamicIM complexBwdDer  : " << std::fixed << std::setprecision(1)
                                                   << timing_dynamicIM_complexBwd_ / 1E6 << " ms");
    LOG("XvaEngineCG: DynamicIM cmplxAddToPath : " << std::fixed << std::setprecision(1)
                                                   << timing_dynamicIM_complexAddToPath_ / 1E6 << " ms");
    LOG("XvaEngineCG: DynamicIM cmplxComb      : " << std::fixed << std::setprecision(1)
                                                   << timing_dynamicIM_complexCombine_ / 1E6 << " ms");
    LOG("XvaEngineCG: DynamicIM cmplxAddToConv : " << std::fixed << std::setprecision(1)
                                                   << timing_dynamicIM_complexAddToConv_ / 1E6 << " ms");
    LOG("XvaEngineCG: =========================");
    LOG("XvaEngineCG: Backward deriv           : " << std::fixed << std::setprecision(1) << timing_bwd_ / 1E6 << " ms");
    LOG("XvaEngineCG: Sensi Cube Gen           : " << std::fixed << std::setprecision(1) << timing_sensi_ / 1E6
                                                   << " ms");
    LOG("XvaEngineCG: =========================");
    LOG("XvaEngineCG: Populate ASD             : " << std::fixed << std::setprecision(1) << timing_asd_ / 1E6 << " ms");
    LOG("XvaEngineCG: Populate NPV Outcube     : " << std::fixed << std::setprecision(1) << timing_outcube_ / 1E6
                                                   << " ms");
    LOG("XvaEngineCG: Populate IM Outcube      : " << std::fixed << std::setprecision(1) << timing_imcube_ / 1E6
                                                   << " ms");
    LOG("XvaEngineCG: =========================");
    LOG("XvaEngineCG: total                    : " << std::fixed << std::setprecision(1) << timing_total_ / 1E6
                                                   << " ms");
    LOG("XvaEngineCG: all done.");
}

void XvaEngineCG::run() {

    LOG("XvaEngineCG::run(): firstRun is " << std::boolalpha << firstRun_);
    auto timer = QuantExt::os::nanosecondsClock();

    updateProgress(0, 5);

    if (firstRun_) {
        buildT0Market();
    }

    if (firstRun_ || offsetScenario_.get() != simMarket_->offsetScenario().get()) {
        buildSsm();
    }

    if (firstRun_) {
        buildCam();
        buildPortfolio();
        buildCgPartB();
        buildCgPartC();
    }

    if (firstRun_ && mode_ == Mode::Full) {
        buildCgPP();
    }

    if (enableDynamicIM_) {
        buildCgDynamicIM();
    }

    if (firstRun_) {
        buildAsdNodes();
    }

    // the cg is final at this point and should not be modified from this point onwards

    model_->computationGraph()->setReadOnly(true);

    if (firstRun_) {
        outputGraphStats();
    }

    getExternalContext();

    updateProgress(1, 5);

    setupValueContainers();

    doForwardEvaluation();

    // dump model parameters
    // for(auto const&p : model_->modelParameters())
    //     std::cout << p << "," << p.eval() << std::endl;

    updateProgress(2, 5);

    populateAsd();
    populateNpvOutputCube();

    updateProgress(3, 5);

    if (enableDynamicIM_) {

        calculateDynamicIM();
        populateDynamicIMOutputCube();
        generateDynamicImRegressionReport();
    }

    updateProgress(4, 5);

    if (mode_ == Mode::Full) {
        generateXvaReports();
        calculateSensitivities();
        generateSensiReports();
    }

    updateProgress(5, 5);

    timing_total_ = (QuantExt::os::nanosecondsClock() - timer);
    outputTimings();

    cleanUpAfterCalcs();
    firstRun_ = false;
    LOG("XvaEngineCG::run(): finished.");
}

void XvaEngineCG::setOffsetScenario(const QuantLib::ext::shared_ptr<Scenario>& offsetScenario) {
    offsetScenario_ = offsetScenario;
}

void XvaEngineCG::setAggregationScenarioData(
    const QuantLib::ext::shared_ptr<ore::analytics::AggregationScenarioData>& asd) {
    asd_ = asd;
}

void XvaEngineCG::setNpvOutputCube(const QuantLib::ext::shared_ptr<ore::analytics::NPVCube>& npvOutputCube) {
    npvOutputCube_ = npvOutputCube;
}

void XvaEngineCG::setDynamicIMOutputCube(
    const QuantLib::ext::shared_ptr<ore::analytics::NPVCube>& dynamicIMOutputCube) {
    dynamicIMOutputCube_ = dynamicIMOutputCube;
}

void XvaEngineCG::populateRandomVariates(std::vector<RandomVariable>& values,
                                         std::vector<ExternalRandomVariable>& valuesExternal) const {

    DLOG("XvaEngineCG: populate random variates");

    auto const& rv = model_->randomVariates();
    if (!rv.empty()) {
        if (useExternalComputeDevice_) {
            auto gen = ComputeEnvironment::instance().context().createInputVariates(rv.size(), rv.front().size());
            for (Size k = 0; k < rv.size(); ++k) {
                for (Size j = 0; j < rv.front().size(); ++j)
                    valuesExternal[rv[k][j]] = ExternalRandomVariable(gen[k][j]);
            }
        } else {
            if (scenarioGeneratorData_->sequenceType() == QuantExt::SequenceType::MersenneTwister &&
                externalDeviceCompatibilityMode_) {
                // use same order for rng generation as it is (usually) done on external devices
                // this is mainly done to be able to reconcile results produced on external devices
                auto rng = std::make_unique<MersenneTwisterUniformRng>(scenarioGeneratorData_->seed());
                QuantLib::InverseCumulativeNormal icn;
                for (Size j = 0; j < rv.front().size(); ++j) {
                    for (Size i = 0; i < rv.size(); ++i) {
                        for (Size path = 0; path < model_->size(); ++path) {
                            values[rv[i][j]].set(path, icn(rng->nextReal()));
                        }
                    }
                }
            } else {
                // use the 'usual' path generation that we also use elsewhere
                auto gen =
                    makeMultiPathVariateGenerator(scenarioGeneratorData_->sequenceType(), rv.size(), rv.front().size(),
                                                  scenarioGeneratorData_->seed(), scenarioGeneratorData_->ordering(),
                                                  scenarioGeneratorData_->directionIntegers());
                for (Size path = 0; path < model_->size(); ++path) {
                    auto p = gen->next();
                    for (Size j = 0; j < rv.front().size(); ++j) {
                        for (Size k = 0; k < rv.size(); ++k) {
                            values[rv[k][j]].set(path, p.value[j][k]);
                        }
                    }
                }
            }
            DLOG("XvaEngineCG: generated rvs for " << rv.size() << " underlyings and " << rv.front().size()
                                                   << " time steps.");
        }
    }
}

void XvaEngineCG::populateConstants(std::vector<RandomVariable>& values,
                                    std::vector<ExternalRandomVariable>& valuesExternal) const {

    DLOG("XvaEngineCG: populate constants");

    auto g = model_->computationGraph();
    for (auto const& c : g->constants()) {
        if (useExternalComputeDevice_) {
            valuesExternal[c.second] = ExternalRandomVariable(c.first);
        } else {
            values[c.second] = RandomVariable(model_->size(), c.first);
        }
    }

    DLOG("XvaEngineCG: set " << g->constants().size() << " constants");
}

void XvaEngineCG::populateModelParameters(const std::vector<std::pair<std::size_t, double>>& modelParameters,
                                          std::vector<RandomVariable>& values,
                                          std::vector<ExternalRandomVariable>& valuesExternal) const {

    DLOG("XvaEngineCG: populate model parameters");

    for (auto const& [n, v] : modelParameters) {
        if (useExternalComputeDevice_) {
            valuesExternal[n] = ExternalRandomVariable(v);
        } else {
            values[n] = RandomVariable(model_->size(), v);
        }
    }

    DLOG("XvaEngineCG: set " << modelParameters.size() << " model parameters.");
}

} // namespace analytics
} // namespace ore

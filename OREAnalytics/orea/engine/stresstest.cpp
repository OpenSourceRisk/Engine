/*
 Copyright (C) 2017 Quaternion Risk Management Ltd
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
#include <ored/portfolio/trade.hpp>
#include <orea/engine/multithreadedvaluationengine.hpp>
#include <orea/engine/stresstest.hpp>
#include <orea/engine/valuationcalculator.hpp>
#include <orea/engine/valuationengine.hpp>
#include <orea/scenario/clonescenariofactory.hpp>
#include <orea/scenario/scenariowriter.hpp>

#include <ored/marketdata/todaysmarket.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/utilities/log.hpp>

#include <ql/utilities/null_deleter.hpp>
#include <ql/errors.hpp>

#include <boost/lexical_cast.hpp>

#include <mutex>

using namespace QuantLib;
using namespace QuantExt;
using namespace ore::data;

namespace ore {
namespace analytics {

namespace {
Real diffWithNull(Real x, Real y) {
    if (x == Null<Real>() || y == Null<Real>())
        return Null<Real>();
    return x - y;
}
} // namespace

void runStressTest(const QuantLib::ext::shared_ptr<ore::data::Portfolio>& portfolio,
                   const QuantLib::ext::shared_ptr<ore::data::Market>& market, const string& marketConfiguration,
                   const QuantLib::ext::shared_ptr<ore::data::EngineData>& engineData,
                   const QuantLib::ext::shared_ptr<ScenarioSimMarketParameters>& simMarketData,
                   const QuantLib::ext::shared_ptr<StressTestScenarioData>& stressData,
                   const QuantLib::ext::shared_ptr<ore::data::Report>& report,
                   const QuantLib::ext::shared_ptr<ore::data::Loader>& loader,
                   const QuantLib::ext::shared_ptr<ore::data::Report>& cfReport, const double threshold,
                   const Size precision, const bool includePastCashflows, const CurveConfigurations& curveConfigs,
                   const TodaysMarketParameters& todaysMarketParams,
                   const QuantLib::ext::shared_ptr<ScenarioFactory>& scenarioFactory,
                   const QuantLib::ext::shared_ptr<ReferenceDataManager>& referenceData,
                   const QuantLib::ext::shared_ptr<IborFallbackConfig>& iborFallbackConfig, bool continueOnError,
                   const QuantLib::ext::shared_ptr<ore::data::InMemoryReport>& scenarioReport,
                   const bool useAtParCouponsTrades, const Size nThreads,
                   const ext::shared_ptr<CurveConfigurations>& parCurveConfigs) {

    // run stress simulation
    LOG("Run Stress Test");

    // If stress test was configured with direct par curves, attempt to populate a ParMarket.
    ext::shared_ptr<ParMarket> parMarket;
    if (stressData->containsParCurves()) {
        auto todaysMarket = ext::dynamic_pointer_cast<TodaysMarket>(market);
        if (todaysMarket) {
            parMarket = ext::make_shared<ParMarket>(todaysMarket, parCurveConfigs, *stressData);
        } else {
            WLOG("runStressTest: the stress test configuration data has direct par data but it cannot be "
                "used because the base market is not of type TodaysMarket.");
        }
    }

    QuantLib::ext::shared_ptr<ScenarioSimMarket> simMarket = QuantLib::ext::make_shared<ScenarioSimMarket>(
        market, simMarketData, marketConfiguration, curveConfigs, todaysMarketParams, continueOnError,
        stressData->useSpreadedTermStructures(), false, false, iborFallbackConfig, true, nullptr, parMarket);

    ext::shared_ptr<Scenario> baseScenario = simMarket->baseScenario();
    auto scenFactory = scenarioFactory ? scenarioFactory : ext::make_shared<CloneScenarioFactory>(baseScenario);
    auto scenarioGenerator = ext::make_shared<StressScenarioGenerator>(stressData, baseScenario, simMarketData,
        simMarket, scenFactory, simMarket->baseScenarioAbsolute(), ext::nullopt, parMarket);

    runStressTest(portfolio, market->asofDate(), simMarket, marketConfiguration, engineData, simMarketData,
                  scenarioGenerator, report, loader, cfReport, threshold, precision, includePastCashflows, curveConfigs,
                  todaysMarketParams, referenceData, iborFallbackConfig, continueOnError, scenarioReport,
                  useAtParCouponsTrades, stressData->useSpreadedTermStructures(), nThreads, stressData,
                  parCurveConfigs);
}

void runStressTest(const QuantLib::ext::shared_ptr<ore::data::Portfolio>& portfolio,
                   const QuantLib::ext::shared_ptr<ore::data::Market>& market, const string& marketConfiguration,
                   const QuantLib::ext::shared_ptr<ore::data::EngineData>& engineData,
                   const QuantLib::ext::shared_ptr<ScenarioSimMarketParameters>& simMarketData,
                   const QuantLib::ext::shared_ptr<ScenarioReader>& scenarioReader,
                   const QuantLib::ext::shared_ptr<ore::data::Report>& report,
                   const QuantLib::ext::shared_ptr<ore::data::Loader>& loader,
                   const QuantLib::ext::shared_ptr<ore::data::Report>& cfReport, const double threshold,
                   const Size precision, const bool includePastCashflows,
                   const ore::data::CurveConfigurations& curveConfigs,
                   const ore::data::TodaysMarketParameters& todaysMarketParams,
                   const QuantLib::ext::shared_ptr<ReferenceDataManager>& referenceData,
                   const QuantLib::ext::shared_ptr<IborFallbackConfig>& iborFallbackConfig, bool continueOnError,
                   const QuantLib::ext::shared_ptr<ore::data::InMemoryReport>& scenarioReport,
                   const bool useAtParCouponsTrades, const Size nThreads) {

    // run stress simulation
    LOG("Run Stress Test");

    QuantLib::ext::shared_ptr<ScenarioSimMarket> simMarket = QuantLib::ext::make_shared<ScenarioSimMarket>(
        market, simMarketData, marketConfiguration, curveConfigs, todaysMarketParams, continueOnError, true, false,
        false, iborFallbackConfig, true);

    QuantLib::ext::shared_ptr<Scenario> baseScenario = simMarket->baseScenarioAbsolute();
    QuantLib::ext::shared_ptr<ShiftScenarioGenerator> scenarioGenerator =
        QuantLib::ext::make_shared<ShiftScenarioLoaderGenerator>(scenarioReader, baseScenario, simMarketData,
                                                                 simMarket);

    runStressTest(portfolio, market->asofDate(), simMarket, marketConfiguration, engineData, simMarketData,
                  scenarioGenerator, report, loader, cfReport, threshold, precision, includePastCashflows, curveConfigs,
                  todaysMarketParams, referenceData, iborFallbackConfig, continueOnError, scenarioReport,
                  useAtParCouponsTrades, true, nThreads);
}

void runStressTest(const QuantLib::ext::shared_ptr<ore::data::Portfolio>& portfolio, const Date& asof,
                   const QuantLib::ext::shared_ptr<ScenarioSimMarket> simMarket, const string& marketConfiguration,
                   const QuantLib::ext::shared_ptr<ore::data::EngineData>& engineData,
                   const QuantLib::ext::shared_ptr<ScenarioSimMarketParameters>& simMarketData,
                   const QuantLib::ext::shared_ptr<ShiftScenarioGenerator>& scenGenerator,
                   const QuantLib::ext::shared_ptr<ore::data::Report>& report,
                   const QuantLib::ext::shared_ptr<ore::data::Loader>& loader,
                   const QuantLib::ext::shared_ptr<ore::data::Report>& cfReport, const double threshold,
                   const Size precision, const bool includePastCashflows, const CurveConfigurations& curveConfigs,
                   const TodaysMarketParameters& todaysMarketParams,
                   const QuantLib::ext::shared_ptr<ReferenceDataManager>& referenceData,
                   const QuantLib::ext::shared_ptr<IborFallbackConfig>& iborFallbackConfig, bool continueOnError,
                   const QuantLib::ext::shared_ptr<ore::data::InMemoryReport>& scenarioReport,
                   const bool useAtParCouponsTrades, const bool useSpreadedTermStructures, const Size nThreads,
                   const ext::shared_ptr<StressTestScenarioData>& stressData,
                   const ext::shared_ptr<CurveConfigurations>& parCurveConfigs) {

    std::string& baseCcy = simMarketData->baseCcy();

    QuantLib::ext::shared_ptr<ScenarioGenerator> scenarioGenerator = scenGenerator;
    if (scenarioReport) {
        scenarioGenerator = QuantLib::ext::make_shared<ScenarioWriter>(scenGenerator, scenarioReport,
                                                                       std::vector<RiskFactorKey>{}, false);
    }
    simMarket->scenarioGenerator() = scenarioGenerator;

    map<MarketContext, string> configurations;
    configurations[MarketContext::pricing] = marketConfiguration;
    auto ed = QuantLib::ext::make_shared<EngineData>(*engineData);
    ed->globalParameters()["RunType"] = "Stress";
    QuantLib::ext::shared_ptr<EngineFactory> factory =
        QuantLib::ext::make_shared<EngineFactory>(ed, simMarket, configurations, referenceData, iborFallbackConfig);

    portfolio->reset();
    portfolio->build(factory, "stress analysis", true, useAtParCouponsTrades);

    QuantLib::ext::shared_ptr<NPVCube> cube;
    std::vector<std::vector<std::vector<TradeCashflowReportData>>> cashflowCube;
    ValuationEngine::Errors errors;

    // Structure to hold per-thread cashflowCube data for multi-threaded mode
    struct ThreadCfData {
        std::vector<std::string> ids;
        QuantLib::ext::shared_ptr<std::vector<std::vector<std::vector<TradeCashflowReportData>>>> cashflowCube;
    };

    if (nThreads > 1) {
        LOG("Running multi-threaded stress test with " << nThreads << " threads");

        QuantLib::ext::shared_ptr<DateGrid> dg = QuantLib::ext::make_shared<DateGrid>("1,0W", NullCalendar());
        Size nSamples = scenGenerator->samples();

        std::vector<ThreadCfData> threadCashflowCubes(nThreads);

        auto calculatorsFactory = [&baseCcy, &cfReport, &includePastCashflows, &threadCashflowCubes,
                                   &nSamples](const Size id, const QuantLib::ext::shared_ptr<ore::data::Portfolio>& p) {
            std::vector<QuantLib::ext::shared_ptr<ValuationCalculator>> calcs;
            calcs.push_back(QuantLib::ext::make_shared<NPVCalculator>(baseCcy));
            if (cfReport) {
                auto threadCashflowCube =
                    QuantLib::ext::make_shared<std::vector<std::vector<std::vector<TradeCashflowReportData>>>>(
                        p->ids().size(), std::vector<std::vector<TradeCashflowReportData>>(nSamples + 1));
                calcs.push_back(
                    QuantLib::ext::make_shared<CashflowReportCalculator>(baseCcy, includePastCashflows, *threadCashflowCube));
                const std::set<std::string> tradeIds = p->ids();
                threadCashflowCubes[id] = {std::vector<std::string>(tradeIds.begin(), tradeIds.end()), threadCashflowCube};
            }
            return calcs;
        };

        auto curveConfigsPtr = QuantLib::ext::shared_ptr<CurveConfigurations>(
            const_cast<CurveConfigurations*>(&curveConfigs), QuantLib::null_deleter());
        auto todaysMarketParamsPtr = QuantLib::ext::shared_ptr<TodaysMarketParameters>(
            const_cast<TodaysMarketParameters*>(&todaysMarketParams), QuantLib::null_deleter());

        MultiThreadedValuationEngine engine(
            nThreads, asof, dg, nSamples, loader, scenarioGenerator, ed, curveConfigsPtr, todaysMarketParamsPtr,
            marketConfiguration, simMarketData, useSpreadedTermStructures, false,
            QuantLib::ext::make_shared<ScenarioFilter>(), referenceData, iborFallbackConfig, true, true, true, {}, {},
            {}, QuantLib::ext::make_shared<FixingManager>(simMarket->asofDate(), FixingManager::Mode::Projected), true,
            "stress analysis", nullptr, true, useAtParCouponsTrades);

        engine.registerProgressIndicator(
            QuantLib::ext::make_shared<ProgressLog>("stress scenarios", 100, oreSeverity::notice));
        engine.setParCurveConfigs(parCurveConfigs);
        engine.setStressTestData(stressData);
        engine.buildCube(portfolio, calculatorsFactory, ValuationEngine::ErrorPolicy::RemoveSample);

        // Merge mini-cubes into single cube
        auto miniCubes = engine.outputCubes();
        cube = QuantLib::ext::make_shared<InMemoryCubeOpt<double>>(asof, portfolio->ids(), vector<Date>(1, asof),
                                                                   nSamples);
        for (auto const& miniCube : miniCubes) {
            for (auto const& [id, idx] : miniCube->idsAndIndexes()) {
                auto targetIdx = cube->idsAndIndexes().find(id);
                if (targetIdx == cube->idsAndIndexes().end())
                    continue;
                cube->setT0(miniCube->getT0(idx, 0), targetIdx->second, 0);
                for (Size j = 0; j < nSamples; ++j) {
                    cube->set(miniCube->get(idx, 0, j, 0), targetIdx->second, 0, j, 0);
                }
            }
        }

        // Merge per-thread cashflowCubes into single cashflowCube
        if (cfReport) {
            cashflowCube.resize(portfolio->ids().size(), std::vector<std::vector<TradeCashflowReportData>>(nSamples + 1));
            auto const& idsAndIndexes = cube->idsAndIndexes();
            for (auto const& tcf : threadCashflowCubes) {
                for (Size localIdx = 0; localIdx < tcf.ids.size(); ++localIdx) {
                    auto it = idsAndIndexes.find(tcf.ids[localIdx]);
                    if (it == idsAndIndexes.end())
                        continue;
                    Size globalIdx = it->second;
                    for (Size s = 0; s <= nSamples; ++s) {
                        cashflowCube[globalIdx][s] = (*tcf.cashflowCube)[localIdx][s];
                    }
                }
            }
        }

    } else {
        LOG("Running single-threaded stress test");
        cube = QuantLib::ext::make_shared<InMemoryCubeOpt<double>>(asof, portfolio->ids(), vector<Date>(1, asof),
                                                                   scenGenerator->samples());

        if (cfReport)
            cashflowCube = std::vector<std::vector<std::vector<TradeCashflowReportData>>>(
                portfolio->ids().size(),
                std::vector<std::vector<TradeCashflowReportData>>(scenGenerator->samples() + 1));

        QuantLib::ext::shared_ptr<DateGrid> dg = QuantLib::ext::make_shared<DateGrid>("1,0W", NullCalendar());
        vector<QuantLib::ext::shared_ptr<ValuationCalculator>> calculators;
        calculators.push_back(QuantLib::ext::make_shared<NPVCalculator>(baseCcy));
        if (cfReport) {
            calculators.push_back(
                QuantLib::ext::make_shared<CashflowReportCalculator>(baseCcy, includePastCashflows, cashflowCube));
        }
        ValuationEngine engine(
            asof, dg, simMarket, factory->modelBuilders(), true,
            QuantLib::ext::make_shared<FixingManager>(simMarket->asofDate(), FixingManager::Mode::Projected), true);

        engine.registerProgressIndicator(
            QuantLib::ext::make_shared<ProgressLog>("stress scenarios", 100, oreSeverity::notice));
        engine.buildCube(portfolio, cube, calculators, ValuationEngine::ErrorPolicy::RemoveSample, true, nullptr,
                         nullptr, {}, false, &errors);
    }

    // write stressed npv report
    report->addColumn("TradeId", string());
    report->addColumn("ScenarioLabel", string());
    report->addColumn("TradeType", string());
    report->addColumn("Maturity", Date());
    report->addColumn("MaturityTime", double(), 6);
    report->addColumn("NPV(Base)_Base", double(), precision);
    report->addColumn("NPV(Base)_Scenario", double(), precision);
    report->addColumn("NPV(Base)_Diff", double(), precision);
    report->addColumn("BaseCurrency", string());
    report->addColumn("Notional(Base)", double(), 2);
    report->addColumn("NettingSetId", string());
    report->addColumn("Counterparty", string());

    // Variables used in the loop below.
    const auto& idsAndIndexes = cube->idsAndIndexes();
    const auto& scenarios = scenGenerator->scenarios();
    Date today = Settings::instance().evaluationDate();
    DayCounter dc = ActualActual(ActualActual::ISDA);

    for (auto const& [tradeId, trade] : portfolio->trades()) {

        auto indexIt = idsAndIndexes.find(tradeId);
        QL_REQUIRE(indexIt != idsAndIndexes.end(), "runStressTest(): tradeId '" << tradeId
            << "' not found in cube, internal error.");

        Size tradeIndex = indexIt->second;

        // T0 calculation failed, so skip this trade.
        if (errors.t0.contains(tradeIndex))
            continue;

        // Base NPV with defensive check in case null value stored in the cube even though there are no errors.
        Real npv0 = cube->getT0(tradeIndex, 0);
        if (npv0 == Null<Real>()) {
            WLOG("Unexpected null T0 NPV for trade '" << tradeId << "'");
            continue;
        }

        const Date& maturity = trade->maturity();
        Time timeToMaturity = maturity == Null<Date>() ? Null<Time>() : dc.yearFraction(today, maturity);

        Real baseCcyNotional = Null<Real>();
        if (trade->notional() != Null<Real>() && !trade->notionalCurrency().empty()) {
            Real fx = 1.0;
            if (trade->notionalCurrency() != baseCcy)
                fx = simMarket->fxRate(trade->notionalCurrency() + baseCcy, marketConfiguration)->value();
            baseCcyNotional = trade->notional() * fx;
        }

        for (Size j = 0; j < scenGenerator->samples(); ++j) {

            const string& label = scenarios[j]->label();
            TLOG("Adding stress test result for trade '" << tradeId << "' and scenario #" << j << " '" << label << "'");
<<<<<<< HEAD

            // Scenario calculation failed, so skip this sample.
            if (errors.samples.contains({tradeIndex, j}))
                continue;

            // Scenario NPV with defensive check in case null value stored in the cube even though there are no errors.
            Real npv = cube->get(tradeIndex, 0, j, 0);
            if (npv == Null<Real>()) {
                WLOG("Unexpected null NPV for trade '" << tradeId << "' on scenario #" << j << " '" << label << "'");
                continue;
            }

            Real sensi = npv - npv0;
            if (std::fabs(sensi) < threshold && !QuantLib::close_enough(std::fabs(sensi), threshold))
                continue;

            report->next();
            report->add(tradeId);
            report->add(label);
            report->add(trade->tradeType());
            report->add(maturity);
            report->add(timeToMaturity);
            report->add(npv0);
            report->add(npv);
            report->add(sensi);
            report->add(baseCcy);
            report->add(baseCcyNotional);
            report->add(trade->envelope().nettingSetId());
            report->add(trade->envelope().counterparty());
        }
    }
    report->end();

    // write stressed cashflow report
    if (cfReport) {
        cfReport->addColumn("TradeId", string());
        cfReport->addColumn("ScenarioLabel", string());
        cfReport->addColumn("Type", string());
        cfReport->addColumn("CashflowNo", Size());
        cfReport->addColumn("LegNo", Size());
        cfReport->addColumn("PayDate", Date());
        cfReport->addColumn("FlowType", string());
        cfReport->addColumn("Amount_Base", double(), precision);
        cfReport->addColumn("Amount_Scen", double(), precision);
        cfReport->addColumn("Amount_Diff", double(), precision);
        cfReport->addColumn("Currency", string());
        cfReport->addColumn("Coupon_Base", double(), 10);
        cfReport->addColumn("Coupon_Scen", double(), 10);
        cfReport->addColumn("Coupon_Diff", double(), 10);
        cfReport->addColumn("Accrual", double(), 10);
        cfReport->addColumn("AccrualStartDate", Date(), 4);
        cfReport->addColumn("AccrualEndDate", Date(), 4);
        cfReport->addColumn("AccruedAmount_Base", double(), 4);
        cfReport->addColumn("AccruedAmount_Scen", double(), 4);
        cfReport->addColumn("AccruedAmount_Diff", double(), 4);
        cfReport->addColumn("fixingDate", Date());
        cfReport->addColumn("fixingValue_Base", double(), 10);
        cfReport->addColumn("fixingValue_Scen", double(), 10);
        cfReport->addColumn("fixingValue_Diff", double(), 10);
        cfReport->addColumn("Notional_Base", double(), 4);
        cfReport->addColumn("Notional_Scen", double(), 4);
        cfReport->addColumn("Notional_Diff", double(), 4);
        cfReport->addColumn("DiscountFactor_Base", double(), 10);
        cfReport->addColumn("DiscountFactor_Scen", double(), 10);
        cfReport->addColumn("PresentValue_Base", double(), 10);
        cfReport->addColumn("PresentValue_Scen", double(), 10);
        cfReport->addColumn("PresentValue_Diff", double(), 10);
        cfReport->addColumn("FXRate(Local-Base)_Base", double(), 10);
        cfReport->addColumn("FXRate(Local-Base)_Scen", double(), 10);
        cfReport->addColumn("PresentValue(Base)_Base", double(), 10);
        cfReport->addColumn("PresentValue(Base)_Scen", double(), 10);
        cfReport->addColumn("PresentValue(Base)_Diff", double(), 10);
        cfReport->addColumn("BaseCurrency", string());
        cfReport->addColumn("FloorStrike", double(), 6);
        cfReport->addColumn("CapStrike", double(), 6);
        cfReport->addColumn("FloorVolatility_Base", double(), 6);
        cfReport->addColumn("FloorVolatility_Scen", double(), 6);
        cfReport->addColumn("CapVolatility_Base", double(), 6);
        cfReport->addColumn("CapVolatility_Scen", double(), 6);
        cfReport->addColumn("EffectiveFloorVolatility_Base", double(), 6);
        cfReport->addColumn("EffectiveFloorVolatility_Scen", double(), 6);
        cfReport->addColumn("EffectiveCapVolatility_Base", double(), 6);
        cfReport->addColumn("EffectiveCapVolatility_Scen", double(), 6);

        // Helpers used in the loop below.
        auto addBaseScenDiff = [&](Real base, Real scen) {
            cfReport->add(base);
            cfReport->add(scen);
            cfReport->add(diffWithNull(scen, base));
        };

        auto addBaseScen = [&](Real base, Real scen) {
            cfReport->add(base);
            cfReport->add(scen);
        };

        for (auto const& [tradeId, trade] : portfolio->trades()) {

            auto indexIt = idsAndIndexes.find(tradeId);
            QL_REQUIRE(indexIt != idsAndIndexes.end(), "runStressTest(): tradeId '" << tradeId
                << "' not found in cube, internal error.");
            Size tradeIndex = indexIt->second;

            map<pair<Size, Size>, TradeCashflowReportData> baseCf;
            for (const auto& t : cashflowCube[tradeIndex][0])
                baseCf[{t.legNo, t.cashflowNo}] = t;

            for (Size j = 0; j < scenGenerator->samples(); ++j) {

                const string& label = scenarios[j]->label();
                TLOG("Adding stress test cashflow result for trade '" << tradeId << "' and scenario #"
                    << j << " '" << label << "'");

                map<pair<Size, Size>, TradeCashflowReportData> scenCf;
                for (const auto& t : cashflowCube[tradeIndex][j + 1])
                    scenCf[{t.legNo, t.cashflowNo}] = t;

                // We are iterating here over the base cashflows. If there are cashflows in the scenario that are not in
                // the base, they will be ignored. In a lot of cases this is fine but it might cause issues with trades 
                // that have path dependent cashflows e.g. touch options, knock-in options etc.
                for (const auto& [idx, t0] : baseCf) {

                    auto scenIt = scenCf.find(idx);
                    const TradeCashflowReportData* t1 = scenIt != scenCf.end() ? &scenIt->second : nullptr;

                    cfReport->next();
                    cfReport->add(tradeId);
                    cfReport->add(label);
                    cfReport->add(trade->tradeType());
                    cfReport->add(idx.second);
                    cfReport->add(idx.first);
                    cfReport->add(t0.payDate);
                    cfReport->add(t0.flowType);
                    addBaseScenDiff(t0.amount, t1 ? t1->amount : Null<Real>());
                    cfReport->add(t0.currency);
                    addBaseScenDiff(t0.coupon, t1 ? t1->coupon : Null<Real>());
                    cfReport->add(t0.accrual);
                    cfReport->add(t0.accrualStartDate);
                    cfReport->add(t0.accrualEndDate);
                    addBaseScenDiff(t0.accruedAmount, t1 ? t1->accruedAmount : Null<Real>());
                    cfReport->add(t0.fixingDate);
                    addBaseScenDiff(t0.fixingValue, t1 ? t1->fixingValue : Null<Real>());
                    addBaseScenDiff(t0.notional, t1 ? t1->notional : Null<Real>());
                    addBaseScen(t0.discountFactor, t1 ? t1->discountFactor : Null<Real>());
                    addBaseScenDiff(t0.presentValue, t1 ? t1->presentValue : Null<Real>());
                    addBaseScen(t0.fxRateLocalBase, t1 ? t1->fxRateLocalBase : Null<Real>());
                    addBaseScenDiff(t0.presentValueBase, t1 ? t1->presentValueBase : Null<Real>());
                    cfReport->add(t0.baseCurrency);
                    cfReport->add(t0.floorStrike);
                    cfReport->add(t0.capStrike);
                    addBaseScen(t0.floorVolatility, t1 ? t1->floorVolatility : Null<Real>());
                    addBaseScen(t0.capVolatility, t1 ? t1->capVolatility : Null<Real>());
                    addBaseScen(t0.effectiveFloorVolatility, t1 ? t1->effectiveFloorVolatility : Null<Real>());
                    addBaseScen(t0.effectiveCapVolatility, t1 ? t1->effectiveCapVolatility : Null<Real>());
                }
            }
        }
        cfReport->end();
    }

    LOG("Stress testing done");
}

} // namespace analytics
} // namespace ore

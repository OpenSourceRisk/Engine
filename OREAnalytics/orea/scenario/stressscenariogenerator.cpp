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
#include <ored/utilities/dateparsers.hpp>
#include <orea/app/structuredanalyticswarning.hpp>
#include <orea/engine/parmarket.hpp>
#include <qle/termstructures/creditcurve.hpp>
#include <qle/termstructures/intradaypowerpricetermstructure.hpp>
#include <ql/termstructures/volatility/equityfx/blackvoltermstructure.hpp>
#include <ored/utilities/to_string.hpp>
#include <ored/portfolio/structuredconfigurationerror.hpp>
#include <orea/scenario/stressscenariogenerator.hpp>
#include <ored/marketdata/marketdatum.hpp>
#include <ored/utilities/log.hpp>
#include <ql/time/calendars/target.hpp>

using namespace QuantLib;
using namespace QuantExt;
using namespace std;

namespace ore {
namespace analytics {

using CurveShiftData = StressTestScenarioData::CurveShiftData;
using RFKT = RiskFactorKey::KeyType;
using StressTestData = StressTestScenarioData::StressTestData;

namespace {

// `shifts` are a map of shifts where the key is a string giving the risk factor key and the the value is the 
// configured shift data for that key. For example, the risk factor key for a map of discount curve shifts will be a 
// currency code, for a map of equity shifts it will be an equity name, etc. For convenience, instead of a full key, a 
// wildcard can be used in the key to match multiple risk factor keys. This function returns a vector of all the
// wildcard keys in the map of shifts. If there are no wildcard keys, an empty vector is returned.
template<class StressTestShifts>
vector<Wildcard> getWildcardKeys(const map<string, ext::shared_ptr<StressTestShifts>>& shifts) {

    vector<Wildcard> wcs;

    for (auto const& [shiftKey, _] : shifts) {
        Wildcard wc(shiftKey);
        if (wc.hasWildcard())
            wcs.push_back(wc);
    }

    return wcs;
}

// If the map of shifts, `stressTestShifts`, contains any wildcard keys, this function will update the map of shifts
// with the full risk factor key by using the wildcard key to match against the provided base scenario keys. The 
// wildcard entry is removed from the `stressTestShifts` map after the matching has been done.
//
// A simple example is input `stressTestShifts` = { { "*", <ptr_to_shift_data_obj> } } and keyType = DiscountCurve.
// Assume baseScenarioKeys of the form { <DiscountCurve/USD/...>, <DiscountCurve/GBP/...>, ... }
// Then the modified `stressTestShifts` will be:
// { { "USD", <ptr_to_shift_data_obj> }, { "GBP", <ptr_to_shift_data_obj> } }
template<class StressTestShifts>
void updateShiftData(map<string, ext::shared_ptr<StressTestShifts>>& stressTestShifts, RiskFactorKey::KeyType keyType,
    const vector<RiskFactorKey>& baseScenarioKeys) {

    // Get any wildcard keys in stress test shifts map.
    auto wildcardKeys = getWildcardKeys(stressTestShifts);
    if (wildcardKeys.empty())
        return;

    // Perform the matching on the base scenario keys in order to add full keys matching the wildcard pattern.
    for (const auto& bsKey : baseScenarioKeys) {
        if (bsKey.keytype == keyType && stressTestShifts.find(bsKey.name) == stressTestShifts.end()) {
            for (const auto& wildcardKey : wildcardKeys) {
                if (wildcardKey.matches(bsKey.name)) {
                    stressTestShifts[bsKey.name] = stressTestShifts.at(wildcardKey.pattern());
                    break;
                }
            }
        }
    }

    // Remove the wildcard keys now that we have the corresponding full keys.
    for (const auto& key : wildcardKeys)
        stressTestShifts.erase(key.pattern());
}

} // namespace

StressScenarioGenerator::StressScenarioGenerator(const QuantLib::ext::shared_ptr<StressTestScenarioData>& stressData,
                                                 const QuantLib::ext::shared_ptr<Scenario>& baseScenario,
                                                 const QuantLib::ext::shared_ptr<ScenarioSimMarketParameters>& simMarketData,
                                                 const QuantLib::ext::shared_ptr<ScenarioSimMarket>& simMarket,
                                                 const QuantLib::ext::shared_ptr<ScenarioFactory>& stressScenarioFactory,
                                                 const QuantLib::ext::shared_ptr<Scenario>& baseScenarioAbsolute,
                                                 QuantLib::ext::optional<bool> useSpreadedTermStructuresOverride,
                                                 ext::shared_ptr<const ParMarket> parMarket)
    : ShiftScenarioGenerator(baseScenario, simMarketData, simMarket), stressData_(stressData),
      stressScenarioFactory_(stressScenarioFactory),
      baseScenarioAbsolute_(baseScenarioAbsolute == nullptr ? baseScenario : baseScenarioAbsolute),
      parMarket_(std::move(parMarket)) {

    useSpreadedTermStructures_ = useSpreadedTermStructuresOverride ? *useSpreadedTermStructuresOverride
                                                                   : stressData_->useSpreadedTermStructures();

    QL_REQUIRE(stressData_, "StressScenarioGenerator: stressData is null");
    
    generateScenarios();
}

void StressScenarioGenerator::generateScenarios() {

    const auto& stressData = stressData_->data();
    for (Size i = 0; i < stressData.size(); ++i) {
        // Intentional copy to avoid modifying the original stress data when replacing wildcard shifts, if any.
        StressTestData data = stressData.at(i);
        DLOG("Generate stress scenario #" << i << " '" << data.label << "'");
        generateScenario(data);
    }

    // Structured warning for missing risk factors in base scenario
    if (!missingBaseScenarioKeys_.empty()) {
        StructuredAnalyticsWarningMessage{
            "Stress",
            "Risk factor keys missing in base scenario",
            "Skipped stress shifts for risk factor keys that are not in the base scenario.",
            {
                { "numberOfRiskFactors", std::to_string(missingBaseScenarioKeys_.size()) },
                { "riskFactorKeys", to_string(missingBaseScenarioKeys_) },
            }
        }.log();
    }

    DLOG("stress scenario generator: all scenarios generated.");
}

void StressScenarioGenerator::generateScenario(StressTestData& data) {

    // Get date associated with the stress test case.
    Date d = baseScenario_->asof();
    if (const auto* p = std::get_if<Date>(&data.date))
        d = *p;
    else if (const auto* p = std::get_if<Period>(&data.date))
        d += *p;

    // Scenario to be populated.
    auto scenario = stressScenarioFactory_->buildScenario(d, !useSpreadedTermStructures_,
        baseScenario_->isPar(), data.label);

    // Populate the scenario.
    addFxShifts(data, scenario);
    addEquityShifts(data, scenario);
    addCommodityCurveShifts(data, scenario);
    addIntradayPowerCurveShifts(data, scenario);
    addYieldCurveShifts(RFKT::DiscountCurve, data.discountCurveShifts, scenario);
    addYieldCurveShifts(RFKT::IndexCurve, data.indexCurveShifts, scenario);
    addYieldCurveShifts(RFKT::YieldCurve, data.yieldCurveShifts, scenario);
    addFxVolShifts(data, scenario);
    addEquityVolShifts(data, scenario);
    addCommodityVolShifts(data, scenario);
    addSwaptionVolShifts(data, scenario);
    addCapFloorVolShifts(data, scenario);
    addSecuritySpreadShifts(data, scenario);
    addRecoveryRateShifts(data, scenario);
    addSurvivalProbabilityShifts(data, scenario);

    // Add the scenario to the list of scenarios.
    scenarios_.push_back(std::move(scenario));
}

void StressScenarioGenerator::addFxShifts(StressTestData& std, ext::shared_ptr<Scenario>& scenario) {

    if (!simMarketData_->simulateFxSpots())
        return;

    updateShiftData(std.fxShifts, RFKT::FXSpot, baseScenarioAbsolute_->keys());

    for (const auto& [ccyPair, fxShiftDatumPtr] : std.fxShifts) {
        // ccyPair is foreign + domestic
        // For example, USDEUR would imply number of units of EUR (domestic) per unit of USD (foreign).
        string foreign = ccyPair.substr(0, 3);
        string domestic = ccyPair.substr(3);
        RiskFactorKey key(RiskFactorKey::KeyType::FXSpot, ccyPair);

        // If FX scenario is specified using currency pair in scenario, everything is fine. For example, the shifts 
        // in `data` are given as `USDEUR`, `GBPEUR`, etc. and this matches the scenario FX keys i.e. they are also 
        // `USDEUR`, `GBPEUR`, etc.
        // However, want to support the case where the shifts in `data` are specified using the inverse currency pair, 
        // e.g. `USDEUR` is provided in `data` but the scenario FX key is `EURUSD`. In this case, we need to check if 
        // the inverse pair is present in the scenario. We then use `usingInverse` below to apply the shift on 
        // `USDEUR` while keeping the scenario key as `EURUSD`.
        string inversePair = domestic + foreign;
        RiskFactorKey inverseKey(RiskFactorKey::KeyType::FXSpot, inversePair);

        // Check if base scenario contains the FX rate or its inverse.
        if (!baseScenarioAbsolute_->has(key) && !baseScenarioAbsolute_->has(inverseKey)) {
            missingBaseScenarioKeys_.insert(key);
            continue;
        }

        // Is this too strict?
        // - implemented to avoid cases where input cross FX rates are not consistent
        // - Consider an example (baseCcy = EUR) of a GBPUSD FX trade - two separate routes to pricing
        // - (a) call GBPUSD FX rate from sim market
        // - (b) call GBPEUR and EURUSD FX rates, manually join them to obtain GBPUSD
        // - now, if GBPUSD is an explicit risk factor in sim market, consider what happens
        // - if we bump GBPUSD value and leave other FX rates unchanged (for e.g. a sensitivity analysis)
        // - (a) the value of the trade changes
        // - (b) the value of the GBPUSD trade stays the same
        // in light of the above we restrict the universe of FX pairs that we support here for the time being
        string baseCcy = simMarketData_->baseCcy();
        QL_REQUIRE((domestic == baseCcy) || (foreign == baseCcy), "StressScenarioGenerator does not support cross "
            "FX pairs(" << ccyPair << ", but base currency is " << baseCcy << ")");

        // If base scenario contains the inverse pair, we need to update the shifts below.
        bool usingInverse = !baseScenarioAbsolute_->has(key) && baseScenarioAbsolute_->has(inverseKey);

        TLOG("Apply stress scenario to fx " << ccyPair << " (using inverse: " << std::boolalpha << usingInverse << ")");

        // `scenRate` is in the units of the pair in the scenario keys. For example, if `USDEUR` is in the scenario
        // keys, then `scenRate` is in units of EUR per USD.
        Real scenRate = usingInverse ? baseScenarioAbsolute_->get(inverseKey) : baseScenarioAbsolute_->get(key);

        // `baseRate` and `shiftedRate` are in the units of the shift `data`. For example, `USDEUR` could be in the 
        // scenario keys but `USDEUR` or `EURUSD` can be in the shift `data`.
        Real baseRate = usingInverse ? 1 / scenRate : scenRate;
        Real shiftedRate;
        const auto& fxShiftDatum = *fxShiftDatumPtr;
        if (fxShiftDatum.shiftType == ShiftType::EqualTo) {
            QL_REQUIRE(!close(fxShiftDatum.shiftSize, 0.0), "StressScenarioGenerator::addFxShifts: "
                "when using shift type EqualTo, shift size must be non-zero.");
            shiftedRate = fxShiftDatum.shiftSize;
        } else if (fxShiftDatum.shiftType == ShiftType::Relative) {
            shiftedRate = baseRate * (1.0 + fxShiftDatum.shiftSize);
        } else if (fxShiftDatum.shiftType == ShiftType::Absolute) {
            shiftedRate = baseRate + fxShiftDatum.shiftSize;
        } else {
            QL_FAIL("StressScenarioGenerator::addFxShifts: unknown shift type provided.");
        }

        // Switch back to the units of the pair in the scenario keys, if necessary.
        Real scenShiftedRate = usingInverse ? 1 / shiftedRate : shiftedRate;

        // Populate the scenario.
        RiskFactorKey scenKey = usingInverse ? inverseKey : key;
        if (useSpreadedTermStructures_) {
            Real scenOffset = usingInverse ? baseScenario_->get(inverseKey) : baseScenario_->get(key);
            scenario->add(scenKey, scenShiftedRate / scenRate * scenOffset);
        } else {
            scenario->add(scenKey, scenShiftedRate);
        }
    }
    DLOG("FX scenarios done");
}

void StressScenarioGenerator::addEquityShifts(StressTestData& std, ext::shared_ptr<Scenario>& scenario) {

    updateShiftData(std.equityShifts, RFKT::EquitySpot, baseScenarioAbsolute_->keys());

    for(const auto& d : std.equityShifts) {
        string equity = d.first;
        RiskFactorKey key(RiskFactorKey::KeyType::EquitySpot, equity);
        // Check if base scenario contains the Equity rate
        if (!baseScenarioAbsolute_->has(key)) {
            missingBaseScenarioKeys_.insert(key);
            continue;
        }
        TLOG("Apply stress scenario to equity curve " << equity);
        StressTestScenarioData::SpotShiftData data = *d.second;
        ShiftType type = data.shiftType;
        bool relShift = (type == ShiftType::Relative);
        // QL_REQUIRE(type == ShiftType::Relative, "EQ scenario type must be relative");
        Real size = data.shiftSize;
        Real rate = baseScenarioAbsolute_->get(key);
        Real newRate;
        if (type == ShiftType::EqualTo)
            newRate = size;
        else
            newRate = relShift ? rate * (1.0 + size) : (rate + size);
        scenario->add(RiskFactorKey(RiskFactorKey::KeyType::EquitySpot, equity),
                      useSpreadedTermStructures_ ? newRate / rate : newRate);
    }
    DLOG("Equity scenarios done");
}

void StressScenarioGenerator::addCommodityCurveShifts(StressTestData& std, ext::shared_ptr<Scenario>& scenario) {

    if (!simMarketData_->commodityCurveSimulate())
        return;

    updateShiftData(std.commodityCurveShifts, RFKT::CommodityCurve, baseScenarioAbsolute_->keys());

    Date asof = baseScenario_->asof();
    for (const auto& d : std.commodityCurveShifts) {
        string commodity = d.first;

        // Check if base scenario contains the commodity curve
        RiskFactorKey checkKey(RiskFactorKey::KeyType::CommodityCurve, commodity, 0);
        if (!baseScenarioAbsolute_->has(checkKey)) {
            missingBaseScenarioKeys_.insert(checkKey);
            continue;
        }
        TLOG("Apply stress scenario to commodity curve " << commodity);
        std::vector<Period> simMarketTenors;
        if (auto simTenors = std::get_if<std::vector<Period>>(&simMarketData_->commodityCurveTenors(commodity))) {
            simMarketTenors = *simTenors;
        } else if (auto continuationIndices =
                       std::get_if<std::vector<QuantLib::Natural>>(&simMarketData_->commodityCurveTenors(commodity))) {
            auto it = commodityFutureExpiryCalculators_.find(commodity);
            if (it == commodityFutureExpiryCalculators_.end()) {
                auto [newIt, inserted] = commodityFutureExpiryCalculators_.insert(
                    {commodity, commodityFutureExpiryCalculatorFromConvention(commodity)});
                it = newIt;
            }
            simMarketTenors = it->second->tenorsFromContinuationIndices(asof, *continuationIndices, false);
        }


        Size n_ten = simMarketTenors.size();
        // original curves' buffer
        std::vector<Real> basePrices(n_ten);
        std::vector<Real> times(n_ten);
        // buffer for shifted price curves
        std::vector<Real> shiftedPrices(n_ten);

        StressTestScenarioData::CurveShiftData data = *d.second;
        ShiftType shiftType = data.shiftType;
        DayCounter dc = Actual365Fixed();
        if(auto s = simMarket_.lock()) {
            dc = s->commodityPriceCurve(commodity)->dayCounter();
        } else {
            QL_FAIL("Internal error: could not lock simMarket. Contact dev.");
        }

        for (Size j = 0; j < n_ten; ++j) {
            Date d = asof + simMarketTenors[j];
            times[j] = dc.yearFraction(asof, d);
            RiskFactorKey key(RiskFactorKey::KeyType::CommodityCurve, commodity, j);
            basePrices[j] = baseScenarioAbsolute_->get(key);
        }

        std::vector<Period> shiftTenors;
        for (const auto& t : data.shiftTenors) {
            if (auto p = std::get_if<Period>(&t)) {
                shiftTenors.push_back(*p);
            } else {
                QL_FAIL("Unsupported stresstest shift tenor type '" << t << "' for commodity curve '" << commodity
                                                                    << "'");
            }
        }

        QL_REQUIRE(shiftTenors.size() > 0, "Commodity shift tenors not specified");
        std::vector<Real> shifts = data.shifts;
        QL_REQUIRE(shiftTenors.size() == shifts.size(), "shift tenor and shift size vectors do not match");
        std::vector<Time> shiftTimes(shiftTenors.size());
        for (Size j = 0; j < shiftTenors.size(); ++j)
            shiftTimes[j] = dc.yearFraction(asof, asof + shiftTenors[j]);

        // apply price shift at tenor point j
        for (Size j = 0; j < shiftTenors.size(); ++j)
            applyShift(j, shifts[j], true, shiftType, shiftTimes, basePrices, times, shiftedPrices,
                        j == 0 ? true : false);

        // store shifted commodity price curve in the scenario
        for (Size k = 0; k < n_ten; ++k) {
            RiskFactorKey key(RiskFactorKey::KeyType::CommodityCurve, commodity, k);
            if (useSpreadedTermStructures_) {
                scenario->add(key, shiftedPrices[k] - basePrices[k]);
            } else {
                scenario->add(key, shiftedPrices[k]);
            }
        }
    }
    DLOG("Commodity curve stress scenarios done");
}

void StressScenarioGenerator::addIntradayPowerCurveShifts(StressTestData& std, ext::shared_ptr<Scenario>& scenario) {

    if (!simMarketData_->intradayPowerCurveSimulate())
        return;

    updateShiftData(std.intradayPowerCurveShifts, RFKT::IntradayPowerCurve, baseScenarioAbsolute_->keys());

    Date asof = baseScenario_->asof();
    for (const auto& d : std.intradayPowerCurveShifts) {
        string name = d.first;
        TLOG("Apply stress scenario to intraday power curve " << name);

        const Size n_ten = simMarketData_->intradayPowerCurveTenors(name).size();
        std::vector<Real> basePrices(n_ten);
        std::vector<Real> times(n_ten);
        std::vector<Real> shiftedPrices(n_ten);

        StressTestScenarioData::IntradayPowerShiftData data = *d.second;
        ShiftType shiftType = data.shiftType;
        DayCounter dc = Actual365Fixed();
        if (auto s = simMarket_.lock()) {
            dc = s->intradayPowerPriceCurve(name)->dayCounter();
        } else {
            QL_FAIL("Internal error: could not lock simMarket. Contact dev.");
        }

        for (Size j = 0; j < n_ten; ++j) {
            Date date = asof + simMarketData_->intradayPowerCurveTenors(name)[j];
            times[j] = dc.yearFraction(asof, date);
            RiskFactorKey key(RiskFactorKey::KeyType::IntradayPowerCurve, name, j);
            basePrices[j] = baseScenarioAbsolute_->get(key);
        }

        QL_REQUIRE(!data.shiftTenors.empty(), "Intraday power shift tenors not specified");
        std::vector<Real> shifts = data.shifts;
        QL_REQUIRE(data.shiftTenors.size() == shifts.size(), "shift tenor and shift size vectors do not match");
        std::vector<Time> shiftTimes(data.shiftTenors.size());
        for (Size j = 0; j < data.shiftTenors.size(); ++j)
            shiftTimes[j] = dc.yearFraction(asof, asof + data.shiftTenors[j]);

        for (Size j = 0; j < data.shiftTenors.size(); ++j)
            applyShift(j, shifts[j], true, shiftType, shiftTimes, basePrices, times, shiftedPrices,
                       j == 0 ? true : false);

        for (Size k = 0; k < n_ten; ++k) {
            RiskFactorKey key(RiskFactorKey::KeyType::IntradayPowerCurve, name, k);
            if (useSpreadedTermStructures_) {
                scenario->add(key, shiftedPrices[k] - basePrices[k]);
            } else {
                scenario->add(key, shiftedPrices[k]);
            }
        }
    }
    DLOG("Intraday power curve stress scenarios done");
}

void StressScenarioGenerator::addYieldCurveShifts(RiskFactorKey::KeyType rfType,
    map<string, ext::shared_ptr<CurveShiftData>>& curveShifts, ext::shared_ptr<Scenario>& scenario) {

    updateShiftData(curveShifts, rfType, baseScenarioAbsolute_->keys());

    const Date& asof = baseScenario_->asof();
    for (const auto& [rfName, shiftData] : curveShifts) {

        // Check if base scenario contains the risk factor curve.
        if (RiskFactorKey rfKey{ rfType, rfName, 0 }; !baseScenarioAbsolute_->has(rfKey)) {
            missingBaseScenarioKeys_.insert(rfKey);
            continue;
        }

        // If we have a direct par shift configured, delegate to specific method addParYieldCurveShifts.
        if (shiftData->parData) {
            QL_REQUIRE(parMarket_, "The curve shift data for risk factor name " << rfName << " of type " << rfType
                << " has direct par shifts and requires a par market but none is provided.");
            addParYieldCurveShifts(shiftData, rfType, rfName, scenario);
            continue;
        }

        TLOG("Apply stress scenario to " << rfType << " " << rfName);

        // Get the tenors configured in simulation market parameters.
        auto optSimMktTenors = simMarketData_->findYieldCurveTenors(rfName);
        if (!optSimMktTenors) {
            ALOG("Skip scenario generation for risk factor name " << rfName << " of type " << rfType
                << " since there are no tenors configured in simulation market.");
            continue;
        }
        const auto& simMktTenors = optSimMktTenors->get();
        Size numSimMktTenors = simMktTenors.size();

        // Get the curve day counter from simulation market.
        DayCounter simMktDc = getDayCounter(rfType, rfName);

        // Populate the base zero rate curve.
        vector<Real> times(numSimMktTenors);
        vector<Real> zeros(numSimMktTenors);
        for (Size i = 0; i < numSimMktTenors; ++i) {
            times[i] = simMktDc.yearFraction(asof, asof + simMktTenors[i]);
            RiskFactorKey rfKey{ rfType, rfName, i };
            DiscountFactor df = baseScenarioAbsolute_->get(rfKey);
            zeros[i] = -std::log(df) / times[i];
        }

        // Get the shift tenors.
        vector<Period> shiftTenors;
        shiftTenors.reserve(shiftData->shiftTenors.size());
        for (const auto& tenor : shiftData->shiftTenors) {
            if (const auto* period = std::get_if<Period>(&tenor))
                shiftTenors.push_back(*period);
            else
                QL_FAIL("Unsupported stress test shift tenor type for " << rfType << " " << rfName);
        }
        QL_REQUIRE(!shiftTenors.empty(), "Shift tenors not specified for " << rfType << " " << rfName);
        Size numShiftTenors = shiftTenors.size();

        // Get the specified zero shifts and validate.
        // Intentional copy because we may be given fixed discount factors that we need to convert to zero rates below.
        vector<Real> zeroShifts = shiftData->shifts;
        QL_REQUIRE(numShiftTenors == zeroShifts.size(), "Size of shift tenors and shifts do not match for "
            << rfType << " " << rfName);

        // Calculate the times associated with the zero shifts.
        vector<Time> shiftTimes(numShiftTenors);
        for (Size j = 0; j < numShiftTenors; ++j) {
            shiftTimes[j] = simMktDc.yearFraction(asof, asof + shiftTenors[j]);
            // If we are given fixed discount factors, convert them to their zeros.
            if (shiftData->shiftType == ShiftType::EqualTo && !shiftData->shiftingZeros)
                zeroShifts[j] = -std::log(zeroShifts[j]) / shiftTimes[j];
        }

        // Populate the shifted zero rates, `shiftedZeros`, by applying each shift in `zeroShifts`.
        bool up = true;
        vector<Real> shiftedZeros = zeros;
        for (Size j = 0; j < numShiftTenors; ++j)
            applyShift(j, zeroShifts[j], up, shiftData->shiftType, shiftTimes, zeros, times, shiftedZeros, false);

        // Store the shifted discount factors for the yield curve in the scenario.
        for (Size i = 0; i < numSimMktTenors; ++i) {
            RiskFactorKey rfKey{ rfType, rfName, i };
            DiscountFactor shiftedDf = std::exp(-shiftedZeros[i] * times[i]);
            if (useSpreadedTermStructures_) {
                DiscountFactor baseDf = std::exp(-zeros[i] * times[i]);
                scenario->add(rfKey, shiftedDf / baseDf);
            } else {
                scenario->add(rfKey, shiftedDf);
            }
        }
    }

    DLOG("Stress scenarios for " << rfType << " done");
}

void StressScenarioGenerator::addSurvivalProbabilityShifts(StressTestData& std, ext::shared_ptr<Scenario>& scenario) {

    if (!simMarketData_->simulateSurvivalProbabilities())
        return;

    updateShiftData(std.survivalProbabilityShifts, RFKT::SurvivalProbability, baseScenarioAbsolute_->keys());

    Date asof = baseScenario_->asof();
    for(const auto& d : std.survivalProbabilityShifts) {
        string name = d.first;

        // Check if base scenario contains the survival probability curve
        RiskFactorKey checkKey(RiskFactorKey::KeyType::SurvivalProbability, name, 0);
        if (!baseScenarioAbsolute_->has(checkKey)) {
            missingBaseScenarioKeys_.insert(checkKey);
            continue;
        }

        TLOG("Apply stress scenario to " << name);

        Size n_ten = simMarketData_->defaultTenors(name).size();
        // original curves' buffer
        std::vector<Real> zeros(n_ten);
        std::vector<Real> times(n_ten);
        // buffer for shifted zero curves
        std::vector<Real> shiftedZeros(n_ten);

        StressTestScenarioData::CurveShiftData data = *d.second;
        ShiftType shiftType = data.shiftType;
        bool eqShift = shiftType == ShiftType::EqualTo;
        bool givenZeros = data.shiftingZeros;
        //DayCounter dc = parseDayCounter(simMarketData_->defaultCurveDayCounter(name));
        DayCounter dc;
        if(auto s = simMarket_.lock()) {
            dc = s->defaultCurve(name)->curve()->dayCounter();
        } else {
            QL_FAIL("Internal error: could not lock simMarket. Contact dev.");
        }

        for (Size j = 0; j < n_ten; ++j) {
            Date d = asof + simMarketData_->defaultTenors(name)[j];
            times[j] = dc.yearFraction(asof, d);
            RiskFactorKey key(RiskFactorKey::KeyType::SurvivalProbability, name, j);
            Real quote = baseScenarioAbsolute_->get(key);
            zeros[j] = -std::log(quote) / times[j];
        }

        std::vector<Period> shiftTenors;
        for (const auto& t : data.shiftTenors) {
            if (auto p = std::get_if<Period>(&t)) {
                shiftTenors.push_back(*p);
            } else {
                QL_FAIL("Unsupported stresstest shift tenor type '" << t
                    << "' for survival probability curve '" << name << "'");
            }
        }
        QL_REQUIRE(shiftTenors.size() > 0, "Survival Probability shift tenors not specified");
        std::vector<Real> shifts = data.shifts;
        QL_REQUIRE(shiftTenors.size() == shifts.size(), "shift tenor and shift size vectors do not match");
        std::vector<Time> shiftTimes(shiftTenors.size());
        for (Size j = 0; j < shiftTenors.size(); ++j) {
            shiftTimes[j] = dc.yearFraction(asof, asof + shiftTenors[j]);
            if (eqShift && !givenZeros)
                shifts[j] = -std::log(shifts[j]) / shiftTimes[j];
        }
        // apply zero rate shift at tenor point j
        for (Size j = 0; j < shiftTenors.size(); ++j)
            applyShift(j, shifts[j], true, shiftType, shiftTimes, zeros, times, shiftedZeros,
                        j == 0 ? true : false);

        // store shifted discount curve in the scenario
        for (Size k = 0; k < n_ten; ++k) {
            RiskFactorKey key(RiskFactorKey::KeyType::SurvivalProbability, name, k);
            Real shiftedSurvivalProbability = std::exp(-shiftedZeros[k] * times[k]);
            if (useSpreadedTermStructures_) {
                Real survivalProbability = std::exp(-zeros[k] * times[k]);
                scenario->add(key, shiftedSurvivalProbability / survivalProbability);
            } else {
                scenario->add(key, shiftedSurvivalProbability);
            }
        }
    }
    DLOG("Default Curve stress scenarios done");
}

void StressScenarioGenerator::addFxVolShifts(StressTestData& std, ext::shared_ptr<Scenario>& scenario) {

    if (!simMarketData_->simulateFXVols())
        return;

    updateShiftData(std.fxVolShifts, RFKT::FXVolatility, baseScenarioAbsolute_->keys());

    Date asof = baseScenario_->asof();
    for (const auto& d : std.fxVolShifts) {
        string ccypair = d.first;
        if(simMarketData_->fxVolIsSurface(ccypair)){
            StructuredConfigurationErrorMessage("Simulation Market", "Fx Volatility",
                "Stresstest supports only ATM shifts, please update simulation.xml",
                "Skip stresstest for FxVol" + ccypair).log();
            continue;
        }

        // Check if base scenario contains the fx vol surface
        RiskFactorKey checkKey(RiskFactorKey::KeyType::FXVolatility, ccypair, 0);
        if (!baseScenarioAbsolute_->has(checkKey)) {
            missingBaseScenarioKeys_.insert(checkKey);
            continue;
        }

        TLOG("Apply stress scenario to fx vol structure " << ccypair);

        Size n_fxvol_exp = simMarketData_->fxVolExpiries(ccypair).size();

        std::vector<Real> values(n_fxvol_exp);
        std::vector<Real> times(n_fxvol_exp);

        // buffer for shifted zero curves
        std::vector<Real> shiftedValues(n_fxvol_exp);

        StressTestScenarioData::FXVolShiftData data = *d.second;

        //DayCounter dc = parseDayCounter(simMarketData_->fxVolDayCounter(ccypair));
        DayCounter dc;
        if (auto s = simMarket_.lock()) {
            dc = s->fxVol(ccypair)->dayCounter();
        } else {
            QL_FAIL("Internal error: could not lock simMarket. Contact dev.");
        }
        for (Size j = 0; j < n_fxvol_exp; ++j) {
            Date d = asof + simMarketData_->fxVolExpiries(ccypair)[j];

            RiskFactorKey key(RiskFactorKey::KeyType::FXVolatility, ccypair, j);
            values[j] = baseScenarioAbsolute_->get(key);

            times[j] = dc.yearFraction(asof, d);
        }

        ShiftType shiftType = data.shiftType;
        vector<Real> shifts;
        std::vector<Time> shiftTimes;

        if (data.mode == StressTestScenarioData::FXVolShiftData::AtmShiftMode::Explicit) {
            std::vector<Period> shiftTenors = data.shiftExpiries;
            shifts = data.shifts;
            QL_REQUIRE(shiftTenors.size() > 0, "FX vol shift tenors not specified");
            QL_REQUIRE(shiftTenors.size() == shifts.size(), "shift tenor and shift size vectors do not match");

            for (Size j = 0; j < shiftTenors.size(); ++j){
                shiftTimes.push_back(dc.yearFraction(asof, asof + shiftTenors[j]));
            }
        } else if (data.mode == StressTestScenarioData::FXVolShiftData::AtmShiftMode::Weighted) {
            DLOG("FX Vol Stress Scenario with weighted schema")
            QL_REQUIRE(data.weightTenors.size() == data.weights.size(), "Mismatch between weights and weightTenors");
            QL_REQUIRE(data.shiftExpiries.size() == 1, "Weighting schema 'Weighted' requires exactly one tenor");
            QL_REQUIRE(data.shifts.size() == 1, "Weighting schema 'Weighted' requires exactly one shift");
            Period referenceTenor = data.shiftExpiries.front();
            Real referenceShift = data.shifts.front();
            std::vector<Period> shiftTenors = data.weightTenors;
            auto it = std::find(shiftTenors.begin(), shiftTenors.end(), referenceTenor);
            QL_REQUIRE(it != shiftTenors.end(), "Couldnt find reference weight for shift expiry");
            size_t weightPos = std::distance(shiftTenors.begin(), it);
            double referenceWeight = data.weights[weightPos];
            QL_REQUIRE(referenceWeight > 0.0 && !QuantLib::close_enough(referenceWeight, 0.0),
                        "Only strict positive reference weight is allowed");
            const double weightedRefShift = referenceShift / referenceWeight;
            DLOG("Compute shifts from weights")
            DLOG("j,pillar,time,shift")
            for (Size j = 0; j < shiftTenors.size(); ++j) {
                QL_REQUIRE(data.weights[j] >= 0, "only positive weights for weighted stresstest allowed");
                shiftTimes.push_back(dc.yearFraction(asof, asof + shiftTenors[j]));
                shifts.push_back(weightedRefShift * data.weights[j]);
                DLOG(j << "," << shiftTenors[j] << "," << shiftTimes.back() << "," << shifts.back());
            }
        } else if (data.mode == StressTestScenarioData::FXVolShiftData::AtmShiftMode::Unadjusted) {
            QL_REQUIRE(data.shiftExpiries.size() == 1, "Weighting schema 'Unadjusted' requires exactly one tenor");
            QL_REQUIRE(data.shifts.size() == 1, "Weighting schema 'Unadjusted' requires exactly one shift");
            Time expiryTime = dc.yearFraction(asof, asof + data.shiftExpiries.front());
            if (expiryTime >= 1e-6) {
                shiftTimes.push_back(expiryTime - 1e-6);
                shiftTimes.push_back(expiryTime);
                shiftTimes.push_back(expiryTime + 1e-6);
                shifts.push_back(0.0);
                shifts.push_back(data.shifts.front());
                shifts.push_back(0.0);
            } else {
                shiftTimes.push_back(expiryTime);
                shiftTimes.push_back(expiryTime + 1e-6);
                shifts.push_back(data.shifts.front());
                shifts.push_back(0.0);
            }
        }
        DLOG("Apply shift with shiftType " << shiftType);
        // FIXME: Apply same shifts to non-ATM vectors if present
        for (Size j = 0; j < shiftTimes.size(); ++j) {
            // apply shift at tenor point j
            applyShift(j, shifts[j], true, shiftType, shiftTimes, values, times, shiftedValues, j == 0 ? true : false);
        }

        DLOG("Output generated fx vol stress test scenario " << std.label << " " << ccypair);
        DLOG("j,rfkey,tenor,time,value,shiftedvalue,shift");


        for (Size k = 0; k < n_fxvol_exp; ++k) {
            RiskFactorKey key(RiskFactorKey::KeyType::FXVolatility, ccypair, k);
            DLOG(k << "," << key << "," << simMarketData_->fxVolExpiries(ccypair)[k] << "," << times[k] << ","
                   << values[k] << "," << shiftedValues[k] << "," << shiftedValues[k] - values[k]);
            if (useSpreadedTermStructures_) {
                scenario->add(key, shiftedValues[k] - values[k]);
            } else {
                scenario->add(key, shiftedValues[k]);
            }
        }
    }
    DLOG("FX vol scenarios done");
}

void StressScenarioGenerator::addEquityVolShifts(StressTestData& std, ext::shared_ptr<Scenario>& scenario) {

    if (!simMarketData_->simulateEquityVols())
        return;

    updateShiftData(std.equityVolShifts, RFKT::EquityVolatility, baseScenarioAbsolute_->keys());

    Date asof = baseScenario_->asof();
    for(const auto& d : std.equityVolShifts) {
        string equity = d.first;
        // Check if base scenario contains the equity vol surface
        RiskFactorKey checkKey(RiskFactorKey::KeyType::EquityVolatility, equity, 0);
        if (!baseScenarioAbsolute_->has(checkKey)) {
            missingBaseScenarioKeys_.insert(checkKey);
            continue;
        }
        TLOG("Apply stress scenario to equity vol structure " << equity);
        Size n_eqvol_exp = simMarketData_->equityVolExpiries(equity).size();

        std::vector<Real> values(n_eqvol_exp);
        std::vector<Real> times(n_eqvol_exp);

        // buffer for shifted zero curves
        std::vector<Real> shiftedValues(n_eqvol_exp);

        StressTestScenarioData::VolShiftData data = *d.second;

        //DayCounter dc = parseDayCounter(simMarketData_->equityVolDayCounter(equity));
        DayCounter dc;
        if(auto s = simMarket_.lock()) {
            dc = s->equityVol(equity)->dayCounter();
        } else {
            QL_FAIL("Internal error: could not lock simMarket. Contact dev.");
        }
        for (Size j = 0; j < n_eqvol_exp; ++j) {
            Date d = asof + simMarketData_->equityVolExpiries(equity)[j];

            RiskFactorKey key(RiskFactorKey::KeyType::EquityVolatility, equity, j);
            values[j] = baseScenarioAbsolute_->get(key);

            times[j] = dc.yearFraction(asof, d);
        }

        ShiftType shiftType = data.shiftType;
        
        std::vector<Period> shiftTenors = data.shiftExpiries;
        std::vector<Time> shiftTimes(shiftTenors.size());
        vector<Real> shifts = data.shifts;
        QL_REQUIRE(shiftTenors.size() > 0, "Equity vol shift tenors not specified");
        QL_REQUIRE(shiftTenors.size() == shifts.size(), "shift tenor and shift size vectors do not match");

        for (Size j = 0; j < shiftTenors.size(); ++j)
            shiftTimes[j] = dc.yearFraction(asof, asof + shiftTenors[j]);

        // FIXME: Apply same shifts to non-ATM vectors if present
        for (Size j = 0; j < shiftTenors.size(); ++j) {
            // apply shift at tenor point j
            applyShift(j, shifts[j], true, shiftType, shiftTimes, values, times, shiftedValues,
                        j == 0 ? true : false);
        }

        for (Size k = 0; k < n_eqvol_exp; ++k) {
            RiskFactorKey key(RiskFactorKey::KeyType::EquityVolatility, equity, k);
            if (useSpreadedTermStructures_) {
                scenario->add(key, shiftedValues[k] - values[k]);
            } else {
                scenario->add(key, shiftedValues[k]);
            }
        }
    }
    DLOG("Equity vol scenarios done");
}

void StressScenarioGenerator::addCommodityVolShifts(StressTestData& std, ext::shared_ptr<Scenario>& scenario) {

    if (!simMarketData_->commodityVolSimulate())
        return;

    updateShiftData(std.commodityVolShifts, RFKT::CommodityVolatility, baseScenarioAbsolute_->keys());

    Date asof = baseScenario_->asof();
    for (const auto& d : std.commodityVolShifts) {
        string commodity = d.first;
        // Check if base scenario contains the commodity vol surface
        RiskFactorKey checkKey(RiskFactorKey::KeyType::CommodityVolatility, commodity, 0);
        if (!baseScenarioAbsolute_->has(checkKey)) {
            missingBaseScenarioKeys_.insert(checkKey);
            continue;
        }
        TLOG("Apply stress scenario to commodity vol structure " << commodity);
        vector<Period> expiries = simMarketData_->commodityVolExpiries(commodity);
        const vector<Real>& moneyness = simMarketData_->commodityVolMoneyness(commodity);

        // Store base scenario volatilities, strike x expiry
        vector<vector<Real>> baseValues(moneyness.size(), vector<Real>(expiries.size()));
        // Time to each expiry
        vector<Time> times(expiries.size());
        // Store shifted scenario volatilities
        vector<vector<Real>> shiftedValues = baseValues;

        StressTestScenarioData::CommodityVolShiftData data = *d.second;

        DayCounter dc = Actual365Fixed();
        try {
            if (auto s = simMarket_.lock()) {
                dc = s->commodityVolatility(commodity)->dayCounter();
            } else {
                QL_FAIL("Internal error: could not lock simMarket. Contact dev.");
            }
        } catch (const std::exception&) {
            WLOG("Day counter lookup in simulation market failed for commodity vol surface " << commodity
                                                                                             << ", using default A365");
        }
        for (Size j = 0; j < expiries.size(); ++j) {
            Date d = asof + simMarketData_->commodityVolExpiries(commodity)[j];
            times[j] = dc.yearFraction(asof, d);
            for (Size i = 0; i < moneyness.size(); i++) {
                RiskFactorKey key(RiskFactorKey::KeyType::CommodityVolatility, commodity, i * expiries.size() + j);
                baseValues[i][j] = baseScenarioAbsolute_->get(key);
            }
        }

        ShiftType shiftType = data.shiftType;

        std::vector<Period> shiftExpiries = data.shiftExpiries;
        std::vector<Real> shiftMoneyness = data.shiftMoneyness;
        std::vector<Time> shiftTimes(shiftExpiries.size());
        vector<Real> shifts = data.shifts;
        QL_REQUIRE(shiftExpiries.size() > 0, "Commodity vol shift tenors not specified");
        QL_REQUIRE(shiftExpiries.size() == shifts.size(), "shift tenor and shift size vectors do not match");

        for (Size j = 0; j < shiftExpiries.size(); ++j)
            shiftTimes[j] = dc.yearFraction(asof, asof + shiftExpiries[j]);

        for (Size sj = 0; sj < shiftExpiries.size(); ++sj) {
            for (Size si = 0; si < shiftMoneyness.size(); ++si) {
                applyShift(si, sj, shifts[sj], true, shiftType, shiftMoneyness, shiftTimes, moneyness, times,
                    baseValues, shiftedValues, sj == 0 ? true : false);

                Size counter = 0;
                for (Size i = 0; i < moneyness.size(); i++) {
                    for (Size j = 0; j < expiries.size(); ++j) {
                        RiskFactorKey key(RiskFactorKey::KeyType::CommodityVolatility, commodity, counter++);
                        if (useSpreadedTermStructures_) {
                            scenario->add(key, shiftedValues[i][j] - baseValues[i][j]);
                        } else {
                            scenario->add(key, shiftedValues[i][j]);
                        }
                    }
                }
            }
        }
    }
    DLOG("Commodity vol scenarios done");
}

void StressScenarioGenerator::addSwaptionVolShifts(StressTestData& std, ext::shared_ptr<Scenario>& scenario) {

    if (!simMarketData_->simulateSwapVols())
        return;

    updateShiftData(std.swaptionVolShifts, RFKT::SwaptionVolatility, baseScenarioAbsolute_->keys());

    Date asof = baseScenario_->asof();
    for (const auto& d : std.swaptionVolShifts) {
        std::string key = d.first;
        RiskFactorKey checkKey(RiskFactorKey::KeyType::SwaptionVolatility, key, 0);
        if (!baseScenarioAbsolute_->has(checkKey)) {
            missingBaseScenarioKeys_.insert(checkKey);
            continue;
        }
        TLOG("Apply stress scenario to swaption vol structure '" << key << "'");

        Size n_swvol_term = simMarketData_->swapVolTerms(key).size();
        Size n_swvol_exp = simMarketData_->swapVolExpiries(key).size();
        Size n_swvol_strike = simMarketData_->swapVolStrikeSpreads(key).size();

        vector<vector<Real>> volData(n_swvol_exp, vector<Real>(n_swvol_term, 0.0));
        vector<Real> volExpiryTimes(n_swvol_exp, 0.0);
        vector<Real> volTermTimes(n_swvol_term, 0.0);
        vector<vector<Real>> shiftedVolData(n_swvol_exp, vector<Real>(n_swvol_term, 0.0));

        StressTestScenarioData::SwaptionVolShiftData data = *d.second;
        ShiftType shiftType = data.shiftType;
        map<pair<Period, Period>, Real> shifts = data.shifts;

        vector<Real> shiftExpiryTimes(data.shiftExpiries.size(), 0.0);
        vector<Real> shiftTermTimes(data.shiftTerms.size(), 0.0);

        DayCounter dc;
        if(auto s = simMarket_.lock()) {
            dc = s->swaptionVol(key)->dayCounter();
        } else {
            QL_FAIL("Internal error: could not lock simMarket. Contact dev.");
        }

        // cache original vol data
        for (Size j = 0; j < n_swvol_exp; ++j) {
            Date expiry = asof + simMarketData_->swapVolExpiries(key)[j];
            volExpiryTimes[j] = dc.yearFraction(asof, expiry);
        }
        for (Size j = 0; j < n_swvol_term; ++j) {
            Date term = asof + simMarketData_->swapVolTerms(key)[j];
            volTermTimes[j] = dc.yearFraction(asof, term);
        }
        for (Size j = 0; j < n_swvol_exp; ++j) {
            for (Size k = 0; k < n_swvol_term; ++k) {
                Size idx = j * n_swvol_term + k;

                RiskFactorKey rf(RiskFactorKey::KeyType::SwaptionVolatility, key, idx);
                volData[j][k] = baseScenarioAbsolute_->get(rf);
            }
        }

        // cache tenor times
        for (Size j = 0; j < shiftExpiryTimes.size(); ++j)
            shiftExpiryTimes[j] = dc.yearFraction(asof, asof + data.shiftExpiries[j]);
        for (Size j = 0; j < shiftTermTimes.size(); ++j)
            shiftTermTimes[j] = dc.yearFraction(asof, asof + data.shiftTerms[j]);

        // loop over shift expiries and terms
        // FIXME: apply same shifts to all strikes when present
        for (Size j = 0; j < shiftExpiryTimes.size(); ++j) {
            for (Size k = 0; k < shiftTermTimes.size(); ++k) {
                // Size strikeBucket = 0; // FIXME
                Real shift = 0.0;
                pair<Period, Period> key(data.shiftExpiries[j], data.shiftTerms[k]);
                if (shifts.size() == 0)
                    shift = data.parallelShiftSize;
                else {
                    QL_REQUIRE(shifts.find(key) != shifts.end(), "swaption vol shift not found for expiry "
                                                                        << data.shiftExpiries[j] << " and term "
                                                                        << data.shiftTerms[k]);
                    shift = shifts[key];
                }
                applyShift(j, k, shift, true, shiftType, shiftExpiryTimes, shiftTermTimes, volExpiryTimes,
                            volTermTimes, volData, shiftedVolData, j == 0 && k == 0);
            }
        }

        // add shifted vol data to the scenario
        for (Size ii = 0; ii < n_swvol_strike; ++ii) {
            for (Size jj = 0; jj < n_swvol_exp; ++jj) {
                for (Size kk = 0; kk < n_swvol_term; ++kk) {
                    Size idx = jj * n_swvol_term * n_swvol_strike + kk * n_swvol_strike + ii;
                    RiskFactorKey rfkey(RiskFactorKey::KeyType::SwaptionVolatility, key, idx);
                    if (useSpreadedTermStructures_) {
                        scenario->add(rfkey, shiftedVolData[jj][kk] - volData[jj][kk]);
                    } else {
                        scenario->add(rfkey, shiftedVolData[jj][kk]);
                    }
                }
            }
        }
    }
    DLOG("Swaption vol scenarios done");
}

void StressScenarioGenerator::addCapFloorVolShifts(StressTestData& std, ext::shared_ptr<Scenario>& scenario) {

    if (!simMarketData_->simulateCapFloorVols())
        return;

    updateShiftData(std.capVolShifts, RFKT::OptionletVolatility, baseScenarioAbsolute_->keys());

    Date asof = baseScenario_->asof();
    for (const auto& d : std.capVolShifts) {
        std::string key = d.first;
        // Check if base scenario contains the optionlet vol surface
        RiskFactorKey checkKey(RiskFactorKey::KeyType::OptionletVolatility, key, 0);
        if (!baseScenarioAbsolute_->has(checkKey)) {
            missingBaseScenarioKeys_.insert(checkKey);
            continue;
        }
        TLOG("Apply stress scenario to cap/floor vol structure " << key);

        vector<Real> volStrikes = simMarketData_->capFloorVolStrikes(key);
        // Strikes may be empty which indicates that the optionlet structure in the simulation market is an ATM curve
        if (volStrikes.empty()) {
            volStrikes = {0.0};
        }
        Size n_cfvol_strikes = volStrikes.size();

        Size n_cfvol_exp = simMarketData_->capFloorVolExpiries(key).size();
        vector<vector<Real>> volData(n_cfvol_exp, vector<Real>(n_cfvol_strikes, 0.0));
        vector<Real> volExpiryTimes(n_cfvol_exp, 0.0);
        vector<vector<Real>> shiftedVolData(n_cfvol_exp, vector<Real>(n_cfvol_strikes, 0.0));

        StressTestScenarioData::CapFloorVolShiftData data = *d.second;

        ShiftType shiftType = data.shiftType;
        
        vector<Real> shiftExpiryTimes(data.shiftExpiries.size(), 0.0);
        vector<Real> shiftStrikes = data.shiftStrikes.empty() ? volStrikes : data.shiftStrikes;
        
        vector<vector<Real>> shifts;
        for (size_t i = 0; i < data.shiftExpiries.size(); ++i) {
            const auto tenor = data.shiftExpiries[i];
            if (data.shiftStrikes.empty()){
                const double shift = data.shifts[tenor].front();
                shifts.push_back(std::vector<Real>(volStrikes.size(), shift));
            } else{
                shifts.push_back(data.shifts[tenor]);
            }
        }

        // DayCounter dc = parseDayCounter(simMarketData_->capFloorVolDayCounter(key));
        DayCounter dc;
        if (auto s = simMarket_.lock()) {
            dc = s->capFloorVol(key)->dayCounter();
        } else {
            QL_FAIL("Internal error: could not lock simMarket. Contact dev.");
        }

        // cache original vol data
        for (Size j = 0; j < n_cfvol_exp; ++j) {
            Date expiry = asof + simMarketData_->capFloorVolExpiries(key)[j];
            volExpiryTimes[j] = dc.yearFraction(asof, expiry);
        }
        for (Size j = 0; j < n_cfvol_exp; ++j) {
            for (Size k = 0; k < n_cfvol_strikes; ++k) {
                Size idx = j * n_cfvol_strikes + k;
                volData[j][k] =
                    baseScenarioAbsolute_->get(RiskFactorKey(RiskFactorKey::KeyType::OptionletVolatility, key, idx));
            }
        }

        // cache tenor times
        for (Size j = 0; j < shiftExpiryTimes.size(); ++j)
            shiftExpiryTimes[j] = dc.yearFraction(asof, asof + data.shiftExpiries[j]);

        // loop over shift expiries, apply same shifts across all strikes
        
        for (Size j = 0; j < shiftExpiryTimes.size(); ++j) {
            for (Size k = 0; k < shiftStrikes.size(); ++k) {
                applyShift(j, k, shifts[j][k], true, shiftType, shiftExpiryTimes, shiftStrikes, volExpiryTimes, volStrikes,
                           volData, shiftedVolData, j == 0 && k == 0);
            }
        }

        // add shifted vol data to the scenario
        for (Size jj = 0; jj < n_cfvol_exp; ++jj) {
            for (Size kk = 0; kk < n_cfvol_strikes; ++kk) {
                Size idx = jj * n_cfvol_strikes + kk;
                RiskFactorKey rfkey(RiskFactorKey::KeyType::OptionletVolatility, key, idx);
                if (useSpreadedTermStructures_) {
                    scenario->add(rfkey, shiftedVolData[jj][kk] - volData[jj][kk]);
                } else {
                    scenario->add(rfkey, shiftedVolData[jj][kk]);
                }
            }
        }
    }
    DLOG("Optionlet vol scenarios done");
}

void StressScenarioGenerator::addSecuritySpreadShifts(StressTestData& std, ext::shared_ptr<Scenario>& scenario) {

    if (!simMarketData_->securitySpreadsSimulate())
        return;

    updateShiftData(std.securitySpreadShifts, RFKT::SecuritySpread, baseScenarioAbsolute_->keys());

    for(const auto& d : std.securitySpreadShifts) {
        string bond = d.first;
        RiskFactorKey key(RiskFactorKey::KeyType::SecuritySpread, bond);
        // Check if base scenario contains the security spread
        if (!baseScenarioAbsolute_->has(key)) {
            missingBaseScenarioKeys_.insert(key);
            continue;
        }
        TLOG("Apply stress scenario to security spread " << bond);
        StressTestScenarioData::SpotShiftData data = *d.second;
        ShiftType type = data.shiftType;
        bool relShift = (type == ShiftType::Relative);
        Real size = data.shiftSize;
        Real base_spread = baseScenarioAbsolute_->get(key);

        Real newSpread;
        if (type == ShiftType::EqualTo)
            newSpread = size;
        else
            newSpread = relShift ? base_spread * (1.0 + size) : (base_spread + size);
        scenario->add(RiskFactorKey(RiskFactorKey::KeyType::SecuritySpread, bond),
                      useSpreadedTermStructures_ ? newSpread - base_spread : newSpread);
    }
    DLOG("Security spread scenarios done");
}

void StressScenarioGenerator::addRecoveryRateShifts(StressTestData& std, ext::shared_ptr<Scenario>& scenario) {

    if (!simMarketData_->simulateRecoveryRates())
        return;

    updateShiftData(std.recoveryRateShifts, RFKT::RecoveryRate, baseScenarioAbsolute_->keys());

    for(const auto& d : std.recoveryRateShifts) {
        string isin = d.first;
        RiskFactorKey key(RiskFactorKey::KeyType::RecoveryRate, isin);
        // Check if base scenario contains the recovery rate
        if (!baseScenarioAbsolute_->has(key)) {
            missingBaseScenarioKeys_.insert(key);
            continue;
        }
        TLOG("Apply stress scenario to recovery rate " << isin);
        StressTestScenarioData::SpotShiftData data = *d.second;
        ShiftType type = data.shiftType;
        bool relShift = (type == ShiftType::Relative);
        Real size = data.shiftSize;
        Real base_recoveryRate = baseScenarioAbsolute_->get(key);
        Real new_recoveryRate;
        if (type == ShiftType::EqualTo)
            new_recoveryRate = size;
        else
            new_recoveryRate = relShift ? base_recoveryRate * (1.0 + size) : (base_recoveryRate + size);
        scenario->add(RiskFactorKey(RiskFactorKey::KeyType::RecoveryRate, isin),
                      useSpreadedTermStructures_ ? new_recoveryRate - base_recoveryRate
                                                               : new_recoveryRate);
    }
    DLOG("Recovery rate scenarios done");
}

void StressScenarioGenerator::addParYieldCurveShifts(const ext::shared_ptr<CurveShiftData>& shiftData,
    RiskFactorKey::KeyType rfType, const string& rfName, ext::shared_ptr<Scenario>& scenario) {

    // Par market needs to have yield curve data for the risk factor type and name.
    auto optYcdResult = parMarket_->yieldCurveData(rfType, rfName);
    QL_REQUIRE(optYcdResult, "Par market needs to have yield curve data for risk factor key and name pair ("
        << rfType << ", " << rfName << ").");
    const auto& ycData = optYcdResult->data.get();

    // Apply the par shifts to the base par rates and add to the scenario.
    const auto& parShiftData = shiftData->parData;
    bool up = true;
    Size numYcNodes = ycData.nodeInfo.size();
    for (Size i = 0; i < numYcNodes; ++i) {

        // Get the shift type, size and whether we found a valid shift or not.
        // We should always have a valid shift but we check it in any case.
        const string& quoteName = ycData.nodeInfo[i].marketDatum->name();
        auto [shiftType, shiftSize, isValid] = parShiftData->getShift(quoteName);
        QL_REQUIRE(isValid, "No valid shift found for quote " << quoteName << " while processing "
            << rfType << " " << rfName << " for scenario " << scenario->label());

        RiskFactorKey rfKey{ rfType, rfName, i };
        Real baseQuoteValue = baseScenarioAbsolute_->get(rfKey);
        Real shiftedValue = applyShift(baseQuoteValue, up, shiftType, shiftSize);
        scenario->add(rfKey, shiftedValue);
    }

    scenario->setPar(rfType, rfName);
}

} // namespace analytics
} // namespace ore

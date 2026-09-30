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

/*! \file scenario/sensitivityscenariogenerator.hpp
    \brief Sensitivity scenario generation
    \ingroup scenario
*/

#pragma once

#include <orea/scenario/scenariofactory.hpp>
#include <orea/scenario/scenariogenerator.hpp>
#include <orea/scenario/scenariosimmarket.hpp>
#include <orea/scenario/sensitivityscenariodata.hpp>
#include <orea/scenario/shiftscenariogenerator.hpp>
#include <ored/marketdata/market.hpp>

#include <map>
#include <set>

namespace ore {
namespace analytics {

class ParMarket;

using namespace data;

//! Sensitivity Scenario Generator
/*!
  This class builds a vector of sensitivity scenarios based on instructions in SensitivityScenarioData
  and ScenarioSimMarketParameters objects passed.

  The ScenarioSimMarketParameters object determines the scope and structure of a "simulation"
  market (currencies, currency pairs, curve tenor points, vol matrix expiries and terms/strikes etc)
  to which sensitivity scenarios are applied in order to compute their NPV impact.

  The SensitivityScenarioData object determines the structure of shift curves (shift tenor points
  can differ from the simulation market's tenor points), as well as type (relative/absolute) and size
  of shifts applied.

  The generator then produces comprehensive scenarios that can be applied to the simulation market,
  i.e. covering all quotes in the simulation market, possibly filled with "base" scenario values.

  Both UP and DOWN shifts are generated in order to facilitate delta and gamma calculation.

  If theta is enabled, a corresponding date shift scenario is generated.

  The generator currently covers the IR/FX asset class, with shifts for the following term
  structure types:
  - FX spot rates
  - FX ATM volatilities
  - Discount curve zero rates
  - Index curve zero rates
  - Yield curve zero rates
  - Swaption ATM volatility matrices
  - Yield volatility matrices
  - Cap/Floor volatility matrices (by expiry and strike)

  For Credit the generator covers shifts to the following termstructure types:
  - Default curve integrated hazard rates.

  To apply shifts to the integrated hazard rates let:
  - \f$S(t)\f$ be the survival probability at time t
  - \f$\lambda(t)\f$ be the "instantaneous" hazard rate at time t
  - \f$\Lambda(t)\f$ be the averaged hazard rate at time t

  The relationship between these three can be expressed as:
  \f[
    S(t) = e^{-\Lambda(t) t}
  \f]
  \f[
    \Lambda(t) = \frac{ \int_{0}^t  \lambda(t) du}{t}
  \f]

  The survival probability quotes from the scenarioSimMarket default curves are then converted as follows:
  \f[
    \Lambda(t) = - \frac{ ln( S(t) )}{t}
  \f]


  Note:
  - For yield curves, the class generates sensitivities in the Zero rate domain only.
  Conversion into par rate sensitivities has to be implemented as a postprocessor step.
  - Likewise, Cap/Floor volatility sensitivities are computed in the optionlet domain.
  Conversion into par (flat cap/floor) volatility sensis has to be implemented as a
  postprocessor step.

  If sensitivityData_->generateSpreadScenarios() = true spread scenarios will be generated for
  supported risk factor types.

  \ingroup scenario
 */
class SensitivityScenarioGenerator : public ShiftScenarioGenerator {
public:
    //! Constructor
    SensitivityScenarioGenerator(const QuantLib::ext::shared_ptr<SensitivityScenarioData>& sensitivityData,
                                 const QuantLib::ext::shared_ptr<Scenario>& baseScenario,
                                 const QuantLib::ext::shared_ptr<ScenarioSimMarketParameters>& simMarketData,
                                 const QuantLib::ext::shared_ptr<ScenarioSimMarket>& simMarket,
                                 const QuantLib::ext::shared_ptr<ScenarioFactory>& sensiScenarioFactory,
                                 const bool overrideTenors, const std::string& sensitivityTemplate = std::string(),
                                 const bool continueOnError = false,
                                 const QuantLib::ext::shared_ptr<Scenario>& baseScenarioAbsolute = nullptr,
                                 QuantLib::ext::shared_ptr<const ParMarket> parMarket = nullptr);

    /*! Return the map of absolute shift sizes by risk factor key for this generator

        \warning Where there are tenor specific shifts the shift size is only meaningful
                 if the tenors in the sensitivity configuration line up with the tenors in
                 the simulation market configuration. If this is not the case, an absolute
                 shift size of <code>Null<Real>()</code> is added for the given risk factor
                 key
    */
    const std::map<RiskFactorKey, QuantLib::Real>& shiftSizes() const { return shiftSizes_; }

    /* Return the map of (delta) shift schemes */
    const std::map<RiskFactorKey, ShiftScheme>& shiftSchemes() const { return shiftSchemes_; }

    /*! Similarly, reeturn the base values for each risk factor */
    const std::map<RiskFactorKey, QuantLib::Real>& baseValues() const { return baseValues_; }

    Size numScenarios() const { return scenarios_.size(); }

    QuantLib::ext::shared_ptr<Scenario> baseScenarioAbsolute() const { return baseScenarioAbsolute_; }

    //! Return the set of risk factor keys for which par shifts have been generated.
    const std::set<RiskFactorKey>& parRiskFactors() const { return parRiskFactors_; }

private:
    ShiftType getShiftType(const SensitivityScenarioData::ShiftData& data) const;
    Real getShiftSize(const SensitivityScenarioData::ShiftData& data) const;
    ShiftScheme getShiftScheme(const SensitivityScenarioData::ShiftData& data) const;
    bool isScenarioRelevant(bool up, const SensitivityScenarioData::ShiftData& data) const;
    void storeShiftData(const RiskFactorKey& key, const Real rate, const Real newRate);

    void generateScenarios();
    void generateYieldScenarios(QuantExt::RiskFactorKey::KeyType rfType,
        const std::map<std::string, QuantLib::ext::shared_ptr<SensitivityScenarioData::CurveShiftData>>& sensiShiftData,
        const std::vector<std::string>& simMarketNames);
    void generateFxScenarios(bool up);
    void generateEquityScenarios(bool up);
    void generateSwaptionVolScenarios(bool up);
    void generateYieldVolScenarios(bool up);
    void generateFxVolScenarios(bool up);
    void generateEquityVolScenarios(bool up);
    void generateCapFloorVolScenarios(bool up);
    void generateSurvivalProbabilityScenarios(bool up);
    void generateCdsVolScenarios(bool up);
    void generateZeroInflationScenarios(bool up);
    void generateZeroInflationCapFloorVolScenarios(bool up);
    void generateYoYInflationScenarios(bool up);
    void generateYoYInflationCapFloorVolScenarios(bool up);
    void generateBaseCorrelationScenarios(bool up);
    void generateCommodityCurveScenarios(bool up);
    void generateIntradayPowerCurveScenarios(bool up);
    void generateCommodityVolScenarios(bool up);
    void generateSecuritySpreadScenarios(bool up);
    void generateCorrelationScenarios(bool up);
    void generateBondFutureVolScenarios(bool up);

    // common helper for generateSwaptionVolScenarios(), generateYieldVolScenarios()
    void generateGenericYieldVolScenarios(bool up, RiskFactorKey::KeyType rfType);

    ScenarioDescription fxScenarioDescription(string ccypair, bool up, ShiftScheme shiftScheme);
    ScenarioDescription fxVolScenarioDescription(string ccypair, Size expiryBucket, Size strikeBucket, bool up,
                                                 ShiftScheme shiftScheme);
    ScenarioDescription equityScenarioDescription(string equity, bool up, ShiftScheme shiftScheme);
    ScenarioDescription dividendYieldScenarioDescription(string equity, Size bucket, bool up, ShiftScheme shiftScheme);
    ScenarioDescription equityVolScenarioDescription(string equity, Size expiryBucket, Size strikeBucket, bool up,
                                                     ShiftScheme shiftScheme);
    ScenarioDescription swaptionVolScenarioDescription(string ccy, Size expiryBucket, Size termBucket,
                                                       Size strikeBucket, bool up, ShiftScheme shiftScheme);
    ScenarioDescription yieldVolScenarioDescription(string securityId, Size expiryBucket, Size termBucket, bool up,
                                                    ShiftScheme shiftScheme);
    ScenarioDescription capFloorVolScenarioDescription(string ccy, Size expiryBucket, Size strikeBucket, bool up,
                                                       bool isAtm, ShiftScheme shiftScheme);
    ScenarioDescription survivalProbabilityScenarioDescription(string name, Size bucket, bool up,
                                                               ShiftScheme shiftScheme);
    ScenarioDescription CdsVolScenarioDescription(string name, Size expiryBucket, Size strikeBucket, bool up,
                                                  ShiftScheme shiftScheme);
    ScenarioDescription zeroInflationScenarioDescription(string index, Size bucket, bool up, ShiftScheme shiftScheme);
    ScenarioDescription yoyInflationScenarioDescription(string index, Size bucket, bool up, ShiftScheme shiftScheme);
    ScenarioDescription zeroInflationCapFloorVolScenarioDescription(string name, Size expiryBucket, Size strikeBucket,
                                                                    bool up, ShiftScheme shiftScheme);
    ScenarioDescription yoyInflationCapFloorVolScenarioDescription(string name, Size expiryBucket, Size strikeBucket,
                                                                   bool up, ShiftScheme shiftScheme);
    ScenarioDescription baseCorrelationScenarioDescription(string indexName, Size lossLevelBucket, Size termBucket,
                                                           bool up, ShiftScheme shiftScheme);
    ScenarioDescription commodityCurveScenarioDescription(const std::string& commodityName, QuantLib::Size bucket,
                                                          bool up, ShiftScheme shiftScheme);
    ScenarioDescription intradayPowerCurveScenarioDescription(const std::string& curveName, QuantLib::Size bucket,
                                  bool up, ShiftScheme shiftScheme);
    ScenarioDescription commodityVolScenarioDescription(const std::string& commodityName, QuantLib::Size expiryBucket,
                                                        QuantLib::Size strikeBucket, bool up, ShiftScheme shiftScheme);
    ScenarioDescription securitySpreadScenarioDescription(string bond, bool up, ShiftScheme shiftScheme);
    ScenarioDescription correlationScenarioDescription(string pair, Size expiryBucket, Size strikeBucket, bool up,
                                                       ShiftScheme shiftScheme);
    ScenarioDescription bondFutureVolScenarioDescription(const std::string& contractName, QuantLib::Size expiryBucket,
        QuantLib::Size strikeBucket, bool up, ShiftScheme shiftScheme);

    // Scenario generation with direct par yield curve shift data.
    void generateParYieldScenarios(const SensitivityScenarioData::CurveShiftDirectParData& parShiftData,
        QuantExt::RiskFactorKey::KeyType rfType,
        const std::string& rfName);
    void generateParPointwiseYieldScenarios(bool up,
        const SensitivityScenarioData::CurveShiftDirectParData& parShiftData,
        QuantExt::RiskFactorKey::KeyType rfType,
        const std::string& rfName,
        const std::vector<std::string>& quoteNames,
        const std::vector<QuantLib::Real>& baseQuoteValues);
    void generateParGroupedYieldScenarios(bool up,
        const SensitivityScenarioData::CurveShiftDirectParData& parShiftData,
        QuantExt::RiskFactorKey::KeyType rfType,
        const std::string& rfName,
        const std::vector<std::string>& quoteNames,
        const std::vector<QuantLib::Real>& baseQuoteValues);
    void generateParGriddedYieldScenarios(bool generateUp,
        bool generateDown,
        const SensitivityScenarioData::CurveShiftDirectParData& parShiftData,
        QuantExt::RiskFactorKey::KeyType rfType,
        const std::string& rfName,
        const std::vector<std::string>& quoteNames,
        const std::vector<QuantLib::Real>& baseQuoteValues,
        const std::vector<QuantLib::Time>& baseTimes);

    // Get day counter from simulation market for the given risk factor key and name.
    QuantLib::DayCounter getDayCounter(QuantExt::RiskFactorKey::KeyType rfType, const std::string& rfName) const;

    // Get effective yield curve shift tenors.
    std::vector<QuantLib::Period> getYieldShiftTenors(const SensitivityScenarioData::CurveShiftData& curveShiftData,
        QuantExt::RiskFactorKey::KeyType rfType, const std::string& rfName,
        const std::vector<QuantLib::Period>& simMarketTenors) const;

    void checkSimVsSensiYieldCurveConsistency() const;

    QuantLib::ext::shared_ptr<SensitivityScenarioData> sensitivityData_;
    QuantLib::ext::shared_ptr<ScenarioFactory> sensiScenarioFactory_;
    std::string sensitivityTemplate_;
    const bool overrideTenors_, continueOnError_;

    //! Holds the shift sizes for each risk factor key
    std::map<RiskFactorKey, QuantLib::Real> shiftSizes_;
    //! Holds the delta shift schemes for each risk factor key
    std::map<RiskFactorKey, ShiftScheme> shiftSchemes_;
    //! Holds the base values for each risk factor key
    std::map<RiskFactorKey, QuantLib::Real> baseValues_;

    QuantLib::ext::shared_ptr<Scenario> baseScenarioAbsolute_;

    //! Provides information on par quotes if direct par quotes are configured.
    QuantLib::ext::shared_ptr<const ParMarket> parMarket_;

    //! Holds the set of risk factor keys for which par shifts have been generated.
    std::set<RiskFactorKey> parRiskFactors_;

    //! Track settlement decisions that have already been logged across up/down generation.
    std::set<std::pair<std::string, QuantLib::Date>> settledCommodityBuckets_;
    //! Avoid repeating warnings when a commodity index cannot be resolved.
    std::set<std::string> unresolvedCommodityIndexWarnings_;
};
} // namespace analytics
} // namespace ore

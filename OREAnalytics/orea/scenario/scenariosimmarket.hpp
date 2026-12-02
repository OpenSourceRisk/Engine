/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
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

/*! \file scenario/scenariosimmarket.hpp
    \brief A Market class that can be updated by Scenarios
    \ingroup scenario
*/

#pragma once

#include <orea/engine/parmarket.hpp>
#include <orea/scenario/scenario.hpp>
#include <orea/scenario/scenariogenerator.hpp>
#include <orea/scenario/scenariosimmarketparameters.hpp>
#include <orea/simulation/simmarket.hpp>

#include <ored/configuration/conventions.hpp>
#include <ored/configuration/curveconfigurations.hpp>
#include <ored/configuration/iborfallbackconfig.hpp>

#include <qle/termstructures/proxyoptionletvolatility.hpp>
#include <qle/termstructures/proxyswaptionvolatility.hpp>
#include <qle/utilities/scenarioinformation.hpp>

#include <ql/termstructures/volatility/swaption/swaptionvolcube.hpp>

#include <map>
#include <set>
#include <string>

namespace ore {
namespace analytics {

/*!
 * A scenario filter can exclude certain key from updating the scenario.
 * Override this class to provide custom filtering. By default, all keys are allowed.
 */
class ScenarioFilter {
public:
    ScenarioFilter() {}
    virtual ~ScenarioFilter() {}

    //! Allow this key to be updated
    virtual bool allow(const RiskFactorKey& key) const { return true; }
};

/*!
 * Simulation Market updated with discrete scenarios
 * 
 * If useSpreadedTermStructures is true, spreaded term structures over the initMarket for supported risk factors will
 * be generated. This is used by the SensitivityScenarioGenerator.
 * 
 * If cacheSimData is true, the scenario application is optimised. This requires that all scenarios are SimpleScenario
 * instances with identical key structure in their data.
 *
 * If allowPartialScenarios is true, the check that all simData_ is touched by a scenario is disabled.
 * 
 * A `parMarket` can be supplied to provide par quotes and curves that depend on them. If `parMarket` is provided and 
 * it has a curve for a given risk factor type and name, the par quotes and par curve are used in ScenarioSimMarket.
 */
class ScenarioSimMarket : public analytics::SimMarket {
public:
    //! Constructor
    explicit ScenarioSimMarket(const bool handlePseudoCurrencies);

    ScenarioSimMarket(const QuantLib::ext::shared_ptr<Market>& initMarket,
        const QuantLib::ext::shared_ptr<ScenarioSimMarketParameters>& parameters,
        const std::string& configuration = Market::defaultConfiguration,
        const ore::data::CurveConfigurations& curveConfigs = ore::data::CurveConfigurations(),
        const ore::data::TodaysMarketParameters& todaysMarketParams = ore::data::TodaysMarketParameters(),
        const bool continueOnError = false,
        const bool useSpreadedTermStructures = false,
        const bool cacheSimData = false,
        const bool allowPartialScenarios = false,
        const QuantLib::ext::shared_ptr<IborFallbackConfig>& iborFallbackConfig =
            QuantLib::ext::make_shared<IborFallbackConfig>(IborFallbackConfig::defaultConfig()),
        const bool handlePseudoCurrencies = true,
        const QuantLib::ext::shared_ptr<Scenario>& offSetScenario = nullptr,
        const QuantLib::ext::shared_ptr<const ParMarket>& parMarket = nullptr);

    //! Set scenario generator
    virtual QuantLib::ext::shared_ptr<ScenarioGenerator>& scenarioGenerator() { return scenarioGenerator_; }
    //! Get scenario generator
    virtual const QuantLib::ext::shared_ptr<ScenarioGenerator>& scenarioGenerator() const { return scenarioGenerator_; }

    //! Set aggregation data
    virtual QuantLib::ext::shared_ptr<AggregationScenarioData>& aggregationScenarioData() { return asd_; }
    //! Get aggregation data
    virtual const QuantLib::ext::shared_ptr<AggregationScenarioData>& aggregationScenarioData() const { return asd_; }

    //! Set scenarioFilter
    virtual QuantLib::ext::shared_ptr<ScenarioFilter>& filter() { return filter_; }
    //! Get scenarioFilter
    virtual const QuantLib::ext::shared_ptr<ScenarioFilter>& filter() const { return filter_; }

    //! Update
    void preUpdate() override;
    void updateDate(const Date&) override;
    Date loadNextScenario(const Date&) override;
    void applyLoadedScenario() override;
    void postUpdate() override;
    void updateAsd() override;

    //! Reset sim market to initial state
    virtual void reset() override;

    /*! Scenario representing the initial state of the market. If useSpreadedTermStructures = false, this scenario
      contains absolute values for all risk factor keys. If useSpreadedTermStructures = true, this scenario contains
      spread values for all risk factor keys which support spreaded term structures and absolute values for the other
      risk factor keys. The spread values will typically be zero (e.g. for vol risk factors) or 1 (e.g. for rate curve
      risk factors, since we use discount factors there). */
    virtual QuantLib::ext::shared_ptr<Scenario> baseScenario() const { return baseScenario_; }

    /*! Scenario representing the initial state of the market. This scenario contains absolute values for all risk factor
      types, no matter whether useSpreadedTermStructures is true or false. */
    virtual QuantLib::ext::shared_ptr<Scenario> baseScenarioAbsolute() const { return baseScenarioAbsolute_; }

    /*! Get offset scenario, or nullptr if none was set */
    QuantLib::ext::shared_ptr<Scenario> offsetScenario() const { return offsetScenario_; }

    /*! Return true if this instance uses spreaded term structures */
    bool useSpreadedTermStructures() const { return useSpreadedTermStructures_; }

    //! is risk factor key simulated by this sim market instance?
    virtual bool isSimulated(const RiskFactorKey::KeyType& factor) const;

    //! apply scenario, update numeraire and label of current scenario
    void applyScenario(const QuantLib::ext::shared_ptr<Scenario>& scenario);

protected:

    void writeSimData(std::map<RiskFactorKey, QuantLib::ext::shared_ptr<SimpleQuote>>& simDataTmp,
        std::map<RiskFactorKey, Real>& absoluteSimDataTmp, const RiskFactorKey::KeyType keyType,
        const std::string& name, const std::vector<std::vector<Real>>& coordinates);

    QuantLib::Handle<QuantLib::YieldTermStructure> getYieldCurve(const std::string& key) const;

    void applyCurveAlgebra();
    void applyCurveAlgebraSpreadedYieldCurve(const ScenarioSimMarketParameters::CurveAlgebraData::Curve& a);
    void applyCurveAlgebraCommodityPriceCurve(const ScenarioSimMarketParameters::CurveAlgebraData::Curve& a);
    void applyCurveAlgebraIntradayPowerPriceCurve(const ScenarioSimMarketParameters::CurveAlgebraData::Curve& a);

    /*! Given a yield curve spec ID, \p yieldSpecId, return the corresponding yield term structure
        from the \p market. If \p market is `nullptr`, then the yield term structure is taken from
        this ScenarioSimMarket instance.
    */
    QuantLib::Handle<QuantLib::YieldTermStructure> getYieldCurve(const std::string& yieldSpecId,
        const ore::data::TodaysMarketParameters& todaysMarketParams, const std::string& configuration,
        const QuantLib::ext::shared_ptr<ore::data::Market>& market = nullptr) const;

    //! Add a single swap index to the market
    void addSwapIndexToSsm(const std::string& indexName);

    //! Helper method used in updateAsd()
    void setAsd(Size cacheCounter);

    QuantLib::ext::shared_ptr<ScenarioSimMarketParameters> parameters_;
    QuantLib::ext::shared_ptr<ScenarioGenerator> scenarioGenerator_;
    QuantLib::ext::shared_ptr<AggregationScenarioData> asd_;
    QuantLib::ext::shared_ptr<ScenarioFilter> filter_;

    std::map<RiskFactorKey, QuantLib::ext::shared_ptr<SimpleQuote>> simData_;
    QuantLib::ext::shared_ptr<Scenario> baseScenario_;
    QuantLib::ext::shared_ptr<Scenario> baseScenarioAbsolute_;

    std::vector<QuantLib::ext::shared_ptr<SimpleQuote>> cachedSimData_;
    std::vector<bool> cachedSimDataActive_;
    std::size_t cachedSimDataKeysHash_ = 0;

    std::set<RiskFactorKey::KeyType> nonSimulatedFactors_;

    // if generate spread scenario values for keys, we store the absolute values in this map
    // so that we can set up the base scenario with absolute values
    bool useSpreadedTermStructures_;
    std::map<RiskFactorKey, Real> absoluteSimData_;

    // hold meta data for the scenarios stored in simData_, absoluteSimData_
    using CoordinateData = std::tuple<RiskFactorKey::KeyType, std::string, std::vector<std::vector<Real>>>;
    std::set<CoordinateData> coordinatesData_;

    bool cacheSimData_;
    bool allowPartialScenarios_;
    QuantLib::ext::shared_ptr<IborFallbackConfig> iborFallbackConfig_;

    // for delta scenario application
    std::set<ore::analytics::RiskFactorKey> diffToBaseKeys_;

    mutable QuantLib::ext::shared_ptr<Scenario> currentScenario_;
    mutable QuantLib::ext::shared_ptr<Scenario> loadedScenario_;
    QuantLib::ext::shared_ptr<Scenario> offsetScenario_;
    QuantLib::ext::shared_ptr<QuantExt::ScenarioInformationSetter> scenarioInformationSetter_;

    // cache for asd writing
    bool cachingAsd_ = true;
    Date firstAsdDate_;
    Size asdCacheCounter_ = 0;
    struct AsdCacheData {
        using RawData = std::vector<vector<vector<double>>*>;
        std::vector<ext::shared_ptr<Index>> indices;
        std::vector<std::vector<Date>> indexFixingDates;
        std::vector<Handle<Quote>> fxSpots;
        std::vector<RiskFactorKey> creditStateKeys;
        std::vector<RiskFactorKey> survWeightKeys;
        std::vector<RiskFactorKey> rrKeys;
        std::vector<RawData> indexRawData;
        std::vector<RawData> fxSpotRawData;
        std::vector<RawData> creditStateRawData;
        std::vector<RawData> survWeightRawData;
        std::vector<RawData> rrRawData;
    };
    AsdCacheData asdCache_;

private:

    // Maintain a set of risk factor keys (with index 0) indicating the risk factor type, name pairs that have par 
    // rates in their market structures.
    std::set<RiskFactorKey> parRiskFactors_;

    // Validate the SSM parameters.
    void validateParameters() const;

    // A private struct to pass parameters from the ctor to helper methods.
    struct BuildContext {
        const QuantLib::ext::shared_ptr<ore::data::Market>& initMarket;
        const std::string& configuration;
        const ore::data::CurveConfigurations& curveConfigs;
        const ore::data::TodaysMarketParameters& todaysMarketParams;
        const QuantLib::ext::shared_ptr<const ParMarket>& parMarket;
        bool continueOnError;
    };

    // For each risk factor specified in the simulation market parameters, create the relevant SSM market structure and 
    // populate the SSM quote containers. The work for each risk factor is dispatched to the relevant market structure 
    // creation method below.
    void createMarketStructures(const BuildContext& bc);

    // Main market object creation methods.
    void createFxSpot(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc,
        std::map<std::string, QuantLib::Handle<QuantLib::Quote>>& outFxQuotes);
    void createYieldCurve(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createIndexCurve(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createEquitySpot(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createEquityIndex(const std::string& name, bool simulate, bool& simDataWritten, const BuildContext& bc);
    void createSecuritySpread(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        const BuildContext& bc);
    void createRecoveryRate(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createSecurityConversionFactor(const std::string& name, const BuildContext& bc);
    void createSecurityPrice(const std::string& name, const BuildContext& bc);
    void createSwaptionVol(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc, bool& gotException);
    void createYieldVol(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createOptionletVol(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createSurvivalProbability(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createCdsVol(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createFxVol(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createEquityVol(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createBaseCorrelation(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createCpiIndex(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createZeroInflationCurve(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createZeroInflationCapFloorVol(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name,
        bool simulate, bool& simDataWritten, const BuildContext& bc);
    void createYoyInflationCurve(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createYoyInflationCapFloorVol(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name,
        bool simulate, bool& simDataWritten, const BuildContext& bc);
    void createCommodityCurve(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createCommodityVol(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createBondFutureVol(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createCorrelation(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createCpr(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);
    void createIntradayPowerCurve(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simulate,
        bool& simDataWritten, const BuildContext& bc);

    // Helpers for yield curve creation.
    QuantLib::Handle<QuantLib::YieldTermStructure> createYts(const std::string& name,
        QuantExt::RiskFactorKey::KeyType rfKeyType, bool simulate, bool& simDataWritten,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& initYts, const QuantLib::Calendar& ytsCal,
        const std::vector<QuantLib::Period>& tenors);

    QuantLib::Handle<QuantLib::YieldTermStructure> createParYts(const std::string& name,
        QuantExt::RiskFactorKey::KeyType rfKeyType, bool simulate, bool& simDataWritten,
        const ParMarket::YieldCurveDataResult& ycdResult);

    // Helpers for creating swaption and yield volatilities.
    struct SwaptionVolBuildContext {
        bool& gotException;
        const QuantLib::Handle<QuantLib::SwaptionVolatilityStructure>& initSvsh;
        const QuantLib::ext::shared_ptr<QuantLib::SwaptionVolatilityCube>& initCube;
        const QuantLib::ext::shared_ptr<QuantExt::ProxySwaptionVolatility>& initProxy;
        const std::string& swapIndexBase;
        const std::string& shortSwapIndexBase;
        const std::vector<QuantLib::Period>& optionTenors;
        const std::vector<QuantLib::Period>& underlyingTenors;
        const std::vector<QuantLib::Real>& strikeSpreads;
        bool cubeConfigured;
        QuantLib::Size atmStrikeSpreadIdx;
        bool simulateAtmOnly;
        bool initIsAtmOrConstant;
        const std::string& decayMode;
        QuantExt::Stickyness stickyness;
    };
    QuantLib::ext::shared_ptr<SwaptionVolatilityStructure> createNonSimYieldSwaptionVol(const std::string& name,
        const QuantLib::Handle<QuantLib::SwaptionVolatilityStructure>& initSvsh, const std::string& decayMode,
        bool cubeConfigured, bool initIsAtmOrConstant);
    QuantLib::ext::shared_ptr<QuantLib::SwapIndex> getSsmSwapIndex(const std::string& swapIndexName,
        QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simDataWritten,
        const std::string& configuration, bool& gotException);
    std::pair<QuantLib::ext::shared_ptr<QuantLib::SwapIndex>, QuantLib::ext::shared_ptr<QuantLib::SwapIndex>>
    getSsmSwapIndices(const std::string& swapIndexBase, const std::string& shortSwapIndexBase,
        QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool simDataWritten,
        const std::string& configuration, bool& gotException);
    QuantLib::ext::shared_ptr<SwaptionVolatilityStructure> createSwaptionVol(QuantExt::RiskFactorKey::KeyType rfKeyType,
        const std::string& name, bool& simDataWritten, const BuildContext& bc, const SwaptionVolBuildContext& ctx);
    QuantLib::ext::shared_ptr<SwaptionVolatilityStructure> createSwaptionVolSabr(
        QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten,
        const BuildContext& bc, const SwaptionVolBuildContext& ctx);

    // Helpers for creating optionlet volatilities.
    struct CapFloorConventions {
        QuantLib::Natural settleDays = 0;
        bool isOis = false;
        QuantLib::Calendar indexCalendar;
        QuantLib::Size onSettlementDays = 0;
    };
    CapFloorConventions getCapFloorConventions(const std::string& name,
        const ore::data::CurveConfigurations& curveConfigs,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& index) const;
    std::vector<QuantLib::Date> getOptionDates(const std::vector<QuantLib::Period>& optionTenors,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& index, const CapFloorConventions& conv,
        const QuantLib::ext::shared_ptr<QuantLib::OptionletVolatilityStructure>& baseOvs,
        const QuantLib::Period& rateCompPeriod, const std::string& name) const;
    std::vector<QuantLib::Rate> getAtmStrikes(const std::vector<QuantLib::Period>& optionTenors,
        const std::vector<QuantLib::Date>& optionDates, const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& index,
        const CapFloorConventions& conv, const QuantLib::Period& rateCompPeriod, const std::string& name,
        const std::string& configuration, const QuantLib::ext::shared_ptr<ore::data::Market>& initMarket) const;
    std::vector<QuantLib::Real> getProxyAdjustments(const std::vector<QuantLib::Period>& optionTenors,
        const std::vector<QuantLib::Date>& optionDates,
        const QuantLib::ext::shared_ptr<QuantExt::ProxyOptionletVolatility>& proxy) const;
    QuantLib::Handle<QuantLib::OptionletVolatilityStructure> createOptionletVolStrikes(
        QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten,
        const BuildContext& bc, const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& index,
        const QuantLib::Handle<QuantLib::OptionletVolatilityStructure>& baseOvs,
        const QuantLib::Period& rateCompPeriod, QuantExt::Stickyness stickyness);
    QuantLib::Handle<QuantLib::OptionletVolatilityStructure> createOptionletVolSabr(
        QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten,
        const BuildContext& bc, const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& index,
        const QuantLib::Handle<QuantLib::OptionletVolatilityStructure>& baseOvs, const QuantLib::Period& rateCompPeriod,
        const QuantLib::ext::shared_ptr<QuantExt::ProxyOptionletVolatility>& proxy);

    // Helpers for creating FX volatility surface or curve variants.
    struct FxVolBuildContext {
        const QuantLib::Handle<QuantLib::BlackVolTermStructure>& initFxvh;
        const QuantLib::Handle<QuantLib::Quote>& spot;
        const QuantLib::Handle<QuantLib::YieldTermStructure>& initForTsh;
        const QuantLib::Handle<QuantLib::YieldTermStructure>& initDomTsh;
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ssmForTsh;
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ssmDomTsh;
        const std::vector<QuantLib::Time>& expiryTimes;
        const std::vector<QuantLib::Date>& expiryDates;
        QuantExt::Stickyness stickyness;
    };
    QuantLib::ext::shared_ptr<BlackVolTermStructure> createFxVolMoneyness(const FxVolBuildContext& ctx,
        QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten);
    QuantLib::ext::shared_ptr<BlackVolTermStructure> createFxVolStdDevs(const FxVolBuildContext& ctx,
        QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten);
    QuantLib::ext::shared_ptr<BlackVolTermStructure> createFxVolCurve(const FxVolBuildContext& ctx,
        QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten);

    // Helpers for creating equity volatility surface or curve variants.
    struct EquityVolBuildContext {
        const QuantLib::Handle<QuantLib::BlackVolTermStructure>& initEqvh;
        const QuantLib::Handle<QuantExt::EquityIndex2>& ssmEqIndexh;
        const QuantLib::Handle<QuantLib::YieldTermStructure>& initDividendTsh;
        const QuantLib::Handle<QuantLib::YieldTermStructure>& initForecastTsh;
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ssmDividendTsh;
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ssmForecastTsh;
        const std::vector<QuantLib::Time>& expiryTimes;
        const std::vector<QuantLib::Date>& expiryDates;
        QuantExt::Stickyness stickyness;
        const QuantLib::Calendar& cal;
        const QuantLib::DayCounter& dc;
    };
    QuantLib::ext::shared_ptr<BlackVolTermStructure> createEquityVolMoneyness(const EquityVolBuildContext& ctx,
        QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten);
    QuantLib::ext::shared_ptr<BlackVolTermStructure> createEquityVolStdDevs(const EquityVolBuildContext& ctx,
        QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten);
    QuantLib::ext::shared_ptr<BlackVolTermStructure> createEquityVolCurve(const EquityVolBuildContext& ctx,
        QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten);

    // Helpers for creating commodity volatility surface or curve variants.
    struct CommVolBuildContext {
        const QuantLib::ext::shared_ptr<ore::data::Market>& initMarket;
        const QuantLib::Handle<QuantLib::BlackVolTermStructure>& initCommVolh;
        const QuantLib::ext::shared_ptr<QuantExt::PriceTermStructure>& initPts;
        const QuantLib::ext::shared_ptr<QuantExt::PriceTermStructure>& ssmPts;
        const std::vector<QuantLib::Real>& moneynessLevels;
        const std::vector<QuantLib::Time>& expiryTimes;
        const std::vector<QuantLib::Date>& expiryDates;
        const std::vector<QuantLib::Real>& forwards;
        const std::string& configuration;
        const QuantLib::DayCounter& dc;
    };
    QuantLib::ext::shared_ptr<BlackVolTermStructure> createCommodityVolMoneyness(const CommVolBuildContext& ctx,
        QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten);
    QuantLib::ext::shared_ptr<BlackVolTermStructure> createCommodityVolCurve(const CommVolBuildContext& ctx,
        QuantExt::RiskFactorKey::KeyType rfKeyType, const std::string& name, bool& simDataWritten);

    // Helpers to find coordinates given a risk factor key type and an ID.
    const std::vector<std::vector<QuantLib::Real>>& findCoordinates(QuantExt::RiskFactorKey::KeyType rfKeyType,
        const std::string& rfName) const;
    const std::vector<QuantLib::Real>& find1DCoordinates(QuantExt::RiskFactorKey::KeyType rfKeyType,
        const std::string& rfName) const;

    // Make a copy of a base scenario sim market yield curve not connected to the associated quotes.
    QuantLib::Handle<QuantLib::YieldTermStructure> copyYieldCurve(const std::string& curveId,
        QuantExt::RiskFactorKey::KeyType rfKeyType,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& initMktYts,
        const QuantLib::Calendar& calendar = {}) const;

    // If an offset scenario was provided, apply it.
    void applyOffsetScenario();

    // Build base scenario(s) (absolute and relative) when all structures and quotes have been populated.
    void buildBaseScenario(const QuantLib::ext::shared_ptr<ore::data::Market>& initMarket);

    // Link any par curves to their associated SSM FX quotes.
    void linkParCurvesToFx(const BuildContext& bc);
    void linkParCurvesToFx(QuantExt::RiskFactorKey::KeyType rfKeyType, const std::set<std::string>& rfNames,
        const BuildContext& bc);
};

} // namespace analytics
} // namespace ore

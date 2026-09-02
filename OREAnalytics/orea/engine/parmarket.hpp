/*
 Copyright (C) 2026 AcadiaSoft Inc.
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

/*!
 * \file orea/engine/parmarket.hpp
 * \brief Create a market of curves and par instruments from an existing market
 */

#pragma once

#include <qle/termstructures/scenario.hpp>

#include <ql/currency.hpp>
#include <ql/handle.hpp>
#include <ql/optional.hpp>
#include <ql/shared_ptr.hpp>
#include <ql/termstructures/bootstraphelper.hpp>
#include <ql/time/calendar.hpp>

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace QuantLib {
class IborIndex;
class OvernightIndex;
class YieldTermStructure;
}

namespace ore::data {
class CrossCcyBasisSwapConvention;
class CrossCcyFixFloatSwapConvention;
class CrossCcyYieldCurveSegment;
class CurveConfigurations;
class FXConvention;
class FXForwardQuote;
class FXSpotQuote;
class InMemoryLoader;
class MarketDatum;
class TodaysMarket;
class YieldCurve;
class YieldCurveConfig;
class YieldCurveSegment;
class YieldCurveSpec;
}

namespace ore {
namespace analytics {

class SensitivityScenarioData;

class ParMarket {
public:
    //! Key used when defining curves to generate in ParMarket.
    struct CurveSetupKey {
        //! Risk factor type.
        QuantExt::RiskFactorKey::KeyType type;
        //! Risk factor name.
        std::string name;
        //! Curve Id in curve configuration.
        std::string curveId;
        auto operator<=>(const CurveSetupKey&) const = default;
    };

    //! Constructor taking a set of curve set up keys.
    ParMarket(QuantLib::ext::shared_ptr<ore::data::TodaysMarket> baseMarket,
        QuantLib::ext::shared_ptr<ore::data::CurveConfigurations> curveConfigs,
        const std::set<CurveSetupKey>& curveSetupKeys);

    //! Constructor taking a sensitivity configuration.
    ParMarket(QuantLib::ext::shared_ptr<ore::data::TodaysMarket> baseMarket,
        QuantLib::ext::shared_ptr<ore::data::CurveConfigurations> curveConfigs,
        const SensitivityScenarioData& sensiConfig);

    //! Structure containing information on a yield curve node or pillar.
    struct YieldCurveNodeInfo {
        QuantLib::Time mainPillarTime;
        QuantLib::ext::shared_ptr<ore::data::MarketDatum> marketDatum;
    };

    //! Container for storing yield curve data in the ParMarket.
    struct YieldCurveData {
        //! The underlying QuantLib yield term structure handle.
        QuantLib::Handle<QuantLib::YieldTermStructure> ytsh;
        //! The pillar times and market data quotes used to build the QuantLib yield term structure handle.
        std::vector<YieldCurveNodeInfo> nodeInfo;
    };

    //! Return yield curve data for given risk factor type and name, if it exists.
    QuantLib::ext::optional<std::reference_wrapper<const YieldCurveData>> yieldCurveData(
        QuantExt::RiskFactorKey::KeyType type, const std::string& name) const;

private:
    QuantLib::ext::shared_ptr<ore::data::TodaysMarket> baseMarket_;
    QuantLib::ext::shared_ptr<ore::data::CurveConfigurations> curveConfigs_;

    // Helper to allow for delegating constructor.
    static std::set<CurveSetupKey> makeCurveSetupKeys(const SensitivityScenarioData& sensiConfig);

    // Key used to map from risk factor type and name, which is how ParMarket will be queried, to a curve spec name, 
    // which is how ParMarket stores its curves and data internally.
    struct CurveKey {
        // Risk factor type.
        QuantExt::RiskFactorKey::KeyType type;
        // Risk factor name.
        std::string name;
        auto operator<=>(const CurveKey&) const = default;
    };

    // Store set of requested `CurveKey`s. This is built from `curveSetupKeys` passed in the constructor. So, we can
    // ask ParMarket if a given risk factor type and name was requested during its construction.
    std::set<CurveKey> requestedKeys_;

    // Map from CurveKey to curve spec name. Everything that is built in ParMarket is stored using its curve spec name.
    // When something is built, the mapping from CurveKey to curve spec name is added to this map. If a particular 
    // CurveKey is in `requestedKeys_` but is not a key in this map, it is assumed that it wasn't built.
    std::map<CurveKey, std::string> curveKeyToSpecName_;

    // Our own copy of `requiredYieldCurves_` from `baseMarket_`. Key is yield curve spec name.
    std::map<std::string, QuantLib::ext::shared_ptr<ore::data::YieldCurve>> requiredYieldCurves_;

    // To store the quotes generated by computing par rates for the par instruments in the curve configuration.
    QuantLib::ext::shared_ptr<ore::data::InMemoryLoader> loader_;

    // Store generated yield curve data. The key is yield curve spec name.
    std::map<std::string, YieldCurveData> yieldCurveData_;

    // In a number of places, we fall back to discount curve in a given currency via `inccy` then `default`.
    // This stores a map from currency to fallback discount curve yield curve spec name.
    std::map<std::string, std::string> fallbackDiscountSpecs_;
    void populateFallbackDiscountSpecs();

    // Map from yield curve spec name to the set of yield curve spec names that it depends on.
    std::map<std::string, std::set<std::string>> yieldCurveDependencies_;

    // We need to re-order `curveSetupKeys` so that any yield curve configuration with an average OIS segment is placed 
    // at the end of the yield curves to be processed. This is because each node in an average OIS segment depends on 
    // two quotes, a swap quote and a spread quote. We need to have derived the par swap quotes before attempting to 
    // derive the par spread quotes. May need to extend this reordering later.
    std::vector<CurveSetupKey> reorderCurveKeys(const std::set<CurveSetupKey>& curveSetupKeys) const;

    // Main method to generate par rates in loader_. It dispatches to a method for each specific curve type.
    void generateCurveData(const std::vector<CurveSetupKey>& curveSetupKeys);

    // Main method to generate yield curve data for a given `curveSetupKey`. The `curveSetupKey` will have a risk 
    // factor type of DiscountCurve, YieldCurve, IndexCurve or DividendYield.
    void generateYieldCurveData(const CurveSetupKey& curveSetupKey);

    // After generating the par rates, build the requested yield curves.
    void buildYieldCurves();

    // Helper methods for generating yield curve data.
    void processYieldCurve(const QuantLib::ext::shared_ptr<ore::data::YieldCurveConfig>& curveConfig,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSpec>& ycSpec);
    void processDeposits(const std::string& curveId,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSegment>& segment,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh);
    void processFras(const std::string& curveId,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSegment>& segment,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh);
    void processFutures(const std::string& curveId,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSegment>& segment,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh);
    void processOiSwaps(const QuantLib::ext::shared_ptr<ore::data::YieldCurveConfig>& curveConfig,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSegment>& segment,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& discYtsh,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSpec>& parentYcs);
    void processAvgOiSwaps(const QuantLib::ext::shared_ptr<ore::data::YieldCurveConfig>& curveConfig,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSegment>& segment,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& discYtsh,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSpec>& parentYcs);
    void processSwaps(const QuantLib::ext::shared_ptr<ore::data::YieldCurveConfig>& curveConfig,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSegment>& segment,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& discYtsh);
    void processTenorBasisSwaps(const QuantLib::ext::shared_ptr<ore::data::YieldCurveConfig>& curveConfig,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSegment>& segment,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& discYtsh,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSpec>& parentYcs);
    void processTenorBasisTwoSwaps(const QuantLib::ext::shared_ptr<ore::data::YieldCurveConfig>& curveConfig,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSegment>& segment,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& discYtsh,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSpec>& parentYcs);
    void processBmaSwaps(const QuantLib::ext::shared_ptr<ore::data::YieldCurveConfig>& curveConfig,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSegment>& segment,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& discYtsh,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSpec>& parentYcs);
    void processFxForwards(const QuantLib::ext::shared_ptr<ore::data::YieldCurveConfig>& curveConfig,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSegment>& segment,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSpec>& parentYcs);
    void processCrossCcyBasisSwaps(const QuantLib::ext::shared_ptr<ore::data::YieldCurveConfig>& curveConfig,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSegment>& segment,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSpec>& parentYcs);
    void processCrossCcyFixFloatSwaps(const QuantLib::ext::shared_ptr<ore::data::YieldCurveConfig>& curveConfig,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSegment>& segment,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSpec>& parentYcs);

    void processStandardFxForward(
        const QuantLib::ext::shared_ptr<QuantLib::YieldTermStructure>& yts,
        const QuantLib::Handle<QuantLib::Quote>& fxSpotQuote,
        const QuantLib::ext::shared_ptr<ore::data::FXForwardQuote>& fxfQuote,
        const QuantLib::Date& fxSwapStartDate,
        const QuantLib::ext::shared_ptr<ore::data::FXConvention>& fxConvention,
        const QuantLib::Calendar& settlementCalendar,
        bool isFxBaseCcyCollCcy,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& otherDisc,
        QuantLib::Pillar::Choice pillarToUse);

    void processCrossCcyNonResettingBasisSwaps(
        const QuantLib::ext::shared_ptr<ore::data::CrossCcyYieldCurveSegment>& ccbsSegment,
        const QuantLib::ext::shared_ptr<ore::data::CrossCcyBasisSwapConvention>& ccbsConvention,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh,
        const std::string& curveId,
        const QuantLib::ext::shared_ptr<ore::data::FXSpotQuote>& fxSpotQuote,
        const QuantLib::ext::shared_ptr<ore::data::FXConvention>& fxConvention,
        bool curveIsFlatLeg,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& thisIndex,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& otherDisc,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& otherIndex);
    void processCrossCcyResettingBasisSwaps(
        const QuantLib::ext::shared_ptr<ore::data::CrossCcyYieldCurveSegment>& ccbsSegment,
        const QuantLib::ext::shared_ptr<ore::data::CrossCcyBasisSwapConvention>& ccbsConvention,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh,
        const std::string& curveId,
        const QuantLib::ext::shared_ptr<ore::data::FXSpotQuote>& fxSpotQuote,
        const QuantLib::ext::shared_ptr<ore::data::FXConvention>& fxConvention,
        bool curveIsFlatLeg,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& thisIndex,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& otherDisc,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& otherIndex);

    void processCrossCcyNonResettingFixFloatSwaps(
        const QuantLib::ext::shared_ptr<ore::data::CrossCcyYieldCurveSegment>& ccffsSegment,
        const QuantLib::ext::shared_ptr<ore::data::CrossCcyFixFloatSwapConvention>& ccffsConvention,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh,
        const std::string& curveId,
        const QuantLib::Currency& fixedCcy,
        const QuantLib::Handle<QuantLib::Quote>& fxSpotQuote,
        const QuantLib::ext::shared_ptr<ore::data::FXConvention>& fxConvention,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& floatDisc,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& floatIndex);
    void processCrossCcyResettingFixFloatSwaps(
        const QuantLib::ext::shared_ptr<ore::data::CrossCcyYieldCurveSegment>& ccffsSegment,
        const QuantLib::ext::shared_ptr<ore::data::CrossCcyFixFloatSwapConvention>& ccffsConvention,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& ytsh,
        const std::string& curveId,
        const QuantLib::Currency& fixedCcy,
        const QuantLib::Handle<QuantLib::Quote>& fxSpotQuote,
        const QuantLib::ext::shared_ptr<ore::data::FXConvention>& fxConvention,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& floatDisc,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& floatIndex);

    // Get base market yield term structure for a given `curveId` and `curveCcy`.
    QuantLib::Handle<QuantLib::YieldTermStructure> getBaseMarketYts(const std::string& curveId,
        const std::string& curveCcy, const std::string& parentYcSpecName);

    // Given a `projCurveId`, if it is not empty and not equal to this curve's ID, return a clone of `iborIndex` or 
    // `onIndex` linked to the yield term structure for `projCurveId`.
    QuantLib::ext::shared_ptr<QuantLib::IborIndex> getIndexWithTs(
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& iborIndex, const std::string& projCurveId,
        const std::string& projCurveCcy, const QuantLib::ext::shared_ptr<ore::data::YieldCurveSpec>& parentYcs);
    QuantLib::ext::shared_ptr<QuantLib::OvernightIndex> getIndexWithTs(
        const QuantLib::ext::shared_ptr<QuantLib::OvernightIndex>& onIndex, const std::string& projCurveId,
        const std::string& projCurveCcy, const QuantLib::ext::shared_ptr<ore::data::YieldCurveSpec>& parentYcs);

    // If `projCurveId` is not empty, return an `IborIndex` linked its yield term structure.
    // If `projCurveId` is empty, return an `IborIndex` linked to `discYtsh`.
    QuantLib::ext::shared_ptr<QuantLib::IborIndex> getIndexWithTs(
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& iborIndex, const std::string& projCurveId,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& discYtsh,
        const QuantLib::ext::shared_ptr<ore::data::YieldCurveSpec>& parentYcs);

    // Get discount curve by it's curve configuration ID, `discCurveId`. Fall back to the discount curve from the 
    // base market for currency `discCurveCcy`, from the `inccy` configuration.
    QuantLib::Handle<QuantLib::YieldTermStructure> getDiscountCurve(const std::string& discCurveId,
        const std::string& discCurveCcy, const QuantLib::ext::shared_ptr<ore::data::YieldCurveSpec>& parentYcs);
};

std::ostream& operator<<(std::ostream& os, const ParMarket::CurveSetupKey& k);

} // namespace analytics
} // namespace ore

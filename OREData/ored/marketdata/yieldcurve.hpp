/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
 Copyright (C) 2021 Skandinaviska Enskilda Banken AB (publ)
 Copyright (C) 2023 Oleg Kulkov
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

/*! \file ored/marketdata/yieldcurve.hpp
    \brief Wrapper class for QuantLib term structures.
    \ingroup curves
*/

#pragma once

#include <ored/configuration/conventions.hpp>
#include <ored/configuration/curveconfigurations.hpp>
#include <ored/configuration/iborfallbackconfig.hpp>
#include <ored/configuration/yieldcurveconfig.hpp>
#include <ored/marketdata/curvespec.hpp>
#include <ored/marketdata/fxtriangulation.hpp>
#include <ored/marketdata/loader.hpp>
#include <ored/marketdata/market.hpp>
#include <ored/marketdata/todaysmarketcalibrationinfo.hpp>
#include <ored/marketdata/yieldcurve.hpp>

#include <ql/termstructures/globalbootstrap.hpp>
#include <ql/termstructures/multicurve.hpp>
#include <ql/termstructures/yield/overnightindexfutureratehelper.hpp>
#include <ql/termstructures/yield/ratehelpers.hpp>

#include <set>

namespace QuantExt {
class AverageOISRateHelper;
class BasisTwoSwapHelper;
class BMAIndexWrapper;
class BRLCdi;
class BRLCdiRateHelper;
class CrossCcyBasisMtMResetSwapHelper;
class CrossCcyBasisSwapHelper;
class CrossCcyFixFloatMtMResetSwapHelper;
class CrossCcyFixFloatSwapHelper;
class DatedOISRateHelper;
class OISRateHelper;
class SubPeriodsSwapHelper;
class TenorBasisSwapHelper;
}

namespace ore {
namespace data {

using namespace QuantLib;
using ore::data::Conventions;
using ore::data::CurveConfigurations;
using ore::data::YieldCurveConfig;
using ore::data::YieldCurveConfigMap;
using ore::data::YieldCurveSegment;

class DefaultCurve;
class InflationCurve;
class MarketDatum;
class ReferenceDataManager;

/*!
 * Wrapper class for building yield term structures
 * 
 * Given yield curve specification(s) and a collection of configurations, this class will build a QuantLib 
 * yield term structure.
 * 
 * \ingroup curves
 */
class YieldCurve {
public:
    //! Supported interpolation variables
    enum class InterpolationVariable { Zero, Discount, Forward };

    //! Supported interpolation methods
    enum class InterpolationMethod {
        Linear,
        LogLinear,
        NaturalCubic,
        FinancialCubic,
        ConvexMonotone,
        Quadratic,
        LogQuadratic,
        LogNaturalCubic,
        LogFinancialCubic,
        LogCubicSpline,
        MonotonicLogCubicSpline,
        Hermite,
        CubicSpline,
        MonotonicLogMixedLinearCubic,
        KrugerLogMixedLinearCubic,
        LogMixedLinearCubicNaturalSpline,
        LogMixedLinearHermite,
        BackwardFlat,       // backward-flat interpolation
        ExponentialSplines, // fitted bond curves only
        NelsonSiegel,       // fitted bond curves only
        Svensson            // fitted bond curves only
    };

    enum class ExtrapolationMethod { ContinuousForward, DiscreteForward };

    //! Constructor
    YieldCurve( //! Valuation date
        Date asof,
        //! Yield curve specifications
        const std::vector<QuantLib::ext::shared_ptr<YieldCurveSpec>>& curveSpec,
        //! Repository of yield curve configurations
        const CurveConfigurations& curveConfigs,
        // TODO shared_ptr or ref?
        //! Market data loader
        const Loader& loader,
        //! Map of underlying yield curves if required
        const map<string, QuantLib::ext::shared_ptr<YieldCurve>>& requiredYieldCurves =
            map<string, QuantLib::ext::shared_ptr<YieldCurve>>(),
        //! Map of underlying default curves if required
        const map<string, QuantLib::ext::shared_ptr<DefaultCurve>>& requiredDefaultCurves =
            map<string, QuantLib::ext::shared_ptr<DefaultCurve>>(),
        //! Map of underlying inflation curves if required
        const map<string, QuantLib::ext::shared_ptr<InflationCurve>>& requiredInflationCurves =
            map<string, QuantLib::ext::shared_ptr<InflationCurve>>(),
        //! FxTriangultion to get FX rate from cross if needed
        const FXTriangulation& fxTriangulation = FXTriangulation(),
        //! optional pointer to reference data, needed to build fitted bond curves
        const QuantLib::ext::shared_ptr<ReferenceDataManager>& referenceData = nullptr,
        //! ibor fallback config
        const QuantLib::ext::shared_ptr<IborFallbackConfig>& iborFallbackConfig =
            QuantLib::ext::make_shared<IborFallbackConfig>(IborFallbackConfig::defaultConfig()),
        //! if true keep qloader quotes linked to yield ts, otherwise detach them
        const bool preserveQuoteLinkage = false,
        //! build calibration info
        const bool buildCalibrationInfo = true,
        //! market object to look up external discount curves
        const Market* market = nullptr,
        //! use at par coupons
        const bool useAtParCoupons = true,
        //! Always start piecewise bootstrap from the piecewise yield curve's initial values.
        //! This is used by ParMarket when creating yield curves from par rates for sensitivity analysis.
        bool bootstrapAlwaysInitial = false);

    //! \name Inspectors
    //@{
    const Date& asofDate() const { return asofDate_; }
    const std::vector<Currency>& currencies() const { return currency_; }
    const std::vector<QuantLib::ext::shared_ptr<YieldCurveSpec>>& curveSpecs() const { return curveSpec_; }
    const Handle<YieldTermStructure>& handle(const std::string& specName = "") const;
    // might return nullptr, if no info was produced for the specified curve
    QuantLib::ext::shared_ptr<YieldCurveCalibrationInfo> calibrationInfo(const std::string& specName = "") const;
    // If preserveQuoteLinkage is true, this will return the flattened yield term structure handle
    const Handle<YieldTermStructure>& flattenedHandle(const std::string& specName = "") const;
    //@}

    //! \name Par rate analysis support
    //!
    //! Methods providing access to curve construction data required for par rate sensitivity and stress analysis.
    //@{

    //! Hold information for each yield curve node.
    struct NodeInfo {
        Time mainPillarTime;
        ext::shared_ptr<MarketDatum> marketDatum;
    };

    /*!
     * Return node information for yield term structure with spec name `specName` sorted by `mainPillarTime`.
     * This vector is empty if `preserveQuoteLinkage` is `false` when constructing the `YieldCurve`.
     */
    const std::vector<NodeInfo>& nodeInfo(const std::string& specName = "") const;

    /*!
     * Return FX spot information for yield term structure with spec name `specName`.
     * This map is empty if the yield curve does not use FX spot quotes in its creation.
     * This map is empty if `preserveQuoteLinkage` is `false` when constructing the `YieldCurve`.
     */
    using FxPair = std::pair<std::string, std::string>;
    const std::map<FxPair, QuantLib::RelinkableHandle<QuantLib::Quote>>& fxSpotInfo(
        const std::string& specName = "") const;
    //@}

private:
    struct RateHelperData {
        QuantLib::ext::shared_ptr<QuantLib::RateHelper> rateHelper;
        Date mainPillarDate;
        std::set<Date> addPillarDates;
        std::string rateHelperType;
        std::string mdQuoteLabel;
        double mdQuoteValue = 0.0;
        ext::shared_ptr<MarketDatum> marketDatum;
        std::function<std::vector<TradeCashflowReportData>()> cashflowGenerator;
        std::function<double()> quoteErrorGenerator;
        bool datedQuote = false;
        Date minPillarDate() const; // Date::maxDate() if rh has no pillar dates
        Date maxPillarDate() const; // Date::minDate() if rh has no pillar dates
    };

    struct FutureKey {
        std::string currency;
        std::string expiry;
        std::string contract;
        Period tenor;
        bool operator<(const FutureKey& k) const {
            return std::tie(currency, expiry, contract, tenor) < std::tie(k.currency, k.expiry, k.contract, k.tenor);
        }
    };

    struct FutureQuote {
        ext::shared_ptr<MarketDatum> price;
        ext::shared_ptr<MarketDatum> convexityAdjustment;
    };

    using FutureQuoteMap = std::map<FutureKey, FutureQuote>;

    Date asofDate_;

    std::vector<QuantLib::ext::shared_ptr<YieldCurveSpec>> curveSpec_;
    std::vector<Currency> currency_;
    std::vector<DayCounter> zeroDayCounter_;
    std::vector<bool> extrapolation_;
    std::vector<ExtrapolationMethod> extrapolationMethod_;
    std::vector<Handle<YieldTermStructure>> discountCurve_;
    std::vector<bool> discountCurveGiven_;
    std::vector<QuantLib::ext::shared_ptr<YieldCurveConfig>> curveConfig_;
    std::vector<vector<QuantLib::ext::shared_ptr<YieldCurveSegment>>> curveSegments_;
    std::vector<InterpolationVariable> interpolationVariable_;
    std::vector<InterpolationMethod> interpolationMethod_;
    std::vector<bool> excludeT0FromInterpolation_;

    const Loader& loader_;
    QuantLib::ext::shared_ptr<MultiCurve> multiCurve_;
    std::vector<RelinkableHandle<YieldTermStructure>> h_;
    std::vector<QuantLib::ext::shared_ptr<YieldTermStructure>> p_;
    std::vector<QuantLib::ext::shared_ptr<YieldCurveCalibrationInfo>> calibrationInfo_;
    std::vector<std::vector<RateHelperData>> rateHelperData_;
    std::vector<std::vector<NodeInfo>> nodeInfo_;

    // Indices of curves that need bootstrapping.
    std::set<QuantLib::Size> bootstrappedCurveIndices_;

    // If preserveQuoteLinkage is true, `h_` will contain the original yield term structure handles and they may be 
    // handles to piecewise yield term structures. In this case, we will also store the flattened yield term structures
    // in `flattenedYtshs_`. The key is the index of the yield curve spec name in `curveSpec_` so that we continue to 
    // use the existing access logic in the getters.
    std::map<QuantLib::Size, Handle<YieldTermStructure>> flattenedYtshs_;

    struct FxSpotInfo {
        const FxPair& pair;
        const RelinkableHandle<Quote>& quote;
    };
    std::vector<std::map<FxPair, QuantLib::RelinkableHandle<QuantLib::Quote>>> fxSpotInfo_;

    void buildBootstrappedCurve();

    void buildDiscountCurve(const std::size_t index);
    void buildZeroCurve(const std::size_t index);
    void buildZeroSpreadedCurve(const std::size_t index);
    //! Build a yield curve that uses QuantExt::DiscountRatioModifiedCurve
    void buildDiscountRatioCurve(const std::size_t index, const CurveConfigurations& curveConfigs);
    //! Build a yield curve that uses QuantLib::FittedBondCurve
    void buildFittedBondCurve(const std::size_t index);
    //! Build a yield curve that uses QuantExt::WeightedYieldTermStructure
    void buildWeightedAverageCurve(const std::size_t index);
    //! Build a yield curve that uses QuantExt::YieldPlusDefaultYieldTermStructure
    void buildYieldPlusDefaultCurve(const std::size_t index);
    //! Build a yield curve that uses QuantExt::IborFallbackCurve
    void buildIborFallbackCurve(const std::size_t index);
    //! Build a yield curve that uses QuantExt::bondYieldShiftedCurve
    void buildBondYieldShiftedCurve(const std::size_t index);

    //! Return the yield curve with the given \p id from the requiredYieldCurves_ map
    QuantLib::Handle<YieldTermStructure> getYieldCurve(const std::size_t index, const std::string& ccy,
                                                       const std::string& id) const;

    map<string, QuantLib::ext::shared_ptr<YieldCurve>> requiredYieldCurves_;
    map<string, QuantLib::ext::shared_ptr<DefaultCurve>> requiredDefaultCurves_;
    map<string, QuantLib::ext::shared_ptr<InflationCurve>> requiredInflationCurves_;
    const FXTriangulation& fxTriangulation_;
    QuantLib::ext::shared_ptr<ReferenceDataManager> referenceData_;
    QuantLib::ext::shared_ptr<IborFallbackConfig> iborFallbackConfig_;
    bool preserveQuoteLinkage_;
    bool buildCalibrationInfo_;
    const Market* market_;
    std::string marketConfiguration_;
    bool useAtParCoupons_;
    bool bootstrapAlwaysInitial_;

    map<string, QuantLib::RelinkableHandle<YieldTermStructure>> requiredYieldCurveHandles_;
    map<string, QuantLib::RelinkableHandle<ZeroInflationIndex>> requiredInflationCurveHandles_;

    std::pair<QuantLib::ext::shared_ptr<YieldTermStructure>, std::vector<Date>>
    buildPiecewiseCurve(const std::size_t index, const std::size_t mixedInterpolationSize,
                        vector<RateHelperData>& instruments);

    QuantLib::ext::shared_ptr<YieldTermStructure>
    flattenPiecewiseCurve(const std::size_t index, const QuantLib::ext::shared_ptr<YieldTermStructure>& yieldts,
                          const std::size_t mixedInterpolationSize, const vector<RateHelperData>& instruments,
                          const std::vector<Date>& curvePillarDates);

    /* Functions to build RateHelpers from yield curve segments */
    void addDeposits(const std::size_t index, const QuantLib::ext::shared_ptr<YieldCurveSegment>& segment,
                     vector<RateHelperData>& instruments);
    void addFutures(const std::size_t index, const QuantLib::ext::shared_ptr<YieldCurveSegment>& segment,
                    vector<RateHelperData>& instruments);
    void addFras(const std::size_t index, const QuantLib::ext::shared_ptr<YieldCurveSegment>& segment,
                 vector<RateHelperData>& instruments);
    void addOISs(const std::size_t index, const QuantLib::ext::shared_ptr<YieldCurveSegment>& segment,
                 vector<RateHelperData>& instruments);
    void addSwaps(const std::size_t index, const QuantLib::ext::shared_ptr<YieldCurveSegment>& segment,
                  vector<RateHelperData>& instruments);
    void addAverageOISs(const std::size_t index, const QuantLib::ext::shared_ptr<YieldCurveSegment>& segment,
                        vector<RateHelperData>& instruments);
    void addTenorBasisSwaps(const std::size_t index, const QuantLib::ext::shared_ptr<YieldCurveSegment>& segment,
                            vector<RateHelperData>& instruments);
    void addTenorBasisTwoSwaps(const std::size_t index, const QuantLib::ext::shared_ptr<YieldCurveSegment>& segment,
                               vector<RateHelperData>& instruments);
    void addBMABasisSwaps(const std::size_t index, const QuantLib::ext::shared_ptr<YieldCurveSegment>& segment,
                          vector<RateHelperData>& instruments);
    void addFXForwards(const std::size_t index, const QuantLib::ext::shared_ptr<YieldCurveSegment>& segment,
                       vector<RateHelperData>& instruments);
    void addCrossCcyBasisSwaps(const std::size_t index, const QuantLib::ext::shared_ptr<YieldCurveSegment>& segment,
                               vector<RateHelperData>& instruments);
    void addCrossCcyFixFloatSwaps(const std::size_t index, const QuantLib::ext::shared_ptr<YieldCurveSegment>& segment,
                                  vector<RateHelperData>& instruments);

    // Populate the future quote map with prices and convexity adjustments (if applicable)
    FutureQuoteMap populateFutureQuotes(const ext::shared_ptr<SimpleYieldCurveSegment>& futureSegment) const;

    // Split the addCrossCcyBasisSwaps logic between non-resetting and resetting.
    void addCrossCcyNonResettingBasisSwaps(const QuantLib::Size index,
        const QuantLib::ext::shared_ptr<CrossCcyYieldCurveSegment>& ccbsSegment,
        const QuantLib::ext::shared_ptr<CrossCcyBasisSwapConvention>& ccbsConvention,
        const QuantLib::Handle<QuantLib::Quote>& fxSpotQuote,
        const QuantLib::Currency& fxSpotDomCcy,
        const QuantLib::Currency& fxSpotForCcy,
        const QuantLib::ext::shared_ptr<FXConvention>& fxConvention,
        const QuantLib::Date& fxSpotDate,
        bool thisCurveIsFlatLeg,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& thisIndex,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& otherDisc,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& otherIndex,
        std::vector<RateHelperData>& instruments);
    void addCrossCcyResettingBasisSwaps(const QuantLib::Size index,
        const QuantLib::ext::shared_ptr<CrossCcyYieldCurveSegment>& ccbsSegment,
        const QuantLib::ext::shared_ptr<CrossCcyBasisSwapConvention>& ccbsConvention,
        const FxSpotInfo& fxSpotInfo,
        const QuantLib::ext::shared_ptr<FXConvention>& fxConvention,
        const QuantLib::Date& fxSpotDate,
        bool thisCurveIsFlatLeg,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& thisIndex,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& otherDisc,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& otherIndex,
        std::vector<RateHelperData>& instruments);

    // Split the addCrossCcyFixFloatSwaps logic between non-resetting and resetting.
    void addCrossCcyNonResettingFixFloatSwaps(const QuantLib::Size index,
        const QuantLib::ext::shared_ptr<CrossCcyYieldCurveSegment>& ccffsSegment,
        const QuantLib::ext::shared_ptr<CrossCcyFixFloatSwapConvention>& ccffsConvention,
        const QuantLib::Handle<QuantLib::Quote>& fxSpotQuote,
        const QuantLib::ext::shared_ptr<FXConvention>& fxConvention,
        const QuantLib::Currency& fxSpotDomCcy,
        const QuantLib::Currency& fxSpotForCcy,
        const QuantLib::Date& fxSpotDate,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& floatDisc,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& floatIndex,
        std::vector<RateHelperData>& instruments);
    void addCrossCcyResettingFixFloatSwaps(const QuantLib::Size index,
        const QuantLib::ext::shared_ptr<CrossCcyYieldCurveSegment>& ccffsSegment,
        const QuantLib::ext::shared_ptr<CrossCcyFixFloatSwapConvention>& ccffsConvention,
        const QuantLib::Handle<QuantLib::Quote>& fxSpotQuote,
        const QuantLib::ext::shared_ptr<FXConvention>& fxConvention,
        const QuantLib::Currency& fxSpotDomCcy,
        const QuantLib::Currency& fxSpotForCcy,
        const QuantLib::Date& fxSpotDate,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& floatDisc,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& floatIndex,
        std::vector<RateHelperData>& instruments);

    // get the index of a spec name
    std::size_t index(const std::string& specName) const;

    // Given a `projCurveId`, if it is not empty and not equal to this curve's ID, return a clone of `iborIndex` or 
    // `onIndex` linked to the yield term structure for `projCurveId`.
    bool isThisCurve(QuantLib::Size index, const std::string& projCurveId) const;
    const QuantLib::Handle<QuantLib::YieldTermStructure>& projCurveTs(const QuantLib::Currency& projCurveCcy,
        const std::string& projCurveId, const std::string& curveSpecBeingBuilt) const;
    std::pair<QuantLib::ext::shared_ptr<QuantLib::IborIndex>, bool> getIndexWithTs(QuantLib::Size index,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& iborIndex, const std::string& projCurveId) const;
    std::pair<QuantLib::ext::shared_ptr<QuantLib::OvernightIndex>, bool> getIndexWithTs(QuantLib::Size index,
        const QuantLib::ext::shared_ptr<QuantLib::OvernightIndex>& onIndex, const std::string& projCurveId) const;

    // If `projCurveId` is not empty, return an `IborIndex` linked its yield term structure.
    // If `projCurveId` is empty, return an `IborIndex` linked to `discYtsh`.
    QuantLib::ext::shared_ptr<QuantLib::IborIndex> getIndexWithTs(QuantLib::Size index,
        const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& iborIndex, const std::string& projCurveId,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& discYtsh) const;

    // Get discount curve by it's curve configuration ID, `discCurveId`. Fall back to the discount curve from the 
    // market for currency `discCurveCcy`, from the `inccy` configuration.
    QuantLib::Handle<QuantLib::YieldTermStructure> getDiscountCurve(QuantLib::Size index,
        const std::string& discCurveId, const QuantLib::Currency& discCurveCcy) const;

    // Common logic for creating a RateHelperData.
    RateHelperData makeRateHelperData(const ext::shared_ptr<RateHelper>& helper, YieldCurveSegment::PillarChoice pc,
        const std::string& instrumentType, const ext::shared_ptr<MarketDatum>& marketQuote, Real qeScaling = 1.0);

    // Populate Node information if necessary.
    void populateNodeInfo(QuantLib::Size index, const std::vector<RateHelperData>& rateHelperData);

    // Get reference to FX spot information in `fxSpotInfo_` associated with `fxSpotQuote`. The element in `fxSpotInfo_`
    // is created if it does not exist.
    FxSpotInfo getFxSpotInfo(QuantLib::Size index, const QuantLib::ext::shared_ptr<FXSpotQuote>& fxSpotQuote);
};

//! Helper function for parsing interpolation method
YieldCurve::InterpolationMethod parseYieldCurveInterpolationMethod(const string& s);
//! Helper function for parsing interpolation variable
YieldCurve::InterpolationVariable parseYieldCurveInterpolationVariable(const string& s);

//! Output operator for interpolation variable
std::ostream& operator<<(std::ostream& out, const YieldCurve::InterpolationVariable v);

//! Output operator for interpolation method
std::ostream& operator<<(std::ostream& out, const YieldCurve::InterpolationMethod m);

//! Create a Interpolated Zero Curve and apply interpolators
QuantLib::ext::shared_ptr<YieldTermStructure>
zerocurve(const vector<Date>& dates, const vector<Rate>& yields, const DayCounter& dayCounter,
          YieldCurve::InterpolationMethod interpolationMethod,
          YieldCurve::ExtrapolationMethod extrapolationMethod = YieldCurve::ExtrapolationMethod::ContinuousForward,
          bool excludeT0 = false, Size n = 0);

//! Create a Interpolated Discount Curve and apply interpolators
QuantLib::ext::shared_ptr<YieldTermStructure>
discountcurve(const vector<Date>& dates, const vector<DiscountFactor>& dfs, const DayCounter& dayCounter,
              YieldCurve::InterpolationMethod interpolationMethod,
              YieldCurve::ExtrapolationMethod extrapolationMethod = YieldCurve::ExtrapolationMethod::ContinuousForward,
              bool excludeT0 = false, Size n = 0);

//! Create a Interpolated Forward Curve and apply interpolators
QuantLib::ext::shared_ptr<YieldTermStructure>
forwardcurve(const vector<Date>& dates, const vector<Rate>& forwards, const DayCounter& dayCounter,
             YieldCurve::InterpolationMethod interpolationMethod,
             YieldCurve::ExtrapolationMethod extrapolationMethod = YieldCurve::ExtrapolationMethod::ContinuousForward,
             bool excludeT0 = false, Size n = 0);

//! Convert text to YieldCurve::ExtrapolationMethod
/*!
\ingroup utilities
*/
YieldCurve::ExtrapolationMethod parseYieldCurveExtrapolationMethod(const std::string& s);

//! Output operator for YieldCurve::ExtrapolationMethod
std::ostream& operator<<(std::ostream& os, const YieldCurve::ExtrapolationMethod c);

// Extract logic for helper creation so that it can be used elsewhere e.g. in ParMarket.
QuantLib::ext::shared_ptr<QuantLib::DepositRateHelper> createDepositHelper(
    const QuantLib::ext::shared_ptr<MoneyMarketQuote>& quote,
    const QuantLib::ext::shared_ptr<DepositConvention>& convention,
    YieldCurveSegment::PillarChoice pc);
QuantLib::ext::shared_ptr<QuantLib::FraRateHelper> createFraHelper(
    const QuantLib::ext::shared_ptr<MarketDatum>& quote,
    const QuantLib::ext::shared_ptr<FraConvention>& convention,
    YieldCurveSegment::PillarChoice pc);
// Returns a `nullptr` if end date implied from future quote is not greater than the `asof` date.
QuantLib::ext::shared_ptr<QuantLib::OvernightIndexFutureRateHelper> createOiFutureHelper(
    const QuantLib::Date& asof,
    const QuantLib::ext::shared_ptr<OIFutureQuote>& quote,
    const QuantLib::Handle<QuantLib::Quote>& convexityQuote,
    const QuantLib::ext::shared_ptr<FutureConvention>& convention,
    const QuantLib::ext::shared_ptr<QuantLib::OvernightIndex>& onIndex,
    YieldCurveSegment::PillarChoice pc);
// Returns a `nullptr` if expiry date implied from future quote is less than the `asof` date.
QuantLib::ext::shared_ptr<QuantLib::FuturesRateHelper> createMmFutureHelper(
    const QuantLib::Date& asof,
    const QuantLib::ext::shared_ptr<MMFutureQuote>& quote,
    const QuantLib::Handle<QuantLib::Quote>& convexityQuote,
    const QuantLib::ext::shared_ptr<FutureConvention>& convention,
    YieldCurveSegment::PillarChoice pc);
QuantLib::ext::shared_ptr<QuantExt::BRLCdiRateHelper> createBrlCdiHelper(
    const QuantLib::ext::shared_ptr<SwapQuote>& quote,
    const QuantLib::ext::shared_ptr<OisConvention>& convention,
    const QuantLib::ext::shared_ptr<QuantExt::BRLCdi>& brlCdiIndex,
    bool brlCdiIndexTsGiven,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve,
    bool discountTsGiven,
    YieldCurveSegment::PillarChoice pc);
QuantLib::ext::shared_ptr<QuantExt::OISRateHelper> createOisHelper(
    const QuantLib::ext::shared_ptr<SwapQuote>& quote,
    const QuantLib::ext::shared_ptr<OisConvention>& convention,
    const QuantLib::ext::shared_ptr<QuantLib::OvernightIndex>& onIndex,
    bool onIndexTsGiven,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve,
    bool discountTsGiven,
    YieldCurveSegment::PillarChoice pc);
QuantLib::ext::shared_ptr<QuantExt::DatedOISRateHelper> createDatedOisHelper(
    const QuantLib::ext::shared_ptr<SwapQuote>& quote,
    const QuantLib::ext::shared_ptr<OisConvention>& convention,
    const QuantLib::ext::shared_ptr<QuantLib::OvernightIndex>& onIndex,
    bool onIndexTsGiven,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve,
    bool discountTsGiven,
    YieldCurveSegment::PillarChoice pc);
QuantLib::ext::shared_ptr<QuantExt::AverageOISRateHelper> createAverageOisHelper(
    const QuantLib::ext::shared_ptr<SwapQuote>& swapQuote,
    const QuantLib::ext::shared_ptr<BasisSwapQuote>& spreadQuote,
    const QuantLib::ext::shared_ptr<AverageOisConvention>& convention,
    const QuantLib::ext::shared_ptr<QuantLib::OvernightIndex>& onIndex,
    bool onIndexTsGiven,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve,
    bool discountTsGiven,
    YieldCurveSegment::PillarChoice pc);
QuantLib::ext::shared_ptr<QuantExt::SubPeriodsSwapHelper> createSubPeriodsSwapHelper(
    const QuantLib::ext::shared_ptr<SwapQuote>& quote,
    const QuantLib::ext::shared_ptr<IRSwapConvention>& convention,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve,
    YieldCurveSegment::PillarChoice pc);
QuantLib::ext::shared_ptr<QuantLib::SwapRateHelper> createSwapHelper(
    const QuantLib::ext::shared_ptr<SwapQuote>& quote,
    const QuantLib::ext::shared_ptr<IRSwapConvention>& convention,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve,
    YieldCurveSegment::PillarChoice pc);
QuantLib::ext::shared_ptr<QuantExt::TenorBasisSwapHelper> createTenorBasisSwapHelper(
    const QuantLib::ext::shared_ptr<BasisSwapQuote>& quote,
    const QuantLib::ext::shared_ptr<TenorBasisSwapConvention>& convention,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve,
    bool discountTsGiven,
    const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& payIndex,
    bool payIndexTsGiven,
    const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& receiveIndex,
    bool receiveIndexTsGiven,
    YieldCurveSegment::PillarChoice pc);
QuantLib::ext::shared_ptr<QuantExt::BasisTwoSwapHelper> createBasisTwoSwapHelper(
    const QuantLib::ext::shared_ptr<BasisSwapQuote>& quote,
    const QuantLib::ext::shared_ptr<TenorBasisTwoSwapConvention>& convention,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve,
    bool discountTsGiven,
    const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& shortIndex,
    bool shortIndexTsGiven,
    const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& longIndex,
    bool longIndexTsGiven,
    YieldCurveSegment::PillarChoice pc);
QuantLib::ext::shared_ptr<QuantLib::BMASwapRateHelper> createBmaSwapHelper(
    const QuantLib::ext::shared_ptr<BMASwapQuote>& quote,
    const QuantLib::ext::shared_ptr<BMABasisSwapConvention>& convention,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve,
    const QuantLib::ext::shared_ptr<QuantExt::BMAIndexWrapper>& bmaIndex,
    const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& iborIndex,
    YieldCurveSegment::PillarChoice pc);
QuantLib::ext::shared_ptr<QuantExt::CrossCcyBasisSwapHelper> createXccyBasisNonResettingHelper(
    const QuantLib::ext::shared_ptr<CrossCcyBasisSwapQuote>& quote,
    const QuantLib::ext::shared_ptr<CrossCcyBasisSwapConvention>& convention,
    const QuantLib::Handle<QuantLib::Quote>& fxSpotQuote,
    const QuantLib::ext::shared_ptr<FXConvention>& fxConvention,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& flatDiscCurve,
    bool flatDiscCurveGiven,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& spreadDiscCurve,
    bool spreadDiscCurveGiven,
    const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& flatIndex,
    const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& spreadIndex,
    bool flatIsDomestic,
    YieldCurveSegment::PillarChoice pc);
QuantLib::ext::shared_ptr<QuantExt::CrossCcyBasisMtMResetSwapHelper> createXccyBasisResettingHelper(
    const QuantLib::ext::shared_ptr<CrossCcyBasisSwapQuote>& quote,
    const QuantLib::ext::shared_ptr<CrossCcyBasisSwapConvention>& convention,
    const QuantLib::Handle<QuantLib::Quote>& fxSpotQuote,
    const QuantLib::ext::shared_ptr<FXConvention>& fxConvention,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& domDisc,
    bool domDiscGiven,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& forDisc,
    bool forDiscGiven,
    const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& domIndex,
    const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& forIndex,
    const QuantLib::Period& domTenor,
    const QuantLib::Period& forTenor,
    bool spreadOnForeignCcy,
    YieldCurveSegment::PillarChoice pc);
QuantLib::ext::shared_ptr<QuantExt::CrossCcyFixFloatSwapHelper> createXccyFixFloatNonResettingHelper(
    const QuantLib::ext::shared_ptr<CrossCcyFixFloatSwapQuote>& quote,
    const QuantLib::ext::shared_ptr<CrossCcyFixFloatSwapConvention>& convention,
    const QuantLib::Handle<QuantLib::Quote>& fxSpotQuote,
    const QuantLib::ext::shared_ptr<FXConvention>& fxConvention,
    const QuantLib::Currency& fixedCcy,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& floatDisc,
    const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& floatIndex,
    YieldCurveSegment::PillarChoice pc);
QuantLib::ext::shared_ptr<QuantExt::CrossCcyFixFloatMtMResetSwapHelper> createXccyFixFloatResettingHelper(
    const QuantLib::ext::shared_ptr<CrossCcyFixFloatSwapQuote>& quote,
    const QuantLib::ext::shared_ptr<CrossCcyFixFloatSwapConvention>& convention,
    const QuantLib::Handle<QuantLib::Quote>& fxSpotQuote,
    const QuantLib::ext::shared_ptr<FXConvention>& fxConvention,
    const QuantLib::Currency& fixedCcy,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& floatDisc,
    const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& floatIndex,
    bool resetsOnFloatLeg,
    YieldCurveSegment::PillarChoice pc);

QuantLib::ext::shared_ptr<FXSpotQuote> getFxSpotQuote(const std::string& spotId, const QuantLib::Date& asof,
    const Loader& loader, const FXTriangulation& fxTriangulation);

// Helper function to map an ORE pillar choice to QuantLib::Pillar::Choice
QuantLib::Pillar::Choice pillarChoice(YieldCurveSegment::PillarChoice c);

} // namespace data
} // namespace ore
